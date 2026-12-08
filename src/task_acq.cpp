// =====================================================================
//  Задача сбора и обработки (приоритет 3, ядро 1)
//  Ждёт семафор от таймера → измеряет расстояние HC-SR04 → проверка
//  правдоподобия (L5–6: диапазон и скорость) → медиана → среднее →
//  общее состояние (mutex) → очередь. Каждый проход цикла отмечается
//  в сторожевом таймере задач (L5–6).
// =====================================================================
#include "tasks.h"
#include "config.h"
#include "ipc.h"
#include "sensor.h"
#include "dsp.h"
#include "watchdog.h"

TaskHandle_t hAcq = nullptr;

// ---- L5–6, испытание a: подстановка значения вместо измерения ----
static portMUX_TYPE injMux = portMUX_INITIALIZER_UNLOCKED;
static bool injPending = false;
static float injCm = 0;

void acqInject(float cm)   // из консоли (задача связи)
{
    portENTER_CRITICAL(&injMux);
    injCm = cm;
    injPending = true;
    portEXIT_CRITICAL(&injMux);
}

static bool takeInjected(float &cm)
{
    portENTER_CRITICAL(&injMux);
    bool has = injPending;
    if (has)
    {
        cm = injCm;
        injPending = false;
    }
    portEXIT_CRITICAL(&injMux);
    return has;
}

// ---- L5–6, испытание b: намеренно заблокированный цикл ----
static void simulateHang()
{
    Serial.println("# WDT TEST: acq loop blocked, watchdog not fed any more...");
    for (;;)
    {
        // бесконечный цикл без esp_task_wdt_reset(): имитация зависания
    }
}

void acqTask(void *arg)
{
    (void)arg;
    sensorBegin(xTaskGetCurrentTaskHandle());   // прерывание Echo будит эту задачу

    watchdogSubscribe();                        // L5–6: TWDT следит за этой задачей

    MedianFilter med;
    MovingAverage avg;
    Plausibility pl;
    medianInit(med);
    avgInit(avg);
    plausInit(pl);

    float lastCm = -1.0f;        // последний достоверный отсчёт
    uint16_t noEcho = 0;         // недостоверных отсчётов подряд
    uint32_t seq = 0;
    uint32_t lastTicks = 0;

    for (;;)
    {
        // ---- L5–6: отметка в сторожевом таймере – в каждом проходе цикла ----
        watchdogFeed();
        if (watchdogHangRequested())
            simulateHang();

        // ---- 0. Ожидание момента выборки (семафор от прерывания таймера) ----
        if (xSemaphoreTake(semSample, pdMS_TO_TICKS(SEM_TIMEOUT_MS)) != pdTRUE)
        {
            sharedCount(DIAG_SEM_TIMEOUT);
            Serial.println("# ACQ: no timer tick");
            continue;
        }
        uint32_t ticks = sampleTimerTicks();
        if (lastTicks != 0 && ticks - lastTicks > 1)
            sharedCount(DIAG_TICK_MISSED, ticks - lastTicks - 1);
        lastTicks = ticks;

        uint32_t tMs = millis();

        // ---- 1. Сбор: одно измерение HC-SR04 ----
        float raw = sensorMeasureCm();             // −1 – эха нет
        float inj;
        bool injected = takeInjected(inj);
        if (injected)
        {
            Serial.printf("# TEST a: injected %.1f cm instead of %.1f cm\r\n", inj, raw);
            raw = inj;
        }

        // ---- 2. Проверка правдоподобия (L5–6): диапазон + скорость ----
        PlausResult pr = plausCheck(pl, raw);
        bool ok = pr == PL_OK;
        // (серия «вне диапазона» без подстановки не печатается: её начало – в журнале)
        if (pr == PL_PENDING || (pr == PL_RANGE && injected))
            Serial.printf("# PLAUS: %.1f cm %s, marked invalid, last good %.1f cm used\r\n",
                          raw, pr == PL_RANGE ? "out of range" : "step not confirmed yet", lastCm);
        if (ok)
        {
            lastCm = raw;
            noEcho = 0;
        }
        else
        {
            if (noEcho < 0xFFFF)
                noEcho++;
            sharedCount(DIAG_ECHO_MISSED);
        }
        if (lastCm < 0)
            continue;                              // ещё ни одного достоверного отсчёта
        float v = ok ? raw : lastCm;               // сбой → прошлый хороший

        // ---- 3. Медиана и скользящее среднее (в миллиметрах) ----
        int32_t vMm = (int32_t)(v * 10.0f + 0.5f);
        float fMm = movingAverage(avg, medianFilter(med, vMm));

        // ---- 4. Измерение ----
        Measurement m;
        m.seq = seq++;
        m.tMs = tMs;
        m.rawCm = raw;
        m.ok = ok ? 1 : 0;
        m.noEcho = noEcho;
        m.vCm = v;
        m.fCm = fMm / 10.0f;

        // ---- 5. Последнее значение – в общее состояние под mutex ----
        sharedWriteValue(m);

        // ---- 6. В очередь задаче приложения, без ожидания ----
        if (xQueueSend(qMeas, &m, 0) != pdTRUE)
            sharedCount(DIAG_MEAS_DROPPED);
    }
}

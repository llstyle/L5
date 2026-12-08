// =====================================================================
//  Задача коммуникации (приоритет 1, ядро 0, период COMM_PERIOD_MS)
//  Каждый цикл: испытание связи → Wi-Fi → MQTT → телеметрия (последнее
//  значение под mutex) → опустошение очереди событий → дисплей → диагностика.
//  Дисплей (I2C) обслуживает только эта задача, поэтому шину не делят.
//  Пока связи нет, события остаются в очереди и ждут.
//  L5–6: здесь же консоль USB, проверка команд из топика cmd (cmdauth.cpp)
//  и публикация журнала отклонений в топик security.
// =====================================================================
#include "tasks.h"
#include "config.h"
#include "ipc.h"
#include "net.h"
#include "message.h"
#include "display.h"
#include "cmdauth.h"
#include "journal.h"
#include "output.h"
#include "console.h"
#include "watchdog.h"

TaskHandle_t hComm = nullptr;

static char payload[MQTT_BUFFER];

// Телеметрия: копия общего состояния под mutex → JSON → topic telemetry
static bool publishTelemetry(uint32_t pubSeq)
{
    SharedState s;
    if (!sharedRead(s))
    {
        Serial.println("# COMM: mutex busy, telemetry skipped");
        return false;
    }
    if (buildTelemetry(payload, sizeof(payload), s, pubSeq,
                       uxQueueMessagesWaiting(qEvt), epochNow()) < 0)
        return false;
    return mqttPublish(TOPIC_TELEMETRY, payload);
}

// События: брать по одному; если публикация не удалась – вернуть в начало
// очереди, чтобы порядок сохранился и событие ушло при следующей попытке.
static int publishEvents()
{
    int sent = 0;
    Event e;
    while (sent < MAX_EVT_PER_CYCLE && xQueueReceive(qEvt, &e, 0) == pdTRUE)
    {
        bool ok = buildEvent(payload, sizeof(payload), e, millis()) > 0 &&
                  mqttPublish(TOPIC_EVENT, payload);
        if (!ok)
        {
            if (xQueueSendToFront(qEvt, &e, 0) != pdTRUE)
                sharedCount(DIAG_EVT_OVERWRITTEN);   // очередь успела заполниться
            break;
        }
        sent++;
    }
    return sent;
}

// ---------------------------------------------------------------------
//  L5–6. Проверка команд: все сырые сообщения из очереди – по одному
//  через cmdProcess(). Задача сбора (ядро 1) при этом не ждёт.
// ---------------------------------------------------------------------
static void processCommands()
{
    RawCmd rc;
    while (xQueueReceive(qCmd, &rc, 0) == pdTRUE)
    {
        Serial.printf("# CMD: received %u bytes on %s\r\n", rc.len, TOPIC_CMD);
        // Длина проверяется по фактической длине, а не по размеру буфера
        bool ok = cmdProcess(rc.data, rc.len);
        if (ok)
        {
            CmdStats st = cmdStats();
            snprintf(payload, sizeof(payload),
                     "{\"type\":\"cmd_accepted\",\"ctr\":%lu,\"verify_us\":%ld,\"hmac_us\":%ld,"
                     "\"led\":%d,\"muted\":%d,\"t_ms\":%lu,\"utc\":%lu}",
                     (unsigned long)st.lastCounter, (long)st.lastVerifyUs, (long)st.lastHmacUs,
                     outputLedState() ? 1 : 0, outputMuted() ? 1 : 0,
                     (unsigned long)millis(), (unsigned long)epochNow());
            mqttPublish(TOPIC_SECURITY, payload);
        }
    }
}

// Журнал отклонений и причина сброса → topic security
static bool bootReported = false;
static void publishSecurity()
{
    if (!bootReported)
    {
        esp_reset_reason_t r = bootResetReason();
        snprintf(payload, sizeof(payload),
                 "{\"type\":\"boot\",\"reset_reason\":%d,\"reset_name\":\"%s\",\"key\":%d,"
                 "\"last_ctr\":%lu,\"client\":\"%s\"}",
                 (int)r, resetReasonName(r), keyLoaded() ? 1 : 0,
                 (unsigned long)cmdStats().lastCounter, mqttClientId());
        bootReported = mqttPublish(TOPIC_SECURITY, payload, true);
    }
    JournalEntry e;
    int n = 0;
    while (n < MAX_EVT_PER_CYCLE && journalNextUnsent(e))
    {
        snprintf(payload, sizeof(payload),
                 "{\"type\":\"reject\",\"n\":%lu,\"t_ms\":%lu,\"utc\":%lu,\"src\":\"%s\","
                 "\"reason\":\"%s\",\"detail\":%lu}",
                 (unsigned long)e.n, (unsigned long)e.tMs, (unsigned long)e.epoch,
                 e.src == SRC_CMD ? "cmd" : "sensor", rejectName(e.reason), (unsigned long)e.detail);
        if (!mqttPublish(TOPIC_SECURITY, payload))
        {
            journalUnsentBack();
            break;
        }
        n++;
    }
}

static void printDiag(bool up)
{
    SharedState s;
    if (!sharedRead(s))
        return;
    Serial.printf("# DIAG: link=%s%s tamper=%d q_meas=%u/%d q_evt=%u/%d "
                  "sem_to=%lu tick_miss=%lu meas_drop=%lu evt_over=%lu mtx_to=%lu echo_miss=%lu\r\n",
                  up ? "UP" : "DOWN", linkTestActive() ? "(test)" : "",
                  s.tamper ? 1 : 0,
                  (unsigned)uxQueueMessagesWaiting(qMeas), MEAS_QUEUE_LEN,
                  (unsigned)uxQueueMessagesWaiting(qEvt), EVT_QUEUE_LEN,
                  (unsigned long)s.semTimeouts, (unsigned long)s.ticksMissed,
                  (unsigned long)s.measDropped, (unsigned long)s.evtOverwritten,
                  (unsigned long)s.mutexTimeouts, (unsigned long)s.echoMissed);
    // Минимальный остаток стека за всё время (байт) – для обоснования размеров
    Serial.printf("# DIAG: stack free min: acq=%u app=%u comm=%u\r\n",
                  (unsigned)uxTaskGetStackHighWaterMark(hAcq),
                  (unsigned)uxTaskGetStackHighWaterMark(hApp),
                  (unsigned)uxTaskGetStackHighWaterMark(nullptr));
}

void commTask(void *arg)
{
    (void)arg;
    if (!displayBegin())
        Serial.println("# DISPLAY: SSD1306 not found, running without it");
    securityBegin();   // L5–6: ключ и счётчик из NVS
    netBegin();

    const TickType_t period = pdMS_TO_TICKS(COMM_PERIOD_MS);
    TickType_t lastWake = xTaskGetTickCount();
    uint32_t pubSeq = 0;
    uint32_t cycle = 0;

    for (;;)
    {
        // Собственный период, не зависящий от задачи сбора
        vTaskDelayUntil(&lastWake, period);

        linkTestPoll();                                  // кнопка PRG, конец испытания
        consolePoll();                                   // L5–6: консоль USB
        outputTick();                                    // L5–6: истечение mute / теста лампы

        bool up = wifiEnsure() && mqttEnsure();          // попытка, без ожидания
        if (up)
        {
            mqttService();                               // приём: callback → qCmd
            processCommands();                           // L5–6: проверка команд
            publishSecurity();                           // L5–6: журнал → security
            if (publishTelemetry(pubSeq))
                pubSeq++;
            else
                Serial.println("# MQTT: telemetry not sent");
            if (pubSeq > 0 && pubSeq % DIAG_EVERY_S == 0)
                Serial.printf("# MQTT: telemetry published: %lu\r\n", (unsigned long)pubSeq);
            int n = publishEvents();
            if (n > 0)
                Serial.printf("# MQTT: events published: %d, queued: %u\r\n",
                              n, (unsigned)uxQueueMessagesWaiting(qEvt));
        }

        SharedState s;
        if (sharedRead(s))
            displayShow(s, up, linkTestActive(), uxQueueMessagesWaiting(qEvt));

        if (++cycle % DIAG_EVERY_S == 0)
            printDiag(up);
    }
}

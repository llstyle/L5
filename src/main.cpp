// =====================================================================
//  L5–6. Технические средства защиты (на основе L3)
//  Строка риска T4 / R28: ложная команда снятия тревоги доходит до LED.
//    HW : аппаратный ГСЧ, HMAC-SHA256 на ускорителе SHA (mbedTLS)
//    SW : правдоподобие значения, единая функция выхода, журнал, TWDT
//    COM: команда 43 Б с счётчиком и HMAC, проверка в задаче связи
//
//  (L3) Многозадачная архитектура FreeRTOS и публикация данных по MQTT
//
//  Use case: домашнее Wi-Fi устройство обнаружения вмешательства.
//  Реальное железо: Heltec WiFi Kit 32 (ESP32 + OLED), ультразвуковой
//  дальномер HC-SR04 (Trig 13, Echo 14 через делитель), светодиод GPIO27,
//  кнопка PRG (GPIO0) – испытание потери связи.
//
//  Архитектура:
//    Таймер (60 мс) --ISR--> semSample --> [acqTask]  измерение + обработка
//         acqTask --mtxShared--> общее состояние --> [commTask] телеметрия
//         acqTask --qMeas--> [appTask] калибровка, 2 канала, события
//         appTask --qEvt--> [commTask] --MQTT--> Wi-Fi --> broker
//
//  Topic:  utm/si254/vereskul/tamper/{telemetry, event, status, security}
//          подписка: utm/si254/vereskul/tamper/cmd
// =====================================================================
#include <Arduino.h>
#include "config.h"
#include "ipc.h"
#include "net.h"
#include "tasks.h"
#include "output.h"
#include "watchdog.h"

static void halt(const char *msg)
{
    Serial.println(msg);
    for (;;)
        delay(1000);
}

void setup()
{
    Serial.begin(115200);
    delay(200);
    Serial.println();
    Serial.println("# L5-6: HC-SR04 tamper detection + authenticated commands (HMAC, counter, TWDT)");

    printResetReason();   // L5–6: причина последней перезагрузки
    outputBegin();        // L5–6: светодиод через единую функцию, безопасное состояние
    watchdogBegin();      // L5–6: TWDT со сбросом по истечении
    pinMode(LINK_TEST_PIN, INPUT_PULLUP);
    attachInterrupt(digitalPinToInterrupt(LINK_TEST_PIN), linkTestButtonIsr, FALLING);

    if (!ipcCreate())
        halt("# ERROR: failed to create semaphore/mutex/queues");

    Serial.printf("# topics: %s/{telemetry,event,status,security}, cmd %s, broker %s:%d\r\n",
                  TOPIC_PREFIX, TOPIC_CMD, MQTT_HOST, MQTT_PORT);
    Serial.printf("# queues: meas %d, evt %d, cmd %d; comm period %d ms; console: help\r\n",
                  MEAS_QUEUE_LEN, EVT_QUEUE_LEN, CMD_QUEUE_LEN, COMM_PERIOD_MS);

    bool ok =
        xTaskCreatePinnedToCore(acqTask, "acq", ACQ_STACK, nullptr, ACQ_PRIO, &hAcq, ACQ_CORE) == pdPASS &&
        xTaskCreatePinnedToCore(appTask, "app", APP_STACK, nullptr, APP_PRIO, &hApp, APP_CORE) == pdPASS &&
        xTaskCreatePinnedToCore(commTask, "comm", COMM_STACK, nullptr, COMM_PRIO, &hComm, COMM_CORE) == pdPASS;
    if (!ok)
        halt("# ERROR: failed to create tasks");

    // Таймер запускается последним, когда задача сбора уже ждёт семафор
    if (!sampleTimerStart())
        halt("# ERROR: failed to start timer");
}

void loop()
{
    vTaskDelete(nullptr);   // вся работа – в задачах FreeRTOS
}

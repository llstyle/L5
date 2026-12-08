// =====================================================================
//  L5–6. Сторожевой таймер задач и причина последнего сброса
// =====================================================================
#include "watchdog.h"
#include "config.h"
#include <esp_task_wdt.h>

static esp_reset_reason_t reason = ESP_RST_UNKNOWN;
static volatile bool hangRequested = false;

void watchdogBegin()
{
    // В Arduino-ESP32 2.x TWDT уже запущен ядром (следит за idle0) без
    // panic. Повторная инициализация меняет таймаут и включает сброс.
    esp_err_t rc = esp_task_wdt_init(WDT_TIMEOUT_S, true);
    Serial.printf("# WDT: task watchdog %d s, reset on expiry (%s)\r\n",
                  WDT_TIMEOUT_S, rc == ESP_OK ? "ok" : "init error");
}

void watchdogSubscribe()
{
    esp_err_t rc = esp_task_wdt_add(nullptr);   // nullptr – текущая задача
    Serial.printf("# WDT: acq task subscribed (%s)\r\n", rc == ESP_OK ? "ok" : "error");
}

void watchdogFeed()
{
    esp_task_wdt_reset();
}

const char *resetReasonName(esp_reset_reason_t r)
{
    switch (r)
    {
    case ESP_RST_POWERON: return "POWERON (power applied)";
    case ESP_RST_EXT: return "EXT (external pin)";
    case ESP_RST_SW: return "SW (esp_restart)";
    case ESP_RST_PANIC: return "PANIC (exception)";
    case ESP_RST_INT_WDT: return "INT_WDT (interrupt watchdog)";
    case ESP_RST_TASK_WDT: return "TASK_WDT (task watchdog)";
    case ESP_RST_WDT: return "WDT (other watchdog)";
    case ESP_RST_DEEPSLEEP: return "DEEPSLEEP";
    case ESP_RST_BROWNOUT: return "BROWNOUT";
    case ESP_RST_SDIO: return "SDIO";
    default: return "UNKNOWN";
    }
}

void printResetReason()
{
    reason = esp_reset_reason();
    Serial.printf("# BOOT: reset reason %d = %s\r\n", (int)reason, resetReasonName(reason));
    if (reason == ESP_RST_TASK_WDT)
        Serial.println("# BOOT: previous run was stopped by the task watchdog");
}

esp_reset_reason_t bootResetReason() { return reason; }

void watchdogRequestHang() { hangRequested = true; }
bool watchdogHangRequested() { return hangRequested; }

// =====================================================================
//  L5–6. Контроль выполнения: сторожевой таймер задач (TWDT)
//  Задача сбора подписана на TWDT и отмечается в каждом проходе цикла.
//  Если она не отметится за WDT_TIMEOUT_S, TWDT вызывает panic → сброс,
//  а при следующем запуске esp_reset_reason() = ESP_RST_TASK_WDT.
// =====================================================================
#pragma once
#include <Arduino.h>
#include <esp_system.h>

void watchdogBegin();            // setup(): таймаут и сброс по истечении
void watchdogSubscribe();        // из задачи сбора: подписать текущую задачу
void watchdogFeed();             // из цикла задачи сбора

esp_reset_reason_t bootResetReason();     // запомнена при запуске
const char *resetReasonName(esp_reset_reason_t r);
void printResetReason();                  // setup(): вывести причину сброса

// Испытание b: команда консоли 'b' просит задачу сбора зависнуть.
void watchdogRequestHang();
bool watchdogHangRequested();

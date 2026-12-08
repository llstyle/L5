// =====================================================================
//  L5–6. Встроенные блоки ESP32, управляемые из программы
//    • аппаратный генератор случайных чисел (esp_fill_random);
//      значения случайны только при активном источнике энтропии
//      (радиочасть Wi-Fi/BT включена), иначе функция отказывает;
//    • HMAC-SHA256 библиотекой mbedTLS, которая в сборке Arduino-ESP32
//      использует аппаратный ускоритель SHA (CONFIG_MBEDTLS_HARDWARE_SHA).
// =====================================================================
#pragma once
#include <Arduino.h>

bool hwEntropyActive();                       // Wi-Fi запущен → RNG с энтропией
bool hwRandomFill(uint8_t *buf, size_t len);  // false, если энтропии нет

// HMAC-SHA256(key, msg) → mac[32]. Возвращает время вычисления, мкс (<0 – ошибка).
int32_t hmacSha256(const uint8_t *key, size_t keyLen,
                   const uint8_t *msg, size_t msgLen, uint8_t mac[32]);

// Отпечаток ключа: первые 4 байта SHA-256(key) – для сверки с ПК.
uint32_t keyFingerprint(const uint8_t *key, size_t keyLen);

// Безопасное стирание буфера (компилятор не выбросит запись).
void secureZero(void *buf, size_t len);

// Средняя длительность HMAC по n повторам (команда консоли "speed").
void hmacBenchmark(const uint8_t *key, size_t keyLen, uint32_t n);

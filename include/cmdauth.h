// =====================================================================
//  L5–6. Аутентифицированные команды (коммуникация)
//
//  Формат (43 байта, целые big-endian):
//    смещение  0  node_id  4 B   идентификатор узла-получателя
//              4  counter  4 B   только возрастает, у каждой команды свой
//              8  cmd      1 B   код команды (CMD_MUTE / CMD_UNMUTE / CMD_LED_TEST)
//              9  value    2 B   параметр команды (секунды)
//             11  hmac    32 B   HMAC-SHA256(key, байты 0…10)
//
//  Проверка при получении (только в задаче связи), строго по порядку:
//    1 длина == 43 → 2 HMAC (сравнение без выхода при первом отличии)
//    → 3 counter > последнего принятого (хранится в NVS)
//    → 4 правдоподобие (node_id, код, диапазон значения)
//    → 5 outputApplyCommand() – единая функция изменения выхода.
//  Любой отказ – запись в журнал, выход не меняется.
// =====================================================================
#pragma once
#include <Arduino.h>

// Загрузить ключ и последний счётчик из NVS. Вызывать из задачи связи.
void securityBegin();

// Ключ: сохранить в NVS (счётчик сбрасывается в 0), сгенерировать на плате.
bool keyStoreFromHex(const char *hex);   // команда консоли "key <64 hex>"
bool keyGenerateOnDevice();              // команда консоли "keygen"
void keyInfo();                          // команда консоли "keyinfo"
bool keyLoaded();

// Сравнение за постоянное время: проходит все n байт всегда.
bool ctEqual(const uint8_t *a, const uint8_t *b, size_t n);

// Полная проверка одного сообщения и, если всё верно, выполнение.
// Возвращает true, если команда принята.
bool cmdProcess(const uint8_t *msg, size_t len);

void cmdBenchmark(uint32_t n);           // команда консоли "speed"

struct CmdStats
{
    uint32_t accepted;
    uint32_t rejected;
    uint32_t lastCounter;
    int32_t lastVerifyUs;
    int32_t lastHmacUs;
};
CmdStats cmdStats();

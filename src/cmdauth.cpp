// =====================================================================
//  L5–6. Проверка аутентифицированных команд, ключ и счётчик в NVS
//  Все функции вызываются только из задачи связи (ядро 0): NVS и
//  статистика не делятся с другими задачами, блокировки не нужны.
//  Задача сбора (ядро 1, приоритет 3) этой работой не задерживается.
// =====================================================================
#include "cmdauth.h"
#include "config.h"
#include "hwsec.h"
#include "journal.h"
#include "output.h"
#include <Preferences.h>
#include <esp_timer.h>

static Preferences nvs;                  // пространство "l56sec": key, ctr
static uint8_t key[CMD_KEY_LEN];         // копия ключа в RAM
static bool haveKey = false;
static uint32_t lastCounter = 0;         // последний принятый счётчик
static CmdStats stats = {};

static uint32_t be32(const uint8_t *p)
{
    return ((uint32_t)p[0] << 24) | ((uint32_t)p[1] << 16) | ((uint32_t)p[2] << 8) | p[3];
}
static uint16_t be16(const uint8_t *p) { return (uint16_t)((p[0] << 8) | p[1]); }

// ---------------------------------------------------------------------
//  Ключ и счётчик в энергонезависимой памяти
// ---------------------------------------------------------------------
void securityBegin()
{
    nvs.begin("l56sec", false);
    haveKey = nvs.getBytesLength("key") == CMD_KEY_LEN &&
              nvs.getBytes("key", key, CMD_KEY_LEN) == CMD_KEY_LEN;
    lastCounter = nvs.getUInt("ctr", 0);
    stats.lastCounter = lastCounter;
    if (haveKey)
        Serial.printf("# SEC: key loaded from NVS, fingerprint %08lX, last counter %lu\r\n",
                      (unsigned long)keyFingerprint(key, CMD_KEY_LEN), (unsigned long)lastCounter);
    else
        Serial.println("# SEC: NO KEY in NVS. Provision over USB: key <64 hex>  (all commands rejected)");
}

bool keyLoaded() { return haveKey; }

static bool keyStore(const uint8_t *k)
{
    if (nvs.putBytes("key", k, CMD_KEY_LEN) != CMD_KEY_LEN)
        return false;
    nvs.putUInt("ctr", 0);           // новый ключ – новая последовательность
    memcpy(key, k, CMD_KEY_LEN);
    haveKey = true;
    lastCounter = 0;
    stats.lastCounter = 0;
    Serial.printf("# SEC: key stored in NVS, fingerprint %08lX, counter reset to 0\r\n",
                  (unsigned long)keyFingerprint(key, CMD_KEY_LEN));
    return true;
}

static int hexVal(char c)
{
    if (c >= '0' && c <= '9') return c - '0';
    if (c >= 'a' && c <= 'f') return c - 'a' + 10;
    if (c >= 'A' && c <= 'F') return c - 'A' + 10;
    return -1;
}

bool keyStoreFromHex(const char *hex)
{
    uint8_t k[CMD_KEY_LEN];
    if (strlen(hex) != CMD_KEY_LEN * 2)
    {
        Serial.println("# SEC: key must be exactly 64 hex characters");
        return false;
    }
    for (int i = 0; i < CMD_KEY_LEN; ++i)
    {
        int hi = hexVal(hex[2 * i]), lo = hexVal(hex[2 * i + 1]);
        if (hi < 0 || lo < 0)
        {
            secureZero(k, sizeof(k));
            Serial.println("# SEC: invalid hex in key");
            return false;
        }
        k[i] = (uint8_t)((hi << 4) | lo);
    }
    bool ok = keyStore(k);
    secureZero(k, sizeof(k));        // временную копию стереть
    return ok;
}

bool keyGenerateOnDevice()
{
    uint8_t k[CMD_KEY_LEN];
    if (!hwRandomFill(k, sizeof(k)))
    {
        Serial.println("# SEC: entropy source not active (Wi-Fi off), key NOT generated");
        return false;
    }
    bool ok = keyStore(k);
    if (ok)
    {
        // Ключ выводится один раз, чтобы перенести его на ПК отправителя.
        Serial.print("# SEC: new key (copy to tools/key.hex, then clear the terminal): ");
        for (int i = 0; i < CMD_KEY_LEN; ++i)
            Serial.printf("%02x", k[i]);
        Serial.println();
    }
    secureZero(k, sizeof(k));
    return ok;
}

void keyInfo()
{
    if (haveKey)
        Serial.printf("# SEC: key fingerprint %08lX, last counter %lu, accepted %lu, rejected %lu\r\n",
                      (unsigned long)keyFingerprint(key, CMD_KEY_LEN), (unsigned long)lastCounter,
                      (unsigned long)stats.accepted, (unsigned long)stats.rejected);
    else
        Serial.println("# SEC: no key");
}

// ---------------------------------------------------------------------
//  Сравнение кода без выхода при первом отличии: время не зависит от
//  того, сколько байт совпало, поэтому подбор по времени невозможен.
// ---------------------------------------------------------------------
bool ctEqual(const uint8_t *a, const uint8_t *b, size_t n)
{
    volatile uint8_t diff = 0;
    for (size_t i = 0; i < n; ++i)
        diff |= a[i] ^ b[i];
    return diff == 0;
}

// Счётчик сохраняется в NVS до выполнения команды: после перезагрузки
// то же сообщение уже не будет «новым».
static bool counterCommit(uint32_t ctr)
{
    if (nvs.putUInt("ctr", ctr) != sizeof(uint32_t))
        return false;
    lastCounter = ctr;
    stats.lastCounter = ctr;
    return true;
}

// Правдоподобие команды: адресат, известный код, допустимое значение
static RejectReason checkPlausible(uint32_t node, uint8_t cmd, uint16_t value, bool &ok)
{
    ok = false;
    if (node != CMD_NODE_ID)
        return REJ_NODE;
    switch (cmd)
    {
    case CMD_MUTE:
        if (value < 1 || value > MUTE_MAX_S) return REJ_VALUE;
        break;
    case CMD_UNMUTE:
        if (value != 0) return REJ_VALUE;
        break;
    case CMD_LED_TEST:
        if (value < 1 || value > LED_TEST_MAX_S) return REJ_VALUE;
        break;
    default:
        return REJ_CMD;
    }
    ok = true;
    return REJ_VALUE; // не используется при ok == true
}

static bool reject(RejectReason r, uint32_t detail, int64_t t0)
{
    stats.rejected++;
    stats.lastVerifyUs = (int32_t)(esp_timer_get_time() - t0);
    journalReject(SRC_CMD, r, detail);
    Serial.printf("# CMD: REJECTED (%s), verify %ld us, output unchanged\r\n",
                  rejectName(r), (long)stats.lastVerifyUs);
    return false;
}

// ---------------------------------------------------------------------
//  Проверка одного сообщения по порядку из задания
// ---------------------------------------------------------------------
bool cmdProcess(const uint8_t *msg, size_t len)
{
    int64_t t0 = esp_timer_get_time();

    // 1. Длина
    if (len != CMD_MSG_LEN)
        return reject(REJ_LENGTH, (uint32_t)len, t0);
    if (!haveKey)
        return reject(REJ_NO_KEY, 0, t0);

    uint32_t node = be32(msg + 0);
    uint32_t ctr = be32(msg + 4);
    uint8_t cmd = msg[8];
    uint16_t value = be16(msg + 9);

    // 2. Код аутентификации по всем полям
    uint8_t mac[CMD_MAC_LEN];
    stats.lastHmacUs = hmacSha256(key, CMD_KEY_LEN, msg, CMD_BODY_LEN, mac);
    bool macOk = stats.lastHmacUs >= 0 && ctEqual(mac, msg + CMD_BODY_LEN, CMD_MAC_LEN);
    secureZero(mac, sizeof(mac));
    if (!macOk)
        return reject(REJ_MAC, ctr, t0);

    // 3. Счётчик: строго больше последнего принятого (повтор отклоняется)
    if (ctr <= lastCounter)
        return reject(REJ_COUNTER, ctr, t0);
    if (!counterCommit(ctr))
        return reject(REJ_COUNTER, 0xFFFFFFFFUL, t0); // NVS не записан – не выполнять

    // 4. Правдоподобие команды
    bool plausible;
    RejectReason why = checkPlausible(node, cmd, value, plausible);
    if (!plausible)
        return reject(why, why == REJ_NODE ? node : (uint32_t)value, t0);

    stats.lastVerifyUs = (int32_t)(esp_timer_get_time() - t0);
    stats.accepted++;
    Serial.printf("# CMD: ACCEPTED ctr=%lu cmd=0x%02X value=%u, verify %ld us (hmac %ld us)\r\n",
                  (unsigned long)ctr, cmd, value, (long)stats.lastVerifyUs, (long)stats.lastHmacUs);

    // 5. Единственный путь команды к выходу
    outputApplyCommand(cmd, value);
    return true;
}

void cmdBenchmark(uint32_t n)
{
    if (!haveKey)
    {
        Serial.println("# SPEED: no key");
        return;
    }
    hmacBenchmark(key, CMD_KEY_LEN, n);
}

CmdStats cmdStats() { return stats; }

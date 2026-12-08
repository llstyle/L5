// =====================================================================
//  L5–6. Аппаратный ГСЧ и HMAC-SHA256 (mbedTLS → ускоритель SHA)
// =====================================================================
#include "hwsec.h"
#include <WiFi.h>
#include <esp_system.h>
#include <esp_timer.h>
#include "mbedtls/md.h"
#include "mbedtls/platform_util.h"

// Источник энтропии ГСЧ ESP32 – шум радиочасти. Пока Wi-Fi не запущен,
// esp_random() выдаёт псевдослучайные значения, непригодные для ключей.
bool hwEntropyActive()
{
    return WiFi.getMode() != WIFI_MODE_NULL;
}

bool hwRandomFill(uint8_t *buf, size_t len)
{
    if (!hwEntropyActive())
        return false;
    esp_fill_random(buf, len);   // аппаратный ГСЧ, не rand() и не время
    return true;
}

int32_t hmacSha256(const uint8_t *key, size_t keyLen,
                   const uint8_t *msg, size_t msgLen, uint8_t mac[32])
{
    const mbedtls_md_info_t *md = mbedtls_md_info_from_type(MBEDTLS_MD_SHA256);
    int64_t t0 = esp_timer_get_time();
    int rc = mbedtls_md_hmac(md, key, keyLen, msg, msgLen, mac);
    int64_t t1 = esp_timer_get_time();
    return rc == 0 ? (int32_t)(t1 - t0) : -1;
}

uint32_t keyFingerprint(const uint8_t *key, size_t keyLen)
{
    uint8_t h[32];
    const mbedtls_md_info_t *md = mbedtls_md_info_from_type(MBEDTLS_MD_SHA256);
    if (mbedtls_md(md, key, keyLen, h) != 0)
        return 0;
    uint32_t fp = ((uint32_t)h[0] << 24) | ((uint32_t)h[1] << 16) | ((uint32_t)h[2] << 8) | h[3];
    secureZero(h, sizeof(h));
    return fp;
}

void secureZero(void *buf, size_t len)
{
    mbedtls_platform_zeroize(buf, len);
}

void hmacBenchmark(const uint8_t *key, size_t keyLen, uint32_t n)
{
    uint8_t msg[11] = {0};
    uint8_t mac[32];
    hwRandomFill(msg, sizeof(msg));
    int64_t t0 = esp_timer_get_time();
    int32_t minUs = INT32_MAX, maxUs = 0;
    for (uint32_t i = 0; i < n; ++i)
    {
        msg[4] = (uint8_t)i;
        int32_t us = hmacSha256(key, keyLen, msg, sizeof(msg), mac);
        if (us < minUs) minUs = us;
        if (us > maxUs) maxUs = us;
    }
    int64_t t1 = esp_timer_get_time();
    secureZero(mac, sizeof(mac));
    Serial.printf("# SPEED: HMAC-SHA256 over 11 B, n=%lu: avg %.1f us, min %ld us, max %ld us\r\n",
                  (unsigned long)n, (double)(t1 - t0) / n, (long)minUs, (long)maxUs);
}

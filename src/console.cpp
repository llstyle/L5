// =====================================================================
//  L5–6. Консоль по USB
// =====================================================================
#include <Arduino.h>
#include "console.h"
#include "config.h"
#include "net.h"
#include "cmdauth.h"
#include "hwsec.h"
#include "journal.h"
#include "watchdog.h"
#include "tasks.h"

static char line[96];
static size_t lineLen = 0;

static void help()
{
    Serial.println("# CONSOLE: keys w m b | lines: key <64hex>, keygen, keyinfo, inj <cm>, speed, log, help");
}

static void execLine(char *s)
{
    if (strncmp(s, "key ", 4) == 0)
    {
        Serial.println("> key ****");          // ключ не повторяется в выводе
        keyStoreFromHex(s + 4);
    }
    else if (strcmp(s, "keygen") == 0)
        keyGenerateOnDevice();
    else if (strcmp(s, "keyinfo") == 0)
        keyInfo();
    else if (strncmp(s, "inj ", 4) == 0)
    {
        float cm = atof(s + 4);
        Serial.printf("> inj %.1f\r\n", cm);
        acqInject(cm);
    }
    else if (strcmp(s, "speed") == 0)
        cmdBenchmark(1000);
    else if (strcmp(s, "log") == 0)
        journalPrint();
    else if (strcmp(s, "help") == 0)
        help();
    else
    {
        Serial.printf("> %s : unknown command\r\n", s);
        help();
    }
}

void consolePoll()
{
    while (Serial.available())
    {
        char c = (char)Serial.read();
        if (c == '\r' || c == '\n')
        {
            if (lineLen > 0)
            {
                line[lineLen] = 0;
                execLine(line);
                secureZero(line, sizeof(line));   // в строке мог быть ключ
                lineLen = 0;
            }
            continue;
        }
        // Одиночные клавиши – только в начале строки
        if (lineLen == 0 && (c == 'w' || c == 'm'))
        {
            if (!linkTestActive())
                linkTestStart(c, LINK_TEST_MS);
            continue;
        }
        if (lineLen == 0 && c == 'b')
        {
            Serial.println("# WDT TEST: request to block acq loop");
            watchdogRequestHang();
            continue;
        }
        if (lineLen < sizeof(line) - 1)
            line[lineLen++] = c;
    }
}

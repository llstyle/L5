// =====================================================================
//  L5–6. Единая функция изменения выхода
//  Состояние решения общее для двух ядер (приложение – ядро 1,
//  связь – ядро 0), поэтому защищено критической секцией.
// =====================================================================
#include "output.h"
#include "config.h"

static portMUX_TYPE outMux = portMUX_INITIALIZER_UNLOCKED;
static bool alarmOn = false;      // тревога от обнаружения вмешательства
static bool muted = false;        // заглушено командой MUTE
static uint32_t muteUntilMs = 0;
static bool testOn = false;       // проверка лампы командой LED_TEST
static uint32_t testUntilMs = 0;
static bool ledOn = false;        // текущее состояние вывода

// ---------------------------------------------------------------------
//  ЕДИНСТВЕННОЕ место, где меняется вывод LED_PIN.
//  Вызывается под outMux; digitalWrite – запись в регистр GPIO.
// ---------------------------------------------------------------------
static bool setOutput(bool on)
{
    if (on == ledOn)
        return false;
    digitalWrite(LED_PIN, on ? HIGH : LOW);
    ledOn = on;
    return true;
}

// Пересчитать решение по текущим входам (под outMux)
static bool evaluateLocked(uint32_t now)
{
    if (muted && (int32_t)(now - muteUntilMs) >= 0)
        muted = false;
    if (testOn && (int32_t)(now - testUntilMs) >= 0)
        testOn = false;
    return setOutput((alarmOn && !muted) || testOn);
}

void outputBegin()
{
    pinMode(LED_PIN, OUTPUT);
    portENTER_CRITICAL(&outMux);
    ledOn = true;          // заставить setOutput записать LOW
    setOutput(false);      // безопасное состояние при запуске
    portEXIT_CRITICAL(&outMux);
}

void outputSetAlarm(bool alarm)
{
    portENTER_CRITICAL(&outMux);
    alarmOn = alarm;
    evaluateLocked(millis());
    portEXIT_CRITICAL(&outMux);
}

void outputTick()
{
    uint32_t now = millis();
    portENTER_CRITICAL(&outMux);
    bool wasMuted = muted, wasTest = testOn;
    bool changed = evaluateLocked(now);
    bool muteEnded = wasMuted && !muted, testEnded = wasTest && !testOn;
    bool led = ledOn;
    portEXIT_CRITICAL(&outMux);
    if (muteEnded)
        Serial.println("# OUTPUT: mute expired");
    if (testEnded)
        Serial.println("# OUTPUT: lamp test finished");
    if (changed)
        Serial.printf("# OUTPUT: LED %s\r\n", led ? "ON" : "OFF");
}

void outputApplyCommand(uint8_t cmd, uint16_t value)
{
    uint32_t now = millis();
    portENTER_CRITICAL(&outMux);
    switch (cmd)
    {
    case CMD_MUTE:
        muted = true;
        muteUntilMs = now + (uint32_t)value * 1000UL;
        break;
    case CMD_UNMUTE:
        muted = false;
        break;
    case CMD_LED_TEST:
        testOn = true;
        testUntilMs = now + (uint32_t)value * 1000UL;
        break;
    }
    evaluateLocked(now);
    bool led = ledOn, m = muted;
    portEXIT_CRITICAL(&outMux);
    Serial.printf("# OUTPUT: command 0x%02X value=%u applied -> LED %s, muted=%d\r\n",
                  cmd, value, led ? "ON" : "OFF", m ? 1 : 0);
}

bool outputMuted()
{
    portENTER_CRITICAL(&outMux);
    bool m = muted;
    portEXIT_CRITICAL(&outMux);
    return m;
}

bool outputLedState()
{
    portENTER_CRITICAL(&outMux);
    bool l = ledOn;
    portEXIT_CRITICAL(&outMux);
    return l;
}

// =====================================================================
//  Обработка сигнала из L2: проверка достоверности, медиана, скользящее среднее
//  (значения в миллиметрах, целые)
// =====================================================================
#pragma once
#include <Arduino.h>
#include "config.h"
#include "types.h"

struct MedianFilter
{
    int32_t buf[MEDIAN_WINDOW];
    uint8_t idx;
    uint8_t count;
};

struct MovingAverage
{
    int32_t buf[AVG_WINDOW];
    int32_t sum;
    uint8_t idx;
    uint8_t count;
};

bool checkSample(float cm);                  // эхо есть и в рабочем диапазоне 2…400 см
void medianInit(MedianFilter &f);
int32_t medianFilter(MedianFilter &f, int32_t x);
void avgInit(MovingAverage &f);
float movingAverage(MovingAverage &f, int32_t x);

// ---------------------------------------------------------------------
//  L5–6. Проверка правдоподобия (диапазон и скорость изменения)
//  Решение при недопустимом значении: отсчёт помечается ok = 0, в
//  обработку не идёт (подставляется последний достоверный), причина
//  пишется в журнал. Серия из NO_ECHO_ALARM недостоверных отсчётов
//  подряд включает тревогу «нет эха» – безопасное состояние.
//  Скачок больше PLAUS_STEP_CM принимается, только если следующий
//  отсчёт его подтверждает: появление руки – да, одиночный выброс – нет.
// ---------------------------------------------------------------------
enum PlausResult : uint8_t
{
    PL_OK = 0,      // принят
    PL_NO_ECHO,     // эха нет (−1): не журналируется, как в L3
    PL_RANGE,       // вне 2…400 см
    PL_PENDING,     // скачок ждёт подтверждения следующим отсчётом
};

struct Plausibility
{
    float lastGood;     // последний принятый отсчёт, −1 – ещё нет
    bool pending;       // есть неподтверждённый скачок
    float candidate;    // его значение
    bool inRangeFault;  // идёт серия «вне диапазона» (журналируется её начало)
};

void plausInit(Plausibility &p);
PlausResult plausCheck(Plausibility &p, float raw);

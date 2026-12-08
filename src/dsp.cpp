// =====================================================================
//  Обработка сигнала: медиана и скользящее среднее из L2 без изменений
// =====================================================================
#include "dsp.h"

// Проверка достоверности: −1 (нет эха) и значения вне рабочего
// диапазона датчика физически недостоверны.
bool checkSample(float cm)
{
    return cm >= VALID_MIN_CM && cm <= VALID_MAX_CM;
}

void medianInit(MedianFilter &f)
{
    f.idx = 0;
    f.count = 0;
    for (int i = 0; i < MEDIAN_WINDOW; ++i)
        f.buf[i] = 0;
}

int32_t medianFilter(MedianFilter &f, int32_t x)
{
    f.buf[f.idx] = x;
    f.idx = (f.idx + 1) % MEDIAN_WINDOW;
    if (f.count < MEDIAN_WINDOW)
        f.count++;

    int32_t tmp[MEDIAN_WINDOW];
    for (int i = 0; i < f.count; ++i)
        tmp[i] = f.buf[i];
    for (int i = 1; i < f.count; ++i)
    {
        int32_t key = tmp[i];
        int j = i - 1;
        while (j >= 0 && tmp[j] > key)
        {
            tmp[j + 1] = tmp[j];
            --j;
        }
        tmp[j + 1] = key;
    }
    return tmp[f.count / 2];
}

void avgInit(MovingAverage &f)
{
    f.sum = 0;
    f.idx = 0;
    f.count = 0;
    for (int i = 0; i < AVG_WINDOW; ++i)
        f.buf[i] = 0;
}

float movingAverage(MovingAverage &f, int32_t x)
{
    f.sum -= f.buf[f.idx];
    f.buf[f.idx] = x;
    f.sum += x;
    f.idx = (f.idx + 1) % AVG_WINDOW;
    if (f.count < AVG_WINDOW)
        f.count++;
    return (float)f.sum / (float)f.count;
}


// =====================================================================
//  L5–6. Проверка правдоподобия обработанного значения
// =====================================================================
#include "journal.h"

void plausInit(Plausibility &p)
{
    p.lastGood = -1.0f;
    p.pending = false;
    p.candidate = 0;
    p.inRangeFault = false;
}

PlausResult plausCheck(Plausibility &p, float raw)
{
    if (raw < 0)
        return PL_NO_ECHO;

    // 1. Диапазон: в журнал – только начало серии, чтобы не засорять его
    if (!checkSample(raw))
    {
        if (!p.inRangeFault)
            journalReject(SRC_SENSOR, REJ_RANGE, (uint32_t)(raw * 10.0f));
        p.inRangeFault = true;
        return PL_RANGE;
    }
    p.inRangeFault = false;

    // Первый достоверный отсчёт – опоры для скорости ещё нет
    if (p.lastGood < 0)
    {
        p.lastGood = raw;
        return PL_OK;
    }

    // 2. Скорость изменения
    bool step = fabsf(raw - p.lastGood) > PLAUS_STEP_CM;
    if (p.pending)
    {
        if (fabsf(raw - p.candidate) <= PLAUS_CONFIRM_CM)
        {
            // Скачок подтверждён вторым отсчётом – это реальное изменение
            p.pending = false;
            p.lastGood = raw;
            return PL_OK;
        }
        // Прошлый скачок не подтвердился: это был выброс
        journalReject(SRC_SENSOR, REJ_RATE, (uint32_t)(p.candidate * 10.0f));
        p.pending = false;
    }
    if (step)
    {
        p.pending = true;
        p.candidate = raw;
        return PL_PENDING;
    }
    p.lastGood = raw;
    return PL_OK;
}

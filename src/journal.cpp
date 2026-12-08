// =====================================================================
//  L5–6. Журнал отклонений: кольцевой буфер под критической секцией
//  (пишут задача сбора на ядре 1 и задача связи на ядре 0).
// =====================================================================
#include "journal.h"
#include "config.h"
#include "net.h"

static JournalEntry ring[JOURNAL_LEN];
static uint32_t total = 0;   // записано всего
static uint32_t sent = 0;    // опубликовано (номер следующей к отправке)
static portMUX_TYPE jMux = portMUX_INITIALIZER_UNLOCKED;

const char *rejectName(RejectReason r)
{
    switch (r)
    {
    case REJ_LENGTH: return "length";
    case REJ_NO_KEY: return "no_key";
    case REJ_MAC: return "hmac";
    case REJ_COUNTER: return "counter";
    case REJ_NODE: return "node_id";
    case REJ_CMD: return "cmd";
    case REJ_VALUE: return "value";
    case REJ_QUEUE_FULL: return "queue_full";
    case REJ_RANGE: return "range";
    case REJ_RATE: return "rate";
    }
    return "?";
}

static const char *srcName(RejectSrc s) { return s == SRC_CMD ? "cmd" : "sensor"; }

static void printEntry(const JournalEntry &e)
{
    Serial.printf("# REJECT #%lu t=%lu ms utc=%lu src=%s reason=%s detail=%lu\r\n",
                  (unsigned long)e.n, (unsigned long)e.tMs, (unsigned long)e.epoch,
                  srcName(e.src), rejectName(e.reason), (unsigned long)e.detail);
}

void journalReject(RejectSrc src, RejectReason reason, uint32_t detail)
{
    JournalEntry e;
    e.tMs = millis();
    e.epoch = epochNow();
    e.src = src;
    e.reason = reason;
    e.detail = detail;

    portENTER_CRITICAL(&jMux);
    e.n = total;
    ring[total % JOURNAL_LEN] = e;
    total++;
    if (total - sent > JOURNAL_LEN)   // неотправленные вытеснены: сдвинуть
        sent = total - JOURNAL_LEN;
    portEXIT_CRITICAL(&jMux);

    printEntry(e);   // вывод вне критической секции
}

bool journalNextUnsent(JournalEntry &out)
{
    bool ok = false;
    portENTER_CRITICAL(&jMux);
    if (sent < total)
    {
        out = ring[sent % JOURNAL_LEN];
        sent++;
        ok = true;
    }
    portEXIT_CRITICAL(&jMux);
    return ok;
}

void journalUnsentBack()
{
    portENTER_CRITICAL(&jMux);
    if (sent > 0 && total - (sent - 1) <= JOURNAL_LEN)
        sent--;
    portEXIT_CRITICAL(&jMux);
}

uint32_t journalTotal()
{
    portENTER_CRITICAL(&jMux);
    uint32_t t = total;
    portEXIT_CRITICAL(&jMux);
    return t;
}

void journalPrint()
{
    JournalEntry copy[JOURNAL_LEN];
    uint32_t t, first;
    portENTER_CRITICAL(&jMux);
    t = total;
    first = (t > JOURNAL_LEN) ? t - JOURNAL_LEN : 0;
    for (uint32_t i = first; i < t; ++i)
        copy[i - first] = ring[i % JOURNAL_LEN];
    portEXIT_CRITICAL(&jMux);

    Serial.printf("# JOURNAL: %lu rejections total, last %lu:\r\n",
                  (unsigned long)t, (unsigned long)(t - first));
    for (uint32_t i = 0; i < t - first; ++i)
        printEntry(copy[i]);
}

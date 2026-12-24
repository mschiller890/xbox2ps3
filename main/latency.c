#include "latency.h"
#include <string.h>
#include "esp_timer.h"
#include "freertos/FreeRTOS.h"

typedef struct { int64_t second; latency_stat_t metric[LAT_METRICS]; } bucket_t;
static bucket_t s_bucket[5];
static latency_snapshot_t s;
static int64_t s_previous_rx, s_previous_tx, s_previous_handoff, s_pending_at;
static portMUX_TYPE s_lock = portMUX_INITIALIZER_UNLOCKED;

static void sample_locked(latency_metric_t m, int64_t us, int64_t now)
{
    if (us < 0) return;
    int64_t second = now / 1000000;
    bucket_t *b = &s_bucket[second % 5];
    if (b->second != second) { memset(b, 0, sizeof(*b)); b->second = second; }
    latency_stat_t *p = &b->metric[m];
    p->sum += us; p->count++;
    if (us > p->max) p->max = us > UINT32_MAX ? UINT32_MAX : us;
}
void latency_sample(latency_metric_t m, int64_t us)
{
    int64_t now = esp_timer_get_time();
    portENTER_CRITICAL(&s_lock); sample_locked(m, us, now); portEXIT_CRITICAL(&s_lock);
}
void latency_rx(int64_t at)
{
    portENTER_CRITICAL(&s_lock);
    s.received++; s.last_rx_us = at;
    if (s_previous_rx) sample_locked(LAT_RX_INTERVAL, at - s_previous_rx, at);
    s_previous_rx = at;
    portEXIT_CRITICAL(&s_lock);
}
void latency_stages(int64_t parsed, int64_t updated)
{
    portENTER_CRITICAL(&s_lock); s.parsed_us = parsed; s.updated_us = updated; portEXIT_CRITICAL(&s_lock);
}
void latency_built(int64_t at)
{
    portENTER_CRITICAL(&s_lock); s.built_us = at; portEXIT_CRITICAL(&s_lock);
}
bool latency_begin_send(int64_t at, bool bounded)
{
    portENTER_CRITICAL(&s_lock);
    if (bounded && s.pending) { portEXIT_CRITICAL(&s_lock); return false; }
    if (!s.pending) s_pending_at = at;
    s.pending++; s.submitted++; s.submitted_us = at;
    if (s.pending > s.pending_max) s.pending_max = s.pending;
    if (s_previous_tx) sample_locked(LAT_SUBMIT_INTERVAL, at - s_previous_tx, at);
    s_previous_tx = at;
    portEXIT_CRITICAL(&s_lock);
    return true;
}
void latency_send_failed(void)
{
    portENTER_CRITICAL(&s_lock);
    s.failures++; if (s.pending) s.pending--;
    portEXIT_CRITICAL(&s_lock);
}
void latency_handoff(uint16_t count)
{
    int64_t now = esp_timer_get_time();
    portENTER_CRITICAL(&s_lock);
    s.handed_off += count; s.handoff_us = now;
    if (s_previous_handoff && count == 1)
        sample_locked(LAT_TX_INTERVAL, now - s_previous_handoff, now);
    s_previous_handoff = now;
    /* Correlation is exact only with one outstanding submission. */
    if (s.pending == 1 && count == 1) sample_locked(LAT_STACK, now - s_pending_at, now);
    s.pending = count > s.pending ? 0 : s.pending - count;
    portEXIT_CRITICAL(&s_lock);
}
void latency_link_reset(void)
{
    portENTER_CRITICAL(&s_lock);
    s.dropped += s.pending; s.pending = 0;
    s_previous_rx = s_previous_tx = s_previous_handoff = 0;
    portEXIT_CRITICAL(&s_lock);
}
void latency_coalesced(void)
{
    portENTER_CRITICAL(&s_lock); s.coalesced++; portEXIT_CRITICAL(&s_lock);
}
void latency_edge_overflow(void)
{
    portENTER_CRITICAL(&s_lock); s.edge_overflows++; s.dropped++; portEXIT_CRITICAL(&s_lock);
}
void latency_get(latency_snapshot_t *out)
{
    int64_t second = esp_timer_get_time() / 1000000;
    portENTER_CRITICAL(&s_lock);
    *out = s;
    for (unsigned i = 0; i < 5; i++) {
        if (second - s_bucket[i].second >= 5 || second < s_bucket[i].second) continue;
        for (unsigned m = 0; m < LAT_METRICS; m++) {
            latency_stat_t p = s_bucket[i].metric[m];
            out->metric[m].sum += p.sum; out->metric[m].count += p.count;
            if (p.max > out->metric[m].max) out->metric[m].max = p.max;
        }
    }
    portEXIT_CRITICAL(&s_lock);
}
void latency_reset(void)
{
    portENTER_CRITICAL(&s_lock);
    /* Keep outstanding work/correlation intact when resetting diagnostics. */
    uint32_t pending = s.pending;
    int64_t submitted_us = s.submitted_us;
    memset(&s, 0, sizeof(s)); memset(s_bucket, 0, sizeof(s_bucket));
    s.pending = s.pending_max = pending;
    if (pending) s.submitted_us = submitted_us;
    s_previous_rx = s_previous_tx = s_previous_handoff = 0;
    portEXIT_CRITICAL(&s_lock);
}

void latency_get_tx_state(latency_tx_state_t *out)
{
    portENTER_CRITICAL(&s_lock);
    out->pending = s.pending;
    out->submitted_us = s.submitted_us;
    portEXIT_CRITICAL(&s_lock);
}
void latency_record_input(int64_t received, int64_t parsed, int64_t updated, unsigned replacement)
{
    portENTER_CRITICAL(&s_lock);
    s.received++; s.last_rx_us = received;
    s.parsed_us = parsed; s.updated_us = updated;
    if (s_previous_rx) sample_locked(LAT_RX_INTERVAL, received - s_previous_rx, updated);
    s_previous_rx = received;
    sample_locked(LAT_PARSE, parsed - received, updated);
    sample_locked(LAT_UPDATE, updated - parsed, updated);
    if (replacement == 1) s.coalesced++;
    if (replacement == 2) { s.edge_overflows++; s.dropped++; }
    portEXIT_CRITICAL(&s_lock);
}
void latency_suppressed(void)
{
    portENTER_CRITICAL(&s_lock); s.suppressed++; portEXIT_CRITICAL(&s_lock);
}

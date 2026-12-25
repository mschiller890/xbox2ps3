#pragma once
#include <stdbool.h>
#include <stdint.h>

/* Five one-second buckets: bounded storage, no logging in the data path. */
typedef enum {
    LAT_RX_INTERVAL, LAT_PARSE, LAT_UPDATE, LAT_BUILD, LAT_API,
    LAT_RX_SUBMIT, LAT_STACK, LAT_TX_INTERVAL, LAT_SUBMIT_INTERVAL, LAT_RX_HANDOFF,
    LAT_ACL_BUSY, LAT_METRICS
} latency_metric_t;
typedef struct { uint64_t sum; uint32_t count, max; } latency_stat_t;
typedef struct {
    latency_stat_t metric[LAT_METRICS];
    uint32_t received, submitted, handed_off, coalesced, dropped, failures;
    uint32_t pending, pending_max, edge_overflows, suppressed;
    int64_t last_rx_us, parsed_us, updated_us, built_us, submitted_us, handoff_us;
} latency_snapshot_t;
typedef struct { uint32_t pending; int64_t submitted_us; } latency_tx_state_t;
void latency_get_tx_state(latency_tx_state_t *out);
void latency_record_input(int64_t received, int64_t parsed, int64_t updated, unsigned replacement);
void latency_suppressed(void);
void latency_rx(int64_t at);
void latency_sample(latency_metric_t metric, int64_t us);
void latency_stages(int64_t parsed, int64_t updated);
void latency_built(int64_t at);
bool latency_begin_send(int64_t at, bool bounded);
void latency_send_failed(void);
void latency_handoff(uint16_t count);
void latency_link_reset(void);
void latency_coalesced(void);
void latency_edge_overflow(void);
void latency_get(latency_snapshot_t *out);
void latency_reset(void);
static inline uint32_t latency_avg(const latency_snapshot_t *s, latency_metric_t m)
{
    return s->metric[m].count ? s->metric[m].sum / s->metric[m].count : 0;
}

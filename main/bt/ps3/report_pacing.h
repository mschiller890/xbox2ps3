#pragma once
#include <stdbool.h>
#include <stdint.h>
#include <string.h>

#define REPORT_PACER_BYTES 49
/* Fresh input can use the free TX slot immediately. Fixed-rate experiments
 * and unbounded mode retain their interval so they cannot flood Bluedroid. */
static inline bool report_schedule_due(int64_t now, int64_t last_submit,
                                       uint32_t period_ms, bool fresh,
                                       bool bounded, bool changes_only)
{
    return (fresh && bounded && changes_only) ||
           now - last_submit >= (int64_t)period_ms * 1000;
}

typedef struct {
    uint8_t last[REPORT_PACER_BYTES];
    int64_t accepted_us;
    unsigned startup_reports;
    bool valid;
} report_pacer_t;

/* Compare the complete wire report, not struct padding. Startup and every
 * digital edge bypass duplicate suppression. Unchanged input gets a heartbeat. */
static inline bool report_pacer_due(const report_pacer_t *p, const uint8_t *report,
                                    int64_t now, bool edge, bool changes_only,
                                    bool retry, uint32_t heartbeat_ms)
{
    return !changes_only || !p->valid || p->startup_reports < 3 || edge || retry ||
           memcmp(p->last, report, REPORT_PACER_BYTES) != 0 ||
           now - p->accepted_us >= (int64_t)heartbeat_ms * 1000;
}
static inline void report_pacer_accepted(report_pacer_t *p, const uint8_t *report,
                                        int64_t now)
{
    memcpy(p->last, report, REPORT_PACER_BYTES);
    p->accepted_us = now;
    p->valid = true;
    if (p->startup_reports < 3) p->startup_reports++;
}

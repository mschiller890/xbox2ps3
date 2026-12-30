/* Decode with the actual pinned SDK type, never a guessed configuration ABI. */
#include "latency_trace.h"
#if CONFIG_BRIDGE_LATENCY_TRACE
#include "stack/l2c_api.h"
#include "esp_timer.h"
void trace_l2cap_config(uint16_t cid, const void *opaque, unsigned direction)
{
    const tL2CAP_CFG_INFO *cfg = opaque;
    if (!cfg) return;
    int64_t now = esp_timer_get_time();
    trace_event(TRACE_L2CAP_CONFIG, now,
                ((uint32_t)cid << 16) | (direction << 12) |
                ((unsigned)cfg->qos_present << 11) | (direction==2 ? cfg->result : 0));
    if (cfg->qos_present) {
        trace_event(TRACE_L2CAP_LATENCY, now, cfg->qos.latency);
        trace_event(TRACE_L2CAP_RATE, now, cfg->qos.token_rate);
    }
}
#else
void trace_l2cap_config(uint16_t cid, const void *opaque, unsigned direction)
{ (void)cid; (void)opaque; (void)direction; }
#endif

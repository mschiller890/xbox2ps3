#pragma once
#include <stdint.h>
#include "sdkconfig.h"
enum { TRACE_RX, TRACE_SOURCE, TRACE_SEND, TRACE_DONE, TRACE_OPEN, TRACE_CLOSE,
       TRACE_GET, TRACE_SET, TRACE_CONGESTION, TRACE_MODE, TRACE_QOS, TRACE_REGISTER,
       TRACE_HANDOFF, TRACE_FAILURE, TRACE_REGISTER_RETURN, TRACE_QOS_LATENCY, TRACE_QOS_RATE, TRACE_POLICY, TRACE_L2CAP_CONFIG, TRACE_L2CAP_LATENCY, TRACE_L2CAP_RATE };
#ifdef CONFIG_BRIDGE_LATENCY_TRACE
void trace_event(unsigned kind, int64_t at, uint32_t value);
#else
#define trace_event(kind, at, value) ((void)0)
#endif

/* External anchor retains the public API wrappers in debug-disabled links. */
void trace_init(void);

void trace_l2cap_config(uint16_t cid, const void *cfg, unsigned direction);

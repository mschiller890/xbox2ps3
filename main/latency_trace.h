#pragma once
#include <stddef.h>
#include <stdint.h>
#include "sdkconfig.h"
enum { TRACE_RX, TRACE_SOURCE, TRACE_SEND, TRACE_DONE, TRACE_OPEN, TRACE_CLOSE,
       TRACE_GET, TRACE_SET, TRACE_CONGESTION, TRACE_MODE, TRACE_QOS, TRACE_REGISTER,
       TRACE_HANDOFF, TRACE_FAILURE, TRACE_REGISTER_RETURN, TRACE_QOS_LATENCY, TRACE_QOS_RATE, TRACE_POLICY, TRACE_L2CAP_CONFIG, TRACE_L2CAP_LATENCY, TRACE_L2CAP_RATE };
#ifdef CONFIG_BRIDGE_LATENCY_TRACE
void trace_event(unsigned kind, int64_t at, uint32_t value);
void trace_send_event(int64_t at, uint32_t value, const uint8_t *data, size_t len);
#if CONFIG_BRIDGE_LATENCY_STICK_LOG
void trace_stick_sample(int64_t at, int64_t received_us,
                        uint8_t lx, uint8_t ly, uint8_t rx, uint8_t ry,
                        uint8_t sent);
void trace_stick_mark_sent(int64_t at);
#else
#define trace_stick_sample(at, received_us, lx, ly, rx, ry, sent) ((void)0)
#define trace_stick_mark_sent(at) ((void)0)
#endif
#else
#define trace_event(kind, at, value) ((void)0)
#define trace_send_event(at, value, data, len) ((void)0)
#define trace_stick_sample(at, received_us, lx, ly, rx, ry, sent) ((void)0)
#define trace_stick_mark_sent(at) ((void)0)
#endif

/* External anchor retains the public API wrappers in debug-disabled links. */
void trace_init(void);

void trace_l2cap_config(uint16_t cid, const void *cfg, unsigned direction);

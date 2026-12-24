#pragma once
#ifdef ESP_PLATFORM
#include "sdkconfig.h"
#endif
#include <string.h>
#include <stdbool.h>
#include "controller_types.h"

/* Analog positions coalesce. A small, bounded journal retains digital edges,
 * including guide, D-pad and thresholded triggers. Never wait in RX. */
#define INPUT_EDGE_CAPACITY 16
typedef struct {
    controller_state_t state;
    int64_t received_us;
    uint32_t sequence;
} input_sample_t;
typedef struct {
    input_sample_t latest, edges[INPUT_EDGE_CAPACITY];
    unsigned head, count;
    uint32_t sequence, consumed;
} input_mailbox_t;
/* Return 1 for an analog coalesce, 2 for an explicit edge overflow. */
static inline unsigned input_mailbox_put(input_mailbox_t *m,
                                         controller_state_t state, int64_t at)
{
    bool edge = state.buttons != m->latest.state.buttons;
    unsigned result = !edge && m->latest.sequence != m->consumed ? 1 : 0;
    m->latest = (input_sample_t){state, at, ++m->sequence};
#if CONFIG_BRIDGE_EXP_LATEST_ONLY
    m->head = m->count = 0;
    return result;
#endif
    if (edge) {
        if (m->count == INPUT_EDGE_CAPACITY) {
            m->head = (m->head + 1) % INPUT_EDGE_CAPACITY; m->count--; result = 2;
        }
        m->edges[(m->head + m->count++) % INPUT_EDGE_CAPACITY] = m->latest;
    }
    return result;
}
static inline input_sample_t input_mailbox_peek(const input_mailbox_t *m)
{
    input_sample_t out = m->latest;
    if (m->count) {
        input_sample_t edge = m->edges[m->head];
        /* Use newest stick positions even while preserving button edges. */
        out.state.buttons = edge.state.buttons;
        out.state.lt = edge.state.lt; out.state.rt = edge.state.rt;
        out.received_us = edge.received_us; out.sequence = edge.sequence;
    }
    return out;
}
static inline void input_mailbox_ack(input_mailbox_t *m, uint32_t sequence)
{
    if (m->count && m->edges[m->head].sequence == sequence) {
        m->head = (m->head + 1) % INPUT_EDGE_CAPACITY; m->count--;
    }
    m->consumed = sequence;
}

/* Do not reuse tokens while an older report can still complete on the other
 * core. Reconnection clears stale edges but keeps the generation monotonic. */
static inline void input_mailbox_disconnect(input_mailbox_t *m,
                                            controller_state_t neutral)
{
    uint32_t sequence = m->sequence;
    memset(m, 0, sizeof(*m));
    m->sequence = sequence;
    m->latest.state = neutral;
}

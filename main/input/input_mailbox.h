#pragma once
#ifdef ESP_PLATFORM
#include "sdkconfig.h"
#endif
#include <string.h>
#include <stdbool.h>
#include "controller_types.h"

/* Single-slot latest-state overwrite semantics. No multi-frame FIFO or edge
 * journal: a newer controller sample replaces any older unsent state. */
typedef struct {
    controller_state_t state;
    int64_t received_us;
    uint32_t sequence;
} input_sample_t;
typedef struct {
    input_sample_t latest;
    uint32_t sequence, consumed;
} input_mailbox_t;
/* Return 1 when the previous unconsumed sample was overwritten. */
static inline unsigned input_mailbox_put(input_mailbox_t *m,
                                         controller_state_t state, int64_t at)
{
    unsigned result = (m->sequence != 0 && m->sequence != m->consumed) ? 1 : 0;
    m->latest = (input_sample_t){state, at, ++m->sequence};
    return result;
}
static inline input_sample_t input_mailbox_peek(const input_mailbox_t *m)
{
    return m->latest;
}
static inline void input_mailbox_ack(input_mailbox_t *m, uint32_t sequence)
{
    if (sequence > m->consumed) m->consumed = sequence;
}

/* Do not reuse tokens while an older report can still complete on the other
 * core. Reconnection clears stale state but keeps the generation monotonic. */
static inline void input_mailbox_disconnect(input_mailbox_t *m,
                                            controller_state_t neutral)
{
    uint32_t sequence = m->sequence;
    memset(m, 0, sizeof(*m));
    m->sequence = sequence;
    m->consumed = sequence;
    m->latest.state = neutral;
}

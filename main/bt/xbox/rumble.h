#pragma once
#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>
#include <string.h>

/* Xbox Bluetooth output 3, excluding report ID. Finite 500 ms pulses are
 * refreshed at 250 ms, never queued behind an unacknowledged write. */
typedef struct {
    uint8_t weak, strong, sent_weak, sent_strong;
    uint32_t weak_until, strong_until, last_send, pending_since;
    uint32_t received, submitted, failures;
    bool pending, blocked, have_sent, attempted, weak_infinite, strong_infinite;
    unsigned consecutive_failures;
} rumble_state_t;

static inline void rumble_stop(rumble_state_t *s)
{
    s->weak = s->strong = 0;
}
static inline bool rumble_parse(rumble_state_t *s, uint8_t id,
                                 const uint8_t *p, size_t len, uint32_t now)
{
    if (id != 1 || !p || len != 48) return false;
    s->weak = p[1] && p[2] ? 100 : 0;
    s->strong = p[3] ? (uint8_t)(((unsigned)p[4] * 100 + 127) / 255) : 0;
    s->weak_until = now + (uint32_t)p[1] * 10;
    s->strong_until = now + (uint32_t)p[3] * 10;
    s->weak_infinite = p[1] == 0xFF;
    s->strong_infinite = p[3] == 0xFF;
    s->received++;
    return true;
}
static inline bool rumble_prepare(rumble_state_t *s, uint32_t now, uint8_t out[8])
{
    if (s->weak && !s->weak_infinite && (int32_t)(now - s->weak_until) >= 0) s->weak = 0;
    if (s->strong && !s->strong_infinite && (int32_t)(now - s->strong_until) >= 0) s->strong = 0;
    if (s->pending && now - s->pending_since >= 1000) {
        s->pending = false; s->blocked = true; s->failures++;
    }
    if (s->pending || s->blocked ||
        (s->attempted && now - s->last_send < 50)) return false;
    if (s->have_sent && s->weak == s->sent_weak && s->strong == s->sent_strong &&
        (!(s->weak || s->strong) || now - s->last_send < 250)) return false;
    bool active = s->weak || s->strong;
    const uint8_t packet[8] = {0x0F, 0, 0, s->strong, s->weak,
                               active ? 50 : 0, 0, active ? 1 : 0};
    memcpy(out, packet, 8);
    s->pending = true; s->pending_since = s->last_send = now;
    s->sent_weak = s->weak; s->sent_strong = s->strong;
    s->have_sent = s->attempted = true; s->submitted++;
    return true;
}
static inline void rumble_complete(rumble_state_t *s, bool success)
{
    if (!s->pending) return;
    s->pending = false;
    if (success) s->consecutive_failures = 0;
    else {
        s->failures++; s->have_sent = false;
        if (++s->consecutive_failures >= 3) s->blocked = true;
    }
}

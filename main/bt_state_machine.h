#pragma once

#include <stdbool.h>
#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

typedef enum {
    LINK_DISCONNECTED = 0,
    LINK_SCANNING,
    LINK_CONNECTING,
    LINK_CONNECTED,
    LINK_READY,        /* Xbox: HID open; PS3: connected + enabled */
    LINK_ERROR,
} link_state_t;

typedef enum {
    LINK_EV_START = 0,
    LINK_EV_SCAN_DONE,
    LINK_EV_DEVICE_FOUND,
    LINK_EV_CONNECT_REQ,
    LINK_EV_CONNECT_OK,
    LINK_EV_CONNECT_FAIL,
    LINK_EV_DISCONNECT,
    LINK_EV_ENABLE,        /* PS3 F4 received */
    LINK_EV_TIMEOUT,
    LINK_EV_FORGET,
    LINK_EV_ERROR,
} link_event_t;

typedef enum {
    LINK_ACTION_NONE = 0,
    LINK_ACTION_START_SCAN,
    LINK_ACTION_CANCEL_SCAN,
    LINK_ACTION_CONNECT,
    LINK_ACTION_DISCONNECT,
    LINK_ACTION_SCHEDULE_RETRY,
    LINK_ACTION_CLEAR_RETRY,
    LINK_ACTION_DONE,
} link_action_t;

typedef struct {
    link_state_t state;
    uint32_t retry_count;
    uint32_t max_retries;       /* 0 = unlimited */
    uint32_t elapsed_ms;
    uint32_t timeout_ms;        /* connection/enable timeout, 0 = disabled */
    uint32_t retry_delay_ms;
    bool     has_target;
    uint8_t  target[6];
    bool     enabled;
} link_sm_t;

typedef struct {
    link_action_t action;
    bool          connect_now;   /* ACTION_CONNECT with target present */
    uint32_t      delay_ms;
} link_sm_result_t;

void link_sm_init(link_sm_t *sm, uint32_t timeout_ms, uint32_t retry_delay_ms,
                  uint32_t max_retries);
void link_sm_reset(link_sm_t *sm);
void link_sm_set_target(link_sm_t *sm, const uint8_t bda[6]);
void link_sm_clear_target(link_sm_t *sm);

/*
 * Feed an event into the state machine.  `connect_failed`/timeout behaviour
 * is encoded in the returned action.
 */
link_sm_result_t link_sm_handle(link_sm_t *sm, link_event_t ev);

/* Advance timers; call periodically (e.g. every 100 ms).  Returns timeout
 * action (LINK_ACTION_SCHEDULE_RETRY or LINK_ACTION_DISCONNECT) or NONE. */
link_sm_result_t link_sm_tick(link_sm_t *sm, uint32_t elapsed_ms);

const char *link_state_str(link_state_t state);
const char *link_event_str(link_event_t ev);
const char *link_action_str(link_action_t action);

#ifdef __cplusplus
}
#endif

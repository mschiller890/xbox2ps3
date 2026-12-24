#include "bt_state_machine.h"

#include <string.h>

void link_sm_init(link_sm_t *sm, uint32_t timeout_ms, uint32_t retry_delay_ms,
                  uint32_t max_retries)
{
    if (!sm) {
        return;
    }
    memset(sm, 0, sizeof(*sm));
    sm->state = LINK_DISCONNECTED;
    sm->timeout_ms = timeout_ms;
    sm->retry_delay_ms = retry_delay_ms;
    sm->max_retries = max_retries;
}

void link_sm_reset(link_sm_t *sm)
{
    if (!sm) {
        return;
    }
    sm->state = LINK_DISCONNECTED;
    sm->elapsed_ms = 0;
    sm->enabled = false;
}

void link_sm_set_target(link_sm_t *sm, const uint8_t bda[6])
{
    if (!sm || !bda) {
        return;
    }
    memcpy(sm->target, bda, 6);
    sm->has_target = true;
}

void link_sm_clear_target(link_sm_t *sm)
{
    if (!sm) {
        return;
    }
    memset(sm->target, 0, sizeof(sm->target));
    sm->has_target = false;
    sm->retry_count = 0;
}

static link_sm_result_t none_action(void)
{
    link_sm_result_t r = { .action = LINK_ACTION_NONE, .connect_now = false, .delay_ms = 0 };
    return r;
}

static link_sm_result_t retry_action(link_sm_t *sm)
{
    link_sm_result_t r = none_action();
    sm->state = LINK_DISCONNECTED;
    sm->elapsed_ms = 0;
    sm->enabled = false;
    if (sm->max_retries != 0 && sm->retry_count >= sm->max_retries) {
        sm->state = LINK_ERROR;
        return r;
    }
    sm->retry_count++;
    r.action = LINK_ACTION_SCHEDULE_RETRY;
    r.delay_ms = sm->retry_delay_ms;
    return r;
}

link_sm_result_t link_sm_handle(link_sm_t *sm, link_event_t ev)
{
    link_sm_result_t r = none_action();
    if (!sm) {
        return r;
    }

    switch (ev) {
    case LINK_EV_START:
        sm->retry_count = 0;
        sm->elapsed_ms = 0;
        if (sm->has_target) {
            sm->state = LINK_CONNECTING;
            r.action = LINK_ACTION_CONNECT;
            r.connect_now = true;
        } else {
            sm->state = LINK_SCANNING;
            r.action = LINK_ACTION_START_SCAN;
        }
        break;

    case LINK_EV_SCAN_DONE:
        if (sm->state == LINK_SCANNING && sm->has_target) {
            sm->state = LINK_CONNECTING;
            r.action = LINK_ACTION_CONNECT;
            r.connect_now = true;
        }
        break;

    case LINK_EV_DEVICE_FOUND:
        if (sm->state == LINK_SCANNING) {
            r.action = LINK_ACTION_CANCEL_SCAN;
        }
        break;

    case LINK_EV_CONNECT_REQ:
        if (sm->has_target) {
            sm->state = LINK_CONNECTING;
            sm->elapsed_ms = 0;
            r.action = LINK_ACTION_CONNECT;
            r.connect_now = true;
        }
        break;

    case LINK_EV_CONNECT_OK:
        sm->state = LINK_CONNECTED;
        sm->elapsed_ms = 0;
        sm->retry_count = 0;
        r.action = LINK_ACTION_CLEAR_RETRY;
        break;

    case LINK_EV_ENABLE:
        if (sm->state == LINK_CONNECTED || sm->state == LINK_READY) {
            sm->state = LINK_READY;
            sm->enabled = true;
            sm->elapsed_ms = 0;
        }
        break;

    case LINK_EV_CONNECT_FAIL:
        r = retry_action(sm);
        break;

    case LINK_EV_TIMEOUT:
        r = retry_action(sm);
        break;

    case LINK_EV_DISCONNECT:
        sm->enabled = false;
        r = retry_action(sm);
        break;

    case LINK_EV_FORGET:
        sm->has_target = false;
        memset(sm->target, 0, sizeof(sm->target));
        sm->retry_count = 0;
        sm->state = LINK_DISCONNECTED;
        r.action = LINK_ACTION_DISCONNECT;
        break;

    case LINK_EV_ERROR:
        sm->state = LINK_ERROR;
        sm->enabled = false;
        r = retry_action(sm);
        break;

    default:
        break;
    }

    return r;
}

link_sm_result_t link_sm_tick(link_sm_t *sm, uint32_t elapsed_ms)
{
    link_sm_result_t r = none_action();
    if (!sm || sm->timeout_ms == 0) {
        return r;
    }

    if (sm->state == LINK_CONNECTING || sm->state == LINK_CONNECTED) {
        sm->elapsed_ms += elapsed_ms;
        if (sm->elapsed_ms >= sm->timeout_ms) {
            sm->elapsed_ms = 0;
            /* CONNECTING timed out, or CONNECTED but the PS3 never sent F4:
             * request a disconnect and schedule a retry. */
            r = retry_action(sm);
            r.action = LINK_ACTION_DISCONNECT;
            r.delay_ms = sm->retry_delay_ms;
        }
    }
    return r;
}

const char *link_state_str(link_state_t state)
{
    switch (state) {
    case LINK_DISCONNECTED: return "DISCONNECTED";
    case LINK_SCANNING:     return "SCANNING";
    case LINK_CONNECTING:   return "CONNECTING";
    case LINK_CONNECTED:    return "CONNECTED";
    case LINK_READY:        return "READY";
    case LINK_ERROR:        return "ERROR";
    default:                return "?";
    }
}

const char *link_event_str(link_event_t ev)
{
    switch (ev) {
    case LINK_EV_START:        return "START";
    case LINK_EV_SCAN_DONE:    return "SCAN_DONE";
    case LINK_EV_DEVICE_FOUND: return "DEVICE_FOUND";
    case LINK_EV_CONNECT_REQ:  return "CONNECT_REQ";
    case LINK_EV_CONNECT_OK:   return "CONNECT_OK";
    case LINK_EV_CONNECT_FAIL: return "CONNECT_FAIL";
    case LINK_EV_DISCONNECT:   return "DISCONNECT";
    case LINK_EV_ENABLE:       return "ENABLE";
    case LINK_EV_TIMEOUT:      return "TIMEOUT";
    case LINK_EV_FORGET:       return "FORGET";
    case LINK_EV_ERROR:        return "ERROR";
    default:                   return "?";
    }
}

const char *link_action_str(link_action_t action)
{
    switch (action) {
    case LINK_ACTION_NONE:           return "NONE";
    case LINK_ACTION_START_SCAN:     return "START_SCAN";
    case LINK_ACTION_CANCEL_SCAN:    return "CANCEL_SCAN";
    case LINK_ACTION_CONNECT:        return "CONNECT";
    case LINK_ACTION_DISCONNECT:     return "DISCONNECT";
    case LINK_ACTION_SCHEDULE_RETRY: return "SCHEDULE_RETRY";
    case LINK_ACTION_CLEAR_RETRY:    return "CLEAR_RETRY";
    case LINK_ACTION_DONE:           return "DONE";
    default:                         return "?";
    }
}

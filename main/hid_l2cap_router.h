#pragma once

#include <stdbool.h>
#include <stdint.h>

#include "input_mailbox.h"

#ifdef __cplusplus
extern "C" {
#endif

/* Create the router's depth-1 latest-state slot. Call once during BT init. */
void hid_l2cap_router_init(void);

/* Publish the newest mapped controller state. Never blocks; overwrites any
 * older unsent state in the single queue slot. */
void hid_l2cap_router_post_latest_input(const input_sample_t *sample);

/* Read the newest sample without consuming it. Returns false before the first
 * post or if the queue could not be created. */
bool hid_l2cap_router_peek_latest_input(input_sample_t *out);

#ifdef __cplusplus
}
#endif

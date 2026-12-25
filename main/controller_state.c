#include "controller_state.h"

#include <stdio.h>
#include <string.h>

#include "esp_log.h"
#include "esp_timer.h"
#include "hid_l2cap_router.h"
#include "latency.h"
#include "ps3_bt.h"
#include "freertos/FreeRTOS.h"
#include "freertos/semphr.h"

#include "controller_mapping.h"

static SemaphoreHandle_t s_lock;
static bridge_snapshot_t s_state;
static uint32_t s_input_sequence;
static uint32_t s_acked_sequence;
static int64_t s_last_input_us;
static bool s_verbose;

/* Lock must be held. The router queue has depth 1 and xQueueOverwrite keeps
 * only the newest state, so older intermediate controller frames are dropped. */
static unsigned post_latest_locked(controller_state_t state, int64_t received_us)
{
    unsigned replaced = (s_input_sequence != 0 &&
                         s_input_sequence != s_acked_sequence) ? 1 : 0;
    input_sample_t sample = {
        .state = state,
        .received_us = received_us,
        .sequence = ++s_input_sequence,
    };
    s_last_input_us = received_us;
    hid_l2cap_router_post_latest_input(&sample);
    return replaced;
}

static void lock(void)
{
    if (s_lock) {
        xSemaphoreTake(s_lock, portMAX_DELAY);
    }
}

static void unlock(void)
{
    if (s_lock) {
        xSemaphoreGive(s_lock);
    }
}

void bridge_bda_to_str(const uint8_t bda[6], char out[BRIDGE_MAC_STR_LEN])
{
    if (!out) {
        return;
    }
    snprintf(out, BRIDGE_MAC_STR_LEN, "%02X:%02X:%02X:%02X:%02X:%02X",
             bda[0], bda[1], bda[2], bda[3], bda[4], bda[5]);
}

void bridge_state_init(void)
{
    if (!s_lock) {
        s_lock = xSemaphoreCreateMutex();
    }
    memset(&s_state, 0, sizeof(s_state));
    s_input_sequence = 0;
    s_acked_sequence = 0;
    s_last_input_us = 0;
    controller_mapping_default_config(&s_state.config);
    xbox_raw_state_reset(&s_state.raw);
    controller_map_state(&s_state.raw, &s_state.config, &s_state.mapped);
    strcpy(s_state.xbox_mac, "--");
    strcpy(s_state.ps3_mac, "--");
    /* UART report dumps run in the input path and can delay forwarding.
     * Keep gameplay quiet; the console's `diag on` enables investigation. */
    s_state.diag_verbose = false;
}

xbox_parse_result_t bridge_submit_xbox_report(uint8_t report_id,
                                              const uint8_t *data, size_t len,
                                              int64_t received_us)
{
    uint32_t now_ms = received_us / 1000;
    unsigned replaced = 0;
    bool state_updated = false;
    xbox_parse_result_t res;
    uint8_t raw_copy[BRIDGE_LAST_REPORT_MAX];
    uint16_t copy_len = 0;

    if (data && len > 0) {
        copy_len = (uint16_t)((len > BRIDGE_LAST_REPORT_MAX) ? BRIDGE_LAST_REPORT_MAX : len);
        memcpy(raw_copy, data, copy_len);
    }

    lock();
    res = xbox_hid_parse_report(report_id, data, len, &s_state.raw);
    int64_t parsed_us = esp_timer_get_time();

    if (res == XBOX_PARSE_OK) {
        s_state.xbox_reports++;
        s_state.last_input_ms = now_ms;
        controller_map_state(&s_state.raw, &s_state.config, &s_state.mapped);
    } else if (res == XBOX_PARSE_IGNORED) {
        if (report_id == XBOX_REPORT_ID_GUIDE) {
            s_state.xbox_guide_reports++;
        } else if (report_id == XBOX_REPORT_ID_BATTERY) {
            s_state.xbox_battery_reports++;
        }
        controller_map_state(&s_state.raw, &s_state.config, &s_state.mapped);
    } else {
        s_state.xbox_reports_bad++;
    }
    int64_t updated_us = esp_timer_get_time();

    if (res == XBOX_PARSE_OK || (res == XBOX_PARSE_IGNORED &&
        (report_id == XBOX_REPORT_ID_GUIDE || report_id == XBOX_REPORT_ID_BATTERY))) {
        replaced = post_latest_locked(s_state.mapped, received_us);
        state_updated = true;
    }
    s_state.last_report_id = report_id;
    s_state.last_report_len = copy_len;
    if (copy_len > 0) {
        memcpy(s_state.last_report, raw_copy, copy_len);
    }
    s_state.last_report_ms = now_ms;
    unlock();
    latency_record_input(received_us, parsed_us, updated_us, replaced);
    if (state_updated) ps3_bt_notify_input();
    return res;
}

bool bridge_peek_input(input_sample_t *out)
{
    lock();
    if (!hid_l2cap_router_peek_latest_input(out)) {
        out->state = s_state.mapped;
        out->received_us = 0;
        out->sequence = s_input_sequence;
    }
    bool edge = false; /* latest-state only: the full report comparison detects changes */
    unlock();
    return edge;
}

void bridge_set_xbox_battery_percent(uint8_t percent)
{
    if (percent > 100) return;
    lock();
    bool changed = !s_state.raw.battery_valid || !s_state.raw.battery_percent_exact ||
                   s_state.raw.battery_percent != percent;
    xbox_apply_battery_percent(&s_state.raw, percent);
    s_state.xbox_battery_reports++;
    if (changed) {
        controller_map_state(&s_state.raw, &s_state.config, &s_state.mapped);
        /* Publish metadata without changing the last actual input timestamp. */
        input_sample_t sample = {
            .state = s_state.mapped,
            .received_us = 0,
            .sequence = ++s_input_sequence,
        };
        hid_l2cap_router_post_latest_input(&sample);
    }
    unlock();
    if (changed) ps3_bt_notify_input();
}
void bridge_ack_input(uint32_t sequence)
{
    lock();
    if (sequence > s_acked_sequence) s_acked_sequence = sequence;
    unlock();
}
void bridge_reset_input_mailbox(void)
{
    lock();
    /* Latest-only queue has no backlog to clear; mark the current sample seen
     * so a pre-reconnect edge cannot be replayed as new. */
    s_acked_sequence = s_input_sequence;
    unlock();
}

void bridge_copy_controller_state(controller_state_t *out)
{
    if (!out) {
        return;
    }
    lock();
    *out = s_state.mapped;
    unlock();
}

void bridge_get_snapshot(bridge_snapshot_t *out)
{
    if (!out) {
        return;
    }
    lock();
    *out = s_state;
    unlock();
    latency_get(&out->latency);
}

void bridge_note_ps3_forwarding(uint32_t sequence, uint32_t received_ms,
                                uint32_t submitted_ms, uint32_t call_ms)
{
    lock();
    if (call_ms > s_state.forwarding_call_max_ms)
        s_state.forwarding_call_max_ms = call_ms;
    /* Sample each newly consumed input report once; idle repeats must not
     * inflate its age. The bridge always reads the latest state, no FIFO. */
    if (sequence != 0 && sequence != s_state.forwarded_input_sequence) {
        uint32_t age = submitted_ms - received_ms;
        s_state.forwarded_input_sequence = sequence;
        s_state.forwarding_samples++;
        s_state.forwarding_age_last_ms = age;
        s_state.forwarding_age_total_ms += age;
        if (age > s_state.forwarding_age_max_ms)
            s_state.forwarding_age_max_ms = age;
    }
    unlock();
}

void bridge_note_ps3_queue(uint16_t queued)
{
    lock();
    s_state.ps3_queue_last = queued;
    if (queued > s_state.ps3_queue_max) s_state.ps3_queue_max = queued;
    unlock();
}

void bridge_note_ps3_congestion(void)
{
    lock();
    s_state.ps3_congestion_events++;
    unlock();
}

void bridge_set_config(const controller_mapping_config_t *cfg)
{
    if (!cfg) {
        return;
    }
    lock();
    s_state.config = *cfg;
    controller_map_state(&s_state.raw, &s_state.config, &s_state.mapped);
    if (s_state.raw.valid) {
        (void)post_latest_locked(s_state.mapped, s_last_input_us);
    }
    unlock();
    ps3_bt_notify_input();
}

void bridge_get_config(controller_mapping_config_t *out)
{
    if (!out) {
        return;
    }
    lock();
    *out = s_state.config;
    unlock();
}

void bridge_set_xbox_connected(bool connected)
{
    lock();
    if (connected && !s_state.xbox_connected) {
        s_state.xbox_connects++;
        s_state.xbox_mac[0] = s_state.xbox_mac[0]; /* MAC set separately */
    } else if (!connected && s_state.xbox_connected) {
        s_state.xbox_disconnects++;
    }
    s_state.xbox_connected = connected;
    if (!connected) {
        xbox_raw_state_reset(&s_state.raw);
        controller_map_state(&s_state.raw, &s_state.config, &s_state.mapped);
        input_sample_t neutral = {
            .state = s_state.mapped,
            .received_us = 0,
            .sequence = s_input_sequence,
        };
        s_last_input_us = 0;
        hid_l2cap_router_post_latest_input(&neutral);
    }
    unlock();
    if (!connected) ps3_bt_notify_input();
}

void bridge_set_xbox_hid_open(bool open)
{
    lock();
    s_state.xbox_hid_open = open;
    unlock();
}

void bridge_set_ps3_connected(bool connected, bool enabled)
{
    lock();
    if (connected && !s_state.ps3_connected) {
        s_state.ps3_connects++;
    } else if (!connected && s_state.ps3_connected) {
        s_state.ps3_disconnects++;
    }
    s_state.ps3_connected = connected;
    s_state.ps3_enabled = enabled;
    unlock();
}

void bridge_set_ps3_enabled(bool enabled)
{
    lock();
    s_state.ps3_enabled = enabled;
    if (enabled && s_state.banners == 0) {
        s_state.banners = 1;
    }
    unlock();
}

void bridge_set_xbox_mac(const uint8_t bda[6])
{
    char str[BRIDGE_MAC_STR_LEN];
    bridge_bda_to_str(bda, str);
    lock();
    memcpy(s_state.xbox_mac, str, sizeof(str));
    unlock();
}

void bridge_set_ps3_mac(const uint8_t bda[6])
{
    char str[BRIDGE_MAC_STR_LEN];
    bridge_bda_to_str(bda, str);
    lock();
    memcpy(s_state.ps3_mac, str, sizeof(str));
    unlock();
}

void bridge_note_bt_error(int code)
{
    lock();
    s_state.bt_errors++;
    s_state.last_bt_error = code;
    unlock();
}

void bridge_note_reconnect(void)
{
    lock();
    s_state.reconnect_events++;
    unlock();
}

void bridge_note_banner(void)
{
    lock();
    s_state.banners++;
    unlock();
}

void bridge_note_ps3_feature_get(void)
{
    lock();
    s_state.ps3_feature_gets++;
    unlock();
}

void bridge_note_ps3_feature_set(void)
{
    lock();
    s_state.ps3_feature_sets++;
    unlock();
}

void bridge_note_ps3_output_report(void)
{
    lock();
    s_state.ps3_output_reports++;
    unlock();
}

void bridge_note_ps3_f4(void)
{
    lock();
    s_state.ps3_f4_count++;
    unlock();
}

void bridge_note_ps3_report_sent(void)
{
    lock();
    s_state.ps3_reports_sent++;
    unlock();
}

void bridge_note_ps3_close_status(int status)
{
    lock();
    s_state.last_ps3_close_status = status;
    unlock();
}

void bridge_note_xbox_close_status(int status)
{
    lock();
    s_state.last_xbox_close_status = status;
    unlock();
}

void bridge_set_diag_verbose(bool verbose)
{
    lock();
    s_state.diag_verbose = verbose;
    __atomic_store_n(&s_verbose, verbose, __ATOMIC_RELAXED);
    unlock();
}

bool bridge_get_diag_verbose(void)
{
    return __atomic_load_n(&s_verbose, __ATOMIC_RELAXED);
}

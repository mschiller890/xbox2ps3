#include "diagnostics.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "adapter_events.h"
#include "adapter_status.h"
#include "config.h"
#include "controller_mapping.h"
#include "controller_state.h"
#include "display.h"
#include "latency.h"
#include "nvs_config.h"
#include "ps3_bt.h"
#include "ps3_port.h"
#include "ps3_tx_gate.h"
#include "time_util.h"
#include "xbox_bt.h"
#include "xbox_ble.h"

#include "driver/uart.h"
#include "esp_log.h"
#include "esp_system.h"
#include "esp_timer.h"
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"

static bool s_quiet = true;
static portMUX_TYPE s_diag_mux = portMUX_INITIALIZER_UNLOCKED;
static uint8_t s_last_tx[49];
static uint32_t s_tx_generation;
typedef struct {
    uint8_t id, request[24], response[24];
    size_t request_len, response_len;
    bool is_get;
    uint32_t generation;
} feature_sample_t;
static feature_sample_t s_feature;

void diag_set_quiet(bool quiet)
{
    __atomic_store_n(&s_quiet, quiet, __ATOMIC_RELAXED);
    esp_log_level_set("*", quiet ? ESP_LOG_NONE : ESP_LOG_INFO);
    if (quiet) bridge_set_diag_verbose(false);
}
bool diag_is_quiet(void)
{
    return __atomic_load_n(&s_quiet, __ATOMIC_RELAXED);
}
void diag_init(void) { diag_set_quiet(true); }

static void hex_string(const uint8_t *data, size_t len, char *out, size_t cap, size_t max_bytes)
{
    size_t n = len < max_bytes ? len : max_bytes;
    size_t pos = 0;
    if (cap == 0) return;
    out[0] = '\0';
    for (size_t i = 0; i < n && pos + 3 < cap; i++) {
        pos += (size_t)snprintf(out + pos, cap - pos, "%02X ", data[i]);
    }
    if (n < len && pos + 5 < cap) {
        snprintf(out + pos, cap - pos, "... ");
    }
}

static const char *periph_state_str(adapter_periph_state_t state)
{
    switch (state) {
    case ADAPTER_PERIPH_OK: return "ok";
    case ADAPTER_PERIPH_ERROR: return "error";
    case ADAPTER_PERIPH_DISABLED: return "disabled";
    case ADAPTER_PERIPH_INITIALIZING:
    default: return "init";
    }
}

static void print_latency(void)
{
    static const char *names[LAT_METRICS] = {
        "Xbox interval", "RX-to-parsed", "parsed-to-state", "DS3 build",
        "send API call", "RX-to-submit", "submit-to-L2CAP-handoff", "PS3 handoff interval", "PS3 submit interval", "RX-to-L2CAP-handoff",
        "PS3 controller/queue busy"
    };
    latency_snapshot_t t;
    latency_get(&t);
    printf("Latency: rolling ~5s, microseconds; target=%lu ms flow=%s\n",
           (unsigned long)ps3_bt_get_period(), ps3_bt_get_bounded() ? "bounded" : "baseline");
    for (unsigned m = 0; m < LAT_METRICS; m++)
        printf("  %s avg=%lu max=%lu samples=%lu us\n", names[m],
               (unsigned long)latency_avg(&t, m), (unsigned long)t.metric[m].max,
               (unsigned long)t.metric[m].count);
    printf("  RX=%lu submitted=%lu handoff=%lu coalesced=%lu dropped=%lu failures=%lu pending=%lu peak=%lu edge_overflow=%lu suppressed=%lu\n",
           (unsigned long)t.received, (unsigned long)t.submitted,
           (unsigned long)t.handed_off, (unsigned long)t.coalesced,
           (unsigned long)t.dropped, (unsigned long)t.failures,
           (unsigned long)t.pending, (unsigned long)t.pending_max,
           (unsigned long)t.edge_overflows, (unsigned long)t.suppressed);
    printf("  Last stages us: RX=%lld parsed=%lld state=%lld built=%lld submit=%lld handoff=%lld\n",
           (long long)t.last_rx_us, (long long)t.parsed_us, (long long)t.updated_us,
           (long long)t.built_us, (long long)t.submitted_us, (long long)t.handoff_us);
    printf("  PS3 ACL backlog=%lu (controller + software queues)\n",
           (unsigned long)ps3_tx_gate_pending());
    ps3_qos_state_t qos;
    ps3_bt_get_qos(&qos);
    printf("  PS3 poll request=%lu slots api_error=%d complete=%s status=%d actual=%lu slots\n",
           (unsigned long)qos.requested_slots, qos.request_error,
           qos.complete ? "yes" : "no", qos.status, (unsigned long)qos.actual_slots);
    printf("  Handoff is stack dequeue, NOT radio ACK or PS3 acceptance.\n");
}

void diag_print_status(void)
{
    bridge_snapshot_t s;
    bridge_get_snapshot(&s);
    controller_state_t m = s.mapped;

    uint8_t local_mac[6];
    ps3_bt_get_local_mac(local_mac);
    char local_str[BRIDGE_MAC_STR_LEN];
    bridge_bda_to_str(local_mac, local_str);

    printf("\n===== Xbox-PS3 Bridge status =====\n");
    printf("Quiet=%s, CPU=%d MHz, app core=%d, TX priority=%d, changes-only=%s\n",
           diag_is_quiet() ? "on" : "off", CONFIG_ESP_DEFAULT_CPU_FREQ_MHZ,
           BRIDGE_APP_TASK_CORE, PS3_TX_TASK_PRIO,
           ps3_bt_get_changes_only() ? "on" : "off");
    print_latency();
    printf("Xbox: connected=%s hid_open=%s mac=%s connects=%lu disconnects=%lu\n",
           s.xbox_connected ? "yes" : "no", s.xbox_hid_open ? "yes" : "no",
           s.xbox_mac, (unsigned long)s.xbox_connects, (unsigned long)s.xbox_disconnects);
    printf("      reports=%lu bad=%lu guide=%lu battery=%lu last_id=%u last_len=%u last_ms=%lu\n",
           (unsigned long)s.xbox_reports, (unsigned long)s.xbox_reports_bad,
           (unsigned long)s.xbox_guide_reports, (unsigned long)s.xbox_battery_reports,
           s.last_report_id, s.last_report_len, (unsigned long)s.last_report_ms);
    if (s.raw.battery_valid) {
        printf("      battery=%s%u%% source=%s charging=%s\n",
               s.raw.battery_percent_exact ? "" : "~", s.raw.battery_percent,
               s.raw.battery_percent_exact ? "BLE" : "HID-coarse",
               !s.raw.battery_power_known ? "unknown" :
               s.raw.battery_charging ? "yes/USB" : "no");
    } else {
        printf("      battery=unknown (controller has not reported it)\n");
    }
    rumble_state_t rumble;
    xbox_bt_get_rumble(&rumble);
    printf("Rumble: PS3=%lu sent=%lu failures=%lu pending=%s blocked=%s\n",
           (unsigned long)rumble.received, (unsigned long)rumble.submitted,
           (unsigned long)rumble.failures, rumble.pending ? "yes" : "no",
           rumble.blocked ? "yes" : "no");
    printf("PS3:  local_mac=%s connected=%s enabled=%s port=%s ps3_mac=%s\n",
           local_str, s.ps3_connected ? "yes" : "no",
           s.ps3_enabled ? "yes" : "no",
           ps3_port_is_valid(s.ps3_port) ? ps3_port_label(s.ps3_port) : "none",
           s.ps3_mac);
    printf("      connects=%lu disconnects=%lu f4=%lu sent=%lu feature_get=%lu feature_set=%lu output=%lu\n",
           (unsigned long)s.ps3_connects, (unsigned long)s.ps3_disconnects,
           (unsigned long)s.ps3_f4_count, (unsigned long)s.ps3_reports_sent,
           (unsigned long)s.ps3_feature_gets, (unsigned long)s.ps3_feature_sets,
           (unsigned long)s.ps3_output_reports);
    printf("Local forwarding: samples=%lu latest_age=%lu avg_age=%lu max_age=%lu max_call=%lu ms\n",
           (unsigned long)s.forwarding_samples,
           (unsigned long)s.forwarding_age_last_ms,
           (unsigned long)(s.forwarding_samples ?
               s.forwarding_age_total_ms / s.forwarding_samples : 0),
           (unsigned long)s.forwarding_age_max_ms,
           (unsigned long)s.forwarding_call_max_ms);
    printf("PS3 L2CAP queue: latest=%u max=%u congestion_events=%lu\n",
           (unsigned)s.ps3_queue_last, (unsigned)s.ps3_queue_max,
           (unsigned long)s.ps3_congestion_events);
    printf("BT:   errors=%lu last_error=%d last_xbox_close=%d last_ps3_close=%d reconnects=%lu\n",
           (unsigned long)s.bt_errors, s.last_bt_error,
           s.last_xbox_close_status, s.last_ps3_close_status,
           (unsigned long)s.reconnect_events);
    printf("Config: sticks=raw (16-to-8-bit) trigger_threshold=%u swap_triggers=%s diag=%s\n",
           s.config.trigger_threshold, s.config.swap_triggers ? "on" : "off",
           s.diag_verbose ? "on" : "off");
    printf("Mapped: LX=%u LY=%u RX=%u RY=%u LT=%u RT=%u buttons=0x%08lX\n",
           m.lx, m.ly, m.rx, m.ry, m.lt, m.rt, (unsigned long)m.buttons);

    adapter_status_t ast;
    adapter_status_get(&ast);
    char ps3_state[24];
    adapter_ps3_state_text(ast.ps3_state, ast.ps3_port, ps3_state, sizeof(ps3_state));
    printf("Adapter: bt=%s xbox=%s ps3=%s p2_ready=%s startup=%s/%s\n",
           adapter_bt_state_label(ast.bt_state),
           adapter_xbox_state_label(ast.xbox_state),
           ps3_state,
           ast.p2_ready ? "yes" : "no",
           ast.startup_finished ? "done" : "running",
           ast.startup_ok ? "ok" : "error");
    printf("Interface: oled=%s rotate=%s dropped_events=%lu\n",
           periph_state_str(ast.oled_state),
           ast.auto_rotate ? "on" : "off",
           (unsigned long)adapter_events_dropped_count());
    printf("=================================\n");
    fflush(stdout);
}

void diag_record_ps3_input(const uint8_t report[49])
{
    if (!bridge_get_diag_verbose() || diag_is_quiet()) return;
    portENTER_CRITICAL(&s_diag_mux);
    memcpy(s_last_tx, report, sizeof(s_last_tx));
    s_tx_generation++;
    portEXIT_CRITICAL(&s_diag_mux);
}

void diag_log_ps3_feature(uint8_t report_id, bool is_get,
                          const uint8_t *req, size_t req_len,
                          const uint8_t *resp, size_t resp_len)
{
    if (!bridge_get_diag_verbose() || diag_is_quiet()) return;
    feature_sample_t f = {.id = report_id, .is_get = is_get};
    f.request_len = req ? (req_len < sizeof(f.request) ? req_len : sizeof(f.request)) : 0;
    f.response_len = resp ? (resp_len < sizeof(f.response) ? resp_len : sizeof(f.response)) : 0;
    if (f.request_len) memcpy(f.request, req, f.request_len);
    if (f.response_len) memcpy(f.response, resp, f.response_len);
    portENTER_CRITICAL(&s_diag_mux);
    f.generation = s_feature.generation + 1;
    s_feature = f;
    portEXIT_CRITICAL(&s_diag_mux);
}

/* Called only by the low-priority console task. Sample latest data at 2 Hz;
 * neither verbose mode nor a slow terminal can block HID input/report TX. */
static void print_report_samples(void)
{
    static uint32_t last_ms, last_rx, last_tx, last_feature;
    uint32_t now = now_ms();
    if (diag_is_quiet() || !bridge_get_diag_verbose() || now - last_ms < 500) return;
    last_ms = now;
    bridge_snapshot_t snapshot;
    bridge_get_snapshot(&snapshot);
    char hex[3 * 32 + 8];
    if (snapshot.last_report_ms != last_rx) {
        last_rx = snapshot.last_report_ms;
        hex_string(snapshot.last_report, snapshot.last_report_len, hex, sizeof(hex), 24);
        printf("[RX sample] id=%u [%s] buttons=0x%08lX\n",
               snapshot.last_report_id, hex, (unsigned long)snapshot.mapped.buttons);
    }
    uint8_t tx[49];
    uint32_t generation;
    feature_sample_t feature;
    portENTER_CRITICAL(&s_diag_mux);
    memcpy(tx, s_last_tx, sizeof(tx));
    generation = s_tx_generation;
    feature = s_feature;
    portEXIT_CRITICAL(&s_diag_mux);
    if (generation != last_tx) {
        last_tx = generation;
        hex_string(tx, sizeof(tx), hex, sizeof(hex), 24);
        printf("[TX sample] [%s]\n", hex);
    }
    if (feature.generation != last_feature) {
        last_feature = feature.generation;
        hex_string(feature.request, feature.request_len, hex, sizeof(hex), 24);
        printf("[PS3 %s sample] id=%u [%s]\n", feature.is_get ? "GET" : "SET", feature.id, hex);
    }
}

static bool parse_mac(const char *str, uint8_t out[6])
{
    unsigned int b[6];
    int n = sscanf(str, "%2x:%2x:%2x:%2x:%2x:%2x",
                   &b[0], &b[1], &b[2], &b[3], &b[4], &b[5]);
    if (n != 6) {
        n = sscanf(str, "%2x-%2x-%2x-%2x-%2x-%2x",
                   &b[0], &b[1], &b[2], &b[3], &b[4], &b[5]);
    }
    if (n != 6) {
        n = sscanf(str, "%2x%2x%2x%2x%2x%2x",
                   &b[0], &b[1], &b[2], &b[3], &b[4], &b[5]);
    }
    if (n != 6) return false;
    for (int i = 0; i < 6; i++) {
        if (b[i] > 0xFF) return false;
        out[i] = (uint8_t)b[i];
    }
    return true;
}

static void print_help(void)
{
    printf("\nCommands:\n"
           "  help                         Show this help\n"
           "  status                       Print Xbox/PS3/BT status\n"
           "  rumble test|stop             Short vibration test / stop motors\n"
           "  latency [reset]              Rolling timing/counters (quiet RX)\n"
           "  ps3 interval 40|10|8         Output period, milliseconds\n"
           "  ps3 flow on|off              Bound outstanding stack reports\n"
           "  ps3 qos 8|16|64              Classic poll interval (slots)\n"
           "  quiet on|off                 Disable/enable runtime stack logs\n"
           "  diag on|off                  Sample cached reports in console task\n"
           "  ps3 changes on|off           Suppress identical reports (100ms heartbeat)\n"
           "  config                       Show mapping configuration\n"
           "  threshold <0-255>            Trigger digital button threshold (0-255)\n"
           "  swap_triggers [on|off]       Swap LT/RT mapping\n"
           "  save                         Save mapping to NVS\n"
           "  reset_config                 Restore default mapping and save\n"
           "  xbox scan                    Inquiry scan for Xbox controllers\n"
           "  xbox connect <MAC> [classic|ble [public|random]]\n"
           "  xbox disconnect              Close Xbox HID connection\n"
           "  xbox interval 6|12|24       BLE interval in 1.25 ms units (live trial)\n"
           "  xbox forget                  Remove saved Xbox MAC\n"
           "  ps3 connect <MAC>            Page the PS3 (outbound HID connect)\n"
           "  ps3 disconnect               Disconnect HID from PS3\n"
           "  ps3 forget                   Remove saved PS3 MAC\n"
           "  ps3 info                     Show local Bluetooth MAC for pairing\n"
           "  screen [name|next]           Show dashboard|connections|inputs|system\n"
           "  rot [on|off]                 Automatic screen rotation\n"
           "  reboot                       Restart ESP32\n");
    fflush(stdout);
}

static void print_config(void)
{
    controller_mapping_config_t c;
    bridge_get_config(&c);
    printf("sticks=raw (16-to-8-bit) threshold=%u swap_triggers=%s\n",
           c.trigger_threshold, c.swap_triggers ? "on" : "off");
    fflush(stdout);
}

static void handle_command(char *line)
{
    char *saveptr = NULL;
    char *cmd = strtok_r(line, " \t\r\n", &saveptr);
    if (!cmd) return;

    if (strcmp(cmd, "help") == 0 || strcmp(cmd, "?") == 0) {
        print_help();
    } else if (strcmp(cmd, "status") == 0) {
        diag_print_status();
    } else if (strcmp(cmd, "rumble") == 0) {
        char *arg = strtok_r(NULL, " \t\r\n", &saveptr);
        if (arg && strcmp(arg, "stop") == 0) xbox_bt_stop_rumble();
        else if (arg && strcmp(arg, "test") == 0 && xbox_bt_is_connected()) {
            uint8_t test[48] = {0};
            test[1] = test[3] = 30; test[2] = 1; test[4] = 128;
            (void)xbox_bt_submit_rumble(1, test, sizeof(test));
            printf("Queued 300 ms rumble test\n");
        } else printf("usage: rumble test|stop (Xbox must be connected for test)\n");
    } else if (strcmp(cmd, "latency") == 0) {
        char *arg = strtok_r(NULL, " \t\r\n", &saveptr);
        if (arg && strcmp(arg, "reset") == 0) latency_reset();
        print_latency();
    } else if (strcmp(cmd, "quiet") == 0) {
        char *arg = strtok_r(NULL, " \t\r\n", &saveptr);
        if (arg && (strcmp(arg, "on") == 0 || strcmp(arg, "off") == 0))
            diag_set_quiet(strcmp(arg, "on") == 0);
        printf("quiet %s\n", diag_is_quiet() ? "on" : "off");
    } else if (strcmp(cmd, "diag") == 0) {
        char *arg = strtok_r(NULL, " \t\r\n", &saveptr);
        if (!arg) {
            printf("diag is %s\n", bridge_get_diag_verbose() ? "on" : "off");
        } else {
            bool on = (strcmp(arg, "on") == 0 || strcmp(arg, "1") == 0);
            bool off = (strcmp(arg, "off") == 0 || strcmp(arg, "0") == 0);
            if (on || off) {
                if (on) diag_set_quiet(false);
                bridge_set_diag_verbose(on);
                printf("diag %s\n", on ? "on" : "off");
            } else {
                printf("usage: diag on|off\n");
            }
        }
        fflush(stdout);
    } else if (strcmp(cmd, "config") == 0) {
        print_config();
    } else if (strcmp(cmd, "threshold") == 0) {
        char *arg = strtok_r(NULL, " \t\r\n", &saveptr);
        if (!arg) { printf("usage: threshold <0-255>\n"); return; }
        int v = atoi(arg);
        if (v < 0 || v > 255) { printf("threshold must be 0..255\n"); return; }
        controller_mapping_config_t c;
        bridge_get_config(&c);
        c.trigger_threshold = (uint8_t)v;
        bridge_set_config(&c);
        print_config();
        printf("(use 'save' to persist)\n");
    } else if (strcmp(cmd, "swap_triggers") == 0) {
        char *arg = strtok_r(NULL, " \t\r\n", &saveptr);
        controller_mapping_config_t c;
        bridge_get_config(&c);
        bool *flag = &c.swap_triggers;
        if (!arg) {
            *flag = !*flag;
        } else if (strcmp(arg, "on") == 0 || strcmp(arg, "1") == 0) {
            *flag = true;
        } else if (strcmp(arg, "off") == 0 || strcmp(arg, "0") == 0) {
            *flag = false;
        } else {
            printf("usage: %s [on|off]\n", cmd);
            return;
        }
        bridge_set_config(&c);
        print_config();
    } else if (strcmp(cmd, "save") == 0) {
        controller_mapping_config_t c;
        bridge_get_config(&c);
        esp_err_t err = nvs_config_save_mapping(&c);
        printf("save: %s\n", esp_err_to_name(err));
        fflush(stdout);
    } else if (strcmp(cmd, "reset_config") == 0) {
        controller_mapping_config_t c;
        controller_mapping_default_config(&c);
        bridge_set_config(&c);
        nvs_config_save_mapping(&c);
        print_config();
    } else if (strcmp(cmd, "xbox") == 0) {
        char *sub = strtok_r(NULL, " \t\r\n", &saveptr);
        if (!sub) { printf("usage: xbox scan|connect <MAC>|disconnect|forget\n"); return; }
        if (strcmp(sub, "scan") == 0) {
            printf("Starting Xbox scan...\n");
            xbox_bt_request_scan();
        } else if (strcmp(sub, "connect") == 0) {
            char *mac = strtok_r(NULL, " \t\r\n", &saveptr);
            uint8_t bda[6];
            if (!mac || !parse_mac(mac, bda)) {
                printf("usage: xbox connect aa:bb:cc:dd:ee:ff [classic|ble [public|random]]\n");
                return;
            }
            xbox_transport_req_t transport = XBOX_TRANSPORT_AUTO;
            uint8_t addr_type = 0;
            char *mode = strtok_r(NULL, " \t\r\n", &saveptr);
            if (mode) {
                if (strcmp(mode, "ble") == 0) transport = XBOX_TRANSPORT_BLE;
                else if (strcmp(mode, "classic") == 0 || strcmp(mode, "bt") == 0)
                    transport = XBOX_TRANSPORT_CLASSIC;
                else {
                    printf("usage: xbox connect aa:bb:cc:dd:ee:ff [classic|ble [public|random]]\n");
                    return;
                }
            }
            if (transport == XBOX_TRANSPORT_BLE) {
                char *atype = strtok_r(NULL, " \t\r\n", &saveptr);
                if (atype) {
                    if (strcmp(atype, "random") == 0) addr_type = 1;
                    else if (strcmp(atype, "public") == 0) addr_type = 0;
                    else {
                        printf("usage: xbox connect aa:bb:cc:dd:ee:ff [classic|ble [public|random]]\n");
                        return;
                    }
                }
            }
            xbox_bt_request_connect(bda, transport, addr_type);
            printf("Requested Xbox connect\n");
        } else if (strcmp(sub, "interval") == 0) {
            char *arg = strtok_r(NULL, " \t\r\n", &saveptr);
            uint16_t units = 0;
            if (arg && strcmp(arg, "6") == 0) units = 6;
            if (arg && strcmp(arg, "12") == 0) units = 12;
            if (arg && strcmp(arg, "24") == 0) units = 24;
            if (!units) { printf("usage: xbox interval 6|12|24 (7.5|15|30 ms)\n"); return; }
            printf("BLE interval request: %s\n", esp_err_to_name(xbox_ble_request_interval(units)));
        } else if (strcmp(sub, "disconnect") == 0) {
            xbox_bt_request_disconnect();
            printf("Requested Xbox disconnect\n");
        } else if (strcmp(sub, "forget") == 0) {
            xbox_bt_request_forget();
            printf("Requested Xbox forget\n");
        } else {
            printf("usage: xbox scan|connect <MAC>|disconnect|forget\n");
        }
    } else if (strcmp(cmd, "ps3") == 0) {
        char *sub = strtok_r(NULL, " \t\r\n", &saveptr);
        if (!sub) { printf("usage: ps3 connect <MAC>|disconnect|forget|info\n"); return; }
        if (strcmp(sub, "connect") == 0) {
            char *mac = strtok_r(NULL, " \t\r\n", &saveptr);
            uint8_t bda[6];
            if (!mac || !parse_mac(mac, bda)) { printf("usage: ps3 connect aa:bb:cc:dd:ee:ff\n"); return; }
            ps3_bt_request_connect(bda);
            printf("Requested PS3 connect\n");
        } else if (strcmp(sub, "disconnect") == 0) {
            ps3_bt_request_disconnect();
            printf("Requested PS3 disconnect\n");
        } else if (strcmp(sub, "forget") == 0) {
            ps3_bt_request_forget();
            printf("Requested PS3 forget\n");
        } else if (strcmp(sub, "interval") == 0) {
            char *arg = strtok_r(NULL, " \t\r\n", &saveptr);
            uint32_t ms = arg && strcmp(arg, "8") == 0 ? 8 :
                          arg && strcmp(arg, "10") == 0 ? 10 :
                          arg && strcmp(arg, "40") == 0 ? 40 : 0;
            if (!ps3_bt_set_period(ms)) printf("usage: ps3 interval 40|10|8\n");
            else printf("PS3 interval %lu ms (runtime only)\n", (unsigned long)ms);
        } else if (strcmp(sub, "changes") == 0) {
            char *arg = strtok_r(NULL, " \t\r\n", &saveptr);
            if (arg && (strcmp(arg, "on") == 0 || strcmp(arg, "off") == 0))
                ps3_bt_set_changes_only(strcmp(arg, "on") == 0);
            printf("changes-only %s\n", ps3_bt_get_changes_only() ? "on" : "off");
        } else if (strcmp(sub, "qos") == 0) {
            char *arg = strtok_r(NULL, " \t\r\n", &saveptr);
            uint32_t slots = arg && strcmp(arg, "8") == 0 ? 8 :
                             arg && strcmp(arg, "16") == 0 ? 16 :
                             arg && strcmp(arg, "64") == 0 ? 64 : 0;
            if (!slots) printf("usage: ps3 qos 8|16|64 (5|10|40 ms)\n");
            else if (!ps3_bt_is_connected())
                printf("PS3 HID is not connected\n");
            else printf("PS3 QoS request: %s (watch asynchronous completion)\n",
                        esp_err_to_name(ps3_bt_request_qos(slots)));
        } else if (strcmp(sub, "flow") == 0) {
            char *arg = strtok_r(NULL, " \t\r\n", &saveptr);
            if (arg && (strcmp(arg, "on") == 0 || strcmp(arg, "off") == 0))
                ps3_bt_set_bounded(strcmp(arg, "on") == 0);
            else printf("usage: ps3 flow on|off\n");
        } else if (strcmp(sub, "info") == 0) {
            uint8_t local[6], target[6];
            ps3_bt_get_local_mac(local);
            char lstr[BRIDGE_MAC_STR_LEN], tstr[BRIDGE_MAC_STR_LEN] = "--";
            bridge_bda_to_str(local, lstr);
            if (ps3_bt_has_target(target)) bridge_bda_to_str(target, tstr);
            printf("PS3 emulation local MAC: %s\nSaved PS3 MAC: %s\nRegistered: %s\n",
                   lstr, tstr, ps3_bt_is_registered() ? "yes" : "no");
            fflush(stdout);
        } else {
            printf("usage: ps3 connect <MAC>|disconnect|forget|info\n");
        }
    } else if (strcmp(cmd, "screen") == 0) {
        char *arg = strtok_r(NULL, " \t\r\n", &saveptr);
        if (!arg) {
            printf("usage: screen dashboard|connections|inputs|system|next\n");
        } else if (strcmp(arg, "next") == 0) {
            display_next_screen();
            printf("Requested next screen\n");
        } else {
            display_screen_t screen;
            bool valid = true;
            if (strcmp(arg, "dashboard") == 0) screen = DISPLAY_SCREEN_DASHBOARD;
            else if (strcmp(arg, "connections") == 0) screen = DISPLAY_SCREEN_CONNECTIONS;
            else if (strcmp(arg, "inputs") == 0) screen = DISPLAY_SCREEN_INPUTS;
            else if (strcmp(arg, "system") == 0) screen = DISPLAY_SCREEN_SYSTEM;
            else { valid = false; screen = DISPLAY_SCREEN_DASHBOARD; }
            if (!valid) {
                printf("unknown screen '%s'\n", arg);
            } else {
                display_request_screen(screen);
                printf("Requested screen %s\n", display_screen_name(screen));
            }
        }
        fflush(stdout);
    } else if (strcmp(cmd, "rot") == 0) {
        char *arg = strtok_r(NULL, " \t\r\n", &saveptr);
        if (!arg) {
            printf("rotation is %s\n", display_get_auto_rotate() ? "on" : "off");
        } else if (strcmp(arg, "on") == 0 || strcmp(arg, "1") == 0) {
            display_set_auto_rotate(true);
            printf("rotation on\n");
        } else if (strcmp(arg, "off") == 0 || strcmp(arg, "0") == 0) {
            display_set_auto_rotate(false);
            printf("rotation off\n");
        } else {
            printf("usage: rot on|off\n");
        }
        fflush(stdout);
    } else if (strcmp(cmd, "reboot") == 0) {
        if (ps3_bt_is_connected()) {
            printf("Closing PS3 link before reboot...\n");
            fflush(stdout);
            ps3_bt_request_disconnect();
            for (int i = 0; i < 15 && ps3_bt_is_connected(); ++i) {
                vTaskDelay(pdMS_TO_TICKS(100));
            }
        }
        printf("Rebooting...\n");
        fflush(stdout);
        vTaskDelay(pdMS_TO_TICKS(300));
        esp_restart();
    } else {
        printf("Unknown command '%s'. Type 'help'.\n", cmd);
        fflush(stdout);
    }
}

static void diag_task(void *arg)
{
    (void)arg;
    char line[DIAG_LINE_MAX];
    size_t pos = 0;

    /* Use the UART driver for blocking RX instead of stdio stdin: newlib's
     * stdin on the ESP32 console is non-blocking, so fgets() returns NULL
     * immediately when no byte is pending. */
    esp_err_t err = uart_driver_install(UART_NUM_0, 512, 0, 0, NULL, 0);
    if (err != ESP_OK) {
        ESP_LOGW("diag", "UART0 driver install failed: %s; serial commands disabled",
                 esp_err_to_name(err));
        vTaskDelete(NULL);
        return;
    }

    printf("\n");
    printf("   ▌        ▞▀▖      ▞▀▖\n"
           "▚▗▘▛▀▖▞▀▖▚▗▘ ▗▘▛▀▖▞▀▘ ▄▘\n"
           "▗▚ ▌ ▌▌ ▌▗▚ ▗▘ ▙▄▘▝▀▖▖ ▌\n"
           "▘ ▘▀▀ ▝▀ ▘ ▘▀▀▘▌  ▀▀ ▝▀ \n");
    printf("\nSerial diagnostic console ready. Type 'help' for commands.\n");
    printf("quiet on; reports are change-driven. Type status or latency to inspect.\n");
    printf("xbox-ps3> ");
    fflush(stdout);

    bool last_cr = false;
    while (1) {
        print_report_samples();
        uint8_t ch;
        int n = uart_read_bytes(UART_NUM_0, &ch, 1, pdMS_TO_TICKS(100));
        if (n <= 0) {
            continue;
        }
        if (ch == '\r' || ch == '\n') {
            /* Treat CRLF as a single line terminator. */
            if (ch == '\n' && last_cr) {
                last_cr = false;
                continue;
            }
            last_cr = (ch == '\r');
            if (pos > 0) {
                line[pos] = '\0';
                printf("\n");
                handle_command(line);
                pos = 0;
            }
            printf("xbox-ps3> ");
            fflush(stdout);
        } else if (ch == 0x08 || ch == 0x7F) {
            last_cr = false;
            if (pos > 0) {
                pos--;
                printf("\b \b");
                fflush(stdout);
            }
        } else if (ch >= 0x20 && ch < 0x7F) {
            last_cr = false;
            if (pos + 1 < sizeof(line)) {
                line[pos++] = (char)ch;
                /* Echo so the user sees typed characters in a terminal. */
                putchar(ch);
                fflush(stdout);
            }
        } else if (ch == 0x03) {
            last_cr = false;
            /* Ctrl-C: discard pending line. */
            pos = 0;
            printf("^C\nxbox-ps3> ");
            fflush(stdout);
        }
    }
}

void diag_start(void)
{
    xTaskCreatePinnedToCore(diag_task, "diag", DIAG_TASK_STACK, NULL, DIAG_TASK_PRIO, NULL, BRIDGE_APP_TASK_CORE);
}

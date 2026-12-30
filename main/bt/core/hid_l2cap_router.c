/*
 * Classic Bluetooth HID dual-role L2CAP router.
 *
 * ESP-IDF's Bluedroid HID host and HID device stacks both register the fixed
 * HID L2CAP PSMs (0x0011 control, 0x0013 interrupt). L2CA_Register() keeps a
 * single registration block per PSM and simply overwrites its callbacks, so
 * whichever profile registers last receives every connection/event for that
 * PSM. With both roles enabled, an incoming PS3 HID connection was delivered
 * to the HID host stack (which then tried an SDP query against the PS3 and
 * failed with ERR_SDP), while the PS3 HID device stack never saw the link.
 *
 * This translation unit is linked with:
 *   -Wl,--wrap=hidd_conn_reg
 *   -Wl,--wrap=hidh_conn_reg
 *   -Wl,--wrap=L2CA_Register
 *   -Wl,--wrap=L2CA_ConnectReq
 *   -Wl,--wrap=L2CA_DataWrite
 *
 * It remembers both callback tables per HID PSM:
 *   - Incoming connections always use the HID device table (the PS3 is the
 *     HID host connecting to our emulated controller). The device table is
 *     installed through a logging proxy so every HIDP packet from the PS3 is
 *     visible on the serial console.
 *   - Outgoing connections select the table by target address: the Xbox
 *     controller uses the HID host table, the PS3 uses the HID device table.
 *   - For each outgoing channel L2CA_SetConnectionCallbacks() installs a
 *     per-CID callback table so the two roles can coexist on separate ACL
 *     links at the same time.
 */

#include <stdbool.h>
#include <stdint.h>
#include <stdio.h>
#include <string.h>

#include "esp_log.h"
#include "esp_timer.h"
#include "freertos/FreeRTOS.h"
#include "freertos/queue.h"
#include "ps3_tx_gate.h"
#include "xbox_bt.h"
#include "controller_state.h"
#include "hid_l2cap_router.h"
#include "latency.h"
#include "latency_trace.h"
#include "ps3_bt.h"
#include "diagnostics.h"
#include "time_util.h"

static const char *TAG = "hid_router";

#define HID_PSM_CONTROL   0x0011
#define HID_PSM_INTERRUPT 0x0013

#define HID_APPL_NUM_WORDS 12 /* 11 standard fields + optional LE reconfig */

typedef enum {
    REG_ROLE_UNKNOWN = 0,
    REG_ROLE_HOST,
    REG_ROLE_DEVICE,
} reg_role_t;

/* Broadcom/Bluedroid BT_HDR layout (stack/bt_types.h).  Only the fixed header
 * and the trailing payload are needed here; the board only compiles Classic
 * BR/EDR. */
typedef struct {
    uint16_t event;
    uint16_t len;
    uint16_t offset;
    uint16_t layer_specific;
    uint8_t data[];
} router_bt_hdr_t;

typedef void (*cb_connect_ind_t)(uint8_t *bd_addr, uint16_t cid, uint16_t psm, uint8_t id);
typedef void (*cb_connect_cfm_t)(uint16_t cid, uint16_t result);
typedef void (*cb_connect_pnd_t)(uint16_t cid);
typedef void (*cb_config_ind_t)(uint16_t cid, void *cfg);
typedef void (*cb_config_cfm_t)(uint16_t cid, void *cfg);
typedef void (*cb_disconnect_ind_t)(uint16_t cid, bool ack_needed);
typedef void (*cb_disconnect_cfm_t)(uint16_t cid, uint16_t result);
typedef void (*cb_qos_t)(uint8_t *bd_addr);
typedef void (*cb_data_ind_t)(uint16_t cid, void *p_msg);
typedef void (*cb_cong_t)(uint16_t cid, bool congested);
typedef void (*cb_tx_complete_t)(uint16_t cid, uint16_t num_sdu);

typedef struct {
    cb_connect_ind_t connect_ind;
    cb_connect_cfm_t connect_cfm;
    cb_connect_pnd_t connect_pnd;
    cb_config_ind_t config_ind;
    cb_config_cfm_t config_cfm;
    cb_disconnect_ind_t disconnect_ind;
    cb_disconnect_cfm_t disconnect_cfm;
    cb_qos_t qos_ind;
    cb_data_ind_t data_ind;
    cb_cong_t cong_ind;
    cb_tx_complete_t tx_complete;
    void *le_reconfig_ind;
} router_appl_info_t;

static reg_role_t s_reg_role = REG_ROLE_UNKNOWN;
static const void *s_host_cb[2];
static const void *s_dev_cb[2];
static router_appl_info_t s_dev_proxy[2];

/* Track active L2CAP CIDs so raw data/event logs can name the PSM/role. */
typedef struct {
    uint16_t cid;
    uint16_t psm;
    bool incoming;
    bool device;
    bool valid;
} cid_info_t;

#define CID_MAP_SIZE 12
static cid_info_t s_cid_map[CID_MAP_SIZE];

static uint32_t s_last_tx_log_ms;
static uint32_t s_last_tx_report_log_ms;

/* Depth-1 latest-state slot shared with the Classic transmitter. The Xbox
 * HID callback overwrites it without blocking; stale intermediate frames are
 * dropped instead of forming a FIFO. */
static QueueHandle_t s_latest_input_q;

extern uint8_t __real_hidd_conn_reg(void);
extern uint8_t __real_hidh_conn_reg(void);
extern uint16_t __real_L2CA_Register(uint16_t psm, const void *p_cb_info);
extern uint16_t __real_L2CA_ConnectReq(uint16_t psm, uint8_t *p_bd_addr);
extern uint8_t __real_L2CA_DataWrite(uint16_t cid, void *p_msg);
/* A count of zero queries depth without flushing or modifying the queue. */
extern uint16_t L2CA_FlushChannel(uint16_t cid, uint16_t num_to_flush);
extern bool L2CA_SetConnectionCallbacks(uint16_t local_cid,
                                        const void *callbacks);

static int psm_index(uint16_t psm)
{
    if (psm == HID_PSM_CONTROL) return 0;
    if (psm == HID_PSM_INTERRUPT) return 1;
    return -1;
}

static void parse_hidp_header(uint8_t byte, const char **name, uint8_t *param)
{
    uint8_t type = (uint8_t)(byte >> 4);
    *param = (uint8_t)(byte & 0x0F);
    switch (type) {
    case 0x0: *name = "HANDSHAKE"; break;
    case 0x1: *name = "CONTROL"; break;
    case 0x4: *name = "GET_REPORT"; break;
    case 0x5: *name = "SET_REPORT"; break;
    case 0x6: *name = "GET_PROTOCOL"; break;
    case 0x7: *name = "SET_PROTOCOL"; break;
    case 0x8: *name = "GET_IDLE"; break;
    case 0x9: *name = "SET_IDLE"; break;
    case 0xA: *name = "DATA"; break;
    default:  *name = "?"; break;
    }
}

static void format_hex(const uint8_t *data, uint16_t len, char *out, size_t cap)
{
    size_t pos = 0;
    if (cap == 0) return;
    out[0] = '\0';
    for (uint16_t i = 0; i < len && pos + 4 < cap; i++) {
        pos += (size_t)snprintf(out + pos, cap - pos, "%02X ", data[i]);
    }
    if (len > 0 && pos + 4 < cap) {
        /* keep trailing space out of the way */
    }
}

static void log_packet(const char *dir, uint16_t cid, const router_bt_hdr_t *hdr)
{
    if (!hdr || hdr->len < 1) {
        ESP_LOGI(TAG, "%s cid=0x%04x empty", dir, cid);
        return;
    }
    const uint8_t *data = hdr->data + hdr->offset;
    uint16_t len = hdr->len;
    const char *name;
    uint8_t param;
    parse_hidp_header(data[0], &name, &param);
    char hex[3 * 18 + 4];
    uint16_t shown = len < 16 ? len : 16;
    format_hex(data, shown, hex, sizeof(hex));
    ESP_LOGI(TAG, "%s cid=0x%04x hdr=0x%02X %s param=0x%X len=%u [%s%s]",
             dir, cid, data[0], name, param, (unsigned)len, hex,
             len > shown ? "..." : "");
}

static void cid_map_add(uint16_t cid, uint16_t psm, bool incoming)
{
    if (cid == 0) return;
    for (int i = 0; i < CID_MAP_SIZE; i++) {
        if (s_cid_map[i].valid && s_cid_map[i].cid == cid) {
            s_cid_map[i].psm = psm;
            s_cid_map[i].incoming = incoming;
            return;
        }
    }
    for (int i = 0; i < CID_MAP_SIZE; i++) {
        if (!s_cid_map[i].valid) {
            s_cid_map[i].cid = cid;
            s_cid_map[i].psm = psm;
            s_cid_map[i].incoming = incoming;
            s_cid_map[i].valid = true;
            return;
        }
    }
}

static void cid_map_remove(uint16_t cid)
{
    ps3_tx_gate_disconnect(cid);
    for (int i = 0; i < CID_MAP_SIZE; i++) {
        if (s_cid_map[i].valid && s_cid_map[i].cid == cid) {
            s_cid_map[i].valid = false;
            return;
        }
    }
}

static const cid_info_t *cid_map_find(uint16_t cid)
{
    for (int i = 0; i < CID_MAP_SIZE; i++) {
        if (s_cid_map[i].valid && s_cid_map[i].cid == cid) {
            return &s_cid_map[i];
        }
    }
    return NULL;
}

static int cid_psm_index(uint16_t cid)
{
    const cid_info_t *info = cid_map_find(cid);
    if (!info) return -1;
    return psm_index(info->psm);
}

/* ---- Incoming HID device callback proxy ---- */

static void proxy_connect_ind(uint8_t *bd_addr, uint16_t cid, uint16_t psm, uint8_t id)
{
    int idx = psm_index(psm);
    ESP_LOGI(TAG, "RX connect_ind bda=%02X:%02X:%02X:%02X:%02X:%02X psm=0x%04x cid=0x%04x id=%u",
             bd_addr ? bd_addr[0] : 0, bd_addr ? bd_addr[1] : 0,
             bd_addr ? bd_addr[2] : 0, bd_addr ? bd_addr[3] : 0,
             bd_addr ? bd_addr[4] : 0, bd_addr ? bd_addr[5] : 0,
             psm, cid, id);
    if (idx < 0 || s_dev_cb[idx] == NULL) return;
    cid_map_add(cid, psm, true);
    cid_info_t *entry = (cid_info_t *)cid_map_find(cid);
    if (entry) entry->device = true;
    const router_appl_info_t *real = (const router_appl_info_t *)s_dev_cb[idx];
    if (real->connect_ind) {
        real->connect_ind(bd_addr, cid, psm, id);
    }
}

static void proxy_connect_cfm(uint16_t cid, uint16_t result)
{
    int idx = cid_psm_index(cid);
    ESP_LOGI(TAG, "RX connect_cfm cid=0x%04x result=%u", cid, result);
    if (idx < 0) {
        cid_map_remove(cid);
        return;
    }
    const router_appl_info_t *real = (const router_appl_info_t *)s_dev_cb[idx];
    if (real && real->connect_cfm) {
        real->connect_cfm(cid, result);
    }
    if (result != 0) cid_map_remove(cid);
}

static void proxy_connect_pnd(uint16_t cid)
{
    ESP_LOGI(TAG, "RX connect_pnd cid=0x%04x", cid);
}

static void proxy_config_ind(uint16_t cid, void *cfg)
{
    int idx = cid_psm_index(cid);
    trace_l2cap_config(cid, cfg, 1);
    ESP_LOGI(TAG, "RX config_ind cid=0x%04x", cid);
    if (idx < 0) return;
    const router_appl_info_t *real = (const router_appl_info_t *)s_dev_cb[idx];
    if (real && real->config_ind) {
        real->config_ind(cid, cfg);
    }
}

static void proxy_config_cfm(uint16_t cid, void *cfg)
{
    int idx = cid_psm_index(cid);
    trace_l2cap_config(cid, cfg, 2);
    ESP_LOGI(TAG, "RX config_cfm cid=0x%04x", cid);
    if (idx < 0) return;
    const router_appl_info_t *real = (const router_appl_info_t *)s_dev_cb[idx];
    if (real && real->config_cfm) {
        real->config_cfm(cid, cfg);
    }
}

static void proxy_disconnect_ind(uint16_t cid, bool ack_needed)
{
    int idx = cid_psm_index(cid);
    const cid_info_t *info = cid_map_find(cid);
    ESP_LOGI(TAG, "RX disconnect_ind cid=0x%04x psm=0x%04x ack=%d",
             cid, info ? info->psm : 0, ack_needed ? 1 : 0);
    if (idx < 0) {
        cid_map_remove(cid);
        return;
    }
    const router_appl_info_t *real = (const router_appl_info_t *)s_dev_cb[idx];
    if (real && real->disconnect_ind) {
        real->disconnect_ind(cid, ack_needed);
    }
    cid_map_remove(cid);
}

static void proxy_disconnect_cfm(uint16_t cid, uint16_t result)
{
    int idx = cid_psm_index(cid);
    const cid_info_t *info = cid_map_find(cid);
    ESP_LOGI(TAG, "RX disconnect_cfm cid=0x%04x psm=0x%04x result=%u",
             cid, info ? info->psm : 0, result);
    if (idx < 0) {
        cid_map_remove(cid);
        return;
    }
    const router_appl_info_t *real = (const router_appl_info_t *)s_dev_cb[idx];
    if (real && real->disconnect_cfm) {
        real->disconnect_cfm(cid, result);
    }
    cid_map_remove(cid);
}

static void proxy_data_ind(uint16_t cid, void *p_msg)
{
    int idx = cid_psm_index(cid);
    const router_bt_hdr_t *hdr = (const router_bt_hdr_t *)p_msg;
    if (idx == 0 || bridge_get_diag_verbose()) log_packet("RX", cid, hdr);
    if (idx < 0 || s_dev_cb[idx] == NULL) {
        ESP_LOGW(TAG, "RX data for unknown cid=0x%04x dropped", cid);
        return;
    }
    const router_appl_info_t *real = (const router_appl_info_t *)s_dev_cb[idx];
    if (real && real->data_ind) {
        real->data_ind(cid, p_msg);
    }
}

static void proxy_cong_ind(uint16_t cid, bool congested)
{
    int idx = cid_psm_index(cid);
    if (idx < 0) return;
    if (idx == 1) {
        ps3_bt_on_congestion(congested);
        trace_event(TRACE_CONGESTION, esp_timer_get_time(), congested);
    }
    if (idx == 1 && congested) bridge_note_ps3_congestion();
    const router_appl_info_t *real = (const router_appl_info_t *)s_dev_cb[idx];
    if (real && real->cong_ind) {
        real->cong_ind(cid, congested);
    }
}

static void proxy_tx_complete(uint16_t cid, uint16_t num_sdu)
{
    int idx = cid_psm_index(cid);
    if (idx == 1) {
        trace_event(TRACE_HANDOFF, esp_timer_get_time(), num_sdu);
        ps3_bt_on_input_handoff(num_sdu);
    }
    if (idx >= 0) {
        const router_appl_info_t *real = s_dev_cb[idx];
        if (real && real->tx_complete) real->tx_complete(cid, num_sdu);
    }
}

static void dummy_tx_complete(uint16_t cid, uint16_t num_sdu)
{
    (void)cid;
    (void)num_sdu;
}

static void init_proxy_table(int idx)
{
    router_appl_info_t *p = &s_dev_proxy[idx];
    memset(p, 0, sizeof(*p));
    p->connect_ind = proxy_connect_ind;
    p->connect_cfm = proxy_connect_cfm;
    p->connect_pnd = proxy_connect_pnd;
    p->config_ind = proxy_config_ind;
    p->config_cfm = proxy_config_cfm;
    p->disconnect_ind = proxy_disconnect_ind;
    p->disconnect_cfm = proxy_disconnect_cfm;
    p->qos_ind = NULL;
    p->data_ind = proxy_data_ind;
    p->cong_ind = proxy_cong_ind;
    p->tx_complete = proxy_tx_complete;
    p->le_reconfig_ind = NULL;
}

void hid_l2cap_router_init(void)
{
    /* Calling this from bt_glue_init() ensures this object file is pulled out
     * of libmain.a so the --wrap symbols resolve. */
    for (int i = 0; i < 2; i++) {
        init_proxy_table(i);
    }
    memset(s_cid_map, 0, sizeof(s_cid_map));
    if (!s_latest_input_q) {
        s_latest_input_q = xQueueCreate(1, sizeof(input_sample_t));
        if (!s_latest_input_q) {
            ESP_LOGE(TAG, "Could not create latest-input queue");
        }
    }
}

void hid_l2cap_router_post_latest_input(const input_sample_t *sample)
{
    if (s_latest_input_q && sample) {
        (void)xQueueOverwrite(s_latest_input_q, sample);
    }
}

bool hid_l2cap_router_peek_latest_input(input_sample_t *out)
{
    if (!s_latest_input_q || !out) return false;
    return xQueuePeek(s_latest_input_q, out, 0) == pdTRUE;
}

uint8_t __wrap_hidh_conn_reg(void)
{
    s_reg_role = REG_ROLE_HOST;
    uint8_t ret = __real_hidh_conn_reg();
    s_reg_role = REG_ROLE_UNKNOWN;
    return ret;
}

uint8_t __wrap_hidd_conn_reg(void)
{
    s_reg_role = REG_ROLE_DEVICE;
    uint8_t ret = __real_hidd_conn_reg();
    s_reg_role = REG_ROLE_UNKNOWN;
    return ret;
}

uint16_t __wrap_L2CA_Register(uint16_t psm, const void *p_cb_info)
{
    int idx = psm_index(psm);
    if (idx < 0 || p_cb_info == NULL) {
        return __real_L2CA_Register(psm, p_cb_info);
    }

    if (s_reg_role == REG_ROLE_DEVICE) {
        s_dev_cb[idx] = p_cb_info;
        init_proxy_table(idx);
        uint16_t ret = __real_L2CA_Register(psm, &s_dev_proxy[idx]);
        ESP_LOGI(TAG, "HID device registered PSM 0x%04x (proxy)", psm);
        return ret;
    }

    if (s_reg_role == REG_ROLE_HOST) {
        s_host_cb[idx] = p_cb_info;
        uint16_t ret = __real_L2CA_Register(psm, p_cb_info);
        if (s_dev_cb[idx] != NULL) {
            /* Keep incoming HID connections routed to the device role even
             * when the host profile registers after the device profile. */
            __real_L2CA_Register(psm, &s_dev_proxy[idx]);
        }
        ESP_LOGI(TAG, "HID host registered PSM 0x%04x", psm);
        return ret;
    }

    return __real_L2CA_Register(psm, p_cb_info);
}

uint16_t __wrap_L2CA_ConnectReq(uint16_t psm, uint8_t *p_bd_addr)
{
    uint16_t cid = __real_L2CA_ConnectReq(psm, p_bd_addr);
    int idx = psm_index(psm);
    if (cid == 0 || idx < 0 || p_bd_addr == NULL) {
        return cid;
    }

    bool for_xbox = xbox_bt_bda_is_target(p_bd_addr);
    cid_map_add(cid, psm, false);
    cid_info_t *entry = (cid_info_t *)cid_map_find(cid);
    if (entry) entry->device = !for_xbox;
    const void *cb = for_xbox ? s_host_cb[idx] : s_dev_cb[idx];
    if (cb == NULL) {
        cb = for_xbox ? s_dev_cb[idx] : s_host_cb[idx];
    }
    if (cb == NULL) {
        return cid;
    }

    uintptr_t words[HID_APPL_NUM_WORDS] = {0};
    memcpy(words, cb, 11 * sizeof(uintptr_t));
    if (!for_xbox) {
        words[3] = (uintptr_t)proxy_config_ind;
        words[4] = (uintptr_t)proxy_config_cfm;
        words[9] = (uintptr_t)proxy_cong_ind;
        words[10] = (uintptr_t)proxy_tx_complete;
    }
    /* L2CA_SetConnectionCallbacks() asserts a NULL connect indication and a
     * non-NULL TX-complete callback; the HID tables provide neither. */
    words[0] = 0;
    if (words[10] == 0) {
        words[10] = (uintptr_t)dummy_tx_complete;
    }

    bool ok = L2CA_SetConnectionCallbacks(cid, words);
    ESP_LOGI(TAG, "PSM 0x%04x CID 0x%04x -> %s callbacks (%s)",
             psm, cid, for_xbox ? "HID host" : "HID device",
             ok ? "ok" : "failed");
    return cid;
}

uint8_t __wrap_L2CA_DataWrite(uint16_t cid, void *p_msg)
{
    const cid_info_t *info = cid_map_find(cid);
    const router_bt_hdr_t *hdr = (const router_bt_hdr_t *)p_msg;
    if (info && hdr && hdr->len >= 1) {
        if (info->device && info->psm == HID_PSM_INTERRUPT) {
            bridge_note_ps3_queue(L2CA_FlushChannel(cid, 0));
        }
        const uint8_t *data = hdr->data + hdr->offset;
        uint8_t type = (uint8_t)(data[0] >> 4);
        uint32_t now = now_ms();
        if (type != 0xA) {
            log_packet("TX", cid, hdr);
        } else if (bridge_get_diag_verbose() && (now - s_last_tx_log_ms) >= 200) {
            s_last_tx_log_ms = now;
            if ((now - s_last_tx_report_log_ms) >= 1000) {
                s_last_tx_report_log_ms = now;
                log_packet("TX", cid, hdr);
            }
        }
    }
    /* DataWrite owns p_msg on all returns; inspect identity before calling. */
    bool input = info && info->device && info->psm == HID_PSM_INTERRUPT &&
                 hdr && hdr->len >= 2 && hdr->data[hdr->offset] == 0xA1 &&
                 hdr->data[hdr->offset + 1] == 1;
    if (input) ps3_tx_gate_begin(cid);
    uint8_t result = __real_L2CA_DataWrite(cid, p_msg);
    if (input) ps3_tx_gate_update();
    /* 0 = failed, 1 = accepted, 2 = accepted/congested in IDF 5.5.7. */
    /* HID_DevSendReport wrapper accounts for failure exactly once. */
    if (input) bridge_note_ps3_queue(L2CA_FlushChannel(cid, 0));
    return result;
}

/* ---- Stack-thread HIDD teardown ----
 *
 * The public esp_bt_hid_device_disconnect() path cannot cancel a pending HIDD
 * setup: BTC reports BUSY (or NO_CONNECTION) and HIDD refuses to disconnect
 * while its state is still HIDD_DEV_NO_CONN. BTA_HdAddDevice() is accepted in
 * both BTA idle and connected states and its action calls HID_DevPlugDevice()
 * on the Bluetooth stack thread. Intercepting that call with a pending drop
 * request lets us reset pending L2CAP/HIDD state and force the ACL down from
 * the stack thread without modifying ESP-IDF. */
#define TEARDOWN_QUEUE_DEPTH 4u
#define ROUTER_HID_SUCCESS 0
#define ROUTER_BT_TRANSPORT_BR_EDR 1
#define ROUTER_HCI_ERR_PEER_USER 0x13
#define ROUTER_HCI_INVALID_HANDLE 0xFFFFu

typedef struct {
    uint32_t seq;
    uint8_t bda[6];
    bool restore_plug;
} teardown_req_t;

static teardown_req_t s_teardown_q[TEARDOWN_QUEUE_DEPTH];
static uint32_t s_teardown_head;
static uint32_t s_teardown_tail;
static uint32_t s_teardown_next_seq;
static uint32_t s_teardown_completed_seq;
static portMUX_TYPE s_teardown_mux = portMUX_INITIALIZER_UNLOCKED;

/* Confirmed internal ABI from the pinned IDF 5.5.7 stack headers:
 * bta/bta_hd_api.h, stack/hidd_api.h, stack/hid/include/hid_int.h,
 * stack/l2c_api.h, stack/btm_api.h and stack/hcimsgs.h.
 * BD_ADDR parameters decay to uint8_t *; HID_DevGetDevice takes BD_ADDR *. */
extern void BTA_HdAddDevice(uint8_t *addr);
extern uint8_t HID_DevGetDevice(uint8_t (*addr)[6]);
extern uint8_t HID_DevUnplugDevice(uint8_t *addr);
extern uint8_t hidd_conn_disconnect(void);
extern bool L2CA_SetIdleTimeoutByBdAddr(uint8_t *bd_addr, uint16_t timeout,
                                        uint8_t transport);
extern uint16_t BTM_GetHCIConnHandle(uint8_t *remote_bda, uint8_t transport);
extern bool btsnd_hcic_disconnect(uint16_t handle, uint8_t reason);
extern uint8_t __real_HID_DevPlugDevice(uint8_t *addr);

uint32_t hid_l2cap_request_teardown(const uint8_t bda[6], bool restore_plug)
{
    if (!bda) return 0;
    teardown_req_t req;
    memset(&req, 0, sizeof(req));
    memcpy(req.bda, bda, sizeof(req.bda));
    req.restore_plug = restore_plug;

    portENTER_CRITICAL(&s_teardown_mux);
    if (s_teardown_head - s_teardown_tail >= TEARDOWN_QUEUE_DEPTH) {
        portEXIT_CRITICAL(&s_teardown_mux);
        ESP_LOGW(TAG, "Teardown queue full; dropping request");
        return 0;
    }
    s_teardown_next_seq++;
    if (s_teardown_next_seq == 0) s_teardown_next_seq = 1;
    req.seq = s_teardown_next_seq;
    s_teardown_q[s_teardown_head % TEARDOWN_QUEUE_DEPTH] = req;
    s_teardown_head++;
    portEXIT_CRITICAL(&s_teardown_mux);

    BTA_HdAddDevice(req.bda);
    return req.seq;
}

bool hid_l2cap_teardown_done(uint32_t sequence)
{
    if (sequence == 0) return false;
    uint32_t completed;
    portENTER_CRITICAL(&s_teardown_mux);
    completed = s_teardown_completed_seq;
    portEXIT_CRITICAL(&s_teardown_mux);
    return (int32_t)(completed - sequence) >= 0;
}

uint8_t __wrap_HID_DevPlugDevice(uint8_t *addr)
{
    teardown_req_t req;
    bool found = false;
    memset(&req, 0, sizeof(req));
    if (addr) {
        portENTER_CRITICAL(&s_teardown_mux);
        uint32_t count = s_teardown_head - s_teardown_tail;
        for (uint32_t i = 0; i < count; i++) {
            uint32_t idx = (s_teardown_tail + i) % TEARDOWN_QUEUE_DEPTH;
            if (memcmp(s_teardown_q[idx].bda, addr, sizeof(req.bda)) == 0) {
                req = s_teardown_q[idx];
                for (uint32_t j = i; j + 1 < count; j++) {
                    uint32_t dst = (s_teardown_tail + j) % TEARDOWN_QUEUE_DEPTH;
                    uint32_t src = (s_teardown_tail + j + 1) % TEARDOWN_QUEUE_DEPTH;
                    s_teardown_q[dst] = s_teardown_q[src];
                }
                s_teardown_head--;
                found = true;
                break;
            }
        }
        portEXIT_CRITICAL(&s_teardown_mux);
    }
    if (!found) return __real_HID_DevPlugDevice(addr);

    uint8_t plugged[6];
    memset(plugged, 0, sizeof(plugged));
    bool matches = HID_DevGetDevice((uint8_t (*)[6])&plugged) == ROUTER_HID_SUCCESS &&
                   memcmp(plugged, req.bda, sizeof(req.bda)) == 0;
    if (matches) {
        (void)hidd_conn_disconnect();
        (void)HID_DevUnplugDevice(plugged);
    }
    (void)L2CA_SetIdleTimeoutByBdAddr(req.bda, 0, ROUTER_BT_TRANSPORT_BR_EDR);
    uint16_t handle = BTM_GetHCIConnHandle(req.bda, ROUTER_BT_TRANSPORT_BR_EDR);
    if (handle != ROUTER_HCI_INVALID_HANDLE) {
        (void)btsnd_hcic_disconnect(handle, ROUTER_HCI_ERR_PEER_USER);
    }
    if (req.restore_plug) {
        (void)__real_HID_DevPlugDevice(req.bda);
    }

    portENTER_CRITICAL(&s_teardown_mux);
    if ((int32_t)(req.seq - s_teardown_completed_seq) > 0) {
        s_teardown_completed_seq = req.seq;
    }
    portEXIT_CRITICAL(&s_teardown_mux);
    return ROUTER_HID_SUCCESS;
}

/* Trace standard Classic capability exchange before L2CAP is released.
 * These wrappers only log and forward; they do not alter negotiation. */
extern uint8_t __real_btsnd_hcic_rmt_features_req(uint16_t handle);
extern uint8_t __real_btsnd_hcic_rmt_ext_features(uint16_t handle, uint8_t page);
extern void __real_btm_read_remote_features_complete(uint8_t *event);
extern void __real_btm_read_remote_ext_features_complete(uint8_t *event);

uint8_t __wrap_btsnd_hcic_rmt_features_req(uint16_t handle)
{
    uint8_t result = __real_btsnd_hcic_rmt_features_req(handle);
    ESP_LOGI(TAG, "Classic remote features requested handle=0x%04x queued=%u", handle, result);
    return result;
}

uint8_t __wrap_btsnd_hcic_rmt_ext_features(uint16_t handle, uint8_t page)
{
    uint8_t result = __real_btsnd_hcic_rmt_ext_features(handle, page);
    ESP_LOGI(TAG, "Classic extended features requested handle=0x%04x page=%u queued=%u",
             handle, page, result);
    return result;
}

void __wrap_btm_read_remote_features_complete(uint8_t *event)
{
    ESP_LOGI(TAG, "Classic remote features reply handle=0x%04x status=0x%02x",
             (unsigned)(event[1] | (event[2] << 8)), event[0]);
    __real_btm_read_remote_features_complete(event);
}

void __wrap_btm_read_remote_ext_features_complete(uint8_t *event)
{
    ESP_LOGI(TAG, "Classic extended features reply handle=0x%04x status=0x%02x page=%u max=%u",
             (unsigned)(event[1] | (event[2] << 8)), event[0], event[3], event[4]);
    __real_btm_read_remote_ext_features_complete(event);
}

/* Existing baseline disables the global power manager. No measured latency
 * claim is made here. E2 can restore it, then independently mask sniff in
 * PS3 link-policy writes. PS3 master scheduling still needs capture. */
extern void __real_bta_dm_init_pm(void);
extern void bta_dm_disable_pm(void);

void __wrap_bta_dm_init_pm(void)
{
    __real_bta_dm_init_pm();
#if !CONFIG_BRIDGE_EXP_RESTORE_PM
    bta_dm_disable_pm();
#endif
    ESP_LOGI(TAG, "Classic PM experiment restore=%d",
#ifdef CONFIG_BRIDGE_EXP_RESTORE_PM
             1
#else
             0
#endif
    );
}

/* Observe the same asynchronous HID result used to construct Bluedroid's
 * SEND_REPORT event, which esp_hid otherwise discards. ABI/constants are from
 * the pinned IDF 5.5.7 stack/hidd_api.h and hiddefs.h (uint8_t status).
 * Keep RX independent: this runs later on the Bluetooth stack thread. */
/* Read-only PM/role observation on the stack thread, once a second.
 * Signatures are the pinned IDF btm_api.h uint8_t status/mode/role ABI. */
extern uint8_t BTM_ReadPowerMode(uint8_t *bda, uint8_t *mode);
extern uint8_t BTM_GetRole(uint8_t *bda, uint8_t *role);
static void observe_ps3_radio(void)
{
    if (diag_is_quiet()) return;
    static int64_t last_query;
    static uint8_t last_mode = 0xff, last_role = 0xff;
    int64_t now = esp_timer_get_time();
    if (now - last_query < 1000000) return;
    last_query = now;
    uint8_t bda[6], mode = 0xff, role = 0xff;
    if (!ps3_bt_has_target(bda)) return;
    if (BTM_ReadPowerMode(bda, &mode) || BTM_GetRole(bda, &role)) return;
    if (mode != last_mode || role != last_role) {
        last_mode = mode; last_role = role;
        ESP_LOGI(TAG, "PS3 radio mode=%u (0 active,2 sniff), local role=%u (0 master,1 slave)",
                 mode, role);
    }
}

/* Confirmed internal ABI: stack/include/stack/btm_api.h, hcidefs.h;
 * default policy originates in bta/dm/bta_dm_act.c and btm/btm_acl.c.
 * No unsupported public GAP sniff function is used. Clearing hold/sniff/park
 * forces Active Mode only on both Classic links (PS3 and Classic Xbox). */
extern uint8_t __real_BTM_SetLinkPolicy(uint8_t *bda, uint16_t *settings);
uint8_t __wrap_BTM_SetLinkPolicy(uint8_t *bda, uint16_t *settings)
{
#if CONFIG_BRIDGE_EXP_DISABLE_SNIFF
    if (settings) {
        uint16_t policy = *settings & ~0x000E; /* HOLD | SNIFF | PARK */
        *settings = policy;
        uint8_t result = __real_BTM_SetLinkPolicy(bda, settings);
        trace_event(TRACE_POLICY, esp_timer_get_time(),
                    ((uint32_t)policy << 8) | result);
        return result;
    }
#endif
    return __real_BTM_SetLinkPolicy(bda, settings);
}

/* BOOLEAN is bool in bt/common/include/bt_common.h; signature confirmed
 * in stack/include/stack/l2c_api.h. Observe without changing negotiation. */
extern bool __real_L2CA_ConfigReq(uint16_t cid, void *cfg);
bool __wrap_L2CA_ConfigReq(uint16_t cid, void *cfg)
{
    const cid_info_t *info=cid_map_find(cid);
    if (info && info->device) trace_l2cap_config(cid,cfg,0);
    return __real_L2CA_ConfigReq(cid,cfg);
}

extern uint8_t __real_HID_DevSendReport(uint8_t channel, uint8_t type,
                                      uint8_t id, uint16_t len, uint8_t *data);
uint8_t __wrap_HID_DevSendReport(uint8_t channel, uint8_t type,
                                uint8_t id, uint16_t len, uint8_t *data)
{
    uint8_t status = __real_HID_DevSendReport(channel, type, id, len, data);
    if (channel == 0 && type == 1 && id == 1) observe_ps3_radio();
    if (channel == 0 && type == 1 && id == 1 && status != 0) {
        latency_send_failed();
        ps3_bt_on_input_rejected();
    }
    return status;
}


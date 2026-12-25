#include "esp_timer.h"
#include "latency_trace.h"
#include "bt_glue.h"

#include <string.h>

#include "adapter_status.h"
#include "config.h"
#include "controller_state.h"
#include "ps3_bt.h"
#include "xbox_ble.h"
#include "xbox_bt.h"

#include "esp_bt.h"
#include "esp_bt_main.h"
#include "esp_gap_bt_api.h"
#include "esp_log.h"
#include "esp_sdp_api.h"

static const char *TAG = "bt_glue";

static adapter_source_t source_for_bda(const uint8_t bda[6])
{
    return xbox_bt_bda_is_target(bda) ? ADAPTER_SOURCE_XBOX : ADAPTER_SOURCE_PS3;
}

static void note_auth_failure(const uint8_t bda[6], int status)
{
    adapter_source_t src = source_for_bda(bda);
    adapter_status_t st;
    adapter_status_get(&st);
    bool pairing_failed;
    if (src == ADAPTER_SOURCE_XBOX) {
        pairing_failed = (st.xbox_state == ADAPTER_XBOX_STATE_PAIRING ||
                          st.xbox_state == ADAPTER_XBOX_STATE_AUTHENTICATING);
    } else {
        pairing_failed = (st.ps3_state == ADAPTER_PS3_STATE_PAIRING);
    }
    adapter_status_note_error(src, status, pairing_failed);
}

static void sdp_cb(esp_sdp_cb_event_t event, esp_sdp_cb_param_t *param)
{
    switch (event) {
    case ESP_SDP_INIT_EVT:
        if (param->init.status == ESP_SDP_SUCCESS) {
            esp_bluetooth_sdp_dip_record_t dip = {
                .hdr = { .type = ESP_SDP_TYPE_DIP_SERVER },
                .vendor = PS3_VENDOR_ID,
                .vendor_id_source = ESP_SDP_VENDOR_ID_SRC_USB,
                .product = PS3_PRODUCT_ID,
                .version = PS3_VERSION,
                .primary_record = true,
            };
            esp_err_t err = esp_sdp_create_record((esp_bluetooth_sdp_record_t *)&dip);
            ESP_LOGI(TAG, "DIP SDP record (VID 0x%04X PID 0x%04X) create: %s",
                     PS3_VENDOR_ID, PS3_PRODUCT_ID, esp_err_to_name(err));
        } else {
            ESP_LOGW(TAG, "SDP init failed status=%d", param->init.status);
        }
        break;
    case ESP_SDP_DEINIT_EVT:
        ESP_LOGI(TAG, "SDP deinit status=%d", param->deinit.status);
        break;
    case ESP_SDP_CREATE_RECORD_COMP_EVT:
        ESP_LOGI(TAG, "SDP record created status=%d", param->create_record.status);
        break;
    default:
        break;
    }
}

static void gap_cb(esp_bt_gap_cb_event_t event, esp_bt_gap_cb_param_t *param)
{
    switch (event) {
    case ESP_BT_GAP_CFM_REQ_EVT:
        ESP_LOGI(TAG, "SSP confirm request from " ESP_BD_ADDR_STR " num=%06" PRIu32 " -> accept",
                 ESP_BD_ADDR_HEX(param->cfm_req.bda), param->cfm_req.num_val);
        if (xbox_bt_bda_is_target(param->cfm_req.bda)) {
            adapter_status_on_xbox_authenticating();
        }
        esp_bt_gap_ssp_confirm_reply(param->cfm_req.bda, true);
        break;

    case ESP_BT_GAP_PIN_REQ_EVT: {
        ESP_LOGI(TAG, "Legacy PIN request from " ESP_BD_ADDR_STR " min16=%d -> 0000",
                 ESP_BD_ADDR_HEX(param->pin_req.bda), param->pin_req.min_16_digit);
        if (xbox_bt_bda_is_target(param->pin_req.bda)) {
            adapter_status_on_xbox_authenticating();
        }
        esp_bt_pin_code_t pin = {0};
        if (param->pin_req.min_16_digit) {
            esp_bt_gap_pin_reply(param->pin_req.bda, true, 16, pin);
        } else {
            pin[0] = '0'; pin[1] = '0'; pin[2] = '0'; pin[3] = '0';
            esp_bt_gap_pin_reply(param->pin_req.bda, true, 4, pin);
        }
        break;
    }

    case ESP_BT_GAP_KEY_NOTIF_EVT:
        ESP_LOGI(TAG, "SSP passkey notification " ESP_BD_ADDR_STR " passkey=%06" PRIu32,
                 ESP_BD_ADDR_HEX(param->key_notif.bda), param->key_notif.passkey);
        if (xbox_bt_bda_is_target(param->key_notif.bda)) {
            adapter_status_on_xbox_authenticating();
        }
        break;

    case ESP_BT_GAP_KEY_REQ_EVT:
        ESP_LOGW(TAG, "SSP passkey requested by " ESP_BD_ADDR_STR, ESP_BD_ADDR_HEX(param->key_req.bda));
        break;

    case ESP_BT_GAP_AUTH_CMPL_EVT:
        ESP_LOGI(TAG, "Authentication complete " ESP_BD_ADDR_STR " status=%d name='%s'",
                 ESP_BD_ADDR_HEX(param->auth_cmpl.bda), param->auth_cmpl.stat,
                 param->auth_cmpl.device_name);
        if (param->auth_cmpl.stat != ESP_BT_STATUS_SUCCESS) {
            bridge_note_bt_error((int)param->auth_cmpl.stat);
            note_auth_failure(param->auth_cmpl.bda, (int)param->auth_cmpl.stat);
        }
        break;

    case ESP_BT_GAP_DISC_RES_EVT:
        break;

    case ESP_BT_GAP_DISC_STATE_CHANGED_EVT:
        ESP_LOGI(TAG, "Inquiry %s",
                 param->disc_st_chg.state == ESP_BT_GAP_DISCOVERY_STARTED ? "started" : "stopped");
        break;

    case ESP_BT_GAP_ACL_CONN_CMPL_STAT_EVT:
        ESP_LOGI(TAG, "ACL connect " ESP_BD_ADDR_STR " status=%d",
                 ESP_BD_ADDR_HEX(param->acl_conn_cmpl_stat.bda),
                 param->acl_conn_cmpl_stat.stat);
        if (param->acl_conn_cmpl_stat.stat != ESP_BT_STATUS_SUCCESS) {
            bridge_note_bt_error((int)param->acl_conn_cmpl_stat.stat);
            adapter_status_note_error(source_for_bda(param->acl_conn_cmpl_stat.bda),
                                      (int)param->acl_conn_cmpl_stat.stat, false);
        }
        break;

    case ESP_BT_GAP_ACL_DISCONN_CMPL_STAT_EVT:
        ESP_LOGI(TAG, "ACL disconnect " ESP_BD_ADDR_STR " reason=0x%x",
                 ESP_BD_ADDR_HEX(param->acl_disconn_cmpl_stat.bda),
                 param->acl_disconn_cmpl_stat.reason);
        break;

    case ESP_BT_GAP_QOS_CMPL_EVT:
        trace_event(TRACE_QOS, esp_timer_get_time(), (param->qos_cmpl.t_poll << 8) | param->qos_cmpl.stat);
        ESP_LOGI(TAG, "Classic QoS " ESP_BD_ADDR_STR " status=%u poll=%lu slots",
                 ESP_BD_ADDR_HEX(param->qos_cmpl.bda), param->qos_cmpl.stat,
                 (unsigned long)param->qos_cmpl.t_poll);
        break;

    case ESP_BT_GAP_MODE_CHG_EVT:
        trace_event(TRACE_MODE, esp_timer_get_time(), (param->mode_chg.interval << 8) | param->mode_chg.mode);
        ESP_LOGI(TAG, "Classic power mode " ESP_BD_ADDR_STR " mode=%u interval=%u slots",
                 ESP_BD_ADDR_HEX(param->mode_chg.bda), param->mode_chg.mode,
                 param->mode_chg.interval);
        break;

    default:
        ESP_LOGD(TAG, "GAP event %d", (int)event);
        break;
    }

    /* Forward all events to the two HID roles. */
    xbox_bt_on_gap_event(event, param);
    ps3_bt_on_gap_event(event, param);
}

void hid_l2cap_router_init(void);

static bool s_radio_scan_disabled;

void bt_glue_update_radio_scan(void)
{
    bool both_connected = xbox_bt_is_connected() && ps3_bt_is_connected();
    if (both_connected && !s_radio_scan_disabled) {
        s_radio_scan_disabled = true;
        esp_err_t err = esp_bt_gap_set_scan_mode(ESP_BT_NON_CONNECTABLE,
                                                 ESP_BT_NON_DISCOVERABLE);
        if (err != ESP_OK) {
            ESP_LOGW(TAG, "Disable Classic scan mode failed: %s", esp_err_to_name(err));
        }
        err = esp_bt_gap_cancel_discovery();
        if (err != ESP_OK) {
            ESP_LOGD(TAG, "No active Classic inquiry to cancel: %s", esp_err_to_name(err));
        }
        err = xbox_ble_scan_stop();
        if (err != ESP_OK) {
            ESP_LOGW(TAG, "Stop BLE scanning failed: %s", esp_err_to_name(err));
        }
        ESP_LOGI(TAG, "Xbox+PS3 connected: Classic scan and BLE scanning disabled");
    } else if (!both_connected && s_radio_scan_disabled) {
        s_radio_scan_disabled = false;
        esp_err_t err = esp_bt_gap_set_scan_mode(ESP_BT_CONNECTABLE,
                                                 ESP_BT_GENERAL_DISCOVERABLE);
        if (err != ESP_OK) {
            ESP_LOGW(TAG, "Restore Classic scan mode failed: %s", esp_err_to_name(err));
        } else {
            ESP_LOGI(TAG, "Xbox or PS3 link down: Classic scan mode restored");
        }
    }
}

esp_err_t bt_glue_init(void)
{
    hid_l2cap_router_init();
    esp_err_t err;

    esp_bt_controller_config_t bt_cfg = BT_CONTROLLER_INIT_CONFIG_DEFAULT();
    bt_cfg.mode = ESP_BT_MODE_BTDM;
    /* Keep connection counts from Kconfig: two Classic ACL links and no
     * synchronous audio links. Overriding these disagrees with SDK memory
     * reservations and reserves controller resources the bridge never uses. */

    err = esp_bt_controller_init(&bt_cfg);
    if (err != ESP_OK) {
        ESP_LOGE(TAG, "esp_bt_controller_init failed: %s", esp_err_to_name(err));
        return err;
    }
    err = esp_bt_controller_enable(ESP_BT_MODE_BTDM);
    if (err != ESP_OK) {
        ESP_LOGE(TAG, "esp_bt_controller_enable failed: %s", esp_err_to_name(err));
        return err;
    }

    esp_bluedroid_config_t bd_cfg = BT_BLUEDROID_INIT_CONFIG_DEFAULT();
    bd_cfg.ssp_en = true;
    bd_cfg.sc_en = false;
    err = esp_bluedroid_init_with_cfg(&bd_cfg);
    if (err != ESP_OK) {
        ESP_LOGE(TAG, "esp_bluedroid_init_with_cfg failed: %s", esp_err_to_name(err));
        return err;
    }
    err = esp_bluedroid_enable();
    if (err != ESP_OK) {
        ESP_LOGE(TAG, "esp_bluedroid_enable failed: %s", esp_err_to_name(err));
        return err;
    }

    err = esp_bt_gap_register_callback(gap_cb);
    if (err != ESP_OK) {
        ESP_LOGE(TAG, "esp_bt_gap_register_callback failed: %s", esp_err_to_name(err));
        return err;
    }

    /* IO capability NoInputNoOutput -> SSP Just Works for the Xbox controller;
     * legacy pairing falls back to PIN 0000 for the PS3. */
    esp_bt_io_cap_t iocap = ESP_BT_IO_CAP_NONE;
    esp_bt_gap_set_security_param(ESP_BT_SP_IOCAP_MODE, &iocap, sizeof(iocap));
    esp_bt_pin_code_t pin = {0};
    esp_bt_gap_set_pin(ESP_BT_PIN_TYPE_VARIABLE, 0, pin);

    esp_bt_gap_set_device_name(BRIDGE_DEVICE_NAME);

    esp_bt_cod_t cod = {
        .service = PS3_COD_SERVICE,
        .major = PS3_COD_MAJOR,
        .minor = PS3_COD_MINOR,
    };
    err = esp_bt_gap_set_cod(cod, ESP_BT_SET_COD_ALL);
    if (err != ESP_OK) {
        ESP_LOGW(TAG, "esp_bt_gap_set_cod failed: %s", esp_err_to_name(err));
    }

    /* Connectable and discoverable so the PS3 can register the bridge through
     * the XMB Bluetooth device menu. */
    err = esp_bt_gap_set_scan_mode(ESP_BT_CONNECTABLE, ESP_BT_GENERAL_DISCOVERABLE);
    if (err != ESP_OK) {
        ESP_LOGW(TAG, "esp_bt_gap_set_scan_mode failed: %s", esp_err_to_name(err));
    }

    esp_sdp_register_callback(sdp_cb);
    err = esp_sdp_init();
    if (err != ESP_OK) {
        ESP_LOGW(TAG, "esp_sdp_init failed: %s", esp_err_to_name(err));
    }

    ESP_LOGI(TAG, "Bluetooth Classic + BLE/Bluedroid initialised");
    return ESP_OK;
}

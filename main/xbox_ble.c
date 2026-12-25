#include "xbox_ble.h"
#include "config.h"
#include "xbox_bt.h"
#include "xbox_discovery.h"
#include "adapter_status.h"
#include "esp_gap_ble_api.h"
#include "esp_gattc_api.h"
#include "esp_hidh.h"
#include "esp_log.h"
#include <string.h>

static const char *TAG = "xbox_ble";
static volatile bool s_ready;
static volatile bool s_scanning;

esp_err_t xbox_ble_request_interval(uint16_t units)
{
    if (units != 6 && units != 12 && units != 24) return ESP_ERR_INVALID_ARG;
    esp_ble_conn_update_params_t timing = {
        .min_int = units, .max_int = units, .latency = 0, .timeout = 600,
    };
    if (!xbox_bt_is_connected() || !xbox_bt_has_target(timing.bda))
        return ESP_ERR_INVALID_STATE;
    esp_err_t err = esp_ble_gap_update_conn_params(&timing);
    ESP_LOGI(TAG, "Xbox BLE interval request units=%u: %s", units, esp_err_to_name(err));
    return err;
}

esp_err_t xbox_ble_request_fast_interval(const uint8_t bda[6])
{
    if (!bda) return ESP_ERR_INVALID_ARG;
    esp_ble_conn_update_params_t timing = {
        .min_int = BRIDGE_BLE_FAST_INTERVAL_UNITS,
        .max_int = BRIDGE_BLE_FAST_INTERVAL_UNITS,
        .latency = 0,
        .timeout = BRIDGE_BLE_FAST_TIMEOUT_UNITS,
    };
    memcpy(timing.bda, bda, sizeof(timing.bda));
    esp_err_t err = esp_ble_gap_update_conn_params(&timing);
    ESP_LOGI(TAG, "Xbox BLE fast interval units=%u timeout=%u: %s",
             timing.min_int, timing.timeout, esp_err_to_name(err));
    return err;
}

static void gap_event(esp_gap_ble_cb_event_t event, esp_ble_gap_cb_param_t *param)
{
    switch (event) {
    case ESP_GAP_BLE_SCAN_PARAM_SET_COMPLETE_EVT:
        s_ready = param->scan_param_cmpl.status == ESP_BT_STATUS_SUCCESS;
        ESP_LOGI(TAG, "BLE scan parameters status=%d", param->scan_param_cmpl.status);
        break;
    case ESP_GAP_BLE_SCAN_START_COMPLETE_EVT:
        if (param->scan_start_cmpl.status != ESP_BT_STATUS_SUCCESS) {
            s_scanning = false;
            ESP_LOGW(TAG, "BLE scan start failed status=%d", param->scan_start_cmpl.status);
            xbox_bt_on_ble_scan_done();
        }
        break;
    case ESP_GAP_BLE_SCAN_RESULT_EVT:
        if (param->scan_rst.search_evt == ESP_GAP_SEARCH_INQ_CMPL_EVT) {
            s_scanning = false;
            xbox_bt_on_ble_scan_done();
        } else if (param->scan_rst.search_evt == ESP_GAP_SEARCH_INQ_RES_EVT &&
                   xbox_ble_advertisement_matches(param->scan_rst.ble_adv,
                       param->scan_rst.adv_data_len,
                       param->scan_rst.ble_adv + param->scan_rst.adv_data_len,
                       param->scan_rst.scan_rsp_len)) {
            ESP_LOGI(TAG, "Found Xbox BLE advertisement " ESP_BD_ADDR_STR " type=%u rssi=%d",
                     ESP_BD_ADDR_HEX(param->scan_rst.bda),
                     param->scan_rst.ble_addr_type, param->scan_rst.rssi);
            xbox_bt_on_ble_candidate(param->scan_rst.bda, param->scan_rst.ble_addr_type);
        }
        break;
    case ESP_GAP_BLE_SCAN_STOP_COMPLETE_EVT:
        s_scanning = false;
        xbox_bt_on_ble_scan_done();
        break;
    case ESP_GAP_BLE_SEC_REQ_EVT:
        /* Standard bonding, scoped to the controller selected by discovery. */
        esp_ble_gap_security_rsp(param->ble_security.ble_req.bd_addr,
            xbox_bt_bda_is_target(param->ble_security.ble_req.bd_addr));
        break;
    case ESP_GAP_BLE_AUTH_CMPL_EVT:
        ESP_LOGI(TAG, "BLE authentication " ESP_BD_ADDR_STR " success=%d reason=0x%x",
                 ESP_BD_ADDR_HEX(param->ble_security.auth_cmpl.bd_addr),
                 param->ble_security.auth_cmpl.success,
                 param->ble_security.auth_cmpl.fail_reason);
        if (!param->ble_security.auth_cmpl.success)
            adapter_status_note_error(ADAPTER_SOURCE_XBOX,
                param->ble_security.auth_cmpl.fail_reason, true);
        else if (xbox_bt_bda_is_target(param->ble_security.auth_cmpl.bd_addr)) {
            /* Leave scheduling room for the simultaneous Classic HID link.
             * Request an ordinary BLE interval update; never close the Xbox
             * link to make room for PS3 registration. Units: 1.25 ms / 10 ms. */
            uint16_t interval = BRIDGE_BLE_INTERVAL_UNITS;
            esp_ble_conn_update_params_t timing = {
                .min_int = interval, .max_int = interval,
                .latency = 0, .timeout = 600,
            };
            memcpy(timing.bda, param->ble_security.auth_cmpl.bd_addr,
                   sizeof(timing.bda));
            esp_err_t err = esp_ble_gap_update_conn_params(&timing);
            ESP_LOGI(TAG, "Xbox BLE interval request units=%u: %s",
                     timing.min_int, esp_err_to_name(err));
        }
        break;
    case ESP_GAP_BLE_UPDATE_CONN_PARAMS_EVT:
        ESP_LOGI(TAG, "BLE timing " ESP_BD_ADDR_STR
                 " status=%d interval_units=%u latency=%u timeout_units=%u",
                 ESP_BD_ADDR_HEX(param->update_conn_params.bda),
                 param->update_conn_params.status,
                 param->update_conn_params.conn_int,
                 param->update_conn_params.latency,
                 param->update_conn_params.timeout);
        break;
    default:
        break;
    }
}

esp_err_t xbox_ble_init(void)
{
    esp_err_t err = esp_ble_gap_register_callback(gap_event);
    if (err != ESP_OK) return err;
    err = esp_ble_gattc_register_callback(esp_hidh_gattc_event_handler);
    if (err != ESP_OK) return err;
    esp_ble_auth_req_t auth = ESP_LE_AUTH_REQ_SC_BOND;
    esp_ble_io_cap_t io = ESP_IO_CAP_NONE;
    uint8_t key_size = 16;
    uint8_t keys = ESP_BLE_ENC_KEY_MASK | ESP_BLE_ID_KEY_MASK;
    err = esp_ble_gap_set_security_param(ESP_BLE_SM_AUTHEN_REQ_MODE, &auth, sizeof(auth));
    if (err != ESP_OK) return err;
    err = esp_ble_gap_set_security_param(ESP_BLE_SM_IOCAP_MODE, &io, sizeof(io));
    if (err != ESP_OK) return err;
    err = esp_ble_gap_set_security_param(ESP_BLE_SM_MAX_KEY_SIZE, &key_size, sizeof(key_size));
    if (err != ESP_OK) return err;
    err = esp_ble_gap_set_security_param(ESP_BLE_SM_SET_INIT_KEY, &keys, sizeof(keys));
    if (err != ESP_OK) return err;
    err = esp_ble_gap_set_security_param(ESP_BLE_SM_SET_RSP_KEY, &keys, sizeof(keys));
    if (err != ESP_OK) return err;
    esp_ble_scan_params_t params = {
        .scan_type = BLE_SCAN_TYPE_ACTIVE,
        .own_addr_type = BLE_ADDR_TYPE_PUBLIC,
        .scan_filter_policy = BLE_SCAN_FILTER_ALLOW_ALL,
        .scan_interval = 0x50,
        .scan_window = 0x30,
        .scan_duplicate = BLE_SCAN_DUPLICATE_ENABLE,
    };
    return esp_ble_gap_set_scan_params(&params);
}

bool xbox_ble_ready(void) { return s_ready; }
esp_err_t xbox_ble_scan_start(void)
{
    esp_err_t err = esp_ble_gap_start_scanning(8);
    if (err == ESP_OK) s_scanning = true;
    return err;
}
esp_err_t xbox_ble_scan_stop(void)
{
    if (!s_scanning) return ESP_OK;
    s_scanning = false;
    return esp_ble_gap_stop_scanning();
}

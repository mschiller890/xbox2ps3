# ESP-IDF 5.5.7 symbol inventory

`esp_hid` is a component name, not an API symbol.

Token/header audit of main/**/*.c and main/**/*.h. Public Bluedroid API headers were checked first; non-BT APIs use their owning component headers. Existing symbols absent from headers are TODO, not newly invented APIs. Header occurrence is a declaration/enum/macro availability check, not a behavioral guarantee.

| Symbol | Status / header |
| --- | --- |
| `ESP_BD_ADDR_HEX` | confirmed — `components/bt/host/bluedroid/api/include/api/esp_bt_defs.h` |
| `ESP_BD_ADDR_STR` | confirmed — `components/bt/host/bluedroid/api/include/api/esp_bt_defs.h` |
| `ESP_BLE_ENC_KEY_MASK` | confirmed — `components/bt/host/bluedroid/api/include/api/esp_bt_defs.h` |
| `ESP_BLE_ID_KEY_MASK` | confirmed — `components/bt/host/bluedroid/api/include/api/esp_bt_defs.h` |
| `ESP_BLE_SM_AUTHEN_REQ_MODE` | confirmed — `components/bt/host/bluedroid/api/include/api/esp_gap_ble_api.h` |
| `ESP_BLE_SM_IOCAP_MODE` | confirmed — `components/bt/host/bluedroid/api/include/api/esp_gap_ble_api.h` |
| `ESP_BLE_SM_MAX_KEY_SIZE` | confirmed — `components/bt/host/bluedroid/api/include/api/esp_gap_ble_api.h` |
| `ESP_BLE_SM_SET_INIT_KEY` | confirmed — `components/bt/host/bluedroid/api/include/api/esp_gap_ble_api.h` |
| `ESP_BLE_SM_SET_RSP_KEY` | confirmed — `components/bt/host/bluedroid/api/include/api/esp_gap_ble_api.h` |
| `ESP_BT_CONNECTABLE` | confirmed — `components/bt/host/bluedroid/api/include/api/esp_gap_bt_api.h` |
| `ESP_BT_GAP_ACL_CONN_CMPL_STAT_EVT` | confirmed — `components/bt/host/bluedroid/api/include/api/esp_gap_bt_api.h` |
| `ESP_BT_GAP_ACL_DISCONN_CMPL_STAT_EVT` | confirmed — `components/bt/host/bluedroid/api/include/api/esp_gap_bt_api.h` |
| `ESP_BT_GAP_AUTH_CMPL_EVT` | confirmed — `components/bt/host/bluedroid/api/include/api/esp_gap_bt_api.h` |
| `ESP_BT_GAP_CFM_REQ_EVT` | confirmed — `components/bt/host/bluedroid/api/include/api/esp_gap_bt_api.h` |
| `ESP_BT_GAP_DEV_PROP_BDNAME` | confirmed — `components/bt/host/bluedroid/api/include/api/esp_gap_bt_api.h` |
| `ESP_BT_GAP_DEV_PROP_COD` | confirmed — `components/bt/host/bluedroid/api/include/api/esp_gap_bt_api.h` |
| `ESP_BT_GAP_DEV_PROP_EIR` | confirmed — `components/bt/host/bluedroid/api/include/api/esp_gap_bt_api.h` |
| `ESP_BT_GAP_DISCOVERY_STARTED` | confirmed — `components/bt/host/bluedroid/api/include/api/esp_gap_bt_api.h` |
| `ESP_BT_GAP_DISCOVERY_STOPPED` | confirmed — `components/bt/host/bluedroid/api/include/api/esp_gap_bt_api.h` |
| `ESP_BT_GAP_DISC_RES_EVT` | confirmed — `components/bt/host/bluedroid/api/include/api/esp_gap_bt_api.h` |
| `ESP_BT_GAP_DISC_STATE_CHANGED_EVT` | confirmed — `components/bt/host/bluedroid/api/include/api/esp_gap_bt_api.h` |
| `ESP_BT_GAP_KEY_NOTIF_EVT` | confirmed — `components/bt/host/bluedroid/api/include/api/esp_gap_bt_api.h` |
| `ESP_BT_GAP_KEY_REQ_EVT` | confirmed — `components/bt/host/bluedroid/api/include/api/esp_gap_bt_api.h` |
| `ESP_BT_GAP_MODE_CHG_EVT` | confirmed — `components/bt/host/bluedroid/api/include/api/esp_gap_bt_api.h` |
| `ESP_BT_GAP_PIN_REQ_EVT` | confirmed — `components/bt/host/bluedroid/api/include/api/esp_gap_bt_api.h` |
| `ESP_BT_GAP_QOS_CMPL_EVT` | confirmed — `components/bt/host/bluedroid/api/include/api/esp_gap_bt_api.h` |
| `ESP_BT_GENERAL_DISCOVERABLE` | confirmed — `components/bt/host/bluedroid/api/include/api/esp_gap_bt_api.h` |
| `ESP_BT_INQ_MODE_GENERAL_INQUIRY` | confirmed — `components/bt/host/bluedroid/api/include/api/esp_gap_bt_api.h` |
| `ESP_BT_IO_CAP_NONE` | confirmed — `components/bt/host/bluedroid/api/include/api/esp_gap_bt_api.h` |
| `ESP_BT_MODE_BTDM` | confirmed — `components/bt/include/esp32c3/include/esp_bt.h` |
| `ESP_BT_PIN_TYPE_VARIABLE` | confirmed — `components/bt/host/bluedroid/api/include/api/esp_gap_bt_api.h` |
| `ESP_BT_SET_COD_ALL` | confirmed — `components/bt/host/bluedroid/api/include/api/esp_gap_bt_api.h` |
| `ESP_BT_SP_IOCAP_MODE` | confirmed — `components/bt/host/bluedroid/api/include/api/esp_gap_bt_api.h` |
| `ESP_BT_STATUS_SUCCESS` | confirmed — `components/bt/host/bluedroid/api/include/api/esp_avrc_api.h` |
| `ESP_ERROR_CHECK` | confirmed — `components/esp_common/include/esp_err.h` |
| `ESP_ERR_INVALID_ARG` | confirmed — `components/bt/host/bluedroid/api/include/api/esp_gap_ble_api.h` |
| `ESP_ERR_INVALID_STATE` | confirmed — `components/bt/host/bluedroid/api/include/api/esp_hf_client_legacy_api.h` |
| `ESP_ERR_NOT_FOUND` | confirmed — `components/esp_driver_dac/dac_priv_dma.h` |
| `ESP_ERR_NO_MEM` | confirmed — `components/esp_driver_dac/dac_priv_dma.h` |
| `ESP_ERR_NVS_NEW_VERSION_FOUND` | confirmed — `components/nvs_flash/include/nvs.h` |
| `ESP_ERR_NVS_NOT_FOUND` | confirmed — `components/nvs_flash/include/nvs_bootloader.h` |
| `ESP_ERR_NVS_NO_FREE_PAGES` | confirmed — `components/nvs_flash/include/nvs.h` |
| `ESP_ERR_TIMEOUT` | confirmed — `components/hal/test_apps/hal_i2c/components/hal_i2c/hal_i2c.h` |
| `ESP_GAP_BLE_AUTH_CMPL_EVT` | confirmed — `components/bt/host/bluedroid/api/include/api/esp_gap_ble_api.h` |
| `ESP_GAP_BLE_SCAN_PARAM_SET_COMPLETE_EVT` | confirmed — `components/bt/host/bluedroid/api/include/api/esp_gap_ble_api.h` |
| `ESP_GAP_BLE_SCAN_RESULT_EVT` | confirmed — `components/bt/host/bluedroid/api/include/api/esp_gap_ble_api.h` |
| `ESP_GAP_BLE_SCAN_START_COMPLETE_EVT` | confirmed — `components/bt/host/bluedroid/api/include/api/esp_gap_ble_api.h` |
| `ESP_GAP_BLE_SCAN_STOP_COMPLETE_EVT` | confirmed — `components/bt/host/bluedroid/api/include/api/esp_gap_ble_api.h` |
| `ESP_GAP_BLE_SEC_REQ_EVT` | confirmed — `components/bt/host/bluedroid/api/include/api/esp_gap_ble_api.h` |
| `ESP_GAP_BLE_UPDATE_CONN_PARAMS_EVT` | confirmed — `components/bt/host/bluedroid/api/include/api/esp_gap_ble_api.h` |
| `ESP_GAP_SEARCH_INQ_CMPL_EVT` | confirmed — `components/bt/host/bluedroid/api/include/api/esp_gap_ble_api.h` |
| `ESP_GAP_SEARCH_INQ_RES_EVT` | confirmed — `components/bt/host/bluedroid/api/include/api/esp_gap_ble_api.h` |
| `ESP_HIDD_CLOSE_EVT` | confirmed — `components/bt/host/bluedroid/api/include/api/esp_hidd_api.h` |
| `ESP_HIDD_CONNECT_EVENT` | confirmed — `components/esp_hid/include/esp_hidd.h` |
| `ESP_HIDD_CONTROL_EVENT` | confirmed — `components/esp_hid/include/esp_hidd.h` |
| `ESP_HIDD_DISCONNECT_EVENT` | confirmed — `components/esp_hid/include/esp_hidd.h` |
| `ESP_HIDD_FEATURE_EVENT` | confirmed — `components/esp_hid/include/esp_hidd.h` |
| `ESP_HIDD_GET_REPORT_EVT` | confirmed — `components/bt/host/bluedroid/api/include/api/esp_hidd_api.h` |
| `ESP_HIDD_OPEN_EVT` | confirmed — `components/bt/host/bluedroid/api/include/api/esp_hidd_api.h` |
| `ESP_HIDD_OUTPUT_EVENT` | confirmed — `components/esp_hid/include/esp_hidd.h` |
| `ESP_HIDD_PROTOCOL_MODE_EVENT` | confirmed — `components/esp_hid/include/esp_hidd.h` |
| `ESP_HIDD_REGISTER_APP_EVT` | confirmed — `components/bt/host/bluedroid/api/include/api/esp_hidd_api.h` |
| `ESP_HIDD_REPORT_TYPE_INPUT` | confirmed — `components/bt/host/bluedroid/api/include/api/esp_hidd_api.h` |
| `ESP_HIDD_SEND_REPORT_EVT` | confirmed — `components/bt/host/bluedroid/api/include/api/esp_hidd_api.h` |
| `ESP_HIDD_SET_REPORT_EVT` | confirmed — `components/bt/host/bluedroid/api/include/api/esp_hidd_api.h` |
| `ESP_HIDD_START_EVENT` | confirmed — `components/esp_hid/include/esp_hidd.h` |
| `ESP_HIDH_BATTERY_EVENT` | confirmed — `components/esp_hid/include/esp_hidh.h` |
| `ESP_HIDH_CLOSE_EVENT` | confirmed — `components/esp_hid/include/esp_hidh.h` |
| `ESP_HIDH_INPUT_EVENT` | confirmed — `components/esp_hid/include/esp_hidh.h` |
| `ESP_HIDH_OPEN_EVENT` | confirmed — `components/esp_hid/include/esp_hidh.h` |
| `ESP_HID_PAR_HANDSHAKE_RSP_ERR_INVALID_REP_ID` | confirmed — `components/bt/host/bluedroid/api/include/api/esp_hidd_api.h` |
| `ESP_HID_PAR_HANDSHAKE_RSP_SUCCESS` | confirmed — `components/bt/host/bluedroid/api/include/api/esp_hidd_api.h` |
| `ESP_HID_REPORT_TYPE_OUTPUT` | confirmed — `components/esp_hid/include/esp_hid_common.h` |
| `ESP_HID_TRANSPORT_BLE` | confirmed — `components/esp_hid/include/esp_hidd.h` |
| `ESP_HID_TRANSPORT_BT` | confirmed — `components/esp_hid/include/esp_hid_common.h` |
| `ESP_HID_TRANS_GET_REPORT` | confirmed — `components/esp_hid/include/esp_hid_common.h` |
| `ESP_HID_TRANS_SET_REPORT` | confirmed — `components/esp_hid/include/esp_hid_common.h` |
| `ESP_IO_CAP_NONE` | confirmed — `components/bt/host/bluedroid/api/include/api/esp_gap_ble_api.h` |
| `ESP_LE_AUTH_REQ_SC_BOND` | confirmed — `components/bt/host/bluedroid/api/include/api/esp_gap_ble_api.h` |
| `ESP_LOGD` | confirmed — `components/hal/platform_port/include/hal/log.h` |
| `ESP_LOGE` | confirmed — `components/hal/platform_port/include/hal/log.h` |
| `ESP_LOGI` | confirmed — `components/hal/platform_port/include/hal/log.h` |
| `ESP_LOGW` | confirmed — `components/hal/platform_port/include/hal/log.h` |
| `ESP_LOG_INFO` | confirmed — `components/app_trace/include/esp_app_trace_util.h` |
| `ESP_LOG_NONE` | confirmed — `components/app_trace/include/esp_app_trace_util.h` |
| `ESP_OK` | confirmed — `components/bt/host/bluedroid/api/include/api/esp_ble_iso_api.h` |
| `ESP_PLATFORM` | confirmed — `components/heap/multi_heap_config.h` |
| `ESP_SDP_CREATE_RECORD_COMP_EVT` | confirmed — `components/bt/host/bluedroid/api/include/api/esp_sdp_api.h` |
| `ESP_SDP_DEINIT_EVT` | confirmed — `components/bt/host/bluedroid/api/include/api/esp_sdp_api.h` |
| `ESP_SDP_INIT_EVT` | confirmed — `components/bt/host/bluedroid/api/include/api/esp_sdp_api.h` |
| `ESP_SDP_SUCCESS` | confirmed — `components/bt/host/bluedroid/api/include/api/esp_sdp_api.h` |
| `ESP_SDP_TYPE_DIP_SERVER` | confirmed — `components/bt/host/bluedroid/api/include/api/esp_sdp_api.h` |
| `ESP_SDP_VENDOR_ID_SRC_USB` | confirmed — `components/bt/host/bluedroid/api/include/api/esp_sdp_api.h` |
| `esp_ble_auth_req_t` | confirmed — `components/bt/host/bluedroid/api/include/api/esp_gap_ble_api.h` |
| `esp_ble_conn_update_params_t` | confirmed — `components/bt/host/bluedroid/api/include/api/esp_gap_ble_api.h` |
| `esp_ble_gap_cb_param_t` | confirmed — `components/bt/host/bluedroid/api/include/api/esp_gap_ble_api.h` |
| `esp_ble_gap_register_callback` | confirmed — `components/bt/host/bluedroid/api/include/api/esp_gap_ble_api.h` |
| `esp_ble_gap_security_rsp` | confirmed — `components/bt/host/bluedroid/api/include/api/esp_gap_ble_api.h` |
| `esp_ble_gap_set_scan_params` | confirmed — `components/bt/host/bluedroid/api/include/api/esp_gap_ble_api.h` |
| `esp_ble_gap_set_security_param` | confirmed — `components/bt/host/bluedroid/api/include/api/esp_gap_ble_api.h` |
| `esp_ble_gap_start_scanning` | confirmed — `components/bt/host/bluedroid/api/include/api/esp_gap_ble_api.h` |
| `esp_ble_gap_stop_scanning` | confirmed — `components/bt/host/bluedroid/api/include/api/esp_gap_ble_api.h` |
| `esp_ble_gap_update_conn_params` | confirmed — `components/bt/host/bluedroid/api/include/api/esp_gap_ble_api.h` |
| `esp_ble_gattc_register_callback` | confirmed — `components/bt/host/bluedroid/api/include/api/esp_gattc_api.h` |
| `esp_ble_io_cap_t` | confirmed — `components/bt/host/bluedroid/api/include/api/esp_gap_ble_api.h` |
| `esp_ble_scan_params_t` | confirmed — `components/bt/host/bluedroid/api/include/api/esp_gap_ble_api.h` |
| `esp_bluedroid_config_t` | confirmed — `components/bt/host/bluedroid/api/include/api/esp_bt_main.h` |
| `esp_bluedroid_enable` | confirmed — `components/bt/host/bluedroid/api/include/api/esp_sdp_api.h` |
| `esp_bluedroid_init_with_cfg` | confirmed — `components/bt/host/bluedroid/api/include/api/esp_hidh_api.h` |
| `esp_bluetooth_sdp_dip_record_t` | confirmed — `components/bt/host/bluedroid/api/include/api/esp_sdp_api.h` |
| `esp_bluetooth_sdp_record_t` | confirmed — `components/bt/host/bluedroid/api/include/api/esp_sdp_api.h` |
| `esp_bt` | confirmed — `components/bt/porting/transport/driver/uart/hci_driver_uart.h` |
| `esp_bt_cod_t` | confirmed — `components/bt/host/bluedroid/api/include/api/esp_gap_bt_api.h` |
| `esp_bt_controller_config_t` | confirmed — `components/bt/include/esp32c3/include/esp_bt.h` |
| `esp_bt_controller_enable` | confirmed — `components/bt/include/esp32c3/include/esp_bt.h` |
| `esp_bt_controller_init` | confirmed — `components/bt/include/esp32c3/include/esp_bt.h` |
| `esp_bt_dev_get_address` | confirmed — `components/bt/host/bluedroid/api/include/api/esp_gap_ble_api.h` |
| `esp_bt_device` | confirmed — `components/bt/host/bluedroid/btc/include/btc/btc_dev.h` |
| `esp_bt_gap_cancel_discovery` | confirmed — `components/bt/host/bluedroid/api/include/api/esp_gap_bt_api.h` |
| `esp_bt_gap_cb_event_t` | confirmed — `components/bt/host/bluedroid/api/include/api/esp_gap_bt_api.h` |
| `esp_bt_gap_cb_param_t` | confirmed — `components/bt/host/bluedroid/api/include/api/esp_gap_bt_api.h` |
| `esp_bt_gap_dev_prop_t` | confirmed — `components/bt/host/bluedroid/api/include/api/esp_gap_bt_api.h` |
| `esp_bt_gap_pin_reply` | confirmed — `components/bt/host/bluedroid/api/include/api/esp_gap_bt_api.h` |
| `esp_bt_gap_register_callback` | confirmed — `components/bt/host/bluedroid/api/include/api/esp_gap_bt_api.h` |
| `esp_bt_gap_set_cod` | confirmed — `components/bt/host/bluedroid/api/include/api/esp_gap_bt_api.h` |
| `esp_bt_gap_set_device_name` | confirmed — `components/bt/host/bluedroid/api/include/api/esp_bt_device.h` |
| `esp_bt_gap_set_pin` | confirmed — `components/bt/host/bluedroid/api/include/api/esp_gap_bt_api.h` |
| `esp_bt_gap_set_qos` | confirmed — `components/bt/host/bluedroid/api/include/api/esp_gap_bt_api.h` |
| `esp_bt_gap_set_scan_mode` | confirmed — `components/bt/host/bluedroid/api/include/api/esp_gap_bt_api.h` |
| `esp_bt_gap_set_security_param` | confirmed — `components/bt/host/bluedroid/api/include/api/esp_gap_bt_api.h` |
| `esp_bt_gap_ssp_confirm_reply` | confirmed — `components/bt/host/bluedroid/api/include/api/esp_gap_bt_api.h` |
| `esp_bt_gap_start_discovery` | confirmed — `components/bt/host/bluedroid/api/include/api/esp_gap_bt_api.h` |
| `esp_bt_hid_device_connect` | confirmed — `components/bt/host/bluedroid/api/include/api/esp_hidd_api.h` |
| `esp_bt_hid_device_disconnect` | confirmed — `components/bt/host/bluedroid/api/include/api/esp_hidd_api.h` |
| `esp_bt_hid_device_report_error` | confirmed — `components/bt/host/bluedroid/api/include/api/esp_hidd_api.h` |
| `esp_bt_hid_host_disconnect` | confirmed — `components/bt/host/bluedroid/api/include/api/esp_hidh_api.h` |
| `esp_bt_io_cap_t` | confirmed — `components/bt/host/bluedroid/api/include/api/esp_gap_bt_api.h` |
| `esp_bt_main` | confirmed — `components/bt/common/include/bt_common.h` |
| `esp_bt_pin_code_t` | confirmed — `components/bt/host/bluedroid/api/include/api/esp_gap_bt_api.h` |
| `esp_chip_info` | confirmed — `components/esp_hw_support/include/esp_chip_info.h` |
| `esp_chip_info_t` | confirmed — `components/esp_hw_support/include/esp_chip_info.h` |
| `esp_err` | confirmed — `components/bt/host/bluedroid/api/include/api/esp_ble_iso_api.h` |
| `esp_err_t` | confirmed — `components/bt/host/bluedroid/api/include/api/esp_ble_iso_api.h` |
| `esp_err_to_name` | confirmed — `components/hal/include/hal/esp_flash_err.h` |
| `esp_event_base_t` | confirmed — `components/esp_netif/include/esp_netif.h` |
| `esp_gap_ble_api` | confirmed — `components/bt/common/btc/profile/esp/blufi/include/esp_blufi.h` |
| `esp_gap_ble_cb_event_t` | confirmed — `components/bt/host/bluedroid/api/include/api/esp_gap_ble_api.h` |
| `esp_gap_bt_api` | confirmed — `components/bt/host/bluedroid/btc/profile/std/include/btc_gap_bt.h` |
| `esp_gattc_api` | confirmed — `components/bt/host/bluedroid/btc/profile/std/include/btc_gatt_util.h` |
| `esp_get_free_heap_size` | confirmed — `components/fatfs/test_apps/test_fatfs_common/test_fatfs_common.h` |
| `esp_hd_cb_t` | confirmed — `components/bt/host/bluedroid/api/include/api/esp_hidd_api.h` |
| `esp_hid_common` | confirmed — `components/esp_hid/include/esp_hidh.h` |
| `esp_hid_device_config_t` | confirmed — `components/esp_hid/include/esp_hidh.h` |
| `esp_hid_raw_report_map_t` | confirmed — `components/esp_hid/include/esp_hidh.h` |
| `esp_hidd` | confirmed — `components/esp_hid/private/ble_hidd.h` |
| `esp_hidd_api` | confirmed — `components/bt/host/bluedroid/btc/profile/std/include/btc_hd.h` |
| `esp_hidd_app_param_t` | confirmed — `components/bt/host/bluedroid/api/include/api/esp_hidd_api.h` |
| `esp_hidd_cb_event_t` | confirmed — `components/bt/host/bluedroid/api/include/api/esp_hidd_api.h` |
| `esp_hidd_cb_param_t` | confirmed — `components/bt/host/bluedroid/api/include/api/esp_hidd_api.h` |
| `esp_hidd_dev_feature_set` | confirmed — `components/esp_hid/include/esp_hidd.h` |
| `esp_hidd_dev_init` | confirmed — `components/esp_hid/include/esp_hidd.h` |
| `esp_hidd_dev_input_set` | confirmed — `components/esp_hid/include/esp_hidd.h` |
| `esp_hidd_dev_t` | confirmed — `components/esp_hid/include/esp_hidd.h` |
| `esp_hidd_event_data_t` | confirmed — `components/esp_hid/include/esp_hidd.h` |
| `esp_hidd_event_t` | confirmed — `components/esp_hid/include/esp_hidd.h` |
| `esp_hidd_qos_param_t` | confirmed — `components/bt/host/bluedroid/api/include/api/esp_hidd_api.h` |
| `esp_hidd_report_type_t` | confirmed — `components/bt/host/bluedroid/api/include/api/esp_hidd_api.h` |
| `esp_hidh` | confirmed — `components/esp_hid/private/bt_hidh.h` |
| `esp_hidh_api` | confirmed — `components/bt/host/bluedroid/btc/profile/std/include/btc_hh.h` |
| `esp_hidh_config_t` | confirmed — `components/esp_hid/include/esp_hidh.h` |
| `esp_hidh_dev_close` | confirmed — `components/esp_hid/include/esp_hidh.h` |
| `esp_hidh_dev_open` | confirmed — `components/esp_hid/include/esp_hidh_bluedroid.h` |
| `esp_hidh_dev_t` | confirmed — `components/esp_hid/include/esp_hidh_bluedroid.h` |
| `esp_hidh_dev_transport_get` | confirmed — `components/esp_hid/include/esp_hidh.h` |
| `esp_hidh_event_data_t` | confirmed — `components/esp_hid/include/esp_hidh.h` |
| `esp_hidh_event_t` | confirmed — `components/esp_hid/include/esp_hidh.h` |
| `esp_hidh_gattc_event_handler` | confirmed — `components/esp_hid/include/esp_hidh_gattc.h` |
| `esp_hidh_init` | confirmed — `components/esp_hid/include/esp_hidh.h` |
| `esp_log` | confirmed — `components/esp_driver_twai/twai_private.h` |
| `esp_log_level_set` | confirmed — `components/log/include/esp_log_level.h` |
| `esp_log_set_vprintf` | confirmed — `components/log/include/esp_log_write.h` |
| `esp_private` | confirmed — `components/esp_driver_twai/twai_private.h` |
| `esp_restart` | confirmed — `components/efuse/include/esp_efuse.h` |
| `esp_sdp_api` | confirmed — `components/bt/host/bluedroid/btc/profile/std/include/btc_sdp.h` |
| `esp_sdp_cb_event_t` | confirmed — `components/bt/host/bluedroid/api/include/api/esp_sdp_api.h` |
| `esp_sdp_cb_param_t` | confirmed — `components/bt/host/bluedroid/api/include/api/esp_sdp_api.h` |
| `esp_sdp_create_record` | confirmed — `components/bt/host/bluedroid/api/include/api/esp_sdp_api.h` |
| `esp_sdp_init` | confirmed — `components/bt/host/bluedroid/api/include/api/esp_sdp_api.h` |
| `esp_sdp_register_callback` | confirmed — `components/bt/host/bluedroid/api/include/api/esp_sdp_api.h` |
| `esp_system` | confirmed — `components/esp_system/include/esp_private/startup_internal.h` |
| `esp_timer` | confirmed — `components/app_trace/include/esp_app_trace_util.h` |
| `esp_timer_create` | confirmed — `components/esp_timer/include/esp_timer.h` |
| `esp_timer_create_args_t` | confirmed — `components/esp_timer/include/esp_timer.h` |
| `esp_timer_delete` | confirmed — `components/esp_timer/include/esp_timer.h` |
| `esp_timer_get_time` | confirmed — `components/app_trace/include/esp_app_trace_util.h` |
| `esp_timer_handle_t` | confirmed — `components/bt/porting/npl/freertos/include/nimble/npl_freertos.h` |
| `esp_timer_start_once` | confirmed — `components/esp_timer/include/esp_timer.h` |
| `esp_timer_stop` | confirmed — `components/esp_timer/include/esp_timer.h` |
| `esp_wifi` | confirmed — `components/esp_hw_support/include/esp_private/adc_share_hw_ctrl.h` |

New/retained internal interfaces: `BTM_SetLinkPolicy` and `tBTM_STATUS` confirmed in stack/include/stack/btm_api.h; `HCI_ENABLE_SNIFF_MODE` confirmed in stack/include/stack/hcidefs.h (0x0004). `bta_dm_init_pm`/`bta_dm_disable_pm` are existing SDK internals confirmed in bta/dm source. Existing router ABI wrappers remain pinned to 5.5.7. `s_wifi_mac_time_update_cb` confirmed in esp_phy/src/phy_init.c and esp_wifi/src/wifi_init.c; its `wifi_mac_time_update_cb_t` declaration is in esp_wifi/include/esp_private/wifi.h.

`esp_bt_gap_set_qos`: confirmed public esp_gap_bt_api.h, not called. `esp_bt_gap_set_sniff_mode`: TODO/absent, not called.

FreeRTOS additions: xTaskCreatePinnedToCore confirmed in freertos/esp_additions/include/freertos/idf_additions.h; vTaskDelay/task macros and port critical sections are existing FreeRTOS APIs.

## Internal router interfaces

| Symbol | Header audit |
| --- | --- |
| `BTM_GetRole` | confirmed internal — `components/bt/host/bluedroid/stack/include/stack/btm_api.h` |
| `BTM_ReadPowerMode` | confirmed internal — `components/bt/host/bluedroid/stack/include/stack/btm_api.h` |
| `L2CA_FlushChannel` | confirmed internal — `components/bt/host/bluedroid/stack/include/stack/l2c_api.h` |
| `L2CA_SetConnectionCallbacks` | confirmed internal — `components/bt/host/bluedroid/stack/include/stack/l2c_api.h` |
| `BTM_SetLinkPolicy` | confirmed internal — `components/bt/host/bluedroid/stack/include/stack/btm_api.h` |
| `HID_DevSendReport` | confirmed internal — `components/bt/host/bluedroid/stack/include/stack/hidd_api.h` |
| `L2CA_ConnectReq` | confirmed internal — `components/bt/host/bluedroid/stack/include/stack/l2c_api.h` |
| `L2CA_DataWrite` | confirmed internal — `components/bt/host/bluedroid/stack/avdt/include/avdt_int.h` |
| `L2CA_Register` | confirmed internal — `components/bt/host/bluedroid/stack/include/stack/l2c_api.h` |
| `bta_dm_init_pm` | confirmed internal — `components/bt/host/bluedroid/bta/dm/include/bta_dm_int.h` |
| `btm_read_remote_ext_features_complete` | confirmed internal — `components/bt/host/bluedroid/stack/btm/include/btm_int.h` |
| `btm_read_remote_features_complete` | confirmed internal — `components/bt/host/bluedroid/stack/btm/include/btm_int.h` |
| `btsnd_hcic_rmt_ext_features` | confirmed internal — `components/bt/host/bluedroid/stack/include/stack/hcimsgs.h` |
| `btsnd_hcic_rmt_features_req` | confirmed internal — `components/bt/host/bluedroid/stack/include/stack/hcimsgs.h` |
| `hidd_conn_reg` | confirmed internal — `components/bt/host/bluedroid/stack/hid/include/hid_int.h` |
| `hidh_conn_reg` | confirmed internal — `components/bt/host/bluedroid/stack/hid/include/hid_int.h` |
| `bta_dm_disable_pm` | confirmed internal — `components/bt/host/bluedroid/bta/dm/include/bta_dm_int.h` |


L2CAP configuration decoder additions: `tL2CAP_CFG_INFO` confirmed in
`components/bt/host/bluedroid/stack/include/stack/l2c_api.h`; `FLOW_SPEC`
fields confirmed through that header's SDK includes. `L2CA_ConfigReq`
confirmed in the same header; `BOOLEAN` is bool in
`components/bt/common/include/bt_common.h`. No inferred layout is used for
configuration decoding. Public Bluedroid API headers do not expose these
internals; they are pinned, explicitly identified internal interfaces.

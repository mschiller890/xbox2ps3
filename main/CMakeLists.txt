idf_component_register(
    SRCS
        "main.c"
        "input/xbox_hid_parse.c"
        "input/controller_mapping.c"
        "input/controller_state.c"
        "bt/core/bt_glue.c"
        "bt/core/bt_state_machine.c"
        "bt/core/hid_l2cap_router.c"
        "bt/xbox/xbox_bt.c"
        "bt/xbox/xbox_ble.c"
        "bt/xbox/xbox_discovery.c"
        "bt/ps3/ps3_protocol.c"
        "bt/ps3/ps3_bt.c"
        "bt/ps3/ps3_port.c"
        "bt/ps3/ps3_tx_gate.c"
        "diag/latency.c"
        "diag/latency_trace.c"
        "diag/latency_l2cap_trace.c"
        "diag/diagnostics.c"
        "system/nvs_config.c"
        "system/adapter_events.c"
        "system/temperature.c"
        "status/adapter_status.c"
        "display/display_gfx.c"
        "display/display_screens.c"
        "display/display.c"
    INCLUDE_DIRS
        "."
        "bt/core"
        "bt/xbox"
        "bt/ps3"
        "input"
        "diag"
        "system"
        "status"
        "display"
    REQUIRES
        bt
        esp_hid
        nvs_flash
        esp_timer
        esp_event
        esp_driver_uart
        esp_driver_i2c
        esp_hw_support
)

# Route Bluedroid's shared HID L2CAP PSMs between HID host (Xbox) and HID
# device (PS3); see hid_l2cap_router.c.
target_link_libraries(${COMPONENT_LIB} INTERFACE
    "-Wl,--wrap=hidd_conn_reg"
    "-Wl,--wrap=hidh_conn_reg"
    "-Wl,--wrap=L2CA_Register"
    "-Wl,--wrap=L2CA_ConnectReq"
    "-Wl,--wrap=L2CA_DataWrite"
    "-Wl,--wrap=l2c_link_process_num_completed_pkts"
    "-Wl,--wrap=HID_DevSendReport"
    "-Wl,--wrap=HID_DevPlugDevice"
    "-Wl,--wrap=btsnd_hcic_rmt_features_req"
    "-Wl,--wrap=btsnd_hcic_rmt_ext_features"
    "-Wl,--wrap=btm_read_remote_features_complete"
    "-Wl,--wrap=btm_read_remote_ext_features_complete"
    "-Wl,--wrap=bta_dm_init_pm"
)

target_link_libraries(${COMPONENT_LIB} INTERFACE
    "-Wl,--wrap=L2CA_ConfigReq"
    "-Wl,--wrap=BTM_SetLinkPolicy"
    "-Wl,--wrap=esp_bt_hid_device_register_callback"
    "-Wl,--wrap=esp_bt_hid_device_register_app"
    "-Wl,--wrap=esp_bt_hid_device_send_report")

# Read-only L2CAP configuration decoding uses the installed 5.5.7 type.
target_include_directories(${COMPONENT_LIB} PRIVATE
    "$ENV{IDF_PATH}/components/bt/common/include"
    "$ENV{IDF_PATH}/components/bt/host/bluedroid/stack/include"
    "$ENV{IDF_PATH}/components/bt/host/bluedroid/stack/l2cap/include"
    "$ENV{IDF_PATH}/components/bt/host/bluedroid/hci/include"
    "$ENV{IDF_PATH}/components/bt/host/bluedroid/common/include"
    "$ENV{IDF_PATH}/components/bt/common/osi/include")

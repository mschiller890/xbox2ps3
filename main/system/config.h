#pragma once
#include "sdkconfig.h"
#if CONFIG_BRIDGE_EXP_IDENTITY
#define BRIDGE_IDENTITY_NAME "PLAYSTATION(R)3 Controller"
#else
#define BRIDGE_IDENTITY_NAME "ESP32 Controller"
#endif

/* Project-wide constants for the Xbox One S -> PS3 Bluetooth bridge. */

#define BRIDGE_FW_VERSION           "1.1"

#define BRIDGE_DEVICE_NAME          BRIDGE_IDENTITY_NAME
#define BRIDGE_MANUFACTURER_NAME    "Sony Computer Entertainment"

/* DualShock 3 identity (USB VID/PID/version reported through SDP/DIP). */
#define PS3_VENDOR_ID               0x054C
#define PS3_PRODUCT_ID              0x0268
#define PS3_VERSION                 0x0101
#define PS3_SDP_NAME                BRIDGE_IDENTITY_NAME
#define PS3_SDP_PROVIDER            "Sony Computer Entertainment"

/* Class of Device: service=1 (positioning), major=5 (peripheral), minor=2 (gamepad) */
#define PS3_COD_SERVICE             1
#define PS3_COD_MAJOR               5
#define PS3_COD_MINOR               2

/* Serial diagnostic commands */
#define DIAG_UART_BAUD              115200
#define DIAG_LINE_MAX               128

/* PS3 input reporting */
#define PS3_INPUT_PERIOD_MS         8       /* idle/startup cadence; fresh bounded input bypasses */
#define PS3_IDLE_HEARTBEAT_MS       100     /* avoid filling BT with identical input */
#define PS3_POLL_INTERVAL_SLOTS     8       /* request 5 ms Classic master polling */
#define PS3_QOS_SETTLE_MS           200     /* request after HID setup, once per link */
#define PS3_PRE_INPUT_PERIOD_MS     20      /* pre-F4 startup burst pacing */
#define PS3_INITIAL_BURST_COUNT     3
#define PS3_F4_TIMEOUT_MS           5000
#define PS3_CONNECT_TIMEOUT_MS      12000   /* outbound ACL + HID setup */
#define PS3_INCOMING_ACL_TIMEOUT_MS 20000   /* PS3-initiated ACL + HID setup */
#define PS3_TEARDOWN_GRACE_MS       3000    /* wait for stack teardown/ACL drop */
#define PS3_RECONNECT_DELAY_MS      5000
#define PS3_BOOT_RECONNECT_DELAY_MS 2000    /* until the first PS3 link after boot */
#define PS3_CONNECT_BACKOFF_MAX_MS  60000

/* E5 only changes the BLE interval; reporting rate remains unchanged. */
#if CONFIG_BRIDGE_EXP_BLE_15MS
#define BRIDGE_BLE_INTERVAL_UNITS 12
#else
#define BRIDGE_BLE_INTERVAL_UNITS 24
#endif

/* Xbox scanning / reconnect */
#define XBOX_INQUIRY_SECONDS        10
#define XBOX_RECONNECT_DELAY_MS     3000
#define XBOX_FIRST_INPUT_WARNING_MS 10000   /* diagnostic only; idle HID is valid */
#define XBOX_SCAN_STOP_TIMEOUT_MS   1500    /* recover if a stop callback is lost */

/* FreeRTOS task parameters. BT controller/Bluedroid retain core 0 and SDK
 * priorities. Application work uses core 1 (core 0 on a single-core build). */
#define BRIDGE_APP_TASK_CORE         ((portNUM_PROCESSORS > 1) ? 1 : 0)
#define MAIN_TASK_STACK             4096
#define MAIN_TASK_PRIO              5
#define PS3_TX_TASK_STACK           4096
#define PS3_TX_TASK_PRIO            6
#define XBOX_TASK_STACK             4096
#define XBOX_TASK_PRIO              4
#define DIAG_TASK_STACK             4096
#define DIAG_TASK_PRIO              3
#define DISPLAY_TASK_STACK          4096
#define DISPLAY_TASK_PRIO           2

/* NVS namespace and keys */
#define NVS_NAMESPACE               "ps3bridge"
#define NVS_KEY_TRIGGER_THRESH      "thr"
#define NVS_KEY_SWAP_TRIGGERS       "swt"
#define NVS_KEY_XBOX_MAC            "xmac"
#define NVS_KEY_PS3_MAC             "pmac"
#define NVS_KEY_PS3_REGISTERED      "preg"

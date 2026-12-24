#include "latency_trace.h"
#include <string.h>

#include "adapter_events.h"
#include "adapter_status.h"
#include "bt_glue.h"
#include "buzzer.h"
#include "config.h"
#include "controller_mapping.h"
#include "controller_state.h"
#include "diagnostics.h"
#include "display.h"
#include "nvs_config.h"
#include "ps3_bt.h"
#include "xbox_bt.h"

#include "esp_log.h"
#include "esp_system.h"
#include "nvs_flash.h"

/* IDF 5.5.7 ESP32 shared PHY references this optional Wi-Fi hook even
 * with Wi-Fi disabled (esp_private/wifi.h: wifi_mac_time_update_cb_t).
 * Define the verified NULL hook here so no Wi-Fi object is pulled in. */
#if CONFIG_IDF_TARGET_ESP32 && !CONFIG_ESP_WIFI_ENABLED
esp_err_t (*s_wifi_mac_time_update_cb)(uint32_t time_delta) = NULL;
#endif

static const char *TAG = "main";

void app_main(void)
{
    trace_init();
    diag_init(); /* No runtime logger I/O in controller/Bluetooth tasks. */
    ESP_LOGI(TAG, "Xbox One S -> PS3 Bluetooth bridge starting");

    bridge_state_init();
    adapter_events_init();
    adapter_status_init();

    /* Start the status interfaces early so the startup splash and the first
     * checklist updates are visible.  Peripheral failures never abort the
     * bridge; Bluetooth runs independently of both tasks. */
    esp_err_t err = display_start();
    if (err != ESP_OK) {
        ESP_LOGW(TAG, "Display init failed at startup (%s); bridge continues and retries",
                 esp_err_to_name(err));
    }
    err = buzzer_start();
    if (err != ESP_OK) {
        ESP_LOGW(TAG, "Buzzer init failed at startup (%s); bridge continues without sound",
                 esp_err_to_name(err));
    }
    adapter_events_post(ADAPTER_EVT_ADAPTER_STARTED, ADAPTER_SOURCE_BT, 0);

    controller_mapping_config_t cfg;
    controller_mapping_default_config(&cfg);
    bool has_xbox = false, has_ps3 = false;
    uint8_t xmac[6] = {0}, pmac[6] = {0};

    err = nvs_config_init();
    if (err == ESP_OK) {
        err = nvs_config_load(&cfg, &has_xbox, xmac, &has_ps3, pmac);
        if (err == ESP_OK) {
            ESP_LOGI(TAG, "Loaded config: deadzone=%u%% threshold=%u swap_sticks=%d swap_triggers=%d",
                     cfg.deadzone_percent, cfg.trigger_threshold,
                     cfg.swap_sticks, cfg.swap_triggers);
        } else {
            ESP_LOGW(TAG, "No saved config (%s), using defaults", esp_err_to_name(err));
        }
    } else {
        ESP_LOGE(TAG, "NVS init failed: %s", esp_err_to_name(err));
    }
    bridge_set_config(&cfg);

    adapter_status_on_bt_initializing();
    err = bt_glue_init();
    if (err != ESP_OK) {
        ESP_LOGE(TAG, "Bluetooth init failed: %s", esp_err_to_name(err));
        adapter_status_on_bt_failed((int)err);
        adapter_status_set_startup_finished(false);
        /* Keep the serial console available for diagnosis even when BT is
         * unusable. */
        diag_start();
        ESP_LOGE(TAG, "Bridge startup failed; serial diagnostics remain available");
        return;
    }
    adapter_status_on_bt_ready();

    esp_err_t ps3_err = ps3_bt_start();
    bool ps3_ok = (ps3_err == ESP_OK);
    if (!ps3_ok) {
        ESP_LOGE(TAG, "PS3 HID device start failed: %s", esp_err_to_name(ps3_err));
    }

    esp_err_t xbox_err = xbox_bt_start();
    bool xbox_ok = (xbox_err == ESP_OK);
    if (!xbox_ok) {
        ESP_LOGE(TAG, "Xbox HID host start failed: %s", esp_err_to_name(xbox_err));
    }

    diag_start();

    adapter_status_t st;
    adapter_status_get(&st);
    bool oled_ok = (st.oled_state == ADAPTER_PERIPH_OK ||
                    st.oled_state == ADAPTER_PERIPH_DISABLED);
    bool ready = ps3_ok && xbox_ok && st.bt_state == ADAPTER_BT_STATE_READY && oled_ok;
    adapter_status_set_startup_finished(ready);

    if (ready) {
        ESP_LOGI(TAG, "Bridge ready: Xbox HID host + PS3 HID device initialised");
    } else {
        ESP_LOGW(TAG, "Bridge startup finished with errors (bt=%s oled=%s ps3=%s xbox=%s)",
                 adapter_bt_state_label(st.bt_state),
                 st.oled_state == ADAPTER_PERIPH_OK ? "ok" : "error",
                 ps3_ok ? "ok" : "error", xbox_ok ? "ok" : "error");
    }
}

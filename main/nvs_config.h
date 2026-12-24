#pragma once

#include <stdbool.h>
#include <stdint.h>
#include "esp_err.h"
#include "controller_types.h"

#ifdef __cplusplus
extern "C" {
#endif

esp_err_t nvs_config_init(void);
esp_err_t nvs_config_load(controller_mapping_config_t *cfg,
                          bool *has_xbox_mac, uint8_t xbox_mac[6],
                          bool *has_ps3_mac, uint8_t ps3_mac[6]);
esp_err_t nvs_config_save_mapping(const controller_mapping_config_t *cfg);
esp_err_t nvs_config_save_xbox_mac(const uint8_t mac[6]);
esp_err_t nvs_config_save_xbox_peer(const uint8_t mac[6], bool ble, uint8_t addr_type);
void nvs_config_load_xbox_transport(bool *ble, uint8_t *addr_type);
esp_err_t nvs_config_save_ps3_mac(const uint8_t mac[6]);
esp_err_t nvs_config_forget_xbox_mac(void);
esp_err_t nvs_config_forget_ps3_mac(void);
/* True after a PS3 completed registration/HID setup (F4 enable) with the
 * currently saved PS3 address.  Used for setup timeout policy and status;
 * automatic reconnect uses the saved address even before F4 confirmation. */
bool nvs_config_ps3_registered(void);
esp_err_t nvs_config_save_ps3_registered(bool registered);

#ifdef __cplusplus
}
#endif

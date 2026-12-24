#include "nvs_config.h"

#include <string.h>

#include "config.h"
#include "esp_log.h"
#include "nvs.h"
#include "nvs_flash.h"

static const char *TAG = "nvs_config";

esp_err_t nvs_config_init(void)
{
    esp_err_t err = nvs_flash_init();
    if (err == ESP_ERR_NVS_NO_FREE_PAGES || err == ESP_ERR_NVS_NEW_VERSION_FOUND) {
        ESP_LOGW(TAG, "Erasing NVS partition (%s)", esp_err_to_name(err));
        ESP_ERROR_CHECK(nvs_flash_erase());
        err = nvs_flash_init();
    }
    return err;
}

static esp_err_t get_u8(nvs_handle_t h, const char *key, uint8_t *out)
{
    uint8_t v = 0;
    esp_err_t err = nvs_get_u8(h, key, &v);
    if (err == ESP_OK) {
        *out = v;
    }
    return err;
}

esp_err_t nvs_config_load(controller_mapping_config_t *cfg,
                          bool *has_xbox_mac, uint8_t xbox_mac[6],
                          bool *has_ps3_mac, uint8_t ps3_mac[6])
{
    nvs_handle_t h;
    esp_err_t err = nvs_open(NVS_NAMESPACE, NVS_READONLY, &h);
    if (err != ESP_OK) {
        return err;
    }

    uint8_t v;
    if (get_u8(h, NVS_KEY_DEADZONE, &v) == ESP_OK && v <= 40) {
        cfg->deadzone_percent = v;
    }
    if (get_u8(h, NVS_KEY_TRIGGER_THRESH, &v) == ESP_OK) {
        cfg->trigger_threshold = v;
    }
    if (get_u8(h, NVS_KEY_SWAP_STICKS, &v) == ESP_OK) {
        cfg->swap_sticks = (v != 0);
    }
    if (get_u8(h, NVS_KEY_SWAP_TRIGGERS, &v) == ESP_OK) {
        cfg->swap_triggers = (v != 0);
    }

    size_t len = 6;
    if (has_xbox_mac && xbox_mac) {
        *has_xbox_mac = (nvs_get_blob(h, NVS_KEY_XBOX_MAC, xbox_mac, &len) == ESP_OK && len == 6);
    }
    len = 6;
    if (has_ps3_mac && ps3_mac) {
        *has_ps3_mac = (nvs_get_blob(h, NVS_KEY_PS3_MAC, ps3_mac, &len) == ESP_OK && len == 6);
    }
    nvs_close(h);
    return ESP_OK;
}

esp_err_t nvs_config_save_mapping(const controller_mapping_config_t *cfg)
{
    nvs_handle_t h;
    esp_err_t err = nvs_open(NVS_NAMESPACE, NVS_READWRITE, &h);
    if (err != ESP_OK) {
        return err;
    }
    err = nvs_set_u8(h, NVS_KEY_DEADZONE, cfg->deadzone_percent);
    if (err == ESP_OK) err = nvs_set_u8(h, NVS_KEY_TRIGGER_THRESH, cfg->trigger_threshold);
    if (err == ESP_OK) err = nvs_set_u8(h, NVS_KEY_SWAP_STICKS, cfg->swap_sticks ? 1 : 0);
    if (err == ESP_OK) err = nvs_set_u8(h, NVS_KEY_SWAP_TRIGGERS, cfg->swap_triggers ? 1 : 0);
    if (err == ESP_OK) err = nvs_commit(h);
    nvs_close(h);
    return err;
}

static esp_err_t save_blob(const char *key, const uint8_t mac[6])
{
    nvs_handle_t h;
    esp_err_t err = nvs_open(NVS_NAMESPACE, NVS_READWRITE, &h);
    if (err != ESP_OK) {
        return err;
    }
    err = nvs_set_blob(h, key, mac, 6);
    if (err == ESP_OK) err = nvs_commit(h);
    nvs_close(h);
    return err;
}

static esp_err_t erase_key(const char *key)
{
    nvs_handle_t h;
    esp_err_t err = nvs_open(NVS_NAMESPACE, NVS_READWRITE, &h);
    if (err != ESP_OK) {
        return err;
    }
    err = nvs_erase_key(h, key);
    if (err == ESP_ERR_NVS_NOT_FOUND) {
        err = ESP_OK;
    }
    if (err == ESP_OK) err = nvs_commit(h);
    nvs_close(h);
    return err;
}

esp_err_t nvs_config_save_xbox_mac(const uint8_t mac[6])
{
    return nvs_config_save_xbox_peer(mac, false, 0);
}

esp_err_t nvs_config_save_xbox_peer(const uint8_t mac[6], bool ble, uint8_t addr_type)
{
    nvs_handle_t h;
    esp_err_t err = nvs_open(NVS_NAMESPACE, NVS_READWRITE, &h);
    if (err != ESP_OK) return err;
    err = nvs_set_blob(h, NVS_KEY_XBOX_MAC, mac, 6);
    if (err == ESP_OK) err = nvs_set_u8(h, "xble", ble ? 1 : 0);
    if (err == ESP_OK) err = nvs_set_u8(h, "xatype", addr_type);
    if (err == ESP_OK) err = nvs_commit(h);
    nvs_close(h);
    return err;
}

void nvs_config_load_xbox_transport(bool *ble, uint8_t *addr_type)
{
    *ble = false;
    *addr_type = 0;
    nvs_handle_t h;
    if (nvs_open(NVS_NAMESPACE, NVS_READONLY, &h) != ESP_OK) return;
    uint8_t v = 0;
    if (get_u8(h, "xble", &v) == ESP_OK) *ble = (v == 1);
    if (get_u8(h, "xatype", &v) == ESP_OK && v <= 3) *addr_type = v;
    nvs_close(h);
}

esp_err_t nvs_config_save_ps3_mac(const uint8_t mac[6])
{
    return save_blob(NVS_KEY_PS3_MAC, mac);
}

esp_err_t nvs_config_forget_xbox_mac(void)
{
    esp_err_t err = erase_key(NVS_KEY_XBOX_MAC);
    if (err == ESP_OK) err = erase_key("xble");
    if (err == ESP_OK) err = erase_key("xatype");
    return err;
}

esp_err_t nvs_config_forget_ps3_mac(void)
{
    esp_err_t err = erase_key(NVS_KEY_PS3_MAC);
    if (err == ESP_OK) {
        err = erase_key(NVS_KEY_PS3_REGISTERED);
    }
    return err;
}

bool nvs_config_ps3_registered(void)
{
    nvs_handle_t h;
    if (nvs_open(NVS_NAMESPACE, NVS_READONLY, &h) != ESP_OK) {
        return false;
    }
    uint8_t v = 0;
    bool registered = (get_u8(h, NVS_KEY_PS3_REGISTERED, &v) == ESP_OK && v != 0);
    nvs_close(h);
    return registered;
}

esp_err_t nvs_config_save_ps3_registered(bool registered)
{
    nvs_handle_t h;
    esp_err_t err = nvs_open(NVS_NAMESPACE, NVS_READWRITE, &h);
    if (err != ESP_OK) {
        return err;
    }
    err = nvs_set_u8(h, NVS_KEY_PS3_REGISTERED, registered ? 1 : 0);
    if (err == ESP_OK) err = nvs_commit(h);
    nvs_close(h);
    return err;
}

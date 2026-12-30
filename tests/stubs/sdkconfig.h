#pragma once

/* Minimal host-test configuration mirroring the shipped defaults. */
#define CONFIG_BRIDGE_EXP_IDENTITY 0
#define CONFIG_BRIDGE_EXP_BLE_15MS 0
#define CONFIG_BRIDGE_OLED_ENABLED 1
#define CONFIG_BRIDGE_OLED_I2C_ADDR 0x3C
#define CONFIG_BRIDGE_SCREEN_ROTATE 1
#define CONFIG_BRIDGE_SCREEN_ROTATE_MS 8000
#define CONFIG_ESP_DEFAULT_CPU_FREQ_MHZ 240

#define portNUM_PROCESSORS 1

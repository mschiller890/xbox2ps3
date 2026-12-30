#include "display.h"

#include <string.h>

#include "adapter_events.h"
#include "adapter_status.h"
#include "config.h"
#include "controller_state.h"
#include "display_gfx.h"
#include "display_screens.h"
#include "sdkconfig.h"
#include "time_util.h"

#include "esp_log.h"
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"

#ifdef CONFIG_BRIDGE_OLED_ENABLED
#include "driver/i2c_master.h"
#endif

static const char *TAG = "display";

#define STARTUP_SPLASH_MS        1200u
#define STARTUP_PROGRESS_MIN_MS  700u
#define STARTUP_RESULT_MS        2200u
#define NOTIFY_DEFAULT_MS        1800u
#define OLED_RECOVER_PERIOD_MS   3000u
#define DISPLAY_TICK_MS          80u

#ifdef CONFIG_BRIDGE_SCREEN_ROTATE
static volatile bool s_auto_rotate = true;
#else
static volatile bool s_auto_rotate = false;
#endif
const char *display_screen_name(display_screen_t screen)
{
    switch (screen) {
    case DISPLAY_SCREEN_DASHBOARD: return "dashboard";
    case DISPLAY_SCREEN_CONNECTIONS: return "connections";
    case DISPLAY_SCREEN_INPUTS: return "inputs";
    case DISPLAY_SCREEN_SYSTEM: return "system";
    default: return "unknown";
    }
}

#ifdef CONFIG_BRIDGE_OLED_ENABLED

static volatile int s_req_screen = -1;
static TaskHandle_t s_task;

static bool connection_busy(const adapter_status_t *st)
{
    return st->xbox_state == ADAPTER_XBOX_STATE_PAIRING ||
           st->xbox_state == ADAPTER_XBOX_STATE_AUTHENTICATING ||
           st->xbox_state == ADAPTER_XBOX_STATE_CONNECTING ||
           st->ps3_state == ADAPTER_PS3_STATE_PAIRING ||
           st->ps3_state == ADAPTER_PS3_STATE_CONNECTING ||
           st->ps3_state == ADAPTER_PS3_STATE_DS3_INITIALIZING;
}

#ifdef CONFIG_BRIDGE_OLED_DRIVER_SH1106
#define OLED_COL_OFFSET 2u
#else
#define OLED_COL_OFFSET 0u
#endif

static i2c_master_bus_handle_t s_bus;
static i2c_master_dev_handle_t s_dev;
static uint8_t s_oled_addr;
static bool s_oled_ok;
static uint32_t s_last_recover_ms;
static display_canvas_t s_canvas;
static uint8_t s_sent_fb[DISPLAY_FB_SIZE];
static bool s_sent_valid;
static volatile bool s_running;

typedef enum {
    PHASE_SPLASH = 0,
    PHASE_PROGRESS,
    PHASE_RESULT,
    PHASE_RUNNING,
} display_phase_t;

static display_phase_t s_phase;
static uint32_t s_phase_start_ms;
static display_screen_t s_screen;
static uint32_t s_last_rotate_ms;
static bool s_has_notify;
static display_notification_spec_t s_notify;
static uint32_t s_notify_start_ms;
static uint32_t s_notify_duration_ms;

static esp_err_t oled_tx(uint8_t control, const uint8_t *data, size_t len)
{
    if (!s_dev) {
        return ESP_ERR_INVALID_STATE;
    }
    uint8_t buf[1 + DISPLAY_WIDTH];
    if (len > sizeof(buf) - 1) {
        len = sizeof(buf) - 1;
    }
    buf[0] = control;
    if (len > 0) {
        memcpy(&buf[1], data, len);
    }
    return i2c_master_transmit(s_dev, buf, len + 1, 60);
}

static esp_err_t oled_send_init_sequence(void)
{
    static const uint8_t init_cmds[] = {
        0xAE,                   /* display off */
        0xD5, 0x80,             /* clock divide */
        0xA8, 0x3F,             /* multiplex 64 */
        0xD3, 0x00,             /* display offset 0 */
        0x40,                   /* start line 0 */
        0x8D, 0x14,             /* charge pump on */
        0x20, 0x02,             /* page addressing mode */
        0xA1,                   /* segment remap */
        0xC8,                   /* COM scan dec */
        0xDA, 0x12,             /* COM pins */
        0x81, 0xCF,             /* contrast */
        0xD9, 0xF1,             /* pre-charge */
        0xDB, 0x40,             /* VCOMH */
        0xA4,                   /* resume RAM display */
        0xA6,                   /* normal (not inverted) */
        0xAF,                   /* display on */
    };
    return oled_tx(0x00, init_cmds, sizeof(init_cmds));
}

static esp_err_t oled_hw_init(void)
{
    esp_err_t err;

    if (!s_bus) {
        i2c_master_bus_config_t bus_cfg = {
            .i2c_port = -1,
            .sda_io_num = CONFIG_BRIDGE_OLED_SDA_GPIO,
            .scl_io_num = CONFIG_BRIDGE_OLED_SCL_GPIO,
            .clk_source = I2C_CLK_SRC_DEFAULT,
            .glitch_ignore_cnt = 7,
            .intr_priority = 0,
            .trans_queue_depth = 0,
            .flags = {
                .enable_internal_pullup = true,
                .allow_pd = false,
            },
        };
        err = i2c_new_master_bus(&bus_cfg, &s_bus);
        if (err != ESP_OK) {
            s_bus = NULL;
            return err;
        }
    } else {
        (void)i2c_master_bus_reset(s_bus);
    }

    uint8_t primary = (uint8_t)CONFIG_BRIDGE_OLED_I2C_ADDR;
    uint8_t alt = (primary == 0x3C) ? 0x3D : 0x3C;
    uint8_t found = 0;
    if (i2c_master_probe(s_bus, primary, 40) == ESP_OK) {
        found = primary;
    } else if (i2c_master_probe(s_bus, alt, 40) == ESP_OK) {
        found = alt;
    }
    if (found == 0) {
        return ESP_ERR_NOT_FOUND;
    }

    if (s_dev && s_oled_addr != found) {
        (void)i2c_master_bus_rm_device(s_dev);
        s_dev = NULL;
    }
    if (!s_dev) {
        i2c_device_config_t dev_cfg = {
            .dev_addr_length = I2C_ADDR_BIT_LEN_7,
            .device_address = found,
            .scl_speed_hz = 400000,
            .scl_wait_us = 0,
        };
        err = i2c_master_bus_add_device(s_bus, &dev_cfg, &s_dev);
        if (err != ESP_OK) {
            s_dev = NULL;
            return err;
        }
        s_oled_addr = found;
    }

    err = oled_send_init_sequence();
    if (err != ESP_OK) {
        return err;
    }
    s_sent_valid = false;
    return ESP_OK;
}

static bool oled_flush_page(uint8_t page, const uint8_t *data)
{
    uint8_t col = OLED_COL_OFFSET;
    uint8_t cmds[3] = {
        (uint8_t)(0xB0u | (page & 0x07u)),
        (uint8_t)(0x00u | (col & 0x0Fu)),
        (uint8_t)(0x10u | ((col >> 4) & 0x0Fu)),
    };
    esp_err_t err = oled_tx(0x00, cmds, sizeof(cmds));
    if (err != ESP_OK) {
        return false;
    }
    err = oled_tx(0x40, data, DISPLAY_WIDTH);
    return err == ESP_OK;
}

static void oled_mark_error(esp_err_t err)
{
    if (s_oled_ok) {
        ESP_LOGW(TAG, "OLED I2C error: %s (continuing; will retry)", esp_err_to_name(err));
    }
    s_oled_ok = false;
    s_sent_valid = false;
    s_last_recover_ms = now_ms();
    adapter_status_set_oled(ADAPTER_PERIPH_ERROR);
}

static bool oled_present(const display_canvas_t *c)
{
    if (!s_oled_ok || !s_dev) {
        return false;
    }
    for (uint8_t page = 0; page < DISPLAY_PAGES; page++) {
        const uint8_t *src = &c->fb[page * DISPLAY_WIDTH];
        if (s_sent_valid &&
            memcmp(src, &s_sent_fb[page * DISPLAY_WIDTH], DISPLAY_WIDTH) == 0) {
            continue;
        }
        if (!oled_flush_page(page, src)) {
            oled_mark_error(ESP_ERR_TIMEOUT);
            return false;
        }
        memcpy(&s_sent_fb[page * DISPLAY_WIDTH], src, DISPLAY_WIDTH);
    }
    s_sent_valid = true;
    return true;
}

static void handle_display_event(const adapter_event_t *ev, uint32_t now)
{
    if (s_phase != PHASE_RUNNING) {
        /* Startup screens are driven by the shared status snapshot; keep the
         * display queue drained so old notifications do not replay later. */
        return;
    }

    if (ev->type == ADAPTER_EVT_XBOX_DISCOVERY_STARTED ||
        ev->type == ADAPTER_EVT_PS3_DISCOVERY_STARTED) {
        if (!s_has_notify) {
            s_screen = DISPLAY_SCREEN_DASHBOARD;
            s_last_rotate_ms = now;
        }
        return;
    }

    display_notification_spec_t spec;
    if (!display_screens_notification_spec(ev, &spec)) {
        return;
    }
    s_has_notify = true;
    s_notify = spec;
    s_notify_start_ms = now;
    s_notify_duration_ms = spec.duration_ms ? spec.duration_ms : NOTIFY_DEFAULT_MS;
    /* Return to the previously selected screen after the notification. */
}

static void update_phase_and_rotation(uint32_t now, const adapter_status_t *st)
{
    switch (s_phase) {
    case PHASE_SPLASH:
        if ((now - s_phase_start_ms) >= STARTUP_SPLASH_MS) {
            s_phase = PHASE_PROGRESS;
            s_phase_start_ms = now;
        }
        break;

    case PHASE_PROGRESS:
        if (st->startup_finished &&
            (now - s_phase_start_ms) >= STARTUP_PROGRESS_MIN_MS) {
            s_phase = PHASE_RESULT;
            s_phase_start_ms = now;
        }
        break;

    case PHASE_RESULT:
        if ((now - s_phase_start_ms) >= STARTUP_RESULT_MS) {
            s_phase = PHASE_RUNNING;
            s_phase_start_ms = now;
            s_screen = DISPLAY_SCREEN_DASHBOARD;
            s_last_rotate_ms = now;
            s_has_notify = false;
        }
        break;

    case PHASE_RUNNING:
    default: {
        int req = s_req_screen;
        if (req >= 0) {
            s_req_screen = -1;
            if (req < DISPLAY_SCREEN_COUNT) {
                s_screen = (display_screen_t)req;
                s_last_rotate_ms = now;
            }
        }

        if (s_has_notify && s_notify_duration_ms > 0 &&
            (now - s_notify_start_ms) >= s_notify_duration_ms) {
            s_has_notify = false;
            s_last_rotate_ms = now;
        }

        /* Controller input screen is only shown while an Xbox controller is
         * connected. */
        if (s_screen == DISPLAY_SCREEN_INPUTS && !st->xbox_connected) {
            s_screen = DISPLAY_SCREEN_DASHBOARD;
            s_last_rotate_ms = now;
        }

        if (!s_has_notify) {
            if (connection_busy(st)) {
                s_last_rotate_ms = now;
            } else if (s_auto_rotate) {
#ifdef CONFIG_BRIDGE_SCREEN_ROTATE_MS
                uint32_t interval = CONFIG_BRIDGE_SCREEN_ROTATE_MS;
#else
                uint32_t interval = 8000u;
#endif
                if (interval < 1000u) interval = 1000u;
                if ((now - s_last_rotate_ms) >= interval) {
                    s_last_rotate_ms = now;
                    display_screen_t next = (display_screen_t)(((int)s_screen + 1) % DISPLAY_SCREEN_COUNT);
                    if (next == DISPLAY_SCREEN_INPUTS && !st->xbox_connected) {
                        next = (display_screen_t)(((int)next + 1) % DISPLAY_SCREEN_COUNT);
                    }
                    s_screen = next;
                }
            }
        }
        break;
    }
    }
}

static void render_current(uint32_t now, const adapter_status_t *st,
                           const bridge_snapshot_t *bridge)
{
    switch (s_phase) {
    case PHASE_SPLASH:
        display_render_startup_splash(&s_canvas, now - s_phase_start_ms);
        break;
    case PHASE_PROGRESS:
        display_render_startup_progress(&s_canvas, st, now - s_phase_start_ms);
        break;
    case PHASE_RESULT:
        display_render_startup_result(&s_canvas,
                                      st->startup_finished && st->startup_ok,
                                      now - s_phase_start_ms);
        break;
    case PHASE_RUNNING:
    default:
        if (s_has_notify) {
            display_notification_spec_t spec = s_notify;
            if (spec.port_title) {
                spec.port = st->ps3_port;
            }
            display_render_notification(&s_canvas, &spec, now - s_notify_start_ms);
            break;
        }
        switch (s_screen) {
        case DISPLAY_SCREEN_CONNECTIONS:
            display_render_connections(&s_canvas, st, bridge, (uint8_t)s_screen);
            break;
        case DISPLAY_SCREEN_INPUTS:
            display_render_inputs(&s_canvas, st, bridge, (uint8_t)s_screen);
            break;
        case DISPLAY_SCREEN_SYSTEM:
            display_render_system(&s_canvas, st, bridge, (uint8_t)s_screen);
            break;
        case DISPLAY_SCREEN_DASHBOARD:
        default:
            display_render_dashboard(&s_canvas, st, bridge, (uint8_t)s_screen);
            break;
        }
        break;
    }
}

static void display_task(void *arg)
{
    (void)arg;
    adapter_status_t st;
    bridge_snapshot_t bridge;

    uint32_t last_system_refresh = 0;
    uint32_t boot = now_ms();
    s_phase = PHASE_SPLASH;
    s_phase_start_ms = boot;
    s_screen = DISPLAY_SCREEN_DASHBOARD;
    s_last_rotate_ms = boot;
    s_sent_valid = false;

    while (s_running) {
        adapter_event_t ev;
        if (adapter_events_wait(ADAPTER_SUBSCRIBER_DISPLAY, &ev, DISPLAY_TICK_MS)) {
            handle_display_event(&ev, now_ms());
        }

        uint32_t now = now_ms();

        if (!s_oled_ok && (now - s_last_recover_ms) >= OLED_RECOVER_PERIOD_MS) {
            s_last_recover_ms = now;
            esp_err_t err = oled_hw_init();
            if (err == ESP_OK) {
                s_oled_ok = true;
                ESP_LOGI(TAG, "OLED recovered at I2C address 0x%02X", s_oled_addr);
                adapter_status_set_oled(ADAPTER_PERIPH_OK);
            } else {
                ESP_LOGD(TAG, "OLED recovery attempt failed: %s", esp_err_to_name(err));
            }
        }

        if (s_phase == PHASE_RUNNING && s_screen == DISPLAY_SCREEN_SYSTEM &&
            !s_has_notify && now - last_system_refresh < 250) continue;
        last_system_refresh = now;
        adapter_status_get(&st);
        bridge_get_snapshot(&bridge);

        update_phase_and_rotation(now, &st);
        render_current(now, &st, &bridge);
        (void)oled_present(&s_canvas);
    }

    if (s_dev) {
        (void)i2c_master_bus_rm_device(s_dev);
        s_dev = NULL;
    }
    if (s_bus) {
        (void)i2c_del_master_bus(s_bus);
        s_bus = NULL;
    }
    vTaskDelete(NULL);
}

esp_err_t display_start(void)
{
    s_auto_rotate =
#ifdef CONFIG_BRIDGE_SCREEN_ROTATE
        true;
#else
        false;
#endif
    esp_err_t err = oled_hw_init();
    if (err == ESP_OK) {
        s_oled_ok = true;
        adapter_status_set_oled(ADAPTER_PERIPH_OK);
        ESP_LOGI(TAG, "OLED ready at I2C address 0x%02X (SDA=%d SCL=%d, %s)",
                 s_oled_addr, CONFIG_BRIDGE_OLED_SDA_GPIO,
                 CONFIG_BRIDGE_OLED_SCL_GPIO,
                 (OLED_COL_OFFSET == 2u) ? "SH1106" : "SSD1306");
    } else {
        s_oled_ok = false;
        s_last_recover_ms = now_ms();
        adapter_status_set_oled(ADAPTER_PERIPH_ERROR);
        ESP_LOGW(TAG, "OLED init failed at 0x%02X/0x3D: %s (bridge continues; retrying)",
                 CONFIG_BRIDGE_OLED_I2C_ADDR, esp_err_to_name(err));
    }

    s_running = true;
    BaseType_t ok = xTaskCreatePinnedToCore(display_task, "display", DISPLAY_TASK_STACK, NULL,
                                DISPLAY_TASK_PRIO, &s_task, BRIDGE_APP_TASK_CORE);
    if (ok != pdPASS) {
        ESP_LOGE(TAG, "Display task create failed (bridge continues without OLED)");
        s_running = false;
        adapter_status_set_oled(ADAPTER_PERIPH_ERROR);
        return ESP_ERR_NO_MEM;
    }
    return err;
}

void display_request_screen(display_screen_t screen)
{
    if ((int)screen < 0 || screen >= DISPLAY_SCREEN_COUNT) {
        return;
    }
    s_req_screen = (int)screen;
    if (s_task) xTaskNotifyGive(s_task);
}

void display_next_screen(void)
{
    int current = (int)s_screen;
    if (current < 0 || current >= DISPLAY_SCREEN_COUNT) current = 0;
    s_req_screen = (current + 1) % DISPLAY_SCREEN_COUNT;
    if (s_task) xTaskNotifyGive(s_task);
}

void display_set_auto_rotate(bool enabled)
{
    s_auto_rotate = enabled;
    adapter_status_set_auto_rotate(enabled);
}

bool display_get_auto_rotate(void)
{
    return s_auto_rotate;
}

#else /* CONFIG_BRIDGE_OLED_ENABLED */

esp_err_t display_start(void)
{
    s_auto_rotate = false;
    ESP_LOGI(TAG, "OLED display disabled in Kconfig");
    adapter_status_set_oled(ADAPTER_PERIPH_DISABLED);
    return ESP_OK;
}

void display_request_screen(display_screen_t screen)
{
    (void)screen;
}

void display_next_screen(void)
{
}

void display_set_auto_rotate(bool enabled)
{
    s_auto_rotate = false;
    (void)enabled;
    adapter_status_set_auto_rotate(false);
}

bool display_get_auto_rotate(void)
{
    return false;
}

#endif /* CONFIG_BRIDGE_OLED_ENABLED */

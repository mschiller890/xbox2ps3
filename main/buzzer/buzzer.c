#include "buzzer.h"

#include <stdint.h>
#include <string.h>

#include "adapter_events.h"
#include "adapter_status.h"
#include "config.h"
#include "sdkconfig.h"

#include "driver/gpio.h"
#include "driver/ledc.h"
#include "esp_log.h"
#include "esp_timer.h"
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"

static const char *TAG = "buzzer";

#ifdef CONFIG_BRIDGE_BUZZER_ENABLED

typedef struct {
    uint16_t freq_hz;      /* 0 = silence */
    uint16_t duration_ms;
    uint8_t level_percent; /* scales passive PWM duty; ignored by active buzzer */
} tone_step_t;

typedef struct {
    const tone_step_t *steps;
    uint8_t count;
    uint8_t repeats;
} sound_pattern_t;

#define TONES(list) (list), (uint8_t)(sizeof(list) / sizeof((list)[0]))

/* Startup: two short ascending beeps. */
static const tone_step_t s_startup[] = {
    { 880, 70, 100 }, { 0, 55, 0 }, { 1320, 95, 100 },
};

/* BT initialized: one beep. */
static const tone_step_t s_bt_ready[] = {
    { 1568, 110, 100 },
};

/* Xbox pairing started: two quiet beeps (no continuous pairing beeping). */
static const tone_step_t s_xbox_pairing[] = {
    { 880, 55, 40 }, { 0, 70, 0 }, { 880, 55, 40 },
};

/* Xbox connected: two ascending beeps. */
static const tone_step_t s_xbox_connected[] = {
    { 1047, 85, 100 }, { 0, 50, 0 }, { 1568, 130, 100 },
};

/* Xbox (or PS3 link) disconnected: one longer low beep. */
static const tone_step_t s_disconnected[] = {
    { 392, 380, 75 },
};

/* PS3 connected: three ascending beeps. */
static const tone_step_t s_ps3_connected[] = {
    { 784, 75, 100 }, { 0, 50, 0 },
    { 988, 75, 100 }, { 0, 50, 0 },
    { 1319, 120, 100 },
};

/* P2 ready: three-note success melody. */
static const tone_step_t s_p2_ready[] = {
    { 1047, 90, 100 }, { 0, 35, 0 },
    { 1319, 90, 100 }, { 0, 35, 0 },
    { 1568, 170, 100 },
};

/* Pairing failed: three short warning beeps. */
static const tone_step_t s_pairing_failed[] = {
    { 622, 65, 100 }, { 0, 55, 0 },
    { 622, 65, 100 }, { 0, 55, 0 },
    { 622, 65, 100 },
};

/* Critical error: repeating low/high warning pattern. */
static const tone_step_t s_critical_error[] = {
    { 523, 130, 100 }, { 0, 90, 0 },
    { 392, 130, 100 }, { 0, 280, 0 },
};

/* Manual wiring test tone from the serial console. */
static const tone_step_t s_test_tone[] = {
    { 1000, 150, 100 },
};

typedef enum {
    SOUND_NONE = 0,
    SOUND_STARTUP,
    SOUND_BT_READY,
    SOUND_XBOX_PAIRING,
    SOUND_XBOX_CONNECTED,
    SOUND_DISCONNECTED,
    SOUND_PS3_CONNECTED,
    SOUND_P2_READY,
    SOUND_PAIRING_FAILED,
    SOUND_CRITICAL_ERROR,
    SOUND_TEST,
} sound_id_t;

static const sound_pattern_t s_patterns[] = {
    [SOUND_NONE] = { NULL, 0, 0 },
    [SOUND_STARTUP] = { TONES(s_startup), 1 },
    [SOUND_BT_READY] = { TONES(s_bt_ready), 1 },
    [SOUND_XBOX_PAIRING] = { TONES(s_xbox_pairing), 1 },
    [SOUND_XBOX_CONNECTED] = { TONES(s_xbox_connected), 1 },
    [SOUND_DISCONNECTED] = { TONES(s_disconnected), 1 },
    [SOUND_PS3_CONNECTED] = { TONES(s_ps3_connected), 1 },
    [SOUND_P2_READY] = { TONES(s_p2_ready), 1 },
    [SOUND_PAIRING_FAILED] = { TONES(s_pairing_failed), 1 },
    [SOUND_CRITICAL_ERROR] = { TONES(s_critical_error), 4 },
    [SOUND_TEST] = { TONES(s_test_tone), 1 },
};

#ifdef CONFIG_BRIDGE_BUZZER_TYPE_PASSIVE
#define BUZZER_PASSIVE 1
#else
#define BUZZER_PASSIVE 0
#endif

#define BUZZER_LEDC_MODE      LEDC_LOW_SPEED_MODE
#define BUZZER_LEDC_TIMER     LEDC_TIMER_0
#define BUZZER_LEDC_CHANNEL   LEDC_CHANNEL_0
#define BUZZER_LEDC_RES       LEDC_TIMER_10_BIT
#define BUZZER_LEDC_MAX_DUTY  ((1u << 10) - 1u)

static TaskHandle_t s_task;
static volatile bool s_running;
#ifdef CONFIG_BRIDGE_BUZZER_SOUNDS_ENABLED
static volatile bool s_sounds_enabled = true;
#else
static volatile bool s_sounds_enabled = false;
#endif
static volatile bool s_test_requested;
static uint16_t s_current_freq;
static bool s_output_on;
#if BUZZER_PASSIVE
static uint32_t s_duty_percent = 50;
#endif

static uint32_t now_ms(void)
{
    return (uint32_t)(esp_timer_get_time() / 1000ULL);
}

static void output_off(void)
{
    if (!s_output_on) {
        return;
    }
#if BUZZER_PASSIVE
    ledc_set_duty(BUZZER_LEDC_MODE, BUZZER_LEDC_CHANNEL, 0);
    ledc_update_duty(BUZZER_LEDC_MODE, BUZZER_LEDC_CHANNEL);
    s_current_freq = 0;
#else
    gpio_set_level((gpio_num_t)CONFIG_BRIDGE_BUZZER_GPIO, 0);
#endif
    s_output_on = false;
}

static void output_tone(uint16_t freq_hz, uint8_t level_percent)
{
    if (freq_hz == 0 || level_percent == 0) {
        output_off();
        return;
    }
#if BUZZER_PASSIVE
    if (s_current_freq != freq_hz) {
        esp_err_t err = ledc_set_freq(BUZZER_LEDC_MODE, BUZZER_LEDC_TIMER, freq_hz);
        if (err != ESP_OK) {
            ESP_LOGW(TAG, "ledc_set_freq(%u) failed: %s", freq_hz, esp_err_to_name(err));
            return;
        }
        s_current_freq = freq_hz;
    }
    uint32_t duty = (BUZZER_LEDC_MAX_DUTY * s_duty_percent * level_percent) / 10000u;
    if (duty == 0) duty = 1;
    if (duty > BUZZER_LEDC_MAX_DUTY) duty = BUZZER_LEDC_MAX_DUTY;
    ledc_set_duty(BUZZER_LEDC_MODE, BUZZER_LEDC_CHANNEL, duty);
    ledc_update_duty(BUZZER_LEDC_MODE, BUZZER_LEDC_CHANNEL);
#else
    (void)level_percent;
    if (!s_output_on) {
        gpio_set_level((gpio_num_t)CONFIG_BRIDGE_BUZZER_GPIO, 1);
    }
#endif
    s_output_on = true;
}

static const sound_pattern_t *pattern_for_event(adapter_event_type_t type, sound_id_t *id_out)
{
    sound_id_t id = SOUND_NONE;
    switch (type) {
    case ADAPTER_EVT_ADAPTER_STARTED:
        id = SOUND_STARTUP;
        break;
    case ADAPTER_EVT_BT_READY:
        id = SOUND_BT_READY;
        break;
    case ADAPTER_EVT_XBOX_PAIRING_STARTED:
        id = SOUND_XBOX_PAIRING;
        break;
    case ADAPTER_EVT_XBOX_CONNECTED:
        id = SOUND_XBOX_CONNECTED;
        break;
    case ADAPTER_EVT_XBOX_DISCONNECTED:
    case ADAPTER_EVT_PS3_DISCONNECTED:
        id = SOUND_DISCONNECTED;
        break;
    case ADAPTER_EVT_PS3_CONNECTED:
        id = SOUND_PS3_CONNECTED;
        break;
    case ADAPTER_EVT_P2_READY:
        id = SOUND_P2_READY;
        break;
    case ADAPTER_EVT_XBOX_PAIRING_FAILED:
    case ADAPTER_EVT_PAIRING_FAILED:
        id = SOUND_PAIRING_FAILED;
        break;
    case ADAPTER_EVT_BT_ERROR:
    case ADAPTER_EVT_CONNECTION_ERROR:
        id = SOUND_CRITICAL_ERROR;
        break;
    default:
        return NULL;
    }
    if (id_out) *id_out = id;
    return &s_patterns[id];
}

static void buzzer_task(void *arg)
{
    (void)arg;
    const sound_pattern_t *active = NULL;
    uint8_t step = 0;
    uint8_t repeats_left = 0;
    uint32_t step_start_ms = 0;

    while (s_running) {
        uint32_t wait_ms = 100;
        if (active && s_sounds_enabled) {
            uint32_t elapsed = now_ms() - step_start_ms;
            uint32_t dur = active->steps[step].duration_ms;
            wait_ms = (elapsed >= dur) ? 1 : (dur - elapsed);
            if (wait_ms > 100) wait_ms = 100;
        }

        adapter_event_t ev;
        bool got = adapter_events_wait(ADAPTER_SUBSCRIBER_BUZZER, &ev, wait_ms);

        if (!s_sounds_enabled) {
            if (active || s_output_on) {
                output_off();
            }
            active = NULL;
            s_test_requested = false;
            continue;
        }

        if (s_test_requested) {
            s_test_requested = false;
            active = &s_patterns[SOUND_TEST];
            repeats_left = active->repeats;
            step = 0;
            step_start_ms = now_ms();
            output_tone(active->steps[step].freq_hz, active->steps[step].level_percent);
        } else if (got) {
            const sound_pattern_t *p = pattern_for_event(ev.type, NULL);
            if (p && p->steps && p->count > 0) {
                active = p;
                repeats_left = p->repeats ? p->repeats : 1;
                step = 0;
                step_start_ms = now_ms();
                output_tone(active->steps[step].freq_hz, active->steps[step].level_percent);
            }
        }

        if (!active) {
            continue;
        }

        uint32_t now = now_ms();
        if ((now - step_start_ms) >= active->steps[step].duration_ms) {
            step++;
            if (step >= active->count) {
                if (repeats_left > 1) {
                    repeats_left--;
                    step = 0;
                } else {
                    output_off();
                    active = NULL;
                    continue;
                }
            }
            step_start_ms = now;
            output_tone(active->steps[step].freq_hz, active->steps[step].level_percent);
        }
    }

    output_off();
    vTaskDelete(NULL);
}

esp_err_t buzzer_start(void)
{
    esp_err_t err = ESP_OK;

#if BUZZER_PASSIVE
    s_duty_percent = CONFIG_BRIDGE_BUZZER_DUTY_PERCENT;
    if (s_duty_percent < 10) s_duty_percent = 10;
    if (s_duty_percent > 90) s_duty_percent = 90;
    ledc_timer_config_t timer = {
        .speed_mode = BUZZER_LEDC_MODE,
        .duty_resolution = BUZZER_LEDC_RES,
        .timer_num = BUZZER_LEDC_TIMER,
        .freq_hz = 1000,
        .clk_cfg = LEDC_AUTO_CLK,
    };
    err = ledc_timer_config(&timer);
    if (err == ESP_OK) {
        ledc_channel_config_t channel = {
            .gpio_num = CONFIG_BRIDGE_BUZZER_GPIO,
            .speed_mode = BUZZER_LEDC_MODE,
            .channel = BUZZER_LEDC_CHANNEL,
            .intr_type = LEDC_INTR_DISABLE,
            .timer_sel = BUZZER_LEDC_TIMER,
            .duty = 0,
            .hpoint = 0,
            .sleep_mode = LEDC_SLEEP_MODE_NO_ALIVE_NO_PD,
        };
        err = ledc_channel_config(&channel);
    }
    if (err == ESP_OK) {
        ledc_set_duty(BUZZER_LEDC_MODE, BUZZER_LEDC_CHANNEL, 0);
        ledc_update_duty(BUZZER_LEDC_MODE, BUZZER_LEDC_CHANNEL);
    }
#else
    gpio_config_t io = {
        .pin_bit_mask = 1ULL << CONFIG_BRIDGE_BUZZER_GPIO,
        .mode = GPIO_MODE_OUTPUT,
        .pull_up_en = GPIO_PULLUP_DISABLE,
        .pull_down_en = GPIO_PULLDOWN_DISABLE,
        .intr_type = GPIO_INTR_DISABLE,
    };
    err = gpio_config(&io);
    if (err == ESP_OK) {
        err = gpio_set_level((gpio_num_t)CONFIG_BRIDGE_BUZZER_GPIO, 0);
    }
#endif

    if (err != ESP_OK) {
        ESP_LOGE(TAG, "Buzzer init on GPIO%d failed: %s (bridge continues without buzzer)",
                 CONFIG_BRIDGE_BUZZER_GPIO, esp_err_to_name(err));
        adapter_status_set_buzzer(ADAPTER_PERIPH_ERROR, BUZZER_PASSIVE != 0, true);
        return err;
    }

    s_current_freq = 0;
    s_output_on = false;
    s_running = true;
    BaseType_t ok = xTaskCreatePinnedToCore(buzzer_task, "buzzer", BUZZER_TASK_STACK, NULL,
                                BUZZER_TASK_PRIO, &s_task, BRIDGE_APP_TASK_CORE);
    if (ok != pdPASS) {
        ESP_LOGE(TAG, "Buzzer task create failed (bridge continues without buzzer)");
        s_running = false;
        adapter_status_set_buzzer(ADAPTER_PERIPH_ERROR, BUZZER_PASSIVE != 0, true);
        return ESP_ERR_NO_MEM;
    }

    adapter_status_set_buzzer(ADAPTER_PERIPH_OK, BUZZER_PASSIVE != 0, true);
    ESP_LOGI(TAG, "Buzzer ready on GPIO%d (%s, sounds %s)",
             CONFIG_BRIDGE_BUZZER_GPIO, BUZZER_PASSIVE ? "passive LEDC" : "active GPIO",
             s_sounds_enabled ? "on" : "off");
    return ESP_OK;
}

void buzzer_set_sounds_enabled(bool enabled)
{
    s_sounds_enabled = enabled;
    adapter_status_set_sounds_enabled(enabled);
    /* Let the buzzer task silence the output so all LEDC/GPIO accesses stay
     * in a single task context. */
    if (s_task) xTaskNotifyGive(s_task);
}

bool buzzer_get_sounds_enabled(void)
{
    return s_sounds_enabled;
}

void buzzer_request_test_tone(void)
{
    s_test_requested = true;
    if (s_task) xTaskNotifyGive(s_task);
}

#else /* CONFIG_BRIDGE_BUZZER_ENABLED */

esp_err_t buzzer_start(void)
{
    ESP_LOGI(TAG, "Buzzer disabled in Kconfig");
    adapter_status_set_buzzer(ADAPTER_PERIPH_DISABLED, false, false);
    return ESP_OK;
}

void buzzer_set_sounds_enabled(bool enabled)
{
    adapter_status_set_sounds_enabled(enabled);
}

bool buzzer_get_sounds_enabled(void)
{
    return false;
}

void buzzer_request_test_tone(void)
{
}

#endif /* CONFIG_BRIDGE_BUZZER_ENABLED */

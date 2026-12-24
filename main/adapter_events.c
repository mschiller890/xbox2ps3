#include "adapter_events.h"

#include <string.h>

#include "esp_timer.h"
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"

#define ADAPTER_EVENT_QUEUE_LEN 24

typedef struct {
    adapter_event_t items[ADAPTER_EVENT_QUEUE_LEN];
    uint8_t count;
} event_queue_t;

static portMUX_TYPE s_lock = portMUX_INITIALIZER_UNLOCKED;
static event_queue_t s_queues[ADAPTER_SUBSCRIBER_COUNT];
static TaskHandle_t s_waiters[ADAPTER_SUBSCRIBER_COUNT];
static uint32_t s_last_post_ms[ADAPTER_EVENT_TYPE_COUNT];
static uint32_t s_dropped;
static bool s_initialized;

static uint32_t now_ms(void)
{
    return (uint32_t)(esp_timer_get_time() / 1000ULL);
}

static uint32_t dedup_window_ms(adapter_event_type_t type)
{
    switch (type) {
    case ADAPTER_EVT_ADAPTER_STARTED: return 0;
    case ADAPTER_EVT_BT_INITIALIZING:
    case ADAPTER_EVT_BT_READY:
    case ADAPTER_EVT_BT_ERROR: return 1000;
    case ADAPTER_EVT_XBOX_DISCOVERY_STARTED:
    case ADAPTER_EVT_PS3_DISCOVERY_STARTED: return 1000;
    case ADAPTER_EVT_XBOX_PAIRING_STARTED:
    case ADAPTER_EVT_PS3_PAIRING_STARTED: return 800;
    case ADAPTER_EVT_XBOX_AUTHENTICATING:
    case ADAPTER_EVT_PS3_CONNECTING: return 600;
    case ADAPTER_EVT_XBOX_CONNECTED:
    case ADAPTER_EVT_PS3_CONNECTED: return 300;
    case ADAPTER_EVT_XBOX_DISCONNECTED:
    case ADAPTER_EVT_PS3_DISCONNECTED: return 300;
    case ADAPTER_EVT_XBOX_PAIRING_FAILED:
    case ADAPTER_EVT_PAIRING_FAILED: return 1000;
    case ADAPTER_EVT_DS3_INITIALIZATION_STARTED:
    case ADAPTER_EVT_DS3_ENABLED: return 500;
    case ADAPTER_EVT_P2_READY: return 800;
    case ADAPTER_EVT_CONNECTION_ERROR: return 1200;
    default: return 300;
    }
}

adapter_event_priority_t adapter_event_default_priority(adapter_event_type_t type)
{
    switch (type) {
    case ADAPTER_EVT_P2_READY:
    case ADAPTER_EVT_BT_ERROR:
    case ADAPTER_EVT_CONNECTION_ERROR:
        return ADAPTER_EVT_PRIO_CRITICAL;

    case ADAPTER_EVT_BT_READY:
    case ADAPTER_EVT_XBOX_PAIRING_STARTED:
    case ADAPTER_EVT_XBOX_CONNECTED:
    case ADAPTER_EVT_XBOX_DISCONNECTED:
    case ADAPTER_EVT_XBOX_PAIRING_FAILED:
    case ADAPTER_EVT_PS3_PAIRING_STARTED:
    case ADAPTER_EVT_PS3_CONNECTING:
    case ADAPTER_EVT_PS3_CONNECTED:
    case ADAPTER_EVT_PS3_DISCONNECTED:
    case ADAPTER_EVT_DS3_ENABLED:
    case ADAPTER_EVT_PAIRING_FAILED:
        return ADAPTER_EVT_PRIO_HIGH;

    case ADAPTER_EVT_ADAPTER_STARTED:
    case ADAPTER_EVT_BT_INITIALIZING:
    case ADAPTER_EVT_XBOX_DISCOVERY_STARTED:
    case ADAPTER_EVT_XBOX_AUTHENTICATING:
    case ADAPTER_EVT_PS3_DISCOVERY_STARTED:
    case ADAPTER_EVT_DS3_INITIALIZATION_STARTED:
    default:
        return ADAPTER_EVT_PRIO_NORMAL;
    }
}

const char *adapter_event_name(adapter_event_type_t type)
{
    switch (type) {
    case ADAPTER_EVT_ADAPTER_STARTED: return "ADAPTER_STARTED";
    case ADAPTER_EVT_BT_INITIALIZING: return "BT_INITIALIZING";
    case ADAPTER_EVT_BT_READY: return "BT_READY";
    case ADAPTER_EVT_BT_ERROR: return "BT_ERROR";
    case ADAPTER_EVT_XBOX_DISCOVERY_STARTED: return "XBOX_DISCOVERY_STARTED";
    case ADAPTER_EVT_XBOX_PAIRING_STARTED: return "XBOX_PAIRING_STARTED";
    case ADAPTER_EVT_XBOX_AUTHENTICATING: return "XBOX_AUTHENTICATING";
    case ADAPTER_EVT_XBOX_CONNECTED: return "XBOX_CONNECTED";
    case ADAPTER_EVT_XBOX_DISCONNECTED: return "XBOX_DISCONNECTED";
    case ADAPTER_EVT_XBOX_PAIRING_FAILED: return "XBOX_PAIRING_FAILED";
    case ADAPTER_EVT_PS3_DISCOVERY_STARTED: return "PS3_DISCOVERY_STARTED";
    case ADAPTER_EVT_PS3_PAIRING_STARTED: return "PS3_PAIRING_STARTED";
    case ADAPTER_EVT_PS3_CONNECTING: return "PS3_CONNECTING";
    case ADAPTER_EVT_PS3_CONNECTED: return "PS3_CONNECTED";
    case ADAPTER_EVT_PS3_DISCONNECTED: return "PS3_DISCONNECTED";
    case ADAPTER_EVT_DS3_INITIALIZATION_STARTED: return "DS3_INITIALIZATION_STARTED";
    case ADAPTER_EVT_DS3_ENABLED: return "DS3_ENABLED";
    case ADAPTER_EVT_P2_READY: return "P2_READY";
    case ADAPTER_EVT_PAIRING_FAILED: return "PAIRING_FAILED";
    case ADAPTER_EVT_CONNECTION_ERROR: return "CONNECTION_ERROR";
    default: return "UNKNOWN";
    }
}

/* Caller holds s_lock. */
static void queue_push_locked(adapter_subscriber_t sub, const adapter_event_t *ev)
{
    event_queue_t *q = &s_queues[sub];

    /* Coalesce an identical event already waiting in this subscriber queue. */
    for (uint8_t i = 0; i < q->count; i++) {
        if (q->items[i].type == ev->type && q->items[i].arg == ev->arg) {
            q->items[i].timestamp_ms = ev->timestamp_ms;
            return;
        }
    }

    if (q->count < ADAPTER_EVENT_QUEUE_LEN) {
        q->items[q->count++] = *ev;
        return;
    }

    /* Full queue: keep high-priority events, discard the lowest-priority item
     * if the incoming event is more important.  Critical events may replace
     * an equal critical entry so the newest critical notification wins. */
    uint8_t victim = 0;
    adapter_event_priority_t lowest = q->items[0].priority;
    for (uint8_t i = 1; i < q->count; i++) {
        if (q->items[i].priority < lowest) {
            lowest = q->items[i].priority;
            victim = i;
        }
    }
    if (ev->priority > lowest ||
        (ev->priority == ADAPTER_EVT_PRIO_CRITICAL && lowest == ADAPTER_EVT_PRIO_CRITICAL)) {
        for (uint8_t i = victim; i + 1 < q->count; i++) {
            q->items[i] = q->items[i + 1];
        }
        q->items[q->count - 1] = *ev;
    } else {
        s_dropped++;
    }
}

/* Caller holds s_lock.  Returns highest priority, oldest within same priority. */
static bool queue_pop_locked(adapter_subscriber_t sub, adapter_event_t *out)
{
    event_queue_t *q = &s_queues[sub];
    if (q->count == 0) {
        return false;
    }
    uint8_t best = 0;
    for (uint8_t i = 1; i < q->count; i++) {
        if (q->items[i].priority > q->items[best].priority) {
            best = i;
        }
    }
    *out = q->items[best];
    for (uint8_t i = best; i + 1 < q->count; i++) {
        q->items[i] = q->items[i + 1];
    }
    q->count--;
    return true;
}

esp_err_t adapter_events_init(void)
{
    portENTER_CRITICAL(&s_lock);
    memset(s_queues, 0, sizeof(s_queues));
    memset(s_waiters, 0, sizeof(s_waiters));
    memset(s_last_post_ms, 0, sizeof(s_last_post_ms));
    s_dropped = 0;
    s_initialized = true;
    portEXIT_CRITICAL(&s_lock);
    return ESP_OK;
}

bool adapter_events_post(adapter_event_type_t type, adapter_source_t source, int32_t arg)
{
    if (type >= ADAPTER_EVENT_TYPE_COUNT) {
        return false;
    }

    uint32_t t = now_ms();
    adapter_event_t ev = {
        .type = type,
        .priority = adapter_event_default_priority(type),
        .source = source,
        .arg = arg,
        .timestamp_ms = t,
    };

    TaskHandle_t notify[ADAPTER_SUBSCRIBER_COUNT] = { NULL, NULL };
    bool accepted = false;

    portENTER_CRITICAL(&s_lock);
    if (!s_initialized) {
        portEXIT_CRITICAL(&s_lock);
        return false;
    }
    uint32_t window = dedup_window_ms(type);
    if (window > 0 && s_last_post_ms[type] != 0 &&
        (uint32_t)(t - s_last_post_ms[type]) < window) {
        portEXIT_CRITICAL(&s_lock);
        return false;
    }
    s_last_post_ms[type] = (t == 0) ? 1 : t;

    for (uint8_t s = 0; s < ADAPTER_SUBSCRIBER_COUNT; s++) {
        queue_push_locked((adapter_subscriber_t)s, &ev);
        notify[s] = s_waiters[s];
    }
    accepted = true;
    portEXIT_CRITICAL(&s_lock);

    for (uint8_t s = 0; s < ADAPTER_SUBSCRIBER_COUNT; s++) {
        if (notify[s]) {
            xTaskNotifyGive(notify[s]);
        }
    }
    return accepted;
}

bool adapter_events_wait(adapter_subscriber_t sub, adapter_event_t *out, uint32_t timeout_ms)
{
    if (sub >= ADAPTER_SUBSCRIBER_COUNT || !out) {
        return false;
    }

    TaskHandle_t self = xTaskGetCurrentTaskHandle();
    TickType_t start = xTaskGetTickCount();
    TickType_t timeout_ticks = pdMS_TO_TICKS(timeout_ms);
    bool first = true;

    for (;;) {
        portENTER_CRITICAL(&s_lock);
        s_waiters[sub] = self;
        if (queue_pop_locked(sub, out)) {
            portEXIT_CRITICAL(&s_lock);
            return true;
        }
        portEXIT_CRITICAL(&s_lock);

        TickType_t wait_ticks = 0;
        if (timeout_ms > 0) {
            if (first) {
                wait_ticks = timeout_ticks;
            } else {
                TickType_t elapsed = xTaskGetTickCount() - start;
                if (elapsed >= timeout_ticks) {
                    return false;
                }
                wait_ticks = timeout_ticks - elapsed;
            }
        } else {
            return false;
        }

        first = false;
        ulTaskNotifyTake(pdTRUE, wait_ticks);
    }
}

uint32_t adapter_events_dropped_count(void)
{
    uint32_t value;
    portENTER_CRITICAL(&s_lock);
    value = s_dropped;
    portEXIT_CRITICAL(&s_lock);
    return value;
}

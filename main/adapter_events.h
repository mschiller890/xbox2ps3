#pragma once

#include <stdbool.h>
#include <stdint.h>
#include "esp_err.h"

#ifdef __cplusplus
extern "C" {
#endif

/* Centralised adapter events consumed independently by the display and buzzer.
 * Events are posted from Bluetooth callbacks/tasks with a non-blocking,
 * bounded, priority-aware queue per subscriber. */

typedef enum {
    ADAPTER_EVT_ADAPTER_STARTED = 0,
    ADAPTER_EVT_BT_INITIALIZING,
    ADAPTER_EVT_BT_READY,
    ADAPTER_EVT_BT_ERROR,

    ADAPTER_EVT_XBOX_DISCOVERY_STARTED,
    ADAPTER_EVT_XBOX_PAIRING_STARTED,
    ADAPTER_EVT_XBOX_AUTHENTICATING,
    ADAPTER_EVT_XBOX_CONNECTED,
    ADAPTER_EVT_XBOX_DISCONNECTED,
    ADAPTER_EVT_XBOX_PAIRING_FAILED,

    ADAPTER_EVT_PS3_DISCOVERY_STARTED,
    ADAPTER_EVT_PS3_PAIRING_STARTED,
    ADAPTER_EVT_PS3_CONNECTING,
    ADAPTER_EVT_PS3_CONNECTED,
    ADAPTER_EVT_PS3_DISCONNECTED,

    ADAPTER_EVT_DS3_INITIALIZATION_STARTED,
    ADAPTER_EVT_DS3_ENABLED,
    ADAPTER_EVT_P2_READY,
    ADAPTER_EVT_PAIRING_FAILED,
    ADAPTER_EVT_CONNECTION_ERROR,

    ADAPTER_EVENT_TYPE_COUNT
} adapter_event_type_t;

typedef enum {
    ADAPTER_SOURCE_XBOX = 0,
    ADAPTER_SOURCE_PS3 = 1,
    ADAPTER_SOURCE_BT = 2,
} adapter_source_t;

typedef enum {
    ADAPTER_EVT_PRIO_LOW = 0,
    ADAPTER_EVT_PRIO_NORMAL = 1,
    ADAPTER_EVT_PRIO_HIGH = 2,
    ADAPTER_EVT_PRIO_CRITICAL = 3,
} adapter_event_priority_t;

typedef struct {
    adapter_event_type_t type;
    adapter_event_priority_t priority;
    adapter_source_t source;
    int32_t arg;              /* error code / reason, meaning is event-specific */
    uint32_t timestamp_ms;
} adapter_event_t;

typedef enum {
    ADAPTER_SUBSCRIBER_DISPLAY = 0,
    ADAPTER_SUBSCRIBER_BUZZER = 1,
    ADAPTER_SUBSCRIBER_COUNT
} adapter_subscriber_t;

esp_err_t adapter_events_init(void);

/* Non-blocking; safe from Bluetooth callbacks/tasks.  Applies per-type dedup
 * and bounded priority queues so repeated callbacks cannot flood consumers. */
bool adapter_events_post(adapter_event_type_t type, adapter_source_t source, int32_t arg);

/* Consumer tasks call adapter_events_wait() with their own subscriber slot.
 * The task is woken via a task notification; it remains safe to add a future
 * consumer or physical navigation task. */
bool adapter_events_wait(adapter_subscriber_t sub, adapter_event_t *out, uint32_t timeout_ms);

uint32_t adapter_events_dropped_count(void);
const char *adapter_event_name(adapter_event_type_t type);
adapter_event_priority_t adapter_event_default_priority(adapter_event_type_t type);

#ifdef __cplusplus
}
#endif

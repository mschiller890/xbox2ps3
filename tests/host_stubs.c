/* Minimal ESP-IDF/FreeRTOS stand-ins for host OLED and status tests. */
#include "host_stubs.h"

#include <stdbool.h>
#include <stdlib.h>

#include "adapter_events.h"
#include "esp_chip_info.h"
#include "esp_system.h"
#include "esp_timer.h"
#include "freertos/FreeRTOS.h"
#include "freertos/semphr.h"
#include "temperature.h"

static int64_t s_time_us = 1000000;
static uint32_t s_free_heap = 200u * 1024u;
static int s_chip_revision = 301;
static float s_temperature_c = 42.0f;
static bool s_temperature_available = true;

void host_stubs_set_time_us(int64_t us) { s_time_us = us; }
void host_stubs_set_free_heap(uint32_t bytes) { s_free_heap = bytes; }
void host_stubs_set_chip_revision(int revision) { s_chip_revision = revision; }
void host_stubs_set_temperature_c(float celsius) { s_temperature_c = celsius; }
void host_stubs_set_temperature_available(bool available)
{
    s_temperature_available = available;
}

void host_stubs_reset(void)
{
    s_time_us = 1000000;
    s_free_heap = 200u * 1024u;
    s_chip_revision = 301;
    s_temperature_c = 42.0f;
    s_temperature_available = true;
}

bool bridge_temperature_read_c(float *out_celsius)
{
    if (!out_celsius || !s_temperature_available) return false;
    *out_celsius = s_temperature_c;
    return true;
}

int64_t esp_timer_get_time(void) { return s_time_us; }
uint32_t esp_get_free_heap_size(void) { return s_free_heap; }

void esp_chip_info(esp_chip_info_t *info)
{
    if (info) info->revision = s_chip_revision;
}

SemaphoreHandle_t xSemaphoreCreateMutex(void)
{
    static int s_dummy;
    return &s_dummy;
}

BaseType_t xSemaphoreTake(SemaphoreHandle_t sem, TickType_t ticks)
{
    (void)sem;
    (void)ticks;
    return pdPASS;
}

BaseType_t xSemaphoreGive(SemaphoreHandle_t sem)
{
    (void)sem;
    return pdPASS;
}

bool adapter_events_post(adapter_event_type_t type, adapter_source_t source,
                         int32_t arg)
{
    (void)type;
    (void)source;
    (void)arg;
    return true;
}

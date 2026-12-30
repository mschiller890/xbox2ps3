#pragma once

#include <stdbool.h>
#include <stdint.h>

#include "adapter_events.h"
#include "adapter_status.h"
#include "controller_state.h"
#include "display.h"
#include "display_gfx.h"

#ifdef __cplusplus
extern "C" {
#endif

typedef enum {
    NOTIFY_ICON_NONE = 0,
    NOTIFY_ICON_CHECK,
    NOTIFY_ICON_WARNING,
    NOTIFY_ICON_CONTROLLER,
} display_notify_icon_t;

typedef struct {
    const char *title;
    const char *line1;
    const char *line2;        /* optional second small line */
    display_notify_icon_t icon;
    bool dots_anim;
    bool port_title;          /* compose "<P#> READY!" from live port */
    uint8_t port;             /* assigned port 1..7, 0 = unknown */
    uint32_t duration_ms;     /* 0 = use configured default */
    adapter_event_priority_t priority;
} display_notification_spec_t;

bool display_screens_notification_spec(const adapter_event_t *ev,
                                       display_notification_spec_t *out);

void display_render_startup_splash(display_canvas_t *c, uint32_t elapsed_ms);
void display_render_startup_progress(display_canvas_t *c,
                                     const adapter_status_t *st,
                                     uint32_t elapsed_ms);
void display_render_startup_result(display_canvas_t *c, bool ok,
                                   uint32_t elapsed_ms);

void display_render_dashboard(display_canvas_t *c,
                              const adapter_status_t *st,
                              const bridge_snapshot_t *bridge,
                              uint8_t page);
void display_render_connections(display_canvas_t *c,
                                const adapter_status_t *st,
                                const bridge_snapshot_t *bridge,
                                uint8_t page);
void display_render_inputs(display_canvas_t *c,
                           const adapter_status_t *st,
                           const bridge_snapshot_t *bridge,
                           uint8_t page);
void display_render_system(display_canvas_t *c,
                           const adapter_status_t *st,
                           const bridge_snapshot_t *bridge,
                           uint8_t page);
void display_render_notification(display_canvas_t *c,
                                 const display_notification_spec_t *spec,
                                 uint32_t elapsed_ms);

#ifdef __cplusplus
}
#endif

#include "display_screens.h"

#include <stdio.h>
#include <string.h>

#include "config.h"
#include "sdkconfig.h"

#include "esp_chip_info.h"
#include "esp_system.h"
#include "esp_timer.h"

/* ---------- shared drawing helpers ---------- */

static void draw_header(display_canvas_t *c, const char *title, uint8_t page)
{
    gfx_fill_rect(c, 0, 0, DISPLAY_WIDTH, 11, true);
    gfx_draw_text(c, 2, 2, title, 1, false);

    /* Four page dots, active one solid. */
    for (int i = 0; i < DISPLAY_SCREEN_COUNT; i++) {
        int x = 111 + i * 4;
        if (i == (int)page) {
            gfx_fill_rect(c, x, 4, 3, 3, false);
        } else {
            gfx_rect(c, x, 4, 3, 3, false);
        }
    }
}

static void draw_tag(display_canvas_t *c, int x, int y, const char *text)
{
    int w = gfx_text_width(text, 1) + 4;
    gfx_fill_rect(c, x, y, w, 9, true);
    gfx_draw_text(c, x + 2, y + 1, text, 1, false);
}

static void draw_button(display_canvas_t *c, int x, int y, int w, int h,
                        const char *label, bool active)
{
    if (active) {
        gfx_fill_rect(c, x, y, w, h, true);
        int tw = gfx_text_width(label, 1);
        gfx_draw_text(c, x + (w - tw) / 2, y + (h - 7) / 2, label, 1, false);
    } else {
        gfx_rect(c, x, y, w, h, true);
        int tw = gfx_text_width(label, 1);
        gfx_draw_text(c, x + (w - tw) / 2, y + (h - 7) / 2, label, 1, true);
    }
}

static void draw_bar(display_canvas_t *c, int x, int y, int w, int h,
                     uint32_t value, uint32_t max_value)
{
    gfx_rect(c, x, y, w, h, true);
    if (w <= 2 || h <= 2 || max_value == 0) return;
    if (value > max_value) value = max_value;
    int inner_w = w - 2;
    int fill = (int)(((uint64_t)value * (uint64_t)inner_w + max_value / 2) / max_value);
    if (value > 0 && fill == 0) fill = 1;
    gfx_fill_rect(c, x + 1, y + 1, fill, h - 2, true);
}

static void draw_stick(display_canvas_t *c, int x, int y, int size,
                       uint16_t lx, uint16_t ly, bool valid)
{
    gfx_rect(c, x, y, size, size, true);
    int cx = x + size / 2;
    int cy = y + size / 2;
    /* Subtle crosshair */
    for (int i = 2; i < size - 1; i += 2) {
        if (i != size / 2) {
            gfx_pixel(c, x + i, cy, true);
            gfx_pixel(c, cx, y + i, true);
        }
    }
    if (!valid) return;
    int px = x + 1 + (int)(((uint32_t)lx * (uint32_t)(size - 3)) / 65535u);
    int py = y + 1 + (int)(((uint32_t)ly * (uint32_t)(size - 3)) / 65535u);
    if (px < x + 1) px = x + 1;
    if (px > x + size - 2) px = x + size - 2;
    if (py < y + 1) py = y + 1;
    if (py > y + size - 2) py = y + size - 2;
    gfx_fill_rect(c, px - 1, py - 1, 3, 3, true);
}

static void draw_dpad(display_canvas_t *c, int x, int y, uint32_t buttons)
{
    /* 20 x 20 box with a cross-shaped d-pad. */
    gfx_rect(c, x, y, 20, 20, true);
    const struct { int rx, ry, rw, rh; uint32_t bit; } arms[4] = {
        { x + 7,  y + 2,  6, 5, CTRL_BTN_DPAD_UP },
        { x + 13, y + 7,  5, 6, CTRL_BTN_DPAD_RIGHT },
        { x + 7,  y + 13, 6, 5, CTRL_BTN_DPAD_DOWN },
        { x + 2,  y + 7,  5, 6, CTRL_BTN_DPAD_LEFT },
    };
    for (int i = 0; i < 4; i++) {
        bool on = (buttons & arms[i].bit) != 0;
        if (on) {
            gfx_fill_rect(c, arms[i].rx, arms[i].ry, arms[i].rw, arms[i].rh, true);
        } else {
            gfx_rect(c, arms[i].rx, arms[i].ry, arms[i].rw, arms[i].rh, true);
        }
    }
    gfx_fill_rect(c, x + 9, y + 9, 3, 3, true);
}

static void draw_battery(display_canvas_t *c, int x, int y,
                         const xbox_raw_state_t *raw)
{
    gfx_rect(c, x, y, 20, 9, true);
    gfx_fill_rect(c, x + 20, y + 2, 2, 5, true);
    if (!raw || !raw->battery_valid) {
        gfx_draw_text(c, x + 7, y + 1, "?", 1, true);
        return;
    }
    int fill = ((int)raw->battery_percent * 16 + 50) / 100;
    if (fill > 16) fill = 16;
    if (fill > 0) gfx_fill_rect(c, x + 2, y + 2, fill, 5, true);
}

/* ---------- notification mapping ---------- */

bool display_screens_notification_spec(const adapter_event_t *ev,
                                       display_notification_spec_t *out)
{
    if (!ev || !out) return false;
    memset(out, 0, sizeof(*out));
    out->priority = ev->priority;

    switch (ev->type) {
    case ADAPTER_EVT_XBOX_PAIRING_STARTED:
        out->title = "PAIRING XBOX";
        out->line1 = "WAITING FOR DEVICE";
        out->dots_anim = true;
        return true;

    case ADAPTER_EVT_XBOX_AUTHENTICATING:
        out->title = "AUTHENTICATING";
        out->line1 = "XBOX CONTROLLER";
        out->dots_anim = true;
        return true;

    case ADAPTER_EVT_XBOX_CONNECTED:
        out->title = "XBOX CONNECTED";
        out->line1 = "CONTROLLER READY";
        out->icon = NOTIFY_ICON_CHECK;
        return true;

    case ADAPTER_EVT_XBOX_DISCONNECTED:
        out->title = "DEVICE LOST";
        out->line1 = "XBOX DISCONNECTED";
        out->line2 = "WAITING TO RECONNECT";
        return true;

    case ADAPTER_EVT_XBOX_PAIRING_FAILED:
        out->title = "PAIRING FAILED";
        out->line1 = "XBOX RETRY";
        out->icon = NOTIFY_ICON_WARNING;
        return true;

    case ADAPTER_EVT_PS3_PAIRING_STARTED:
        out->title = "PAIRING PS3";
        out->line1 = "WAITING FOR PS3";
        out->dots_anim = true;
        return true;

    case ADAPTER_EVT_PS3_CONNECTING:
        out->title = "CONNECTING PS3";
        out->line1 = "ESTABLISHING LINK";
        out->dots_anim = true;
        return true;

    case ADAPTER_EVT_PS3_CONNECTED:
        /* Link is up, but DS3 initialization is NOT complete yet. */
        out->title = "DS3 INIT";
        out->line1 = "PS3 LINK ESTABLISHED";
        out->dots_anim = true;
        return true;

    case ADAPTER_EVT_DS3_ENABLED:
        out->title = "DS3 ENABLED";
        out->line1 = "STARTING INPUT";
        out->icon = NOTIFY_ICON_CHECK;
        out->duration_ms = 900;
        return true;

    case ADAPTER_EVT_P2_READY:
        out->title = "P2 READY!";
        out->line1 = "CONTROLLER ACTIVE";
        out->icon = NOTIFY_ICON_CONTROLLER;
        out->duration_ms = 2400;
        return true;

    case ADAPTER_EVT_PS3_DISCONNECTED:
        out->title = "DEVICE LOST";
        out->line1 = "PS3 DISCONNECTED";
        out->line2 = "WAITING TO RECONNECT";
        return true;

    case ADAPTER_EVT_PAIRING_FAILED:
        out->title = "PAIRING FAILED";
        out->line1 = (ev->source == ADAPTER_SOURCE_PS3) ? "PS3 RETRY" : "RETRYING";
        out->icon = NOTIFY_ICON_WARNING;
        return true;

    case ADAPTER_EVT_CONNECTION_ERROR:
    case ADAPTER_EVT_BT_ERROR:
        out->title = "CONNECTION ERROR";
        out->line1 = "RETRYING...";
        out->icon = NOTIFY_ICON_WARNING;
        out->duration_ms = 2200;
        return true;

    case ADAPTER_EVT_DS3_INITIALIZATION_STARTED:
    case ADAPTER_EVT_XBOX_DISCOVERY_STARTED:
    case ADAPTER_EVT_PS3_DISCOVERY_STARTED:
    case ADAPTER_EVT_BT_READY:
    case ADAPTER_EVT_BT_INITIALIZING:
    case ADAPTER_EVT_ADAPTER_STARTED:
    default:
        return false;
    }
}

static void draw_notification_title(display_canvas_t *c, const char *title,
                                    int y_one, int y_two)
{
    int full_w = gfx_text_width(title, 2);
    if (full_w <= DISPLAY_WIDTH - 6) {
        gfx_draw_text_centered(c, y_one, title, 2, true);
        return;
    }

    /* Wrap at a space; our notification titles are at most two words. */
    const char *space = strrchr(title, ' ');
    if (space && space != title && space[1] != '\0') {
        char line1[24] = {0};
        size_t n1 = (size_t)(space - title);
        if (n1 >= sizeof(line1)) n1 = sizeof(line1) - 1;
        memcpy(line1, title, n1);
        line1[n1] = '\0';
        if (gfx_text_width(line1, 2) <= DISPLAY_WIDTH - 6 &&
            gfx_text_width(space + 1, 2) <= DISPLAY_WIDTH - 6) {
            gfx_draw_text_centered(c, y_two, line1, 2, true);
            gfx_draw_text_centered(c, y_two + 14, space + 1, 2, true);
            return;
        }
    }
    gfx_draw_text_centered(c, y_one, title, 2, true);
}

void display_render_notification(display_canvas_t *c,
                                 const display_notification_spec_t *spec,
                                 uint32_t elapsed_ms)
{
    if (!c || !spec) return;
    gfx_clear(c);

    bool two_line_title = gfx_text_width(spec->title, 2) > DISPLAY_WIDTH - 6;
    bool has_line2 = spec->line2 && spec->line2[0];

    if (has_line2) {
        draw_notification_title(c, spec->title, 12, 6);
        gfx_draw_text_centered(c, 43, spec->line1, 1, true);
        gfx_draw_text_centered(c, 53, spec->line2, 1, true);
        return;
    }

    if (two_line_title) {
        draw_notification_title(c, spec->title, 6, 6);
        if (spec->icon != NOTIFY_ICON_NONE) {
            int cy = 44;
            if (spec->icon == NOTIFY_ICON_CHECK) gfx_icon_check(c, 64, cy, true);
            else if (spec->icon == NOTIFY_ICON_WARNING) gfx_icon_warning(c, 64, cy, true);
            else if (spec->icon == NOTIFY_ICON_CONTROLLER) gfx_icon_controller(c, 64, cy, true);
        } else if (spec->dots_anim) {
            gfx_anim_dots(c, 64, 44, elapsed_ms / 120, true);
        }
        gfx_draw_text_centered(c, 54, spec->line1, 1, true);
    } else {
        draw_notification_title(c, spec->title, 15, 6);
        if (spec->icon != NOTIFY_ICON_NONE) {
            int cy = 42;
            if (spec->icon == NOTIFY_ICON_CHECK) gfx_icon_check(c, 64, cy, true);
            else if (spec->icon == NOTIFY_ICON_WARNING) gfx_icon_warning(c, 64, cy, true);
            else if (spec->icon == NOTIFY_ICON_CONTROLLER) gfx_icon_controller(c, 64, cy, true);
        } else if (spec->dots_anim) {
            gfx_anim_dots(c, 64, 42, elapsed_ms / 120, true);
        }
        gfx_draw_text_centered(c, 54, spec->line1, 1, true);
    }
}

/* ---------- startup ---------- */

void display_render_startup_splash(display_canvas_t *c, uint32_t elapsed_ms)
{
    gfx_clear(c);
    gfx_hline(c, 4, 5, 120, true);
    gfx_hline(c, 4, 59, 120, true);
    gfx_fill_rect(c, 4, 5, 3, 3, true);
    gfx_fill_rect(c, 121, 5, 3, 3, true);
    gfx_fill_rect(c, 4, 57, 3, 3, true);
    gfx_fill_rect(c, 121, 57, 3, 3, true);

    gfx_draw_text_centered(c, 17, "XBOX2PS3", 2, true);
    gfx_draw_text_centered(c, 38, "INITIALIZING", 1, true);
    gfx_draw_text_centered(c, 48, "v" BRIDGE_FW_VERSION, 1, true);

    /* Small moving progress pixel along the bottom rule. */
    int pos = (int)((elapsed_ms % 1000u) * 92u / 1000u);
    gfx_fill_rect(c, 18 + pos, 58, 10, 1, true);
}

typedef struct {
    const char *label;
    adapter_init_state_t state;
} startup_item_t;

static adapter_init_state_t oled_init_state(adapter_periph_state_t state)
{
    switch (state) {
    case ADAPTER_PERIPH_OK:
    case ADAPTER_PERIPH_DISABLED:
        return ADAPTER_INIT_OK;
    case ADAPTER_PERIPH_ERROR:
        return ADAPTER_INIT_FAILED;
    case ADAPTER_PERIPH_INITIALIZING:
    default:
        return ADAPTER_INIT_PENDING;
    }
}

static bool startup_item_ok(const adapter_status_t *st)
{
    return oled_init_state(st->oled_state) == ADAPTER_INIT_OK &&
           st->init_bt == ADAPTER_INIT_OK &&
           st->init_xbox_host == ADAPTER_INIT_OK &&
           st->init_ps3_device == ADAPTER_INIT_OK;
}

void display_render_startup_progress(display_canvas_t *c,
                                     const adapter_status_t *st,
                                     uint32_t elapsed_ms)
{
    gfx_clear(c);
    gfx_fill_rect(c, 0, 0, DISPLAY_WIDTH, 11, true);
    gfx_draw_text(c, 2, 2, "INITIALIZATION", 1, false);

    startup_item_t items[4] = {
        { "OLED",       oled_init_state(st->oled_state) },
        { "BLUETOOTH",  st->init_bt },
        { "XBOX HOST",  st->init_xbox_host },
        { "PS3 DEVICE", st->init_ps3_device },
    };

    uint32_t phase = elapsed_ms / 300u;
    for (int i = 0; i < 4; i++) {
        int y = 14 + i * 10;
        if (items[i].state == ADAPTER_INIT_OK) {
            gfx_draw_text(c, 18, y, "[OK]", 1, true);
        } else if (items[i].state == ADAPTER_INIT_FAILED) {
            gfx_draw_text(c, 18, y, "[!!]", 1, true);
        } else {
            /* Animated pending marker: [.] [..] [...]. */
            unsigned dots = (unsigned)(phase % 3u) + 1u;
            const char *marker = "   ";
            if (dots == 1) marker = ".  ";
            else if (dots == 2) marker = ".. ";
            else marker = "...";
            gfx_draw_text(c, 18, y, "[", 1, true);
            gfx_draw_text(c, 24, y, marker, 1, true);
            gfx_draw_text(c, 42, y, "]", 1, true);
        }
        gfx_draw_text(c, 52, y, items[i].label, 1, true);
    }

    const char *footer = "PLEASE WAIT";
    if (st->startup_finished) {
        footer = startup_item_ok(st) ? "COMPLETE" : "INIT FAILED";
    }
    gfx_draw_text_centered(c, 55, footer, 1, true);
}

void display_render_startup_result(display_canvas_t *c, bool ok,
                                   uint32_t elapsed_ms)
{
    gfx_clear(c);
    gfx_hline(c, 4, 4, 120, true);
    gfx_hline(c, 4, 59, 120, true);
    if (ok) {
        gfx_draw_text_centered(c, 11, "ADAPTER", 2, true);
        gfx_draw_text_centered(c, 26, "READY", 2, true);
        gfx_icon_check(c, 64, 49, true);
    } else {
        gfx_draw_text_centered(c, 10, "INIT", 2, true);
        gfx_draw_text_centered(c, 24, "FAILED", 2, true);
        gfx_icon_warning(c, 64, 43, true);
        gfx_draw_text_centered(c, 55, "CHECK SERIAL LOG", 1, true);
    }
    (void)elapsed_ms;
}

/* ---------- main dashboard ---------- */

static const char *dashboard_footer(const adapter_status_t *st)
{
    if (st->p2_ready) return "P2 READY";
    if (st->bt_state == ADAPTER_BT_STATE_ERROR ||
        st->bt_state == ADAPTER_BT_STATE_DISABLED ||
        st->xbox_state == ADAPTER_XBOX_STATE_FAILED ||
        st->ps3_state == ADAPTER_PS3_STATE_FAILED) {
        return "LINK ERROR";
    }
    if (st->xbox_connected && st->ps3_connected && !st->ds3_enabled) {
        return "INITIALIZING DS3";
    }
    if (st->xbox_connected && !st->ps3_connected) return "WAITING FOR PS3";
    if (!st->xbox_connected && st->ps3_connected) return "WAITING FOR XBOX";
    if (st->xbox_state == ADAPTER_XBOX_STATE_DISCOVERING) return "SEARCHING XBOX";
    return "NOT READY";
}

static void draw_state_row(display_canvas_t *c, int y, const char *label,
                           const char *state, bool good, bool error)
{
    if (error) {
        /* small cross */
        gfx_line(c, 3, y + 2, 7, y + 6, true);
        gfx_line(c, 7, y + 2, 3, y + 6, true);
    } else if (good) {
        gfx_fill_rect(c, 3, y + 3, 4, 4, true);
    } else {
        gfx_rect(c, 3, y + 2, 5, 5, true);
    }
    gfx_draw_text(c, 12, y + 1, label, 1, true);
    gfx_draw_text_right(c, DISPLAY_WIDTH - 2, y + 1, state, 1, true);
}

void display_render_dashboard(display_canvas_t *c,
                              const adapter_status_t *st,
                              const bridge_snapshot_t *bridge,
                              uint8_t page)
{
    gfx_clear(c);
    draw_header(c, "XBOX2PS3", page);

    bool xb_good = st->xbox_state == ADAPTER_XBOX_STATE_CONNECTED;
    bool xb_err = st->xbox_state == ADAPTER_XBOX_STATE_FAILED ||
                  st->xbox_state == ADAPTER_XBOX_STATE_BLUETOOTH_DISABLED;
    draw_state_row(c, 12, "XBOX", adapter_xbox_state_label(st->xbox_state),
                   xb_good, xb_err);

    bool ps_good = st->ps3_state == ADAPTER_PS3_STATE_P2_READY;
    bool ps_err = st->ps3_state == ADAPTER_PS3_STATE_FAILED;
    draw_state_row(c, 23, "PS3", adapter_ps3_state_label(st->ps3_state),
                   ps_good, ps_err);

    gfx_hline(c, 1, 34, DISPLAY_WIDTH - 2, true);
    char battery_text[24];
    if (bridge && bridge->raw.battery_valid) {
        snprintf(battery_text, sizeof(battery_text), "BAT: %s%u%%%s",
                 bridge->raw.battery_percent_exact ? "" : "EST ", bridge->raw.battery_percent,
                 bridge->raw.battery_power_known && bridge->raw.battery_charging ? " USB" : "");
    } else {
        snprintf(battery_text, sizeof(battery_text), "BAT: UNKNOWN");
    }
    gfx_draw_text(c, 2, 36, battery_text, 1, true);
    gfx_draw_text(c, 2, 45, "OUTPUT: DUALSHOCK 3", 1, true);
    gfx_hline(c, 1, 54, DISPLAY_WIDTH - 2, true);

    const char *footer = dashboard_footer(st);
    if (st->p2_ready) {
        gfx_fill_rect(c, 0, 56, DISPLAY_WIDTH, 8, true);
        gfx_draw_text_centered(c, 57, footer, 1, false);
    } else {
        gfx_draw_text_centered(c, 57, footer, 1, true);
    }
}

/* ---------- connection details ---------- */

void display_render_connections(display_canvas_t *c,
                                const adapter_status_t *st,
                                const bridge_snapshot_t *bridge,
                                uint8_t page)
{
    gfx_clear(c);
    draw_header(c, "CONNECTIONS", page);

    draw_tag(c, 1, 11, "XBOX");
    gfx_draw_text_right(c, DISPLAY_WIDTH - 2, 12,
                        adapter_xbox_state_label(st->xbox_state), 1, true);

    char line[40];
    snprintf(line, sizeof(line), "MAC %s", st->xbox_mac);
    gfx_draw_text(c, 1, 21, line, 1, true);

    snprintf(line, sizeof(line), "RX %lu  ERR %lu",
             (unsigned long)(bridge ? bridge->xbox_reports : 0),
             (unsigned long)(bridge ? bridge->xbox_reports_bad : 0));
    gfx_draw_text(c, 1, 30, line, 1, true);

    gfx_hline(c, 1, 36, DISPLAY_WIDTH - 2, true);

    draw_tag(c, 1, 38, "PS3");
    gfx_draw_text_right(c, DISPLAY_WIDTH - 2, 39,
                        adapter_ps3_state_label(st->ps3_state), 1, true);

    snprintf(line, sizeof(line), "LOC %s", st->local_mac);
    gfx_draw_text(c, 1, 47, line, 1, true);

    snprintf(line, sizeof(line), "REM %s", st->ps3_mac);
    gfx_draw_text(c, 1, 56, line, 1, true);
}

/* ---------- controller input monitor ---------- */

void display_render_inputs(display_canvas_t *c,
                           const adapter_status_t *st,
                           const bridge_snapshot_t *bridge,
                           uint8_t page)
{
    gfx_clear(c);
    draw_header(c, "XBOX INPUT", page);

    if (!bridge || !st->xbox_connected) {
        gfx_draw_text_centered(c, 28, "XBOX DISCONNECTED", 1, true);
        return;
    }

    const xbox_raw_state_t *raw = &bridge->raw;
    uint32_t b = raw->buttons;

    if (!raw->valid) {
        gfx_draw_text_centered(c, 30, "WAITING FOR INPUT", 1, true);
        return;
    }

    /* Row 1: face buttons + bumpers + battery */
    draw_button(c, 1, 12, 12, 10, "A", (b & CTRL_BTN_A) != 0);
    draw_button(c, 14, 12, 12, 10, "B", (b & CTRL_BTN_B) != 0);
    draw_button(c, 27, 12, 12, 10, "X", (b & CTRL_BTN_X) != 0);
    draw_button(c, 40, 12, 12, 10, "Y", (b & CTRL_BTN_Y) != 0);
    draw_button(c, 57, 12, 18, 10, "LB", (b & CTRL_BTN_LB) != 0);
    draw_button(c, 76, 12, 18, 10, "RB", (b & CTRL_BTN_RB) != 0);
    draw_battery(c, 101, 13, raw);

    /* Row 2: View / Menu / Guide / Share */
    draw_button(c, 1, 23, 27, 10, "VIEW", (b & CTRL_BTN_VIEW) != 0);
    draw_button(c, 29, 23, 27, 10, "MENU", (b & CTRL_BTN_MENU) != 0);
    draw_button(c, 57, 23, 33, 10, "GUIDE", (b & CTRL_BTN_GUIDE) != 0);
    draw_button(c, 91, 23, 34, 10, "SHARE", (b & CTRL_BTN_SHARE) != 0);

    /* Bottom labels */
    gfx_draw_text(c, 8, 35, (b & CTRL_BTN_L3) ? "L3" : "L", 1, true);
    gfx_draw_text(c, 30, 35, (b & CTRL_BTN_R3) ? "R3" : "R", 1, true);
    gfx_draw_text(c, 52, 35, "DP", 1, true);
    gfx_draw_text(c, 68, 35, "LT", 1, true);
    gfx_draw_text(c, 68, 48, "RT", 1, true);

    /* Analog sticks + d-pad boxes */
    draw_stick(c, 1, 42, 20, raw->lx, raw->ly, true);
    draw_stick(c, 23, 42, 20, raw->rx, raw->ry, true);
    draw_dpad(c, 45, 42, b);

    /* Triggers: bar uses 10-bit raw value; numeric value is 8-bit mapped. */
    uint32_t lt_map = ((uint32_t)raw->lt_raw * 255u + 511u) / 1023u;
    uint32_t rt_map = ((uint32_t)raw->rt_raw * 255u + 511u) / 1023u;
    draw_bar(c, 82, 36, 24, 7, raw->lt_raw, 1023);
    draw_bar(c, 82, 49, 24, 7, raw->rt_raw, 1023);
    char val[8];
    snprintf(val, sizeof(val), "%3lu", (unsigned long)lt_map);
    gfx_draw_text(c, 110, 35, val, 1, true);
    snprintf(val, sizeof(val), "%3lu", (unsigned long)rt_map);
    gfx_draw_text(c, 110, 48, val, 1, true);
}

/* ---------- system information ---------- */

void display_render_system(display_canvas_t *c,
                           const adapter_status_t *st,
                           const bridge_snapshot_t *bridge,
                           uint8_t page)
{
    gfx_clear(c);
    draw_header(c, "SYSTEM", page);

    esp_chip_info_t chip;
    esp_chip_info(&chip);
    const char *model = "ESP32";
    switch (chip.model) {
    case CHIP_ESP32: model = "ESP32"; break;
    default: model = "ESP32"; break;
    }
    unsigned rev_major = (unsigned)(chip.revision / 100);
    unsigned rev_minor = (unsigned)(chip.revision % 100);

    uint64_t uptime_s = (uint64_t)(esp_timer_get_time() / 1000000LL);
    unsigned up_h = (unsigned)(uptime_s / 3600ULL) % 100u;
    unsigned up_m = (unsigned)((uptime_s / 60ULL) % 60ULL);
    unsigned up_s = (unsigned)(uptime_s % 60ULL);

    char left[32], right[32];

    /* Row 1: firmware + chip */
    gfx_draw_text(c, 2, 13, "FW " BRIDGE_FW_VERSION, 1, true);
    snprintf(right, sizeof(right), "%s v%u.%u", model, rev_major, rev_minor);
    gfx_draw_text_right(c, DISPLAY_WIDTH - 2, 13, right, 1, true);

    /* Row 2: CPU + heap */
#ifdef CONFIG_ESP_DEFAULT_CPU_FREQ_MHZ
    snprintf(left, sizeof(left), "CPU %dMHZ", CONFIG_ESP_DEFAULT_CPU_FREQ_MHZ);
#else
    snprintf(left, sizeof(left), "CPU 160MHZ");
#endif
    gfx_draw_text(c, 2, 22, left, 1, true);
    snprintf(right, sizeof(right), "HEAP %luk",
             (unsigned long)(esp_get_free_heap_size() / 1024));
    gfx_draw_text_right(c, DISPLAY_WIDTH - 2, 22, right, 1, true);

    /* Row 3: Bluetooth + uptime */
    snprintf(left, sizeof(left), "BT %s", adapter_bt_state_label(st->bt_state));
    gfx_draw_text(c, 2, 31, left, 1, true);
    snprintf(right, sizeof(right), "UP %02u:%02u:%02u", up_h, up_m, up_s);
    gfx_draw_text_right(c, DISPLAY_WIDTH - 2, 31, right, 1, true);

    /* Timing refresh is driven by the existing 80 ms display task, never RX. */
    snprintf(left, sizeof(left), "IN %lu OUT %lu ms",
             (unsigned long)(latency_avg(&bridge->latency, LAT_RX_INTERVAL) / 1000),
             (unsigned long)(latency_avg(&bridge->latency, LAT_TX_INTERVAL) / 1000));
    gfx_draw_text(c, 2, 40, left, 1, true);
    snprintf(left, sizeof(left), "PROC %lu us",
             (unsigned long)latency_avg(&bridge->latency, LAT_RX_SUBMIT));
    gfx_draw_text(c, 2, 49, left, 1, true);
    snprintf(left, sizeof(left), "DROP %lu", (unsigned long)bridge->latency.dropped);
    gfx_draw_text(c, 2, 57, left, 1, true);
}

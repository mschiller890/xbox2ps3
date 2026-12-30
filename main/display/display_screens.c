#include "display_screens.h"

#include <stdio.h>
#include <string.h>

#include "config.h"
#include "ps3_port.h"
#include "temperature.h"
#include "sdkconfig.h"

#include "esp_chip_info.h"
#include "esp_system.h"
#include "esp_timer.h"

/* ---------- layout constants ---------- */

#define HEADER_H        10
#define LEFT_X          3
#define RIGHT_X         (DISPLAY_WIDTH - 3)   /* right-aligned text ends at x=124 */
#define FOOTER_Y        53
#define FOOTER_H        11

/* ---------- shared drawing helpers ---------- */

static void draw_header_bar(display_canvas_t *c, const char *title)
{
    gfx_fill_rect(c, 0, 0, DISPLAY_WIDTH, HEADER_H, true);
    gfx_draw_text(c, LEFT_X, 2, title, 1, false);
}

static void draw_header(display_canvas_t *c, const char *title, uint8_t page)
{
    draw_header_bar(c, title);
    char idx[8];
    snprintf(idx, sizeof(idx), "%u/%u",
             (unsigned)(page + 1u), (unsigned)DISPLAY_SCREEN_COUNT);
    gfx_draw_text_right(c, RIGHT_X, 2, idx, 1, false);
}

static void draw_badge(display_canvas_t *c, int x, int y, bool good, bool error)
{
    if (good) {
        gfx_fill_rect(c, x, y, 7, 7, true);
        gfx_line(c, x + 1, y + 4, x + 3, y + 6, false);
        gfx_line(c, x + 3, y + 6, x + 6, y + 2, false);
    } else if (error) {
        gfx_fill_rect(c, x, y, 7, 7, true);
        gfx_line(c, x + 1, y + 1, x + 5, y + 5, false);
        gfx_line(c, x + 5, y + 1, x + 1, y + 5, false);
    } else {
        gfx_rect(c, x, y, 7, 7, true);
        gfx_fill_rect(c, x + 3, y + 3, 1, 1, true);
    }
}

static void draw_state_row(display_canvas_t *c, int y, const char *label,
                           const char *state, bool good, bool error)
{
    draw_badge(c, LEFT_X, y, good, error);
    gfx_draw_text(c, LEFT_X + 11, y, label, 1, true);
    gfx_draw_text_right(c, RIGHT_X, y, state, 1, true);
}

static void draw_field_pair(display_canvas_t *c, int y,
                            const char *left, const char *right)
{
    gfx_draw_text(c, LEFT_X, y, left, 1, true);
    gfx_draw_text_right(c, RIGHT_X, y, right, 1, true);
}

static void draw_button(display_canvas_t *c, int x, int y, int w, int h,
                        const char *label, bool active)
{
    int tw = gfx_text_width(label, 1);
    int tx = x + (w - tw) / 2;
    int ty = y + (h - 7) / 2;
    if (active) {
        gfx_fill_rect(c, x, y, w, h, true);
        gfx_draw_text(c, tx, ty, label, 1, false);
    } else {
        gfx_rect(c, x, y, w, h, true);
        gfx_draw_text(c, tx, ty, label, 1, true);
    }
}

/* Text-only pill: plain label when idle, inverted highlight when pressed.
 * Keeps the secondary-button row uncluttered. */
static void draw_pill(display_canvas_t *c, int x, int y,
                      const char *label, bool active)
{
    int tw = gfx_text_width(label, 1);
    if (active) {
        gfx_fill_rect(c, x - 2, y - 1, tw + 4, 9, true);
        gfx_draw_text(c, x, y, label, 1, false);
    } else {
        gfx_draw_text(c, x, y, label, 1, true);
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
    gfx_hline(c, cx - 2, cy, 5, true);
    gfx_vline(c, cx, cy - 2, 5, true);
    if (!valid) return;
    int span = size - 5;
    int px = x + 2 + (int)(((uint32_t)lx * (uint32_t)span) / 65535u);
    int py = y + 2 + (int)(((uint32_t)ly * (uint32_t)span) / 65535u);
    if (px < x + 2) px = x + 2;
    if (px > x + size - 3) px = x + size - 3;
    if (py < y + 2) py = y + 2;
    if (py > y + size - 3) py = y + size - 3;
    gfx_fill_rect(c, px - 1, py - 1, 3, 3, true);
}

static void draw_dpad(display_canvas_t *c, int x, int y, int size, uint32_t buttons)
{
    gfx_rect(c, x, y, size, size, true);
    const int arm = 6;
    const int mid = (size - arm) / 2;
    const int far = size - 2 - arm;
    const struct { int rx, ry, rw, rh; uint32_t bit; } arms[4] = {
        { x + mid, y + 2,    arm, arm, CTRL_BTN_DPAD_UP },
        { x + far, y + mid,  arm, arm, CTRL_BTN_DPAD_RIGHT },
        { x + mid, y + far,  arm, arm, CTRL_BTN_DPAD_DOWN },
        { x + 2,   y + mid,  arm, arm, CTRL_BTN_DPAD_LEFT },
    };
    for (int i = 0; i < 4; i++) {
        bool on = (buttons & arms[i].bit) != 0;
        if (on) {
            gfx_fill_rect(c, arms[i].rx, arms[i].ry, arms[i].rw, arms[i].rh, true);
        } else {
            gfx_rect(c, arms[i].rx, arms[i].ry, arms[i].rw, arms[i].rh, true);
        }
    }
    gfx_fill_rect(c, x + mid, y + mid, arm, arm, true);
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

static void format_count(uint32_t value, char *out, size_t cap)
{
    if (!out || cap == 0) return;
    /* Keep counters to at most 5 characters so both RX and ERR always fit. */
    if (value < 100000u) {
        snprintf(out, cap, "%lu", (unsigned long)value);
    } else if (value < 10000000u) {
        snprintf(out, cap, "%luK", (unsigned long)(value / 1000u));
    } else {
        snprintf(out, cap, "%luM", (unsigned long)(value / 1000000u));
    }
}

static void format_proc_us(uint32_t us, char *out, size_t cap)
{
    if (!out || cap == 0) return;
    if (us < 1000u) {
        snprintf(out, cap, "%luus", (unsigned long)us);
    } else if (us < 10000u) {
        snprintf(out, cap, "%lu.%lums", (unsigned long)(us / 1000u),
                 (unsigned long)((us % 1000u) / 100u));
    } else {
        snprintf(out, cap, "%lums", (unsigned long)((us + 500u) / 1000u));
    }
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
        out->title = "XBOX AUTH";
        out->line1 = "AUTHENTICATING";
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
        out->title = "CONNECTED";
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
        /* Title is filled with the live assigned port at render time:
         * "P3 READY!" when known, "PS3 READY!" before the LED report. */
        out->title = "PS3 READY!";
        out->port_title = true;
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

/* ---------- notification rendering ---------- */

typedef struct {
    char line[2][24];
    uint8_t count;
    uint8_t scale;
} title_layout_t;

static void layout_title(const char *title, title_layout_t *out)
{
    memset(out, 0, sizeof(*out));
    if (!title) title = "";
    const int max_w = DISPLAY_WIDTH - 10; /* 5 px margin each side */

    if (gfx_text_width(title, 2) <= max_w) {
        out->scale = 2;
        out->count = 1;
        snprintf(out->line[0], sizeof(out->line[0]), "%s", title);
        return;
    }

    const char *space = strrchr(title, ' ');
    if (space && space != title && space[1] != '\0') {
        char first[24], second[24];
        size_t n1 = (size_t)(space - title);
        if (n1 >= sizeof(first)) n1 = sizeof(first) - 1;
        memcpy(first, title, n1);
        first[n1] = '\0';
        snprintf(second, sizeof(second), "%s", space + 1);
        if (gfx_text_width(first, 2) <= max_w &&
            gfx_text_width(second, 2) <= max_w) {
            out->scale = 2;
            out->count = 2;
            snprintf(out->line[0], sizeof(out->line[0]), "%s", first);
            snprintf(out->line[1], sizeof(out->line[1]), "%s", second);
            return;
        }
    }

    /* Fallback: a single long word is drawn at scale 1 (or safely clipped
     * to the screen width) instead of overflowing off both edges. */
    out->scale = 1;
    out->count = 1;
    snprintf(out->line[0], sizeof(out->line[0]), "%.20s", title);
}

static void draw_title_layout(display_canvas_t *c, const title_layout_t *lay,
                              int top_y)
{
    int y = top_y;
    for (int i = 0; i < lay->count; i++) {
        gfx_draw_text_centered(c, y, lay->line[i], lay->scale, true);
        y += (lay->scale == 2) ? 16 : 9;
    }
}

static void draw_notification_icon(display_canvas_t *c,
                                   display_notify_icon_t icon,
                                   int cx, int cy)
{
    if (icon == NOTIFY_ICON_CHECK) {
        gfx_icon_check(c, cx, cy, true);
    } else if (icon == NOTIFY_ICON_WARNING) {
        gfx_icon_warning(c, cx, cy, true);
    } else if (icon == NOTIFY_ICON_CONTROLLER) {
        gfx_icon_controller(c, cx, cy, true);
    }
}

void display_render_notification(display_canvas_t *c,
                                 const display_notification_spec_t *spec,
                                 uint32_t elapsed_ms)
{
    if (!c || !spec) return;
    gfx_clear(c);

    char title_buf[24];
    const char *title = spec->title ? spec->title : "";
    if (spec->port_title) {
        snprintf(title_buf, sizeof(title_buf), "%s READY!",
                 ps3_port_label(spec->port));
        title = title_buf;
    }

    title_layout_t lay;
    layout_title(title, &lay);

    const char *line1 = (spec->line1 && spec->line1[0]) ? spec->line1 : NULL;
    const char *line2 = (spec->line2 && spec->line2[0]) ? spec->line2 : NULL;
    bool has_icon = spec->icon != NOTIFY_ICON_NONE;

    if (line2) {
        if (lay.count == 2) {
            draw_title_layout(c, &lay, 3);
            if (line1) gfx_draw_text_centered(c, 38, line1, 1, true);
            gfx_draw_text_centered(c, 49, line2, 1, true);
        } else if (lay.scale == 2) {
            draw_title_layout(c, &lay, 8);
            if (line1) gfx_draw_text_centered(c, 32, line1, 1, true);
            gfx_draw_text_centered(c, 44, line2, 1, true);
        } else {
            draw_title_layout(c, &lay, 8);
            if (line1) gfx_draw_text_centered(c, 26, line1, 1, true);
            gfx_draw_text_centered(c, 38, line2, 1, true);
        }
        return;
    }

    if (lay.count == 2) {
        draw_title_layout(c, &lay, 2);
        if (has_icon) draw_notification_icon(c, spec->icon, 64, 42);
        else if (spec->dots_anim) gfx_anim_dots(c, 64, 42, elapsed_ms / 120u, true);
        if (line1) gfx_draw_text_centered(c, 55, line1, 1, true);
    } else if (lay.scale == 2) {
        draw_title_layout(c, &lay, 9);
        if (has_icon) draw_notification_icon(c, spec->icon, 64, 37);
        else if (spec->dots_anim) gfx_anim_dots(c, 64, 37, elapsed_ms / 120u, true);
        if (line1) gfx_draw_text_centered(c, 53, line1, 1, true);
    } else {
        draw_title_layout(c, &lay, 10);
        if (has_icon) draw_notification_icon(c, spec->icon, 64, 34);
        else if (spec->dots_anim) gfx_anim_dots(c, 64, 34, elapsed_ms / 120u, true);
        if (line1) gfx_draw_text_centered(c, 52, line1, 1, true);
    }
}

/* ---------- startup ---------- */

void display_render_startup_splash(display_canvas_t *c, uint32_t elapsed_ms)
{
    gfx_clear(c);
    gfx_rect(c, 2, 2, DISPLAY_WIDTH - 4, DISPLAY_HEIGHT - 4, true);

    gfx_draw_text_centered(c, 13, "XBOX2PS3", 2, true);
    gfx_hline(c, 46, 31, 36, true);
    gfx_draw_text_centered(c, 36, "INITIALIZING", 1, true);
    gfx_draw_text_centered(c, 45, "v" BRIDGE_FW_VERSION, 1, true);

    /* Smooth ping-pong activity bar inside a framed track. */
    gfx_rect(c, 14, 54, 100, 5, true);
    const int inner_w = 98;
    const int seg_w = 22;
    uint32_t phase = elapsed_ms % 1600u;
    int t = (int)(phase < 800u ? phase : 1600u - phase);
    int pos = t * (inner_w - seg_w) / 800;
    gfx_fill_rect(c, 15 + pos, 55, seg_w, 3, true);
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

static void draw_init_badge(display_canvas_t *c, int x, int y,
                            adapter_init_state_t state, uint32_t phase)
{
    if (state == ADAPTER_INIT_OK) {
        gfx_fill_rect(c, x, y, 7, 7, true);
        gfx_line(c, x + 1, y + 4, x + 3, y + 6, false);
        gfx_line(c, x + 3, y + 6, x + 6, y + 2, false);
    } else if (state == ADAPTER_INIT_FAILED) {
        gfx_fill_rect(c, x, y, 7, 7, true);
        gfx_line(c, x + 1, y + 1, x + 5, y + 5, false);
        gfx_line(c, x + 5, y + 1, x + 1, y + 5, false);
    } else {
        gfx_rect(c, x, y, 7, 7, true);
        if ((phase & 1u) == 0u) {
            gfx_fill_rect(c, x + 2, y + 2, 3, 3, true);
        }
    }
}

void display_render_startup_progress(display_canvas_t *c,
                                     const adapter_status_t *st,
                                     uint32_t elapsed_ms)
{
    gfx_clear(c);
    draw_header_bar(c, "INITIALIZATION");
    gfx_draw_text_right(c, RIGHT_X, 2, "V" BRIDGE_FW_VERSION, 1, false);

    startup_item_t items[4] = {
        { "OLED",       oled_init_state(st->oled_state) },
        { "BLUETOOTH",  st->init_bt },
        { "XBOX HOST",  st->init_xbox_host },
        { "PS3 DEVICE", st->init_ps3_device },
    };

    uint32_t phase = elapsed_ms / 250u;
    for (int i = 0; i < 4; i++) {
        int y = 13 + i * 10;
        draw_init_badge(c, 5, y, items[i].state, phase + (uint32_t)i);
        gfx_draw_text(c, 18, y, items[i].label, 1, true);
    }

    gfx_hline(c, 12, 51, DISPLAY_WIDTH - 24, true);
    const char *footer = "PLEASE WAIT";
    if (st->startup_finished) {
        footer = startup_item_ok(st) ? "COMPLETE" : "INIT FAILED";
    }
    gfx_draw_text_centered(c, 54, footer, 1, true);
}

void display_render_startup_result(display_canvas_t *c, bool ok,
                                   uint32_t elapsed_ms)
{
    gfx_clear(c);
    (void)elapsed_ms;
    if (ok) {
        gfx_draw_text_centered(c, 9, "ADAPTER", 2, true);
        gfx_draw_text_centered(c, 25, "READY", 2, true);
        gfx_icon_check(c, 64, 52, true);
    } else {
        gfx_draw_text_centered(c, 6, "INIT", 2, true);
        gfx_draw_text_centered(c, 21, "FAILED", 2, true);
        gfx_icon_warning(c, 64, 45, true);
        gfx_draw_text_centered(c, 56, "CHECK SERIAL LOG", 1, true);
    }
}

/* ---------- main dashboard ---------- */

static void dashboard_footer(const adapter_status_t *st, char *out, size_t cap)
{
    if (st->p2_ready) {
        if (ps3_port_is_valid(st->ps3_port)) {
            snprintf(out, cap, "%s READY", ps3_port_label(st->ps3_port));
        } else {
            snprintf(out, cap, "PS3 READY");
        }
        return;
    }
    if (st->bt_state == ADAPTER_BT_STATE_ERROR ||
        st->bt_state == ADAPTER_BT_STATE_DISABLED ||
        st->xbox_state == ADAPTER_XBOX_STATE_FAILED ||
        st->ps3_state == ADAPTER_PS3_STATE_FAILED) {
        snprintf(out, cap, "LINK ERROR");
        return;
    }
    if (st->xbox_connected && st->ps3_connected && !st->ds3_enabled) {
        snprintf(out, cap, "CONNECTED");
        return;
    }
    if (st->xbox_connected && !st->ps3_connected) {
        snprintf(out, cap, "WAITING FOR PS3");
        return;
    }
    if (!st->xbox_connected && st->ps3_connected) {
        snprintf(out, cap, "WAITING FOR XBOX");
        return;
    }
    if (st->xbox_state == ADAPTER_XBOX_STATE_DISCOVERING) {
        snprintf(out, cap, "SEARCHING XBOX");
        return;
    }
    snprintf(out, cap, "NOT READY");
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

    char ps3_state[24];
    adapter_ps3_state_text(st->ps3_state, st->ps3_port,
                           ps3_state, sizeof(ps3_state));
    bool ps_good = st->ps3_state == ADAPTER_PS3_STATE_P2_READY;
    bool ps_err = st->ps3_state == ADAPTER_PS3_STATE_FAILED;
    draw_state_row(c, 21, "PS3", ps3_state, ps_good, ps_err);

    gfx_hline(c, 2, 30, DISPLAY_WIDTH - 4, true);

    draw_battery(c, LEFT_X, 33, bridge ? &bridge->raw : NULL);
    char battery_text[24];
    if (bridge && bridge->raw.battery_valid) {
        snprintf(battery_text, sizeof(battery_text), "BAT %s%u%%%s",
                 bridge->raw.battery_percent_exact ? "" : "EST ",
                 bridge->raw.battery_percent,
                 bridge->raw.battery_power_known && bridge->raw.battery_charging
                     ? " USB" : "");
    } else {
        snprintf(battery_text, sizeof(battery_text), "BAT UNKNOWN");
    }
    gfx_draw_text(c, LEFT_X + 25, 34, battery_text, 1, true);

    gfx_draw_text(c, LEFT_X, 45, "OUTPUT: DUALSHOCK 3", 1, true);

    char footer[24];
    dashboard_footer(st, footer, sizeof(footer));
    gfx_fill_rect(c, 0, FOOTER_Y, DISPLAY_WIDTH, FOOTER_H, true);
    gfx_draw_text_centered(c, FOOTER_Y + 2, footer, 1, false);
}

/* ---------- connection details ---------- */

void display_render_connections(display_canvas_t *c,
                                const adapter_status_t *st,
                                const bridge_snapshot_t *bridge,
                                uint8_t page)
{
    gfx_clear(c);
    draw_header(c, "CONNECTIONS", page);

    bool xb_good = st->xbox_state == ADAPTER_XBOX_STATE_CONNECTED;
    bool xb_err = st->xbox_state == ADAPTER_XBOX_STATE_FAILED ||
                  st->xbox_state == ADAPTER_XBOX_STATE_BLUETOOTH_DISABLED;
    draw_state_row(c, 12, "XBOX", adapter_xbox_state_label(st->xbox_state),
                   xb_good, xb_err);

    gfx_draw_text(c, LEFT_X, 21, "MAC", 1, true);
    gfx_draw_text_right(c, RIGHT_X, 21, st->xbox_mac, 1, true);

    char rx[16], err[16], counters[40];
    format_count(bridge ? bridge->xbox_reports : 0, rx, sizeof(rx));
    format_count(bridge ? bridge->xbox_reports_bad : 0, err, sizeof(err));
    snprintf(counters, sizeof(counters), "RX %s  ERR %s", rx, err);
    gfx_draw_text(c, LEFT_X, 30, counters, 1, true);

    gfx_hline(c, 4, 38, DISPLAY_WIDTH - 8, true);

    char ps3_state[24];
    adapter_ps3_state_text(st->ps3_state, st->ps3_port,
                           ps3_state, sizeof(ps3_state));
    bool ps_good = st->ps3_state == ADAPTER_PS3_STATE_P2_READY;
    bool ps_err = st->ps3_state == ADAPTER_PS3_STATE_FAILED;
    draw_state_row(c, 40, "PS3", ps3_state, ps_good, ps_err);

    gfx_draw_text(c, LEFT_X, 48, "LOC", 1, true);
    gfx_draw_text_right(c, RIGHT_X, 48, st->local_mac, 1, true);
    gfx_draw_text(c, LEFT_X, 56, "REM", 1, true);
    gfx_draw_text_right(c, RIGHT_X, 56, st->ps3_mac, 1, true);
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
        gfx_draw_text_centered(c, 24, "XBOX DISCONNECTED", 1, true);
        gfx_draw_text_centered(c, 38, "WAITING TO RECONNECT", 1, true);
        return;
    }

    const xbox_raw_state_t *raw = &bridge->raw;
    uint32_t b = raw->buttons;

    if (!raw->valid) {
        gfx_draw_text_centered(c, 24, "XBOX CONNECTED", 1, true);
        gfx_draw_text_centered(c, 38, "WAITING FOR INPUT", 1, true);
        return;
    }

    /* Row 1: face buttons, bumpers, battery */
    draw_button(c, 3, 11, 11, 9, "A", (b & CTRL_BTN_A) != 0);
    draw_button(c, 15, 11, 11, 9, "B", (b & CTRL_BTN_B) != 0);
    draw_button(c, 27, 11, 11, 9, "X", (b & CTRL_BTN_X) != 0);
    draw_button(c, 39, 11, 11, 9, "Y", (b & CTRL_BTN_Y) != 0);
    draw_button(c, 55, 11, 15, 9, "LB", (b & CTRL_BTN_LB) != 0);
    draw_button(c, 71, 11, 15, 9, "RB", (b & CTRL_BTN_RB) != 0);
    draw_battery(c, 103, 11, raw);

    /* Row 2: View / Menu / Guide / Share as clean highlight pills */
    draw_pill(c, 4, 22, "VIEW", (b & CTRL_BTN_VIEW) != 0);
    draw_pill(c, 33, 22, "MENU", (b & CTRL_BTN_MENU) != 0);
    draw_pill(c, 62, 22, "GUIDE", (b & CTRL_BTN_GUIDE) != 0);
    draw_pill(c, 96, 22, "SHARE", (b & CTRL_BTN_SHARE) != 0);

    /* Bottom left: analog sticks with L3/R3 state above */
    draw_pill(c, 8, 32, "L3", (b & CTRL_BTN_L3) != 0);
    draw_pill(c, 32, 32, "R3", (b & CTRL_BTN_R3) != 0);
    draw_stick(c, 3, 41, 22, raw->lx, raw->ly, true);
    draw_stick(c, 27, 41, 22, raw->rx, raw->ry, true);

    /* Bottom middle: D-pad */
    draw_dpad(c, 52, 41, 22, b);

    /* Bottom right: triggers with numeric 8-bit values */
    uint32_t lt_map = ((uint32_t)raw->lt_raw * 255u + 511u) / 1023u;
    uint32_t rt_map = ((uint32_t)raw->rt_raw * 255u + 511u) / 1023u;
    char val[8];

    gfx_draw_text(c, 77, 33, "LT", 1, true);
    snprintf(val, sizeof(val), "%3lu", (unsigned long)lt_map);
    gfx_draw_text_right(c, RIGHT_X, 33, val, 1, true);
    draw_bar(c, 77, 41, 48, 6, raw->lt_raw, 1023);

    gfx_draw_text(c, 77, 49, "RT", 1, true);
    snprintf(val, sizeof(val), "%3lu", (unsigned long)rt_map);
    gfx_draw_text_right(c, RIGHT_X, 49, val, 1, true);
    draw_bar(c, 77, 57, 48, 6, raw->rt_raw, 1023);
}

/* ---------- system information ---------- */

static const char *oled_state_text(const adapter_status_t *st, char *buf, size_t cap)
{
    switch (st->oled_state) {
    case ADAPTER_PERIPH_OK:
        snprintf(buf, cap, "OLED OK %02X",
                 (unsigned)(CONFIG_BRIDGE_OLED_I2C_ADDR & 0xFF));
        return buf;
    case ADAPTER_PERIPH_ERROR:
        return "OLED ERR";
    case ADAPTER_PERIPH_DISABLED:
        return "OLED OFF";
    case ADAPTER_PERIPH_INITIALIZING:
    default:
        return "OLED INIT";
    }
}

void display_render_system(display_canvas_t *c,
                           const adapter_status_t *st,
                           const bridge_snapshot_t *bridge,
                           uint8_t page)
{
    gfx_clear(c);
    draw_header(c, "SYSTEM", page);

    esp_chip_info_t chip;
    memset(&chip, 0, sizeof(chip));
    esp_chip_info(&chip);
    const char *model = "ESP32";
    unsigned rev_major = (unsigned)(chip.revision / 100);
    unsigned rev_minor = (unsigned)(chip.revision % 100);

    uint64_t uptime_s = (uint64_t)(esp_timer_get_time() / 1000000LL);
    unsigned up_h = (unsigned)(uptime_s / 3600ULL) % 100u;
    unsigned up_m = (unsigned)((uptime_s / 60ULL) % 60ULL);
    unsigned up_s = (unsigned)(uptime_s % 60ULL);

    char left[32], right[32];

    /* Row 1: firmware + chip */
    snprintf(left, sizeof(left), "FW " BRIDGE_FW_VERSION);
    snprintf(right, sizeof(right), "%s V%u.%u", model, rev_major, rev_minor);
    draw_field_pair(c, 11, left, right);

    /* Row 2: CPU + heap */
#ifdef CONFIG_ESP_DEFAULT_CPU_FREQ_MHZ
    snprintf(left, sizeof(left), "CPU %dMHZ", CONFIG_ESP_DEFAULT_CPU_FREQ_MHZ);
#else
    snprintf(left, sizeof(left), "CPU 160MHZ");
#endif
    snprintf(right, sizeof(right), "HEAP %luK",
             (unsigned long)(esp_get_free_heap_size() / 1024));
    draw_field_pair(c, 20, left, right);

    /* Row 3: Bluetooth + uptime */
    snprintf(left, sizeof(left), "BT %s", adapter_bt_state_label(st->bt_state));
    snprintf(right, sizeof(right), "UP %02u:%02u:%02u", up_h, up_m, up_s);
    draw_field_pair(c, 29, left, right);

    /* Row 4: OLED + rotation */
    char oled[20];
    if (st->auto_rotate) {
#ifdef CONFIG_BRIDGE_SCREEN_ROTATE_MS
        unsigned rot_s = (unsigned)((CONFIG_BRIDGE_SCREEN_ROTATE_MS + 500) / 1000);
#else
        unsigned rot_s = 8;
#endif
        if (rot_s < 1) rot_s = 1;
        if (rot_s > 99) rot_s = 99;
        snprintf(right, sizeof(right), "ROT %uS", rot_s);
    } else {
        snprintf(right, sizeof(right), "ROT OFF");
    }
    draw_field_pair(c, 38, oled_state_text(st, oled, sizeof(oled)), right);

    /* Row 5: I/O interval + RX-to-submit processing time */
    uint32_t in_ms = bridge ? latency_avg(&bridge->latency, LAT_RX_INTERVAL) / 1000u : 0;
    uint32_t out_ms = bridge ? latency_avg(&bridge->latency, LAT_TX_INTERVAL) / 1000u : 0;
    uint32_t proc_us = bridge ? latency_avg(&bridge->latency, LAT_RX_SUBMIT) : 0;
    char proc[16];
    snprintf(left, sizeof(left), "I/O %lu/%lu",
             (unsigned long)in_ms, (unsigned long)out_ms);
    format_proc_us(proc_us, proc, sizeof(proc));
    snprintf(right, sizeof(right), "PROC %s", proc);
    /* Keep at least one character cell between the two fields. */
    if (gfx_text_width(left, 1) + gfx_text_width(right, 1) + 6 >
        RIGHT_X - LEFT_X) {
        snprintf(right, sizeof(right), "%s", proc);
    }
    draw_field_pair(c, 47, left, right);

    /* Row 6: chip temperature */
    float temp_c;
    if (bridge_temperature_read_c(&temp_c)) {
        int temp_c_i = (int)(temp_c >= 0.0f ? temp_c + 0.5f : temp_c - 0.5f);
        snprintf(left, sizeof(left), "TEMP %dC", temp_c_i);
    } else {
        snprintf(left, sizeof(left), "TEMP --");
    }
    draw_field_pair(c, 56, left, "");
}

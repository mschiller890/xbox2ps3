/*
 * Host-side tests for PS3 player-port decoding, adapter status port plumbing
 * and the OLED screen/notification renderers.
 */
#include <stdbool.h>
#include <stdint.h>
#include <stdio.h>
#include <string.h>

#include "adapter_events.h"
#include "adapter_status.h"
#include "controller_state.h"
#include "display_gfx.h"
#include "display_screens.h"
#include "host_stubs.h"
#include "ps3_port.h"
#include "sdkconfig.h"

static int g_checks;
static int g_fails;

#define CHECK(cond) do { \
    g_checks++; \
    if (!(cond)) { \
        g_fails++; \
        printf("FAIL %s:%d: %s\n", __FILE__, __LINE__, #cond); \
    } \
} while (0)

#define CHECK_EQ(a, b) do { \
    long long _a = (long long)(a), _b = (long long)(b); \
    g_checks++; \
    if (_a != _b) { \
        g_fails++; \
        printf("FAIL %s:%d: %s == %s (%lld != %lld)\n", __FILE__, __LINE__, #a, #b, _a, _b); \
    } \
} while (0)

static int canvas_pixels(const display_canvas_t *c)
{
    int n = 0;
    for (int y = 0; y < DISPLAY_HEIGHT; y++) {
        for (int x = 0; x < DISPLAY_WIDTH; x++) {
            if (gfx_get_pixel(c, x, y)) n++;
        }
    }
    return n;
}

static bool canvas_equal(const display_canvas_t *a, const display_canvas_t *b)
{
    return memcmp(a->fb, b->fb, sizeof(a->fb)) == 0;
}

static int region_diff(const display_canvas_t *a, const display_canvas_t *b,
                       int y0, int y1)
{
    int n = 0;
    for (int y = y0; y <= y1; y++) {
        for (int x = 0; x < DISPLAY_WIDTH; x++) {
            if (gfx_get_pixel(a, x, y) != gfx_get_pixel(b, x, y)) n++;
        }
    }
    return n;
}

static int region_edge_pixels(const display_canvas_t *c, int y0, int y1,
                              int x0, int x1)
{
    int n = 0;
    for (int y = y0; y <= y1; y++) {
        for (int x = x0; x <= x1; x++) {
            if (gfx_get_pixel(c, x, y)) n++;
        }
    }
    return n;
}

static int edge_pixels(const display_canvas_t *c, int x0, int x1)
{
    return region_edge_pixels(c, 0, DISPLAY_HEIGHT - 1, x0, x1);
}

/* ---------- port decoder ---------- */

static void check_port_mask(uint8_t mask, uint8_t expected)
{
    CHECK_EQ(ps3_port_from_led_mask(mask), expected);
    uint8_t payload[48] = {0};
    payload[PS3_OUTPUT_LED_OFFSET] = mask;
    CHECK_EQ(ps3_port_from_output_report(PS3_OUTPUT_LED_REPORT_ID, payload,
                                         sizeof(payload)), expected);
}

static void test_port_decoder(void)
{
    check_port_mask(0x02, 1);
    check_port_mask(0x04, 2);
    check_port_mask(0x08, 3);
    check_port_mask(0x10, 4);
    check_port_mask(0x12, 5);
    check_port_mask(0x14, 6);
    check_port_mask(0x18, 7);

    /* Control/off bits 0 and 5 are ignored. */
    check_port_mask(0x01 | 0x02 | 0x20, 1);
    check_port_mask(0x20 | 0x04, 2);

    /* Unassigned, off and non-player combinations are unknown. */
    check_port_mask(0x00, 0);
    check_port_mask(0x01, 0);
    check_port_mask(0x20, 0);
    check_port_mask(0x06, 0);
    check_port_mask(0x0A, 0);
    check_port_mask(0x0C, 0);
    check_port_mask(0x1A, 0);
    check_port_mask(0x1C, 0);
    check_port_mask(0x1E, 0);
    check_port_mask(0xFF, 0);

    uint8_t payload[48] = {0};
    payload[PS3_OUTPUT_LED_OFFSET] = 0x08;
    CHECK_EQ(ps3_port_from_output_report(1, payload, 10), 3);
    CHECK_EQ(ps3_port_from_output_report(1, payload, 9), 0);
    CHECK_EQ(ps3_port_from_output_report(2, payload, 48), 0);
    CHECK_EQ(ps3_port_from_output_report(1, NULL, 48), 0);

    for (uint8_t p = 1; p <= 7; p++) {
        char expected[4] = { 'P', (char)('0' + p), '\0' };
        CHECK(ps3_port_is_valid(p));
        CHECK(strcmp(ps3_port_label(p), expected) == 0);
    }
    CHECK(!ps3_port_is_valid(0));
    CHECK(!ps3_port_is_valid(8));
    CHECK(strcmp(ps3_port_label(0), "PS3") == 0);
    CHECK(strcmp(ps3_port_label(9), "PS3") == 0);
}

/* ---------- adapter status ---------- */

static void test_adapter_status_port(void)
{
    host_stubs_reset();
    adapter_status_init();
    adapter_status_t st;

    adapter_status_get(&st);
    CHECK_EQ(st.ps3_port, 0);
    CHECK(strcmp(adapter_ps3_state_label(ADAPTER_PS3_STATE_P2_READY), "READY") == 0);
    CHECK(strcmp(adapter_ps3_state_label(ADAPTER_PS3_STATE_DS3_INITIALIZING), "CONNECTED") == 0);

    char text[24];
    adapter_ps3_state_text(ADAPTER_PS3_STATE_P2_READY, 0, text, sizeof(text));
    CHECK(strcmp(text, "READY") == 0);
    adapter_ps3_state_text(ADAPTER_PS3_STATE_P2_READY, 3, text, sizeof(text));
    CHECK(strcmp(text, "P3 READY") == 0);
    adapter_ps3_state_text(ADAPTER_PS3_STATE_P2_READY, 7, text, sizeof(text));
    CHECK(strcmp(text, "P7 READY") == 0);
    adapter_ps3_state_text(ADAPTER_PS3_STATE_P2_READY, 8, text, sizeof(text));
    CHECK(strcmp(text, "READY") == 0);
    adapter_ps3_state_text(ADAPTER_PS3_STATE_DISCONNECTED, 3, text, sizeof(text));
    CHECK(strcmp(text, "DISCONNECTED") == 0);
    adapter_ps3_state_text(ADAPTER_PS3_STATE_P2_READY, 3, text, 3);
    CHECK(strcmp(text, "P3") == 0);
    adapter_ps3_state_text(ADAPTER_PS3_STATE_P2_READY, 3, NULL, 4);
    adapter_ps3_state_text(ADAPTER_PS3_STATE_P2_READY, 3, text, 0);

    adapter_status_on_ps3_link_connected();
    adapter_status_on_ds3_enabled();
    adapter_status_on_p2_ready();
    adapter_status_get(&st);
    CHECK(st.p2_ready);
    CHECK_EQ(st.ps3_state, ADAPTER_PS3_STATE_P2_READY);
    adapter_ps3_state_text(st.ps3_state, st.ps3_port, text, sizeof(text));
    CHECK(strcmp(text, "READY") == 0);

    adapter_status_on_ps3_port(3);
    adapter_status_get(&st);
    CHECK_EQ(st.ps3_port, 3);
    adapter_ps3_state_text(st.ps3_state, st.ps3_port, text, sizeof(text));
    CHECK(strcmp(text, "P3 READY") == 0);

    /* Unknown/invalid masks must not clobber the last valid assignment. */
    adapter_status_on_ps3_port(0);
    adapter_status_on_ps3_port(8);
    adapter_status_on_ps3_port(255);
    adapter_status_get(&st);
    CHECK_EQ(st.ps3_port, 3);

    adapter_status_reset_ps3_port();
    adapter_status_get(&st);
    CHECK_EQ(st.ps3_port, 0);
    CHECK_EQ(st.ps3_state, ADAPTER_PS3_STATE_P2_READY);

    /* PS3 disconnect resets the assignment. */
    adapter_status_on_ps3_port(5);
    adapter_status_on_ps3_disconnected(0);
    adapter_status_get(&st);
    CHECK_EQ(st.ps3_port, 0);
    CHECK_EQ(st.ps3_state, ADAPTER_PS3_STATE_DISCONNECTED);
    CHECK(!st.p2_ready);
    adapter_ps3_state_text(st.ps3_state, st.ps3_port, text, sizeof(text));
    CHECK(strcmp(text, "DISCONNECTED") == 0);

    /* New link can pick up a new port. */
    adapter_status_on_ps3_link_connected();
    adapter_status_on_ds3_enabled();
    adapter_status_on_ps3_port(6);
    adapter_status_on_p2_ready();
    adapter_status_get(&st);
    adapter_ps3_state_text(st.ps3_state, st.ps3_port, text, sizeof(text));
    CHECK(strcmp(text, "P6 READY") == 0);
    adapter_status_on_ps3_failed(42, false);
    adapter_status_get(&st);
    CHECK_EQ(st.ps3_port, 0);
    CHECK_EQ(st.ps3_state, ADAPTER_PS3_STATE_FAILED);

    /* Bluetooth failure also clears the assignment. */
    adapter_status_init();
    adapter_status_on_ps3_link_connected();
    adapter_status_on_ps3_port(4);
    adapter_status_on_bt_failed(7);
    adapter_status_get(&st);
    CHECK_EQ(st.ps3_port, 0);
}

/* ---------- notification mapping and rendering ---------- */

static adapter_event_t make_event(adapter_event_type_t type,
                                  adapter_source_t source)
{
    adapter_event_t ev;
    memset(&ev, 0, sizeof(ev));
    ev.type = type;
    ev.source = source;
    ev.priority = ADAPTER_EVT_PRIO_NORMAL;
    return ev;
}

static void set_plain_title(display_notification_spec_t *spec,
                            const char *title)
{
    spec->title = title;
    spec->port_title = false;
    spec->port = 0;
}

static void test_notification_specs(void)
{
    adapter_event_t ev = make_event(ADAPTER_EVT_P2_READY, ADAPTER_SOURCE_PS3);
    display_notification_spec_t spec;
    memset(&spec, 0xAA, sizeof(spec));
    CHECK(display_screens_notification_spec(&ev, &spec));
    CHECK(strcmp(spec.title, "PS3 READY!") == 0);
    CHECK(spec.port_title);
    CHECK_EQ(spec.port, 0);
    CHECK(strcmp(spec.line1, "CONTROLLER ACTIVE") == 0);
    CHECK(spec.line2 == NULL);
    CHECK_EQ(spec.icon, NOTIFY_ICON_CONTROLLER);
    CHECK_EQ(spec.duration_ms, 2400);
    CHECK_EQ(spec.priority, ADAPTER_EVT_PRIO_NORMAL);

    ev = make_event(ADAPTER_EVT_XBOX_AUTHENTICATING, ADAPTER_SOURCE_XBOX);
    CHECK(display_screens_notification_spec(&ev, &spec));
    CHECK(strcmp(spec.title, "XBOX AUTH") == 0);
    CHECK(strcmp(spec.line1, "AUTHENTICATING") == 0);
    CHECK(gfx_text_width(spec.title, 2) <= DISPLAY_WIDTH - 10);
    CHECK(spec.dots_anim);

    ev = make_event(ADAPTER_EVT_PS3_CONNECTED, ADAPTER_SOURCE_PS3);
    CHECK(display_screens_notification_spec(&ev, &spec));
    CHECK(strcmp(spec.title, "CONNECTED") == 0);
    CHECK(strcmp(spec.line1, "PS3 LINK ESTABLISHED") == 0);

    ev = make_event(ADAPTER_EVT_DS3_ENABLED, ADAPTER_SOURCE_PS3);
    CHECK(display_screens_notification_spec(&ev, &spec));
    CHECK_EQ(spec.duration_ms, 900);
    CHECK_EQ(spec.icon, NOTIFY_ICON_CHECK);

    ev = make_event(ADAPTER_EVT_XBOX_DISCONNECTED, ADAPTER_SOURCE_XBOX);
    CHECK(display_screens_notification_spec(&ev, &spec));
    CHECK(spec.line1 != NULL && spec.line2 != NULL);
    CHECK(!spec.port_title);
    CHECK_EQ(spec.icon, NOTIFY_ICON_NONE);

    ev = make_event(ADAPTER_EVT_PAIRING_FAILED, ADAPTER_SOURCE_PS3);
    CHECK(display_screens_notification_spec(&ev, &spec));
    CHECK(strcmp(spec.line1, "PS3 RETRY") == 0);
    ev = make_event(ADAPTER_EVT_PAIRING_FAILED, ADAPTER_SOURCE_XBOX);
    CHECK(display_screens_notification_spec(&ev, &spec));
    CHECK(strcmp(spec.line1, "RETRYING") == 0);

    const adapter_event_type_t quiet[] = {
        ADAPTER_EVT_ADAPTER_STARTED,
        ADAPTER_EVT_BT_INITIALIZING,
        ADAPTER_EVT_BT_READY,
        ADAPTER_EVT_XBOX_DISCOVERY_STARTED,
        ADAPTER_EVT_PS3_DISCOVERY_STARTED,
        ADAPTER_EVT_DS3_INITIALIZATION_STARTED,
    };
    for (unsigned i = 0; i < sizeof(quiet) / sizeof(quiet[0]); i++) {
        ev = make_event(quiet[i], ADAPTER_SOURCE_BT);
        CHECK(!display_screens_notification_spec(&ev, &spec));
    }
    CHECK(!display_screens_notification_spec(NULL, &spec));
    CHECK(!display_screens_notification_spec(&ev, NULL));

    /* Every mapped event must render within the left/right margins. */
    for (int type = 0; type < ADAPTER_EVENT_TYPE_COUNT; type++) {
        ev = make_event((adapter_event_type_t)type, ADAPTER_SOURCE_XBOX);
        if (!display_screens_notification_spec(&ev, &spec)) continue;
        for (uint8_t port = 0; port <= 7; port++) {
            spec.port = port;
            display_canvas_t c;
            display_render_notification(&c, &spec, 0);
            CHECK(canvas_pixels(&c) > 0);
            CHECK_EQ(edge_pixels(&c, 0, 3), 0);
            CHECK_EQ(edge_pixels(&c, 124, 127), 0);
            display_render_notification(&c, &spec, 400);
            CHECK(canvas_pixels(&c) > 0);
        }
    }
}

static void test_notification_port_title(void)
{
    adapter_event_t ev = make_event(ADAPTER_EVT_P2_READY, ADAPTER_SOURCE_PS3);
    display_notification_spec_t spec;
    CHECK(display_screens_notification_spec(&ev, &spec));

    display_canvas_t a, b;
    display_notification_spec_t plain = spec;

    spec.port = 3;
    display_render_notification(&a, &spec, 0);
    set_plain_title(&plain, "P3 READY!");
    display_render_notification(&b, &plain, 0);
    CHECK(canvas_equal(&a, &b));

    uint8_t port3_canvas[DISPLAY_FB_SIZE];
    memcpy(port3_canvas, a.fb, sizeof(port3_canvas));

    spec.port = 0;
    display_render_notification(&a, &spec, 0);
    set_plain_title(&plain, "PS3 READY!");
    display_render_notification(&b, &plain, 0);
    CHECK(canvas_equal(&a, &b));
    CHECK(memcmp(port3_canvas, a.fb, sizeof(port3_canvas)) != 0);

    spec.port = 7;
    display_render_notification(&a, &spec, 0);
    set_plain_title(&plain, "P7 READY!");
    display_render_notification(&b, &plain, 0);
    CHECK(canvas_equal(&a, &b));

    /* Single long words fall back to scale 1 instead of clipping. */
    display_notification_spec_t longword;
    memset(&longword, 0, sizeof(longword));
    longword.title = "SUPERLONGWORDTHATCANNOTSPLIT";
    longword.line1 = "WAITING FOR INPUT";
    display_render_notification(&a, &longword, 0);
    CHECK(canvas_pixels(&a) > 0);
    CHECK_EQ(edge_pixels(&a, 0, 3), 0);
    CHECK_EQ(edge_pixels(&a, 124, 127), 0);

    /* Two-word titles wrap onto two large lines. */
    display_notification_spec_t twoword;
    memset(&twoword, 0, sizeof(twoword));
    twoword.title = "PAIRING FAILED";
    twoword.line1 = "XBOX RETRY";
    twoword.icon = NOTIFY_ICON_WARNING;
    display_render_notification(&a, &twoword, 0);
    CHECK(canvas_pixels(&a) > 0);
    CHECK_EQ(edge_pixels(&a, 0, 3), 0);
    CHECK_EQ(edge_pixels(&a, 124, 127), 0);
}

/* ---------- screen fixtures ---------- */

static void fixture_status(adapter_status_t *st, uint8_t port)
{
    memset(st, 0, sizeof(*st));
    st->bt_state = ADAPTER_BT_STATE_READY;
    st->init_bt = ADAPTER_INIT_OK;
    st->init_xbox_host = ADAPTER_INIT_OK;
    st->init_ps3_device = ADAPTER_INIT_OK;
    st->oled_state = ADAPTER_PERIPH_OK;
    st->oled_enabled = true;
    st->xbox_state = ADAPTER_XBOX_STATE_CONNECTED;
    st->ps3_state = ADAPTER_PS3_STATE_P2_READY;
    st->xbox_connected = true;
    st->xbox_hid_open = true;
    st->ps3_connected = true;
    st->ds3_enabled = true;
    st->p2_ready = true;
    st->ps3_port = port;
    strcpy(st->local_mac, "AA:BB:CC:DD:EE:FF");
    strcpy(st->xbox_mac, "11:22:33:44:55:66");
    strcpy(st->ps3_mac, "C0:CD:D6:8D:8F:4E");
    st->boot_ms = 1000;
    st->startup_finished = true;
    st->startup_ok = true;
    st->auto_rotate = true;
}

static void fixture_bridge(bridge_snapshot_t *b)
{
    memset(b, 0, sizeof(*b));
    b->xbox_connected = true;
    b->xbox_hid_open = true;
    b->ps3_connected = true;
    b->ps3_enabled = true;
    b->ps3_port = 3;
    b->xbox_reports = 123456789;
    b->xbox_reports_bad = 12345;
    b->raw.valid = true;
    b->raw.lx = 0;
    b->raw.ly = 65535;
    b->raw.rx = 65535;
    b->raw.ry = 0;
    b->raw.lt_raw = 1023;
    b->raw.rt_raw = 512;
    b->raw.buttons = 0xFFFFFFFFu;
    b->raw.battery_valid = true;
    b->raw.battery_percent = 87;
    b->raw.battery_percent_exact = true;
    b->raw.battery_power_known = true;
    b->raw.battery_charging = true;
    b->latency.metric[LAT_RX_INTERVAL].sum = 8000u * 100u;
    b->latency.metric[LAT_RX_INTERVAL].count = 100;
    b->latency.metric[LAT_TX_INTERVAL].sum = 10000u * 100u;
    b->latency.metric[LAT_TX_INTERVAL].count = 100;
    b->latency.metric[LAT_RX_SUBMIT].sum = 1234u * 100u;
    b->latency.metric[LAT_RX_SUBMIT].count = 100;
}

/* ---------- startup ---------- */

static void test_startup_screens(void)
{
    display_canvas_t c, d;
    display_render_startup_splash(&c, 0);
    CHECK(canvas_pixels(&c) > 0);
    CHECK(gfx_get_pixel(&c, 2, 2));
    CHECK(!gfx_get_pixel(&c, 0, 0));
    display_render_startup_splash(&d, 800);
    CHECK(!canvas_equal(&c, &d));

    adapter_status_t st;
    fixture_status(&st, 0);
    st.startup_finished = false;
    display_render_startup_progress(&c, &st, 0);
    CHECK(canvas_pixels(&c) > 0);
    CHECK(gfx_get_pixel(&c, 0, 0)); /* inverted header */

    display_canvas_t pending;
    memcpy(&pending, &c, sizeof(pending));
    st.startup_finished = true;
    display_render_startup_progress(&c, &st, 0);
    CHECK(!canvas_equal(&pending, &c));

    /* Fresh board: all stages still pending. */
    adapter_status_t fresh;
    memset(&fresh, 0, sizeof(fresh));
    fresh.oled_state = ADAPTER_PERIPH_INITIALIZING;
    fresh.init_bt = ADAPTER_INIT_PENDING;
    fresh.init_xbox_host = ADAPTER_INIT_PENDING;
    fresh.init_ps3_device = ADAPTER_INIT_PENDING;
    display_render_startup_progress(&c, &fresh, 100);
    CHECK(canvas_pixels(&c) > 0);

    st.startup_finished = true;
    st.startup_ok = false;
    display_render_startup_progress(&c, &st, 0);
    CHECK(canvas_pixels(&c) > 0);

    display_render_startup_result(&c, true, 0);
    CHECK(canvas_pixels(&c) > 0);
    display_render_startup_result(&d, false, 0);
    CHECK(canvas_pixels(&d) > 0);
    CHECK(!canvas_equal(&c, &d));
}

/* ---------- dashboard ---------- */

static void test_dashboard(void)
{
    adapter_status_t st;
    bridge_snapshot_t b;
    display_canvas_t p0, p3, p7, other;

    fixture_status(&st, 3);
    fixture_bridge(&b);
    display_render_dashboard(&p3, &st, &b, 0);
    CHECK(canvas_pixels(&p3) > 0);
    CHECK(gfx_get_pixel(&p3, 0, 0));       /* header bar */
    CHECK(gfx_get_pixel(&p3, 0, 53));      /* footer bar */
    CHECK(gfx_get_pixel(&p3, 127, 63));
    /* Only the inverted header and footer bars touch the right edge. */
    CHECK_EQ(edge_pixels(&p3, 126, 127), (10 + 11) * 2);
    CHECK_EQ(region_edge_pixels(&p3, 11, 52, 125, 127), 1); /* separator line */

    fixture_status(&st, 0);
    display_render_dashboard(&p0, &st, &b, 0);
    fixture_status(&st, 7);
    display_render_dashboard(&p7, &st, &b, 0);
    CHECK(!canvas_equal(&p3, &p0));
    CHECK(!canvas_equal(&p3, &p7));
    CHECK(!canvas_equal(&p0, &p7));
    /* Port changes only affect the PS3 row and footer, not the header. */
    CHECK_EQ(region_diff(&p3, &p0, 0, 10), 0);
    CHECK(region_diff(&p3, &p0, 54, 63) > 0);

    /* Ready without a known port uses the safe footer fallback. */
    bridge_snapshot_t nobridge;
    memset(&nobridge, 0, sizeof(nobridge));
    fixture_status(&st, 0);
    display_render_dashboard(&p0, &st, &nobridge, 0);
    CHECK(canvas_pixels(&p0) > 0);

    /* Every footer state renders cleanly. */
    fixture_status(&st, 0);
    st.p2_ready = false;
    st.ps3_state = ADAPTER_PS3_STATE_DS3_INITIALIZING;
    display_render_dashboard(&other, &st, &b, 0);
    CHECK(!canvas_equal(&other, &p0));

    fixture_status(&st, 0);
    st.p2_ready = false;
    st.ps3_connected = false;
    st.ps3_state = ADAPTER_PS3_STATE_WAITING;
    display_render_dashboard(&other, &st, &b, 0);
    CHECK(canvas_pixels(&other) > 0);

    fixture_status(&st, 0);
    st.p2_ready = false;
    st.xbox_connected = false;
    st.xbox_state = ADAPTER_XBOX_STATE_FAILED;
    st.bt_state = ADAPTER_BT_STATE_ERROR;
    display_render_dashboard(&other, &st, &b, 0);
    CHECK(canvas_pixels(&other) > 0);

    fixture_status(&st, 0);
    st.p2_ready = false;
    st.xbox_state = ADAPTER_XBOX_STATE_DISCOVERING;
    display_render_dashboard(&other, &st, &b, 0);
    CHECK(canvas_pixels(&other) > 0);

    /* Battery rendering variants: unknown, estimate, charging. */
    fixture_status(&st, 2);
    memset(&b.raw, 0, sizeof(b.raw));
    display_render_dashboard(&other, &st, &b, 0);
    CHECK(canvas_pixels(&other) > 0);
    b.raw.battery_valid = true;
    b.raw.battery_percent = 42;
    b.raw.battery_percent_exact = false;
    b.raw.battery_power_known = true;
    b.raw.battery_charging = true;
    display_render_dashboard(&other, &st, &b, 0);
    CHECK(canvas_pixels(&other) > 0);

    /* Longest battery string ("BAT EST 100% USB") must stay inside the
     * body area and not collide with the right edge. */
    b.raw.battery_percent = 100;
    display_render_dashboard(&other, &st, &b, 0);
    CHECK_EQ(region_edge_pixels(&other, 31, 52, 123, 127), 0);

    /* NULL bridge is tolerated. */
    fixture_status(&st, 1);
    display_render_dashboard(&other, &st, NULL, 0);
    CHECK(canvas_pixels(&other) > 0);
}

/* ---------- connections ---------- */

static void test_connections(void)
{
    adapter_status_t st;
    bridge_snapshot_t b;
    display_canvas_t c, small;

    fixture_status(&st, 3);
    fixture_bridge(&b);
    display_render_connections(&c, &st, &b, 1);
    CHECK(canvas_pixels(&c) > 0);
    CHECK(gfx_get_pixel(&c, 0, 0));
    /* Right-aligned MACs end at x=124; no body pixel may spill past it. */
    CHECK_EQ(region_edge_pixels(&c, 11, 63, 125, 127), 0);

    b.xbox_reports = 42;
    b.xbox_reports_bad = 0;
    display_render_connections(&small, &st, &b, 1);
    CHECK(!canvas_equal(&c, &small));
    /* Counters are the only difference between those two renders. */
    CHECK_EQ(region_diff(&c, &small, 0, 29), 0);
    CHECK(region_diff(&c, &small, 30, 37) > 0);

    /* Very long / compacted counters and unknown MACs still fit. */
    const uint32_t counter_cases[][2] = {
        { 4000000000u, 999999999u },
        { 99999u, 99999u },
        { 9999999u, 9999999u },
        { 99999999u, 999999999u },
        { 100000u, 10000000u },
    };
    for (unsigned i = 0; i < sizeof(counter_cases) / sizeof(counter_cases[0]); i++) {
        b.xbox_reports = counter_cases[i][0];
        b.xbox_reports_bad = counter_cases[i][1];
        fixture_status(&st, 0);
        strcpy(st.xbox_mac, "--");
        strcpy(st.local_mac, "--");
        strcpy(st.ps3_mac, "--");
        st.xbox_state = ADAPTER_XBOX_STATE_FAILED;
        st.ps3_state = ADAPTER_PS3_STATE_FAILED;
        display_render_connections(&c, &st, &b, 1);
        CHECK(canvas_pixels(&c) > 0);
        CHECK_EQ(region_edge_pixels(&c, 11, 63, 125, 127), 0);
        CHECK(region_diff(&c, &small, 30, 37) > 0);
    }
    display_render_connections(&c, &st, NULL, 1);
    CHECK(canvas_pixels(&c) > 0);
}

/* ---------- inputs ---------- */

static void test_inputs(void)
{
    adapter_status_t st;
    bridge_snapshot_t b;
    display_canvas_t c, d;

    fixture_status(&st, 3);
    fixture_bridge(&b);
    display_render_inputs(&c, &st, &b, 2);
    CHECK(canvas_pixels(&c) > 0);
    CHECK(gfx_get_pixel(&c, 0, 0));
    /* Pressed indicator fills the A button interior; View pill is inverted. */
    CHECK(gfx_get_pixel(&c, 4, 12));
    CHECK(gfx_get_pixel(&c, 2, 21));
    CHECK(gfx_get_pixel(&c, 78, 42)); /* LT bar filled at full */

    b.raw.buttons = 0;
    b.raw.lt_raw = 0;
    b.raw.rt_raw = 0;
    display_render_inputs(&d, &st, &b, 2);
    CHECK(!gfx_get_pixel(&d, 4, 12));
    CHECK(!gfx_get_pixel(&d, 2, 21));
    CHECK(!gfx_get_pixel(&d, 78, 42));
    CHECK(!canvas_equal(&c, &d));

    /* Child view: disconnected, and connected before first report. */
    st.xbox_connected = false;
    display_render_inputs(&c, &st, &b, 2);
    CHECK(canvas_pixels(&c) > 0);
    st.xbox_connected = true;
    b.raw.valid = false;
    display_render_inputs(&c, &st, &b, 2);
    CHECK(canvas_pixels(&c) > 0);
    display_render_inputs(&c, &st, NULL, 2);
    CHECK(canvas_pixels(&c) > 0);

    /* D-pad and stick extremes. */
    b.raw.valid = true;
    b.raw.buttons = CTRL_BTN_DPAD_UP | CTRL_BTN_DPAD_RIGHT |
                    CTRL_BTN_DPAD_DOWN | CTRL_BTN_DPAD_LEFT;
    b.raw.lx = 65535;
    b.raw.ly = 0;
    b.raw.rx = 0;
    b.raw.ry = 65535;
    display_render_inputs(&d, &st, &b, 2);
    CHECK(canvas_pixels(&d) > 0);
}

/* ---------- system ---------- */

static void test_system(void)
{
    adapter_status_t st;
    bridge_snapshot_t b;
    display_canvas_t base, c;

    host_stubs_reset();
    host_stubs_set_time_us((int64_t)(3661ULL * 1000000ULL));
    host_stubs_set_free_heap(200u * 1024u);
    host_stubs_set_chip_revision(301);

    fixture_status(&st, 3);
    fixture_bridge(&b);
    display_render_system(&base, &st, &b, 3);
    CHECK(canvas_pixels(&base) > 0);
    CHECK(gfx_get_pixel(&base, 0, 0));
    /* Bottom margin below row 6 stays clear. */
    for (int y = 63; y < DISPLAY_HEIGHT; y++) {
        for (int x = 0; x < DISPLAY_WIDTH; x++) {
            CHECK(!gfx_get_pixel(&base, x, y));
        }
    }

    /* Row 2 contains CPU/heap (rows are 9 px apart: 11, 20, 29, ...). */
    host_stubs_set_free_heap(64u * 1024u);
    display_render_system(&c, &st, &b, 3);
    CHECK(region_diff(&base, &c, 20, 26) > 0);
    CHECK_EQ(region_diff(&base, &c, 0, 19), 0);
    CHECK_EQ(region_diff(&base, &c, 27, 63), 0);
    host_stubs_set_free_heap(200u * 1024u);

    /* Row 4 contains OLED + rotation state. */
    st.auto_rotate = false;
    display_render_system(&c, &st, &b, 3);
    CHECK(region_diff(&base, &c, 38, 44) > 0);
    CHECK_EQ(region_diff(&base, &c, 0, 37), 0);
    CHECK_EQ(region_diff(&base, &c, 45, 63), 0);
    st.auto_rotate = true;
    st.oled_state = ADAPTER_PERIPH_ERROR;
    display_render_system(&c, &st, &b, 3);
    CHECK(region_diff(&base, &c, 38, 44) > 0);
    CHECK_EQ(region_diff(&base, &c, 0, 37), 0);
    CHECK_EQ(region_diff(&base, &c, 45, 63), 0);
    st.oled_state = ADAPTER_PERIPH_OK;

    /* Row 5 contains I/O interval and processing latency. */
    b.latency.metric[LAT_RX_SUBMIT].sum = 2500u * 100u;
    display_render_system(&c, &st, &b, 3);
    CHECK(region_diff(&base, &c, 47, 53) > 0);
    CHECK_EQ(region_diff(&base, &c, 0, 46), 0);
    b.latency.metric[LAT_RX_SUBMIT].sum = 1234u * 100u;
    b.latency.metric[LAT_RX_INTERVAL].sum = 16000u * 100u;
    display_render_system(&c, &st, &b, 3);
    CHECK(region_diff(&base, &c, 47, 53) > 0);
    b.latency.metric[LAT_RX_INTERVAL].sum = 8000u * 100u;

    /* Extreme values trigger the compact right-field fallback without
     * colliding with the left field. */
    b.latency.metric[LAT_RX_INTERVAL].sum = 100000u * 100u;
    b.latency.metric[LAT_TX_INTERVAL].sum = 100000u * 100u;
    display_render_system(&c, &st, &b, 3);
    CHECK(region_diff(&base, &c, 47, 53) > 0);
    CHECK_EQ(region_edge_pixels(&c, 47, 53, 125, 127), 0);
    b.latency.metric[LAT_RX_INTERVAL].sum = 8000u * 100u;
    b.latency.metric[LAT_TX_INTERVAL].sum = 10000u * 100u;

    /* Row 6 contains chip temperature. */
    host_stubs_set_temperature_c(77.0f);
    display_render_system(&c, &st, &b, 3);
    CHECK(region_diff(&base, &c, 56, 63) > 0);
    CHECK_EQ(region_diff(&base, &c, 0, 55), 0);
    host_stubs_set_temperature_available(false);
    display_render_system(&c, &st, &b, 3);
    CHECK(region_diff(&base, &c, 56, 63) > 0);
    CHECK_EQ(region_diff(&base, &c, 0, 55), 0);
    host_stubs_set_temperature_available(true);
    host_stubs_set_temperature_c(42.0f);

    /* OLED error/disabled/init states and extreme uptime format. */
    st.oled_state = ADAPTER_PERIPH_ERROR;
    display_render_system(&c, &st, &b, 3);
    CHECK(canvas_pixels(&c) > 0);
    host_stubs_set_time_us((int64_t)(359999ULL * 1000000ULL));
    display_render_system(&c, &st, &b, 3);
    CHECK(canvas_pixels(&c) > 0);
    display_render_system(&c, &st, NULL, 3);
    CHECK(canvas_pixels(&c) > 0);
}

int main(void)
{
    test_port_decoder();
    test_adapter_status_port();
    test_notification_specs();
    test_notification_port_title();
    test_startup_screens();
    test_dashboard();
    test_connections();
    test_inputs();
    test_system();

    if (g_fails) {
        printf("%d/%d checks failed\n", g_fails, g_checks);
        return 1;
    }
    printf("PASS oled ui (%d checks)\n", g_checks);
    return 0;
}

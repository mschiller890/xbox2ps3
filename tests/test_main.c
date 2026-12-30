/*
 * Host-side unit tests for the pure-C protocol modules.
 * Build/run with tests/run_host_tests.sh (uses host gcc, no ESP-IDF needed).
 */
#include <stdio.h>
#include <string.h>
#include <stdint.h>

#include "controller_types.h"
#include "xbox_hid_parse.h"
#include "controller_mapping.h"
#include "ps3_protocol.h"
#include "bt_state_machine.h"
#include "ps3_setup_policy.h"
#include "xbox_discovery.h"
#include "input_mailbox.h"
#include "report_pacing.h"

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

static void put_u16(uint8_t *p, uint16_t v)
{
    p[0] = (uint8_t)(v & 0xFF);
    p[1] = (uint8_t)(v >> 8);
}

static void test_xbox_parse(void)
{
    xbox_raw_state_t s;
    xbox_raw_state_reset(&s);
    CHECK_EQ(s.lx, 32768);
    CHECK_EQ(s.ly, 32768);
    CHECK_EQ(s.rx, 32768);
    CHECK_EQ(s.ry, 32768);
    CHECK(!s.valid);

    /* Legacy 15-byte payload (report ID 1 + 15 bytes, firmware 3.1.1221):
     * byte 13 is A B X Y LB RB View Menu, byte 14 is L3 R3. */
    uint8_t rep[15] = {0};
    put_u16(&rep[0], 0);       /* LX up/left */
    put_u16(&rep[2], 65535);   /* LY down */
    put_u16(&rep[4], 32768);   /* RX center */
    put_u16(&rep[6], 40000);
    put_u16(&rep[8], 1023);    /* LT max */
    put_u16(&rep[10], 512);    /* RT mid */
    rep[12] = 2;               /* up-right */
    rep[13] = 0x01 | 0x08 | 0x40 | 0x80; /* A,Y,View,Menu */
    rep[14] = 0x01 | 0x02;     /* L3 + R3 */

    CHECK_EQ(xbox_hid_parse_report(1, rep, sizeof(rep), &s), XBOX_PARSE_OK);
    CHECK(s.valid);
    CHECK_EQ(s.lx, 0);
    CHECK_EQ(s.ly, 65535);
    CHECK_EQ(s.rx, 32768);
    CHECK_EQ(s.ry, 40000);
    CHECK_EQ(s.lt_raw, 1023);
    CHECK_EQ(s.rt_raw, 512);
    CHECK_EQ(s.dpad_hat, 2);
    CHECK(s.buttons & CTRL_BTN_A);
    CHECK(s.buttons & CTRL_BTN_Y);
    CHECK(s.buttons & CTRL_BTN_VIEW);
    CHECK(s.buttons & CTRL_BTN_MENU);
    CHECK(s.buttons & CTRL_BTN_L3);
    CHECK(s.buttons & CTRL_BTN_R3);
    CHECK(!(s.buttons & CTRL_BTN_B));
    CHECK(!(s.buttons & CTRL_BTN_X));
    CHECK(!(s.buttons & CTRL_BTN_LB));
    CHECK(!(s.buttons & CTRL_BTN_RB));
    CHECK(s.buttons & CTRL_BTN_DPAD_UP);
    CHECK(s.buttons & CTRL_BTN_DPAD_RIGHT);
    CHECK(!(s.buttons & CTRL_BTN_DPAD_DOWN));
    CHECK(!(s.buttons & CTRL_BTN_GUIDE));

    /* Newer 16-byte payload (17-byte packet incl. report ID, firmware
     * 4.8/5.x): byte 13 is A B - X Y - LB RB; byte 14 is - View Menu
     * Guide L3 R3; byte 15 bit0 is Back/View. */
    xbox_raw_state_t s16;
    xbox_raw_state_reset(&s16);
    uint8_t rep16[16] = {0};
    put_u16(&rep16[0], 32767);
    put_u16(&rep16[2], 32767);
    put_u16(&rep16[4], 32767);
    put_u16(&rep16[6], 32767);
    rep16[12] = 5; /* down */
    rep16[13] = 0x01 | 0x02 | 0x08 | 0x10 | 0x40 | 0x80; /* A,B,X,Y,LB,RB */
    rep16[14] = 0x04 | 0x08 | 0x10 | 0x20 | 0x40; /* View,Menu,Guide,L3,R3 */
    rep16[15] = 0x01; /* older 17-byte packet Back/View */
    CHECK_EQ(xbox_hid_parse_report(1, rep16, sizeof(rep16), &s16), XBOX_PARSE_OK);
    CHECK(s16.buttons & CTRL_BTN_A);
    CHECK(s16.buttons & CTRL_BTN_B);
    CHECK(s16.buttons & CTRL_BTN_X);
    CHECK(s16.buttons & CTRL_BTN_Y);
    CHECK(s16.buttons & CTRL_BTN_LB);
    CHECK(s16.buttons & CTRL_BTN_RB);
    CHECK(s16.buttons & CTRL_BTN_VIEW);
    CHECK(s16.buttons & CTRL_BTN_MENU);
    CHECK(s16.buttons & CTRL_BTN_GUIDE);
    CHECK(s16.buttons & CTRL_BTN_L3);
    CHECK(s16.buttons & CTRL_BTN_R3);
    CHECK(s16.buttons & CTRL_BTN_DPAD_DOWN);
    CHECK(!(s16.buttons & CTRL_BTN_DPAD_LEFT));
    /* Guide encoded in report 1 must not latch in the guide state. */
    rep16[14] &= (uint8_t)~0x10u;
    CHECK_EQ(xbox_hid_parse_report(1, rep16, sizeof(rep16), &s16), XBOX_PARSE_OK);
    CHECK(!(s16.buttons & CTRL_BTN_GUIDE));
    CHECK(!(s16.buttons & CTRL_BTN_SHARE));

    /* 17-byte payload (18-byte packet incl. report ID): byte 16 bit0 is
     * Share on newer controllers.  Legacy 16-byte layout still parses View
     * from byte 15 and never reports Share. */
    xbox_raw_state_t s17;
    xbox_raw_state_reset(&s17);
    uint8_t rep17[17] = {0};
    memcpy(rep17, rep16, sizeof(rep16));
    rep17[13] = 0x01; /* A */
    rep17[14] = 0x04 | 0x08 | 0x10; /* View, Menu, Guide */
    rep17[15] = 0x01; /* View bit on older layout */
    rep17[16] = 0x01; /* Share */
    CHECK_EQ(xbox_hid_parse_report(1, rep17, sizeof(rep17), &s17), XBOX_PARSE_OK);
    CHECK(s17.buttons & CTRL_BTN_A);
    CHECK(s17.buttons & CTRL_BTN_VIEW);
    CHECK(s17.buttons & CTRL_BTN_MENU);
    CHECK(s17.buttons & CTRL_BTN_GUIDE);
    CHECK(s17.buttons & CTRL_BTN_SHARE);
    rep17[16] = 0x00;
    CHECK_EQ(xbox_hid_parse_report(1, rep17, sizeof(rep17), &s17), XBOX_PARSE_OK);
    CHECK(!(s17.buttons & CTRL_BTN_SHARE));
    CHECK(s17.buttons & CTRL_BTN_VIEW);

    /* D-pad diagonals */
    CHECK_EQ(xbox_dpad_hat_to_buttons(0), 0);
    CHECK_EQ(xbox_dpad_hat_to_buttons(1), CTRL_BTN_DPAD_UP);
    CHECK_EQ(xbox_dpad_hat_to_buttons(2), CTRL_BTN_DPAD_UP | CTRL_BTN_DPAD_RIGHT);
    CHECK_EQ(xbox_dpad_hat_to_buttons(3), CTRL_BTN_DPAD_RIGHT);
    CHECK_EQ(xbox_dpad_hat_to_buttons(4), CTRL_BTN_DPAD_RIGHT | CTRL_BTN_DPAD_DOWN);
    CHECK_EQ(xbox_dpad_hat_to_buttons(5), CTRL_BTN_DPAD_DOWN);
    CHECK_EQ(xbox_dpad_hat_to_buttons(6), CTRL_BTN_DPAD_DOWN | CTRL_BTN_DPAD_LEFT);
    CHECK_EQ(xbox_dpad_hat_to_buttons(7), CTRL_BTN_DPAD_LEFT);
    CHECK_EQ(xbox_dpad_hat_to_buttons(8), CTRL_BTN_DPAD_LEFT | CTRL_BTN_DPAD_UP);
    CHECK_EQ(xbox_dpad_hat_to_buttons(9), 0);

    /* Report ID 2: Guide button */
    uint8_t guide[1] = { 0x01 };
    CHECK_EQ(xbox_hid_parse_report(2, guide, sizeof(guide), &s), XBOX_PARSE_IGNORED);
    CHECK(s.guide);
    CHECK(s.buttons & CTRL_BTN_GUIDE);
    /* Report ID 1 keeps Guide held */
    CHECK_EQ(xbox_hid_parse_report(1, rep, sizeof(rep), &s), XBOX_PARSE_OK);
    CHECK(s.buttons & CTRL_BTN_GUIDE);
    guide[0] = 0x00;
    CHECK_EQ(xbox_hid_parse_report(2, guide, sizeof(guide), &s), XBOX_PARSE_IGNORED);
    CHECK(!s.guide);
    CHECK(!(s.buttons & CTRL_BTN_GUIDE));

    /* Report ID 4: battery (SDL layout: bits 1..0 capacity, bits 3..2 == 0
     * means charging/on USB) */
    uint8_t batt[1] = { 0x00 | 0x00 | 0x02 }; /* charging, medium */
    CHECK_EQ(xbox_hid_parse_report(4, batt, sizeof(batt), &s), XBOX_PARSE_IGNORED);
    CHECK(s.battery_valid);
    CHECK(s.battery_online);
    CHECK(s.battery_charging);
    CHECK_EQ(s.battery_capacity, 2);
    batt[0] = 0x00 | 0x0C | 0x03; /* on battery, full */
    CHECK_EQ(xbox_hid_parse_report(4, batt, sizeof(batt), &s), XBOX_PARSE_IGNORED);
    CHECK(s.battery_online);
    CHECK(!s.battery_charging);
    CHECK_EQ(s.battery_capacity, 3);

    /* Error handling */
    CHECK_EQ(xbox_hid_parse_report(1, rep, 10, &s), XBOX_PARSE_SHORT);
    CHECK_EQ(xbox_hid_parse_report(2, guide, 0, &s), XBOX_PARSE_SHORT);
    CHECK_EQ(xbox_hid_parse_report(1, NULL, 15, &s), XBOX_PARSE_BAD_ARG);
    CHECK_EQ(xbox_hid_parse_report(9, rep, sizeof(rep), &s), XBOX_PARSE_IGNORED);
}

static void test_battery_reporting(void)
{
    xbox_raw_state_t raw;
    xbox_raw_state_reset(&raw);
    controller_mapping_config_t cfg;
    controller_mapping_default_config(&cfg);
    controller_state_t mapped;
    uint8_t report[PS3_INPUT_REPORT_LEN];
    controller_map_state(&raw, &cfg, &mapped);
    ps3_protocol_build_input_report(&mapped, report);
    CHECK_EQ(report[30], 0);
    CHECK(!raw.battery_valid);

    /* BAS provides 0..100%, without identifying charging or power source. */
    for (unsigned percent = 0; percent <= 100; percent++) {
        raw.lx = 0x1234; raw.ly = 0x4567; raw.rx = 0x89AB; raw.ry = 0xCDEF;
        raw.buttons = CTRL_BTN_A | CTRL_BTN_L3;
        CHECK(xbox_apply_battery_percent(&raw, percent));
        CHECK(raw.battery_valid && raw.battery_percent_exact && raw.battery_online);
        CHECK(!raw.battery_power_known);
        CHECK_EQ(raw.battery_percent, percent);
        controller_map_state(&raw, &cfg, &mapped);
        uint8_t expected = percent == 0 ? 0 : percent <= 10 ? 1 :
                           percent <= 25 ? 2 : percent <= 50 ? 3 : percent <= 75 ? 4 : 5;
        ps3_protocol_build_input_report(&mapped, report);
        CHECK_EQ(report[30], expected);
        ps3_protocol_build_generic_input_report(&mapped, report);
        CHECK_EQ(report[30], expected);
        CHECK_EQ(report[6], 0x12); CHECK_EQ(report[7], 0x45);
        CHECK_EQ(report[8], 0x89); CHECK_EQ(report[9], 0xCD);
        CHECK(mapped.buttons & CTRL_BTN_A); CHECK(mapped.buttons & CTRL_BTN_L3);
    }
    xbox_raw_state_t before = raw;
    CHECK(!xbox_apply_battery_percent(&raw, 101));
    CHECK(!xbox_apply_battery_percent(&raw, 255));
    CHECK(!xbox_apply_battery_percent(NULL, 50));
    CHECK(memcmp(&raw, &before, sizeof(raw)) == 0);

    /* Xbox report 4 stays visibly coarse and also carries the USB flag. */
    static const uint8_t estimate[] = {10, 40, 70, 100};
    static const uint8_t sony[] = {1, 3, 4, 5};
    for (unsigned level = 0; level < 4; level++) {
        uint8_t flags = 0x0C | level;
        CHECK_EQ(xbox_hid_parse_report(4, &flags, 1, &raw), XBOX_PARSE_IGNORED);
        CHECK_EQ(raw.battery_percent, estimate[level]);
        CHECK(!raw.battery_percent_exact && raw.battery_power_known && !raw.battery_charging);
        controller_map_state(&raw, &cfg, &mapped);
        CHECK_EQ(mapped.battery_status, sony[level]);
        flags = level;
        CHECK_EQ(xbox_hid_parse_report(4, &flags, 1, &raw), XBOX_PARSE_IGNORED);
        controller_map_state(&raw, &cfg, &mapped);
        CHECK_EQ(mapped.battery_status, level == 3 ? 0xEF : 0xEE);
    }
    xbox_raw_state_reset(&raw);
    CHECK(!raw.battery_valid && !raw.battery_power_known);
    controller_map_state(&raw, &cfg, &mapped);
    CHECK_EQ(mapped.battery_status, 0);
}

static void test_mapping(void)
{
    controller_mapping_config_t cfg;
    controller_mapping_default_config(&cfg);
    CHECK_EQ(cfg.trigger_threshold, 24);
    CHECK(!cfg.swap_triggers);

    /* Exhaustive wire conversion: no software deadzone or response shaping. */
    xbox_raw_state_t axis_raw;
    xbox_raw_state_reset(&axis_raw);
    controller_state_t axis_out;
    for (uint32_t r = 0; r <= 65535; r++) {
        CHECK_EQ(controller_map_axis((uint16_t)r), r / 256);
        axis_raw.lx = r;
        axis_raw.ly = 65535 - r;
        axis_raw.rx = (r + 32768) & 65535;
        axis_raw.ry = r ^ 0x5555;
        controller_map_state(&axis_raw, &cfg, &axis_out);
        CHECK_EQ(axis_out.lx, axis_raw.lx >> 8);
        CHECK_EQ(axis_out.ly, axis_raw.ly >> 8);
        CHECK_EQ(axis_out.rx, axis_raw.rx >> 8);
        CHECK_EQ(axis_out.ry, axis_raw.ry >> 8);
    }
    CHECK_EQ(controller_map_axis(32768), 128);
    CHECK_EQ(controller_map_axis(33024), 129); /* <1% motion survives */
    CHECK_EQ(controller_map_axis(32512), 127);

    /* Trigger conversion 10-bit -> 8-bit */
    CHECK_EQ(controller_map_trigger(0), 0);
    CHECK_EQ(controller_map_trigger(1023), 255);
    CHECK_EQ(controller_map_trigger(512), 128);
    CHECK_EQ(controller_map_trigger(1024), 255);
    CHECK_EQ(controller_map_trigger(256), 64);

    /* Full mapping with swap options */
    xbox_raw_state_t raw;
    xbox_raw_state_reset(&raw);
    raw.lx = 0; raw.ly = 32768; raw.rx = 65535; raw.ry = 32768;
    raw.lt_raw = 1023; raw.rt_raw = 0;
    raw.buttons = CTRL_BTN_A | CTRL_BTN_B;

    controller_state_t out;
    controller_map_state(&raw, &cfg, &out);
    CHECK_EQ(out.lx, 0);
    CHECK_EQ(out.ly, 128);
    CHECK_EQ(out.rx, 255);
    CHECK_EQ(out.ry, 128);
    CHECK_EQ(out.lt, 255);
    CHECK_EQ(out.rt, 0);
    CHECK(out.buttons & CTRL_BTN_A);
    CHECK(out.buttons & CTRL_BTN_B);
    CHECK(out.buttons & CTRL_BTN_LT);
    CHECK(!(out.buttons & CTRL_BTN_RT));

    /* Trigger digital threshold is configurable */
    cfg.trigger_threshold = 250;
    raw.lt_raw = 900; /* 224/255 < 250 */
    controller_map_state(&raw, &cfg, &out);
    CHECK(!(out.buttons & CTRL_BTN_LT));
    raw.lt_raw = 1023; /* 255 >= 250 */
    controller_map_state(&raw, &cfg, &out);
    CHECK(out.buttons & CTRL_BTN_LT);

    /* Swaps */
    controller_mapping_default_config(&cfg);
    cfg.swap_triggers = true;
    raw.lt_raw = 1023;
    raw.rt_raw = 0;
    controller_map_state(&raw, &cfg, &out);
    CHECK_EQ(out.lx, 0);
    CHECK_EQ(out.rx, 255);
    CHECK_EQ(out.lt, 0);
    CHECK_EQ(out.rt, 255);
    CHECK(!(out.buttons & CTRL_BTN_LT));
    CHECK(out.buttons & CTRL_BTN_RT);

    /* Guide flag propagates to buttons */
    raw.guide = true;
    controller_map_state(&raw, &cfg, &out);
    CHECK(out.buttons & CTRL_BTN_GUIDE);
    raw.guide = false;
    controller_map_state(&raw, &cfg, &out);
    CHECK(!(out.buttons & CTRL_BTN_GUIDE));
}

/* Exercise actual BLE payload -> parser -> mapper -> generic PS3 report.
 * These are independent Xbox wire masks and generic PS3 usage numbers. */
static void test_generic_descriptor_layout(void)
{
    unsigned size = 0, count = 0, id = 0, usage = 0, page = 0;
    unsigned bits = 0, hats = 0, axes = 0;
    /* Decode HID short items rather than searching for byte patterns. */
    for (size_t i = 0; i < ps3_hid_report_descriptor_len;) {
        uint8_t prefix = ps3_hid_report_descriptor[i++];
        unsigned n = prefix & 3u;
        if (n == 3) n = 4;
        CHECK(i + n <= ps3_hid_report_descriptor_len);
        if (i + n > ps3_hid_report_descriptor_len) break;
        unsigned value = 0;
        for (unsigned j = 0; j < n; ++j) value |= (unsigned)ps3_hid_report_descriptor[i++] << (8*j);
        switch (prefix & 0xFCu) {
        case 0x04: page = value; break;
        case 0x08: usage = value; break;
        case 0x74: size = value; break;
        case 0x94: count = value; break;
        case 0x84: id = value; break;
        case 0x80:
            if (id == 1) {
                if (page == 1 && usage == 0x39 && !(value & 1)) {
                    CHECK_EQ(bits, 32); CHECK_EQ(size, 4); CHECK_EQ(count, 1);
                    CHECK(value & 0x40); hats++;
                }
                if (page == 1 && size == 8 && count == 4 && !(value & 1)) {
                    CHECK_EQ(bits, 40); axes++;
                }
                bits += size * count;
            }
            usage = 0; break;
        default:
            if ((prefix & 0x0Cu) == 0) usage = 0;
            break;
        }
    }
    CHECK_EQ(bits, 48 * 8); CHECK_EQ(hats, 1); CHECK_EQ(axes, 1);
}

static void test_generic_button_mapping(void)
{
    const struct { unsigned byte; uint8_t mask; unsigned ps3_bit; } cases[] = {
        {13, 0x01, 1}, {13, 0x02, 2}, {13, 0x08, 0}, {13, 0x10, 3},
        {13, 0x40, 4}, {13, 0x80, 5}, {14, 0x04, 8}, {14, 0x08, 9},
        {14, 0x20, 10}, {14, 0x40, 11}, {14, 0x10, 12},
        {9, 0x03, 6}, {11, 0x03, 7},
    };
    controller_mapping_config_t cfg;
    controller_mapping_default_config(&cfg);
    for (size_t i = 0; i < sizeof(cases)/sizeof(cases[0]); ++i) {
        uint8_t payload[16] = {0}, report[PS3_INPUT_REPORT_LEN];
        for (size_t j = 0; j < 8; j += 2) put_u16(payload + j, 32768);
        payload[cases[i].byte] = cases[i].mask;
        xbox_raw_state_t raw;
        xbox_raw_state_reset(&raw);
        CHECK_EQ(xbox_hid_parse_report(1, payload, sizeof(payload), &raw), XBOX_PARSE_OK);
        controller_state_t mapped;
        controller_map_state(&raw, &cfg, &mapped);
        ps3_protocol_build_generic_input_report(&mapped, report);
        CHECK_EQ(report[2] | ((uint16_t)report[3] << 8), 1u << cases[i].ps3_bit);
        CHECK_EQ(report[4], 0);
        CHECK_EQ(report[5], 8); /* neutral hat; button presses cannot move D-pad */
        CHECK_EQ(report[6], 128);
        CHECK_EQ(report[9], 128);
    }
    for (uint8_t hat = 0; hat <= 8; ++hat) {
        controller_state_t mapped = { .buttons = xbox_dpad_hat_to_buttons(hat),
            .lx = 17, .ly = 42, .rx = 210, .ry = 230 };
        uint8_t report[PS3_INPUT_REPORT_LEN];
        ps3_protocol_build_generic_input_report(&mapped, report);
        CHECK_EQ(report[5], hat ? hat - 1 : 8);
        CHECK_EQ(report[2] | report[3] | report[4], 0);
        CHECK_EQ(report[6], 17);
        CHECK_EQ(report[9], 230);
        ps3_protocol_build_input_report(&mapped, report);
        CHECK_EQ(report[5], 0); /* native DS3 reserved byte stays unchanged */
    }
    controller_state_t both = {.buttons = CTRL_BTN_L3 | CTRL_BTN_R3 | CTRL_BTN_A};
    uint8_t report[PS3_INPUT_REPORT_LEN];
    ps3_protocol_build_generic_input_report(&both, report);
    CHECK_EQ(report[2], 0x02); CHECK_EQ(report[3], 0x0C);
    ps3_protocol_build_input_report(&both, report);
    CHECK_EQ(report[2], 0x06); CHECK_EQ(report[3], 0x40);
    ps3_protocol_build_generic_input_report(NULL, report);
    CHECK_EQ(report[2] | report[3] | report[4], 0);
    CHECK_EQ(report[5], 8); CHECK_EQ(report[6], 128);
}

static void test_ps3_protocol(void)
{
    /* Descriptor sanity: starts with Generic Desktop / Joystick and ends with
     * End Collection; declares feature IDs 0xF2/0xF5/0xEF and input report 1. */
    CHECK(ps3_hid_report_descriptor_len > 100);
    CHECK_EQ(ps3_hid_report_descriptor[0], 0x05);
    CHECK_EQ(ps3_hid_report_descriptor[1], 0x01);
    CHECK_EQ(ps3_hid_report_descriptor[ps3_hid_report_descriptor_len - 1], 0xC0);
    int found_f2 = 0, found_f5 = 0, found_ef = 0, found_f4 = 0;
    for (size_t i = 0; i + 1 < ps3_hid_report_descriptor_len; i++) {
        if (ps3_hid_report_descriptor[i] == 0x85) {
            if (ps3_hid_report_descriptor[i + 1] == 0xF2) found_f2 = 1;
            if (ps3_hid_report_descriptor[i + 1] == 0xF5) found_f5 = 1;
            if (ps3_hid_report_descriptor[i + 1] == 0xEF) found_ef = 1;
            if (ps3_hid_report_descriptor[i + 1] == 0xF4) found_f4 = 1;
        }
    }
    CHECK(found_f2 && found_f5 && found_ef && found_f4);

    uint8_t mac[6] = { 0x11, 0x22, 0x33, 0x44, 0x55, 0x66 };
    ps3_protocol_ctx_t ctx;
    ps3_protocol_init(&ctx, mac);
    CHECK_EQ(ctx.ef_selector, 0xA0);
    CHECK(!ctx.enabled);

    /* Neutral input report */
    controller_state_t st;
    memset(&st, 0, sizeof(st));
    st.lx = st.ly = st.rx = st.ry = 128;
    uint8_t rep[PS3_INPUT_REPORT_LEN];
    ps3_protocol_build_input_report(&st, rep);
    CHECK_EQ(sizeof(rep), 49);
    CHECK_EQ(rep[0], 0x01);
    CHECK_EQ(rep[1], 0x00);
    CHECK_EQ(rep[2], 0x00);
    CHECK_EQ(rep[3], 0x00);
    CHECK_EQ(rep[4], 0x00);
    CHECK_EQ(rep[6], 128);
    CHECK_EQ(rep[7], 128);
    CHECK_EQ(rep[8], 128);
    CHECK_EQ(rep[9], 128);
    for (int i = 10; i <= 13; i++) CHECK_EQ(rep[i], 0x00);
    for (int i = 14; i <= 28; i++) CHECK_EQ(rep[i], 0x00);
    CHECK_EQ(rep[29], 0x03);
    CHECK_EQ(rep[30], 0); /* unknown until Xbox battery data arrives */
    CHECK_EQ(rep[31], 0x16);
    CHECK_EQ(rep[36], 0x33);
    CHECK_EQ(rep[37], 0x04);
    CHECK_EQ(rep[38], 0x77);
    CHECK_EQ(rep[39], 0x01);
    CHECK_EQ(rep[40], 0xDE);
    CHECK_EQ(rep[41], 0x02);
    CHECK_EQ(rep[42], 0x35);
    CHECK_EQ(rep[43], 0x02);
    CHECK_EQ(rep[44], 0x08);
    CHECK_EQ(rep[45], 0x01);
    CHECK_EQ(rep[46], 0x94);
    CHECK_EQ(rep[47], 0x00);
    CHECK_EQ(rep[48], 0x02);

    /* All buttons pressed + trigger pressures */
    st.buttons = CTRL_BTN_A | CTRL_BTN_B | CTRL_BTN_X | CTRL_BTN_Y |
                 CTRL_BTN_LB | CTRL_BTN_RB | CTRL_BTN_VIEW | CTRL_BTN_MENU |
                 CTRL_BTN_GUIDE | CTRL_BTN_L3 | CTRL_BTN_R3 |
                 CTRL_BTN_DPAD_UP | CTRL_BTN_DPAD_RIGHT |
                 CTRL_BTN_DPAD_DOWN | CTRL_BTN_DPAD_LEFT |
                 CTRL_BTN_LT | CTRL_BTN_RT;
    st.lx = 10; st.ly = 20; st.rx = 30; st.ry = 40;
    st.lt = 200; st.rt = 150;
    ps3_protocol_build_input_report(&st, rep);
    CHECK_EQ(rep[2], 0xFF);
    CHECK_EQ(rep[3], 0xFF);
    CHECK_EQ(rep[4], 0x01);
    CHECK_EQ(rep[6], 10);
    CHECK_EQ(rep[7], 20);
    CHECK_EQ(rep[8], 30);
    CHECK_EQ(rep[9], 40);
    CHECK_EQ(rep[14], 0xFF);
    CHECK_EQ(rep[15], 0xFF);
    CHECK_EQ(rep[16], 0xFF);
    CHECK_EQ(rep[17], 0xFF);
    CHECK_EQ(rep[18], 200);
    CHECK_EQ(rep[19], 150);
    CHECK_EQ(rep[20], 0xFF);
    CHECK_EQ(rep[21], 0xFF);
    CHECK_EQ(rep[22], 0xFF);
    CHECK_EQ(rep[23], 0xFF);
    CHECK_EQ(rep[24], 0xFF);
    CHECK_EQ(rep[25], 0xFF);

    /* Feature GET payloads */
    uint8_t buf[80];
    size_t n;
    n = ps3_protocol_build_feature_report(&ctx, 0x01, buf, sizeof(buf));
    CHECK_EQ(n, 63);
    CHECK_EQ(buf[0], 0x01);
    CHECK_EQ(buf[1], 0x04);
    CHECK_EQ(buf[63 - 1], 0x00);

    n = ps3_protocol_build_feature_report(&ctx, 0xF2, buf, sizeof(buf));
    CHECK_EQ(n, 17);
    CHECK_EQ(buf[0], 0xFF);
    CHECK_EQ(buf[1], 0xFF);
    CHECK_EQ(buf[2], 0x00);
    CHECK(memcmp(&buf[3], mac, 6) == 0);
    CHECK_EQ(buf[9], 0x00);
    CHECK_EQ(buf[10], 0x03);
    CHECK_EQ(buf[11], 0x50);
    CHECK_EQ(buf[12], 0x81);
    CHECK_EQ(buf[13], 0xD8);
    CHECK_EQ(buf[14], 0x01);
    CHECK_EQ(buf[15], 0x8A);
    CHECK_EQ(buf[16], 0x13);

    n = ps3_protocol_build_feature_report(&ctx, 0xEF, buf, sizeof(buf));
    CHECK_EQ(n, 63);
    CHECK_EQ(buf[0], 0xEF);
    CHECK_EQ(buf[6], 0xA0);

    n = ps3_protocol_build_feature_report(&ctx, 0xF7, buf, sizeof(buf));
    CHECK_EQ(n, 11);
    static const uint8_t f7[11] = { 0x00,0x02,0xEC,0x02,0xD4,0x01,0x05,0xFF,0x14,0x33,0x00 };
    CHECK(memcmp(buf, f7, 11) == 0);

    n = ps3_protocol_build_feature_report(&ctx, 0xF8, buf, sizeof(buf));
    CHECK_EQ(n, 4);
    CHECK_EQ(buf[0], 0x01);

    n = ps3_protocol_build_feature_report(&ctx, 0xF5, buf, sizeof(buf));
    CHECK_EQ(n, 7);
    CHECK_EQ(buf[0], 0x01);
    CHECK(memcmp(&buf[1], mac, 6) == 0);

    n = ps3_protocol_build_feature_report(&ctx, 0x99, buf, sizeof(buf));
    CHECK_EQ(n, 0);

    /* Feature SET handlers */
    uint8_t f4[1] = { 0x00 };
    CHECK(ps3_protocol_handle_set_report(&ctx, 0xF4, f4, sizeof(f4)));
    CHECK(ctx.enabled);
    CHECK_EQ(ctx.enable_count, 1);

    uint8_t ef_b0[8] = { 0x04, 0x00, 0x08, 0x03, 0x01, 0x00, 0xB0, 0x00 };
    CHECK(ps3_protocol_handle_set_report(&ctx, 0xEF, ef_b0, sizeof(ef_b0)));
    CHECK_EQ(ctx.ef_selector, 0xB0);
    n = ps3_protocol_build_feature_report(&ctx, 0xEF, buf, sizeof(buf));
    CHECK_EQ(n, 63);
    CHECK_EQ(buf[6], 0xB0);
    CHECK_EQ(buf[16], 0x02);
    CHECK_EQ(buf[17], 0x6C);

    /* F5 layout A: 01 <mac[6]> */
    uint8_t host[6] = { 0xAA, 0xBB, 0xCC, 0xDD, 0xEE, 0xFF };
    uint8_t f5a[7] = { 0x01, 0xAA, 0xBB, 0xCC, 0xDD, 0xEE, 0xFF };
    CHECK(ps3_protocol_handle_set_report(&ctx, 0xF5, f5a, sizeof(f5a)));
    CHECK(ctx.host_mac_valid);
    CHECK(memcmp(ctx.host_mac, host, 6) == 0);
    n = ps3_protocol_build_feature_report(&ctx, 0xF5, buf, sizeof(buf));
    CHECK_EQ(n, 7);
    CHECK(memcmp(&buf[1], host, 6) == 0);

    /* F5 layout B: 01 00 <mac[6]> */
    uint8_t f5b[8] = { 0x01, 0x00, 0xAA, 0xBB, 0xCC, 0xDD, 0xEE, 0xFF };
    CHECK(ps3_protocol_handle_set_report(&ctx, 0xF5, f5b, sizeof(f5b)));
    CHECK(memcmp(ctx.host_mac, host, 6) == 0);

    CHECK(!ps3_protocol_handle_set_report(&ctx, 0x77, f4, 1));
}

static void test_state_machine(void)
{
    link_sm_t sm;
    link_sm_init(&sm, 2000, 1500, 0);
    CHECK_EQ(sm.state, LINK_DISCONNECTED);

    /* No target -> start scanning */
    link_sm_result_t r = link_sm_handle(&sm, LINK_EV_START);
    CHECK_EQ(r.action, LINK_ACTION_START_SCAN);
    CHECK_EQ(sm.state, LINK_SCANNING);

    /* Device found cancels scan, sets target separately */
    uint8_t target[6] = { 1, 2, 3, 4, 5, 6 };
    r = link_sm_handle(&sm, LINK_EV_DEVICE_FOUND);
    CHECK_EQ(r.action, LINK_ACTION_CANCEL_SCAN);
    link_sm_set_target(&sm, target);
    CHECK(sm.has_target);
    CHECK(memcmp(sm.target, target, 6) == 0);

    r = link_sm_handle(&sm, LINK_EV_CONNECT_REQ);
    CHECK_EQ(r.action, LINK_ACTION_CONNECT);
    CHECK(r.connect_now);
    CHECK_EQ(sm.state, LINK_CONNECTING);

    /* Success */
    r = link_sm_handle(&sm, LINK_EV_CONNECT_OK);
    CHECK_EQ(r.action, LINK_ACTION_CLEAR_RETRY);
    CHECK_EQ(sm.state, LINK_CONNECTED);
    CHECK_EQ(sm.retry_count, 0);

    /* F4 enable */
    r = link_sm_handle(&sm, LINK_EV_ENABLE);
    CHECK_EQ(r.action, LINK_ACTION_NONE);
    CHECK_EQ(sm.state, LINK_READY);
    CHECK(sm.enabled);

    /* Disconnect -> retry scheduled */
    r = link_sm_handle(&sm, LINK_EV_DISCONNECT);
    CHECK_EQ(r.action, LINK_ACTION_SCHEDULE_RETRY);
    CHECK_EQ(r.delay_ms, 1500);
    CHECK_EQ(sm.state, LINK_DISCONNECTED);
    CHECK_EQ(sm.retry_count, 1);
    CHECK(!sm.enabled);

    /* Start with stored target connects immediately */
    r = link_sm_handle(&sm, LINK_EV_START);
    CHECK_EQ(r.action, LINK_ACTION_CONNECT);
    CHECK(r.connect_now);

    r = link_sm_handle(&sm, LINK_EV_CONNECT_FAIL);
    CHECK_EQ(r.action, LINK_ACTION_SCHEDULE_RETRY);
    CHECK_EQ(sm.retry_count, 1);

    /* Max retries reached -> error, no action */
    link_sm_init(&sm, 2000, 1000, 2);
    link_sm_set_target(&sm, target);
    r = link_sm_handle(&sm, LINK_EV_START);
    CHECK_EQ(r.action, LINK_ACTION_CONNECT);
    r = link_sm_handle(&sm, LINK_EV_CONNECT_FAIL);
    CHECK_EQ(r.action, LINK_ACTION_SCHEDULE_RETRY);
    CHECK_EQ(sm.retry_count, 1);
    r = link_sm_handle(&sm, LINK_EV_CONNECT_FAIL);
    CHECK_EQ(r.action, LINK_ACTION_SCHEDULE_RETRY);
    CHECK_EQ(sm.retry_count, 2);
    r = link_sm_handle(&sm, LINK_EV_CONNECT_FAIL);
    CHECK_EQ(r.action, LINK_ACTION_NONE);
    CHECK_EQ(sm.state, LINK_ERROR);

    /* Timeout while connected (waiting for PS3 F4) drops link */
    link_sm_init(&sm, 2000, 1500, 0);
    link_sm_set_target(&sm, target);
    r = link_sm_handle(&sm, LINK_EV_START);
    CHECK_EQ(r.action, LINK_ACTION_CONNECT);
    r = link_sm_handle(&sm, LINK_EV_CONNECT_OK);
    CHECK_EQ(sm.state, LINK_CONNECTED);
    r = link_sm_tick(&sm, 1000);
    CHECK_EQ(r.action, LINK_ACTION_NONE);
    r = link_sm_tick(&sm, 1000);
    CHECK_EQ(r.action, LINK_ACTION_DISCONNECT); /* disconnect requested + retry */
    CHECK_EQ(sm.state, LINK_DISCONNECTED);
    CHECK_EQ(r.delay_ms, 1500);

    /* Timeout while connecting */
    link_sm_init(&sm, 2000, 1000, 0);
    link_sm_set_target(&sm, target);
    link_sm_handle(&sm, LINK_EV_START);
    r = link_sm_tick(&sm, 2500);
    CHECK_EQ(r.action, LINK_ACTION_DISCONNECT);
    CHECK_EQ(sm.state, LINK_DISCONNECTED);

    /* Tick when timeout disabled does nothing */
    link_sm_init(&sm, 0, 1000, 0);
    link_sm_set_target(&sm, target);
    link_sm_handle(&sm, LINK_EV_START);
    r = link_sm_tick(&sm, 100000);
    CHECK_EQ(r.action, LINK_ACTION_NONE);

    /* Forget target */
    r = link_sm_handle(&sm, LINK_EV_FORGET);
    CHECK_EQ(r.action, LINK_ACTION_DISCONNECT);
    CHECK(!sm.has_target);
    CHECK_EQ(sm.state, LINK_DISCONNECTED);
    CHECK_EQ(sm.retry_count, 0);

    /* Scan done with stored target triggers connect */
    link_sm_init(&sm, 2000, 1000, 0);
    r = link_sm_handle(&sm, LINK_EV_START);
    CHECK_EQ(r.action, LINK_ACTION_START_SCAN);
    link_sm_set_target(&sm, target);
    r = link_sm_handle(&sm, LINK_EV_SCAN_DONE);
    CHECK_EQ(r.action, LINK_ACTION_CONNECT);
    CHECK(r.connect_now);

    /* String helpers */
    CHECK(strcmp(link_state_str(LINK_READY), "READY") == 0);
    CHECK(strcmp(link_action_str(LINK_ACTION_CONNECT), "CONNECT") == 0);
    CHECK(strcmp(link_event_str(LINK_EV_ENABLE), "ENABLE") == 0);
}

static void test_input_mailbox(void)
{
    input_mailbox_t m = {0};
    controller_state_t state = {.lx = 128, .ly = 128, .rx = 128, .ry = 128};
    CHECK_EQ(input_mailbox_put(&m, state, 100), 0);
    state.lx = 220;
    CHECK_EQ(input_mailbox_put(&m, state, 200), 1);
    CHECK_EQ(input_mailbox_peek(&m).state.lx, 220);
    /* Latest-state only: rapid press/release keeps only the freshest sample. */
    state.buttons = CTRL_BTN_A;
    input_mailbox_put(&m, state, 300);
    state.buttons = 0;
    input_mailbox_put(&m, state, 400);
    state.lx = 20;
    input_mailbox_put(&m, state, 500);
    input_sample_t sample = input_mailbox_peek(&m);
    CHECK_EQ(sample.state.buttons, 0);
    CHECK_EQ(sample.state.lx, 20);
    CHECK_EQ(sample.received_us, 500);
    CHECK_EQ(sample.sequence, 5);
    /* A failed submission does not consume the sample. */
    CHECK_EQ(input_mailbox_peek(&m).sequence, sample.sequence);
    input_mailbox_ack(&m, sample.sequence);
    state.lx = 30;
    CHECK_EQ(input_mailbox_put(&m, state, 600), 0);
    CHECK_EQ(input_mailbox_put(&m, state, 700), 1);
    CHECK_EQ(input_mailbox_peek(&m).state.lx, 30);
    CHECK_EQ(input_mailbox_peek(&m).received_us, 700);
    /* Old BT completion after Xbox reconnect must not consume a new press. */
    input_sample_t old = input_mailbox_peek(&m);
    controller_state_t neutral = {0};
    input_mailbox_disconnect(&m, neutral);
    state.buttons = CTRL_BTN_A;
    input_mailbox_put(&m, state, 9000);
    CHECK(input_mailbox_peek(&m).sequence != old.sequence);
    input_mailbox_ack(&m, old.sequence);
    CHECK_EQ(input_mailbox_peek(&m).state.buttons, CTRL_BTN_A);
    CHECK_EQ(input_mailbox_peek(&m).received_us, 9000);
}

static void test_report_pacing(void)
{
    /* A sample arriving 1 ms after TX must not wait another 7 ms. */
    CHECK(report_schedule_due(1001000, 1000000, 8, true, true, true));
    CHECK(!report_schedule_due(1001000, 1000000, 8, false, true, true));
    CHECK(!report_schedule_due(1001000, 1000000, 8, true, false, true));
    CHECK(!report_schedule_due(1001000, 1000000, 8, true, true, false));
    CHECK(report_schedule_due(1008000, 1000000, 8, false, true, true));
    CHECK(!report_schedule_due(1007999, 1000000, 8, false, true, true));
    report_pacer_t p = {0};
    uint8_t report[49] = {1};
    int64_t now = 1000000;
    for (unsigned i = 0; i < 3; i++) {
        CHECK(report_pacer_due(&p, report, now, false, true, false, 100));
        report_pacer_accepted(&p, report, now);
        now += 8000;
    }
    CHECK(!report_pacer_due(&p, report, now, false, true, false, 100));
    CHECK(report_pacer_due(&p, report, now, true, true, false, 100));
    CHECK(report_pacer_due(&p, report, now, false, true, true, 100));
    CHECK(report_pacer_due(&p, report, now, false, false, false, 100));
    CHECK(!report_pacer_due(&p, report, p.accepted_us + 99999, false, true, false, 100));
    CHECK(report_pacer_due(&p, report, p.accepted_us + 100000, false, true, false, 100));
    report[6] = 220;
    CHECK(report_pacer_due(&p, report, now, false, true, false, 100));
    /* A rejected send must not be cached as delivered by the caller. */
    CHECK(report_pacer_due(&p, report, now + 8000, false, true, false, 100));
    report_pacer_accepted(&p, report, now + 8000);
    CHECK(!report_pacer_due(&p, report, now + 16000, false, true, false, 100));
    /* A rapid press/release with no intermediate send leaves only latest state. */
    input_mailbox_t m = {0};
    controller_state_t state = {0};
    state.buttons = CTRL_BTN_A;
    input_mailbox_put(&m, state, now);
    state.buttons = 0;
    input_mailbox_put(&m, state, now + 1000);
    input_sample_t latest = input_mailbox_peek(&m);
    CHECK_EQ(latest.state.buttons, 0);
    CHECK_EQ(latest.sequence, 2);
    input_mailbox_ack(&m, latest.sequence);
}

int main(void)
{
    CHECK(ps3_setup_input_due(false, 3, 40, 40));
    CHECK(!ps3_setup_input_due(false, 3, 39, 40));
    CHECK(!ps3_setup_input_due(false, 0, 60000, 40));
    CHECK(ps3_setup_input_due(true, 0, 40, 40));
    /* BLE transport discovery: names may arrive only in the scan response;
     * Microsoft data alone must not select arbitrary Microsoft devices. */
    const uint8_t named[] = {5, 9, 'X', 'b', 'o', 'x'};
    const uint8_t shortened[] = {6, 8, 'X', '-', 'B', 'O', 'X'};
    const uint8_t ms[] = {3, 0xff, 6, 0};
    const uint8_t hid[] = {3, 3, 0x12, 0x18};
    const uint8_t other[] = {5, 9, 'M', 'o', 'u', 's'};
    const uint8_t truncated[] = {10, 9, 'X', 'b', 'o', 'x'};
    const uint8_t empty_field[] = {1, 9, 0};
    CHECK(xbox_ble_advertisement_matches(named, sizeof(named), NULL, 0));
    CHECK(xbox_ble_advertisement_matches(shortened, sizeof(shortened), NULL, 0));
    CHECK(xbox_ble_advertisement_matches(ms, sizeof(ms), named, sizeof(named)));
    CHECK(xbox_ble_advertisement_matches(ms, sizeof(ms), hid, sizeof(hid)));
    CHECK(!xbox_ble_advertisement_matches(ms, sizeof(ms), NULL, 0));
    CHECK(!xbox_ble_advertisement_matches(hid, sizeof(hid), NULL, 0));
    CHECK(!xbox_ble_advertisement_matches(other, sizeof(other), NULL, 0));
    CHECK(!xbox_ble_advertisement_matches(truncated, sizeof(truncated), NULL, 0));
    CHECK(!xbox_ble_advertisement_matches(empty_field, sizeof(empty_field), NULL, 0));
    CHECK(!xbox_ble_advertisement_matches(NULL, 0, NULL, 0));
    /* First-time HID setup must survive the old five-second disconnect
     * boundary. Confirmed registrations retain recovery; F4 always wins. */
    CHECK_EQ(ps3_setup_action(false, false, 4999, 5000), PS3_SETUP_WAIT);
    CHECK_EQ(ps3_setup_action(false, false, 5000, 5000), PS3_SETUP_WARN);
    CHECK_EQ(ps3_setup_action(false, false, 60000, 5000), PS3_SETUP_WARN);
    CHECK_EQ(ps3_setup_action(false, true, 4999, 5000), PS3_SETUP_WAIT);
    CHECK_EQ(ps3_setup_action(false, true, 5000, 5000), PS3_SETUP_RETRY);
    CHECK_EQ(ps3_setup_action(true, false, 60000, 5000), PS3_SETUP_WAIT);
    CHECK_EQ(ps3_setup_action(true, true, 60000, 5000), PS3_SETUP_WAIT);
    CHECK_EQ(ps3_setup_action(false, true, 60000, 0), PS3_SETUP_WAIT);
    /* Classic ACL peer selection: accept target always, accept new only
     * without a stored target, replace only an unregistered idle target,
     * and reject foreign hosts during manual/busy/registered states. */
    CHECK_EQ(ps3_peer_action(false, false, false, false, false), PS3_PEER_ACCEPT_NEW);
    CHECK_EQ(ps3_peer_action(false, false, true, true, true), PS3_PEER_ACCEPT_NEW);
    CHECK_EQ(ps3_peer_action(true, true, false, false, false), PS3_PEER_ACCEPT_TARGET);
    CHECK_EQ(ps3_peer_action(true, true, false, true, true), PS3_PEER_ACCEPT_TARGET);
    CHECK_EQ(ps3_peer_action(true, true, true, false, false), PS3_PEER_ACCEPT_TARGET);
    CHECK_EQ(ps3_peer_action(true, false, false, false, false), PS3_PEER_REPLACE_TARGET);
    CHECK_EQ(ps3_peer_action(true, false, true, false, false), PS3_PEER_REJECT);
    CHECK_EQ(ps3_peer_action(true, false, false, true, false), PS3_PEER_REJECT);
    CHECK_EQ(ps3_peer_action(true, false, false, false, true), PS3_PEER_REJECT);
    CHECK_EQ(ps3_peer_action(true, false, true, true, true), PS3_PEER_REJECT);
    /* Setup timeout boundary and shared-radio BLE coexistence policy. */
    CHECK(!ps3_timeout_expired(0, 0));
    CHECK(!ps3_timeout_expired(0, 1));
    CHECK(!ps3_timeout_expired(11999, 12000));
    CHECK(ps3_timeout_expired(12000, 12000));
    CHECK(ps3_timeout_expired(20000, 20000));
    test_report_pacing();
    test_input_mailbox();
    test_xbox_parse();
    test_mapping();
    test_battery_reporting();
    test_ps3_protocol();
    test_generic_button_mapping();
    test_generic_descriptor_layout();
    test_state_machine();
    printf("\nHost tests: %d checks, %d failures\n", g_checks, g_fails);
    if (g_fails != 0) {
        printf("RESULT: FAILED\n");
        return 1;
    }
    printf("RESULT: PASSED\n");
    return 0;
}

#include "ps3_protocol.h"

#include <string.h>

/*
 * Extended SIXAXIS report descriptor.  The canonical SIXAXIS descriptor from
 * the BlueZ SDP cache was used as the base:
 *   - Input report ID 1 (48 bytes, DS3 offsets plus a generic hat in byte 5)
 *   - Output report ID 1 (48 bytes, LEDs/rumble, accepted and ignored)
 *   - Feature reports 0x01, 0x02, 0xEE, 0xEF (expanded to 64 bytes so the
 *     PS3 can request its full 63-byte payload)
 *   - Feature reports 0xF2, 0xF4, 0xF5, 0xF7, 0xF8 (64 bytes each) which the
 *     PS3 uses during connection setup.  The PS3's own DS3 does not advertise
 *     all of these as report IDs, but ESP-IDF's HID device layer validates the
 *     report ID and length against the descriptor before dispatching
 *     GET_REPORT/SET_REPORT, so they must be declared here.
 */
const uint8_t ps3_hid_report_descriptor[] = {
    /* Usage Page (Generic Desktop), Usage (Joystick), Collection (Application) */
    0x05, 0x01, 0x09, 0x04, 0xA1, 0x01,
    /* Physical collection */
    0xA1, 0x02,
    /* Report ID 1 */
    0x85, 0x01,
    /* 1 byte constant */
    0x75, 0x08, 0x95, 0x01, 0x15, 0x00, 0x26, 0xFF, 0x00, 0x81, 0x03,
    /* 19 button bits */
    0x75, 0x01, 0x95, 0x13, 0x15, 0x00, 0x25, 0x01, 0x35, 0x00, 0x45, 0x01,
    0x05, 0x09, 0x19, 0x01, 0x29, 0x13, 0x81, 0x02,
    /* Finish the button byte, then a generic-HID D-pad hat in byte 5.
     * The native DS3 path retains its reserved zero byte here. */
    0x75, 0x01, 0x95, 0x05, 0x06, 0x00, 0xFF, 0x81, 0x03,
    0x05, 0x01, 0x09, 0x39, 0x15, 0x00, 0x25, 0x07,
    0x35, 0x00, 0x46, 0x3B, 0x01, 0x65, 0x14,
    0x75, 0x04, 0x95, 0x01, 0x81, 0x42,
    0x65, 0x00, 0x75, 0x04, 0x95, 0x01, 0x81, 0x03,
    /* 4 stick axes (8-bit) */
    0x15, 0x00, 0x26, 0xFF, 0x00, 0x05, 0x01, 0x09, 0x01, 0xA1, 0x00,
    0x75, 0x08, 0x95, 0x04, 0x35, 0x00, 0x46, 0xFF, 0x00,
    0x09, 0x30, 0x09, 0x31, 0x09, 0x32, 0x09, 0x35, 0x81, 0x02,
    0xC0,
    /* 39 vendor bytes (pressure, battery, motion) */
    0x05, 0x01, 0x75, 0x08, 0x95, 0x27, 0x09, 0x01, 0x81, 0x02,
    /* Output report ID 1: 48 bytes */
    0x75, 0x08, 0x95, 0x30, 0x09, 0x01, 0x91, 0x02,
    /* Feature report ID 1: 64 bytes */
    0x75, 0x08, 0x95, 0x40, 0x09, 0x01, 0xB1, 0x02,
    /* End physical collection */
    0xC0,

    /* Additional feature reports, 64 bytes each */
    0x85, 0x02, 0x75, 0x08, 0x95, 0x40, 0x09, 0x01, 0xB1, 0x02,
    0x85, 0xF2, 0x75, 0x08, 0x95, 0x40, 0x09, 0x01, 0xB1, 0x02,
    0x85, 0xF4, 0x75, 0x08, 0x95, 0x40, 0x09, 0x01, 0xB1, 0x02,
    0x85, 0xF5, 0x75, 0x08, 0x95, 0x40, 0x09, 0x01, 0xB1, 0x02,
    0x85, 0xF7, 0x75, 0x08, 0x95, 0x40, 0x09, 0x01, 0xB1, 0x02,
    0x85, 0xF8, 0x75, 0x08, 0x95, 0x40, 0x09, 0x01, 0xB1, 0x02,
    0x85, 0xEE, 0x75, 0x08, 0x95, 0x40, 0x09, 0x01, 0xB1, 0x02,
    0x85, 0xEF, 0x75, 0x08, 0x95, 0x40, 0x09, 0x01, 0xB1, 0x02,
    /* End application collection */
    0xC0,
};
const size_t ps3_hid_report_descriptor_len = sizeof(ps3_hid_report_descriptor);

/* Capabilities payload for feature report 0x01 (after report ID). */
static const uint8_t PS3_CAPS_PAYLOAD[63] = {
    0x01, 0x04, 0x00, 0x08, 0x0C, 0x01, 0x02,
    0x18, 0x18, 0x18, 0x18, 0x09, 0x0A, 0x10, 0x11,
    0x12, 0x13, 0x00, 0x00, 0x00, 0x00, 0x04, 0x00,
    0x02, 0x02, 0x02, 0x02, 0x00, 0x00, 0x00, 0x04,
    0x04, 0x04, 0x04, 0x00, 0x00, 0x04, 0x00, 0x01,
    0x02, 0x07, 0x00, 0x17, 0x00, 0x00, 0x00, 0x00,
    0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00,
    0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00,
};

/* Feature report 0x02 (pairing/calibration block), 63 bytes after ID. */
static const uint8_t PS3_REPORT02_PAYLOAD[63] = {
    0x01, 0x04, 0x00, 0x08, 0x0C, 0x01, 0x02,
    0x18, 0x18, 0x18, 0x18, 0x09, 0x0A, 0x10, 0x11,
    0x12, 0x13, 0x00, 0x00, 0x00, 0x00, 0x04, 0x00,
    0x02, 0x02, 0x02, 0x02, 0x00, 0x00, 0x00, 0x04,
    0x04, 0x04, 0x04, 0x00, 0x00, 0x04, 0x00, 0x01,
    0x02, 0x07, 0x00, 0x17, 0x00, 0x00, 0x00, 0x00,
    0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00,
    0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00,
};

/* Report 0xEF calibration payloads (63 bytes each after the report ID). */
static const uint8_t PS3_EF_A0_PAYLOAD[63] = {
    0xEF, 0x04, 0x00, 0x08, 0x03, 0x01, 0xA0, 0x00,
    0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00,
    0x01, 0xFD, 0x01, 0x8C, 0x02, 0x00, 0x01, 0x8E,
    0x01, 0xFE, 0x01, 0x8B, 0x02, 0x00, 0x00, 0x7B,
    0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00,
    0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x05,
    0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00,
    0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00,
};

static const uint8_t PS3_EF_B0_PAYLOAD[63] = {
    0xEF, 0x04, 0x00, 0x08, 0x03, 0x01, 0xB0, 0x00,
    0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00,
    0x02, 0x6C, 0x02, 0x6F, 0x00, 0x00, 0x00, 0x00,
    0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00,
    0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00,
    0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x05,
    0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00,
    0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00,
};

static const uint8_t PS3_F7_PAYLOAD[11] = {
    0x00, 0x02, 0xEC, 0x02, 0xD4, 0x01, 0x05, 0xFF, 0x14, 0x33, 0x00,
};

static const uint8_t PS3_F8_PAYLOAD[4] = {
    0x01, 0x00, 0x00, 0x00,
};

void ps3_protocol_init(ps3_protocol_ctx_t *ctx, const uint8_t local_mac[6])
{
    if (!ctx) {
        return;
    }
    memset(ctx, 0, sizeof(*ctx));
    if (local_mac) {
        memcpy(ctx->local_mac, local_mac, 6);
    }
    ctx->ef_selector = 0xA0;
}

void ps3_protocol_build_input_report(const controller_state_t *state,
                                     uint8_t out[PS3_INPUT_REPORT_LEN])
{
    uint8_t r[PS3_INPUT_REPORT_LEN];
    memset(r, 0, sizeof(r));

    r[0] = 0x01; /* Report ID */
    r[1] = 0x00;

    uint32_t b = state ? state->buttons : 0;

    /* Byte 2: Select, L3, R3, Start, D-pad up/right/down/left */
    uint8_t btn1 = 0;
    if (b & CTRL_BTN_VIEW)       btn1 |= 0x01;
    if (b & CTRL_BTN_L3)         btn1 |= 0x02;
    if (b & CTRL_BTN_R3)         btn1 |= 0x04;
    if (b & CTRL_BTN_MENU)       btn1 |= 0x08;
    if (b & CTRL_BTN_DPAD_UP)    btn1 |= 0x10;
    if (b & CTRL_BTN_DPAD_RIGHT) btn1 |= 0x20;
    if (b & CTRL_BTN_DPAD_DOWN)  btn1 |= 0x40;
    if (b & CTRL_BTN_DPAD_LEFT)  btn1 |= 0x80;
    r[2] = btn1;

    /* Byte 3: L2, R2, L1, R1, Triangle, Circle, Cross, Square */
    uint8_t btn2 = 0;
    if (b & CTRL_BTN_LT) btn2 |= 0x01;
    if (b & CTRL_BTN_RT) btn2 |= 0x02;
    if (b & CTRL_BTN_LB) btn2 |= 0x04;
    if (b & CTRL_BTN_RB) btn2 |= 0x08;
    if (b & CTRL_BTN_Y)  btn2 |= 0x10; /* Triangle */
    if (b & CTRL_BTN_B)  btn2 |= 0x20; /* Circle   */
    if (b & CTRL_BTN_A)  btn2 |= 0x40; /* Cross    */
    if (b & CTRL_BTN_X)  btn2 |= 0x80; /* Square   */
    r[3] = btn2;

    /* Byte 4: PS button */
    r[4] = (b & CTRL_BTN_GUIDE) ? 0x01 : 0x00;

    /* Bytes 6..9: sticks */
    r[6] = state ? state->lx : 128;
    r[7] = state ? state->ly : 128;
    r[8] = state ? state->rx : 128;
    r[9] = state ? state->ry : 128;

    /* Bytes 14..17: D-pad pressure (Up, Right, Down, Left) */
    r[14] = (b & CTRL_BTN_DPAD_UP)    ? 0xFF : 0x00;
    r[15] = (b & CTRL_BTN_DPAD_RIGHT) ? 0xFF : 0x00;
    r[16] = (b & CTRL_BTN_DPAD_DOWN)  ? 0xFF : 0x00;
    r[17] = (b & CTRL_BTN_DPAD_LEFT)  ? 0xFF : 0x00;

    /* Bytes 18..25: analog button pressures */
    r[18] = state ? state->lt : 0; /* L2 */
    r[19] = state ? state->rt : 0; /* R2 */
    r[20] = (b & CTRL_BTN_LB) ? 0xFF : 0x00; /* L1 */
    r[21] = (b & CTRL_BTN_RB) ? 0xFF : 0x00; /* R1 */
    r[22] = (b & CTRL_BTN_Y)  ? 0xFF : 0x00; /* Triangle */
    r[23] = (b & CTRL_BTN_B)  ? 0xFF : 0x00; /* Circle */
    r[24] = (b & CTRL_BTN_A)  ? 0xFF : 0x00; /* Cross */
    r[25] = (b & CTRL_BTN_X)  ? 0xFF : 0x00; /* Square */

    /* Byte 29: 0x03 = unplugged (BT); byte 30: battery status */
    r[29] = 0x03;
    r[30] = state ? state->battery_status : 0; /* no fabricated full charge */
    /* Byte 31: 0x16 = BT connection */
    r[31] = 0x16;

    /* Fixed bytes observed from a real BT-connected DS3 */
    r[36] = 0x33;
    r[37] = 0x04;
    r[38] = 0x77;
    r[39] = 0x01;
    r[40] = 0xDE;
    r[41] = 0x02; r[42] = 0x35; /* accel X */
    r[43] = 0x02; r[44] = 0x08; /* accel Y */
    r[45] = 0x01; r[46] = 0x94; /* accel Z */
    r[47] = 0x00; r[48] = 0x02; /* gyro Z */

    memcpy(out, r, sizeof(r));
}

void ps3_protocol_build_generic_input_report(const controller_state_t *state,
                                             uint8_t out[PS3_INPUT_REPORT_LEN])
{
    /* Generic PS3 HID button numbering differs from Sony's native wire
     * layout. In particular native L3/R3 bits mean Cross/Circle here.
     * Keep axes and report size identical, and use the advertised hat. */
    ps3_protocol_build_input_report(state, out);
    const uint32_t b = state ? state->buttons : 0;
    const uint32_t order[] = {
        CTRL_BTN_X, CTRL_BTN_A, CTRL_BTN_B, CTRL_BTN_Y,
        CTRL_BTN_LB, CTRL_BTN_RB, CTRL_BTN_LT, CTRL_BTN_RT,
        CTRL_BTN_VIEW, CTRL_BTN_MENU, CTRL_BTN_L3, CTRL_BTN_R3,
        CTRL_BTN_GUIDE,
    };
    uint16_t buttons = 0;
    for (size_t i = 0; i < sizeof(order) / sizeof(order[0]); ++i) {
        if (b & order[i]) buttons |= (uint16_t)(1u << i);
    }
    out[2] = (uint8_t)buttons;
    out[3] = (uint8_t)(buttons >> 8);
    out[4] = 0;
    /* Bridge generic-wire version, in opaque vendor bytes. The PS3 plugin
     * uses this tag to avoid interpreting a post-F4 native Sony report as
     * generic button numbering (where byte 3 bit 4 is Guide). */
    out[26] = 0x58; /* X */
    out[27] = 0x42; /* B */
    out[28] = 1;
    const uint32_t dpad = b & (CTRL_BTN_DPAD_UP | CTRL_BTN_DPAD_RIGHT |
                               CTRL_BTN_DPAD_DOWN | CTRL_BTN_DPAD_LEFT);
    switch (dpad) {
    case CTRL_BTN_DPAD_UP: out[5] = 0; break;
    case CTRL_BTN_DPAD_UP | CTRL_BTN_DPAD_RIGHT: out[5] = 1; break;
    case CTRL_BTN_DPAD_RIGHT: out[5] = 2; break;
    case CTRL_BTN_DPAD_RIGHT | CTRL_BTN_DPAD_DOWN: out[5] = 3; break;
    case CTRL_BTN_DPAD_DOWN: out[5] = 4; break;
    case CTRL_BTN_DPAD_DOWN | CTRL_BTN_DPAD_LEFT: out[5] = 5; break;
    case CTRL_BTN_DPAD_LEFT: out[5] = 6; break;
    case CTRL_BTN_DPAD_LEFT | CTRL_BTN_DPAD_UP: out[5] = 7; break;
    default: out[5] = 8; break; /* null/neutral, including opposing directions */
    }
}

size_t ps3_protocol_build_feature_report(const ps3_protocol_ctx_t *ctx,
                                         uint8_t report_id,
                                         uint8_t *out, size_t out_cap)
{
    if (!out) {
        return 0;
    }

    switch (report_id) {
    case PS3_FEATURE_CAPABILITIES:
        if (out_cap < sizeof(PS3_CAPS_PAYLOAD)) return 0;
        memcpy(out, PS3_CAPS_PAYLOAD, sizeof(PS3_CAPS_PAYLOAD));
        return sizeof(PS3_CAPS_PAYLOAD);

    case PS3_FEATURE_PAIRING:
        if (out_cap < sizeof(PS3_REPORT02_PAYLOAD)) return 0;
        memcpy(out, PS3_REPORT02_PAYLOAD, sizeof(PS3_REPORT02_PAYLOAD));
        return sizeof(PS3_REPORT02_PAYLOAD);

    case PS3_FEATURE_CALIBRATION: {
        const uint8_t *src = (ctx && ctx->ef_selector == 0xB0) ? PS3_EF_B0_PAYLOAD : PS3_EF_A0_PAYLOAD;
        if (out_cap < sizeof(PS3_EF_A0_PAYLOAD)) return 0;
        memcpy(out, src, sizeof(PS3_EF_A0_PAYLOAD));
        return sizeof(PS3_EF_A0_PAYLOAD);
    }

    case PS3_FEATURE_MAC: {
        /* FF FF 00 <local_mac[0..5]> 00 03 50 81 D8 01 8A 13 */
        static const uint8_t tail[8] = { 0x00, 0x03, 0x50, 0x81, 0xD8, 0x01, 0x8A, 0x13 };
        if (out_cap < 17) return 0;
        out[0] = 0xFF;
        out[1] = 0xFF;
        out[2] = 0x00;
        if (ctx) {
            memcpy(&out[3], ctx->local_mac, 6);
        } else {
            memset(&out[3], 0, 6);
        }
        memcpy(&out[9], tail, sizeof(tail));
        return 17;
    }

    case PS3_FEATURE_HOST_MAC: {
        /* 01 <host_mac[0..5]>; returns local MAC if host MAC unknown. */
        if (out_cap < 7) return 0;
        out[0] = 0x01;
        if (ctx && ctx->host_mac_valid) {
            memcpy(&out[1], ctx->host_mac, 6);
        } else if (ctx) {
            memcpy(&out[1], ctx->local_mac, 6);
        } else {
            memset(&out[1], 0, 6);
        }
        return 7;
    }

    case PS3_FEATURE_CALIB_F7:
        if (out_cap < sizeof(PS3_F7_PAYLOAD)) return 0;
        memcpy(out, PS3_F7_PAYLOAD, sizeof(PS3_F7_PAYLOAD));
        return sizeof(PS3_F7_PAYLOAD);

    case PS3_FEATURE_STATUS:
        if (out_cap < sizeof(PS3_F8_PAYLOAD)) return 0;
        memcpy(out, PS3_F8_PAYLOAD, sizeof(PS3_F8_PAYLOAD));
        return sizeof(PS3_F8_PAYLOAD);

    case PS3_FEATURE_CONFIG_EE:
        /* Unused on a real DS3 in the captured traffic; return zero block. */
        if (out_cap < 63) return 0;
        memset(out, 0, 63);
        out[0] = 0xEE;
        return 63;

    default:
        return 0;
    }
}

bool ps3_protocol_handle_set_report(ps3_protocol_ctx_t *ctx,
                                    uint8_t report_id,
                                    const uint8_t *data, size_t len)
{
    if (!ctx) {
        return false;
    }
    ctx->set_report_count++;

    switch (report_id) {
    case PS3_FEATURE_ENABLE:
        /* F4 enables input reporting (the PS3 sends this once HID is set up). */
        ctx->enabled = true;
        ctx->enable_count++;
        return true;

    case PS3_FEATURE_CALIBRATION:
        /* Payload: 04 00 08 03 01 <selector> ... ; selector 0xA0 or 0xB0. */
        if (data && len >= 7) {
            uint8_t sel = data[6];
            if (sel == 0xA0 || sel == 0xB0) {
                ctx->ef_selector = sel;
            } else if (data[5] == 0xA0 || data[5] == 0xB0) {
                /* Tolerate an off-by-one layout from some stacks. */
                ctx->ef_selector = data[5];
            }
        }
        return true;

    case PS3_FEATURE_HOST_MAC:
        /* Payload variants: 01 <mac[6]> or 01 00 <mac[6]>. */
        if (data && len >= 7) {
            if (len >= 8 && data[1] == 0x00 && data[0] == 0x01) {
                memcpy(ctx->host_mac, &data[2], 6);
                ctx->host_mac_valid = true;
            } else if (data[0] == 0x01) {
                memcpy(ctx->host_mac, &data[1], 6);
                ctx->host_mac_valid = true;
            } else {
                memcpy(ctx->host_mac, &data[1], 6);
                ctx->host_mac_valid = true;
            }
        }
        return true;

    case PS3_FEATURE_MAC:
    case PS3_FEATURE_PAIRING:
    case PS3_FEATURE_CALIB_F7:
    case PS3_FEATURE_STATUS:
    case PS3_FEATURE_CONFIG_EE:
    case PS3_FEATURE_CAPABILITIES:
        return true;

    default:
        return false;
    }
}

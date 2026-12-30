#include "xbox_hid_parse.h"

#include <string.h>

static uint16_t rd_u16_le(const uint8_t *p)
{
    return (uint16_t)((uint16_t)p[0] | ((uint16_t)p[1] << 8));
}

bool xbox_apply_battery_percent(xbox_raw_state_t *state, uint8_t percent)
{
    if (!state || percent > 100) return false;
    state->battery_valid = true;
    state->battery_online = true;
    state->battery_percent = percent;
    state->battery_percent_exact = true;
    state->battery_capacity = percent <= 10 ? 0 : percent <= 40 ? 1 : percent <= 70 ? 2 : 3;
    /* BAS does not report power source/charging; retain only known HID data. */
    return true;
}

uint32_t xbox_dpad_hat_to_buttons(uint8_t hat)
{
    switch (hat & 0x0Fu) {
    case 1: return CTRL_BTN_DPAD_UP;
    case 2: return CTRL_BTN_DPAD_UP | CTRL_BTN_DPAD_RIGHT;
    case 3: return CTRL_BTN_DPAD_RIGHT;
    case 4: return CTRL_BTN_DPAD_RIGHT | CTRL_BTN_DPAD_DOWN;
    case 5: return CTRL_BTN_DPAD_DOWN;
    case 6: return CTRL_BTN_DPAD_DOWN | CTRL_BTN_DPAD_LEFT;
    case 7: return CTRL_BTN_DPAD_LEFT;
    case 8: return CTRL_BTN_DPAD_LEFT | CTRL_BTN_DPAD_UP;
    default: return 0;
    }
}

void xbox_raw_state_reset(xbox_raw_state_t *state)
{
    if (!state) {
        return;
    }
    memset(state, 0, sizeof(*state));
    state->lx = 32768;
    state->ly = 32768;
    state->rx = 32768;
    state->ry = 32768;
}

xbox_parse_result_t xbox_hid_parse_report(uint8_t report_id, const uint8_t *data,
                                          size_t len, xbox_raw_state_t *state)
{
    if (!state || (!data && len > 0)) {
        return XBOX_PARSE_BAD_ARG;
    }

    switch (report_id) {
    case XBOX_REPORT_ID_INPUT: {
        /*
         * Bluetooth report ID 1 payload layout (little endian), matching the
         * layouts used by SDL_hidapi_xboxone.c:
         *   [0..1]  left stick X  (0..65535)
         *   [2..3]  left stick Y
         *   [4..5]  right stick X
         *   [6..7]  right stick Y
         *   [8..9]  left trigger  (10-bit, mask 0x03FF)
         *   [10..11] right trigger (10-bit, mask 0x03FF)
         *   [12]    D-pad hat (low nibble, 0 = neutral, 1..8 clockwise)
         *
         * Button bytes depend on the payload length:
         *  - Legacy 15-byte payload (16-byte packet incl. report ID, firmware
         *    such as 3.1.1221):
         *      [13] A B X Y LB RB View Menu
         *      [14] L3 R3 (other bits unused)
         *  - Newer 16+ byte payload (17+ byte packet incl. report ID, firmware
         *    4.8/5.x):
         *      [13] A B - X Y - LB RB
         *      [14] - View Menu Guide L3 R3
         *      [15] bit0 View/Back (Xbox One S/Elite) or Share (Series X)
         */
        if (len < XBOX_INPUT_MIN_LEN) {
            return XBOX_PARSE_SHORT;
        }

        uint32_t buttons = 0;
        if (state->guide) {
            buttons |= CTRL_BTN_GUIDE;
        }

        state->lx = rd_u16_le(&data[0]);
        state->ly = rd_u16_le(&data[2]);
        state->rx = rd_u16_le(&data[4]);
        state->ry = rd_u16_le(&data[6]);
        state->lt_raw = rd_u16_le(&data[8]) & 0x03FFu;
        state->rt_raw = rd_u16_le(&data[10]) & 0x03FFu;
        state->dpad_hat = data[12] & 0x0Fu;
        buttons |= xbox_dpad_hat_to_buttons(state->dpad_hat);

        uint8_t b13 = data[13];
        if (len <= 15) {
            /* Legacy Xbox One S Bluetooth layout. */
            if (b13 & 0x01u) buttons |= CTRL_BTN_A;
            if (b13 & 0x02u) buttons |= CTRL_BTN_B;
            if (b13 & 0x04u) buttons |= CTRL_BTN_X;
            if (b13 & 0x08u) buttons |= CTRL_BTN_Y;
            if (b13 & 0x10u) buttons |= CTRL_BTN_LB;
            if (b13 & 0x20u) buttons |= CTRL_BTN_RB;
            if (b13 & 0x40u) buttons |= CTRL_BTN_VIEW;
            if (b13 & 0x80u) buttons |= CTRL_BTN_MENU;

            if (len >= 15) {
                uint8_t b14 = data[14];
                if (b14 & 0x01u) buttons |= CTRL_BTN_L3;
                if (b14 & 0x02u) buttons |= CTRL_BTN_R3;
            }
        } else {
            /* Newer firmware layout (17+ byte packet incl. report ID). */
            if (b13 & 0x01u) buttons |= CTRL_BTN_A;
            if (b13 & 0x02u) buttons |= CTRL_BTN_B;
            if (b13 & 0x08u) buttons |= CTRL_BTN_X;
            if (b13 & 0x10u) buttons |= CTRL_BTN_Y;
            if (b13 & 0x40u) buttons |= CTRL_BTN_LB;
            if (b13 & 0x80u) buttons |= CTRL_BTN_RB;

            uint8_t b14 = data[14];
            if (b14 & 0x04u) buttons |= CTRL_BTN_VIEW;
            if (b14 & 0x08u) buttons |= CTRL_BTN_MENU;
            if (b14 & 0x10u) buttons |= CTRL_BTN_GUIDE;
            if (b14 & 0x20u) buttons |= CTRL_BTN_L3;
            if (b14 & 0x40u) buttons |= CTRL_BTN_R3;

            /* Older 17-byte packets carry Back/View here; Series X carries
             * Share here.  For the Xbox One S target this is View. */
            if (data[15] & 0x01u) buttons |= CTRL_BTN_VIEW;
            /* Newer 18+ byte reports append the Share button in byte 16. */
            if (len >= 17 && (data[16] & 0x01u)) {
                buttons |= CTRL_BTN_SHARE;
            }
        }

        state->buttons = buttons;
        state->valid = true;
        return XBOX_PARSE_OK;
    }

    case XBOX_REPORT_ID_GUIDE: {
        if (len < 1) {
            return XBOX_PARSE_SHORT;
        }
        state->guide = (data[0] & 0x01u) != 0;
        if (state->guide) {
            state->buttons |= CTRL_BTN_GUIDE;
        } else {
            state->buttons &= ~CTRL_BTN_GUIDE;
        }
        return XBOX_PARSE_IGNORED;
    }

    case XBOX_REPORT_ID_BATTERY: {
        if (len < 1) {
            return XBOX_PARSE_SHORT;
        }
        uint8_t flags = data[0];
        /* Matches SDL's HandleBatteryState: bits 1..0 capacity 0..3,
         * bits 3..2 == 0 means powered/charging on USB. */
        state->battery_capacity = flags & 0x03u;
        /* Coarse Xbox levels, matching SDL/GameInput; not measured percent. */
        static const uint8_t estimate[] = {10, 40, 70, 100};
        state->battery_percent = estimate[state->battery_capacity];
        state->battery_percent_exact = false;
        state->battery_power_known = true;
        state->battery_charging = ((flags & 0x0Cu) == 0);
        state->battery_online = true;
        state->battery_valid = true;
        return XBOX_PARSE_IGNORED;
    }

    default:
        return XBOX_PARSE_IGNORED;
    }
}

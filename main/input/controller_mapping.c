#include "controller_mapping.h"

void controller_mapping_default_config(controller_mapping_config_t *cfg)
{
    if (!cfg) return;
    cfg->trigger_threshold = 24;
    cfg->swap_triggers = false;
}

uint8_t controller_map_axis(uint16_t raw)
{
    /* Preserve the high eight bits. No deadzone, curve, smoothing, snapping,
     * saturation adjustment, or axis swapping; PS3 HID has 8-bit axes. */
    return (uint8_t)(raw >> 8);
}

uint8_t controller_map_trigger(uint16_t raw_10bit)
{
    if (raw_10bit > 1023u) {
        raw_10bit = 1023u;
    }
    return (uint8_t)(((uint32_t)raw_10bit * 255u + 511u) / 1023u);
}

void controller_map_state(const xbox_raw_state_t *raw,
                          const controller_mapping_config_t *cfg,
                          controller_state_t *out)
{
    if (!raw || !cfg || !out) {
        return;
    }

    const controller_mapping_config_t *c = cfg;
    uint16_t lt = raw->lt_raw, rt = raw->rt_raw;

    if (c->swap_triggers) {
        uint16_t t = lt; lt = rt; rt = t;
    }

    out->lx = controller_map_axis(raw->lx);
    out->ly = controller_map_axis(raw->ly);
    out->rx = controller_map_axis(raw->rx);
    out->ry = controller_map_axis(raw->ry);
    out->lt = controller_map_trigger(lt);
    out->rt = controller_map_trigger(rt);

    uint32_t buttons = raw->buttons;
    if (raw->guide) {
        buttons |= CTRL_BTN_GUIDE;
    }

    /* Trigger digital buttons are generated from the mapped analog level. */
    if (out->lt >= c->trigger_threshold) {
        buttons |= CTRL_BTN_LT;
    } else {
        buttons &= ~CTRL_BTN_LT;
    }
    if (out->rt >= c->trigger_threshold) {
        buttons |= CTRL_BTN_RT;
    } else {
        buttons &= ~CTRL_BTN_RT;
    }

    out->buttons = buttons;
    out->battery_status = 0;
    if (raw->battery_valid) {
        if (raw->battery_power_known && raw->battery_charging) {
            out->battery_status = raw->battery_percent == 100 ? 0xEF : 0xEE;
        } else {
            uint8_t percent = raw->battery_percent;
            out->battery_status = percent == 0 ? 0 : percent <= 10 ? 1 :
                                  percent <= 25 ? 2 : percent <= 50 ? 3 :
                                  percent <= 75 ? 4 : 5;
        }
    }
}

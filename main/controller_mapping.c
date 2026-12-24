#include "controller_mapping.h"

#include <string.h>

#define AXIS_CENTER 32767
#define AXIS_RADIUS 32767

void controller_mapping_default_config(controller_mapping_config_t *cfg)
{
    if (!cfg) {
        return;
    }
    cfg->deadzone_percent = 10;
    cfg->trigger_threshold = 24;
    cfg->swap_sticks = false;
    cfg->swap_triggers = false;
}

uint8_t controller_map_axis(uint16_t raw, uint8_t deadzone_percent)
{
    if (deadzone_percent > 40) {
        deadzone_percent = 40;
    }

    int32_t x = (int32_t)raw - AXIS_CENTER;
    if (x > AXIS_RADIUS) {
        x = AXIS_RADIUS;
    } else if (x < -AXIS_RADIUS) {
        x = -AXIS_RADIUS;
    }

    int32_t dz = ((int32_t)deadzone_percent * AXIS_RADIUS + 50) / 100;
    int32_t ax = (x < 0) ? -x : x;
    if (ax <= dz) {
        return 128;
    }

    int32_t span = AXIS_RADIUS - dz;
    if (span <= 0) {
        return 128;
    }

    int32_t mag = ((ax - dz) * 128 + span / 2) / span;
    if (mag > 128) {
        mag = 128;
    }

    int32_t out = (x > 0) ? (128 + mag) : (128 - mag);
    if (out < 0) {
        out = 0;
    } else if (out > 255) {
        out = 255;
    }
    return (uint8_t)out;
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

    controller_mapping_config_t def;
    const controller_mapping_config_t *c = cfg;
    if (c->deadzone_percent > 40) {
        def = *cfg;
        def.deadzone_percent = 40;
        c = &def;
    }

    uint16_t lx = raw->lx, ly = raw->ly, rx = raw->rx, ry = raw->ry;
    uint16_t lt = raw->lt_raw, rt = raw->rt_raw;

    if (c->swap_sticks) {
        uint16_t t;
        t = lx; lx = rx; rx = t;
        t = ly; ly = ry; ry = t;
    }
    if (c->swap_triggers) {
        uint16_t t = lt; lt = rt; rt = t;
    }

    out->lx = controller_map_axis(lx, c->deadzone_percent);
    out->ly = controller_map_axis(ly, c->deadzone_percent);
    out->rx = controller_map_axis(rx, c->deadzone_percent);
    out->ry = controller_map_axis(ry, c->deadzone_percent);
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
}

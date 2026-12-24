#include "display_gfx.h"

#include <ctype.h>
#include <string.h>

/* 5x7 pixel font, rows top-to-bottom, bit 4 = leftmost column.
 * Covers ASCII 32 (' ') through 95 ('_'); lowercase is folded to uppercase. */
static const uint8_t s_font5x7[64][7] = {
    {0x00,0x00,0x00,0x00,0x00,0x00,0x00}, /*   */
    {0x04,0x04,0x04,0x04,0x04,0x00,0x04}, /* ! */
    {0x0A,0x0A,0x00,0x00,0x00,0x00,0x00}, /* " */
    {0x0A,0x0A,0x1F,0x0A,0x1F,0x0A,0x0A}, /* # */
    {0x04,0x0F,0x14,0x0E,0x05,0x1E,0x04}, /* $ */
    {0x18,0x19,0x02,0x04,0x08,0x13,0x03}, /* % */
    {0x0C,0x12,0x14,0x08,0x15,0x12,0x0D}, /* & */
    {0x04,0x04,0x08,0x00,0x00,0x00,0x00}, /* ' */
    {0x02,0x04,0x08,0x08,0x08,0x04,0x02}, /* ( */
    {0x08,0x04,0x02,0x02,0x02,0x04,0x08}, /* ) */
    {0x00,0x04,0x15,0x0E,0x15,0x04,0x00}, /* * */
    {0x00,0x04,0x04,0x1F,0x04,0x04,0x00}, /* + */
    {0x00,0x00,0x00,0x00,0x04,0x04,0x08}, /* , */
    {0x00,0x00,0x00,0x1F,0x00,0x00,0x00}, /* - */
    {0x00,0x00,0x00,0x00,0x00,0x0C,0x0C}, /* . */
    {0x01,0x02,0x02,0x04,0x08,0x08,0x10}, /* / */
    {0x0E,0x11,0x13,0x15,0x19,0x11,0x0E}, /* 0 */
    {0x04,0x0C,0x04,0x04,0x04,0x04,0x0E}, /* 1 */
    {0x0E,0x11,0x01,0x02,0x04,0x08,0x1F}, /* 2 */
    {0x1F,0x02,0x04,0x02,0x01,0x11,0x0E}, /* 3 */
    {0x02,0x06,0x0A,0x12,0x1F,0x02,0x02}, /* 4 */
    {0x1F,0x10,0x1E,0x01,0x01,0x11,0x0E}, /* 5 */
    {0x06,0x08,0x10,0x1E,0x11,0x11,0x0E}, /* 6 */
    {0x1F,0x01,0x02,0x04,0x08,0x08,0x08}, /* 7 */
    {0x0E,0x11,0x11,0x0E,0x11,0x11,0x0E}, /* 8 */
    {0x0E,0x11,0x11,0x0F,0x01,0x02,0x0C}, /* 9 */
    {0x00,0x0C,0x0C,0x00,0x0C,0x0C,0x00}, /* : */
    {0x00,0x04,0x04,0x00,0x04,0x04,0x08}, /* ; */
    {0x02,0x04,0x08,0x10,0x08,0x04,0x02}, /* < */
    {0x00,0x00,0x1F,0x00,0x1F,0x00,0x00}, /* = */
    {0x08,0x04,0x02,0x01,0x02,0x04,0x08}, /* > */
    {0x0E,0x11,0x01,0x02,0x04,0x00,0x04}, /* ? */
    {0x0E,0x11,0x17,0x15,0x17,0x10,0x0E}, /* @ */
    {0x0E,0x11,0x11,0x1F,0x11,0x11,0x11}, /* A */
    {0x1E,0x11,0x11,0x1E,0x11,0x11,0x1E}, /* B */
    {0x0E,0x11,0x10,0x10,0x10,0x11,0x0E}, /* C */
    {0x1C,0x12,0x11,0x11,0x11,0x12,0x1C}, /* D */
    {0x1F,0x10,0x10,0x1E,0x10,0x10,0x1F}, /* E */
    {0x1F,0x10,0x10,0x1E,0x10,0x10,0x10}, /* F */
    {0x0E,0x11,0x10,0x17,0x11,0x11,0x0F}, /* G */
    {0x11,0x11,0x11,0x1F,0x11,0x11,0x11}, /* H */
    {0x0E,0x04,0x04,0x04,0x04,0x04,0x0E}, /* I */
    {0x07,0x02,0x02,0x02,0x02,0x12,0x0C}, /* J */
    {0x11,0x12,0x14,0x18,0x14,0x12,0x11}, /* K */
    {0x10,0x10,0x10,0x10,0x10,0x10,0x1F}, /* L */
    {0x11,0x1B,0x15,0x15,0x11,0x11,0x11}, /* M */
    {0x11,0x19,0x15,0x13,0x11,0x11,0x11}, /* N */
    {0x0E,0x11,0x11,0x11,0x11,0x11,0x0E}, /* O */
    {0x1E,0x11,0x11,0x1E,0x10,0x10,0x10}, /* P */
    {0x0E,0x11,0x11,0x11,0x15,0x12,0x0D}, /* Q */
    {0x1E,0x11,0x11,0x1E,0x14,0x12,0x11}, /* R */
    {0x0F,0x10,0x10,0x0E,0x01,0x01,0x1E}, /* S */
    {0x1F,0x04,0x04,0x04,0x04,0x04,0x04}, /* T */
    {0x11,0x11,0x11,0x11,0x11,0x11,0x0E}, /* U */
    {0x11,0x11,0x11,0x11,0x11,0x0A,0x04}, /* V */
    {0x11,0x11,0x11,0x15,0x15,0x15,0x0A}, /* W */
    {0x11,0x11,0x0A,0x04,0x0A,0x11,0x11}, /* X */
    {0x11,0x11,0x0A,0x04,0x04,0x04,0x04}, /* Y */
    {0x1F,0x01,0x02,0x04,0x08,0x10,0x1F}, /* Z */
    {0x0E,0x08,0x08,0x08,0x08,0x08,0x0E}, /* [ */
    {0x10,0x08,0x08,0x04,0x02,0x02,0x01}, /* \ */
    {0x0E,0x02,0x02,0x02,0x02,0x02,0x0E}, /* ] */
    {0x04,0x0A,0x11,0x00,0x00,0x00,0x00}, /* ^ */
    {0x00,0x00,0x00,0x00,0x00,0x00,0x1F}, /* _ */
};

void gfx_clear(display_canvas_t *c)
{
    if (c) memset(c->fb, 0, sizeof(c->fb));
}

void gfx_pixel(display_canvas_t *c, int x, int y, bool on)
{
    if (!c || x < 0 || x >= DISPLAY_WIDTH || y < 0 || y >= DISPLAY_HEIGHT) {
        return;
    }
    uint8_t mask = (uint8_t)(1u << (y & 7));
    uint8_t *p = &c->fb[(y >> 3) * DISPLAY_WIDTH + x];
    if (on) *p |= mask;
    else *p &= (uint8_t)~mask;
}

bool gfx_get_pixel(const display_canvas_t *c, int x, int y)
{
    if (!c || x < 0 || x >= DISPLAY_WIDTH || y < 0 || y >= DISPLAY_HEIGHT) {
        return false;
    }
    return (c->fb[(y >> 3) * DISPLAY_WIDTH + x] & (uint8_t)(1u << (y & 7))) != 0;
}

void gfx_hline(display_canvas_t *c, int x, int y, int w, bool on)
{
    for (int i = 0; i < w; i++) gfx_pixel(c, x + i, y, on);
}

void gfx_vline(display_canvas_t *c, int x, int y, int h, bool on)
{
    for (int i = 0; i < h; i++) gfx_pixel(c, x, y + i, on);
}

void gfx_fill_rect(display_canvas_t *c, int x, int y, int w, int h, bool on)
{
    for (int j = 0; j < h; j++) {
        for (int i = 0; i < w; i++) {
            gfx_pixel(c, x + i, y + j, on);
        }
    }
}

void gfx_rect(display_canvas_t *c, int x, int y, int w, int h, bool on)
{
    if (w <= 0 || h <= 0) return;
    gfx_hline(c, x, y, w, on);
    gfx_hline(c, x, y + h - 1, w, on);
    gfx_vline(c, x, y, h, on);
    gfx_vline(c, x + w - 1, y, h, on);
}

void gfx_line(display_canvas_t *c, int x0, int y0, int x1, int y1, bool on)
{
    int dx = x1 - x0;
    int dy = y1 - y0;
    if (dx < 0) dx = -dx;
    if (dy < 0) dy = -dy;
    int sx = (x0 < x1) ? 1 : -1;
    int sy = (y0 < y1) ? 1 : -1;
    int err = dx - dy;
    for (;;) {
        gfx_pixel(c, x0, y0, on);
        if (x0 == x1 && y0 == y1) break;
        int e2 = err * 2;
        if (e2 > -dy) { err -= dy; x0 += sx; }
        if (e2 < dx) { err += dx; y0 += sy; }
    }
}

static const uint8_t *glyph_for(char ch)
{
    unsigned char u = (unsigned char)ch;
    if (u >= 'a' && u <= 'z') u = (unsigned char)(u - 'a' + 'A');
    if (u < 32 || u > 95) u = '?';
    return s_font5x7[u - 32];
}

int gfx_text_width(const char *text, uint8_t scale)
{
    if (!text || !*text || scale == 0) return 0;
    int n = (int)strlen(text);
    return n * 6 * scale - scale;
}

int gfx_text_height(uint8_t scale)
{
    return 7 * (scale ? scale : 1);
}

int gfx_draw_text(display_canvas_t *c, int x, int y, const char *text,
                  uint8_t scale, bool on)
{
    if (!c || !text || scale == 0) return x;
    int cx = x;
    for (const char *p = text; *p; p++) {
        const uint8_t *rows = glyph_for(*p);
        for (int r = 0; r < 7; r++) {
            uint8_t bits = rows[r];
            for (int col = 0; col < 5; col++) {
                if (bits & (1u << (4 - col))) {
                    if (scale == 1) {
                        gfx_pixel(c, cx + col, y + r, on);
                    } else {
                        gfx_fill_rect(c, cx + col * scale, y + r * scale,
                                      scale, scale, on);
                    }
                }
            }
        }
        cx += 6 * scale;
    }
    return cx;
}

void gfx_draw_text_centered(display_canvas_t *c, int y, const char *text,
                            uint8_t scale, bool on)
{
    int w = gfx_text_width(text, scale);
    gfx_draw_text(c, (DISPLAY_WIDTH - w) / 2, y, text, scale, on);
}

void gfx_draw_text_right(display_canvas_t *c, int right_x, int y,
                         const char *text, uint8_t scale, bool on)
{
    int w = gfx_text_width(text, scale);
    gfx_draw_text(c, right_x - w, y, text, scale, on);
}

static void thick_line(display_canvas_t *c, int x0, int y0, int x1, int y1, bool on)
{
    gfx_line(c, x0, y0, x1, y1, on);
    gfx_line(c, x0, y0 + 1, x1, y1 + 1, on);
}

void gfx_icon_check(display_canvas_t *c, int cx, int cy, bool on)
{
    thick_line(c, cx - 5, cy, cx - 1, cy + 4, on);
    thick_line(c, cx - 1, cy + 4, cx + 6, cy - 5, on);
}

void gfx_icon_warning(display_canvas_t *c, int cx, int cy, bool on)
{
    gfx_line(c, cx, cy - 7, cx - 7, cy + 6, on);
    gfx_line(c, cx, cy - 7, cx + 7, cy + 6, on);
    gfx_hline(c, cx - 7, cy + 6, 15, on);
    gfx_vline(c, cx, cy - 3, 5, on);
    gfx_pixel(c, cx, cy + 4, on);
}

void gfx_icon_controller(display_canvas_t *c, int cx, int cy, bool on)
{
    /* Gamepad pictogram drawn as outline so it works on a cleared canvas. */
    gfx_rect(c, cx - 8, cy - 5, 17, 9, on);
    gfx_fill_rect(c, cx - 11, cy - 2, 4, 6, on);
    gfx_fill_rect(c, cx + 8, cy - 2, 4, 6, on);
    gfx_pixel(c, cx - 12, cy + 4, on);
    gfx_pixel(c, cx + 12, cy + 4, on);
    /* D-pad (left) and face buttons (right). */
    gfx_vline(c, cx - 4, cy - 3, 5, on);
    gfx_hline(c, cx - 6, cy - 1, 5, on);
    gfx_pixel(c, cx + 3, cy - 2, on);
    gfx_pixel(c, cx + 5, cy, on);
    gfx_pixel(c, cx + 2, cy + 1, on);
    gfx_pixel(c, cx + 4, cy + 1, on);
}

void gfx_icon_bluetooth(display_canvas_t *c, int x, int y, bool on)
{
    /* Bluetooth rune, 10 x 12. */
    const int cx = x + 4;
    gfx_vline(c, cx, y, 12, on);
    gfx_line(c, cx, y, cx + 4, y + 3, on);
    gfx_line(c, cx + 4, y + 3, cx - 3, y + 9, on);
    gfx_line(c, cx, y + 11, cx + 4, y + 8, on);
    gfx_line(c, cx + 4, y + 8, cx - 3, y + 2, on);
}

void gfx_anim_dots(display_canvas_t *c, int cx, int cy, uint32_t phase, bool on)
{
    const int count = 4;
    const int spacing = 5;
    int start = cx - ((count - 1) * spacing) / 2;
    uint32_t active = (phase / 2) % (uint32_t)count;
    for (int i = 0; i < count; i++) {
        int x = start + i * spacing;
        if ((uint32_t)i == active) {
            gfx_fill_rect(c, x - 1, cy - 1, 3, 3, on);
        } else {
            gfx_rect(c, x - 1, cy - 1, 3, 3, on);
        }
    }
}

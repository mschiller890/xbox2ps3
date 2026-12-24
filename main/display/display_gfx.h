#pragma once

#include <stdbool.h>
#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

#define DISPLAY_WIDTH 128
#define DISPLAY_HEIGHT 64
#define DISPLAY_PAGES (DISPLAY_HEIGHT / 8)
#define DISPLAY_FB_SIZE (DISPLAY_WIDTH * DISPLAY_PAGES)

/* 1 bpp canvas in SSD1306/SH1106 page layout: fb[page * 128 + x], bit y%8. */
typedef struct {
    uint8_t fb[DISPLAY_FB_SIZE];
} display_canvas_t;

void gfx_clear(display_canvas_t *c);
void gfx_pixel(display_canvas_t *c, int x, int y, bool on);
bool gfx_get_pixel(const display_canvas_t *c, int x, int y);
void gfx_hline(display_canvas_t *c, int x, int y, int w, bool on);
void gfx_vline(display_canvas_t *c, int x, int y, int h, bool on);
void gfx_rect(display_canvas_t *c, int x, int y, int w, int h, bool on);
void gfx_fill_rect(display_canvas_t *c, int x, int y, int w, int h, bool on);
void gfx_line(display_canvas_t *c, int x0, int y0, int x1, int y1, bool on);

int gfx_text_width(const char *text, uint8_t scale);
int gfx_text_height(uint8_t scale);
int gfx_draw_text(display_canvas_t *c, int x, int y, const char *text,
                  uint8_t scale, bool on);
void gfx_draw_text_centered(display_canvas_t *c, int y, const char *text,
                            uint8_t scale, bool on);
void gfx_draw_text_right(display_canvas_t *c, int right_x, int y,
                         const char *text, uint8_t scale, bool on);

/* Small monochrome UI glyphs. */
void gfx_icon_check(display_canvas_t *c, int cx, int cy, bool on);
void gfx_icon_warning(display_canvas_t *c, int cx, int cy, bool on);
void gfx_icon_controller(display_canvas_t *c, int cx, int cy, bool on);
void gfx_icon_bluetooth(display_canvas_t *c, int x, int y, bool on);
void gfx_anim_dots(display_canvas_t *c, int cx, int cy, uint32_t phase, bool on);

#ifdef __cplusplus
}
#endif

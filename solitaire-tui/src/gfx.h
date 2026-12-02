/* gfx.h - images, resampling, text and small drawing helpers over soft-raster.
 *
 * Every canvas here is soft-raster's 0xAARRGGBB with premultiplied alpha
 * (what drawing into a transparent sr_canvas produces), so sr_blit_alpha
 * composites any of them.
 */
#ifndef KS_GFX_H
#define KS_GFX_H

#include "soft_raster.h"

#include <stdbool.h>
#include <stdint.h>

/* ---- asset roots ---- */
void asset_root_init(void);
const char *asset_root(void);
/* "<root>/<relative>" in one of several rotating static buffers */
const char *asset_path(const char *relative);

/* ---- images ---- */
bool img_load_png(sr_canvas *out, const char *path);
/* Resample all of src (or the rect sx,sy,sw,sh of it) onto all of dst:
 * box-filtered when shrinking, bilinear when growing. */
void img_resample(sr_canvas *dst, const sr_canvas *src);
void img_resample_rect(sr_canvas *dst, const sr_canvas *src, int sx, int sy, int sw, int sh);
/* Allocate out at w*h and fill it with src cropped to the same aspect. */
bool img_cover(sr_canvas *out, const sr_canvas *src, int w, int h);
/* Area downsample by an integer factor (supersampled art -> final). */
bool img_downsample(sr_canvas *out, const sr_canvas *src, int factor);

/* ---- text ---- */
typedef enum FontFace { FONT_UI = 0, FONT_SERIF, FONT_COUNT } FontFace;

bool font_init(char *error, size_t error_size);
void font_shutdown(void);
bool font_ready(void);
/* px is the em size in pixels; y is the top of the line box. */
int  text_width(FontFace f, int px, const char *s);
int  text_line_height(FontFace f, int px);
int  text_ascent(FontFace f, int px);
void text_draw(sr_canvas *c, FontFace f, int px, float x, float y, const char *s,
               uint32_t rgb, float alpha);
void text_draw_center(sr_canvas *c, FontFace f, int px, float cx, float y, const char *s,
                      uint32_t rgb, float alpha);
/* soft dark drop shadow under the text */
void text_draw_shadow(sr_canvas *c, FontFace f, int px, float x, float y, const char *s,
                      uint32_t rgb, float alpha);
void text_draw_center_shadow(sr_canvas *c, FontFace f, int px, float cx, float y,
                             const char *s, uint32_t rgb, float alpha);
/* Largest px <= max_px at which s fits in width (>= min_px). */
int  text_fit(FontFace f, const char *s, int width, int max_px, int min_px);
/* Word-wrap into width; returns the height used. draw=false only measures. */
int  text_wrap(sr_canvas *c, FontFace f, int px, float x, float y, int width,
               const char *s, uint32_t rgb, float alpha, bool draw);

/* ---- helpers ---- */
static inline uint32_t rgb_hex(uint32_t v) { return v & 0xFFFFFFu; }
uint32_t color_lerp(uint32_t a, uint32_t b, float t);
/* Rounded panel with a soft shadow, fill and 1px rim. */
void draw_panel(sr_canvas *c, float x, float y, float w, float h, float r,
                uint32_t fill, float fill_alpha, uint32_t rim, float rim_alpha);
/* A soft shadow of a rounded rect (several widening translucent layers). */
void draw_soft_shadow(sr_canvas *c, float x, float y, float w, float h, float r,
                      float spread, float alpha);
/* Glowing rounded outline. */
void draw_glow(sr_canvas *c, float x, float y, float w, float h, float r,
               uint32_t rgb, float alpha, float width);
/* Suit shape (0 spade .. 3 club) centred on cx,cy fitting a box of size s. */
void draw_suit(sr_canvas *c, int suit, float cx, float cy, float s, uint32_t rgb, float alpha);
void draw_suit_flip(sr_canvas *c, int suit, float cx, float cy, float s, uint32_t rgb,
                    float alpha, bool flip);
void draw_vertical_gradient(sr_canvas *c, int x, int y, int w, int h,
                            uint32_t top, uint32_t bottom, float alpha);

/* Drop-in, much faster equivalents of sr_fill_round_rect/sr_stroke_round_rect. */
void gfx_fill_round_rect(sr_canvas *c, float x, float y, float w, float h, float r, uint32_t rgb, float alpha);
void gfx_stroke_round_rect(sr_canvas *c, float x, float y, float w, float h, float r, float line, uint32_t rgb,
                           float alpha);

/* Bit-identical, faster sr_blit_alpha for distinct canvases. */
void gfx_blit_alpha(sr_canvas *dst, const sr_canvas *src, int x, int y, float alpha);

/* Frees the sprites the drawing helpers keep between frames. */
void gfx_cache_free(void);

#endif

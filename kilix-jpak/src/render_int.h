/* Internal drawing helpers shared by render.c and ui.c. */
#ifndef KILIX_JPAK_RENDER_INT_H
#define KILIX_JPAK_RENDER_INT_H

#include "kilix_jpak.h"
#include "soft_raster.h"

#define PI 3.14159265358979323846f

extern sr_canvas view;          /* logical canvas, G.view_w x G.view_h */

typedef struct {
    uint32_t sky_top, sky_bottom;
    uint32_t fill, dark, rim, back, plat, accent, accent2, liquid, text;
} Palette;

const Palette *palette_for(int world);

/* primitives in logical pixels */
void rect(float x, float y, float w, float h, uint32_t color, float alpha);
void frame_rect(float x, float y, float w, float h, float line, uint32_t color, float alpha);
void rrect(float x, float y, float w, float h, float r, uint32_t color, float alpha);
void rframe(float x, float y, float w, float h, float r, float line, uint32_t color, float alpha);
void circle(float x, float y, float radius, uint32_t color, float alpha);
void ellipse(float x, float y, float rx, float ry, uint32_t color, float alpha);
void ring(float x, float y, float radius, float width, uint32_t color, float alpha);
void line(float x0, float y0, float x1, float y1, float width, uint32_t color, float alpha);
void tri(float x0, float y0, float x1, float y1, float x2, float y2, uint32_t color, float alpha);
void text(float x, float y, const char *s, uint32_t color, float alpha);
void text_small(float x, float y, const char *s, uint32_t color, float alpha);
void text_center(float cx, float y, const char *s, uint32_t color, float alpha);
void text_shadow(float x, float y, const char *s, uint32_t color);
void text_shadow_center(float cx, float y, const char *s, uint32_t color);
void text_big(float cx, float y, const char *s, uint32_t color, int scale);
int text_width(const char *s);
void panel(float x, float y, float w, float h, uint32_t edge, float alpha);
void hotspot(float x, float y, float w, float h, int id);
void dim(float alpha);

/* sprites and art */
void draw_art_cover(int art, float alpha, float parallax_x);
bool draw_boss_art(int type, float cx, float bottom, float height, bool flip,
                   float alpha, uint32_t tint, float tint_alpha);
bool draw_portrait(float cx, float cy, float size, float alpha);
void draw_kilix_at(float x, float y, int facing, int pose, float anim, float squash,
                   float scale);
bool draw_item_icon(int item, float cx, float cy, float size, float alpha);
void draw_enemy_icon(int kind, float cx, float cy, float size);
void draw_heart(float x, float y, bool full, float scale);
void draw_relic_icon(float cx, float cy, float r, bool found);
void draw_bolt_icon(float cx, float cy, float r);

/* ui.c entry points */
void ui_draw_title(void);
void ui_draw_map(void);
void ui_draw_settings(void);
void ui_draw_help(void);
void ui_draw_records(void);
void ui_draw_intro(void);
void ui_draw_pause(void);
void ui_draw_results(void);
void ui_draw_gameover(void);
void ui_draw_victory(void);
void ui_draw_hud(void);

#endif

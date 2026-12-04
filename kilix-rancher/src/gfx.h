/* Renderer-internal drawing kit shared by render*.c (not part of the rules). */
#ifndef KILIX_GFX_H
#define KILIX_GFX_H

#include "kilix.h"
#include "soft_raster.h"

#define LW 960
#define LH 540

/* Palette: warm hearth tones over deep teal night. */
#define INK      0x241B1Au
#define CREAM    0xFFF1C9u
#define GOLD     0xF6C453u
#define ORANGE   0xF26A2Eu
#define CORAL    0xE94D3Du
#define NIGHT    0x182B3Au
#define DEEP     0x0E1A22u
#define MINT     0x9DDBB4u
#define SKY      0x8FC7E8u
#define MUTED    0x9DB0B8u
#define PARCH    0xFFF0C9u

extern sr_canvas canvas;

typedef struct {
    int w, h;
    uint32_t *px;          /* premultiplied 0xAARRGGBB */
} Image;

typedef struct {
    Image level[4];        /* mip chain: full, 1/2, 1/4, 1/8 */
    int levels;
    bool ok;
} Sprite;

typedef enum { FONT_SMALL, FONT_BODY, FONT_LARGE } Font;

/* Primitives. */
float smoothstep(float edge0, float edge1, float value);
float ease_out(float t);
uint32_t color_mix(uint32_t a, uint32_t b, float t);
uint32_t color_scale(uint32_t c, float k);
void fill_rect(float x, float y, float w, float h, uint32_t color, float alpha);
void fill_gradient(float x, float y, float w, float h, uint32_t top,
                   uint32_t bottom, float alpha);
void fill_circle(float cx, float cy, float r, uint32_t color, float alpha);
void fill_ellipse(float cx, float cy, float rx, float ry, uint32_t color, float alpha);
void fill_triangle(float ax, float ay, float bx, float by, float cx, float cy,
                   uint32_t color, float alpha);
void draw_line(float x0, float y0, float x1, float y1, float width,
               uint32_t color, float alpha);
void rounded_rect(float x, float y, float w, float h, float r, uint32_t color,
                  float alpha);
void stroke_round(float x, float y, float w, float h, float r, float line,
                  uint32_t color, float alpha);
void ring(float cx, float cy, float r, float width, uint32_t color, float alpha);
void glow(float cx, float cy, float r, uint32_t color, float alpha);
void fill_round_gradient(float x, float y, float w, float h, float r,
                         uint32_t top, uint32_t bottom, float alpha);
void panel(float x, float y, float w, float h, float alpha);
void panel_tinted(float x, float y, float w, float h, uint32_t top,
                  uint32_t bottom, float alpha);
void bar(float x, float y, float w, float h, float fraction, uint32_t color,
         uint32_t back, float alpha);

/* Text.  Body faces are the kit's crisp bitmap fonts; headings use the
 * hand-lettered display face (uppercase). */
int text_width(const char *s, Font font);
int line_height(Font font);
void text(float x, float y, const char *s, uint32_t color, float alpha, Font font);
void text_shadow(float x, float y, const char *s, uint32_t color, float alpha, Font font);
void text_center(float cx, float y, const char *s, uint32_t color, float alpha, Font font);
void text_center_shadow(float cx, float y, const char *s, uint32_t color, float alpha,
                        Font font);
void text_right(float rx, float y, const char *s, uint32_t color, float alpha, Font font);
int text_wrapped(float x, float y, float w, const char *s, uint32_t color,
                 float alpha, Font font, int max_lines, int align);
int text_wrap_count(float w, const char *s, Font font);
int display_width(const char *s, float height);
void display(float x, float y, const char *s, uint32_t color, float alpha, float height);
void display_center(float cx, float y, const char *s, uint32_t color, float alpha,
                    float height);
float display_fit(const char *s, float height, float max_width);

/* Sprites. */
bool sprite_load(Sprite *sprite, const char *relative_path);
void sprite_free(Sprite *sprite);
void sprite_draw(const Sprite *sprite, int frame, int frames, float x, float y,
                 float w, float h, bool flip, uint32_t tint, float tint_amount,
                 float alpha);
void sprite_draw_center(const Sprite *sprite, float cx, float cy, float size,
                        uint32_t tint, float tint_amount, float alpha);
bool backdrop_load(Sprite *backdrop, const char *relative_path);
void backdrop_draw(const Sprite *backdrop, float darken, uint32_t grade,
                   float grade_amount);
void backdrop_draw_ex(const Sprite *backdrop, float darken, uint32_t grade,
                      float grade_amount, float desaturate);

/* Particles and floating text (presentation only). */
typedef enum { P_SPARK, P_EMBER, P_SMOKE, P_CONFETTI, P_RING, P_PETAL } ParticleKind;
void particles_spawn(ParticleKind kind, float x, float y, float vx, float vy,
                     float life, float size, uint32_t color);
void particles_burst(ParticleKind kind, float x, float y, int count, float speed,
                     float life, float size, uint32_t color);
void floater_spawn(float x, float y, const char *s, uint32_t color, float height);
void particles_update(float dt);
void particles_draw(void);
void particles_clear(void);

/* Pointer hotspots registered while drawing. */
void hot_reset(void);
void hot_add(float x, float y, float w, float h, int id);
bool hot_hover(float x, float y, float w, float h);

/* Output. */
bool gfx_init(int width, int height);
void gfx_resize(int width, int height);
void gfx_shutdown(void);
void gfx_present(void);
void gfx_set_shake(float x, float y);
const uint8_t *gfx_output(void);
bool gfx_dump(const char *path);
void gfx_logical_to_output(int lx, int ly, int *ox, int *oy);
bool gfx_output_to_logical(int ox, int oy, int *lx, int *ly);

#endif

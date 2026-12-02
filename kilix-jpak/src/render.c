/* World rendering: parallax backdrops, cached terrain, animated tiles,
 * sprites, effects and the integer-scaled presentation.  Everything here
 * reads the game state and never changes the simulation. */
#include "render_int.h"

#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

sr_canvas view;
static sr_canvas screen;
static uint8_t *framebuffer;
static int screen_w, screen_h;
static int present_scale, present_x, present_y;
static uint8_t *vignette;
static int vignette_w, vignette_h;

/* caches */
static sr_canvas level_cache;
static int level_cache_index = -1;
static unsigned level_generation, level_cache_generation;
static sr_canvas backdrop[WORLD_COUNT];
static int backdrop_h[WORLD_COUNT];
static sr_canvas title_cover;
static int title_cover_w, title_cover_h;
static sr_canvas kilix_frames[8][2];
static bool kilix_ready;
static sr_canvas enemy_frames[8][2];
static bool enemies_ready;
static sr_canvas item_frames[8];
static bool items_ready;
static sr_canvas tile_tex[WORLD_COUNT][4];   /* plank uses [2] */
static sr_canvas tile_quad[WORLD_COUNT][4][4]; /* fill, top, -, back: 2x2 per cell */
static bool tiles_ready[WORLD_COUNT];
static sr_canvas boss_cache[BOSS_COUNT][2];
static int boss_cache_h[BOSS_COUNT];
static sr_canvas portrait_cache;
static int portrait_cache_size;

static const Palette PALETTES[WORLD_COUNT] = {
    /* sky top, sky bottom, fill, dark, rim, back, plat, accent, accent2, liquid, text */
    {0x1c120e, 0x3b2318, 0x6b4430, 0x2a1910, 0xe8923a, 0x2e1f17, 0xb7793f, 0xfbbf24, 0xf97316, 0xff7a1a, 0xfde68a},
    {0x0b0b24, 0x1c1846, 0x3a3570, 0x15133a, 0x7ee7f5, 0x1a1840, 0x8b86c9, 0xe879f9, 0x22d3ee, 0xd946ef, 0xc4b5fd},
    {0x0b2322, 0x18403a, 0x3c6650, 0x173528, 0x9be27a, 0x1a3a30, 0x9c7a4c, 0x4ade80, 0xfacc15, 0x34d399, 0xbbf7d0},
    {0x14080e, 0x2c1018, 0x463645, 0x1d141d, 0xff6b6b, 0x281a24, 0x9aa1ad, 0xfbbf24, 0xf43f5e, 0xff4fa3, 0xfecaca},
};

const Palette *palette_for(int world)
{
    if (world < 0 || world >= WORLD_COUNT) world = 0;
    return &PALETTES[world];
}

static uint32_t vhash(uint32_t value)
{
    value ^= value >> 16; value *= 0x7feb352du;
    value ^= value >> 15; value *= 0x846ca68bu;
    return value ^ (value >> 16);
}

static float hash01(uint32_t value)
{
    return (float)(vhash(value) >> 8) * (1.0f / 16777216.0f);
}

/* ------------------------------------------------------------ primitives */

void rect(float x, float y, float w, float h, uint32_t color, float alpha)
{ sr_fill_rect(&view, x, y, w, h, color, alpha); }
void frame_rect(float x, float y, float w, float h, float l, uint32_t color, float alpha)
{ sr_stroke_rect(&view, x, y, w, h, l, color, alpha); }
void rrect(float x, float y, float w, float h, float r, uint32_t color, float alpha)
{ sr_fill_round_rect(&view, x, y, w, h, r, color, alpha); }
void rframe(float x, float y, float w, float h, float r, float l, uint32_t color, float alpha)
{ sr_stroke_round_rect(&view, x, y, w, h, r, l, color, alpha); }
void circle(float x, float y, float radius, uint32_t color, float alpha)
{ sr_fill_circle(&view, x, y, radius, color, alpha); }
void ellipse(float x, float y, float rx, float ry, uint32_t color, float alpha)
{ sr_fill_ellipse(&view, x, y, rx, ry, color, alpha); }
void ring(float x, float y, float radius, float width, uint32_t color, float alpha)
{ sr_ring(&view, x, y, radius, width, color, alpha); }
void line(float x0, float y0, float x1, float y1, float width, uint32_t color, float alpha)
{ sr_line(&view, x0, y0, x1, y1, width, color, alpha, 0, 0); }
void tri(float x0, float y0, float x1, float y1, float x2, float y2, uint32_t color, float alpha)
{ sr_fill_triangle(&view, x0, y0, x1, y1, x2, y2, color, alpha); }
void text(float x, float y, const char *s, uint32_t color, float alpha)
{ sr_text(&view, floorf(x), floorf(y), s, color, alpha, 1); }
void text_small(float x, float y, const char *s, uint32_t color, float alpha)
{ sr_text_in(SR_FONT_COMPACT_7X14, &view, floorf(x), floorf(y), s, color, alpha, 1); }
void text_center(float cx, float y, const char *s, uint32_t color, float alpha)
{ sr_text(&view, floorf(cx - text_width(s) / 2.0f), floorf(y), s, color, alpha, 1); }
void text_shadow(float x, float y, const char *s, uint32_t color)
{
    sr_text(&view, floorf(x) + 1, floorf(y) + 1, s, 0x000000, .7f, 1);
    sr_text(&view, floorf(x), floorf(y), s, color, 1, 1);
}
void text_shadow_center(float cx, float y, const char *s, uint32_t color)
{ text_shadow(cx - text_width(s) / 2.0f, y, s, color); }
int text_width(const char *s) { return sr_text_width(s, 1); }

void text_big(float cx, float y, const char *s, uint32_t color, int scale)
{
    float x = floorf(cx - sr_text_width(s, scale) / 2.0f);
    for (int dy = -1; dy <= 1; dy++)
        for (int dx = -1; dx <= 1; dx++)
            if (dx || dy) sr_text(&view, x + dx * scale, y + dy * scale, s, 0x0b0b12, 1, scale);
    sr_text(&view, x, y + scale, s, sr_scale_rgb(color, .45f), 1, scale);
    sr_text(&view, x, y, s, color, 1, scale);
}

void panel(float x, float y, float w, float h, uint32_t edge, float alpha)
{
    rrect(x + 2, y + 3, w, h, 5, 0x000000, .35f * alpha);
    rrect(x, y, w, h, 5, 0x0c1020, .86f * alpha);
    rframe(x, y, w, h, 5, 1, edge, .9f * alpha);
    rframe(x + 2, y + 2, w - 4, h - 4, 4, 1, edge, .18f * alpha);
}

void hotspot(float x, float y, float w, float h, int id)
{
    if (G.hotspot_count >= MAX_HOTSPOTS) return;
    G.hotspots[G.hotspot_count++] = (Hotspot){x, y, w, h, id};
}

void dim(float alpha)
{
    rect(0, 0, (float)G.view_w, (float)G.view_h, 0x05060c, alpha);
}

/* ------------------------------------------------------------ image scaling */

/* Supersampled box filter from straight-alpha RGBA into a premultiplied
 * canvas.  (sx, sy, sw, sh) picks a cell of the source. */
static bool scale_cell(const uint8_t *rgba, int iw, int ih, int sx, int sy, int sw, int sh,
                       sr_canvas *out, int dw, int dh, bool flip, bool crisp, bool key_black)
{
    sr_canvas_free(out);
    if (dw <= 0 || dh <= 0 || !sr_canvas_init(out, dw, dh)) return false;
    const int SS = 4;
    for (int y = 0; y < dh; y++) {
        for (int x = 0; x < dw; x++) {
            float r = 0, g = 0, b = 0, a = 0;
            for (int j = 0; j < SS; j++) {
                for (int i = 0; i < SS; i++) {
                    float fx = ((float)x + (i + .5f) / SS) * sw / dw;
                    float fy = ((float)y + (j + .5f) / SS) * sh / dh;
                    int px = sx + (int)fx, py = sy + (int)fy;
                    if (px < 0 || py < 0 || px >= iw || py >= ih) continue;
                    const uint8_t *p = rgba + ((size_t)py * (size_t)iw + (size_t)px) * 4;
                    float pa = p[3] / 255.0f;
                    if (key_black && p[0] < 14 && p[1] < 14 && p[2] < 14) pa = 0;
                    r += p[0] * pa; g += p[1] * pa; b += p[2] * pa; a += pa;
                }
            }
            float n = (float)(SS * SS);
            float alpha = a / n;
            if (crisp) {
                float na = alpha < .30f ? 0 : alpha > .70f ? 1 : alpha;
                if (alpha > 0) { float k = na / alpha; r *= k; g *= k; b *= k; }
                alpha = na;
            }
            uint32_t A = (uint32_t)lrintf(clampf(alpha, 0, 1) * 255);
            uint32_t R = (uint32_t)lrintf(clampf(r / n, 0, 255));
            uint32_t Gc = (uint32_t)lrintf(clampf(g / n, 0, 255));
            uint32_t B = (uint32_t)lrintf(clampf(b / n, 0, 255));
            int ox = flip ? dw - 1 - x : x;
            out->px[y * dw + ox] = (A << 24) | (R << 16) | (Gc << 8) | B;
        }
    }
    return true;
}

static void build_sprite_caches(void)
{
    int w, h;
    const uint8_t *px;
    if (!kilix_ready && (px = art_pixels(ART_KILIX, &w, &h)) && w >= 8 * 16) {
        int cell = w / 8;
        for (int f = 0; f < 8; f++)
            for (int o = 0; o < 2; o++)
                scale_cell(px, w, h, f * cell, 0, cell, h, &kilix_frames[f][o], 26, 26, o == 1, true, false);
        kilix_ready = true;
    }
    if (!enemies_ready && (px = art_pixels(ART_ENEMIES, &w, &h)) && w >= 8 * 16) {
        int cell = w / 8;
        for (int f = 0; f < 8; f++)
            for (int o = 0; o < 2; o++)
                scale_cell(px, w, h, f * cell, 0, cell, h, &enemy_frames[f][o], 24, 24, o == 1, true, false);
        enemies_ready = true;
    }
    if (!items_ready && (px = art_pixels(ART_ITEMS, &w, &h)) && w >= 8 * 8) {
        int cell = w / 8;
        for (int f = 0; f < 8; f++)
            scale_cell(px, w, h, f * cell, 0, cell, h, &item_frames[f], 16, 16, false, true, false);
        items_ready = true;
    }
    for (int world = 0; world < WORLD_COUNT; world++) {
        if (tiles_ready[world]) continue;
        if (!(px = art_pixels(ART_TILES1 + world, &w, &h)) || w < 4 * 16) continue;
        int cell = w / 4;
        /* each texture cell spans 2x2 tiles, so its pixel clusters survive */
        for (int t = 0; t < 4; t++) {
            if (t == 2) {
                scale_cell(px, w, h, t * cell, 0, cell, h, &tile_tex[world][t], 16, 16, false, true, true);
                continue;
            }
            sr_canvas big = {0};
            if (!scale_cell(px, w, h, t * cell, 0, cell, h, &big, 32, 32, false, false, false)) continue;
            for (int q = 0; q < 4; q++) {
                sr_canvas *dst = &tile_quad[world][t][q];
                sr_canvas_free(dst);
                if (!sr_canvas_init(dst, 16, 16)) continue;
                int ox = (q & 1) * 16, oy = (q >> 1) * 16;
                for (int yy = 0; yy < 16; yy++)
                    memcpy(dst->px + yy * 16, big.px + (oy + yy) * 32 + ox, 16 * 4);
            }
            sr_canvas_free(&big);
        }
        tiles_ready[world] = true;
    }
}

static void build_backdrop(int world)
{
    int target = (int)(G.view_h * 1.18f);
    if (backdrop_h[world] == target && backdrop[world].px) return;
    int w, h;
    const uint8_t *px = art_pixels(ART_BG1 + world, &w, &h);
    if (!px) return;
    int dw = w * target / h;
    scale_cell(px, w, h, 0, 0, w, h, &backdrop[world], dw, target, false, false, false);
    backdrop_h[world] = target;
}

static void build_title_cover(void)
{
    if (title_cover.px && title_cover_w == G.view_w && title_cover_h == G.view_h) return;
    int w, h;
    const uint8_t *px = art_pixels(ART_TITLE, &w, &h);
    if (!px) return;
    /* cover: crop the source to the view aspect */
    float va = (float)G.view_w / (float)G.view_h, ia = (float)w / (float)h;
    int sx = 0, sy = 0, sw = w, sh = h;
    if (ia > va) { sw = (int)(h * va); sx = (w - sw) / 2; }
    else { sh = (int)(w / va); sy = (h - sh) / 2; }
    scale_cell(px, w, h, sx, sy, sw, sh, &title_cover, G.view_w, G.view_h, false, false, false);
    title_cover_w = G.view_w; title_cover_h = G.view_h;
}

void draw_art_cover(int art, float alpha, float parallax_x)
{
    (void)parallax_x;
    if (art == ART_TITLE) {
        build_title_cover();
        if (title_cover.px) { sr_blit_alpha(&view, &title_cover, 0, 0, alpha); return; }
    } else if (art >= ART_BG1 && art <= ART_BG4) {
        int world = art - ART_BG1;
        build_backdrop(world);
        if (backdrop[world].px) {
            int bw = backdrop[world].w;
            int ox = (int)(G.view_w - bw) / 2;
            int oy = (int)(G.view_h - backdrop[world].h) / 2;
            sr_blit_alpha(&view, &backdrop[world], ox, oy, alpha);
            if (ox > 0) {
                sr_blit_alpha(&view, &backdrop[world], ox - bw, oy, alpha);
                sr_blit_alpha(&view, &backdrop[world], ox + bw, oy, alpha);
            }
            return;
        }
    }
    /* procedural fallback */
    const Palette *pal = palette_for(art >= ART_BG1 && art <= ART_BG4 ? art - ART_BG1 : 1);
    for (int y = 0; y < G.view_h; y += 2)
        rect(0, (float)y, (float)G.view_w, 2, sr_mix(pal->sky_top, pal->sky_bottom,
             (float)y / (float)G.view_h), alpha);
}

bool draw_boss_art(int type, float cx, float bottom, float height, bool flip,
                   float alpha, uint32_t tint, float tint_alpha)
{
    if (type < 0 || type >= BOSS_COUNT) return false;
    int target = (int)height;
    if (boss_cache_h[type] != target || !boss_cache[type][0].px) {
        int w, h;
        const uint8_t *px = art_pixels(ART_BOSS1 + type, &w, &h);
        if (!px) return false;
        for (int o = 0; o < 2; o++)
            scale_cell(px, w, h, 0, 0, w, h, &boss_cache[type][o], target, target, o == 1, true, false);
        boss_cache_h[type] = target;
    }
    const sr_canvas *c = &boss_cache[type][flip ? 1 : 0];
    int x = (int)lroundf(cx - c->w / 2.0f), y = (int)lroundf(bottom - c->h);
    sr_blit_alpha(&view, c, x, y, alpha);
    if (tint_alpha > 0) sr_blit_tint(&view, c, x, y, tint, tint_alpha);
    return true;
}

bool draw_portrait(float cx, float cy, float size, float alpha)
{
    int target = (int)size;
    if (portrait_cache_size != target || !portrait_cache.px) {
        int w, h;
        const uint8_t *px = art_pixels(ART_PORTRAIT, &w, &h);
        if (!px) return false;
        scale_cell(px, w, h, 0, 0, w, h, &portrait_cache, target, target, false, false, false);
        portrait_cache_size = target;
    }
    sr_blit_alpha(&view, &portrait_cache, (int)(cx - target / 2.0f), (int)(cy - target / 2.0f), alpha);
    return true;
}

/* ------------------------------------------------------------ Kilix */

static void kilix_fallback(float x, float y, int facing, int pose, float anim, float s)
{
    /* x, y: top-left of a 24x24 box */
    float f = facing >= 0 ? 1.0f : -1.0f;
    float cx = x + 12 * s;
    float step = (pose >= 1 && pose <= 4) ? sinf(anim) : 0;
    float by = y + 4 * s;
    uint32_t orange = 0xf28a2e, dark = 0x7c2d12, cream = 0xf3e5c9, teal = 0x0f766e;
    /* jetpack */
    rrect(cx - f * 9 * s - 3 * s, by + 8 * s, 6 * s, 9 * s, 2 * s, 0x7e3fbf, 1);
    rect(cx - f * 9 * s - 2 * s, by + 9 * s, 2 * s, 6 * s, 0xb68cf0, 1);
    if (pose == 7) {
        tri(cx - f * 9 * s - 3 * s, by + 17 * s, cx - f * 9 * s + 3 * s, by + 17 * s,
            cx - f * 9 * s, by + (24 + sinf(anim * 3) * 2) * s, 0xfb923c, 1);
        circle(cx - f * 9 * s, by + 19 * s, 2 * s, 0xfef08a, 1);
    }
    /* tail */
    line(cx - f * 4 * s, by + 15 * s, cx - f * 11 * s, by + (11 + sinf(anim * .8f) * 2) * s,
         2 * s, orange, 1);
    /* legs */
    rect(cx - 5 * s + step * 2 * s, by + 15 * s, 4 * s, 4 * s, 0x22d3ee, 1);
    rect(cx + 1 * s - step * 2 * s, by + 15 * s, 4 * s, 4 * s, 0x22d3ee, 1);
    /* body suit */
    rrect(cx - 6 * s, by + 8 * s, 12 * s, 9 * s, 3 * s, cream, 1);
    rect(cx - 6 * s, by + 11 * s, 12 * s, 2 * s, teal, 1);
    /* head */
    circle(cx + f * 1 * s, by + 4 * s, 7 * s, dark, 1);
    circle(cx + f * 1 * s, by + 4 * s, 6.3f * s, orange, 1);
    tri(cx - 5 * s, by - 0 * s, cx - 4 * s, by - 6 * s, cx - 0 * s, by - 2 * s, orange, 1);
    tri(cx + 2 * s, by - 2 * s, cx + 6 * s, by - 6 * s, cx + 7 * s, by + 0 * s, orange, 1);
    ellipse(cx + f * 3 * s, by + 6 * s, 3 * s, 2 * s, cream, 1);
    rect(cx - 5 * s + f * 2 * s, by + 1 * s, 9 * s, 3 * s, 0x134e4a, 1);
    rect(cx - 3 * s + f * 3 * s, by + 1.6f * s, 5 * s, 1.6f * s, 0x67e8f9, 1);
}

void draw_kilix_at(float x, float y, int facing, int pose, float anim, float squash, float scale)
{
    build_sprite_caches();
    if (kilix_ready && pose >= 0 && pose < 8) {
        const sr_canvas *c = &kilix_frames[pose][facing < 0 ? 1 : 0];
        float w = c->w * scale * (1 + squash * .6f), h = c->h * scale * (1 - squash);
        int dx = (int)lroundf(x + 12 * scale - w / 2), dy = (int)lroundf(y + 24 * scale - h);
        if (fabsf(squash) < .02f && fabsf(scale - 1) < .01f) sr_blit_alpha(&view, c, dx, dy, 1);
        else sr_blit_scaled(&view, c, dx, dy, (int)lroundf(w), (int)lroundf(h), 1);
        return;
    }
    kilix_fallback(x, y, facing, pose, anim, scale);
}

static int kilix_pose(const Player *p)
{
    if (p->jetting) return 7;
    if (!p->grounded && !p->in_water) return p->vy < 0 ? 5 : 6;
    if (p->in_water && !p->grounded) return (int)(p->anim * .5f) % 2 ? 5 : 6;
    if (fabsf(p->vx) > 12) return 1 + ((int)(p->anim * .9f) & 3);
    return 0;
}

/* ------------------------------------------------------------ icons */

bool draw_item_icon(int item, float cx, float cy, float size, float alpha)
{
    build_sprite_caches();
    if (!items_ready || item < 0 || item >= 8) return false;
    const sr_canvas *c = &item_frames[item];
    if ((int)size == c->w) sr_blit_alpha(&view, c, (int)lroundf(cx - c->w / 2.0f), (int)lroundf(cy - c->h / 2.0f), alpha);
    else sr_blit_scaled(&view, c, (int)lroundf(cx - size / 2), (int)lroundf(cy - size / 2),
                        (int)size, (int)size, alpha);
    return true;
}

void draw_heart(float x, float y, bool full, float scale)
{
    float s = scale;
    uint32_t c = full ? 0xf43f5e : 0x3f3f46;
    circle(x + 2.5f * s, y + 2.5f * s, 2.6f * s, c, 1);
    circle(x + 6.5f * s, y + 2.5f * s, 2.6f * s, c, 1);
    tri(x - .1f * s, y + 3.2f * s, x + 9.1f * s, y + 3.2f * s, x + 4.5f * s, y + 8.5f * s, c, 1);
    if (full) circle(x + 2.2f * s, y + 2 * s, .9f * s, 0xfecdd3, .9f);
}

void draw_relic_icon(float cx, float cy, float r, bool found)
{
    if (found && draw_item_icon(1, cx, cy, r * 2.4f, 1)) return;
    uint32_t c = found ? 0xfacc15 : 0x52525b;
    float xs[10], ys[10];
    for (int i = 0; i < 10; i++) {
        float a = -PI / 2 + i * PI / 5;
        float rr = (i & 1) ? r * .45f : r;
        xs[i] = cx + cosf(a) * rr; ys[i] = cy + sinf(a) * rr;
    }
    sr_fill_polygon(&view, xs, ys, 10, c, 1);
    if (found) circle(cx, cy, r * .3f, 0xfff7c2, 1);
}

void draw_bolt_icon(float cx, float cy, float r)
{
    if (draw_item_icon(0, cx, cy, r * 2.6f, 1)) return;
    float xs[6], ys[6];
    for (int i = 0; i < 6; i++) {
        xs[i] = cx + cosf(i * PI / 3) * r;
        ys[i] = cy + sinf(i * PI / 3) * r;
    }
    sr_fill_polygon(&view, xs, ys, 6, 0xeab308, 1);
    circle(cx, cy, r * .42f, 0x713f12, 1);
}

/* ------------------------------------------------------------ enemies */

static void enemy_fallback(int kind, float cx, float cy, float s, int facing, float t)
{
    float f = facing >= 0 ? 1.0f : -1.0f;
    switch (kind) {
    case E_CRAWLER:
        rrect(cx - 7 * s, cy - 3 * s, 14 * s, 8 * s, 3 * s, 0x9a5b2e, 1);
        rect(cx - 7 * s, cy + 4 * s, 14 * s, 3 * s, 0x27272a, 1);
        circle(cx + f * 3 * s, cy, 2.2f * s, 0xfde047, 1);
        break;
    case E_HOPPER:
        ellipse(cx, cy, 7 * s, 5.5f * s, 0x6b8f71, 1);
        circle(cx + f * 3 * s, cy - 2 * s, 1.8f * s, 0xef4444, 1);
        line(cx - 4 * s, cy + 4 * s, cx - 6 * s, cy + 7 * s, 1.5f * s, 0x3f3f46, 1);
        line(cx + 4 * s, cy + 4 * s, cx + 6 * s, cy + 7 * s, 1.5f * s, 0x3f3f46, 1);
        break;
    case E_TURRET:
        ellipse(cx, cy + 1 * s, 7 * s, 5 * s, 0x64748b, 1);
        line(cx, cy - 1 * s, cx + f * 9 * s, cy - 3 * s, 3 * s, 0x334155, 1);
        circle(cx, cy - 1 * s, 2 * s, 0xef4444, 1);
        break;
    case E_BAT:
        tri(cx, cy, cx - 9 * s, cy - 4 * s + sinf(t * 18) * 3 * s, cx - 3 * s, cy + 3 * s, 0x7c3aed, 1);
        tri(cx, cy, cx + 9 * s, cy - 4 * s + sinf(t * 18) * 3 * s, cx + 3 * s, cy + 3 * s, 0x7c3aed, 1);
        circle(cx, cy, 4 * s, 0x4c1d95, 1);
        circle(cx - 1.5f * s, cy - 1 * s, 1 * s, 0x67e8f9, 1);
        circle(cx + 1.5f * s, cy - 1 * s, 1 * s, 0x67e8f9, 1);
        break;
    case E_SPORE:
        for (int i = 0; i < 8; i++) {
            float a = i * PI / 4 + t;
            line(cx, cy, cx + cosf(a) * 8 * s, cy + sinf(a) * 8 * s, 1.2f * s, 0x86efac, 1);
        }
        circle(cx, cy, 5.5f * s, 0xf472b6, 1);
        circle(cx - 1.5f * s, cy - 1.5f * s, 1.5f * s, 0xfbcfe8, 1);
        break;
    case E_BEETLE:
        ellipse(cx, cy, 9 * s, 5.5f * s, 0xb08d3c, 1);
        line(cx - 8 * s, cy, cx + 8 * s, cy, 1, 0x5b4a1e, 1);
        circle(cx + f * 8 * s, cy + 1 * s, 2.5f * s, 0x3f3f46, 1);
        break;
    case E_SENTINEL:
        circle(cx, cy, 7 * s, 0x52525b, 1);
        circle(cx, cy, 5.5f * s, 0x71717a, 1);
        circle(cx, cy, 2.6f * s, 0xef4444, 1);
        break;
    case E_DRIPPER:
        tri(cx - 5 * s, cy - 7 * s, cx + 5 * s, cy - 7 * s, cx, cy + 8 * s, 0xa78bfa, 1);
        tri(cx - 2 * s, cy - 7 * s, cx + 1 * s, cy - 7 * s, cx - 1 * s, cy + 3 * s, 0xe9d5ff, .8f);
        break;
    default:
        circle(cx, cy, 6 * s, 0xef4444, 1);
        break;
    }
}

static int enemy_cell(int kind)
{
    switch (kind) {
    case E_CRAWLER: return 0;
    case E_HOPPER: return 1;
    case E_TURRET: return 2;
    case E_BAT: return 3;
    case E_SPORE: return 4;
    case E_BEETLE: return 5;
    case E_SENTINEL: return 6;
    case E_DRIPPER: return 7;
    default: return -1;
    }
}

void draw_enemy_icon(int kind, float cx, float cy, float size)
{
    build_sprite_caches();
    int cell = enemy_cell(kind);
    if (enemies_ready && cell >= 0) {
        const sr_canvas *c = &enemy_frames[cell][0];
        sr_blit_scaled(&view, c, (int)(cx - size / 2), (int)(cy - size / 2), (int)size, (int)size, 1);
        return;
    }
    enemy_fallback(kind, cx, cy, size / 18.0f, 1, G.scene_time);
}

static void draw_enemy(const Entity *e, float ox, float oy)
{
    float cx = e->x + e->w / 2 - ox, cy = e->y + e->h / 2 - oy;
    if (cx < -30 || cy < -30 || cx > G.view_w + 30 || cy > G.view_h + 30) return;
    int facing = e->vx < 0 ? -1 : 1;
    if (e->kind == E_TURRET || e->kind == E_SENTINEL || e->kind == E_HOPPER) {
        float px = G.player.x + PW / 2 - ox;
        facing = px < cx ? -1 : 1;
    }
    float t = e->t2;
    float size = 22, bob = 0, sx = 1, sy = 1;
    switch (e->kind) {
    case E_CRAWLER: size = 18; bob = (sinf(t * 14) > 0) ? -.5f : 0; break;
    case E_HOPPER: size = 20; if (e->state == 1) { sx = 1.15f; sy = .8f; } else if (!e->grounded && e->vy < 0) { sx = .85f; sy = 1.15f; } break;
    case E_TURRET: size = 20; break;
    case E_BAT: size = 20; bob = e->state == 0 ? 0 : sinf(t * 10) * 1.5f; break;
    case E_SPORE: size = 20; sx = sy = 1 + sinf(t * 4) * .06f; break;
    case E_BEETLE: size = 24; bob = (sinf(t * 10) > 0) ? -.5f : 0; break;
    case E_SENTINEL: size = 20; bob = sinf(t * 3) * 1.5f; break;
    case E_DRIPPER: size = 18; if (e->state == 1) cx += sinf(t * 60) * 1.2f; break;
    default: break;
    }
    if (e->kind == E_DRIPPER && e->state == 3) return;
    /* tells */
    if ((e->kind == E_TURRET || e->kind == E_SENTINEL) && e->state == 1)
        circle(cx, cy - 2, 7 + sinf(G.scene_time * 30) * 1.5f, 0xef4444, .25f);
    build_sprite_caches();
    int cell = enemy_cell(e->kind);
    float w = size * sx, h = size * sy;
    float bottom = e->y + e->h - oy + 1;
    float top = bottom - h;
    if (e->kind == E_BAT || e->kind == E_SPORE || e->kind == E_SENTINEL) top = cy - h / 2;
    if (e->kind == E_DRIPPER) top = e->y - oy - 2;
    if (e->kind == E_TURRET && e->dir < 0) top = e->y - oy - 3;
    top += bob;
    bool ceiling = e->kind == E_TURRET && e->dir < 0;
    if (enemies_ready && cell >= 0) {
        const sr_canvas *c = &enemy_frames[cell][facing < 0 ? 1 : 0];
        int dx = (int)lroundf(cx - w / 2), dy = (int)lroundf(top);
        if (ceiling) {
            sr_blit_transformed(&view, c, dx, dy, SR_TRANSFORM_FLIP_VERTICAL, 1, false, 0);
        } else if (fabsf(w - c->w) < .5f && fabsf(h - c->h) < .5f) {
            sr_blit_alpha(&view, c, dx, dy, 1);
        } else {
            sr_blit_scaled(&view, c, dx, dy, (int)lroundf(w), (int)lroundf(h), 1);
        }
        if (e->flash > 0) sr_blit_scaled(&view, c, dx, dy, (int)lroundf(w), (int)lroundf(h), 0),
                          sr_blit_tint(&view, c, dx, dy, 0xffffff, .85f);
        if (e->stun > 0) for (int i = 0; i < 3; i++) {
            float a = G.scene_time * 8 + i * 2.1f;
            circle(cx + cosf(a) * 7, top - 2 + sinf(a) * 2, 1, 0xfde047, .9f);
        }
    } else {
        enemy_fallback(e->kind, cx, top + h / 2, size / 18.0f, facing, t);
        if (e->flash > 0) circle(cx, top + h / 2, size * .45f, 0xffffff, .6f);
    }
}

/* ------------------------------------------------------------ terrain cache */

static bool solidish(const Level *L, int x, int y)
{
    int t = phys_tile(L, x, y);
    return t == T_SOLID || t == T_CRACKED || t == T_FAKE || t == T_CONV_L || t == T_CONV_R ||
           t == T_FAN || t == T_LASER || t == T_SPRING;
}

static void cache_rect(sr_canvas *c, float x, float y, float w, float h, uint32_t col, float a)
{ sr_fill_rect(c, x, y, w, h, col, a); }

static void paint_solid(sr_canvas *c, const Level *L, int x, int y, float bx, float by, float alpha)
{
    const Palette *pal = palette_for(L->world);
    bool top_open = !solidish(L, x, y - 1) && y > 0;
    if (tiles_ready[L->world]) {
        int q = (x & 1) + ((y & 1) << 1);
        if (top_open) q = x & 1;
        else if (!solidish(L, x, y - 1) || !solidish(L, x, y - 2)) q = (x & 1) + 2;
        sr_blit_alpha(c, &tile_quad[L->world][top_open ? 1 : 0][q], (int)bx, (int)by, alpha);
    } else {
        uint32_t base = sr_mix(pal->fill, pal->dark, hash01((uint32_t)(x * 31 + y * 17)) * .35f);
        cache_rect(c, bx, by, 16, 16, base, alpha);
        for (int i = 0; i < 3; i++) {
            uint32_t h = vhash((uint32_t)(x * 92821 + y * 68917 + i));
            cache_rect(c, bx + (float)(h % 14), by + (float)((h >> 8) % 14), 2, 1,
                       sr_mix(pal->fill, 0xffffff, .12f), alpha);
        }
        if ((x + y) % 2 == 0) cache_rect(c, bx, by + 15, 16, 1, pal->dark, .5f * alpha);
        if (top_open) {
            cache_rect(c, bx, by, 16, 3, pal->rim, alpha);
            cache_rect(c, bx, by + 3, 16, 1, pal->dark, .5f * alpha);
        }
    }
    if (!solidish(L, x - 1, y)) cache_rect(c, bx, by, 1, 16, pal->dark, .8f * alpha);
    if (!solidish(L, x + 1, y)) cache_rect(c, bx + 15, by, 1, 16, pal->dark, .8f * alpha);
    if (!solidish(L, x, y + 1) && y + 1 < L->h) cache_rect(c, bx, by + 14, 16, 2, pal->dark, .7f * alpha);
}

static void paint_spikes(sr_canvas *c, int world, float bx, float by, bool up)
{
    const Palette *pal = palette_for(world);
    uint32_t col = world == 1 ? 0xc4b5fd : world == 2 ? 0x84cc16 : 0xcbd5e1;
    for (int i = 0; i < 4; i++) {
        float x0 = bx + i * 4.0f;
        if (up) {
            sr_fill_triangle(c, x0, by + 16, x0 + 4, by + 16, x0 + 2, by + 7, col, 1);
            sr_fill_triangle(c, x0 + 2, by + 16, x0 + 4, by + 16, x0 + 2, by + 7, sr_scale_rgb(col, .6f), 1);
        } else {
            sr_fill_triangle(c, x0, by, x0 + 4, by, x0 + 2, by + 9, col, 1);
            sr_fill_triangle(c, x0 + 2, by, x0 + 4, by, x0 + 2, by + 9, sr_scale_rgb(col, .6f), 1);
        }
    }
    (void)pal;
}

static void paint_thorns(sr_canvas *c, const Level *L, int x, int y, float bx, float by)
{
    bool open_top = phys_tile(L, x, y - 1) != T_THORN;
    float top = open_top ? by + 6 : by;
    /* a tangle of dark stems */
    sr_fill_rect(c, bx, top + 2, 16, by + 16 - top - 2, 0x1a2e12, 1);
    for (int i = 0; i < 3; i++) {
        uint32_t h = vhash((uint32_t)(x * 131 + y * 71 + i));
        float x0 = bx + (float)(h % 16), x1 = bx + (float)((h >> 8) % 16);
        sr_line(c, x0, by + 16, x1, top + 2, 2.0f, 0x2f4f1a, 1, 0, 0);
        sr_line(c, x0, by + 16, x1, top + 2, .8f, 0x4d7c0f, 1, 0, 0);
    }
    if (open_top) {
        /* a crown of hooked thorns along the top */
        for (int i = 0; i < 4; i++) {
            float tx = bx + 2 + i * 4.0f + (float)(vhash((uint32_t)(x * 17 + i)) % 2);
            sr_fill_triangle(c, tx - 2, top + 4, tx + 2, top + 4, tx, top - 4, 0x65a30d, 1);
            sr_fill_triangle(c, tx - .6f, top + 2, tx + .6f, top + 2, tx, top - 4, 0xfda4af, 1);
        }
        sr_fill_rect(c, bx, top + 2, 16, 2, 0x3f6212, 1);
    } else {
        for (int i = 0; i < 2; i++) {
            uint32_t h = vhash((uint32_t)(x * 7 + y * 13 + i));
            float tx = bx + 3 + (float)(h % 10), ty = by + 3 + (float)((h >> 6) % 10);
            sr_fill_triangle(c, tx - 1.5f, ty, tx + 1.5f, ty, tx, ty - 3, 0xfda4af, 1);
        }
    }
}

static void build_level_cache(void)
{
    const Level *L = &G.level;
    int w = L->w * TILE, h = L->h * TILE;
    if (!level_cache.px || level_cache.w != w || level_cache.h != h) {
        sr_canvas_free(&level_cache);
        if (!sr_canvas_init(&level_cache, w, h)) return;
    } else {
        memset(level_cache.px, 0, (size_t)w * (size_t)h * 4);
    }
    build_sprite_caches();
    const Palette *pal = palette_for(L->world);
    sr_canvas *c = &level_cache;
    for (int y = 0; y < L->h; y++) {
        for (int x = 0; x < L->w; x++) {
            int t = L->t[y][x];
            float bx = (float)(x * TILE), by = (float)(y * TILE);
            switch (t) {
            case T_BACK:
                if (tiles_ready[L->world])
                    sr_blit_alpha(c, &tile_quad[L->world][3][(x & 1) + ((y & 1) << 1)], (int)bx, (int)by, 1);
                else {
                    cache_rect(c, bx, by, 16, 16, pal->back, 1);
                    cache_rect(c, bx, by, 16, 1, sr_mix(pal->back, 0xffffff, .06f), 1);
                    cache_rect(c, bx, by, 1, 16, sr_mix(pal->back, 0x000000, .3f), 1);
                }
                break;
            case T_SOLID:
                paint_solid(c, L, x, y, bx, by, 1);
                break;
            case T_PLATFORM:
                if (tiles_ready[L->world]) {
                    /* the plank cell's middle band, lifted to the top */
                    sr_canvas *p = &tile_tex[L->world][2];
                    for (int yy = 0; yy < 7; yy++)
                        for (int xx = 0; xx < 16; xx++) {
                            uint32_t v = p->px[(yy + 5) * 16 + xx];
                            if (v >> 24) c->px[(size_t)(by + yy) * (size_t)w + (size_t)(bx + xx)] = v;
                        }
                } else {
                    cache_rect(c, bx, by, 16, 5, pal->plat, 1);
                    cache_rect(c, bx, by, 16, 1, sr_mix(pal->plat, 0xffffff, .35f), 1);
                    cache_rect(c, bx, by + 4, 16, 1, sr_scale_rgb(pal->plat, .5f), 1);
                    sr_line(c, bx + 2, by + 5, bx + 6, by + 9, 1, sr_scale_rgb(pal->plat, .6f), .8f, 0, 0);
                    sr_line(c, bx + 14, by + 5, bx + 10, by + 9, 1, sr_scale_rgb(pal->plat, .6f), .8f, 0, 0);
                }
                break;
            case T_SPIKE_UP: paint_spikes(c, L->world, bx, by, true); break;
            case T_SPIKE_DOWN: paint_spikes(c, L->world, bx, by, false); break;
            case T_THORN: paint_thorns(c, L, x, y, bx, by); break;
            case T_LASER:
                cache_rect(c, bx + 1, by, 14, 10, 0x334155, 1);
                cache_rect(c, bx + 3, by + 10, 10, 3, 0x1e293b, 1);
                cache_rect(c, bx + 1, by, 14, 2, 0x64748b, 1);
                break;
            case T_FAN:
                cache_rect(c, bx, by + 2, 16, 14, 0x334155, 1);
                cache_rect(c, bx, by + 2, 16, 2, 0x94a3b8, 1);
                for (int i = 0; i < 4; i++) cache_rect(c, bx + 2 + i * 4, by + 6, 2, 8, 0x0f172a, 1);
                break;
            case T_SPRING:
                cache_rect(c, bx + 1, by + 10, 14, 6, 0x475569, 1);
                cache_rect(c, bx + 1, by + 10, 14, 1, 0x94a3b8, 1);
                break;
            default:
                break;
            }
        }
    }
    level_cache_index = L->index;
    level_cache_generation = level_generation;
}

void render_level_changed(void)
{
    level_generation++;
}

/* ------------------------------------------------------------ dynamic tiles */

static void draw_dynamic_tiles(float ox, float oy, int x0, int y0, int x1, int y1)
{
    const Level *L = &G.level;
    const Palette *pal = palette_for(L->world);
    float t = G.scene_time;
    for (int y = y0; y <= y1; y++) {
        for (int x = x0; x <= x1; x++) {
            int k = phys_tile(L, x, y);
            if (y < 0 || y >= L->h || x < 0 || x >= L->w) continue;
            float bx = x * TILE - ox, by = y * TILE - oy;
            switch (k) {
            case T_CRACKED:
                if (G.ts.state[y][x] == 2) break;
                paint_solid(&view, L, x, y, bx, by, 1);
                line(bx + 3, by + 2, bx + 8, by + 8, 1, pal->dark, 1);
                line(bx + 8, by + 8, bx + 6, by + 14, 1, pal->dark, 1);
                line(bx + 8, by + 8, bx + 13, by + 6, 1, pal->dark, 1);
                rect(bx + 2, by + 2, 12, 12, 0xffffff, .05f + .04f * sinf(t * 3 + x));
                break;
            case T_FAKE: {
                int id = L->secret_id[y][x];
                bool found = id && (G.secret_mask & (1u << (id - 1)));
                /* a faint shimmer gives careful players a tell */
                paint_solid(&view, L, x, y, bx, by, found ? .28f : 1.0f);
                if (!found && ((int)(t * 2 + x * .7f + y) % 9) == 0)
                    rect(bx + 4, by + 4, 2, 2, 0xffffff, .25f);
                break;
            }
            case T_CONV_L: case T_CONV_R: {
                float dir = k == T_CONV_R ? 1.0f : -1.0f;
                rect(bx, by, 16, 16, 0x27272a, 1);
                rect(bx, by, 16, 6, 0x3f3f46, 1);
                float off = fmodf(t * 58 * dir, 8.0f);
                if (off < 0) off += 8;
                for (int i = -1; i < 3; i++) {
                    float cx = bx + i * 8 + off;
                    if (cx < bx - 2 || cx > bx + 14) continue;
                    float tip = dir > 0 ? 3 : -3;
                    line(cx, by + 1, cx + tip, by + 3, 1.2f, pal->accent, .9f);
                    line(cx + tip, by + 3, cx, by + 5, 1.2f, pal->accent, .9f);
                }
                circle(bx + 4, by + 11, 3, 0x52525b, 1);
                circle(bx + 12, by + 11, 3, 0x52525b, 1);
                line(bx + 4, by + 11, bx + 4 + cosf(t * 8 * dir) * 2.5f, by + 11 + sinf(t * 8 * dir) * 2.5f, 1, 0x18181b, 1);
                line(bx + 12, by + 11, bx + 12 + cosf(t * 8 * dir) * 2.5f, by + 11 + sinf(t * 8 * dir) * 2.5f, 1, 0x18181b, 1);
                break;
            }
            case T_CRUMBLE: {
                int st = G.ts.state[y][x];
                if (st == 2) {
                    float regrow = G.ts.timer[y][x];
                    if (regrow < .6f) rect(bx, by, 16, 5, pal->plat, .25f);
                    break;
                }
                float shake = st == 1 ? sinf(t * 70 + x) * 1.2f : 0;
                rect(bx + shake, by, 16, 5, 0x78716c, 1);
                for (int i = 0; i < 4; i++) rect(bx + shake + 1 + i * 4, by + 1, 2, 3, 0x292524, 1);
                rect(bx + shake, by, 16, 1, 0xd6d3d1, .8f);
                break;
            }
            case T_SPRING: {
                bool near = fabsf(G.player.x + PW / 2 - (x * TILE + 8)) < 10 &&
                            fabsf(G.player.y + PH - y * TILE) < 6;
                float h = near ? 3 : 6 + sinf(t * 3 + x) * .5f;
                for (int i = 0; i < 3; i++)
                    line(bx + 4, by + 10 - i * h / 3, bx + 12, by + 10 - (i + .5f) * h / 3, 1.2f, 0x94a3b8, 1);
                rrect(bx + 2, by + 9 - h, 12, 3, 1, 0x38bdf8, 1);
                rect(bx + 3, by + 9 - h, 10, 1, 0xbae6fd, 1);
                break;
            }
            case T_FAN: {
                float spin = t * 30;
                for (int i = 0; i < 3; i++) {
                    float a = spin + i * 2.09f;
                    line(bx + 8, by + 9, bx + 8 + cosf(a) * 6, by + 9 + sinf(a) * 2, 2, 0xcbd5e1, .9f);
                }
                /* updraft streaks */
                for (int i = 0; i < 4; i++) {
                    float ph = fmodf(t * 1.6f + i * .25f + x * .13f, 1.0f);
                    float sy = by - ph * 7 * TILE;
                    float sx = bx + 3 + (float)((i * 5 + x) % 10);
                    line(sx, sy, sx, sy - 10, 1, 0xe0f2fe, (1 - ph) * .35f);
                }
                break;
            }
            case T_LASER: {
                bool on = phys_laser_at(L, &G.ts, x, y);
                float phase = fmodf(G.ts.laser_clock + (float)(x % 3) * .87f, 2.6f);
                bool warn = !on && phase > 2.15f;
                int end = y + 1;
                while (end < L->h && !phys_solid_at(L, &G.ts, x, end) && end < y + 22) end++;
                float len = (float)((end - y - 1) * TILE);
                float lx = bx + 8;
                if (on) {
                    rect(lx - 3, by + 12, 6, len + 4, 0xf43f5e, .35f);
                    rect(lx - 1.5f, by + 12, 3, len + 4, 0xfda4af, .95f);
                    rect(lx - .5f, by + 12, 1, len + 4, 0xffffff, 1);
                    circle(lx, by + 12, 3, 0xffe4e6, 1);
                } else if (warn) {
                    for (float yy = by + 14; yy < by + 12 + len; yy += 6)
                        rect(lx - .5f, yy, 1, 3, 0xf43f5e, .55f);
                    circle(lx, by + 12, 2, 0xf43f5e, .8f);
                } else {
                    circle(lx, by + 12, 1.5f, 0x7f1d1d, 1);
                }
                break;
            }
            case T_LIQUID: {
                bool surface = phys_tile(L, x, y - 1) != T_LIQUID;
                uint32_t deep = sr_scale_rgb(pal->liquid, .45f);
                rect(bx, by + (surface ? 5 : 0), 16, surface ? 11 : 16, deep, 1);
                if (surface) {
                    for (int i = 0; i < 16; i += 2) {
                        float wv = sinf(t * 3 + (x * 16 + i) * .35f) * 1.5f;
                        rect(bx + i, by + 5 + wv, 2, 3, pal->liquid, 1);
                        rect(bx + i, by + 5 + wv, 2, 1, 0xfff7d6, .7f);
                    }
                    rect(bx, by - 4, 16, 9, pal->liquid, .10f);
                    if (hash01((uint32_t)(x * 7 + (int)(t * 2))) < .08f)
                        circle(bx + 8, by + 6, 1.5f, 0xfff7d6, .8f);
                }
                break;
            }
            default:
                break;
            }
        }
    }
}

static void draw_water(float ox, float oy, int x0, int y0, int x1, int y1)
{
    const Level *L = &G.level;
    float t = G.scene_time;
    for (int y = y0; y <= y1; y++)
        for (int x = x0; x <= x1; x++) {
            if (phys_tile(L, x, y) != T_WATER || y < 0 || y >= L->h) continue;
            float bx = x * TILE - ox, by = y * TILE - oy;
            bool surface = phys_tile(L, x, y - 1) != T_WATER;
            rect(bx, by + (surface ? 3 : 0), 16, surface ? 13 : 16, 0x0e7490, .42f);
            if (surface) {
                for (int i = 0; i < 16; i += 2) {
                    float wv = sinf(t * 2.2f + (x * 16 + i) * .28f) * 1.2f;
                    rect(bx + i, by + 3 + wv, 2, 1, 0xa5f3fc, .8f);
                }
            } else if (((int)(t * 1.5f) + x * 3 + y) % 11 == 0) {
                rect(bx + (float)((x * 7) % 12), by + 6, 3, 1, 0x67e8f9, .25f);
            }
        }
}

/* ------------------------------------------------------------ backgrounds */

static void draw_world_backdrop(float camx, float camy)
{
    const Level *L = &G.level;
    const Palette *pal = palette_for(L->world);
    build_backdrop(L->world);
    sr_canvas *bg = &backdrop[L->world];
    if (bg->px) {
        float max_y = (float)(L->h * TILE - G.view_h);
        float fy = max_y > 0 ? camy / max_y : .5f;
        int oy = -(int)((bg->h - G.view_h) * fy);
        int ox = -(int)fmodf(camx * .16f, (float)bg->w);
        for (int x = ox; x < G.view_w; x += bg->w) sr_blit(&view, bg, x, oy);
    } else {
        for (int y = 0; y < G.view_h; y += 2)
            rect(0, (float)y, (float)G.view_w, 2,
                 sr_mix(pal->sky_top, pal->sky_bottom, (float)y / (float)G.view_h), 1);
    }
    /* a procedural middle layer in the world's own shapes */
    float par = .42f;
    float base = (float)G.view_h * .92f - (camy * .25f - (float)(L->h * TILE) * .1f) * .0f;
    uint32_t mid = sr_mix(pal->sky_bottom, 0x000000, .55f);
    int first = (int)floorf(camx * par / 64.0f) - 1;
    for (int i = first; i < first + G.view_w / 64 + 3; i++) {
        float x = i * 64.0f - camx * par;
        float hgt = 40 + hash01((uint32_t)(i * 977 + L->world * 31)) * 70;
        float yb = base - (camy - (float)(L->h * TILE - G.view_h)) * .15f;
        switch (L->world) {
        case 0:   /* girder towers */
            rect(x + 20, yb - hgt, 4, hgt, mid, .55f);
            rect(x + 36, yb - hgt, 4, hgt, mid, .55f);
            for (float yy = yb - hgt; yy < yb; yy += 12) line(x + 22, yy, x + 38, yy + 12, 1.5f, mid, .5f);
            if (hash01((uint32_t)i * 13u) < .3f) circle(x + 30, yb - hgt - 4, 2, pal->accent, .5f);
            break;
        case 1: { /* crystal spires */
            float cx = x + 30;
            tri(cx - 12, yb, cx + 12, yb, cx + 2, yb - hgt, mid, .6f);
            tri(cx + 6, yb, cx + 20, yb, cx + 14, yb - hgt * .55f, mid, .6f);
            if (hash01((uint32_t)i * 7u) < .4f) circle(cx + 2, yb - hgt * .7f, 2.5f, (i & 1) ? pal->accent : pal->accent2, .35f);
            break;
        }
        case 2: { /* giant leaves */
            float cx = x + 30;
            line(cx, yb, cx + 8, yb - hgt, 2, mid, .6f);
            ellipse(cx + 14, yb - hgt * .8f, 14, 5, mid, .55f);
            ellipse(cx - 4, yb - hgt * .5f, 12, 4, mid, .55f);
            break;
        }
        default: /* conduits */
            rect(x, yb - hgt, 64, 6, mid, .55f);
            rect(x + 28, yb - hgt, 6, hgt, mid, .55f);
            circle(x + 31, yb - hgt + 3, 2, pal->accent2, .3f + .2f * sinf(G.scene_time * 2 + i));
            break;
        }
    }
}

static void draw_ambient(float camx, float camy)
{
    const Palette *pal = palette_for(G.level.world);
    float t = G.scene_time;
    int n = G.settings.particles ? 36 : 12;
    for (int i = 0; i < n; i++) {
        float hx = hash01((uint32_t)i * 7919u + 1u), hy = hash01((uint32_t)i * 104729u + 3u);
        float sp = .3f + hash01((uint32_t)i * 31u) * .7f;
        float par = .6f + sp * .4f;
        float x = fmodf(hx * (G.view_w + 40) - camx * par + 10000.0f, (float)G.view_w + 40) - 20;
        float y;
        uint32_t col;
        float a = .5f;
        switch (G.level.world) {
        case 0: y = fmodf(hy * G.view_h - t * 14 * sp - camy * par + 10000.0f, (float)G.view_h); col = pal->accent2; a = .55f; break;
        case 1: y = fmodf(hy * G.view_h + sinf(t * sp + i) * 8 - camy * par + 10000.0f, (float)G.view_h); col = (i & 1) ? pal->accent : pal->accent2; a = .4f + .3f * sinf(t * 2 + i); break;
        case 2: y = fmodf(hy * G.view_h + t * 10 * sp - camy * par + 10000.0f, (float)G.view_h); col = 0xfef9c3; a = .35f; x += sinf(t + i) * 4; break;
        default: y = fmodf(hy * G.view_h - t * 22 * sp - camy * par + 10000.0f, (float)G.view_h); col = pal->accent; a = .5f; break;
        }
        rect(x, y, 1 + (i % 3 == 0), 1 + (i % 3 == 0), col, a);
    }
}

/* ------------------------------------------------------------ entities */

static void draw_pickups(float ox, float oy)
{
    float t = G.scene_time;
    for (int i = 0; i < G.ent_count; i++) {
        const Entity *e = &G.ents[i];
        float cx = e->x + e->w / 2 - ox, cy = e->y + e->h / 2 - oy;
        if (cx < -40 || cy < -60 || cx > G.view_w + 40 || cy > G.view_h + 60) continue;
        switch (e->kind) {
        case E_BOLT: {
            if (!e->active) break;
            float spin = fabsf(cosf(t * 4 + e->x * .05f));
            float bob = sinf(t * 3 + e->x * .1f) * 1.2f;
            build_sprite_caches();
            if (items_ready) {
                int w = (int)lroundf(12 * fmaxf(spin, .25f));
                sr_blit_scaled(&view, &item_frames[0], (int)lroundf(cx - w / 2.0f), (int)lroundf(cy - 6 + bob), w, 12, 1);
            } else {
                ellipse(cx, cy + bob, 4 * fmaxf(spin, .3f), 4, 0xeab308, 1);
                ellipse(cx, cy + bob, 1.6f * fmaxf(spin, .3f), 1.6f, 0x713f12, 1);
            }
            break;
        }
        case E_RELIC: {
            if (!e->active) break;
            float bob = sinf(t * 2.2f) * 2;
            float pulse = .5f + .5f * sinf(t * 4);
            bool ghost = e->state == 1;
            circle(cx, cy + bob, 10 + pulse * 2, 0xfde047, ghost ? .06f : .16f);
            for (int k = 0; k < 4; k++) {
                float a = t * 1.5f + k * PI / 2;
                rect(cx + cosf(a) * 11, cy + bob + sinf(a) * 11, 1, 1, 0xfef9c3, ghost ? .3f : .9f);
            }
            if (!draw_item_icon(1, cx, cy + bob, 16, ghost ? .45f : 1)) draw_relic_icon(cx, cy + bob, 7, !ghost);
            break;
        }
        case E_HEART:
            if (!e->active) break;
            draw_heart(cx - 5, cy - 4 + sinf(t * 3) * 1.5f, true, 1.1f);
            break;
        case E_ONEUP:
            if (!e->active) break;
            if (!draw_item_icon(3, cx, cy + sinf(t * 3) * 1.5f, 14, 1)) circle(cx, cy, 5, 0x86efac, 1);
            break;
        case E_CHECKPOINT: {
            float bx = e->x - ox, by = e->y - oy;
            rect(bx + 5, by + 6, 2, 26, 0x64748b, 1);
            rect(bx + 2, by + 29, 8, 3, 0x475569, 1);
            bool lit = e->state != 0;
            uint32_t c = lit ? 0x22d3ee : 0x52525b;
            circle(bx + 6, by + 5, 4, c, 1);
            circle(bx + 6, by + 4, 1.5f, lit ? 0xecfeff : 0x71717a, 1);
            if (lit) {
                circle(bx + 6, by + 5, 9 + sinf(t * 4) * 1.5f, 0x22d3ee, .18f);
                /* little flag */
                float wv = sinf(t * 6) * 1.5f;
                tri(bx + 7, by + 8, bx + 16, by + 11 + wv, bx + 7, by + 14, 0x22d3ee, .9f);
            }
            break;
        }
        case E_EXIT: {
            float bx = e->x - ox, by = e->y - oy;
            float gx = bx + 12, gy = by + 18;
            bool open = G.exit_open;
            rrect(bx - 2, by + 28, 28, 5, 2, 0x334155, 1);
            ring(gx, gy, 13, 3, open ? 0x67e8f9 : 0x52525b, 1);
            ring(gx, gy, 15.5f, 1, open ? 0xfde047 : 0x3f3f46, .8f);
            if (open) {
                for (int k = 0; k < 3; k++) {
                    float r = fmodf(t * 10 + k * 4, 12);
                    ring(gx, gy, r, 1, 0xa5f3fc, (12 - r) / 12 * .8f);
                }
                circle(gx, gy, 11, 0x0e7490, .55f);
                for (int k = 0; k < 6; k++) {
                    float a = t * 2 + k * PI / 3;
                    rect(gx + cosf(a) * 9, gy + sinf(a) * 9, 1.5f, 1.5f, 0xffffff, .9f);
                }
            } else {
                circle(gx, gy, 11, 0x18181b, .9f);
                line(gx - 7, gy - 7, gx + 7, gy + 7, 2, 0x3f3f46, 1);
                line(gx + 7, gy - 7, gx - 7, gy + 7, 2, 0x3f3f46, 1);
            }
            break;
        }
        case E_HINT: {
            float bx = e->x - ox, by = e->y - oy;
            rect(bx + 7, by + 6, 2, 10, 0x78716c, 1);
            rrect(bx + 1, by, 14, 9, 2, 0xfde68a, 1);
            text_small(bx + 5, by - 3, "?", 0x78350f, 1);
            break;
        }
        case E_PLAT_H: case E_PLAT_V: {
            float bx = e->x - ox, by = e->y - oy;
            const Palette *pal = palette_for(G.level.world);
            rrect(bx, by, e->w, 7, 2, 0x475569, 1);
            rect(bx + 1, by, e->w - 2, 2, 0x94a3b8, 1);
            for (float xx = bx + 6; xx < bx + e->w - 4; xx += 10) rect(xx, by + 3, 4, 2, pal->accent, .8f);
            /* thruster glow beneath */
            circle(bx + 6, by + 9, 2 + sinf(t * 20) * .5f, 0xfb923c, .7f);
            circle(bx + e->w - 6, by + 9, 2 + sinf(t * 20 + 1) * .5f, 0xfb923c, .7f);
            break;
        }
        default:
            break;
        }
    }
}

static void draw_hints(float ox, float oy)
{
    if (!G.level.hints) return;
    const Player *p = &G.player;
    for (int i = 0; i < G.ent_count; i++) {
        const Entity *e = &G.ents[i];
        if (e->kind != E_HINT || e->arg < 0 || e->arg >= G.level.hint_count) continue;
        float dx = p->x + PW / 2 - (e->x + 8), dy = p->y - e->y;
        if (fabsf(dx) > 72 || fabsf(dy) > 48) continue;
        float a = clampf((72 - fabsf(dx)) / 24.0f, 0, 1);
        const char *msg = G.level.hints[e->arg];
        int w = text_width(msg);
        float bx = clampf(e->x + 8 - ox - w / 2.0f - 6, 4, G.view_w - w - 16.0f);
        float by = e->y - oy - 34;
        if (by < 22) by = 22;
        rrect(bx, by, w + 12, 20, 4, 0x0f172a, .82f * a);
        rframe(bx, by, w + 12, 20, 4, 1, 0xfde68a, .8f * a);
        text(bx + 6, by + 2, msg, 0xfef3c7, a);
    }
}

static void draw_shots(float ox, float oy)
{
    for (int i = 0; i < MAX_SHOTS; i++) {
        const Shot *s = &G.shots[i];
        if (!s->active) continue;
        float x = s->x - ox, y = s->y - oy;
        if (!s->hostile) {
            float len = 7;
            float sp = sqrtf(s->vx * s->vx + s->vy * s->vy) + 1;
            line(x - s->vx / sp * len, y - s->vy / sp * len, x, y, 3, 0x22d3ee, .5f);
            line(x - s->vx / sp * len * .7f, y - s->vy / sp * len * .7f, x, y, 1.5f, 0xecfeff, 1);
            circle(x, y, 1.8f, 0xffffff, 1);
        } else if (s->kind == 2) {
            float a = atan2f(s->vy, s->vx);
            tri(x + cosf(a) * 5, y + sinf(a) * 5, x + cosf(a + 2.4f) * 3, y + sinf(a + 2.4f) * 3,
                x + cosf(a - 2.4f) * 3, y + sinf(a - 2.4f) * 3, 0xe879f9, 1);
            circle(x, y, 4, 0xf0abfc, .25f);
        } else if (s->kind == 3) {
            circle(x, y, 3.5f, 0x65a30d, 1);
            circle(x - 1, y - 1, 1.2f, 0xd9f99d, 1);
        } else {
            circle(x, y, 4.5f, 0xef4444, .3f);
            circle(x, y, 2.5f, 0xfca5a5, 1);
            circle(x, y, 1.2f, 0xffffff, 1);
        }
    }
}

static void draw_particles(float ox, float oy)
{
    for (int i = 0; i < MAX_PARTICLES; i++) {
        const Particle *p = &G.parts[i];
        if (!p->active) continue;
        float k = p->life / p->max_life;
        float x = p->x - ox, y = p->y - oy;
        if (x < -8 || y < -8 || x > G.view_w + 8 || y > G.view_h + 8) continue;
        switch (p->kind) {
        case PART_FLAME: {
            uint32_t c = k > .6f ? 0xfef08a : k > .3f ? 0xfb923c : 0xb91c1c;
            circle(x, y, 1 + k * 2.2f, c, .9f);
            break;
        }
        case PART_SMOKE: circle(x, y, p->size * (1.6f - k), p->color, .35f * k); break;
        case PART_GLOW: circle(x, y, p->size * k + .5f, p->color, k); break;
        case PART_BUBBLE: ring(x, y, 1.5f, .7f, p->color, k); break;
        case PART_DEBRIS: rect(x, y, p->size, p->size, p->color, fminf(1, k * 2)); break;
        case PART_DUST: circle(x, y, 1 + (1 - k) * 1.5f, p->color, .5f * k); break;
        default: rect(x, y, 1.5f, 1.5f, p->color, k); break;
        }
    }
    for (int i = 0; i < MAX_POPUPS; i++) {
        const Popup *u = &G.popups[i];
        if (!u->active) continue;
        float a = clampf(u->life * 2, 0, 1);
        float x = u->x - ox - text_width(u->text) / 2.0f;
        text_small(x + 1, u->y - oy + 1, u->text, 0x000000, a * .7f);
        text_small(x, u->y - oy, u->text, u->color, a);
    }
}

static void draw_player(float ox, float oy)
{
    const Player *p = &G.player;
    if (G.hurt_timer > 0 && !G.dead && ((int)(G.hurt_timer * 20) & 1)) return;
    float x = p->x + PW / 2 - 12 - ox, y = p->y + PH - 24 - oy + 1;
    int pose = G.dead ? 6 : kilix_pose(p);
    if (G.dead) {
        float a = G.scene_time * 10;
        for (int i = 0; i < 5; i++)
            circle(x + 12 + cosf(a + i * 1.25f) * 12, y + 8 + sinf(a + i * 1.25f) * 6, 1.3f, 0xfde047, .9f);
    }
    /* soft ground shadow */
    if (p->grounded) ellipse(p->x + PW / 2 - ox, p->y + PH - oy + 1, 7, 1.6f, 0x000000, .35f);
    draw_kilix_at(x, y, p->facing, pose, p->anim, p->squash, 1.0f);
    /* fuel arc when the tank is draining */
    if (!G.dead && p->fuel < p->max_fuel - .01f && !p->grounded) {
        float cx = p->x + PW / 2 - ox, cy = p->y - oy - 8;
        float f = p->fuel / p->max_fuel;
        uint32_t c = f > .35f ? 0x67e8f9 : (((int)(G.scene_time * 8)) & 1 ? 0xef4444 : 0xfca5a5);
        rect(cx - 9, cy, 18, 3, 0x0f172a, .7f);
        rect(cx - 8, cy + 1, 16 * f, 1, c, 1);
    }
}

static void draw_boss(float ox, float oy)
{
    const Boss *b = &G.boss;
    if (!b->active || (b->defeated && !boss_is_dying())) {
        if (b->defeated) return;
    }
    if (!b->active) return;
    float cx = b->x + b->w / 2 - ox, bottom = b->y + b->h - oy;
    float t = G.scene_time;
    float alpha = 1;
    if (boss_is_faded()) alpha = .25f + .25f * sinf(t * 30);
    if (boss_is_intro()) alpha = clampf(b->intro * 1.5f, 0, 1);
    bool flip = b->dir > 0;
    uint32_t tint = 0xffffff;
    float tint_a = 0;
    if (boss_is_telling()) { tint = 0xef4444; tint_a = .18f + .14f * sinf(t * 30); }
    else if (b->vulnerable && ((int)(t * 6) & 1)) { tint = 0xfde047; tint_a = .22f; }
    if (b->flash > 0) { tint = 0xffffff; tint_a = fmaxf(tint_a, clampf(b->flash * 6, 0, .5f)); }
    float size = b->h * 1.55f;
    switch (b->type) {
    case BOSS_CRANE:
        size = b->w * 1.45f;
        if (boss_is_attacking() || b->arm_angle > 0) {
            /* claw target marker on the floor */
            if (b->sweep != 0 && b->arm_angle > 0) {
                float ax = b->aim_x - ox;
                float pulse = .5f + .5f * sinf(t * 20);
                ellipse(ax, bottom - 1, 12, 3, 0xef4444, .25f + .3f * pulse);
                line(cx, bottom - b->h * .8f, ax, bottom - b->h - 30, 2, 0x44403c, .9f);
                line(ax, bottom - b->h - 30, ax, bottom - 22 - (1 - b->arm_angle) * 30, 2, 0x44403c, .9f);
                rrect(ax - 9, bottom - 22 - (1 - b->arm_angle) * 30, 18, 14, 3, 0x78716c, 1);
            }
        }
        break;
    case BOSS_THORNBACK:
        size = b->w * 1.35f;
        if (boss_is_attacking()) {
            /* rolling ball */
            float r = b->h * .62f;
            float cy = bottom - r;
            circle(cx, cy, r, 0x8a6d2b, alpha);
            circle(cx, cy, r - 3, 0xb08d3c, alpha);
            for (int k = 0; k < 6; k++) {
                float a = b->t2 * 9 * (float)b->dir + k * PI / 3;
                line(cx, cy, cx + cosf(a) * r, cy + sinf(a) * r, 2, 0x5b4a1e, alpha);
                tri(cx + cosf(a) * r, cy + sinf(a) * r, cx + cosf(a + .2f) * (r + 5),
                    cy + sinf(a + .2f) * (r + 5), cx + cosf(a + .35f) * r, cy + sinf(a + .35f) * r,
                    0x84cc16, alpha);
            }
            return;
        }
        break;
    case BOSS_WARDEN: {
        float xs[6], ys[6];
        int n = boss_shields(xs, ys, 6);
        for (int i = 0; i < n; i++) {
            float sx = xs[i] - ox, sy = ys[i] - oy;
            tri(sx, sy - 7, sx + 4, sy, sx - 4, sy, 0xc084fc, alpha);
            tri(sx, sy + 7, sx + 4, sy, sx - 4, sy, 0x7c3aed, alpha);
            circle(sx, sy, 6, 0xe9d5ff, .15f * alpha);
        }
        size = b->w * 1.7f;
        bottom += 10;
        break;
    }
    case BOSS_HOARDER: {
        size = b->w * 1.5f;
        float ccx = cx, ccy = b->y + b->h / 2 - oy;
        if (boss_is_attacking() || boss_is_telling()) {
            if (b->sweep == 0) {
                float dx = b->aim_x - (b->x + b->w / 2), dy = b->aim_y - (b->y + b->h / 2);
                float len = sqrtf(dx * dx + dy * dy) + 1;
                if (boss_is_telling())
                    for (float d = 20; d < fminf(len + 30, 210); d += 10)
                        rect(ccx + dx / len * d, ccy + dy / len * d, 2, 2, 0xef4444, .7f);
                else {
                    float reach = fminf(len + 30, 210) * b->arm_angle;
                    float hx = ccx + dx / len * reach, hy = ccy + dy / len * reach;
                    line(ccx, ccy, hx, hy, 5, 0x57534e, 1);
                    line(ccx, ccy, hx, hy, 2, 0xa8a29e, 1);
                    circle(hx, hy, 7, 0xd4a017, 1);
                    tri(hx - 7, hy, hx, hy + 10, hx + 7, hy, 0x78716c, 1);
                }
            } else if (b->sweep == 1) {
                if (boss_is_telling()) {
                    circle(ccx, ccy, 10 + sinf(t * 40) * 3, 0xef4444, .4f);
                } else {
                    float a = b->arm_angle;
                    float ex = ccx + cosf(a) * 175, ey = ccy + sinf(a) * 175;
                    line(ccx, ccy, ex, ey, 9, 0xef4444, .35f);
                    line(ccx, ccy, ex, ey, 4, 0xfca5a5, .9f);
                    line(ccx, ccy, ex, ey, 1.5f, 0xffffff, 1);
                    circle(ex, ey, 5, 0xfecaca, .6f);
                }
            }
        }
        break;
    }
    default:
        break;
    }
    if (!draw_boss_art(b->type, cx, bottom + 2, size, flip, alpha, tint, tint_a)) {
        rrect(cx - b->w / 2, bottom - b->h, b->w, b->h, 8, 0x7f1d1d, alpha);
        circle(cx, bottom - b->h / 2, 8, 0xef4444, alpha);
    }
}

static void draw_boss_minions(float ox, float oy)
{
    float t = G.scene_time;
    const Palette *pal = palette_for(G.level.world);
    for (int i = 0; i < G.ent_count; i++) {
        const Entity *e = &G.ents[i];
        if (!e->active) continue;
        float x = e->x - ox, y = e->y - oy;
        if (e->kind == E_DEBRIS) {
            if (e->state == 0) {
                /* warning: a falling marker and dust */
                float fy = (float)G.view_h;
                for (int ty = (int)(e->y / TILE); ty < G.level.h; ty++)
                    if (phys_solid_at(&G.level, &G.ts, (int)((e->x + 6) / TILE), ty)) { fy = ty * TILE - oy; break; }
                ellipse(x + 6, fy - 1, 8, 2, 0xef4444, .3f + .3f * sinf(t * 25));
                rect(x + 2, y, 8, 3, 0x78716c, .8f);
            } else if (G.level.world == 3) {
                circle(x + 6, y + 6, 6, pal->liquid, .35f);
                circle(x + 6, y + 6, 4, 0xffd1e8, 1);
            } else {
                rrect(x, y, 12, 12, 2, 0x78716c, 1);
                rect(x + 2, y + 2, 4, 3, 0xa8a29e, 1);
                line(x + 3, y + 9, x + 9, y + 5, 1, 0x44403c, 1);
            }
        } else if (e->kind == E_SHOCKWAVE) {
            float h = 10 + sinf(t * 30 + i) * 2;
            tri(x, y + 12, x + 12, y + 12, x + 6, y + 12 - h, 0xfbbf24, .85f);
            tri(x + 2, y + 12, x + 10, y + 12, x + 6, y + 12 - h * .6f, 0xfef3c7, .9f);
        } else if (e->kind == E_ORB) {
            circle(x + 6, y + 6, 8, 0xef4444, .2f);
            circle(x + 6, y + 6, 5, 0xb91c1c, 1);
            circle(x + 6, y + 6, 2.5f, 0xfecaca, 1);
        }
    }
}

/* ------------------------------------------------------------ world */

static void apply_vignette(float strength)
{
    if (!vignette || vignette_w != G.view_w || vignette_h != G.view_h) {
        free(vignette);
        vignette = malloc((size_t)G.view_w * (size_t)G.view_h);
        if (!vignette) return;
        vignette_w = G.view_w; vignette_h = G.view_h;
        for (int y = 0; y < G.view_h; y++)
            for (int x = 0; x < G.view_w; x++) {
                float dx = (x - G.view_w * .5f) / (G.view_w * .5f);
                float dy = (y - G.view_h * .5f) / (G.view_h * .5f);
                float d = dx * dx * .7f + dy * dy;
                vignette[y * G.view_w + x] = (uint8_t)lrintf(clampf(255 - d * d * 95, 120, 255));
            }
    }
    if (strength <= 0) return;
    uint32_t *px = view.px;
    size_t n = (size_t)G.view_w * (size_t)G.view_h;
    for (size_t i = 0; i < n; i++) {
        uint32_t m = 255 - (uint32_t)((255 - vignette[i]) * strength);
        uint32_t c = px[i];
        uint32_t r = ((c >> 16) & 255) * m >> 8, g = ((c >> 8) & 255) * m >> 8, b = (c & 255) * m >> 8;
        px[i] = 0xff000000u | (r << 16) | (g << 8) | b;
    }
}

static void draw_world(void)
{
    if (level_cache_index != G.level.index || level_cache_generation != level_generation)
        build_level_cache();
    float camx = floorf(G.cam.x + G.cam.shake_x), camy = floorf(G.cam.y + G.cam.shake_y);
    draw_world_backdrop(camx, camy);
    if (level_cache.px) sr_blit_alpha(&view, &level_cache, (int)-camx, (int)-camy, 1);
    int x0 = (int)floorf(camx / TILE) - 1, y0 = (int)floorf(camy / TILE) - 1;
    int x1 = x0 + G.view_w / TILE + 3, y1 = y0 + G.view_h / TILE + 3;
    draw_dynamic_tiles(camx, camy, x0, y0, x1, y1);
    draw_pickups(camx, camy);
    for (int i = 0; i < G.ent_count; i++)
        if (G.ents[i].active && G.ents[i].kind >= E_CRAWLER && G.ents[i].kind <= E_DRIPPER)
            draw_enemy(&G.ents[i], camx, camy);
    if (G.level.kind == LK_BOSS) { draw_boss(camx, camy); draw_boss_minions(camx, camy); }
    draw_player(camx, camy);
    draw_shots(camx, camy);
    draw_water(camx, camy, x0, y0, x1, y1);
    draw_particles(camx, camy);
    draw_ambient(camx, camy);
    apply_vignette(G.level.world == 1 ? 1.0f : .55f);
    if (G.state != GS_INTRO) draw_hints(camx, camy);
    if (G.flash > 0) rect(0, 0, (float)G.view_w, (float)G.view_h, G.flash_color, clampf(G.flash * 1.6f, 0, .5f));
}

/* Iris transition around Kilix (or the centre) */
static void draw_transition(void)
{
    if (G.transition <= 0) return;
    float k = G.transition;
    float cx = G.view_w * .5f, cy = G.view_h * .5f;
    if (G.state == GS_PLAY || G.state == GS_INTRO) {
        cx = G.player.x + PW / 2 - G.cam.x;
        cy = G.player.y + PH / 2 - G.cam.y;
    }
    float maxr = sqrtf((float)(G.view_w * G.view_w + G.view_h * G.view_h));
    float r = (1 - k) * maxr;
    float r2 = r * r;
    for (int y = 0; y < G.view_h; y++) {
        float dy = y - cy;
        for (int x = 0; x < G.view_w; x++) {
            float dx = x - cx;
            if (dx * dx + dy * dy > r2) view.px[y * G.view_w + x] = 0xff05060c;
        }
    }
    if (r > 2) ring(cx, cy, r, 2, 0xf97316, .8f);
}

/* ------------------------------------------------------------ frame */

static bool ensure_view(void)
{
    if (view.px && view.w == G.view_w && view.h == G.view_h) return true;
    sr_canvas_free(&view);
    if (!sr_canvas_init(&view, G.view_w, G.view_h)) return false;
    /* view-sized caches follow the view */
    for (int w = 0; w < WORLD_COUNT; w++) backdrop_h[w] = 0;
    title_cover_w = 0;
    return true;
}

bool render_init(int width, int height)
{
    art_init();
    return render_resize(width, height);
}

bool render_resize(int width, int height)
{
    if (width <= 0 || height <= 0) return false;
    game_set_view(width, height);
    if (!ensure_view()) return false;
    sr_canvas_free(&screen);
    free(framebuffer);
    framebuffer = NULL;
    if (!sr_canvas_init(&screen, width, height)) return false;
    framebuffer = malloc((size_t)width * (size_t)height * 4);
    if (!framebuffer) return false;
    screen_w = width; screen_h = height;
    present_scale = G.pixel_scale;
    present_x = (width - G.view_w * present_scale) / 2;
    present_y = (height - G.view_h * present_scale) / 2;
    sr_clear(&screen, 0x000000);
    return true;
}

void render_shutdown(void)
{
    sr_canvas_free(&view);
    sr_canvas_free(&screen);
    sr_canvas_free(&level_cache);
    sr_canvas_free(&title_cover);
    sr_canvas_free(&portrait_cache);
    for (int w = 0; w < WORLD_COUNT; w++) {
        sr_canvas_free(&backdrop[w]);
        for (int t = 0; t < 4; t++) {
            sr_canvas_free(&tile_tex[w][t]);
            for (int q = 0; q < 4; q++) sr_canvas_free(&tile_quad[w][t][q]);
        }
        tiles_ready[w] = false;
        backdrop_h[w] = 0;
    }
    for (int f = 0; f < 8; f++) {
        for (int o = 0; o < 2; o++) { sr_canvas_free(&kilix_frames[f][o]); sr_canvas_free(&enemy_frames[f][o]); }
        sr_canvas_free(&item_frames[f]);
    }
    for (int b = 0; b < BOSS_COUNT; b++) { sr_canvas_free(&boss_cache[b][0]); sr_canvas_free(&boss_cache[b][1]); boss_cache_h[b] = 0; }
    kilix_ready = enemies_ready = items_ready = false;
    level_cache_index = -1;
    title_cover_w = portrait_cache_size = 0;
    free(framebuffer); framebuffer = NULL;
    free(vignette); vignette = NULL;
    art_shutdown();
}

uint8_t *render_fb(void) { return framebuffer; }

void render_screen_to_logical(float sx, float sy, float *lx, float *ly)
{
    float s = present_scale > 0 ? (float)present_scale : 1.0f;
    *lx = (sx - present_x) / s;
    *ly = (sy - present_y) / s;
}

static void present(void)
{
    int s = present_scale;
    uint32_t *dst = screen.px;
    if (present_x > 0 || present_y > 0) sr_clear(&screen, 0x000000);
    for (int y = 0; y < G.view_h; y++) {
        const uint32_t *src = view.px + (size_t)y * (size_t)G.view_w;
        uint32_t *row = dst + (size_t)(present_y + y * s) * (size_t)screen_w + present_x;
        for (int x = 0; x < G.view_w; x++) {
            uint32_t c = src[x] | 0xff000000u;
            for (int k = 0; k < s; k++) row[x * s + k] = c;
        }
        for (int k = 1; k < s; k++)
            memcpy(row + (size_t)k * (size_t)screen_w, row, (size_t)G.view_w * (size_t)s * 4);
    }
    (void)sr_pack_rgba(&screen, framebuffer, (size_t)screen_w * (size_t)screen_h * 4);
}

void render_frame(void)
{
    if (!ensure_view()) return;
    G.hotspot_count = 0;
    sr_clear(&view, 0x05060c);
    switch (G.state) {
    case GS_TITLE: ui_draw_title(); break;
    case GS_MAP: ui_draw_map(); break;
    case GS_SETTINGS:
        if (G.prev_state == GS_PAUSE) { draw_world(); dim(.6f); }
        ui_draw_settings();
        break;
    case GS_HELP:
        if (G.prev_state == GS_PAUSE) { draw_world(); dim(.6f); }
        ui_draw_help();
        break;
    case GS_RECORDS: ui_draw_records(); break;
    case GS_VICTORY: ui_draw_victory(); break;
    default:
        draw_world();
        ui_draw_hud();
        if (G.state == GS_INTRO) ui_draw_intro();
        else if (G.state == GS_PAUSE) ui_draw_pause();
        else if (G.state == GS_RESULTS) ui_draw_results();
        else if (G.state == GS_GAMEOVER) ui_draw_gameover();
        break;
    }
    draw_transition();
    present();
}

bool render_dump_ppm(const char *path)
{
    return sr_write_ppm(&screen, path);
}

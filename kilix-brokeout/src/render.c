/* Software renderer: draws an RGBA framebuffer for the kitty presenter.
 *
 * Generic rasterization (blending, primitives, the bitmap fonts) comes from
 * the vendored soft-raster library. This file owns the look of the game:
 * the art backdrops (scaled once per size), bricks, paddle, balls, capsules,
 * particles, the HUD, menus and the full-screen overlays. Canvases hold
 * 0xAARRGGBB words; render_frame() finishes by repacking into the R,G,B,A
 * bytes the presenter and the PPM dumps consume.
 */
#include "kitty_brokeout.h"
#include "soft_raster.h"
#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>

#define PI 3.14159265358979323846f

static sr_canvas canvas;            /* frame being drawn */
static sr_canvas backdrops[4];      /* title, zone 1..3 at the current size */
static bool backdropReady[4];
static uint8_t *fb = NULL;          /* finished frame as R,G,B,A bytes */
static int W = 0, H = 0;
static int OX = 0, OY = 0;          /* camera shake offset, whole pixels */
static int TS = 1;                  /* text scale for HUD and menus */

/* scaled sprites: capsule icons and the emblem, premultiplied */
#define SPRITE_SLOTS 24
typedef struct { int id, cell, size; sr_canvas c; } Sprite;
static Sprite sprites[SPRITE_SLOTS];
static int spriteCount;

uint8_t *render_fb(void) { return fb; }

/* ---------- palette ---------- */

static const uint32_t ACCENT[4]  = { 0x7dd3fc, 0x38bdf8, 0xe879f9, 0xfb923c };
static const uint32_t ACCENT2[4] = { 0xa78bfa, 0xa78bfa, 0x2dd4bf, 0xfacc15 };
#define C_TEXT   0xf8fafc
#define C_DIM    0x94a3b8
#define C_DIMMER 0x64748b
#define C_GOLD   0xfacc15
#define C_PANEL  0x070a18

static int zone_index(void)
{
    int z = game_zone_for_render();
    return z < 0 ? 0 : 1 + z;
}

static uint32_t accent(void) { return ACCENT[zone_index()]; }
static uint32_t accent2(void) { return ACCENT2[zone_index()]; }

/* ---------- primitive shims (world drawing applies the shake) ---------- */

static void fill_rect(float x, float y, float w, float h, uint32_t rgb, float a)
{
    sr_fill_rect(&canvas, x + OX, y + OY, w, h, rgb, a);
}

static void round_rect(float x, float y, float w, float h, float r, uint32_t rgb, float a)
{
    if (w <= 0 || h <= 0) return;
    r = fminf(r, fminf(w, h) * 0.5f);
    sr_fill_round_rect(&canvas, x + OX, y + OY, w, h, r, rgb, a);
}

static void round_stroke(float x, float y, float w, float h, float r, float line,
                         uint32_t rgb, float a)
{
    if (w <= 0 || h <= 0) return;
    r = fminf(r, fminf(w, h) * 0.5f);
    sr_stroke_round_rect(&canvas, x + OX, y + OY, w, h, r, line, rgb, a);
}

static void fill_circle(float cx, float cy, float r, uint32_t rgb, float a)
{
    sr_fill_circle(&canvas, cx + OX, cy + OY, r, rgb, a);
}

static void fill_ellipse(float cx, float cy, float rx, float ry, uint32_t rgb, float a)
{
    sr_fill_ellipse(&canvas, cx + OX, cy + OY, rx, ry, rgb, a);
}

static void ring(float cx, float cy, float r, float width, uint32_t rgb, float a)
{
    sr_ring(&canvas, cx + OX, cy + OY, r, width, rgb, a);
}

static void draw_line(float x0, float y0, float x1, float y1, float width, uint32_t rgb, float a)
{
    sr_line(&canvas, x0 + OX, y0 + OY, x1 + OX, y1 + OY, width, rgb, a, 0, 0);
}

static void quad(const float xs[4], const float ys[4], uint32_t rgb, float a)
{
    float x[4], y[4];
    for (int i = 0; i < 4; i++) { x[i] = xs[i] + OX; y[i] = ys[i] + OY; }
    sr_fill_convex(&canvas, x, y, 4, rgb, a);
}

static int text_w(const char *s, int scale) { return sr_text_width(s, scale); }

static void text(float x, float y, const char *s, uint32_t rgb, float a, int scale)
{
    sr_text(&canvas, x + OX, y + OY, s, rgb, a, scale);
}

static void text_shadow(float x, float y, const char *s, uint32_t rgb, float a, int scale)
{
    sr_text_shadow(&canvas, x + OX, y + OY, s, rgb, a, scale);
}

static void text_center(float cx, float y, const char *s, uint32_t rgb, float a, int scale)
{
    sr_text_shadow(&canvas, cx - text_w(s, scale) * 0.5f + OX, y + OY, s, rgb, a, scale);
}

static void text_right(float rx, float y, const char *s, uint32_t rgb, float a, int scale)
{
    sr_text_shadow(&canvas, rx - text_w(s, scale) + OX, y + OY, s, rgb, a, scale);
}

/* Big display text: soft coloured glow, then a two-tone face. */
static void glow_text(float cx, float y, const char *s, int scale, uint32_t top,
                      uint32_t bottom, uint32_t glow, float a)
{
    float w = (float)text_w(s, scale);
    float x = cx - w * 0.5f;
    float g = (float)scale;
    for (int i = 0; i < 8; i++) {
        float an = (float)i * PI / 4.0f;
        sr_text(&canvas, x + cosf(an) * g * 1.6f + OX, y + sinf(an) * g * 1.6f + OY, s, glow,
                0.10f * a, scale);
    }
    sr_text(&canvas, x + g + OX, y + g + OY, s, 0x000000, 0.55f * a, scale);
    int hh = 16 * scale;
    int split = (int)(y + OY) + hh / 2;
    sr_canvas_set_clip(&canvas, 0, 0, W, split);
    sr_text(&canvas, x + OX, y + OY, s, top, a, scale);
    sr_canvas_set_clip(&canvas, 0, split, W, H - split);
    sr_text(&canvas, x + OX, y + OY, s, bottom, a, scale);
    sr_canvas_reset_clip(&canvas);
}

/* ---------- image scaling ---------- */

/* Box-filters region (rx, ry, rw, rh) of straight-alpha RGBA pixels into a
   dw x dh canvas, premultiplying alpha; `gain` scales the colour. */
static void scale_into(sr_canvas *dst, const uint8_t *src, int sw, int rx, int ry, int rw,
                       int rh, int dw, int dh, float gain, bool opaque)
{
    for (int y = 0; y < dh; y++) {
        int y0 = ry + (int)((long)y * rh / dh), y1 = ry + (int)((long)(y + 1) * rh / dh);
        if (y1 <= y0) y1 = y0 + 1;
        for (int x = 0; x < dw; x++) {
            int x0 = rx + (int)((long)x * rw / dw), x1 = rx + (int)((long)(x + 1) * rw / dw);
            if (x1 <= x0) x1 = x0 + 1;
            unsigned long r = 0, g = 0, b = 0, a = 0, n = 0;
            for (int sy = y0; sy < y1; sy++) {
                const uint8_t *p = src + ((size_t)sy * (size_t)sw + (size_t)x0) * 4u;
                for (int sx = x0; sx < x1; sx++, p += 4) {
                    unsigned pa = p[3];
                    r += (unsigned long)p[0] * pa;
                    g += (unsigned long)p[1] * pa;
                    b += (unsigned long)p[2] * pa;
                    a += pa;
                    n++;
                }
            }
            uint32_t A = (uint32_t)(a / n);
            float k = gain / 255.0f / (float)n;
            uint32_t R = (uint32_t)fminf(255.0f, (float)r * k);
            uint32_t Gc = (uint32_t)fminf(255.0f, (float)g * k);
            uint32_t B = (uint32_t)fminf(255.0f, (float)b * k);
            if (opaque) A = 255;
            dst->px[(size_t)y * (size_t)dw + (size_t)x] = (A << 24) | (R << 16) | (Gc << 8) | B;
        }
    }
}

static void procedural_backdrop(sr_canvas *c, int idx)
{
    static const uint32_t tint[4] = { 0x10142a, 0x0b1a2e, 0x1a0b2a, 0x2a0e0a };
    for (int y = 0; y < H; y++) {
        float v = (float)y / fmaxf(1.0f, H - 1.0f);
        uint32_t col = v < 0.58f ? sr_mix(0x050713, tint[idx], v / 0.58f)
                                 : sr_mix(tint[idx], 0x0b0612, (v - 0.58f) / 0.42f);
        for (int x = 0; x < W; x++) c->px[(size_t)y * W + x] = 0xff000000u | col;
    }
}

static bool use_art(void)
{
    int b = G.settings.backdrop;
    return b == BACKDROP_ART || (b == BACKDROP_AUTO && !G.inlineFrames);
}

static void build_backdrop(int idx)
{
    sr_canvas *c = &backdrops[idx];
    if (!c->px && !sr_canvas_init(c, W, H)) return;
    int aw = 0, ah = 0;
    static const int artId[4] = { ART_TITLE, ART_ZONE1, ART_ZONE2, ART_ZONE3 };
    const uint8_t *px = use_art() ? art_pixels(artId[idx], &aw, &ah) : NULL;
    if (px && aw > 0 && ah > 0) {
        /* cover: crop the art to the frame's aspect ratio, centred */
        float k = fmaxf((float)W / aw, (float)H / ah);
        int rw = (int)fminf((float)aw, W / k), rh = (int)fminf((float)ah, H / k);
        scale_into(c, px, aw, (aw - rw) / 2, (ah - rh) / 2, rw, rh, W, H,
                   idx == 0 ? 0.92f : 0.80f, true);
    } else {
        procedural_backdrop(c, idx);
    }
    /* vignette */
    for (int y = 0; y < H; y++) {
        float v = (float)y / fmaxf(1.0f, H - 1.0f) - 0.5f;
        for (int x = 0; x < W; x++) {
            float u = (float)x / fmaxf(1.0f, W - 1.0f) - 0.5f;
            float d = sqrtf(u * u * 1.1f + v * v * 1.6f);
            float k = 1.0f - 0.55f * clampf((d - 0.32f) / 0.5f, 0.0f, 1.0f);
            uint32_t p = c->px[(size_t)y * W + x];
            uint32_t r = (uint32_t)(((p >> 16) & 255) * k);
            uint32_t g = (uint32_t)(((p >> 8) & 255) * k);
            uint32_t b = (uint32_t)((p & 255) * k);
            c->px[(size_t)y * W + x] = 0xff000000u | (r << 16) | (g << 8) | b;
        }
    }
    backdropReady[idx] = true;
}

/* A capsule icon (cell 0..9 of the strip) or the emblem (cell -1) at size px. */
static const sr_canvas *sprite(int id, int cell, int size)
{
    if (size < 4) return NULL;
    for (int i = 0; i < spriteCount; i++)
        if (sprites[i].id == id && sprites[i].cell == cell && sprites[i].size == size)
            return &sprites[i].c;
    int aw, ah;
    const uint8_t *px = art_pixels(id, &aw, &ah);
    if (!px) return NULL;
    Sprite *s;
    if (spriteCount < SPRITE_SLOTS) s = &sprites[spriteCount++];
    else { s = &sprites[SPRITE_SLOTS - 1]; sr_canvas_free(&s->c); }
    memset(s, 0, sizeof *s);
    if (!sr_canvas_init(&s->c, size, size)) return NULL;
    s->id = id;
    s->cell = cell;
    s->size = size;
    if (cell >= 0) scale_into(&s->c, px, aw, cell * ah, 0, ah, ah, size, size, 1.0f, false);
    else scale_into(&s->c, px, aw, 0, 0, aw, ah, size, size, 1.0f, false);
    return &s->c;
}

static void free_sprites(void)
{
    for (int i = 0; i < spriteCount; i++) sr_canvas_free(&sprites[i].c);
    spriteCount = 0;
}

static bool blit_icon(int type, float cx, float cy, int size, float a)
{
    const sr_canvas *c = sprite(ART_CAPSULES, type, size);
    if (!c) return false;
    sr_blit_alpha(&canvas, c, (int)(cx - size * 0.5f) + OX, (int)(cy - size * 0.5f) + OY, a);
    return true;
}

/* ---------- lifetime ---------- */

static void free_frame(void)
{
    sr_canvas_free(&canvas);
    for (int i = 0; i < 4; i++) {
        sr_canvas_free(&backdrops[i]);
        backdropReady[i] = false;
    }
    free_sprites();
    free(fb);
    fb = NULL;
}

void render_init(int w, int h)
{
    W = w;
    H = h;
    art_init();
    sr_canvas_init(&canvas, W, H);
    fb = malloc((size_t)W * H * 4);
}

void render_resize(int w, int h)
{
    if (w == W && h == H) return;
    free_frame();
    render_init(w, h);
}

void render_shutdown(void)
{
    free_frame();
    art_shutdown();
}

/* ---------- colours ---------- */

static uint32_t brick_color(const Brick *b) { return game_brick_color(b); }

static uint32_t powerup_color(int type)
{
    static const uint32_t colors[PU_COUNT] = {
        0x86efac, 0x7dd3fc, 0xf9a8d4, 0xc4b5fd, 0xf87171, 0xfbbf24, 0xfb923c, 0xfef3c7,
        0xb91c1c, 0xeab308
    };
    if (type < 0 || type >= PU_COUNT) return 0xffffff;
    return colors[type];
}

static float ease_out(float t)
{
    t = clampf(t, 0.0f, 1.0f);
    return 1.0f - (1.0f - t) * (1.0f - t) * (1.0f - t);
}

/* ---------- world ---------- */

static void draw_stars(bool dense)
{
    float t = G.frameCount / 60.0f;
    for (int i = 0; i < G.numStars; i += dense ? 1 : 3) {
        Star *s = &G.stars[i];
        int b = (int)(s->brightness + sinf(t * s->speed + s->phase) * 34.0f);
        b = (int)clampf((float)b, 30, 255);
        uint32_t col = ((uint32_t)b << 16) | ((uint32_t)b << 8) | (uint32_t)clampf(b + 18, 0, 255);
        sr_blend(&canvas, (int)s->x, (int)s->y, col, dense ? 1.0f : 0.6f);
        if (s->size > 1 && b > 150) {
            sr_blend(&canvas, (int)s->x + 1, (int)s->y, col, 0.4f);
            sr_blend(&canvas, (int)s->x, (int)s->y + 1, col, 0.4f);
        }
    }
}

static void draw_playfield_frame(void)
{
    float s = G.scale;
    float x = G.playX, y = G.playY, w = G.playW, h = G.playH;
    uint32_t ac = accent(), ac2 = accent2();
    round_rect(x - 6 * s, y - 6 * s, w + 12 * s, h + 12 * s, 10 * s, 0x02030a, 0.42f);
    for (int i = 3; i >= 1; i--)
        round_stroke(x - (2 + i * 2) * s, y - (2 + i * 2) * s, w + (4 + i * 4) * s,
                     h + (4 + i * 4) * s, (10 + i * 2) * s, 1.5f * s, ac, 0.05f * (4 - i));
    round_stroke(x - 2 * s, y - 2 * s, w + 4 * s, h + 4 * s, 8 * s, 1.6f * s, ac, 0.55f);
    /* corner brackets */
    float c = 18 * s;
    float pts[4][2] = { { x - 2 * s, y - 2 * s }, { x + w + 2 * s, y - 2 * s },
                        { x - 2 * s, y + h + 2 * s }, { x + w + 2 * s, y + h + 2 * s } };
    for (int i = 0; i < 4; i++) {
        float dx = i & 1 ? -1.0f : 1.0f, dy = i & 2 ? -1.0f : 1.0f;
        draw_line(pts[i][0], pts[i][1], pts[i][0] + dx * c, pts[i][1], 2.4f * s, ac2, 0.85f);
        draw_line(pts[i][0], pts[i][1], pts[i][0], pts[i][1] + dy * c, 2.4f * s, ac2, 0.85f);
    }
    /* the danger line under the paddle */
    float dl = G.paddle.y + G.paddle.h + 14 * s;
    for (float px = x + 6 * s; px < x + w - 6 * s; px += 14 * s)
        fill_rect(px, dl, 6 * s, 1.2f * s, 0xf87171, 0.16f);

    if (G.paddle.shieldTimer > 0.0f) {
        float a = clampf(G.paddle.shieldTimer / 12.0f, 0.25f, 1.0f);
        if (G.paddle.shieldTimer < 2.5f && (G.frameCount / 6) % 2) a *= 0.4f;
        float sy = G.playY + G.playH - 6.0f * s;
        draw_line(x + 10 * s, sy, x + w - 10 * s, sy, 7.0f * s, 0x8b5cf6, 0.22f * a);
        draw_line(x + 10 * s, sy, x + w - 10 * s, sy, 3.0f * s, 0xa78bfa, 0.55f * a);
        draw_line(x + 10 * s, sy, x + w - 10 * s, sy, 1.2f * s, 0xf5f3ff, 0.95f * a);
    }
}

static void draw_brick(const Brick *b, int index)
{
    if (!b->alive) return;
    float s = G.scale;
    float drop = 0.0f, alpha = 1.0f;
    if (G.introTimer > 0.0f) {
        float t = (1.1f - G.introTimer - b->spawnDelay) / 0.35f;
        if (t <= 0.0f) return;
        drop = (1.0f - ease_out(t)) * -60.0f * s;
        alpha = clampf(t * 1.6f, 0.0f, 1.0f);
    }
    float pulse = b->pulse;
    if (b->type == BRICK_EXPLOSIVE)
        pulse = fmaxf(pulse, 0.22f + 0.18f * sinf(G.frameCount * 0.13f + b->x * 0.01f));
    if (b->type == BRICK_SPEED)
        pulse = fmaxf(pulse, 0.13f + 0.12f * sinf(G.frameCount * 0.18f + b->y * 0.02f));
    if (b->type == BRICK_GOLD)
        pulse = fmaxf(pulse, 0.18f + 0.14f * sinf(G.frameCount * 0.09f + index));

    uint32_t base = brick_color(b);
    float x = b->x, y = b->y + drop, w = b->w, h = b->h;
    float r = fminf(4.0f * s, h * 0.3f);
    float grow = b->pulse * 1.5f * s;
    x -= grow; y -= grow * 0.5f; w += grow * 2; h += grow;
    round_rect(x - 3 * s, y - 3 * s, w + 6 * s, h + 6 * s, r + 3 * s, base, (0.06f + pulse * 0.2f) * alpha);
    round_rect(x, y, w, h, r, sr_scale_rgb(base, 0.45f), alpha);
    round_rect(x + 1 * s, y + 1 * s, w - 2 * s, h - 2.5f * s, r, sr_scale_rgb(base, 0.85f), alpha);
    round_rect(x + 2 * s, y + 1.5f * s, w - 4 * s, h * 0.42f, r * 0.7f, sr_scale_rgb(base, 1.22f),
               0.92f * alpha);
    fill_rect(x + 3 * s, y + 2 * s, w - 6 * s, fmaxf(1.0f, h * 0.10f), 0xffffff, 0.35f * alpha);
    if (b->pulse > 0.0f)
        round_rect(x, y, w, h, r, 0xffffff, b->pulse * 0.45f * alpha);

    if (b->type == BRICK_METAL) {
        for (float sx = x - h; sx < x + w; sx += 11 * s)
            draw_line(fmaxf(sx, x + 2 * s), y + h - 2 * s, fminf(sx + h, x + w - 2 * s), y + 2 * s,
                      1.0f * s, 0xe5e7eb, 0.14f * alpha);
        fill_circle(x + 4 * s, y + h * 0.5f, 1.4f * s, 0x1f2937, 0.7f * alpha);
        fill_circle(x + w - 4 * s, y + h * 0.5f, 1.4f * s, 0x1f2937, 0.7f * alpha);
        round_stroke(x, y, w, h, r, 1.0f * s, 0xf1f5f9, 0.35f * alpha);
    } else if (b->type == BRICK_EXPLOSIVE) {
        fill_circle(x + w * 0.5f, y + h * 0.5f, h * 0.24f, 0xfff7ed, 0.8f * alpha);
        ring(x + w * 0.5f, y + h * 0.5f, h * 0.38f + pulse * h * 0.2f, 1.0f * s, 0xf0abfc,
             0.6f * alpha);
    } else if (b->type == BRICK_SPEED) {
        float cy = y + h * 0.5f;
        for (int i = 0; i < 2; i++) {
            float ox = x + w * (0.40f + i * 0.16f);
            draw_line(ox - 4 * s, cy - 4 * s, ox + 2 * s, cy, 2.0f * s, 0xecfeff, 0.7f * alpha);
            draw_line(ox + 2 * s, cy, ox - 4 * s, cy + 4 * s, 2.0f * s, 0xecfeff, 0.7f * alpha);
        }
    } else if (b->type == BRICK_GOLD) {
        float cx = x + w * 0.5f, cy = y + h * 0.5f, rr = h * 0.32f;
        float xs[4] = { cx, cx + rr * 0.6f, cx, cx - rr * 0.6f };
        float ys[4] = { cy - rr, cy, cy + rr, cy };
        quad(xs, ys, 0xfffbeb, 0.9f * alpha);
        float sweep = fmodf(G.frameCount * 0.02f + index * 0.13f, 2.0f);
        if (sweep < 1.0f)
            draw_line(x + w * sweep, y + 1 * s, x + w * sweep - h * 0.6f, y + h - 1 * s,
                      2.5f * s, 0xffffff, 0.45f * alpha);
        if (b->hits < b->maxHits)
            draw_line(x + w * 0.2f, y + h * 0.3f, x + w * 0.38f, y + h * 0.7f, 1.0f * s,
                      0x78350f, 0.6f * alpha);
    } else {
        if (b->hits >= 2) {
            /* armour: a bright rim per extra hit, and a pip per hit left */
            round_stroke(x + 1 * s, y + 1 * s, w - 2 * s, h - 2 * s, r, (float)(b->hits - 1) * 1.1f * s,
                         0xf8fafc, 0.42f * alpha);
        }
        if (b->maxHits >= 2) {
            float pr = fmaxf(1.2f, h * 0.11f);
            for (int k = 0; k < b->hits && k < 3; k++)
                fill_circle(x + w - (5.0f + k * 3.2f * pr) * s * 0.9f, y + h * 0.55f, pr,
                            0xffffff, 0.85f * alpha);
        }
    }
    if (b->type == BRICK_NORMAL && b->hits < b->maxHits) {
        float cx = x + w * 0.52f;
        draw_line(cx - w * 0.26f, y + h * 0.22f, cx + w * 0.08f, y + h * 0.70f,
                  1.1f * s, 0x451a03, 0.5f * alpha);
        draw_line(cx + w * 0.02f, y + h * 0.48f, cx + w * 0.30f, y + h * 0.32f,
                  1.0f * s, 0x451a03, 0.4f * alpha);
        if (b->hits == 1 && b->maxHits >= 3)
            draw_line(cx - w * 0.1f, y + h * 0.75f, cx - w * 0.32f, y + h * 0.45f,
                      1.0f * s, 0x451a03, 0.4f * alpha);
    }
}

static void draw_bricks(void)
{
    for (int i = 0; i < G.numBricks; i++) draw_brick(&G.bricks[i], i);
}

static void draw_paddle(void)
{
    Paddle *p = &G.paddle;
    float s = G.scale;
    float sq = p->squash;
    /* drawn a little deeper than the collision face, which is its top edge */
    float w = p->w * (1.0f + 0.05f * sq), h = p->h * 1.45f * (1.0f - 0.22f * sq);
    float x = p->x + (p->w - w) * 0.5f, y = p->y + p->h * 0.12f * sq;
    uint32_t core = p->shrinkTimer > 0.0f ? 0xf87171 : p->wideTimer > 0.0f ? 0x38bdf8 : 0x4ade80;
    if (p->catchTimer > 0.0f) core = 0xfbbf24;
    float r = h * 0.5f;
    fill_ellipse(x + w * 0.5f, y + h * 0.6f, w * 0.55f, h * 1.1f, core, 0.10f + 0.12f * sq);
    round_rect(x, y, w, h, r, 0x0f172a, 1.0f);
    round_rect(x + 1.5f * s, y + 1.5f * s, w - 3 * s, h - 3 * s, r - 1.5f * s, sr_scale_rgb(core, 0.55f), 1.0f);
    round_rect(x + h * 0.5f, y + h * 0.28f, w - h, h * 0.44f, h * 0.2f, core, 1.0f);
    round_rect(x + h * 0.6f, y + h * 0.30f, w - h * 1.2f, h * 0.14f, h * 0.07f, 0xffffff, 0.55f);
    round_rect(x + 3 * s, y + 1.2f * s, w - 6 * s, h * 0.16f, h * 0.08f, 0xffffff, 0.22f);
    /* metal end caps */
    for (int k = 0; k < 2; k++) {
        float cx = k ? x + w - r : x + r;
        fill_circle(cx, y + r, r, 0x94a3b8, 1.0f);
        fill_circle(cx, y + r, r * 0.72f, 0xe2e8f0, 1.0f);
        fill_circle(cx - r * 0.2f, y + r * 0.8f, r * 0.3f, 0xffffff, 0.9f);
        ring(cx, y + r, r * 0.86f, 1.0f * s, core, 0.8f);
    }
    if (p->laserTimer > 0.0f) {
        for (int k = 0; k < 2; k++) {
            float cx = k ? x + w - r : x + r;
            fill_rect(cx - 2.5f * s, y - 6 * s, 5 * s, 7 * s, 0x7f1d1d, 1.0f);
            fill_rect(cx - 1.2f * s, y - 7 * s, 2.4f * s, 3 * s, 0xfca5a5, 0.9f);
            fill_circle(cx, y - 7 * s, 3.5f * s, 0xf87171, 0.25f + 0.15f * sinf(G.frameCount * 0.3f));
        }
    }
    if (p->catchTimer > 0.0f) {
        for (float sx = x + h; sx < x + w - h; sx += 8 * s)
            fill_rect(sx, y + h * 0.32f, 3 * s, h * 0.36f, 0x78350f, 0.55f);
    }
}

static void draw_ball(const Ball *b)
{
    if (!b->active) return;
    float s = G.scale;
    bool fire = G.fireTimer > 0.0f;
    uint32_t glow = fire ? 0xfb923c : 0x38bdf8, mid = fire ? 0xfdba74 : 0x7dd3fc;
    if (b->attached && (G.state == GS_PLAYING || G.state == GS_PAUSED)) {
        float len = 108.0f * s;
        float ex = b->x + sinf(G.launchAngle) * len;
        float ey = b->y - cosf(G.launchAngle) * len;
        for (int i = 1; i <= 8; i++) {
            float t = (float)i / 8.0f;
            fill_circle(b->x + (ex - b->x) * t, b->y + (ey - b->y) * t, 1.6f * s,
                        0xfde68a, 0.6f * (1.0f - t * 0.7f));
        }
        float an = G.launchAngle;
        float hx = ex, hy = ey;
        float lx = hx - sinf(an + 0.5f) * 9 * s, ly = hy + cosf(an + 0.5f) * 9 * s;
        float rx = hx - sinf(an - 0.5f) * 9 * s, ry = hy + cosf(an - 0.5f) * 9 * s;
        draw_line(hx, hy, lx, ly, 2.0f * s, 0xfde68a, 0.8f);
        draw_line(hx, hy, rx, ry, 2.0f * s, 0xfde68a, 0.8f);
    }
    for (int i = 9; i >= 1; i--) {
        int idx = (b->trailHead + 10 - i) % 10;
        float a = (10 - i) / 10.0f;
        fill_circle(b->trailX[idx], b->trailY[idx], b->radius * (0.35f + a * 0.6f),
                    fire ? 0xfdba74 : 0x93c5fd, 0.04f + a * 0.09f);
    }
    float sq = b->squash * 0.25f;
    fill_circle(b->x, b->y, b->radius * 3.6f, glow, 0.08f);
    fill_circle(b->x, b->y, b->radius * 1.7f, mid, 0.25f);
    fill_ellipse(b->x, b->y, b->radius * (1.0f + sq), b->radius * (1.0f - sq), 0xf8fafc, 1.0f);
    fill_circle(b->x - b->radius * 0.28f, b->y - b->radius * 0.32f,
                fmaxf(1.0f, b->radius * 0.32f), 0xffffff, 0.9f);
    if (b->attached) {
        ring(b->x, b->y, b->radius + 7 * s + sinf(G.frameCount * 0.12f) * 2 * s,
             1.0f * s, C_GOLD, 0.5f);
    }
}

static void draw_balls(void)
{
    for (int i = 0; i < MAX_BALLS; i++) draw_ball(&G.balls[i]);
}

static void capsule_pill(float cx, float cy, float w, float h, int type, float a)
{
    float s = G.scale;
    uint32_t col = powerup_color(type);
    bool bad = game_capsule_is_bad(type);
    round_rect(cx - w * 0.5f - 4 * s, cy - h * 0.5f - 4 * s, w + 8 * s, h + 8 * s, h, col, 0.14f * a);
    round_rect(cx - w * 0.5f, cy - h * 0.5f, w, h, h * 0.5f, bad ? 0x2a0a0a : 0x0b1220, 0.95f * a);
    round_stroke(cx - w * 0.5f, cy - h * 0.5f, w, h, h * 0.5f, 1.4f * s, col, 0.9f * a);
    int icon = (int)(h * 1.25f);
    if (!blit_icon(type, cx, cy, icon, a)) {
        char label[2] = { POWERUP_NAMES[type][0], 0 };
        sr_text_center(&canvas, cx + OX, cy - 8 + OY, label, col, a, 1);
    }
}

static void draw_powerups(void)
{
    float s = G.scale;
    for (int i = 0; i < MAX_POWERUPS; i++) {
        Powerup *u = &G.powerups[i];
        if (!u->active) continue;
        float bob = sinf(u->phase) * 1.5f * s;
        capsule_pill(u->x, u->y + bob, 40.0f * s, 18.0f * s, u->type, 1.0f);
    }
}

static void draw_shots(void)
{
    float s = G.scale;
    for (int i = 0; i < MAX_SHOTS; i++) {
        const Shot *sh = &G.shots[i];
        if (!sh->active) continue;
        draw_line(sh->x, sh->y, sh->x, sh->y + 14 * s, 5 * s, 0xef4444, 0.3f);
        draw_line(sh->x, sh->y, sh->x, sh->y + 12 * s, 2 * s, 0xfee2e2, 1.0f);
    }
}

static void draw_particles(void)
{
    for (int i = 0; i < MAX_PARTICLES; i++) {
        Particle *p = &G.particles[i];
        if (!p->active) continue;
        float a = p->maxLife > 0 ? clampf(p->life / p->maxLife, 0, 1) : 1;
        if (p->kind == 3) {
            float t = 1.0f - a;
            ring(p->x, p->y, p->size * (0.3f + t), 2.0f * G.scale * a + 0.5f, p->color, a * 0.8f);
            continue;
        }
        if (p->kind == 1) {
            float hw = p->size * 0.6f, hh = p->size * 0.35f;
            float c = cosf(p->angle), sn = sinf(p->angle);
            float xs[4], ys[4];
            static const float cx[4] = { -1, 1, 1, -1 }, cy[4] = { -1, -1, 1, 1 };
            for (int k = 0; k < 4; k++) {
                xs[k] = p->x + cx[k] * hw * c - cy[k] * hh * sn;
                ys[k] = p->y + cx[k] * hw * sn + cy[k] * hh * c;
            }
            quad(xs, ys, p->color, fminf(1.0f, a * 1.4f));
            continue;
        }
        float size = fmaxf(1.0f, p->size * (0.35f + 0.65f * a));
        if (p->kind == 2) fill_circle(p->x, p->y, size, p->color, a * 0.8f);
        else if (size < 2.2f) fill_rect(p->x, p->y, size, size, p->color, a);
        else fill_circle(p->x, p->y, size * 0.5f, p->color, a);
    }
}

static void draw_popups(void)
{
    for (int i = 0; i < MAX_POPUPS; i++) {
        const Popup *u = &G.popups[i];
        if (!u->active) continue;
        float a = clampf(u->life / u->maxLife * 2.0f, 0.0f, 1.0f);
        int sc = u->big ? TS + (TS > 1 ? 0 : 1) : TS;
        float pop = u->maxLife - u->life < 0.12f ? (u->maxLife - u->life) / 0.12f : 1.0f;
        text_center(u->x, u->y - 8.0f * sc * pop, u->text, u->color, a, sc);
    }
}

/* ---------- UI building blocks (no shake) ---------- */

static void ui_add(float x, float y, float w, float h, int row)
{
    if (G.uiCount >= MAX_UI_ROWS) return;
    G.ui[G.uiCount++] = (UiRect){ x, y, w, h, row };
}

static void panel(float x, float y, float w, float h, uint32_t ac)
{
    float s = G.scale;
    for (int i = 4; i >= 1; i--)
        round_stroke(x - i * 3 * s, y - i * 3 * s, w + i * 6 * s, h + i * 6 * s, (12 + i * 3) * s,
                     2.0f * s, ac, 0.025f * (5 - i));
    round_rect(x, y, w, h, 12 * s, C_PANEL, 0.90f);
    round_rect(x, y, w, 3 * s, 2 * s, ac, 0.0f);
    round_stroke(x, y, w, h, 12 * s, 1.6f * s, ac, 0.55f);
    fill_rect(x + 20 * s, y + 1 * s, w - 40 * s, 1.5f * s, 0xffffff, 0.10f);
}

/* ---------- transitions ----------
 * Render-side only, so they never touch the simulation: a screen that opens
 * eases its panel up into place, and entering or leaving play, or moving to
 * the next level, fades through black. Headless renders skip them so the
 * fixtures show each screen settled. */
static int seenState = -1, seenLevel = -1;
static unsigned long stateFrame, fadeFrame;
static bool fadeActive;
static bool showTransitions;    /* render-test fixtures of a transition */

void render_show_transitions(bool on)
{
    showTransitions = on;
    seenState = seenLevel = -1;
    fadeActive = false;
}

static bool skip_transitions(void) { return G.headless && !showTransitions; }

static float since(unsigned long frame)
{
    return (float)(G.frameCount - frame) * TICK_DT;
}

static void track_transitions(void)
{
    if (skip_transitions()) {
        seenState = G.state;
        seenLevel = G.level;
        fadeActive = false;
        return;
    }
    if (seenState < 0) {
        seenState = G.state;
        seenLevel = G.level;
        return;
    }
    if (G.state != seenState) {
        bool play = G.state == GS_PLAYING || G.state == GS_BALL_LOST || G.state == GS_LEVEL_CLEAR;
        bool wasPlay = seenState == GS_PLAYING || seenState == GS_BALL_LOST ||
                       seenState == GS_LEVEL_CLEAR;
        bool menuHop = (seenState == GS_PAUSED || G.state == GS_PAUSED);
        if (!menuHop && (seenState == GS_TITLE) != (G.state == GS_TITLE) && (play || wasPlay)) {
            fadeFrame = G.frameCount;
            fadeActive = true;
        }
        stateFrame = G.frameCount;
        seenState = G.state;
    }
    if (G.level != seenLevel) {
        if (G.state == GS_PLAYING && seenLevel > 0 && !fadeActive) {
            fadeFrame = G.frameCount;
            fadeActive = true;
        }
        seenLevel = G.level;
    }
}

/* 0..1: how far the current screen's panel has eased in */
static float panel_ease(void)
{
    if (skip_transitions()) return 1.0f;
    float t = clampf(since(stateFrame) / 0.22f, 0.0f, 1.0f);
    return 1.0f - (1.0f - t) * (1.0f - t) * (1.0f - t);
}

static void draw_fade(void)
{
    if (!fadeActive) return;
    float t = since(fadeFrame) / 0.45f;
    if (t >= 1.0f) { fadeActive = false; return; }
    float a = 1.0f - t;
    fill_rect(0, 0, W, H, 0x000000, 0.9f * a * a);
}

static void center_panel(float w, float h, float *px, float *py, uint32_t ac)
{
    float e = panel_ease();
    *px = floorf((W - w) * 0.5f);
    *py = floorf((H - h) * 0.5f + (1.0f - e) * 26.0f * G.scale);
    panel(*px, *py, w, h, ac);
}

static float row_height(void) { return 16.0f * TS + 14.0f * G.scale; }

/* One menu row: label, optional value with arrows; registers a hit rect. */
static void menu_row(float cx, float width, float y, const char *label, const char *value,
                     bool selected, int row, bool dim)
{
    float s = G.scale, rh = row_height();
    uint32_t ac = accent();
    if (selected) {
        float pulse = 0.5f + 0.5f * sinf(G.frameCount * 0.12f);
        round_rect(cx - width * 0.5f, y, width, rh - 4 * s, 6 * s, ac, 0.16f + 0.05f * pulse);
        round_stroke(cx - width * 0.5f, y, width, rh - 4 * s, 6 * s, 1.2f * s, ac, 0.65f);
        fill_rect(cx - width * 0.5f + 8 * s, y + 6 * s, 3 * s, rh - 16 * s, C_GOLD, 0.9f);
    }
    float ty = y + (rh - 4 * s - 16.0f * TS) * 0.5f;
    uint32_t col = dim ? C_DIMMER : selected ? 0xfffbeb : 0xcbd5e1;
    if (value) {
        text(cx - width * 0.5f + 24 * s, ty, label, col, 1.0f, TS);
        char v[48];
        snprintf(v, sizeof v, selected ? "<  %s  >" : "%s", value);
        text_right(cx + width * 0.5f - 18 * s, ty, v, selected ? C_GOLD : C_DIM, 1.0f, TS);
    } else {
        text_center(cx, ty, label, col, 1.0f, TS);
    }
    ui_add(cx - width * 0.5f, y, width, rh - 4 * s, row);
}

/* A line of small text on a dark pill, readable over any backdrop. */
static void note_line(float cx, float y, const char *s, uint32_t col, int scale)
{
    float w = (float)sr_text_width_in(SR_FONT_COMPACT_7X14, s, scale);
    float h = 14.0f * scale;
    float pad = 8.0f * G.scale;
    round_rect(cx - w * 0.5f - pad, y - pad * 0.45f, w + pad * 2, h + pad * 0.9f, h * 0.5f,
               0x02030a, 0.62f);
    sr_text_center_in(SR_FONT_COMPACT_7X14, &canvas, cx, y, s, col, 1.0f, scale);
}

static void hint(float cx, float y, const char *s)
{
    note_line(cx, y, s, C_DIM, 1);
}

/* ---------- HUD ---------- */

static void format_time(char *buf, size_t n, float seconds)
{
    int t = (int)ceilf(fmaxf(0.0f, seconds));
    snprintf(buf, n, "%d:%02d", t / 60, t % 60);
}

static const char *level_label(char *buf, size_t n)
{
    if (G.mode == MODE_CAMPAIGN) {
        int z = game_zone_of_level(G.level);
        const LevelDef *d = levels_get(G.level);
        snprintf(buf, n, "%d-%d %s", z + 1, (G.level - 1) % LEVELS_PER_ZONE + 1, d ? d->name : "");
    } else if (G.mode == MODE_RUSH) {
        snprintf(buf, n, "WAVE %d", G.level);
    } else {
        snprintf(buf, n, "LEVEL %d", G.level);
    }
    return buf;
}

static int effect_chips(int *types, float *fracs)
{
    const Paddle *p = &G.paddle;
    int n = 0;
#define CHIP(cond, t, f) do { if (cond) { types[n] = (t); fracs[n] = clampf((f), 0, 1); n++; } } while (0)
    CHIP(p->wideTimer > 0, PU_WIDE, p->wideTimer / 11.5f);
    CHIP(p->shrinkTimer > 0, PU_SHRINK, p->shrinkTimer / 9.0f);
    CHIP(G.slowTimer > 0, PU_SLOW, G.slowTimer / 8.0f);
    CHIP(G.speedBoostTimer > 0, PU_FAST, G.speedBoostTimer / 8.0f);
    CHIP(p->shieldTimer > 0, PU_SHIELD, p->shieldTimer / 12.0f);
    CHIP(p->laserTimer > 0, PU_LASER, p->laserTimer / 10.0f);
    CHIP(p->catchTimer > 0, PU_CATCH, p->catchTimer / 12.0f);
    CHIP(G.fireTimer > 0, PU_FIRE, G.fireTimer / 7.0f);
#undef CHIP
    return n;
}

static void draw_hud(void)
{
    float s = G.scale;
    char buf[96];
    float barH = fmaxf(G.playY - 10 * s, 16.0f * TS + 8);
    fill_rect(0, 0, W, barH, 0x02030a, 0.55f);
    fill_rect(0, barH - 1, W, 1, accent(), 0.25f);
    float ty = (barH - 16.0f * TS) * 0.5f;
    float x = G.playX;

    /* score */
    sr_text_in(SR_FONT_COMPACT_7X14, &canvas, x, ty + 16.0f * TS - 14, "SCORE", C_DIMMER, 1.0f, 1);
    snprintf(buf, sizeof buf, "%07d", (int)(G.displayScore + 0.5f));
    text_shadow(x + 46, ty, buf, C_TEXT, 1.0f, TS);
    x += 46 + text_w(buf, TS) + 22 * s;

    int best = G.records.top[G.mode][0].score;
    if (G.score > best && !G.assisted && !G.demo) best = G.score;
    sr_text_in(SR_FONT_COMPACT_7X14, &canvas, x, ty + 16.0f * TS - 14, "BEST", C_DIMMER, 1.0f, 1);
    snprintf(buf, sizeof buf, "%07d", best);
    text_shadow(x + 38, ty, buf, 0xa5b4fc, 1.0f, TS);

    /* centre: level name or the rush clock */
    if (G.mode == MODE_RUSH) {
        format_time(buf, sizeof buf, G.rushTime);
        bool low = G.rushTime < 20.0f;
        uint32_t col = low && (G.frameCount / 15) % 2 ? 0xf87171 : C_GOLD;
        int cs = TS + 1;
        float cy = (barH - 16.0f * cs) * 0.5f;
        if (cy < 0) { cs = TS; cy = ty; }
        text_center(W * 0.5f, cy, buf, col, 1.0f, cs);
    } else {
        char lb[64];
        text_center(W * 0.5f, ty, level_label(lb, sizeof lb), accent(), 1.0f, TS);
    }

    /* right: lives as orbs, then a pause button for the mouse */
    float rx = G.playX + G.playW;
    float pb = barH * 0.62f;
    float pbx = rx - pb, pby = (barH - pb) * 0.5f;
    round_rect(pbx, pby, pb, pb, 5 * s, 0xffffff, 0.08f);
    fill_rect(pbx + pb * 0.32f, pby + pb * 0.25f, pb * 0.12f, pb * 0.5f, C_DIM, 1.0f);
    fill_rect(pbx + pb * 0.56f, pby + pb * 0.25f, pb * 0.12f, pb * 0.5f, C_DIM, 1.0f);
    ui_add(pbx, pby, pb, pb, -3);
    rx = pbx - 16 * s;
    if (G.mode != MODE_RUSH) {
        float r = 5.0f * s * (TS > 1 ? 1.2f : 1.0f);
        int shown = G.lives < 9 ? G.lives : 9;
        for (int i = 0; i < shown; i++) {
            float cx = rx - r - i * (r * 2.6f), cy = barH * 0.5f;
            fill_circle(cx, cy, r * 1.8f, 0x38bdf8, 0.10f);
            fill_circle(cx, cy, r, i == 0 && G.lives == 1 ? 0xfca5a5 : 0xf8fafc, 1.0f);
            fill_circle(cx - r * 0.3f, cy - r * 0.3f, r * 0.35f, 0xffffff, 1.0f);
        }
    }

    /* combo meter under the bar */
    if (G.combo >= 3 && G.comboTimer > 0.0f && G.state == GS_PLAYING) {
        snprintf(buf, sizeof buf, "COMBO x%d", G.combo);
        float cw = 150.0f * s;
        float cx = G.playX + G.playW - cw - 10 * s, cy = G.playY + 8 * s;
        round_rect(cx, cy, cw, 22 * s + 16 * (TS - 1), 6 * s, 0x2e1065, 0.75f);
        round_rect(cx, cy + 18 * s + 16 * (TS - 1), cw * clampf(G.comboTimer / 2.1f, 0, 1), 4 * s,
                   2 * s, 0xf9a8d4, 0.95f);
        text_center(cx + cw * 0.5f, cy + 2 * s, buf, 0xf9a8d4, 1.0f, TS);
    }

    /* bottom strip: active effects as icon chips, then a contextual hint */
    float by = G.playY + G.playH + 8 * s;
    float bh = H - by;
    int types[8];
    float fr[8];
    int n = effect_chips(types, fr);
    float chip = fminf(bh - 6 * s, 26.0f * s);
    float cxp = G.playX;
    for (int i = 0; i < n; i++) {
        float cw = chip * 2.6f;
        float cy = by + (bh - chip) * 0.5f;
        uint32_t col = powerup_color(types[i]);
        round_rect(cxp, cy, cw, chip, chip * 0.3f, 0x0b1220, 0.85f);
        round_rect(cxp + chip, cy + chip * 0.62f, (cw - chip - 4 * s) * fr[i], chip * 0.18f,
                   chip * 0.09f, col, 0.95f);
        if (!blit_icon(types[i], cxp + chip * 0.5f, cy + chip * 0.5f, (int)(chip * 0.9f), 1.0f))
            text(cxp + 4, cy + 2, POWERUP_NAMES[types[i]], col, 1.0f, 1);
        sr_text_in(SR_FONT_COMPACT_7X14, &canvas, cxp + chip, cy + 1, POWERUP_NAMES[types[i]],
                   col, 0.9f, 1);
        cxp += cw + 6 * s;
    }
    if (G.demo || G.state == GS_GAMEOVER || G.state == GS_VICTORY) return;
    const char *help;
    if (G.controller != PLAYER_YOU)
        help = "N take the paddle   P pause   M sound";
    else if (G.paddle.laserTimer > 0.0f)
        help = "HOLD SPACE / CLICK fire lasers   P pause";
    else if (W < 900)
        help = "ARROWS/MOUSE move   SPACE launch   P pause";
    else
        help = "ARROWS / A D / MOUSE move   SPACE / CLICK launch   WHEEL / DOWN aim   P pause   M sound";
    float hw = (float)sr_text_width_in(SR_FONT_COMPACT_7X14, help, 1);
    if (cxp + 10 * s < G.playX + G.playW - hw)
        sr_text_in(SR_FONT_COMPACT_7X14, &canvas, G.playX + G.playW - hw, by + (bh - 14) * 0.5f,
                   help, C_DIMMER, 1.0f, 1);
}

/* ---------- screens ---------- */

static void draw_wordmark(float cy, int scale)
{
    glow_text(W * 0.5f, cy, "KILIX BROKEOUT", scale, 0xf0f9ff, 0x7dd3fc, 0x38bdf8, 1.0f);
}

static void draw_emblem(float cx, float cy, int size, float a)
{
    const sr_canvas *e = sprite(ART_EMBLEM, -1, size);
    float bob = sinf(G.frameCount * 0.035f) * 4.0f * G.scale;
    if (e) {
        fill_circle(cx, cy + bob, size * 0.42f, 0x38bdf8, 0.06f * a);
        sr_blit_alpha(&canvas, e, (int)(cx - size * 0.5f), (int)(cy - size * 0.5f + bob), a);
    } else {
        float s = G.scale;
        for (int r = 0; r < 3; r++) {
            uint32_t col = r == 0 ? 0xfacc15 : r == 1 ? 0xf97316 : 0x22d3ee;
            round_rect(cx - size * 0.35f, cy - size * 0.3f + r * size * 0.22f + bob, size * 0.7f,
                       size * 0.18f, 4 * s, col, 0.9f * a);
        }
        fill_circle(cx - size * 0.2f, cy + size * 0.25f + bob, size * 0.1f, 0xffffff, a);
    }
}

static const char *mode_blurb(int mode)
{
    switch (mode) {
    case MODE_CAMPAIGN: return "24 designed levels across three zones";
    case MODE_RUSH: return "three minutes - every wave buys time";
    default: return "endless procedural levels, ever faster";
    }
}

/* attract mode: the game runs underneath; a slim banner on top */
static void draw_demo_banner(void)
{
    /* in the bottom bar, where the controls hint goes, clear of the play */
    float top = G.playY + G.playH;
    float y = top + (H - top - 14.0f * TS) * 0.5f;
    float a = 0.65f + 0.35f * sinf(G.frameCount * 0.08f);
    note_line(W * 0.5f, y, "DEMO   -   PRESS ANY KEY TO PLAY", sr_mix(0x64748b, 0xf8fafc, a), TS);
}

static void draw_title(void)
{
    float s = G.scale;
    if (G.demo) return;
    int big = H >= 900 ? 6 : H >= 720 ? 5 : H >= 560 ? 4 : 3;
    int esize = (int)(H * 0.20f);
    float top = H * 0.05f;
    draw_emblem(W * 0.5f, top + esize * 0.5f, esize, 1.0f);
    float wy = top + esize + 6 * s;
    draw_wordmark(wy, big);
    float tagY = wy + 16.0f * big + 8 * s;
    sr_text_center_in(SR_FONT_COMPACT_7X14, &canvas, W * 0.5f, tagY,
                      "A BRICK BREAKER FOR KITTY GRAPHICS TERMINALS", 0x93c5fd, 0.9f, 1);

    /* menu panel */
    int rows[MENU_ROWS], n = 0;
    for (int r = 0; r < MENU_ROWS; r++) if (ui_title_row_visible(r)) rows[n++] = r;
    float rh = row_height();
    float pw = fminf(W - 40 * s, 430 * s + 120 * (TS - 1));
    float ph = n * rh + 22 * s;
    float px = (W - pw) * 0.5f;
    float py = tagY + 14.0f + 16 * s;
    if (py + ph > H - 60 * s) py = H - 60 * s - ph;
    panel(px, py, pw, ph, accent());
    static const char *labels[MENU_ROWS] = { "PLAY", "MODE", "START ZONE", "PLAYER", "SETTINGS",
                                             "HOW TO PLAY", "RECORDS", "QUIT" };
    char zone[40];
    snprintf(zone, sizeof zone, "%d %s", G.startZone + 1, game_zone_name(G.startZone));
    for (int i = 0; i < n; i++) {
        int r = rows[i];
        const char *value = r == MENU_MODE ? MODE_NAMES[G.settings.mode]
                          : r == MENU_ZONE ? zone
                          : r == MENU_PLAYER ? PLAYER_NAMES[G.player] : NULL;
        menu_row(W * 0.5f, pw - 24 * s, py + 11 * s + i * rh, labels[r], value, r == G.menuRow, r,
                 false);
    }

    /* the line under the panel describes what is selected */
    char line[96];
    const char *note;
    if (G.menuRow == MENU_MODE || G.menuRow == MENU_START || G.menuRow == MENU_ZONE) {
        int best = G.records.top[G.settings.mode][0].score;
        if (best > 0) snprintf(line, sizeof line, "%s   -   BEST %d", mode_blurb(G.settings.mode), best);
        else snprintf(line, sizeof line, "%s", mode_blurb(G.settings.mode));
        note = line;
    } else if (G.menuRow == MENU_PLAYER) {
        note = G.player == PLAYER_NEURAL
            ? (player_neural_ready() ? "a trained network plays - press N in a game to take over"
                                     : "neural player unavailable: the autopilot plays instead")
            : G.player == PLAYER_AUTOPILOT ? "the scripted autopilot plays - press N to take over"
            : "you hold the paddle";
    } else {
        note = "ARROWS / MOUSE select   LEFT RIGHT change   ENTER choose";
    }
    note_line(W * 0.5f, py + ph + 10 * s + 8.0f * G.scale, note, 0xcbd5e1, TS);
    hint(W * 0.5f, H - 22 * s - 14.0f * (TS - 1), "v1.0   -   M sound   -   idle a while for a demo");
}

static void draw_settings(void)
{
    float s = G.scale, rh = row_height();
    float pw = fminf(W - 40 * s, 470 * s + 120 * (TS - 1));
    float ph = SET_ROWS * rh + 96 * s + 16 * (TS + 1);
    float px, py;
    center_panel(pw, ph, &px, &py, accent());
    glow_text(W * 0.5f, py + 16 * s, "SETTINGS", TS + 1, 0xf0f9ff, accent(), accent(), 1.0f);
    static const char *labels[SET_ROWS] = { "VOLUME", "SOUND", "DIFFICULTY", "SCREEN SHAKE",
                                            "PARTICLES", "MOUSE CONTROL", "BACKDROP", "BACK" };
    static const char *backdropNames[BACKDROP_COUNT] = { "AUTO", "ART", "PLAIN" };
    char vol[24];
    int v = G.settings.volume;
    snprintf(vol, sizeof vol, "%d", v);
    const char *values[SET_ROWS] = {
        vol, G.settings.muted ? "OFF" : "ON", DIFF_NAMES[G.settings.difficulty],
        G.settings.shake ? "ON" : "OFF", G.settings.fullParticles ? "FULL" : "LOW",
        G.settings.mouse ? "ON" : "OFF", backdropNames[G.settings.backdrop % BACKDROP_COUNT], NULL
    };
    float y0 = py + 40 * s + 16 * (TS + 1);
    for (int r = 0; r < SET_ROWS; r++)
        menu_row(W * 0.5f, pw - 24 * s, y0 + r * rh, labels[r], values[r], r == G.setRow, r, false);
    /* the volume slider sits between the label and the number */
    {
        float sw = pw * 0.36f, sh = 6 * s;
        float sx = W * 0.5f - sw * 0.35f, sy = y0 + (rh - 4 * s) * 0.5f - sh * 0.5f;
        for (int i = 0; i < 10; i++) {
            float bx = sx + i * sw / 10.0f;
            round_rect(bx, sy, sw / 10.0f - 3 * s, sh, 2 * s, i < v ? accent() : 0x334155,
                       i < v ? 0.95f : 0.8f);
        }
    }
    const char *note = G.setRow == SET_DIFFICULTY
        ? (G.returnState == GS_PAUSED ? "difficulty applies from the next run"
           : G.settings.difficulty == DIFF_EASY ? "5 lives, a slower ball, no bad capsules"
           : G.settings.difficulty == DIFF_HARD ? "2 lives, a faster ball, more bad capsules"
           : "3 lives - the game as designed")
        : G.setRow == SET_MOUSE ? "the paddle follows the pointer; click launches"
        : G.setRow == SET_BACKDROP ? (G.inlineFrames ? "AUTO: plain here, frames travel inline"
                                                     : "AUTO: art, unless frames travel inline")
        : "LEFT RIGHT change   ESC back   saved automatically";
    sr_text_center_in(SR_FONT_COMPACT_7X14, &canvas, W * 0.5f, py + ph - 26 * s, note, C_DIM, 1.0f, 1);
}

static void tabs(float cx, float y, const char *const *names, int count, int active, int rowBase)
{
    float s = G.scale;
    float tw = 0;
    for (int i = 0; i < count; i++) tw += text_w(names[i], TS) + 28 * s;
    float x = cx - tw * 0.5f;
    for (int i = 0; i < count; i++) {
        float w = text_w(names[i], TS) + 20 * s;
        float h = 16.0f * TS + 10 * s;
        if (i == active) {
            round_rect(x, y, w, h, 6 * s, accent(), 0.22f);
            round_stroke(x, y, w, h, 6 * s, 1.2f * s, accent(), 0.8f);
        }
        text(x + 10 * s, y + 5 * s, names[i], i == active ? C_TEXT : C_DIMMER, 1.0f, TS);
        ui_add(x, y, w, h, rowBase + i);
        x += w + 8 * s;
    }
}

static void legend_brick(float x, float y, float w, float h, int type, int hits)
{
    Brick b = { .alive = true, .type = type, .hits = hits, .maxHits = hits,
                .x = x, .y = y, .w = w, .h = h };
    float it = G.introTimer;
    G.introTimer = 0.0f;
    draw_brick(&b, 3);
    G.introTimer = it;
}

static void draw_help(void)
{
    float s = G.scale;
    float pw = fminf(W - 40 * s, 760 * s), ph = fminf(H - 40 * s, 470 * s);
    float px, py;
    center_panel(pw, ph, &px, &py, accent());
    static const char *names[HELP_PAGES] = { "CONTROLS", "BRICKS", "CAPSULES" };
    tabs(W * 0.5f, py + 16 * s, names, HELP_PAGES, G.helpPage, 100);
    float y = py + 40 * s + 16 * TS;
    float lx = px + 40 * s;
    float lh = 16.0f * TS + 10 * s;
    if (G.helpPage == 0) {
        static const char *rows[][2] = {
            { "LEFT RIGHT / A D", "move the paddle (hold)" },
            { "MOUSE", "the paddle follows the pointer" },
            { "SPACE / ENTER / UP / CLICK", "launch the ball, fire lasers" },
            { "LEFT RIGHT before launch", "aim  (DOWN centres, WHEEL aims)" },
            { "P / ESC", "pause menu" },
            { "N", "swap with the computer player" },
            { "M", "sound on / off" },
            { "GAMEPAD", "stick/d-pad move, A launch, START pause" },
        };
        for (size_t i = 0; i < sizeof rows / sizeof rows[0]; i++) {
            text(lx, y + i * lh, rows[i][0], C_GOLD, 1.0f, TS);
            text(px + pw * 0.48f, y + i * lh, rows[i][1], 0xe2e8f0, 1.0f, TS);
        }
    } else if (G.helpPage == 1) {
        struct { int type, hits; const char *text; } rows[] = {
            { BRICK_NORMAL, 1, "takes one hit" },
            { BRICK_NORMAL, 2, "takes two hits" },
            { BRICK_NORMAL, 3, "takes three hits" },
            { BRICK_METAL, 99, "metal: unbreakable - except by a fire ball" },
            { BRICK_EXPLOSIVE, 1, "explosive: blasts its neighbours" },
            { BRICK_SPEED, 1, "overdrive: speeds the ball, drops SLOW" },
            { BRICK_GOLD, 2, "gold: big points, always drops a capsule" },
        };
        float bw = 70 * s, bh = 18 * s;
        for (size_t i = 0; i < sizeof rows / sizeof rows[0]; i++) {
            legend_brick(lx, y + i * lh + 1, bw, bh, rows[i].type, rows[i].hits);
            text(lx + bw + 24 * s, y + i * lh, rows[i].text, 0xe2e8f0, 1.0f, TS);
        }
        sr_text_center_in(SR_FONT_COMPACT_7X14, &canvas, W * 0.5f, y + 7 * lh + 6 * s,
                          "some rows drift side to side - clear every breakable brick to advance",
                          C_DIM, 1.0f, 1);
    } else {
        static const char *desc[PU_COUNT] = {
            "wider paddle", "slower ball", "two more balls", "a floor that saves the ball",
            "paddle lasers", "the paddle catches the ball", "the ball smashes through bricks",
            "one extra life", "BAD: narrow paddle", "BAD: faster ball",
        };
        float colW = (pw - 60 * s) * 0.5f;
        int icon = (int)(16.0f * TS + 8 * s);
        for (int t = 0; t < PU_COUNT; t++) {
            float cx = lx + (t % 2) * colW, cy = y + (t / 2) * (lh + 6 * s);
            if (!blit_icon(t, cx + icon * 0.5f, cy + 8.0f * TS, icon, 1.0f))
                capsule_pill(cx + icon * 0.5f, cy + 8.0f * TS, icon * 1.6f, icon * 0.6f, t, 1.0f);
            text(cx + icon + 10 * s, cy, POWERUP_NAMES[t], powerup_color(t), 1.0f, TS);
            sr_text_in(SR_FONT_COMPACT_7X14, &canvas, cx + icon + 10 * s + text_w("SHRINK ", TS),
                       cy + 16.0f * TS - 14, desc[t], game_capsule_is_bad(t) ? 0xfca5a5 : C_DIM,
                       1.0f, 1);
        }
    }
    hint(W * 0.5f, py + ph - 24 * s, "LEFT RIGHT / CLICK page   ESC back");
    ui_add(px, py + ph - 34 * s, pw, 34 * s, -2);
}

static void format_day(char *buf, size_t n, uint32_t day)
{
    if (day == 0) { snprintf(buf, n, "--"); return; }
    time_t t = (time_t)day * 86400;
    struct tm tm;
    if (!gmtime_r(&t, &tm)) { snprintf(buf, n, "--"); return; }
    snprintf(buf, n, "%04d-%02d-%02d", tm.tm_year + 1900, tm.tm_mon + 1, tm.tm_mday);
}

static void draw_records(void)
{
    float s = G.scale;
    float pw = fminf(W - 40 * s, 820 * s), ph = fminf(H - 40 * s, 500 * s);
    float px, py;
    center_panel(pw, ph, &px, &py, accent());
    tabs(W * 0.5f, py + 16 * s, MODE_NAMES, MODE_COUNT, G.recordsMode, 100);
    float y = py + 44 * s + 16 * TS;
    float lh = fminf(16.0f * TS + 8 * s, (ph - 120 * s - 16 * TS) / 11.0f);
    float tx = px + 30 * s, tw = pw * 0.58f;
    float cols[5] = { tx, tx + 40 * s * TS, tx + tw * 0.40f, tx + tw * 0.62f, tx + tw * 0.80f };
    sr_text_in(SR_FONT_COMPACT_7X14, &canvas, cols[1], y, "SCORE", C_DIMMER, 1.0f, 1);
    sr_text_in(SR_FONT_COMPACT_7X14, &canvas, cols[2], y, "LEVEL", C_DIMMER, 1.0f, 1);
    sr_text_in(SR_FONT_COMPACT_7X14, &canvas, cols[3], y, "SKILL", C_DIMMER, 1.0f, 1);
    sr_text_in(SR_FONT_COMPACT_7X14, &canvas, cols[4], y, "DATE", C_DIMMER, 1.0f, 1);
    y += 20 * s;
    const Record *t = G.records.top[G.recordsMode];
    for (int i = 0; i < RECORDS_PER_MODE; i++) {
        char b[32];
        float ry = y + i * lh;
        uint32_t col = i == 0 ? C_GOLD : i < 3 ? 0xe2e8f0 : C_DIM;
        if (i % 2 == 0) fill_rect(tx - 8 * s, ry - 3 * s, tw + 10 * s, lh, 0xffffff, 0.03f);
        snprintf(b, sizeof b, "%2d", i + 1);
        text(cols[0], ry, b, col, 1.0f, TS);
        if (t[i].score <= 0) {
            text(cols[1], ry, "-------", C_DIMMER, 1.0f, TS);
            continue;
        }
        snprintf(b, sizeof b, "%7d", t[i].score);
        text(cols[1], ry, b, col, 1.0f, TS);
        snprintf(b, sizeof b, "%d", t[i].level);
        text(cols[2], ry, b, col, 1.0f, TS);
        sr_text_in(SR_FONT_COMPACT_7X14, &canvas, cols[3], ry + 1, DIFF_NAMES[t[i].difficulty], col, 1.0f, 1);
        format_day(b, sizeof b, t[i].day);
        sr_text_in(SR_FONT_COMPACT_7X14, &canvas, cols[4], ry + 1, b, col, 1.0f, 1);
    }

    /* lifetime stats */
    float sx = tx + tw + 30 * s, sy = py + 44 * s + 16 * TS;
    const Records *r = &G.records;
    char lines[8][48];
    snprintf(lines[0], 48, "GAMES        %u", r->games);
    snprintf(lines[1], 48, "BRICKS       %u", r->bricks);
    snprintf(lines[2], 48, "LEVELS       %u", r->levels);
    snprintf(lines[3], 48, "CAPSULES     %u", r->capsules);
    snprintf(lines[4], 48, "BEST COMBO   %u", r->bestCombo);
    snprintf(lines[5], 48, "TIME PLAYED  %uh %02um", r->seconds / 3600u, (r->seconds / 60u) % 60u);
    snprintf(lines[6], 48, "CAMPAIGN     %d/%d", r->campaignReached, CAMPAIGN_LEVELS);
    snprintf(lines[7], 48, "VICTORIES    %u", r->victories);
    text(sx, sy, "LIFETIME", accent(), 1.0f, TS);
    for (int i = 0; i < 8; i++)
        sr_text_in(SR_FONT_COMPACT_7X14, &canvas, sx, sy + 28 * s + 16.0f * (TS - 1) + i * 22 * s,
                   lines[i], 0xcbd5e1, 1.0f, 1);
    hint(W * 0.5f, py + ph - 24 * s, "LEFT RIGHT mode   ESC back   runs a computer helped with are not recorded");
    ui_add(px, py + ph - 34 * s, pw, 34 * s, -2);
}

static void draw_pause(void)
{
    static const char *items[PAUSE_ROWS] = { "RESUME", "RESTART", "SETTINGS", "HOW TO PLAY",
                                             "MAIN MENU", "QUIT" };
    float s = G.scale, rh = row_height();
    fill_rect(0, 0, W, H, 0x000000, 0.45f);
    float pw = fminf(W - 40 * s, 360 * s + 80 * (TS - 1));
    float ph = PAUSE_ROWS * rh + 70 * s + 16 * TS;
    float px, py;
    center_panel(pw, ph, &px, &py, accent());
    glow_text(W * 0.5f, py + 16 * s, "PAUSED", TS + 1, 0xfffbeb, C_GOLD, C_GOLD, 1.0f);
    for (int r = 0; r < PAUSE_ROWS; r++)
        menu_row(W * 0.5f, pw - 24 * s, py + 34 * s + 16 * (TS + 1) + r * rh, items[r], NULL,
                 r == G.pauseRow, r, false);
}

static void draw_banner(const char *title, const char *sub, uint32_t col, float t)
{
    float s = G.scale;
    float a = clampf(t * 4.0f, 0.0f, 1.0f);
    float slide = (1.0f - ease_out(t * 3.0f)) * 40 * s;
    float cy = G.playY + G.playH * 0.5f;
    int big = TS + 1;
    float bh = 16.0f * big + (sub ? 16.0f * TS + 22 * s : 16 * s);
    fill_rect(0, cy - bh * 0.5f, W, bh, 0x000000, 0.45f * a);
    fill_rect(0, cy - bh * 0.5f, W, 1.5f * s, col, 0.6f * a);
    fill_rect(0, cy + bh * 0.5f, W, 1.5f * s, col, 0.6f * a);
    glow_text(W * 0.5f + slide, cy - bh * 0.5f + 8 * s, title, big, 0xffffff, col, col, a);
    if (sub) text_center(W * 0.5f - slide, cy - bh * 0.5f + 16.0f * big + 14 * s, sub, C_DIM, a, TS);
}

static void draw_level_intro(void)
{
    if (G.state != GS_PLAYING || G.levelTimer > 1.6f || G.demo) return;
    float t = G.levelTimer;
    float a = t < 1.2f ? 1.0f : 1.0f - (t - 1.2f) / 0.4f;
    char title[64], sub[64];
    if (G.mode == MODE_CAMPAIGN) {
        int z = game_zone_of_level(G.level);
        const LevelDef *d = levels_get(G.level);
        snprintf(title, sizeof title, "%s", d ? d->name : "");
        snprintf(sub, sizeof sub, "ZONE %d  %s  -  LEVEL %d", z + 1, game_zone_name(z),
                 (G.level - 1) % LEVELS_PER_ZONE + 1);
    } else if (G.mode == MODE_RUSH) {
        snprintf(title, sizeof title, "WAVE %d", G.level);
        snprintf(sub, sizeof sub, "clear it to buy 20 seconds");
    } else {
        snprintf(title, sizeof title, "LEVEL %d", G.level);
        snprintf(sub, sizeof sub, "%s", G.level == 1 ? "endless - how far can you go?" : "faster now");
    }
    if (a <= 0.0f) return;
    float s = G.scale;
    float cy = G.playY + G.playH * 0.56f;
    float slide = (1.0f - ease_out(t * 2.5f)) * 60 * s;
    glow_text(W * 0.5f + slide, cy, title, TS + 1, 0xffffff, accent(), accent(), a);
    text_center(W * 0.5f - slide, cy + 16.0f * (TS + 1) + 8 * s, sub, accent2(), a, TS);
}

static void draw_level_clear(void)
{
    float s = G.scale;
    float t = G.stateTimer;
    if (G.mode == MODE_RUSH) {
        draw_banner("WAVE CLEAR", "+20 SECONDS", 0x86efac, t);
        return;
    }
    float rh = 16.0f * TS + 10 * s;
    float pw = fminf(W - 40 * s, 440 * s + 80 * (TS - 1)), ph = 6 * rh + 90 * s + 16 * TS;
    float px, py;
    center_panel(pw, ph, &px, &py, 0x86efac);
    glow_text(W * 0.5f, py + 16 * s, G.tally.perfect ? "PERFECT CLEAR" : "LEVEL CLEAR", TS + 1,
              0xf0fdf4, 0x86efac, 0x86efac, 1.0f);
    const char *names[4] = { "CLEAR BONUS", "TIME BONUS", "LIVES BONUS", "NO-MISS BONUS" };
    int vals[4] = { G.tally.bricks, G.tally.timeBonus, G.tally.livesBonus, G.tally.perfectBonus };
    float y = py + 34 * s + 16 * (TS + 1);
    int shown = 0;
    for (int i = 0; i < 4; i++) {
        float appear = 0.25f + i * 0.28f;
        if (t < appear) break;
        float k = clampf((t - appear) / 0.3f, 0.0f, 1.0f);
        char b[24];
        snprintf(b, sizeof b, "%d", (int)(vals[i] * k));
        text(px + 30 * s, y + i * rh, names[i], vals[i] ? 0xe2e8f0 : C_DIMMER, 1.0f, TS);
        text_right(px + pw - 30 * s, y + i * rh, b, vals[i] ? C_GOLD : C_DIMMER, 1.0f, TS);
        shown++;
    }
    if (shown == 4) {
        char b[48];
        fill_rect(px + 30 * s, y + 4 * rh, pw - 60 * s, 1.5f * s, 0xffffff, 0.2f);
        snprintf(b, sizeof b, "SCORE %d", G.score);
        text_center(W * 0.5f, y + 4 * rh + 10 * s, b, C_TEXT, 1.0f, TS);
        if (t > 1.6f) {
            const char *go = G.controller == PLAYER_YOU ? "PRESS ENTER / CLICK FOR THE NEXT LEVEL"
                                                       : "next level coming up";
            if (G.mode == MODE_CAMPAIGN && G.level >= CAMPAIGN_LEVELS)
                go = G.controller == PLAYER_YOU ? "PRESS ENTER - THE CORE IS BROKEN" : "";
            float a = 0.6f + 0.4f * sinf(G.frameCount * 0.1f);
            sr_text_center_in(SR_FONT_COMPACT_7X14, &canvas, W * 0.5f, py + ph - 26 * s, go,
                              0x86efac, a, 1);
        }
    }
}

static void draw_gameover(bool victory)
{
    static const char *items[OVER_ROWS] = { "PLAY AGAIN", "MAIN MENU", "QUIT" };
    float s = G.scale, rh = row_height();
    float t = G.stateTimer;
    fill_rect(0, 0, W, H, 0x000000, 0.35f * clampf(t * 3, 0, 1));
    float pw = fminf(W - 40 * s, 460 * s + 80 * (TS - 1));
    float line = 16.0f * TS;
    float ph = 18 * s + 16.0f * (TS + 2) + 18 * s     /* title */
             + (victory ? 14.0f + 10 * s : 0.0f)       /* campaign complete */
             + line + 10 * s + line + 10 * s + 14.0f   /* score, record, summary */
             + 22 * s + OVER_ROWS * rh + 14 * s;
    float px, py;
    uint32_t col = victory ? C_GOLD : 0xf87171;
    center_panel(pw, ph, &px, &py, col);
    const char *title = victory ? "VICTORY" : G.mode == MODE_RUSH ? "TIME UP" : "GAME OVER";
    glow_text(W * 0.5f, py + 18 * s, title, TS + 2, 0xffffff, col, col, clampf(t * 3, 0, 1));
    char b[96];
    float y = py + 18 * s + 16 * (TS + 2) + 18 * s;
    if (victory) {
        snprintf(b, sizeof b, "ALL %d LEVELS CLEARED", CAMPAIGN_LEVELS);
        sr_text_center_in(SR_FONT_COMPACT_7X14, &canvas, W * 0.5f, y, b, 0xfde68a, 1.0f, 1);
        y += 14.0f + 10 * s;
    }
    snprintf(b, sizeof b, "FINAL SCORE  %d", G.score);
    text_center(W * 0.5f, y, b, C_TEXT, 1.0f, TS);
    y += line + 10 * s;
    if (G.newRecord && (G.frameCount / 20) % 3)
        text_center(W * 0.5f, y, "NEW BEST!", C_GOLD, 1.0f, TS);
    else if (G.recordRank > 0) {
        snprintf(b, sizeof b, "#%d IN %s", G.recordRank + 1, MODE_NAMES[G.mode]);
        text_center(W * 0.5f, y, b, 0xa5b4fc, 1.0f, TS);
    } else if (G.assisted) {
        text_center(W * 0.5f, y, "computer-assisted run - not recorded", C_DIMMER, 1.0f, 1);
    }
    y += line + 10 * s;
    snprintf(b, sizeof b, "%s   LEVEL %d   %s", MODE_NAMES[G.mode], G.level, DIFF_NAMES[G.difficulty]);
    sr_text_center_in(SR_FONT_COMPACT_7X14, &canvas, W * 0.5f, y, b, C_DIM, 1.0f, 1);
    y += 14.0f + 22 * s;
    for (int r = 0; r < OVER_ROWS; r++)
        menu_row(W * 0.5f, pw - 60 * s, y + r * rh, items[r], NULL, r == G.overRow, r,
                 t < 0.6f);
}

static void draw_victory_fx(void)
{
    if (G.state != GS_VICTORY || (G.headless && !G.renderTest)) return;
    float t = G.stateTimer;
    for (int i = 0; i < 6; i++) {
        float ph = fmodf(t * 0.7f + i * 0.37f, 1.6f);
        float cx = W * (0.15f + 0.14f * i), cy = H * (0.25f + 0.1f * (i % 3));
        if (ph < 1.0f) {
            uint32_t col = (uint32_t[]){ 0xfacc15, 0xf472b6, 0x38bdf8, 0x86efac, 0xfb923c, 0xc4b5fd }[i];
            for (int k = 0; k < 14; k++) {
                float a = k * PI * 2 / 14;
                float r = ph * 90 * G.scale;
                fill_circle(cx + cosf(a) * r, cy + sinf(a) * r + ph * ph * 30 * G.scale,
                            2.5f * G.scale, col, 1.0f - ph);
            }
        }
    }
}

static void draw_state_overlay(void)
{
    switch (G.state) {
    case GS_TITLE: draw_title(); break;
    case GS_HELP: fill_rect(0, 0, W, H, 0x000000, G.returnState == GS_PAUSED ? 0.45f : 0.2f); draw_help(); break;
    case GS_SETTINGS: fill_rect(0, 0, W, H, 0x000000, G.returnState == GS_PAUSED ? 0.45f : 0.2f); draw_settings(); break;
    case GS_RECORDS: fill_rect(0, 0, W, H, 0x000000, 0.2f); draw_records(); break;
    case GS_PAUSED: draw_pause(); break;
    case GS_LEVEL_CLEAR: draw_level_clear(); break;
    case GS_BALL_LOST: {
        char b[64];
        if (G.mode == MODE_RUSH) snprintf(b, sizeof b, "-%d SECONDS", (int)RUSH_PENALTY);
        else snprintf(b, sizeof b, G.lives == 1 ? "LAST BALL" : "%d BALLS LEFT", G.lives);
        draw_banner("BALL LOST", b, 0xf87171, G.stateTimer);
        break;
    }
    case GS_GAMEOVER: draw_gameover(false); break;
    case GS_VICTORY: draw_victory_fx(); draw_gameover(true); break;
    default: draw_level_intro(); break;
    }
}

static void draw_flash(void)
{
    if (G.screenFlash <= 0.0f) return;
    int ai = (int)(G.screenFlash * 0.30f * 256);
    if (ai <= 0) return;
    if (ai > 256) ai = 256;
    uint32_t *p = canvas.px;
    for (size_t i = 0, n = (size_t)W * H; i < n; i++) {
        uint32_t c = p[i];
        int r = (c >> 16) & 255;
        int g = (c >> 8) & 255;
        int b = c & 255;
        r += ((255 - r) * ai) >> 8;
        g += ((240 - g) * ai) >> 8;
        b += ((220 - b) * ai) >> 8;
        p[i] = (c & 0xff000000u) | ((uint32_t)r << 16) | ((uint32_t)g << 8) | (uint32_t)b;
    }
}

static void repack_fb(void)
{
    const uint32_t *s = canvas.px;
    uint8_t *d = fb;
    for (size_t i = 0, n = (size_t)W * H; i < n; i++, d += 4) {
        uint32_t c = s[i];
        d[0] = (uint8_t)(c >> 16);
        d[1] = (uint8_t)(c >> 8);
        d[2] = (uint8_t)c;
        d[3] = 255;
    }
}

static bool world_visible(void)
{
    if (G.state == GS_TITLE) return G.demo;
    if (G.state == GS_HELP || G.state == GS_SETTINGS) return G.returnState == GS_PAUSED;
    if (G.state == GS_RECORDS) return false;
    return true;
}

void render_frame(void)
{
    if (!canvas.px || !fb) return;
    TS = H >= 820 ? 2 : 1;
    G.uiCount = 0;
    track_transitions();
    int bi = world_visible() ? zone_index() : 0;
    static int builtArt = -1;
    if (builtArt != (int)use_art()) {
        for (int i = 0; i < 4; i++) backdropReady[i] = false;
        builtArt = use_art();
    }
    if (!backdropReady[bi]) build_backdrop(bi);
    if (backdropReady[bi]) memcpy(canvas.px, backdrops[bi].px, (size_t)W * H * 4);
    else sr_clear(&canvas, 0x050713);

    float shake = G.settings.shake ? G.cameraShake : G.cameraShake * 0.15f;
    OX = (int)(sinf(G.frameCount * 12.989f) * shake);
    OY = (int)(cosf(G.frameCount * 9.173f) * shake);

    draw_stars(!use_art() || !art_ready(ART_ZONE1));
    if (world_visible()) {
        draw_playfield_frame();
        draw_bricks();
        draw_powerups();
        draw_shots();
        draw_particles();
        draw_paddle();
        draw_balls();
        draw_popups();
        OX = OY = 0;
        draw_hud();
    } else {
        draw_particles();
        OX = OY = 0;
    }
    if (G.demo) draw_demo_banner();
    else draw_state_overlay();
    draw_flash();
    draw_fade();
    repack_fb();
}

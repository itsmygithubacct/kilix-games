/* The renderer, on the shared software rasterizer: sky and backdrops,
 * textured falling-sand terrain, tanks, shells and effects, then the HUD,
 * the shop and every menu (layout comes from ui.c, so the mouse hits what
 * is drawn). Everything is drawn into a canvas the size of the playfield;
 * when the window changes size mid-match the frame is letterboxed into the
 * window instead. Cosmetic randomness only (fxrandf, hashes). */
#include "bashed_earth.h"
#include "soft_raster.h"
#include <stdlib.h>
#include <string.h>
#include <stdio.h>
#include <math.h>

static sr_canvas canvas;          /* the playfield-sized frame */
static sr_canvas outCanvas;       /* the window-sized frame, when they differ */
static uint8_t *fb = NULL;        /* packed RGBA for the presenter */
static uint32_t *sky = NULL;      /* cached background for the current biome */
static uint32_t *titleBg = NULL;  /* cached title backdrop */
static uint8_t *grain = NULL;     /* per-pixel terrain texture */
static uint8_t *burn = NULL;      /* scorch marks */
static int16_t *colDepth = NULL;
static int W = 0, H = 0, OW = 0, OH = 0;
static int OX = 0, OY = 0;        /* camera shake offset for scene drawing */
static int skyBiome = -1, skyMode = -1;
static uint32_t burnRevision = 0xffffffffu, burnSeen = 0;
static uint32_t terrainLut[M_COUNT][8][16];
static float animT = 0;

uint8_t *render_fb(void) { return fb; }
int render_width(void) { return W; }
int render_height(void) { return H; }
int render_out_width(void) { return OW; }
int render_out_height(void) { return OH; }

static uint32_t hash32(uint32_t h)
{
    h ^= h >> 16; h *= 0x7feb352du; h ^= h >> 15; h *= 0x846ca68bu; h ^= h >> 16;
    return h;
}

static uint32_t rgb_scale(uint32_t c, float k)
{
    int r = (int)((float)((c >> 16) & 255) * k), g = (int)((float)((c >> 8) & 255) * k),
        b = (int)((float)(c & 255) * k);
    r = r > 255 ? 255 : r; g = g > 255 ? 255 : g; b = b > 255 ? 255 : b;
    return (uint32_t)r << 16 | (uint32_t)g << 8 | (uint32_t)b;
}

static uint32_t rgb_mix(uint32_t a, uint32_t b, float t)
{
    if (t <= 0) return a & 0xffffff;
    if (t >= 1) return b & 0xffffff;
    int ar = (a >> 16) & 255, ag = (a >> 8) & 255, ab = a & 255;
    int br = (b >> 16) & 255, bg = (b >> 8) & 255, bb = b & 255;
    return (uint32_t)(ar + (int)((float)(br - ar) * t)) << 16 |
           (uint32_t)(ag + (int)((float)(bg - ag) * t)) << 8 |
           (uint32_t)(ab + (int)((float)(bb - ab) * t));
}

static void build_lut(void)
{
    static const float DEPTH_K[8] = { 1.22f, 1.08f, 1.0f, 0.94f, 0.87f, 0.8f, 0.74f, 0.68f };
    for (int m = 1; m < M_COUNT; m++)
        for (int d = 0; d < 8; d++)
            for (int g = 0; g < 16; g++) {
                float k = DEPTH_K[d] * (0.9f + 0.2f * (float)g / 15.0f);
                if (m == M_SNOW || m == M_ICE) k = 0.92f + (k - 0.92f) * 0.5f;
                terrainLut[m][d][g] = 0xff000000u | rgb_scale(MATERIAL_COLORS[m], k);
            }
}

void render_init(int w, int h)
{
    render_shutdown();
    W = w; H = h;
    OW = w; OH = h;
    (void)sr_canvas_init(&canvas, W, H);
    fb = malloc((size_t)W * H * 4);
    sky = malloc((size_t)W * H * sizeof *sky);
    grain = malloc((size_t)W * H);
    burn = calloc((size_t)W * H, 1);
    colDepth = malloc((size_t)W * sizeof *colDepth);
    for (int i = 0; i < W * H; i++) grain[i] = (uint8_t)(hash32((uint32_t)i * 2654435761u) >> 28);
    /* smooth the grain a little horizontally: strata, not static */
    for (int y = 0; y < H; y++)
        for (int x = 1; x < W; x++) {
            int i = y * W + x;
            grain[i] = (uint8_t)((grain[i] + grain[i - 1] + (y > 0 ? grain[i - W] : grain[i])) / 3);
        }
    build_lut();
    skyBiome = skyMode = -1;
    burnRevision = 0xffffffffu;
}

void render_set_output(int w, int h)
{
    if (w <= 0 || h <= 0) return;
    if (w == OW && h == OH) return;
    OW = w; OH = h;
    sr_canvas_free(&outCanvas);
    free(fb);
    fb = malloc((size_t)(OW > W ? OW : W) * (size_t)(OH > H ? OH : H) * 4);
    if (OW != W || OH != H) (void)sr_canvas_init(&outCanvas, OW, OH);
}

void render_shutdown(void)
{
    sr_canvas_free(&canvas);
    sr_canvas_free(&outCanvas);
    free(fb); free(sky); free(titleBg); free(grain); free(burn); free(colDepth);
    fb = NULL; sky = NULL; titleBg = NULL; grain = NULL; burn = NULL; colDepth = NULL;
    W = H = OW = OH = 0;
}

void render_window_to_field(int wx, int wy, int *fx, int *fy)
{
    if (OW == W && OH == H) { *fx = wx; *fy = wy; return; }
    float s = fminf((float)OW / (float)W, (float)OH / (float)H);
    float ox = ((float)OW - (float)W * s) / 2, oy = ((float)OH - (float)H * s) / 2;
    *fx = (int)(((float)wx - ox) / s);
    *fy = (int)(((float)wy - oy) / s);
}

/* ---------- primitives ---------- */
static inline void px_blend(int x, int y, uint32_t rgb, float a)
{
    sr_blend(&canvas, x + OX, y + OY, rgb, a);
}

static inline void px_add(int x, int y, uint32_t rgb, float a)
{
    x += OX; y += OY;
    if (x < 0 || y < 0 || x >= W || y >= H || a <= 0) return;
    uint32_t *p = &canvas.px[(size_t)y * W + x];
    int r = (int)((*p >> 16) & 255) + (int)((float)((rgb >> 16) & 255) * a);
    int g = (int)((*p >> 8) & 255) + (int)((float)((rgb >> 8) & 255) * a);
    int b = (int)(*p & 255) + (int)((float)(rgb & 255) * a);
    *p = 0xff000000u | (uint32_t)(r > 255 ? 255 : r) << 16 | (uint32_t)(g > 255 ? 255 : g) << 8 |
         (uint32_t)(b > 255 ? 255 : b);
}

static void fill_rect(float x, float y, float w, float h, uint32_t rgb, float a)
{ sr_fill_rect(&canvas, x + OX, y + OY, w, h, rgb, a); }

static void round_rect(float x, float y, float w, float h, float r, uint32_t rgb, float a)
{ sr_fill_round_rect(&canvas, x + OX, y + OY, w, h, r, rgb, a); }

static void stroke_round_rect(float x, float y, float w, float h, float r, float line, uint32_t rgb, float a)
{ sr_stroke_round_rect(&canvas, x + OX, y + OY, w, h, r, line, rgb, a); }

static void fill_circle(float cx, float cy, float r, uint32_t rgb, float a)
{ sr_fill_circle(&canvas, cx + OX, cy + OY, r, rgb, a); }

static void poly(const float *xs, const float *ys, int n, uint32_t rgb, float a)
{
    float px[16], py[16];
    for (int i = 0; i < n && i < 16; i++) { px[i] = xs[i] + (float)OX; py[i] = ys[i] + (float)OY; }
    sr_fill_polygon_aa(&canvas, px, py, (size_t)n, rgb, a);
}

/* soft disc: alpha falls off to the rim */
static void glow_circle(float cx, float cy, float r, uint32_t rgb, float a)
{
    if (r <= 0 || a <= 0) return;
    float r2 = r * r;
    int y0 = (int)floorf(cy - r), y1 = (int)ceilf(cy + r);
    for (int y = y0; y <= y1; y++) {
        float dy = (float)y + 0.5f - cy;
        float w2 = r2 - dy * dy;
        if (w2 <= 0) continue;
        float half = sqrtf(w2);
        int x0 = (int)floorf(cx - half), x1 = (int)ceilf(cx + half);
        for (int x = x0; x <= x1; x++) {
            float dx = (float)x + 0.5f - cx;
            float d2 = dx * dx + dy * dy;
            if (d2 >= r2) continue;
            float f = 1 - d2 / r2;
            px_blend(x, y, rgb, a * f * f);
        }
    }
}

static void add_glow(float cx, float cy, float r, uint32_t rgb, float a)
{
    if (r <= 0 || a <= 0) return;
    float r2 = r * r;
    int y0 = (int)floorf(cy - r), y1 = (int)ceilf(cy + r);
    for (int y = y0; y <= y1; y++) {
        float dy = (float)y + 0.5f - cy;
        float w2 = r2 - dy * dy;
        if (w2 <= 0) continue;
        float half = sqrtf(w2);
        int x0 = (int)floorf(cx - half), x1 = (int)ceilf(cx + half);
        for (int x = x0; x <= x1; x++) {
            float dx = (float)x + 0.5f - cx;
            float f = 1 - (dx * dx + dy * dy) / r2;
            if (f > 0) px_add(x, y, rgb, a * f * f);
        }
    }
}

static void ring(float cx, float cy, float r, float width, uint32_t rgb, float a, int dashOn, int dashOff)
{
    if (r <= 0) return;
    float hw = width / 2;
    if (hw < 0.35f) hw = 0.35f;
    int x0 = (int)floorf(cx - r - hw) - 1, x1 = (int)ceilf(cx + r + hw) + 1;
    int y0 = (int)floorf(cy - r - hw) - 1, y1 = (int)ceilf(cy + r + hw) + 1;
    int period = dashOn + dashOff;
    for (int y = y0; y < y1; y++)
        for (int x = x0; x < x1; x++) {
            float dx = (float)x + 0.5f - cx, dy = (float)y + 0.5f - cy;
            float d = sqrtf(dx * dx + dy * dy);
            float cov = hw + 0.5f - fabsf(d - r);
            if (cov <= 0) continue;
            if (cov > 1) cov = 1;
            if (period > 0) {
                float arc = (atan2f(dy, dx) + 3.14159265f) * r;
                if (fmodf(arc, (float)period) >= (float)dashOn) continue;
            }
            px_blend(x, y, rgb, a * cov);
        }
}

static void draw_line(float x0, float y0, float x1, float y1, float width,
                      uint32_t rgb, float a, int dashOn, int dashOff)
{
    sr_line(&canvas, x0 + OX, y0 + OY, x1 + OX, y1 + OY, width, rgb, a, dashOn, dashOff);
}

static int text_width(const char *s, int scale) { return (int)strlen(s) * SR_FONT_W * scale; }

static inline int glyph_bit(const unsigned char *glyph, int gx, int gy)
{
    if (gx < 0 || gx >= SR_FONT_W || gy < 0 || gy >= SR_FONT_H) return 0;
    return (glyph[gy] >> (7 - gx)) & 1;
}

/* Scaled glyphs are smoothed with EPX/Scale2x (and the Scale3x variant)
 * so magnified text gets rounded corners instead of blocky stairs; other
 * scales use Scale2x on top of an integer block multiple. */
static void draw_glyph(int x, int y, const unsigned char *g, uint32_t rgb, float a, int scale)
{
    for (int gy = 0; gy < SR_FONT_H; gy++)
        for (int gx = 0; gx < SR_FONT_W; gx++) {
            int E = glyph_bit(g, gx, gy);
            if (scale != 2 && scale != 3 && scale != 4) {
                if (E)
                    for (int sy = 0; sy < scale; sy++)
                        for (int sx = 0; sx < scale; sx++)
                            px_blend(x + gx * scale + sx, y + gy * scale + sy, rgb, a);
                continue;
            }
            int B = glyph_bit(g, gx, gy - 1), D = glyph_bit(g, gx - 1, gy);
            int F = glyph_bit(g, gx + 1, gy), Hh = glyph_bit(g, gx, gy + 1);
            int o[9];
            int n;
            if (scale == 2 || scale == 4) {
                o[0] = o[1] = o[2] = o[3] = E;
                if (D == B && D != Hh && B != F) o[0] = B;
                if (B == F && B != D && F != Hh) o[1] = B;
                if (Hh == D && Hh != F && D != B) o[2] = D;
                if (F == Hh && F != B && Hh != D) o[3] = F;
                n = 2;
            } else {
                int A = glyph_bit(g, gx - 1, gy - 1), C = glyph_bit(g, gx + 1, gy - 1);
                int Gg = glyph_bit(g, gx - 1, gy + 1), I = glyph_bit(g, gx + 1, gy + 1);
                for (int k = 0; k < 9; k++) o[k] = E;
                if (D == B && D != Hh && B != F) o[0] = D;
                if ((D == B && D != Hh && B != F && E != C) ||
                    (B == F && B != D && F != Hh && E != A)) o[1] = B;
                if (B == F && B != D && F != Hh) o[2] = F;
                if ((Hh == D && Hh != F && D != B && E != A) ||
                    (D == B && D != Hh && B != F && E != Gg)) o[3] = D;
                if ((B == F && B != D && F != Hh && E != I) ||
                    (F == Hh && F != B && Hh != D && E != C)) o[5] = F;
                if (Hh == D && Hh != F && D != B) o[6] = D;
                if ((F == Hh && F != B && Hh != D && E != Gg) ||
                    (Hh == D && Hh != F && D != B && E != I)) o[7] = Hh;
                if (F == Hh && F != B && Hh != D) o[8] = F;
                n = 3;
            }
            int cell = scale / n;
            for (int sy = 0; sy < n; sy++)
                for (int sx = 0; sx < n; sx++)
                    if (o[sy * n + sx])
                        for (int ky = 0; ky < cell; ky++)
                            for (int kx = 0; kx < cell; kx++)
                                px_blend(x + gx * scale + sx * cell + kx,
                                         y + gy * scale + sy * cell + ky, rgb, a);
        }
}

static void draw_text(float fx, float fy, const char *s, uint32_t rgb, float a, int scale)
{
    int x = (int)fx, y = (int)fy;
    for (; *s; s++) {
        unsigned char c = (unsigned char)*s;
        if (c < 32 || c > 126) c = '?';
        draw_glyph(x, y, sr_font_glyph(c), rgb, a, scale);
        x += SR_FONT_W * scale;
    }
}

static void draw_text_shadow(float x, float y, const char *s, uint32_t rgb, float a, int scale)
{
    draw_text(x + (float)scale, y + (float)scale, s, 0x000000, a * 0.7f, scale);
    draw_text(x, y, s, rgb, a, scale);
}

static void draw_text_outlined(float x, float y, const char *s, uint32_t rgb, float a, int scale)
{
    draw_text(x - 1, y, s, 0x000000, a, scale);
    draw_text(x + 1, y, s, 0x000000, a, scale);
    draw_text(x, y - 1, s, 0x000000, a, scale);
    draw_text(x, y + 1, s, 0x000000, a, scale);
    draw_text(x, y, s, rgb, a, scale);
}

static void draw_text_center(float cx, float y, const char *s, uint32_t rgb, float a, int scale)
{
    draw_text(cx - (float)text_width(s, scale) / 2.0f, y, s, rgb, a, scale);
}

static void draw_text_center_shadow(float cx, float y, const char *s, uint32_t rgb, float a, int scale)
{
    draw_text_shadow(cx - (float)text_width(s, scale) / 2.0f, y, s, rgb, a, scale);
}

/* word-wrapped text; returns the height used */
static int draw_wrapped(float x, float y, float width, const char *s, uint32_t rgb, float a, int lineH)
{
    int maxChars = (int)(width / SR_FONT_W);
    if (maxChars < 8) maxChars = 8;
    char line[160];
    int lines = 0;
    const char *p = s;
    while (*p) {
        int len = (int)strlen(p);
        int take = len < maxChars ? len : maxChars;
        if (take < len) {
            int cut = take;
            while (cut > 0 && p[cut] != ' ') cut--;
            if (cut > 0) take = cut;
        }
        if (take > (int)sizeof line - 1) take = (int)sizeof line - 1;
        memcpy(line, p, (size_t)take);
        line[take] = '\0';
        draw_text(x, y + (float)(lines * lineH), line, rgb, a, 1);
        lines++;
        p += take;
        while (*p == ' ') p++;
    }
    return lines * lineH;
}

/* ---------- art ---------- */
/* Scale an RGBA image to cover w x h (bilinear, centred crop) into dst. */
static void cover_blit(uint32_t *dst, int w, int h, const uint8_t *src, int sw, int sh, float dim)
{
    float s = fmaxf((float)w / (float)sw, (float)h / (float)sh);
    float ox = ((float)sw * s - (float)w) / 2, oy = ((float)sh * s - (float)h) / 2;
    for (int y = 0; y < h; y++) {
        float fy = ((float)y + oy) / s - 0.5f;
        int y0 = (int)floorf(fy);
        float ty = fy - (float)y0;
        if (y0 < 0) { y0 = 0; ty = 0; }
        int y1 = y0 + 1 < sh ? y0 + 1 : sh - 1;
        if (y0 > sh - 1) y0 = sh - 1;
        for (int x = 0; x < w; x++) {
            float fx = ((float)x + ox) / s - 0.5f;
            int x0 = (int)floorf(fx);
            float tx = fx - (float)x0;
            if (x0 < 0) { x0 = 0; tx = 0; }
            int x1 = x0 + 1 < sw ? x0 + 1 : sw - 1;
            if (x0 > sw - 1) x0 = sw - 1;
            const uint8_t *a = src + ((size_t)y0 * sw + x0) * 4, *b = src + ((size_t)y0 * sw + x1) * 4;
            const uint8_t *c = src + ((size_t)y1 * sw + x0) * 4, *d = src + ((size_t)y1 * sw + x1) * 4;
            uint32_t out = 0xff000000u;
            for (int k = 0; k < 3; k++) {
                float top = (float)a[k] + ((float)b[k] - (float)a[k]) * tx;
                float bot = (float)c[k] + ((float)d[k] - (float)c[k]) * tx;
                float v = (top + (bot - top) * ty) * dim;
                out |= (uint32_t)(v > 255 ? 255 : v) << (16 - 8 * k);
            }
            dst[(size_t)y * w + x] = out;
        }
    }
}

/* blit a region of an RGBA atlas with alpha, nearest-neighbour scaled */
static void blit_art(int id, int sx, int sy, int sw, int sh, float dx, float dy, float dw, float dh, float alpha)
{
    int aw, ah;
    const uint8_t *px = art_pixels(id, &aw, &ah);
    if (!px || dw < 1 || dh < 1) return;
    int x0 = (int)dx, y0 = (int)dy, w = (int)dw, h = (int)dh;
    for (int y = 0; y < h; y++) {
        int yy = y0 + y + OY;
        if (yy < 0 || yy >= H) continue;
        float fy = ((float)y + 0.5f) * (float)sh / (float)h;
        int srcY = sy + (int)fy;
        if (srcY < 0 || srcY >= ah) continue;
        for (int x = 0; x < w; x++) {
            int xx = x0 + x + OX;
            if (xx < 0 || xx >= W) continue;
            int srcX = sx + (int)(((float)x + 0.5f) * (float)sw / (float)w);
            if (srcX < 0 || srcX >= aw) continue;
            const uint8_t *p = px + ((size_t)srcY * aw + srcX) * 4;
            float a = (float)p[3] / 255.0f * alpha;
            if (a <= 0.01f) continue;
            sr_blend(&canvas, xx, yy, (uint32_t)p[0] << 16 | (uint32_t)p[1] << 8 | p[2], a);
        }
    }
}

static bool use_art(void)
{
    int mode = G.settings.backdrop;
    return mode == BACKDROP_ART || (mode == BACKDROP_AUTO && !G.inlineFrames);
}

static void draw_icon(int weapon, float x, float y, float size, float alpha)
{
    if (weapon < 0 || weapon >= WEAPON_COUNT) return;
    int icon = WEAPONS[weapon].icon;
    if (art_ready(ART_ICONS)) {
        blit_art(ART_ICONS, (icon % 8) * ICON_CELL, (icon / 8) * ICON_CELL, ICON_CELL, ICON_CELL,
                 x, y, size, size, alpha);
        return;
    }
    /* stand-in: a shell silhouette in the weapon's colour */
    float cx = x + size / 2, cy = y + size / 2, r = size * 0.28f;
    fill_circle(cx, cy, r + 1.5f, 0x000000, alpha * 0.6f);
    fill_circle(cx, cy, r, WEAPONS[weapon].color, alpha);
    fill_circle(cx - r * 0.35f, cy - r * 0.35f, r * 0.35f, 0xffffff, alpha * 0.5f);
}

static void draw_portrait(int index, float x, float y, float size, float alpha)
{
    if (index < 0 || index >= PORTRAIT_COUNT) return;
    if (art_ready(ART_PORTRAITS)) {
        int aw, ah;
        (void)art_pixels(ART_PORTRAITS, &aw, &ah);
        int cell = ah;
        blit_art(ART_PORTRAITS, index * cell, 0, cell, cell, x, y, size, size, alpha);
    } else {
        static const uint32_t TINT[PORTRAIT_COUNT] = { 0xc2410c, 0x92400e, 0x0f766e, 0x4d7c0f,
                                                       0xa21caf, 0x0891b2, 0xb45309 };
        round_rect(x, y, size, size, 6, TINT[index], alpha);
        fill_circle(x + size / 2, y + size * 0.42f, size * 0.2f, 0x000000, alpha * 0.4f);
        fill_rect(x + size * 0.25f, y + size * 0.66f, size * 0.5f, size * 0.3f, 0x000000, alpha * 0.4f);
    }
    stroke_round_rect(x, y, size, size, 4, 2, 0x000000, alpha * 0.8f);
}

/* ---------- sky ---------- */
static const int SKY_ART[BIOME_COUNT] = {
    ART_SKY_MEADOW, ART_SKY_DESERT, ART_SKY_TUNDRA, ART_SKY_VOLCANO, ART_SKY_LUNAR, ART_SKY_CANYON };

static float vnoise1(float x, uint32_t seed)
{
    int i = (int)floorf(x);
    float f = x - (float)i, u = f * f * (3 - 2 * f);
    float a = (float)(hash32((uint32_t)i * 374761393u + seed) & 0xffff) / 65535.0f;
    float b = (float)(hash32((uint32_t)(i + 1) * 374761393u + seed) & 0xffff) / 65535.0f;
    return a + (b - a) * u;
}

static void build_plain_sky(int biome)
{
    const Biome *b = &BIOMES[biome];
    for (int y = 0; y < H; y++) {
        float t = (float)y / (float)H;
        uint32_t c = t < 0.7f ? rgb_mix(b->skyTop, b->skyBottom, t / 0.7f)
                              : rgb_mix(b->skyBottom, b->haze, (t - 0.7f) / 0.3f);
        uint32_t *row = sky + (size_t)y * W;
        for (int x = 0; x < W; x++) row[x] = 0xff000000u | c;
    }
    bool night = biome == TERRAIN_ICE || biome == TERRAIN_LUNAR || biome == TERRAIN_VOLCANIC;
    int stars = biome == TERRAIN_LUNAR ? 260 : biome == TERRAIN_ICE ? 160 : biome == TERRAIN_CANYON ? 30 : 0;
    for (int i = 0; i < stars; i++) {
        uint32_t h = hash32((uint32_t)i * 2654435761u + 7);
        int x = (int)(h % (uint32_t)W), y = (int)((h >> 12) % (uint32_t)(H * 0.6f));
        float a = 0.25f + (float)(h >> 28) / 20.0f;
        uint32_t *p = sky + (size_t)y * W + x;
        *p = 0xff000000u | rgb_mix(*p, 0xffffff, a);
    }
    /* a sun, a moon or a planet */
    float sx = W * (biome == TERRAIN_LUNAR ? 0.78f : 0.22f), sy = H * (night ? 0.2f : 0.25f);
    float sr = biome == TERRAIN_LUNAR ? H * 0.11f : H * 0.05f;
    uint32_t sc = biome == TERRAIN_LUNAR ? 0x9fc3e6 : biome == TERRAIN_ICE ? 0xdfe8f5
                : biome == TERRAIN_VOLCANIC ? 0xff5a2a : 0xffe2a0;
    for (int y = (int)(sy - sr * 3); y < (int)(sy + sr * 3); y++)
        for (int x = (int)(sx - sr * 3); x < (int)(sx + sr * 3); x++) {
            if (x < 0 || y < 0 || x >= W || y >= H) continue;
            float d = hypotf((float)x - sx, (float)y - sy) / sr;
            uint32_t *p = sky + (size_t)y * W + x;
            if (d < 1) *p = 0xff000000u | rgb_mix(*p, sc, d > 0.9f ? (1 - d) * 10 : 1);
            else if (d < 3 && biome != TERRAIN_LUNAR) *p = 0xff000000u | rgb_mix(*p, sc, 0.25f * (3 - d) / 2 * (3 - d) / 2);
        }
    /* two ranges of distant hills */
    for (int layer = 0; layer < 2; layer++) {
        uint32_t col = rgb_mix(b->haze, b->skyTop, layer ? 0.15f : 0.35f);
        float base = H * (layer ? 0.62f : 0.55f), amp = H * (layer ? 0.06f : 0.1f);
        for (int x = 0; x < W; x++) {
            float n = vnoise1((float)x / (layer ? 60.0f : 110.0f), 99u + (uint32_t)layer * 31u + (uint32_t)biome) * 0.7f +
                      vnoise1((float)x / 23.0f, 7u + (uint32_t)layer) * 0.3f;
            if (biome == TERRAIN_CANYON) n = floorf(n * 4) / 4;
            int top = (int)(base - n * amp);
            for (int y = top < 0 ? 0 : top; y < H; y++) {
                uint32_t *p = sky + (size_t)y * W + x;
                *p = 0xff000000u | rgb_mix(*p, col, 0.75f);
            }
        }
    }
}

static void ensure_sky(int biome)
{
    int mode = use_art() && art_ready(SKY_ART[biome]) ? 1 : 0;
    if (biome == skyBiome && mode == skyMode) return;
    skyBiome = biome;
    skyMode = mode;
    if (mode) {
        int sw, sh;
        const uint8_t *px = art_pixels(SKY_ART[biome], &sw, &sh);
        cover_blit(sky, W, H, px, sw, sh, 0.92f);
    } else {
        build_plain_sky(biome);
    }
}

static bool titleArt;
static int titleMode = -1;
static void ensure_title(void)
{
    int mode = use_art() && art_ready(ART_TITLE) ? 1 : 0;
    if (titleBg && mode == titleMode) return;
    titleMode = mode;
    if (!titleBg) titleBg = malloc((size_t)W * H * sizeof *titleBg);
    if (!titleBg) return;
    titleArt = mode;
    if (mode) {
        int sw, sh;
        const uint8_t *px = art_pixels(ART_TITLE, &sw, &sh);
        cover_blit(titleBg, W, H, px, sw, sh, 1.0f);
    } else {
        int keep = skyBiome, keepMode = skyMode;
        uint32_t *save = sky;
        sky = titleBg;
        build_plain_sky(TERRAIN_CANYON);
        sky = save;
        skyBiome = keep;
        skyMode = keepMode;
    }
}

/* ---------- terrain ---------- */
static void apply_scorch(void)
{
    uint32_t rev = terrain_revision();
    if (rev != burnRevision) {
        memset(burn, 0, (size_t)W * H);
        burnRevision = rev;
        burnSeen = G.scorchCount;
    }
    while (burnSeen != G.scorchCount) {
        if (G.scorchCount - burnSeen > MAX_SCORCH) burnSeen = G.scorchCount - MAX_SCORCH;
        const Scorch *s = &G.scorch[burnSeen % MAX_SCORCH];
        burnSeen++;
        int r = (int)s->r;
        for (int y = (int)s->y - r; y <= (int)s->y + r; y++) {
            if (y < 0 || y >= H) continue;
            for (int x = (int)s->x - r; x <= (int)s->x + r; x++) {
                if (x < 0 || x >= W) continue;
                float d = hypotf((float)x - s->x, (float)y - s->y) / s->r;
                if (d >= 1) continue;
                float v = (1 - d) * 1.6f;
                v = v > 1 ? 1 : v;
                int b = (int)(v * 170) + (int)(hash32((uint32_t)(y * W + x)) >> 29) * 6;
                if (b > burn[y * W + x]) burn[y * W + x] = (uint8_t)(b > 210 ? 210 : b);
            }
        }
    }
}

static void draw_terrain(void)
{
    const uint8_t *grid = terrain_grid();
    int gw, gh;
    terrain_size(&gw, &gh);
    if (!grid || gw != W || gh != H) return;
    apply_scorch();
    for (int x = 0; x < W; x++) colDepth[x] = -1;
    float lavaT = animT * 2.2f;
    for (int y = 0; y < H; y++) {
        int sy = y + OY;
        const uint8_t *src = grid + (size_t)y * W;
        const uint8_t *gr = grain + (size_t)y * W;
        const uint8_t *bn = burn + (size_t)y * W;
        uint32_t *dst = (sy >= 0 && sy < H) ? canvas.px + (size_t)sy * W : NULL;
        for (int x = 0; x < W; x++) {
            uint8_t c = src[x];
            if (!c) { colDepth[x] = -1; continue; }
            int d = colDepth[x] < 0 ? 0 : colDepth[x] + 1;
            if (d > 999) d = 999;
            colDepth[x] = (int16_t)d;
            if (!dst) continue;
            int sx = x + OX;
            if (sx < 0 || sx >= W) continue;
            uint32_t out;
            if (c == M_WATER) {
                float k = d == 0 ? 0.55f : 0.78f;
                out = rgb_mix(dst[sx], d == 0 ? 0x9cc8f0 : MATERIAL_COLORS[M_WATER], k);
            } else if (c == M_LAVA) {
                float w = 0.5f + 0.5f * sinf(lavaT + (float)x * 0.07f + (float)y * 0.13f + (float)gr[x] * 0.2f);
                out = rgb_mix(0xd8380e, d < 2 ? 0xffd27a : 0xffa03a, w * (d < 2 ? 1.0f : 0.6f));
            } else {
                int level = d == 0 ? 0 : d < 3 ? 1 : d < 8 ? 2 : d < 16 ? 3 : d < 28 ? 4 : d < 44 ? 5 : d < 64 ? 6 : 7;
                out = terrainLut[c][level][gr[x]];
                if (bn[x]) out = rgb_scale(out, 1.0f - (float)bn[x] / 255.0f * 0.75f);
                if (c == M_SNOW && d == 0 && (hash32((uint32_t)(x * 7919 + y) + (uint32_t)(animT * 3)) >> 26) == 0)
                    out = 0xffffff;
            }
            dst[sx] = 0xff000000u | out;
            /* grass blades over the top of grass */
            if (c == M_GRASS && d == 0 && y > 3) {
                uint32_t h = hash32((uint32_t)x * 2246822519u);
                int blade = (int)(h % 4u);
                for (int k = 1; k <= blade; k++) {
                    int by = sy - k;
                    if (by < 0) break;
                    uint32_t *bp = canvas.px + (size_t)by * W + sx;
                    *bp = 0xff000000u | rgb_mix(*bp, k == blade ? 0x8fcf5a : 0x4f8a32, 0.85f);
                }
            }
        }
    }
}

/* ---------- weather ---------- */
static void draw_clouds(void)
{
    if (BIOMES[G.terrainType].windless) return;
    uint32_t col = G.terrainType == TERRAIN_VOLCANIC ? 0x3a2020 : G.storm ? 0x4a4f5a : 0xf2f4f8;
    float alpha = G.terrainType == TERRAIN_VOLCANIC ? 0.35f : G.storm ? 0.55f : 0.18f;
    int count = G.storm ? 9 : 5;
    for (int i = 0; i < count; i++) {
        uint32_t h = hash32((uint32_t)i * 97u + 13u);
        float speed = 0.15f + (float)(h & 255) / 255.0f * 0.25f;
        float x = fmodf((float)(h >> 8) + animT * (8 + G.wind * 6) * speed * 3, (float)W + 400);
        if (x < 0) x += (float)W + 400;
        x -= 200;
        float y = H * 0.08f + (float)((h >> 20) % 100u) / 100.0f * H * 0.22f;
        float s = 30 + (float)((h >> 4) % 40u);
        for (int k = 0; k < 5; k++)
            glow_circle(x + (float)(k - 2) * s * 0.7f, y + (k % 2 ? -s * 0.2f : 0), s * (k == 2 ? 1.2f : 0.85f),
                        col, alpha);
    }
}

static void draw_precip_streaks(void)
{
    if (G.precipRate <= 0 || G.precipBudget <= 0 || !G.precipMaterial) return;
    int n = (int)(G.precipRate / 0.009f * 140) + 10;
    float slant = G.wind * 0.6f;
    for (int i = 0; i < n; i++) {
        uint32_t h = hash32((uint32_t)i * 2654435761u + 5);
        float speed = G.precipMaterial == M_WATER ? 9 : 1.6f;
        float x = fmodf((float)(h % 4096u) + animT * slant * 20, (float)W);
        if (x < 0) x += (float)W;
        float y = fmodf((float)((h >> 12) % 4096u) + animT * 60 * speed, (float)H);
        if (G.precipMaterial == M_WATER)
            draw_line(x, y, x + slant * 0.8f, y + 10, 1, 0x9ec5f0, 0.35f, 0, 0);
        else if (G.precipMaterial == M_ASH)
            fill_circle(x + sinf(animT + (float)i) * 6, y, 1.3f, 0x8a8380, 0.6f);
        else
            fill_circle(x + sinf(animT * 1.3f + (float)i) * 8, y, 1.6f, 0xffffff, 0.75f);
    }
}

static void draw_bolt(const Bolt *b)
{
    float x = b->x, y = 0;
    uint32_t h = b->seed;
    float a = b->life;
    for (int seg = 0; y < b->y && seg < 60; seg++) {
        h = hash32(h + 1u);
        float nx = x + ((float)(h & 255) / 255.0f - 0.5f) * 26;
        float ny = y + 10 + (float)((h >> 8) & 15);
        if (ny > b->y) { ny = b->y; nx = b->x; }
        draw_line(x, y, nx, ny, 7, 0x8fb8ff, a * 0.25f, 0, 0);
        draw_line(x, y, nx, ny, 2.5f, 0xffffff, a, 0, 0);
        if (((h >> 16) & 7) == 0) {
            float bx = nx + ((float)((h >> 20) & 63) - 32), by = ny + 25;
            draw_line(nx, ny, bx, by, 1.2f, 0xdfe8ff, a * 0.7f, 0, 0);
        }
        x = nx; y = ny;
    }
    add_glow(b->x, b->y, 60, 0xbfd4ff, a * 0.6f);
}

/* ---------- tanks ---------- */
static void rot(float cx, float cy, float ang, float x, float y, float *ox, float *oy)
{
    float c = cosf(ang), s = sinf(ang);
    *ox = cx + x * c - y * s;
    *oy = cy + x * s + y * c;
}

static void draw_tank(const Tank *tank)
{
    float cx = tank->x;
    float baseY = tank->y + TANK_HEIGHT / 2.0f;
    float tilt = clampf(tank->groundAngle, -0.6f, 0.6f);
    bool isCurrent = tank->id == G.currentPlayer && G.gameState == GS_PLAYING;
    uint32_t body = tank->hitFlash > 0.05f ? rgb_mix(tank->color, 0xffffff, tank->hitFlash) : tank->color;
    uint32_t dark = rgb_scale(body, 0.55f), light = rgb_scale(body, 1.3f);

    /* treads: a rounded track with wheels that turn as it drives */
    float xs[6], ys[6];
    const float tx[6] = { -13, 13, 11, -11, -13, -13 };
    const float ty[6] = { -5, -5, 0, 0, -5, -5 };
    for (int i = 0; i < 4; i++) rot(cx, baseY, tilt, tx[i], ty[i], &xs[i], &ys[i]);
    poly(xs, ys, 4, 0x1c1c1f, 1);
    for (int i = 0; i < 5; i++) {
        float wx, wy;
        rot(cx, baseY, tilt, -9.5f + (float)i * 4.75f, -2.5f, &wx, &wy);
        fill_circle(wx, wy, 2.1f, 0x4a4a50, 1);
        float spoke = tank->driveAnim * 0.6f + (float)i;
        fill_circle(wx + cosf(spoke) * 1.1f, wy + sinf(spoke) * 1.1f, 0.7f, 0x8a8a90, 1);
    }
    /* hull */
    const float hx[4] = { -12, 12, 9, -10 }, hy[4] = { -5, -5, -10, -10 };
    for (int i = 0; i < 4; i++) rot(cx, baseY, tilt, hx[i], hy[i], &xs[i], &ys[i]);
    poly(xs, ys, 4, body, 1);
    const float lx[4] = { -10, 9, 8.2f, -9.4f }, ly[4] = { -9.9f, -9.9f, -8.5f, -8.5f };
    for (int i = 0; i < 4; i++) rot(cx, baseY, tilt, lx[i], ly[i], &xs[i], &ys[i]);
    poly(xs, ys, 4, light, 0.8f);
    const float sx2[4] = { -12, 12, 11.5f, -11.5f }, sy2[4] = { -5.6f, -5.6f, -5, -5 };
    for (int i = 0; i < 4; i++) rot(cx, baseY, tilt, sx2[i], sy2[i], &xs[i], &ys[i]);
    poly(xs, ys, 4, dark, 1);

    /* barrel (recoils along itself) then the dome */
    float px, py;
    rot(cx, baseY, tilt, 0, -11, &px, &py);
    float aimAngle = tank->angle * (float)M_PI / 180;
    float len = BARREL_LENGTH - tank->recoil * 5;
    float bx = px + cosf(aimAngle) * len, by = py - sinf(aimAngle) * len;
    draw_line(px, py, bx, by, 3.6f, dark, 1, 0, 0);
    draw_line(px, py, bx, by, 2.0f, light, 1, 0, 0);
    fill_circle(bx, by, 2.1f, dark, 1);
    fill_circle(px, py, 5.4f, dark, 1);
    fill_circle(px, py - 0.3f, 4.6f, body, 1);
    fill_circle(px - 1.5f, py - 1.8f, 1.6f, 0xffffff, 0.45f);

    if (tank->parachuteActive) {
        float top = tank->y - 40;
        float cxs[7], cys[7];
        for (int i = 0; i < 7; i++) {
            float a = 3.1416f + (float)i / 6 * 3.1416f;
            cxs[i] = cx + cosf(a) * 20;
            cys[i] = top + sinf(a) * 12;
        }
        poly(cxs, cys, 7, 0xe85d3d, 0.95f);
        for (int i = 0; i < 7; i += 2) draw_line(cxs[i], cys[i], cx, tank->y - 8, 0.8f, 0xdddddd, 0.8f, 0, 0);
        for (int i = 1; i < 6; i += 2) {
            float mx = (cxs[i] + cxs[i + 1]) / 2;
            fill_circle(mx, top - 4, 3, 0xffffff, 0.6f);
        }
    }

    if (tank->shield > 0) {
        float t = animT * 4;
        ring(cx, tank->y - 4, 19, 1.6f, 0x6aa8ff, 0.5f + sinf(t) * 0.15f, 0, 0);
        glow_circle(cx, tank->y - 4, 19, 0x4488ff, 0.12f);
        ring(cx, tank->y - 4, 19, 1, 0xffffff, 0.35f, 4, 9);
    }

    if (isCurrent) {
        float bob = sinf(animT * 6) * 3;
        float ax = cx, ay = tank->y - 52 + bob;
        float axs[3] = { ax - 7, ax + 7, ax }, ays[3] = { ay - 8, ay - 8, ay };
        poly(axs, ays, 3, tank->color, 1);
        draw_line(axs[0], ays[0], axs[2], ays[2], 1, 0xffffff, 0.8f, 0, 0);
        draw_line(axs[1], ays[1], axs[2], ays[2], 1, 0xffffff, 0.8f, 0, 0);
    }

    /* name + hp bar */
    float tagY = tank->y - 40;
    draw_text_outlined(cx - (float)text_width(tank->name, 1) / 2.0f, tagY - 4, tank->name,
                       rgb_mix(0xffffff, tank->color, 0.25f), 1, 1);
    float hpPct = (float)tank->hp / (float)(tank->maxHp > 0 ? tank->maxHp : MAX_HP);
    uint32_t hpColor = hpPct > 0.6f ? 0x22c55e : hpPct > 0.3f ? 0xf59e0b : 0xef4444;
    round_rect(cx - 15, tagY - 12, 30, 6, 2, 0x000000, 0.6f);
    if (hpPct > 0) round_rect(cx - 14, tagY - 11, 28 * hpPct, 4, 1.5f, hpColor, 1);
}

static void draw_guide(const Tank *tank)
{
    int steps = 16 + 18 * G.upgrades[tank->id][UPG_GYRO];
    float g = G.gravity > 0 ? G.gravity : GRAVITY;
    float a = tank->angle * (float)M_PI / 180;
    float x = tank->x + cosf(a) * BARREL_LENGTH, y = tank->y - TANK_HEIGHT / 2.0f - sinf(a) * BARREL_LENGTH;
    if (G.currentWeapon == W_LANCE) {
        draw_line(x, y, x + cosf(a) * 260, y - sinf(a) * 260, 1.5f, WEAPONS[W_LANCE].color, 0.45f, 6, 5);
        return;
    }
    float vx = cosf(a) * tank->power * 0.15f, vy = -sinf(a) * tank->power * 0.15f;
    for (int i = 0; i < steps; i++) {
        vy += g;
        vx += G.wind * 0.01f;
        x += vx;
        y += vy;
        if (x < 0 || x > G.W || y > G.H || terrain_is_ground(x, y)) break;
        if (i % 2 == 0) fill_circle(x, y, i < 4 ? 2.2f : 1.6f, 0xffffff, 0.55f - (float)i / (float)steps * 0.4f);
    }
}

/* ---------- effects ---------- */
static float bnoise(float x, float y, uint32_t seed)
{
    int xi = (int)floorf(x), yi = (int)floorf(y);
    float fx = x - (float)xi, fy = y - (float)yi;
    float u = fx * fx * (3 - 2 * fx), v = fy * fy * (3 - 2 * fy);
#define HN(a, b) ((float)(hash32((uint32_t)(a) * 73856093u ^ (uint32_t)(b) * 19349663u ^ seed) & 0xffff) / 65535.0f)
    float n00 = HN(xi, yi), n10 = HN(xi + 1, yi), n01 = HN(xi, yi + 1), n11 = HN(xi + 1, yi + 1);
#undef HN
    return (n00 + (n10 - n00) * u) * (1 - v) + (n01 + (n11 - n01) * u) * v;
}

/* A fireball: a ragged, cooling ball of flame that swells then breaks up. */
static void draw_blast(const Blast *b)
{
    float t = b->age / b->life;            /* 0..1 */
    float grow = 1 - (1 - fminf(t * 3.5f, 1)) * (1 - fminf(t * 3.5f, 1));
    float r = b->radius * (0.35f + 0.85f * grow);
    if (b->kind == 3) r *= 1.15f;
    float rise = b->kind == 3 ? t * b->radius * 0.9f : t * b->radius * 0.25f;
    float cy = b->y - rise;
    int x0 = (int)(b->x - r - 2), x1 = (int)(b->x + r + 2), y0 = (int)(cy - r - 2), y1 = (int)(cy + r + 2);
    float inv = 1.0f / r;
    float ns = 4.0f / b->radius;
    for (int y = y0; y <= y1; y++)
        for (int x = x0; x <= x1; x++) {
            float dx = ((float)x - b->x) * inv, dy = ((float)y - cy) * inv;
            float d = sqrtf(dx * dx + dy * dy);
            if (d >= 1.05f) continue;
            float n = bnoise((float)x * ns * 6 + t * 3, (float)y * ns * 6 - t * 5, b->seed) * 0.6f +
                      bnoise((float)x * ns * 14, (float)y * ns * 14 + t * 8, b->seed + 7) * 0.4f;
            float edge = 1 - d + (n - 0.5f) * 0.55f;
            if (edge <= 0) continue;
            float heat = edge * 1.6f - t * 1.3f;
            if (b->kind == 1) {                /* frost: a cold white-blue flash */
                float a = fminf(edge * 2, 1) * (1 - t);
                px_add(x, y, 0xbfe6ff, a * 0.8f);
                continue;
            }
            if (b->kind == 2) {                /* dirt: a brown puff */
                float a = fminf(edge * 2.5f, 1) * (1 - t) * 0.8f;
                px_blend(x, y, rgb_mix(0x5a4030, 0x9a7a55, n), a);
                continue;
            }
            uint32_t col;
            if (heat > 1.0f) col = 0xfff6d8;
            else if (heat > 0.7f) col = rgb_mix(0xffc24a, 0xfff6d8, (heat - 0.7f) / 0.3f);
            else if (heat > 0.35f) col = rgb_mix(0xff5a1a, 0xffc24a, (heat - 0.35f) / 0.35f);
            else if (heat > 0.1f) col = rgb_mix(0x7a1e0e, 0xff5a1a, (heat - 0.1f) / 0.25f);
            else col = 0x2a2220;
            float a = fminf(edge * 3, 1);
            if (heat > 0.1f) px_add(x, y, col, a * (1 - t * 0.6f));
            else px_blend(x, y, col, a * 0.7f * (1 - t));
        }
    if (b->kind == 0 || b->kind == 3)
        add_glow(b->x, b->y, b->radius * 2.4f, 0xff9a40, 0.35f * (1 - t) * (1 - t));
}

static void draw_effects_back(void)
{
    /* impact markers + tracer path */
    for (int i = 0; i < MAX_MARKERS; i++) {
        const ImpactMarker *m = &G.markers[i];
        if (!m->active) continue;
        float a = fminf(1, m->life) * 0.35f;
        float pulse = 1 + sinf(m->life * 6) * 0.08f;
        ring(m->x, m->y, m->radius * pulse, 1.5f, 0xff643c, a, 3, 4);
    }
    for (int i = 1; i < G.traceN; i++)
        if (i % 2) draw_line(G.traceX[i - 1], G.traceY[i - 1], G.traceX[i], G.traceY[i], 1.5f,
                             WEAPONS[W_TRACER].color, 0.7f, 0, 0);
}

static void draw_particles(int layerFront)
{
    for (int i = 0; i < MAX_PARTICLES; i++) {
        const Particle *p = &G.particles[i];
        if (!p->active) continue;
        bool front = p->type == P_FIRE || p->type == P_SPARK || p->type == P_EMBER || p->type == P_TRAIL;
        if (front != (layerFront != 0)) continue;
        float a = clampf(p->life, 0, 1);
        switch (p->type) {
        case P_SMOKE: glow_circle(p->x, p->y, p->size * 1.4f, p->color, a * 0.55f); break;
        case P_STEAM: glow_circle(p->x, p->y, p->size * 1.3f, p->color, a * 0.4f); break;
        case P_DUST: glow_circle(p->x, p->y, p->size * 1.2f, p->color, a * 0.5f); break;
        case P_FIRE:
            add_glow(p->x, p->y, p->size * 1.8f, p->color, a * 0.6f);
            break;
        case P_EMBER:
            draw_line(p->x - p->vx * 1.5f, p->y - p->vy * 1.5f, p->x, p->y, p->size, p->color, a, 0, 0);
            break;
        case P_SNOWFLAKE: fill_circle(p->x, p->y, p->size, p->color, a); break;
        case P_TRAIL: add_glow(p->x, p->y, p->size * 1.6f, p->color, a * 0.7f); break;
        default: fill_circle(p->x, p->y, p->size, p->color, a); break;
        }
    }
}

static void draw_projectiles(void)
{
    for (int i = 0; i < MAX_PROJECTILES; i++) {
        const Projectile *p = &G.projectiles[i];
        if (!p->active || p->delay > 0) continue;
        uint32_t col = WEAPONS[p->weapon].color;
        float sp = sqrtf(p->vx * p->vx + p->vy * p->vy);
        if (sp > 0.5f) {
            float ux = p->vx / sp, uy = p->vy / sp;
            draw_line(p->x - ux * 10, p->y - uy * 10, p->x, p->y, 3, col, 0.35f, 0, 0);
        }
        add_glow(p->x, p->y, p->weapon == W_NUKE ? 16 : 11, col, 0.5f);
        fill_circle(p->x, p->y, p->weapon == W_NUKE ? 5 : p->weapon == W_BOMBLET ? 2.5f : 3.6f, col, 1);
        fill_circle(p->x - 1, p->y - 1, 1.3f, 0xffffff, 0.8f);
        if (p->weapon == W_SKYSTRIKE && !p->mirvSplit)
            add_glow(p->x, p->y, 22 + sinf(animT * 20) * 4, 0xffe066, 0.5f);
    }
    for (int i = 0; i < MAX_FLAMES; i++) {
        const Flame *f = &G.flames[i];
        if (!f->active) continue;
        float flicker = 0.7f + fxrandf() * 0.3f;
        float a = fminf(1, f->life) * flicker;
        float r = 5 + fxrandf() * 3;
        add_glow(f->x, f->y - 2, r * 2.2f, 0xff3c00, 0.45f * a);
        add_glow(f->x, f->y - 3, r * 1.2f, 0xff8221, 0.6f * a);
        add_glow(f->x, f->y - 4, r * 0.6f, 0xffe68c, 0.9f * a);
    }
}

static void draw_debris_and_waves(void)
{
    for (int i = 0; i < MAX_DEBRIS; i++) {
        const Debris *d = &G.debris[i];
        if (!d->active) continue;
        uint32_t col = ((uint32_t)d->r << 16) | ((uint32_t)d->g << 8) | d->b;
        float c = cosf(d->rot) * d->size * 0.5f, s = sinf(d->rot) * d->size * 0.5f;
        float xs[4] = { d->x - c + s, d->x + c + s, d->x + c - s, d->x - c - s };
        float ys[4] = { d->y - s - c, d->y + s - c, d->y + s + c, d->y - s + c };
        poly(xs, ys, 4, col, fminf(1, d->life));
    }
    for (int i = 0; i < MAX_SHOCKWAVES; i++) {
        const Shockwave *s = &G.shockwaves[i];
        if (!s->active) continue;
        ring(s->x, s->y, s->radius, 3, 0xffffff, s->alpha * 0.35f, 0, 0);
        ring(s->x, s->y, s->radius * 0.92f, 6, 0xffd49a, s->alpha * 0.18f, 0, 0);
    }
}

static void draw_beams_and_bolts(void)
{
    for (int i = 0; i < MAX_BEAMS; i++) {
        const Beam *b = &G.beams[i];
        if (!b->active) continue;
        float a = clampf(b->life, 0, 1);
        draw_line(b->x0, b->y0, b->x1, b->y1, 12 * a + 2, b->color, a * 0.25f, 0, 0);
        draw_line(b->x0, b->y0, b->x1, b->y1, 5 * a + 1, b->color, a * 0.7f, 0, 0);
        draw_line(b->x0, b->y0, b->x1, b->y1, 1.6f, 0xffffff, a, 0, 0);
        add_glow(b->x1, b->y1, 26 * a + 6, b->color, a * 0.8f);
    }
    for (int i = 0; i < MAX_BOLTS; i++)
        if (G.bolts[i].active) draw_bolt(&G.bolts[i]);
}

static void draw_damage_numbers(void)
{
    for (int i = 0; i < MAX_DAMAGE_NUMS; i++) {
        const DamageNumber *d = &G.damageNums[i];
        if (!d->active) continue;
        float a = fminf(1, d->life);
        int scale = d->scale >= 1.5f && !d->isText ? 2 : 1;
        draw_text_outlined(d->x - (float)text_width(d->text, scale) / 2.0f, d->y - 8 * (float)scale,
                           d->text, d->color, a, scale);
    }
}

static void screen_tint(uint32_t rgb, float a)
{
    int ai = (int)(a * 256);
    if (ai <= 0) return;
    if (ai > 256) ai = 256;
    int fr = (rgb >> 16) & 255, fg = (rgb >> 8) & 255, fbb = rgb & 255;
    size_t n = (size_t)W * H;
    for (size_t i = 0; i < n; i++) {
        uint32_t p = canvas.px[i];
        int r = (p >> 16) & 255, g = (p >> 8) & 255, b = p & 255;
        r += ((fr - r) * ai) >> 8;
        g += ((fg - g) * ai) >> 8;
        b += ((fbb - b) * ai) >> 8;
        canvas.px[i] = 0xff000000u | (uint32_t)r << 16 | (uint32_t)g << 8 | (uint32_t)b;
    }
}

static void draw_world(void)
{
    ensure_sky(G.terrainType >= 0 && G.terrainType < BIOME_COUNT ? G.terrainType : 0);
    memcpy(canvas.px, sky, (size_t)W * H * sizeof *sky);
    if (G.storm) screen_tint(0x1a2030, 0.35f);
    if (G.lightFlash > 0.02f) screen_tint(0xe6ecff, G.lightFlash * 0.45f);
    draw_clouds();

    float shake = G.cameraShake;
    OX = (int)((fxrandf() - 0.5f) * shake);
    OY = (int)((fxrandf() - 0.5f) * shake);

    draw_terrain();
    draw_effects_back();
    draw_particles(0);

    for (int i = 0; i < G.numPlayers; i++)
        if (G.tanks[i].hp > 0) draw_tank(&G.tanks[i]);

    if (G.settings.aimGuide && game_human_turn() && !G.showWeaponPicker)
        draw_guide(&G.tanks[G.currentPlayer]);

    draw_projectiles();
    for (int i = 0; i < MAX_BLASTS; i++)
        if (G.blasts[i].active) draw_blast(&G.blasts[i]);
    draw_beams_and_bolts();
    draw_debris_and_waves();
    draw_particles(1);
    draw_precip_streaks();
    draw_damage_numbers();
    OX = OY = 0;

    if (G.screenFlash > 0) screen_tint(0xffc896, G.screenFlash * 0.3f);
}

/* ---------- panels and widgets ---------- */
static const uint32_t UI_BG = 0x101318, UI_EDGE = 0xf59e0b, UI_TEXT = 0xf4f4f5,
                      UI_DIM = 0xa1a1aa, UI_FAINT = 0x71717a, UI_HOT = 0xfbbf24,
                      UI_SEL = 0x2a2f3a, UI_GOOD = 0x4ade80, UI_BAD = 0xf87171;

static void panel_box(Rect r, float alpha)
{
    round_rect((float)r.x - 3, (float)r.y - 3, (float)r.w + 6, (float)r.h + 6, 12, 0x000000, 0.35f * alpha);
    round_rect((float)r.x, (float)r.y, (float)r.w, (float)r.h, 10, UI_BG, 0.93f * alpha);
    stroke_round_rect((float)r.x, (float)r.y, (float)r.w, (float)r.h, 10, 1.5f, UI_EDGE, 0.55f * alpha);
}

static void button(Rect r, const char *label, bool sel, bool hot, uint32_t color)
{
    round_rect((float)r.x, (float)r.y, (float)r.w, (float)r.h, 6, sel ? (hot ? 0x7c4a03 : UI_SEL) : 0x1b1f27, 1);
    if (sel) stroke_round_rect((float)r.x, (float)r.y, (float)r.w, (float)r.h, 6, 1.5f, UI_HOT, 0.9f);
    draw_text_center((float)r.x + (float)r.w / 2, (float)r.y + (float)(r.h - SR_FONT_H) / 2, label,
                     sel ? 0xffffff : color, 1, 1);
}

static void heading(Rect p, const char *title, const char *sub)
{
    int s = ui_layout_scale() == 2 ? 3 : 2;
    draw_text_center_shadow((float)p.x + (float)p.w / 2, (float)p.y + 10, title, UI_HOT, 1, s);
    if (sub) draw_text_center((float)p.x + (float)p.w / 2, (float)p.y + 14 + (float)(SR_FONT_H * s), sub, UI_FAINT, 1, 1);
}

static void draw_rows(int screen)
{
    char lb[96], vb[96];
    int cur = screen == SCR_SETUP ? G.startCursor : G.menuCursor[screen];
    for (int i = 0; i < ui_rows(screen); i++) {
        Rect r = ui_row_rect(screen, i);
        bool sel = i == cur;
        bool btn = ui_row_is_button(screen, i);
        ui_row_label(screen, i, lb, sizeof lb);
        ui_row_value(screen, i, vb, sizeof vb);
        if (btn && screen != SCR_CAMPAIGN && screen != SCR_TITLE) {
            bool start = screen == SCR_SETUP && i == START_ROW;
            Rect b = r;
            if (!start) { b.w = r.w / 3; b.x = r.x + (r.w - b.w) / 2; }
            button(b, lb, sel, start, start ? UI_GOOD : UI_DIM);
            continue;
        }
        if (sel) round_rect((float)r.x, (float)r.y, (float)r.w, (float)r.h, 5, UI_SEL, 0.95f);
        if (sel) round_rect((float)r.x, (float)r.y + 3, 3, (float)r.h - 6, 1.5f, UI_HOT, 1);
        float ty = (float)r.y + (float)(r.h - SR_FONT_H) / 2;
        bool locked = screen == SCR_CAMPAIGN && i < CAMPAIGN_BATTLES && i >= G.records.campaignReached;
        uint32_t col = locked ? 0x52525b : sel ? 0xffffff : UI_DIM;
        if (screen == SCR_TITLE) {
            int s = ui_layout_scale();
            draw_text_center_shadow((float)r.x + (float)r.w / 2, (float)r.y + (float)(r.h - SR_FONT_H * s) / 2,
                                    lb, i == TITLE_QUIT && sel ? UI_BAD : sel ? UI_HOT : UI_TEXT, 1, s);
            continue;
        }
        draw_text((float)r.x + 14, ty, lb, col, 1, 1);
        if (vb[0]) {
            char shown[110];
            if (screen == SCR_CAMPAIGN) snprintf(shown, sizeof shown, "%s", vb);
            else snprintf(shown, sizeof shown, sel ? "< %s >" : "%s", vb);
            uint32_t vc = locked ? 0x52525b : screen == SCR_CAMPAIGN ? (G.records.stars[i] ? UI_HOT : UI_DIM)
                        : sel ? UI_HOT : UI_TEXT;
            draw_text((float)(r.x + r.w - 14 - text_width(shown, 1)), ty, shown, vc, 1, 1);
            if (screen == SCR_SETUP && i < MAX_PLAYERS && G.settings.seat[i] != SEAT_OFF)
                fill_circle((float)r.x + 120, ty + 8, 5, TANK_COLORS[i], 1);
        }
    }
}

static void backdrop_dim(float a)
{
    ensure_title();
    if (titleBg) memcpy(canvas.px, titleBg, (size_t)W * H * sizeof *titleBg);
    screen_tint(0x05070a, a);
}

static void footer(const char *hint)
{
    draw_text_center((float)W / 2, (float)H - 20, hint, UI_FAINT, 1, 1);
}

/* ---------- title ---------- */
static void draw_title(void)
{
    ensure_title();
    if (titleBg) memcpy(canvas.px, titleBg, (size_t)W * H * sizeof *titleBg);
    /* gentle vignette at the foot for the menu */
    for (int y = H / 2; y < H; y++) {
        float a = (float)(y - H / 2) / (float)(H / 2) * 0.55f;
        fill_rect(0, (float)y, (float)W, 1, 0x05070a, a);
    }
    int s = W >= 1100 && H >= 700 ? 6 : W >= 800 ? 4 : 3;
    const char *name = "BASHED EARTH";
    float ty = (float)H * (titleArt ? 0.1f : 0.14f);
    float bob = sinf(animT * 1.3f) * 2;
    draw_text_center((float)W / 2 + (float)s, ty + bob + (float)s, name, 0x1a0b05, 0.8f, s);
    draw_text_center((float)W / 2, ty + bob, name, 0xffb238, 1, s);
    draw_text_center((float)W / 2, ty + bob - 1, name, 0xffe2a0, 0.35f, s);
    draw_text_center_shadow((float)W / 2, ty + (float)(SR_FONT_H * s) + 10,
                            "artillery across six worlds", 0xfde68a, 1, 1);
    Rect p = ui_panel(SCR_TITLE);
    Rect bg = { p.x - 10, p.y - 6, p.w + 20, p.h + 12 };
    panel_box(bg, 0.85f);
    draw_rows(SCR_TITLE);
    char ver[64];
    snprintf(ver, sizeof ver, "v%s", BASHED_EARTH_VERSION);
    draw_text((float)W - (float)text_width(ver, 1) - 10, (float)H - 20, ver, UI_FAINT, 1, 1);
    const char *hint = "ARROWS / MOUSE / PAD   ENTER choose   F1 help";
    if (bg.y + bg.h > H - 24 && 10 + text_width(hint, 1) > bg.x - 6) hint = "F1 help";
    draw_text(10, (float)H - 20, hint, UI_FAINT, 1, 1);
}

/* ---------- help ---------- */
static void help_lines(Rect p, int top, const char *const *lines, int n)
{
    int lh = ui_layout_scale() == 2 ? 22 : 18;
    int y = top;
    for (int i = 0; i < n; i++) {
        const char *l = lines[i];
        if (l[0] == '#') { draw_text((float)p.x + 30, (float)y, l + 1, UI_HOT, 1, 1); y += lh; continue; }
        const char *tab = strchr(l, '|');
        if (tab) {
            char key[48];
            size_t k = (size_t)(tab - l) < sizeof key - 1 ? (size_t)(tab - l) : sizeof key - 1;
            memcpy(key, l, k);
            key[k] = '\0';
            draw_text((float)p.x + 40, (float)y, key, UI_TEXT, 1, 1);
            draw_text((float)p.x + 40 + (ui_layout_scale() == 2 ? 230 : 190), (float)y, tab + 1, UI_DIM, 1, 1);
        } else {
            y += draw_wrapped((float)p.x + 40, (float)y, (float)p.w - 80, l, UI_DIM, 1, lh) - lh;
        }
        y += lh;
    }
}

static void draw_help(void)
{
    static const char *const PAGE_TITLE[HELP_PAGES] = {
        "Keyboard", "Mouse and gamepad", "Weapons", "Items and upgrades", "Worlds and weather" };
    static const char *const KEYS[] = {
        "#Aiming and firing",
        "LEFT / RIGHT|turn the barrel (hold to sweep)",
        "UP / DOWN|more or less power",
        "SHIFT + arrows|coarse steps of five",
        "SPACE / ENTER|fire",
        "#Weapons and tank",
        "TAB / SHIFT+TAB|next / previous weapon  (also E / Q)",
        "1 - 0|quick weapons; W opens the weapon grid",
        "A / D|drive (burns Fuel)",
        "H|use a Repair Kit",
        "#Anywhere",
        "ESC / P|pause menu: help, settings, quit",
        "M|mute or unmute",
        "F1|this help",
    };
    static const char *const MOUSE[] = {
        "#Mouse",
        "Drag on the field|aim: direction is the barrel, distance the power",
        "Right click|fire",
        "FIRE button|fire",
        "Weapon panel|open the weapon grid",
        "Wheel|cycle weapons; in menus it changes a setting",
        "Menus|hover to select, click to choose",
        "#Gamepad",
        "Stick / D-pad|aim (menus: move, change)",
        "A|fire / choose",
        "LB / RB|previous / next weapon (shop: tabs)",
        "Y|weapon grid    X  Repair Kit",
        "START|pause    B  back",
    };
    static const char *const ITEMS[] = {
        "#Items (Items tab)",
        "Raft|floats your tank on water",
        "Chute|no fall damage while you have one",
        "Shield|absorbs the next hits",
        "Fuel|drive with A / D, about five tank-lengths a can",
        "Repair Kit|H restores 35 armour (once a turn)",
        "#Upgrades (kept for the whole series or campaign)",
        "Armor Plate|8% less damage taken per level",
        "Gyro Sight|a longer aiming guide",
        "Heavy Treads|more drive per can, steeper climbs",
        "Shock Springs|30% less fall damage per level",
        "#Money",
        "Damage pays $20 a point; a kill pays $1000; winning a match pays a bonus.",
    };
    static const char *const WORLDS[] = {
        "#Six worlds",
        "Meadow|soft dirt and grass; lakes after rain",
        "Desert|sand slides into every crater",
        "Tundra|ice sheets fall when undercut",
        "Volcanic|ash over basalt, glowing lava pools",
        "Moon|half gravity and no wind",
        "Canyon|banded mesas with hard rock shelves",
        "#Weather",
        "Wind|pushes every shell; the gauge is top right",
        "Rain / snow / ash|fills hollows, raises lakes",
        "Thunderstorms|lightning strikes the high ground",
        "#Hazards",
        "Lava burns tanks that sit in it. Water and lava meet as glassy obsidian.",
    };
    backdrop_dim(0.72f);
    Rect p = ui_panel(SCR_HELP);
    panel_box(p, 1);
    char sub[64];
    snprintf(sub, sizeof sub, "page %d of %d   LEFT / RIGHT to turn", G.helpPage + 1, HELP_PAGES);
    heading(p, PAGE_TITLE[G.helpPage], sub);
    int top = p.y + (ui_layout_scale() == 2 ? 86 : 64);
    switch (G.helpPage) {
    case 0: help_lines(p, top, KEYS, (int)(sizeof KEYS / sizeof KEYS[0])); break;
    case 1: help_lines(p, top, MOUSE, (int)(sizeof MOUSE / sizeof MOUSE[0])); break;
    case 2: {
        int lh = ui_layout_scale() == 2 ? 24 : 18;
        int icon = lh - 2;
        int cols = 2, per = (FIREABLE_COUNT + 1) / cols;
        int cw = (p.w - 60) / cols;
        for (int i = 0; i < FIREABLE_COUNT; i++) {
            int w = FIREABLE[i];
            float x = (float)(p.x + 30 + (i / per) * cw), y = (float)(top + (i % per) * lh);
            draw_icon(w, x, y - 2, (float)icon, 1);
            draw_text(x + (float)icon + 6, y, WEAPONS[w].name, WEAPONS[w].color, 1, 1);
            char b[64];
            snprintf(b, sizeof b, "%s", WEAPONS[w].blurb ? WEAPONS[w].blurb : "");
            int maxc = (cw - icon - 6 - 110) / SR_FONT_W;
            if (maxc > 0 && (int)strlen(b) > maxc) b[maxc] = '\0';
            draw_text(x + (float)icon + 6 + 104, y, b, UI_DIM, 1, 1);
        }
        break;
    }
    case 3: help_lines(p, top, ITEMS, (int)(sizeof ITEMS / sizeof ITEMS[0])); break;
    default: help_lines(p, top, WORLDS, (int)(sizeof WORLDS / sizeof WORLDS[0])); break;
    }
    draw_rows(SCR_HELP);
}

/* ---------- records ---------- */
static void draw_records(void)
{
    backdrop_dim(0.72f);
    Rect p = ui_panel(SCR_RECORDS);
    panel_box(p, 1);
    heading(p, "Records", "kept in your data folder");
    const Records *r = &G.records;
    char b[96];
    int lh = ui_layout_scale() == 2 ? 26 : 20;
    int y = p.y + (ui_layout_scale() == 2 ? 90 : 66);
    float lx = (float)p.x + 50, vx = (float)p.x + (float)p.w / 2 - 20;
#define LINE(label, ...) do { snprintf(b, sizeof b, __VA_ARGS__); \
    draw_text(lx, (float)y, label, UI_DIM, 1, 1); draw_text(vx, (float)y, b, UI_TEXT, 1, 1); y += lh; } while (0)
    LINE("Matches played", "%u", r->matches);
    LINE("Matches won", "%u  (%u%%)", r->wins, r->matches ? r->wins * 100 / r->matches : 0);
    LINE("Series won", "%u", r->seriesWins);
    LINE("Tanks destroyed", "%u", r->kills);
    LINE("Shots fired", "%u", r->shots);
    LINE("Accuracy", "%u%%", r->shots ? r->hits * 100 / r->shots : 0);
    LINE("Damage dealt", "%u", r->damage);
    LINE("Biggest hit", "%u", r->bestHit);
    LINE("Time in battle", "%uh %02um", r->seconds / 3600, r->seconds / 60 % 60);
    int stars = 0;
    for (int i = 0; i < CAMPAIGN_BATTLES; i++) stars += r->stars[i];
    LINE("Campaign", "%d of %d battles, %d of %d stars%s", r->campaignReached - (r->campaignDone ? 0 : 1),
         CAMPAIGN_BATTLES, stars, CAMPAIGN_BATTLES * 3, r->campaignDone ? "  COMPLETE" : "");
#undef LINE
    draw_rows(SCR_RECORDS);
}

/* ---------- campaign ---------- */
static void draw_campaign(void)
{
    backdrop_dim(0.6f);
    Rect p = ui_panel(SCR_CAMPAIGN);
    panel_box(p, 1);
    int stars = 0;
    for (int i = 0; i < CAMPAIGN_BATTLES; i++) stars += G.records.stars[i];
    char sub[96];
    if (G.records.campaignActive)
        snprintf(sub, sizeof sub, "war chest $%d   stars %d / %d", G.records.campWallet, stars, CAMPAIGN_BATTLES * 3);
    else
        snprintf(sub, sizeof sub, "twelve battles, six worlds   stars %d / %d", stars, CAMPAIGN_BATTLES * 3);
    heading(p, "Campaign", sub);
    draw_rows(SCR_CAMPAIGN);
    footer("ENTER brief   ESC back   * = a star: win, keep half your armour, win within par");
}

static void draw_briefing(void)
{
    const Battle *bt = &BATTLES[G.briefingBattle];
    ensure_sky(bt->biome);
    memcpy(canvas.px, sky, (size_t)W * H * sizeof *sky);
    screen_tint(0x05070a, 0.45f);
    Rect p = ui_panel(SCR_BRIEFING);
    panel_box(p, 1);
    char t[96];
    snprintf(t, sizeof t, "Battle %d: %s", G.briefingBattle + 1, bt->name);
    heading(p, t, BIOMES[bt->biome].name);
    int big = ui_layout_scale() == 2;
    float ps = big ? 180 : 120;
    float px = (float)p.x + 30, py = (float)p.y + (big ? 90 : 66);
    draw_portrait(bt->commander, px, py, ps, 1);
    const char *cmd = AI_STRATEGIES[bt->commander].commander;
    draw_text_center(px + ps / 2, py + ps + 8, cmd ? cmd : "", UI_HOT, 1, 1);
    float tx = px + ps + 30, tw = (float)(p.x + p.w) - tx - 30;
    int lh = big ? 22 : 18;
    float y = py;
    y += (float)draw_wrapped(tx, y, tw, bt->brief, UI_TEXT, 1, lh) + (float)lh;
    if (AI_STRATEGIES[bt->commander].motto) {
        snprintf(t, sizeof t, "\"%s\"", AI_STRATEGIES[bt->commander].motto);
        y += (float)draw_wrapped(tx, y, tw, t, UI_DIM, 1, lh) + (float)lh;
    }
    char b[128];
    snprintf(b, sizeof b, "Opponents: %d   skill: %s", bt->foes, DIFF_NAMES[bt->foeLevel[0]]);
    draw_text(tx, y, b, UI_TEXT, 1, 1); y += (float)lh;
    snprintf(b, sizeof b, "Wind: %s   Weather: %s%s", SETTING_NAMES[bt->wind], SETTING_NAMES[bt->precip],
             bt->storm ? "   Thunderstorms" : "");
    draw_text(tx, y, b, UI_TEXT, 1, 1); y += (float)lh;
    snprintf(b, sizeof b, "Reward: $%d   Par: %d rounds", bt->reward, bt->parRounds);
    draw_text(tx, y, b, UI_TEXT, 1, 1); y += (float)lh;
    if (G.records.campaignActive) {
        snprintf(b, sizeof b, "Your war chest: $%d", G.records.campWallet);
        draw_text(tx, y, b, UI_GOOD, 1, 1); y += (float)lh;
    }
    int st = G.records.stars[G.briefingBattle];
    snprintf(b, sizeof b, "Best: %c%c%c", st > 0 ? '*' : '.', st > 1 ? '*' : '.', st > 2 ? '*' : '.');
    draw_text(tx, y + 4, b, UI_HOT, 1, big ? 2 : 1);
    draw_rows(SCR_BRIEFING);
}

static void draw_menu_screen(int screen)
{
    backdrop_dim(0.65f);
    Rect p = ui_panel(screen);
    panel_box(p, 1);
    if (screen == SCR_SETUP)
        heading(p, "Skirmish", "set two or more Human seats to play hot-seat");
    else
        heading(p, "Settings", "saved as you change them");
    draw_rows(screen);
    footer(screen == SCR_SETUP ? "UP/DOWN select   LEFT/RIGHT change   S or START to begin   ESC back"
                               : "UP/DOWN select   LEFT/RIGHT change   ESC back");
}

static void draw_front(void)
{
    switch (G.screen) {
    case SCR_SETUP: case SCR_SETTINGS: draw_menu_screen(G.screen); break;
    case SCR_HELP: draw_help(); break;
    case SCR_RECORDS: draw_records(); break;
    case SCR_CAMPAIGN: draw_campaign(); break;
    case SCR_BRIEFING: draw_briefing(); break;
    default: draw_title(); break;
    }
    if (G.bannerTime > 0 && G.gameState == GS_START) {
        float a = fminf(1, G.bannerTime / 300.0f);
        draw_text_center_shadow((float)W / 2, (float)H / 2 - 8, G.banner, G.bannerColor, a, 1);
    }
}

/* ---------- HUD ---------- */
static int portrait_of(const Tank *t)
{
    return t->isAI && t->strategy >= 0 && t->strategy < STRAT_COUNT ? t->strategy : PORTRAIT_COUNT - 1;
}

static void draw_wind(void)
{
    int big = ui_layout_scale() == 2;
    Rect r = { W - (big ? 210 : 170) - 8, 8, big ? 210 : 170, big ? 58 : 46 };
    round_rect((float)r.x, (float)r.y, (float)r.w, (float)r.h, 8, UI_BG, 0.82f);
    char b[64];
    if (BIOMES[G.terrainType].windless) snprintf(b, sizeof b, "NO AIR");
    else snprintf(b, sizeof b, "WIND %.1f", fabsf(G.wind));
    draw_text((float)r.x + 10, (float)r.y + 6, b, fabsf(G.wind) > 6 ? UI_HOT : UI_TEXT, 1, 1);
    int leftW = text_width(b, 1);
    snprintf(b, sizeof b, "%s%s", BIOMES[G.terrainType].name, G.storm ? "  STORM" : "");
    if (G.storm && leftW + text_width(b, 1) + 28 > r.w) snprintf(b, sizeof b, "STORM");
    draw_text((float)(r.x + r.w - 10 - text_width(b, 1)), (float)r.y + 6, b, G.storm ? 0x93c5fd : UI_FAINT, 1, 1);
    float cy = (float)(r.y + r.h) - (big ? 16 : 12), cx = (float)r.x + (float)r.w / 2;
    float half = (float)r.w / 2 - 14;
    draw_line(cx - half, cy, cx + half, cy, 2, 0x3f3f46, 1, 0, 0);
    float len = G.wind / WIND_MAX * half;
    if (fabsf(len) > 1) {
        uint32_t c = fabsf(G.wind) > 6 ? 0xf97316 : 0x38bdf8;
        draw_line(cx, cy, cx + len, cy, 4, c, 1, 0, 0);
        float dir = len > 0 ? 1 : -1;
        float xs[3] = { cx + len + dir * 7, cx + len - dir * 1, cx + len - dir * 1 };
        float ys[3] = { cy, cy - 6, cy + 6 };
        poly(xs, ys, 3, c, 1);
    }
    fill_rect(cx - 1, cy - 5, 2, 10, 0xffffff, 0.6f);
}

static void draw_feed(void)
{
    int big = ui_layout_scale() == 2;
    float y = big ? 74 : 60;
    for (int i = 0; i < MAX_FEED; i++) {
        const FeedLine *f = &G.feed[i];
        if (f->life <= 0 || !f->text[0]) continue;
        float a = fminf(1, f->life);
        float w = (float)text_width(f->text, 1) + 16;
        round_rect((float)W - w - 8, y, w, 20, 5, UI_BG, 0.7f * a);
        draw_text((float)W - w, y + 2, f->text, f->color, a, 1);
        y += 23;
    }
}

static void draw_banner(void)
{
    if (G.bannerTime <= 0 || !G.banner[0]) return;
    float t = G.bannerTime;
    float a = fminf(1, t / 250.0f);
    int s = ui_layout_scale() == 2 ? 3 : 2;
    float w = (float)text_width(G.banner, s) + 40;
    float slide = t > 1100 ? (t - 1100) / 200.0f * 60 : 0;
    float y = (float)H * 0.2f - slide;
    float cx = (float)W / 2;
    /* a narrow frame puts the centred banner over the turn chip and its
     * standings dots. Fit it in the gap between the chip and the wind panel
     * when it is short enough (sliding down from above the frame), else hold
     * it below the dots and slide it up from below, so no frame of the
     * slide-in covers the chip */
    int big = ui_layout_scale() == 2;
    float chipRight = 8 + (big ? 300 : 236) + 8;
    float windLeft = (float)W - (big ? 210 : 170) - 8 - 8;
    float chipBottom = big ? 88 : 76;   /* below the standings dots */
    if (((float)W - w) / 2 < chipRight && (float)H * 0.2f - 8 < chipBottom) {
        if (w <= windLeft - chipRight) {
            cx = (chipRight + windLeft) / 2;
            y = 16 - slide;
        } else {
            y = chipBottom + 8 + slide;
        }
    }
    round_rect(cx - w / 2, y - 8, w, (float)(SR_FONT_H * s) + 16, 10, 0x000000, 0.5f * a);
    draw_text_center_shadow(cx, y, G.banner, G.bannerColor, a, s);
}

static void draw_turn_chip(void)
{
    if (G.numPlayers <= 0) return;
    const Tank *t = &G.tanks[G.currentPlayer];
    int big = ui_layout_scale() == 2;
    float ps = big ? 48 : 36;
    Rect r = { 8, 8, big ? 300 : 236, (int)ps + 10 };
    round_rect((float)r.x, (float)r.y, (float)r.w, (float)r.h, 8, UI_BG, 0.82f);
    draw_portrait(portrait_of(t), (float)r.x + 5, (float)r.y + 5, ps, 1);
    char b[96];
    snprintf(b, sizeof b, "%s", t->name);
    draw_text((float)r.x + ps + 14, (float)r.y + 6, b, t->color, 1, 1);
    if (G.mode == MODE_CAMPAIGN)
        snprintf(b, sizeof b, "Battle %d  round %d", G.campaignBattle + 1, G.roundCount + 1);
    else if (G.mode == MODE_DEMO)
        snprintf(b, sizeof b, "DEMO  match %d  round %d", G.matchNumber, G.roundCount + 1);
    else if (G.seriesLength > 0)
        snprintf(b, sizeof b, "Match %d/%d  round %d", G.matchNumber, G.seriesLength, G.roundCount + 1);
    else
        snprintf(b, sizeof b, "Match %d  round %d", G.matchNumber, G.roundCount + 1);
    draw_text((float)r.x + ps + 14, (float)r.y + 6 + (big ? 22 : 17), b, UI_FAINT, 1, 1);
    /* standings: a dot per tank */
    for (int i = 0; i < G.numPlayers; i++) {
        float x = (float)r.x + 12 + (float)i * 18, y = (float)(r.y + r.h) + 10;
        fill_circle(x, y, 6, 0x000000, 0.6f);
        fill_circle(x, y, 5, G.tanks[i].hp > 0 ? G.tanks[i].color : 0x3f3f46, 1);
        if (i == G.currentPlayer) ring(x, y, 7.5f, 1.5f, 0xffffff, 0.9f, 0, 0);
    }
}

static void gauge(float x, float y, float w, float h, float frac, uint32_t col, const char *label, const char *val)
{
    /* narrow frames: the label shrinks to three letters (ANG, POW, ARM)
     * rather than running into the value, and is never dropped while a
     * three-letter label fits */
    char shortLabel[4], shortVal[24];
    /* first a "62/100" value drops its "/100" (the bar shows the scale),
     * so a narrow frame still reads POWER 62 rather than an unlabelled
     * gauge */
    const char *slash = strchr(val, '/');
    if (text_width(label, 1) + text_width(val, 1) + 6 > (int)w && slash) {
        snprintf(shortVal, sizeof shortVal, "%.*s", (int)(slash - val), val);
        val = shortVal;
    }
    if (text_width(label, 1) + text_width(val, 1) + 6 > (int)w) {
        snprintf(shortLabel, sizeof shortLabel, "%s", label);
        label = shortLabel;
    }
    if (text_width(label, 1) + text_width(val, 1) + 6 <= (int)w)
        draw_text(x, y, label, UI_FAINT, 1, 1);
    draw_text(x + w - (float)text_width(val, 1), y, val, UI_TEXT, 1, 1);
    round_rect(x, y + 18, w, h, h / 2, 0x27272a, 1);
    if (frac > 0) round_rect(x, y + 18, w * clampf(frac, 0, 1), h, h / 2, col, 1);
}

static void draw_hud(void)
{
    char b[128];
    draw_turn_chip();
    draw_wind();
    draw_feed();
    draw_banner();
    if (G.numPlayers <= 0) return;
    const Tank *t = &G.tanks[G.currentPlayer];
    int hh = ui_hud_h();
    int big = ui_layout_scale() == 2;
    fill_rect(0, (float)(H - hh), (float)W, (float)hh, 0x0b0d11, 0.86f);
    fill_rect(0, (float)(H - hh), (float)W, 1, UI_EDGE, 0.35f);
    if (G.mode == MODE_DEMO) {
        draw_text_center((float)W / 2, (float)(H - hh) + (float)(hh - SR_FONT_H) / 2,
                         "DEMO - press any key or click to return to the title", UI_HOT,
                         0.6f + 0.4f * sinf(animT * 3), 1);
        return;
    }
    bool human = !t->isAI;
    if (!human) {
        snprintf(b, sizeof b, "%s is %s...", t->name, G.gameState == GS_PLAYING ? "aiming" : "watching the shot");
        draw_text(16, (float)(H - hh) + (float)(hh - SR_FONT_H) / 2, b, UI_DIM, 1, 1);
        return;
    }
    /* weapon panel */
    Rect wb = ui_weapon_button();
    round_rect((float)wb.x, (float)wb.y, (float)wb.w, (float)wb.h, 6, 0x1b1f27, 1);
    stroke_round_rect((float)wb.x, (float)wb.y, (float)wb.w, (float)wb.h, 6, 1, WEAPONS[G.currentWeapon].color, 0.6f);
    float isz = (float)wb.h - 6;
    draw_icon(G.currentWeapon, (float)wb.x + 3, (float)wb.y + 3, isz, 1);
    draw_text((float)wb.x + isz + 10, (float)wb.y + 4, WEAPONS[G.currentWeapon].name, WEAPONS[G.currentWeapon].color, 1, 1);
    int ammo = game_player_ammo(G.currentPlayer, G.currentWeapon);
    if (WEAPONS[G.currentWeapon].unlimited) snprintf(b, sizeof b, "unlimited   W: all");
    else snprintf(b, sizeof b, "x%d   W: all", ammo);
    draw_text((float)wb.x + isz + 10, (float)(wb.y + wb.h) - 20, b, UI_FAINT, 1, 1);

    /* gauges */
    Rect fbtn = ui_fire_button();
    float gx = (float)(wb.x + wb.w) + 16, gw = (float)fbtn.x - gx - 16;
    int cols = gw > 520 ? 4 : 3;
    float cw = gw / (float)cols;
    float gy = (float)(H - hh) + (big ? 12 : 6);
    float barH = big ? 10 : 7;
    snprintf(b, sizeof b, "%d", (int)roundf(t->angle));
    gauge(gx, gy, cw - 14, barH, t->angle / 180.0f, 0x38bdf8, "ANGLE", b);
    snprintf(b, sizeof b, "%d/%d", (int)roundf(t->power), (int)t->maxPower);
    float pf = t->power / 100.0f;
    gauge(gx + cw, gy, cw - 14, barH, pf, pf > 0.8f ? 0xf97316 : 0xfbbf24, "POWER", b);
    snprintf(b, sizeof b, "%d", t->hp);
    float hf = (float)t->hp / (float)(t->maxHp > 0 ? t->maxHp : MAX_HP);
    gauge(gx + cw * 2, gy, cw - 14, barH, hf, hf > 0.6f ? 0x22c55e : hf > 0.3f ? 0xf59e0b : 0xef4444, "ARMOUR", b);
    if (cols > 3) {
        int cans = game_player_ammo(G.currentPlayer, W_FUEL);
        snprintf(b, sizeof b, "$%d  fuel %d", G.wallets[G.currentPlayer], t->fuel + cans * FUEL_PER_CAN);
        draw_text(gx + cw * 3, gy, b, UI_TEXT, 1, 1);
        int kits = game_player_ammo(G.currentPlayer, W_REPAIR);
        snprintf(b, sizeof b, "shield %d  kits %d", t->shield, kits);
        draw_text(gx + cw * 3, gy + 18, b, UI_FAINT, 1, 1);
    }

    /* fire button */
    bool ready = G.gameState == GS_PLAYING;
    float pulse = ready ? 0.75f + 0.25f * sinf(animT * 5) : 0.3f;
    round_rect((float)fbtn.x, (float)fbtn.y, (float)fbtn.w, (float)fbtn.h, 8, 0xb91c1c, pulse);
    stroke_round_rect((float)fbtn.x, (float)fbtn.y, (float)fbtn.w, (float)fbtn.h, 8, 1.5f, 0xfca5a5, pulse);
    draw_text_center((float)fbtn.x + (float)fbtn.w / 2, (float)fbtn.y + (float)(fbtn.h - SR_FONT_H) / 2,
                     "FIRE", 0xffffff, ready ? 1 : 0.5f, 1);
}

static void draw_picker(void)
{
    Rect first = ui_picker_cell(0), last = ui_picker_cell(FIREABLE_COUNT - 1);
    Rect bg = { first.x - 14, first.y - 34, last.x + last.w - first.x + 28, last.y + last.h - first.y + 48 };
    panel_box(bg, 1);
    draw_text_center((float)bg.x + (float)bg.w / 2, (float)bg.y + 10, "Choose a weapon", UI_HOT, 1, 1);
    for (int i = 0; i < FIREABLE_COUNT; i++) {
        int w = FIREABLE[i];
        Rect r = ui_picker_cell(i);
        int n = game_player_ammo(G.currentPlayer, w);
        bool have = WEAPONS[w].unlimited || n > 0;
        bool sel = i == G.pickerCursor;
        round_rect((float)r.x, (float)r.y, (float)r.w, (float)r.h, 6, sel ? UI_SEL : 0x161a21, 1);
        if (sel) stroke_round_rect((float)r.x, (float)r.y, (float)r.w, (float)r.h, 6, 1.5f, UI_HOT, 1);
        float isz = (float)r.h - 8;
        draw_icon(w, (float)r.x + 4, (float)r.y + 4, isz, have ? 1 : 0.25f);
        char name[24];
        snprintf(name, sizeof name, "%s", WEAPONS[w].name);
        int maxc = (r.w - (int)isz - 12) / SR_FONT_W;
        if (maxc > 0 && (int)strlen(name) > maxc) name[maxc] = '\0';
        draw_text((float)r.x + isz + 8, (float)r.y + 4, name, have ? WEAPONS[w].color : 0x52525b, 1, 1);
        char cnt[16];
        if (WEAPONS[w].unlimited) snprintf(cnt, sizeof cnt, "inf");
        else snprintf(cnt, sizeof cnt, "x%d", n);
        draw_text((float)r.x + isz + 8, (float)(r.y + r.h) - 20, cnt, have ? UI_DIM : 0x52525b, 1, 1);
    }
    const Weapon *sw = &WEAPONS[FIREABLE[G.pickerCursor]];
    draw_text_center((float)bg.x + (float)bg.w / 2, (float)(bg.y + bg.h) - 20, sw->blurb ? sw->blurb : "", UI_DIM, 1, 1);
}

/* ---------- shop ---------- */
static void draw_store(void)
{
    char b[160];
    screen_tint(0x05070a, 0.55f);
    Rect tab0 = ui_store_tab(0);
    Rect p = { tab0.x - 24, 12, 0, H >= 480 ? H - 40 : H - 24 };
    Rect lastTab = ui_store_tab(TAB_COUNT - 1);
    p.w = lastTab.x + lastTab.w + 6 + 24 - p.x;
    panel_box(p, 1);
    int big = ui_layout_scale() == 2;
    int sp = G.storePlayer < G.numPlayers ? G.storePlayer : 0;
    const Tank *shopper = &G.tanks[sp];
    draw_portrait(portrait_of(shopper), (float)p.x + 14, (float)p.y + 10, big ? 44 : 30, 1);
    float hx = (float)p.x + (big ? 70 : 52);
    int hs = big ? 2 : 1;
    draw_text_shadow(hx, (float)p.y + (big ? 12 : 9), "ARMORY", UI_HOT, 1, hs);
    draw_text_shadow(hx + (float)text_width("ARMORY  ", hs), (float)p.y + (big ? 12 : 9), shopper->name,
                     shopper->color, 1, hs);
    snprintf(b, sizeof b, "$%d to spend", game_money_left(sp));
    draw_text(hx, (float)p.y + (big ? 46 : 27), b, UI_GOOD, 1, 1);
    Rect done = ui_store_done();
    button(done, "DONE", true, true, UI_GOOD);

    static const char *const TABS[TAB_COUNT] = { "Weapons", "Items", "Upgrades" };
    for (int t = 0; t < TAB_COUNT; t++) {
        Rect r = ui_store_tab(t);
        bool sel = t == G.storeTab;
        round_rect((float)r.x, (float)r.y, (float)r.w, (float)r.h, 6, sel ? 0x3a2a0a : 0x1b1f27, 1);
        if (sel) fill_rect((float)r.x + 6, (float)(r.y + r.h) - 3, (float)r.w - 12, 3, UI_HOT, 1);
        snprintf(b, sizeof b, "%d %s", t + 1, TABS[t]);
        draw_text_center((float)r.x + (float)r.w / 2, (float)r.y + (float)(r.h - SR_FONT_H) / 2, b,
                         sel ? UI_HOT : UI_DIM, 1, 1);
    }

    int n = ui_store_count();
    for (int i = 0; i < n; i++) {
        Rect r = ui_store_row(i);
        int item = ui_store_item(i);
        bool sel = i == G.storeCursor;
        if (sel) round_rect((float)r.x, (float)r.y, (float)r.w, (float)r.h, 5, UI_SEL, 1);
        float ty = (float)r.y + (float)(r.h - SR_FONT_H) / 2;
        float isz = (float)r.h - 4;
        const char *name;
        uint32_t col;
        int cost, have, carried;
        if (item < 0) {
            int u = -1 - item;
            name = UPGRADES[u].name;
            col = UPGRADES[u].color;
            cost = game_upgrade_cost(sp, u);
            have = G.upgrades[sp][u];
            carried = G.upgBase[sp][u];
            fill_circle((float)r.x + isz / 2 + 2, (float)r.y + (float)r.h / 2, isz * 0.32f, col, 1);
        } else {
            name = WEAPONS[item].name;
            col = WEAPONS[item].color;
            cost = WEAPONS[item].cost;
            have = G.purchases[sp][item];
            carried = G.carry[sp][item];
            draw_icon(item, (float)r.x + 2, (float)r.y + 2, isz, 1);
        }
        draw_text((float)r.x + isz + 10, ty, name, col, 1, 1);
        if (cost < 0) snprintf(b, sizeof b, "MAX");
        else snprintf(b, sizeof b, "$%d", cost);
        bool afford = cost >= 0 && game_money_left(sp) >= cost;
        float cx = (float)r.x + (float)r.w * (r.w > 400 ? 0.45f : 0.5f);
        draw_text(cx, ty, b, afford ? UI_TEXT : 0x71717a, 1, 1);
        if (item < 0) snprintf(b, sizeof b, "Lv %d/%d", have, UPG_MAX_LEVEL);
        else snprintf(b, sizeof b, "x%d", have);
        draw_text((float)(r.x + r.w) - 64 - (float)text_width(b, 1) - 10, ty, b,
                  have > carried ? UI_GOOD : UI_DIM, 1, 1);
        /* - and + buttons */
        Rect minus = { r.x + r.w - 62, r.y + 2, 28, r.h - 4 }, plus = { r.x + r.w - 30, r.y + 2, 28, r.h - 4 };
        round_rect((float)minus.x, (float)minus.y, (float)minus.w, (float)minus.h, 4, 0x27272a, have > carried ? 1 : 0.4f);
        round_rect((float)plus.x, (float)plus.y, (float)plus.w, (float)plus.h, 4, afford ? 0x14532d : 0x27272a, 1);
        draw_text_center((float)minus.x + 14, ty, "-", UI_TEXT, have > carried ? 1 : 0.4f, 1);
        draw_text_center((float)plus.x + 14, ty, "+", UI_TEXT, afford ? 1 : 0.4f, 1);
    }

    /* the detail box */
    int detail = big ? 96 : 74;
    Rect d = { p.x + 24, p.y + p.h - detail + 6, p.w - 48, detail - 18 };
    round_rect((float)d.x, (float)d.y, (float)d.w, (float)d.h, 6, 0x161a21, 1);
    int item = ui_store_item(G.storeCursor);
    const char *about = item < 0 ? UPGRADES[-1 - item].about : WEAPONS[item].about ? WEAPONS[item].about : WEAPONS[item].blurb;
    draw_wrapped((float)d.x + 10, (float)d.y + 6, (float)d.w - 20, about ? about : "", UI_DIM, 1, 17);
    /* the hint line sits below the panel; on the smallest frames the panel
     * fills the height and the keys are on the help pages instead */
    if (H >= 480) footer("UP/DOWN pick   RIGHT/+ buy   LEFT/- sell back   TAB tabs   Z reset   ENTER done");
}

/* ---------- pause / game over ---------- */
static void menu_items(int count, const char *const *labels, int cursorAt, int top)
{
    for (int i = 0; i < count; i++) {
        Rect r = ui_menu_item(count, i, top);
        button(r, labels[i], i == cursorAt, false, i == count - 1 ? UI_DIM : UI_TEXT);
    }
}

static void draw_pause(void)
{
    screen_tint(0x05070a, 0.5f);
    int top = ui_pause_top();
    Rect first = ui_menu_item(PAUSE_ROWS, 0, top), last = ui_menu_item(PAUSE_ROWS, PAUSE_ROWS - 1, top);
    int big = ui_layout_scale() == 2;
    Rect p = { first.x - 30, top - (big ? 64 : 48), first.w + 60, last.y + last.h - top + (big ? 100 : 80) };
    panel_box(p, 1);
    draw_text_center_shadow((float)W / 2, (float)p.y + 12, "PAUSED", UI_HOT, 1, big ? 3 : 2);
    static const char *const ITEMS[PAUSE_ROWS] = { "Resume", "How to Play", "Settings", "Main Menu", "Quit" };
    const char *items[PAUSE_ROWS];
    for (int i = 0; i < PAUSE_ROWS; i++) items[i] = ITEMS[i];
    if (G.mode == MODE_CAMPAIGN) items[PAUSE_MENU] = "Abandon Battle";
    menu_items(PAUSE_ROWS, items, G.pauseCursor, top);
    draw_text_center((float)W / 2, (float)(p.y + p.h) - 22, "ENTER choose   ESC resume", UI_FAINT, 1, 1);
}

static void draw_gameover(void)
{
    char b[160];
    screen_tint(0x05070a, 0.45f);
    int big = ui_layout_scale() == 2;
    int top = ui_gameover_top();
    int rowH = big ? 30 : 24;
    Rect first = ui_menu_item(GAMEOVER_ROWS, 0, top);
    int pw = W - 40 < (big ? 720 : 560) ? W - 40 : (big ? 720 : 560);
    int ph = (big ? 250 : 190) + G.numPlayers * rowH + GAMEOVER_ROWS * (big ? 36 : 28);
    Rect p = { (W - pw) / 2, top - (big ? 230 : 170) - G.numPlayers * rowH, pw, ph };
    (void)first;
    panel_box(p, 1);
    const char *head = G.mode == MODE_CAMPAIGN ? (G.lastWinnerId == 0 ? "VICTORY" : "DEFEAT")
                     : G.seriesOver ? "SERIES OVER" : "MATCH OVER";
    draw_text_center_shadow((float)W / 2, (float)p.y + 10, head,
                            G.mode == MODE_CAMPAIGN && G.lastWinnerId != 0 ? UI_BAD : UI_HOT, 1, big ? 3 : 2);
    float y = (float)p.y + (big ? 66 : 48);
    if (G.lastWinnerId >= 0) {
        const Tank *wt = &G.tanks[G.lastWinnerId];
        snprintf(b, sizeof b, "%s %s!", wt->name, strcmp(wt->name, "You") ? "wins" : "win");
        draw_text_center_shadow((float)W / 2, y, b, wt->color, 1, big ? 2 : 2);
    } else {
        draw_text_center_shadow((float)W / 2, y, "A draw", UI_TEXT, 1, 2);
    }
    y += big ? 44 : 38;
    if (G.mode == MODE_CAMPAIGN && G.lastWinnerId == 0) {
        int st = campaign_stars(G.campaignBattle, true, G.tanks[0].hp, G.tanks[0].maxHp, G.roundCount + 1);
        snprintf(b, sizeof b, "%s   %s   %s   +$%d", st > 0 ? "* win" : ". win", st > 1 ? "* armour" : ". armour",
                 st > 2 ? "* par" : ". par", BATTLES[G.campaignBattle].reward);
        draw_text_center((float)W / 2, y, b, UI_HOT, 1, 1);
    } else if (G.seriesOver && G.mode == MODE_SKIRMISH) {
        int best = 0;
        for (int i = 1; i < G.numPlayers; i++) if (G.matchWins[i] > G.matchWins[best]) best = i;
        snprintf(b, sizeof b, "%s takes the series %d of %d", G.tanks[best].name, G.matchWins[best], G.matchNumber);
        draw_text_center((float)W / 2, y, b, UI_HOT, 1, 1);
    } else {
        snprintf(b, sizeof b, "match %d took %d round%s", G.matchNumber, G.roundCount + 1, G.roundCount ? "s" : "");
        draw_text_center((float)W / 2, y, b, UI_DIM, 1, 1);
    }
    y += big ? 30 : 24;
    float lx = (float)p.x + 30;
    float cols[5] = { lx + 20, (float)p.x + (float)pw * 0.42f, (float)p.x + (float)pw * 0.55f,
                      (float)p.x + (float)pw * 0.68f, (float)p.x + (float)pw * 0.82f };
    draw_text(cols[0], y, "tank", UI_FAINT, 1, 1);
    draw_text(cols[1], y, "wins", UI_FAINT, 1, 1);
    draw_text(cols[2], y, "kills", UI_FAINT, 1, 1);
    draw_text(cols[3], y, "damage", UI_FAINT, 1, 1);
    draw_text(cols[4], y, "earned", UI_FAINT, 1, 1);
    y += (float)rowH;
    for (int i = 0; i < G.numPlayers; i++) {
        const Tank *t = &G.tanks[i];
        if (i == G.lastWinnerId) round_rect(lx, y - 4, (float)pw - 60, (float)rowH - 2, 4, 0x2a2410, 1);
        fill_circle(lx + 8, y + 8, 5, t->color, t->hp > 0 ? 1 : 0.4f);
        draw_text(cols[0], y, t->name, t->hp > 0 ? UI_TEXT : UI_FAINT, 1, 1);
        snprintf(b, sizeof b, "%d", G.matchWins[i]); draw_text(cols[1], y, b, UI_TEXT, 1, 1);
        snprintf(b, sizeof b, "%d", G.kills[i]); draw_text(cols[2], y, b, UI_TEXT, 1, 1);
        snprintf(b, sizeof b, "%d", G.damageDealt[i]); draw_text(cols[3], y, b, UI_TEXT, 1, 1);
        snprintf(b, sizeof b, "$%d", G.earned[i]); draw_text(cols[4], y, b, UI_GOOD, 1, 1);
        y += (float)rowH;
    }
    const char *labels[GAMEOVER_ROWS] = { "Next Match", "Main Menu", "Quit" };
    if (G.mode == MODE_CAMPAIGN) {
        labels[0] = G.lastWinnerId == 0 ? "Continue" : "Retry";
        labels[1] = "Campaign Map";
    } else if (G.seriesOver) {
        labels[0] = "New Series";
    }
    menu_items(GAMEOVER_ROWS, labels, G.gameoverCursor, top);
    if (G.autoplayTimer > 0)
        snprintf(b, sizeof b, "next match in %d   any key stays", (int)ceilf(G.autoplayTimer / 1000.0f));
    else
        snprintf(b, sizeof b, "UP/DOWN choose   ENTER select");
    draw_text_center((float)W / 2, (float)(p.y + p.h) - 22, b, G.autoplayTimer > 0 ? UI_HOT : UI_FAINT, 1, 1);
}

/* ---------- frame ---------- */
static int lastState = -1, lastScreen = -1;
static float fade;

static void pack_out(void)
{
    if (OW == W && OH == H) {
        (void)sr_pack_rgba(&canvas, fb, (size_t)W * H * 4);
        return;
    }
    if (!outCanvas.px) return;
    sr_clear(&outCanvas, 0x000000);
    float s = fminf((float)OW / (float)W, (float)OH / (float)H);
    int dw = (int)((float)W * s), dh = (int)((float)H * s);
    sr_blit_scaled(&outCanvas, &canvas, (OW - dw) / 2, (OH - dh) / 2, dw, dh, 1);
    (void)sr_pack_rgba(&outCanvas, fb, (size_t)OW * OH * 4);
}

void render_frame(void)
{
    if (!canvas.px || !fb) return;
    animT += 1.0f / 30.0f;
    int view = G.gameState == GS_PAUSED ? G.pauseFrom : G.gameState;
    int screenKey = G.gameState == GS_START ? G.screen : G.gameState == GS_PAUSED && G.screen ? 100 + G.screen : -1;
    /* aiming, a shot in flight and the hand-over to the next tank are one
     * screen: dipping to black at each of them made the field flash
     * between turns, so only real screen changes fade */
    int fadeView = view == GS_ANIMATING || view == GS_TURN_ENDING ? GS_PLAYING : view;
    if (fadeView != lastState || screenKey != lastScreen) {
        bool big = (lastState == GS_START) != (view == GS_START) || lastState == -1;
        fade = big ? 1.0f : 0.45f;
        lastState = fadeView;
        lastScreen = screenKey;
    }

    if (G.gameState == GS_START) {
        draw_front();
    } else {
        draw_world();
        if (view == GS_STORE) draw_store();
        else if (view != GS_START) {
            draw_hud();
            if (G.showWeaponPicker && G.gameState == GS_PLAYING) draw_picker();
            if (view == GS_GAMEOVER && G.gameState == GS_GAMEOVER) draw_gameover();
        }
        if (G.gameState == GS_PAUSED) {
            if (G.screen == SCR_HELP) draw_help();
            else if (G.screen == SCR_SETTINGS) draw_menu_screen(SCR_SETTINGS);
            else draw_pause();
        }
    }
    if (fade > 0.01f) {
        screen_tint(0x000000, fade);
        fade *= 0.72f;
    } else {
        fade = 0;
    }
    pack_out();
}

float render_fade_level(void)
{
    return fade;
}

/* gfx.c - images, resampling, atlas text and drawing helpers. */
#include "gfx.h"

#include "kilix_assets.h"
#include "kilix_game_audio.h"   /* kilix_game_data_root_from_executable */

#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

/* ------------------------------------------------------------ assets */

static char root[1024] = "assets";

void asset_root_init(void)
{
    (void)kilix_game_data_root_from_executable(
        "KILIX_SOLITAIRE_ASSETS", "assets", "../share/kilix-solitaire/assets",
        root, sizeof root);
}

const char *asset_root(void) { return root; }

const char *asset_path(const char *relative)
{
    static char buffers[8][1200];
    static int next;
    next = (next + 1) % 8;
    snprintf(buffers[next], sizeof buffers[next], "%s/%s", root, relative);
    return buffers[next];
}

/* ------------------------------------------------------------ images */

bool img_load_png(sr_canvas *out, const char *path)
{
    kilix_asset_image image = {0};
    kilix_asset_limits limits;
    kilix_asset_limits_init(&limits);
    memset(out, 0, sizeof *out);
    if (kilix_asset_image_load_png(&image, path, &limits) != KILIX_ASSET_OK)
        return false;
    if (!sr_canvas_init(out, (int)image.width, (int)image.height)) {
        kilix_asset_image_clear(&image);
        return false;
    }
    for (uint32_t y = 0; y < image.height; y++) {
        const uint8_t *row = image.pixels + y * image.stride;
        uint32_t *dst = out->px + (size_t)y * image.width;
        for (uint32_t x = 0; x < image.width; x++) {
            uint32_t r = row[4 * x], g = row[4 * x + 1], b = row[4 * x + 2], a = row[4 * x + 3];
            r = (r * a + 127) / 255;
            g = (g * a + 127) / 255;
            b = (b * a + 127) / 255;
            dst[x] = (a << 24) | (r << 16) | (g << 8) | b;
        }
    }
    kilix_asset_image_clear(&image);
    return true;
}

/* Separable weights: for each output index, a run of source indices. */
typedef struct Taps {
    int *start;
    int *count;
    float *w;
    int stride;
} Taps;

static bool taps_build(Taps *t, int out_n, int src_off, int src_n)
{
    double scale = (double)src_n / out_n;
    int stride = scale > 1.0 ? (int)ceil(scale) + 2 : 2;
    t->stride = stride;
    t->start = malloc(sizeof(int) * (size_t)out_n);
    t->count = malloc(sizeof(int) * (size_t)out_n);
    t->w = calloc((size_t)out_n * (size_t)stride, sizeof(float));
    if (!t->start || !t->count || !t->w) return false;
    for (int i = 0; i < out_n; i++) {
        float *w = t->w + (size_t)i * stride;
        if (scale > 1.0) {
            double a = i * scale, b = (i + 1) * scale;
            int s0 = (int)floor(a), s1 = (int)ceil(b);
            if (s1 > src_n) s1 = src_n;
            int n = 0;
            double total = 0;
            for (int s = s0; s < s1 && n < stride; s++, n++) {
                double lo = s > a ? s : a, hi = s + 1 < b ? s + 1 : b;
                w[n] = (float)(hi - lo);
                total += hi - lo;
            }
            for (int k = 0; k < n; k++) w[k] = (float)(w[k] / total);
            t->start[i] = src_off + s0;
            t->count[i] = n;
        } else {
            double c = (i + 0.5) * scale - 0.5;
            int s0 = (int)floor(c);
            double f = c - s0;
            if (s0 < 0) { s0 = 0; f = 0; }
            if (s0 >= src_n - 1) { s0 = src_n - 1; f = 0; }
            w[0] = (float)(1.0 - f);
            w[1] = (float)f;
            t->start[i] = src_off + s0;
            t->count[i] = s0 + 1 < src_n ? 2 : 1;
        }
    }
    return true;
}

static void taps_free(Taps *t)
{
    free(t->start);
    free(t->count);
    free(t->w);
}

void img_resample_rect(sr_canvas *dst, const sr_canvas *src, int sx, int sy, int sw, int sh)
{
    if (!dst->px || !src->px || dst->w <= 0 || dst->h <= 0) return;
    if (sx < 0) { sw += sx; sx = 0; }
    if (sy < 0) { sh += sy; sy = 0; }
    if (sx + sw > src->w) sw = src->w - sx;
    if (sy + sh > src->h) sh = src->h - sy;
    if (sw <= 0 || sh <= 0) return;
    Taps tx = {0}, ty = {0};
    float *mid = malloc(sizeof(float) * 4 * (size_t)dst->w * (size_t)sh);
    if (!mid || !taps_build(&tx, dst->w, sx, sw) || !taps_build(&ty, dst->h, sy, sh)) {
        free(mid);
        taps_free(&tx);
        taps_free(&ty);
        return;
    }
    for (int y = 0; y < sh; y++) {
        const uint32_t *row = src->px + (size_t)(sy + y) * src->w;
        float *out = mid + (size_t)y * dst->w * 4;
        for (int x = 0; x < dst->w; x++) {
            const float *w = tx.w + (size_t)x * tx.stride;
            float a = 0, r = 0, g = 0, b = 0;
            for (int k = 0; k < tx.count[x]; k++) {
                uint32_t p = row[tx.start[x] + k];
                a += w[k] * (float)(p >> 24);
                r += w[k] * (float)((p >> 16) & 255);
                g += w[k] * (float)((p >> 8) & 255);
                b += w[k] * (float)(p & 255);
            }
            out[4 * x] = a; out[4 * x + 1] = r; out[4 * x + 2] = g; out[4 * x + 3] = b;
        }
    }
    for (int y = 0; y < dst->h; y++) {
        const float *w = ty.w + (size_t)y * ty.stride;
        uint32_t *out = dst->px + (size_t)y * dst->w;
        for (int x = 0; x < dst->w; x++) {
            float a = 0, r = 0, g = 0, b = 0;
            for (int k = 0; k < ty.count[y]; k++) {
                const float *m = mid + ((size_t)(ty.start[y] - sy + k) * dst->w + x) * 4;
                a += w[k] * m[0]; r += w[k] * m[1]; g += w[k] * m[2]; b += w[k] * m[3];
            }
            int ia = (int)(a + 0.5f), ir = (int)(r + 0.5f), ig = (int)(g + 0.5f), ib = (int)(b + 0.5f);
            if (ia > 255) ia = 255;
            if (ir > ia) ir = ia;
            if (ig > ia) ig = ia;
            if (ib > ia) ib = ia;
            out[x] = ((uint32_t)ia << 24) | ((uint32_t)ir << 16) | ((uint32_t)ig << 8) | (uint32_t)ib;
        }
    }
    free(mid);
    taps_free(&tx);
    taps_free(&ty);
}

void img_resample(sr_canvas *dst, const sr_canvas *src)
{
    img_resample_rect(dst, src, 0, 0, src->w, src->h);
}

bool img_cover(sr_canvas *out, const sr_canvas *src, int w, int h)
{
    memset(out, 0, sizeof *out);
    if (!src->px || w <= 0 || h <= 0 || !sr_canvas_init(out, w, h)) return false;
    double want = (double)w / h, have = (double)src->w / src->h;
    int sx = 0, sy = 0, sw = src->w, sh = src->h;
    if (have > want) { sw = (int)(src->h * want + 0.5); sx = (src->w - sw) / 2; }
    else { sh = (int)(src->w / want + 0.5); sy = (src->h - sh) / 2; }
    img_resample_rect(out, src, sx, sy, sw, sh);
    return true;
}

bool img_downsample(sr_canvas *out, const sr_canvas *src, int factor)
{
    memset(out, 0, sizeof *out);
    if (factor < 1 || !sr_canvas_init(out, src->w / factor, src->h / factor)) return false;
    img_resample_rect(out, src, 0, 0, out->w * factor, out->h * factor);
    return true;
}

/* ------------------------------------------------------------ fonts */

enum { GLYPHS = 95, CACHE_SIZES = 24 };

typedef struct Atlas {
    sr_canvas img;
    int size, ascent, descent, cell_w, cell_h, cols, pad, first;
    float advance[GLYPHS];
    int shift[GLYPHS];
} Atlas;

typedef struct SizedFace {
    int face, px;
    unsigned use;
    float scale;
    int cell_w, cell_h;
    sr_canvas glyph[GLYPHS];
    bool made[GLYPHS];
} SizedFace;

static Atlas atlas[FONT_COUNT];
static SizedFace cache[CACHE_SIZES];
static unsigned use_clock;
static bool fonts_ok;

static bool atlas_load(Atlas *a, const char *name, char *error, size_t error_size)
{
    char rel[64];
    snprintf(rel, sizeof rel, "fonts/%s.txt", name);
    FILE *f = fopen(asset_path(rel), "r");
    if (!f) {
        snprintf(error, error_size, "missing %s", asset_path(rel));
        return false;
    }
    char tag[32], fname[32];
    int ver, last;
    bool ok = fscanf(f, "%31s %d %31s", tag, &ver, fname) == 3 &&
              fscanf(f, " size %d ascent %d descent %d cell %d %d cols %d pad %d first %d last %d",
                     &a->size, &a->ascent, &a->descent, &a->cell_w, &a->cell_h, &a->cols,
                     &a->pad, &a->first, &last) == 9 &&
              strcmp(tag, "kxfont") == 0 && a->first == 32 && last == 126 && a->cols > 0;
    for (int i = 0; ok && i < GLYPHS; i++) {
        int code;
        ok = fscanf(f, "%d %f %d", &code, &a->advance[i], &a->shift[i]) == 3 && code == 32 + i;
    }
    fclose(f);
    if (!ok) {
        snprintf(error, error_size, "bad font metrics %s", rel);
        return false;
    }
    snprintf(rel, sizeof rel, "fonts/%s.png", name);
    if (!img_load_png(&a->img, asset_path(rel))) {
        snprintf(error, error_size, "cannot load %s", asset_path(rel));
        return false;
    }
    return true;
}

bool font_init(char *error, size_t error_size)
{
    if (fonts_ok) return true;
    if (!atlas_load(&atlas[FONT_UI], "ui", error, error_size)) return false;
    if (!atlas_load(&atlas[FONT_SERIF], "serif", error, error_size)) return false;
    fonts_ok = true;
    return true;
}

bool font_ready(void) { return fonts_ok; }

static void sized_clear(SizedFace *s)
{
    for (int i = 0; i < GLYPHS; i++)
        if (s->made[i]) sr_canvas_free(&s->glyph[i]);
    memset(s, 0, sizeof *s);
}

void font_shutdown(void)
{
    for (int i = 0; i < CACHE_SIZES; i++) sized_clear(&cache[i]);
    for (int f = 0; f < FONT_COUNT; f++) sr_canvas_free(&atlas[f].img);
    fonts_ok = false;
}

static SizedFace *sized(FontFace f, int px)
{
    SizedFace *victim = &cache[0];
    for (int i = 0; i < CACHE_SIZES; i++) {
        SizedFace *s = &cache[i];
        if (s->px == px && s->face == (int)f && s->scale > 0) {
            s->use = ++use_clock;
            return s;
        }
        if (s->use < victim->use) victim = s;
    }
    sized_clear(victim);
    const Atlas *a = &atlas[f];
    victim->face = f;
    victim->px = px;
    victim->scale = (float)px / (float)a->size;
    victim->cell_w = (int)ceilf(a->cell_w * victim->scale);
    victim->cell_h = (int)ceilf(a->cell_h * victim->scale);
    victim->use = ++use_clock;
    return victim;
}

static const sr_canvas *glyph(SizedFace *s, int i)
{
    if (!s->made[i]) {
        const Atlas *a = &atlas[s->face];
        if (!sr_canvas_init(&s->glyph[i], s->cell_w, s->cell_h)) return NULL;
        int sx = (i % a->cols) * a->cell_w, sy = (i / a->cols) * a->cell_h;
        int sw = (int)(s->cell_w / s->scale + 0.5f), sh = (int)(s->cell_h / s->scale + 0.5f);
        if (sx + sw > a->img.w) sw = a->img.w - sx;
        if (sy + sh > a->img.h) sh = a->img.h - sy;
        img_resample_rect(&s->glyph[i], &a->img, sx, sy, sw, sh);
        s->made[i] = true;
    }
    return &s->glyph[i];
}

static int glyph_index(unsigned char ch) { return ch >= 32 && ch <= 126 ? ch - 32 : '?' - 32; }

int text_width(FontFace f, int px, const char *s)
{
    if (!fonts_ok || !s) return 0;
    const Atlas *a = &atlas[f];
    float w = 0, k = (float)px / a->size;
    for (; *s; s++) w += a->advance[glyph_index((unsigned char)*s)] * k;
    return (int)(w + 0.5f);
}

int text_line_height(FontFace f, int px)
{
    const Atlas *a = &atlas[f];
    return fonts_ok ? (int)((a->ascent + a->descent) * (float)px / a->size + 0.5f) : px;
}

int text_ascent(FontFace f, int px)
{
    const Atlas *a = &atlas[f];
    return fonts_ok ? (int)(a->ascent * (float)px / a->size + 0.5f) : px;
}

void text_draw(sr_canvas *c, FontFace f, int px, float x, float y, const char *s,
               uint32_t rgb, float alpha)
{
    if (!fonts_ok || !s || px < 4) return;
    SizedFace *sf = sized(f, px);
    const Atlas *a = &atlas[f];
    float pen = x, k = sf->scale;
    int top = (int)lroundf(y - a->pad * k);
    for (; *s; s++) {
        int i = glyph_index((unsigned char)*s);
        if (*s != ' ') {
            const sr_canvas *g = glyph(sf, i);
            if (g) sr_blit_tint(c, g, (int)lroundf(pen - (a->pad + a->shift[i]) * k), top, rgb, alpha);
        }
        pen += a->advance[i] * k;
    }
}

void text_draw_center(sr_canvas *c, FontFace f, int px, float cx, float y, const char *s,
                      uint32_t rgb, float alpha)
{
    text_draw(c, f, px, cx - text_width(f, px, s) / 2.0f, y, s, rgb, alpha);
}

void text_draw_shadow(sr_canvas *c, FontFace f, int px, float x, float y, const char *s,
                      uint32_t rgb, float alpha)
{
    float o = px / 18.0f;
    if (o < 1) o = 1;
    text_draw(c, f, px, x + o, y + o, s, 0x000000, alpha * 0.45f);
    text_draw(c, f, px, x + o * 0.5f, y + o * 1.6f, s, 0x000000, alpha * 0.25f);
    text_draw(c, f, px, x, y, s, rgb, alpha);
}

void text_draw_center_shadow(sr_canvas *c, FontFace f, int px, float cx, float y,
                             const char *s, uint32_t rgb, float alpha)
{
    text_draw_shadow(c, f, px, cx - text_width(f, px, s) / 2.0f, y, s, rgb, alpha);
}

int text_fit(FontFace f, const char *s, int width, int max_px, int min_px)
{
    int px = max_px;
    while (px > min_px && text_width(f, px, s) > width) px--;
    return px;
}

int text_wrap(sr_canvas *c, FontFace f, int px, float x, float y, int width,
              const char *s, uint32_t rgb, float alpha, bool draw)
{
    char line[512];
    int lh = (int)(text_line_height(f, px) * 1.08f);
    float cy = y;
    while (*s) {
        if (*s == '\n') { s++; cy += lh; continue; }
        size_t best = 0, i = 0;
        line[0] = 0;
        for (;;) {
            while (s[i] && s[i] != ' ' && s[i] != '\n') i++;
            if (i >= sizeof line) break;
            char tmp[512];
            memcpy(tmp, s, i);
            tmp[i] = 0;
            if (best && text_width(f, px, tmp) > width) break;
            best = i;
            if (!s[i] || s[i] == '\n') break;
            i++;
        }
        if (best == 0) best = i ? i : 1;
        memcpy(line, s, best);
        line[best] = 0;
        if (draw && c) text_draw(c, f, px, x, cy, line, rgb, alpha);
        s += best;
        while (*s == ' ') s++;
        if (*s == '\n') s++;
        cy += lh;
    }
    return (int)(cy - y);
}

/* ------------------------------------------------------------ helpers */

uint32_t color_lerp(uint32_t a, uint32_t b, float t)
{
    return sr_mix(a & 0xFFFFFF, b & 0xFFFFFF, t < 0 ? 0 : t > 1 ? 1 : t);
}

static void shadow_direct(sr_canvas *c, float x, float y, float w, float h, float r, float spread, float alpha)
{
    int steps = (int)(spread / 1.5f);
    if (steps < 2) steps = 2;
    if (steps > 8) steps = 8;
    /* The middle of the shadow is hidden under whatever casts it, so only the
     * four bands around it are drawn: same look, a fraction of the pixels. */
    int ix0 = (int)ceilf(x + r + 1), iy0 = (int)ceilf(y + r + 1);
    int ix1 = (int)floorf(x + w - r - 1), iy1 = (int)floorf(y + h - r - 1);
    int sx0 = c->clip_x0, sy0 = c->clip_y0, sx1 = c->clip_x1, sy1 = c->clip_y1;
    int bands[4][4];
    int nb = 0;
    if (ix1 - ix0 < 4 || iy1 - iy0 < 4) {
        bands[nb][0] = sx0; bands[nb][1] = sy0; bands[nb][2] = sx1; bands[nb][3] = sy1; nb++;
    } else {
        int b[4][4] = {{sx0, sy0, sx1, iy0}, {sx0, iy1, sx1, sy1}, {sx0, iy0, ix0, iy1}, {ix1, iy0, sx1, iy1}};
        memcpy(bands, b, sizeof b);
        nb = 4;
    }
    for (int k = 0; k < nb; k++) {
        int bx0 = bands[k][0] > sx0 ? bands[k][0] : sx0, by0 = bands[k][1] > sy0 ? bands[k][1] : sy0;
        int bx1 = bands[k][2] < sx1 ? bands[k][2] : sx1, by1 = bands[k][3] < sy1 ? bands[k][3] : sy1;
        if (bx1 <= bx0 || by1 <= by0) continue;
        sr_canvas_set_clip(c, bx0, by0, bx1 - bx0, by1 - by0);
        for (int i = steps; i >= 1; i--) {
            float e = spread * i / steps;
            gfx_fill_round_rect(c, x - e * 0.5f, y - e * 0.3f, w + e, h + e, r + e * 0.5f, 0x000000,
                                alpha / steps * 1.2f);
        }
    }
    c->clip_x0 = sx0;
    c->clip_y0 = sy0;
    c->clip_x1 = sx1;
    c->clip_y1 = sy1;
}

/* Panels and tiles redraw every frame at the same few sizes, so each soft
 * shadow is drawn once into a sprite and blitted after that. */
enum { SHADOW_CACHE = 10 };
static struct {
    int w, h, r, spread, alpha;
    unsigned use;
    sr_canvas img;
} shadow_cache[SHADOW_CACHE];
static unsigned shadow_tick;

void draw_soft_shadow(sr_canvas *c, float x, float y, float w, float h, float r,
                      float spread, float alpha)
{
    int iw = (int)lroundf(w), ih = (int)lroundf(h);
    int ir = (int)lroundf(r * 4), is = (int)lroundf(spread * 4), ia = (int)lroundf(alpha * 1000);
    if (iw <= 0 || ih <= 0 || !(alpha > 0.0f)) return;
    int m = (int)ceilf(spread) + 3;
    int slot = -1, oldest = 0;
    for (int i = 0; i < SHADOW_CACHE; i++) {
        if (shadow_cache[i].img.px && shadow_cache[i].w == iw && shadow_cache[i].h == ih && shadow_cache[i].r == ir &&
            shadow_cache[i].spread == is && shadow_cache[i].alpha == ia) {
            slot = i;
            break;
        }
        if (shadow_cache[i].use < shadow_cache[oldest].use) oldest = i;
    }
    if (slot < 0) {
        slot = oldest;
        sr_canvas *img = &shadow_cache[slot].img;
        sr_canvas_free(img);
        if (!sr_canvas_init(img, iw + 2 * m, ih + 2 * m)) {
            shadow_direct(c, x, y, w, h, r, spread, alpha);
            return;
        }
        memset(img->px, 0, (size_t)img->w * img->h * 4);
        shadow_direct(img, (float)m, (float)m, (float)iw, (float)ih, ir / 4.0f, is / 4.0f, alpha);
        shadow_cache[slot].w = iw;
        shadow_cache[slot].h = ih;
        shadow_cache[slot].r = ir;
        shadow_cache[slot].spread = is;
        shadow_cache[slot].alpha = ia;
    }
    shadow_cache[slot].use = ++shadow_tick;
    gfx_blit_alpha(c, &shadow_cache[slot].img, (int)lroundf(x) - m, (int)lroundf(y) - m, 1.0f);
}

void gfx_cache_free(void)
{
    for (int i = 0; i < SHADOW_CACHE; i++) {
        sr_canvas_free(&shadow_cache[i].img);
        shadow_cache[i].w = 0;
    }
}

void draw_panel(sr_canvas *c, float x, float y, float w, float h, float r,
                uint32_t fill, float fill_alpha, uint32_t rim, float rim_alpha)
{
    draw_soft_shadow(c, x, y + r * 0.4f, w, h, r, r * 1.4f + 6, 0.35f);
    gfx_fill_round_rect(c, x, y, w, h, r, fill, fill_alpha);
    gfx_stroke_round_rect(c, x + 0.5f, y + 0.5f, w - 1, h - 1, r, 1.5f, rim, rim_alpha);
}

void draw_glow(sr_canvas *c, float x, float y, float w, float h, float r,
               uint32_t rgb, float alpha, float width)
{
    for (int i = 3; i >= 1; i--) {
        float e = width * i;
        gfx_stroke_round_rect(c, x - e * 0.5f, y - e * 0.5f, w + e, h + e, r + e * 0.5f,
                             width * 1.2f, rgb, alpha * (0.22f + 0.1f * (3 - i)));
    }
    gfx_stroke_round_rect(c, x, y, w, h, r, width, rgb, alpha);
}

void draw_vertical_gradient(sr_canvas *c, int x, int y, int w, int h,
                            uint32_t top, uint32_t bottom, float alpha)
{
    for (int i = 0; i < h; i++)
        sr_fill_rect(c, (float)x, (float)(y + i), (float)w, 1.0f,
                     color_lerp(top, bottom, h > 1 ? (float)i / (h - 1) : 0), alpha);
}

/* Suit outlines in a unit box (-1..1, y down) as cubic segments. */
typedef struct Seg { float x0, y0, x1, y1, x2, y2, x3, y3; } Seg;

static const Seg HEART[] = {
    {0.00f, 0.95f, 0.25f, 0.62f, 1.02f, 0.22f, 0.96f, -0.38f},
    {0.96f, -0.38f, 0.90f, -0.98f, 0.14f, -1.02f, 0.00f, -0.52f},
    {0.00f, -0.52f, -0.14f, -1.02f, -0.90f, -0.98f, -0.96f, -0.38f},
    {-0.96f, -0.38f, -1.02f, 0.22f, -0.25f, 0.62f, 0.00f, 0.95f},
};
static const Seg SPADE[] = {
    {0.00f, -1.00f, 0.30f, -0.62f, 1.02f, -0.36f, 0.96f, 0.16f},
    {0.96f, 0.16f, 0.92f, 0.66f, 0.22f, 0.70f, 0.06f, 0.30f},
    {0.06f, 0.30f, 0.08f, 0.62f, 0.20f, 0.86f, 0.40f, 0.98f},
    {0.40f, 0.98f, 0.13f, 0.98f, -0.13f, 0.98f, -0.40f, 0.98f},
    {-0.40f, 0.98f, -0.20f, 0.86f, -0.08f, 0.62f, -0.06f, 0.30f},
    {-0.06f, 0.30f, -0.22f, 0.70f, -0.92f, 0.66f, -0.96f, 0.16f},
    {-0.96f, 0.16f, -1.02f, -0.36f, -0.30f, -0.62f, 0.00f, -1.00f},
};
static const Seg DIAMOND[] = {
    {0.00f, -1.00f, 0.22f, -0.62f, 0.50f, -0.28f, 0.80f, 0.00f},
    {0.80f, 0.00f, 0.50f, 0.28f, 0.22f, 0.62f, 0.00f, 1.00f},
    {0.00f, 1.00f, -0.22f, 0.62f, -0.50f, 0.28f, -0.80f, 0.00f},
    {-0.80f, 0.00f, -0.50f, -0.28f, -0.22f, -0.62f, 0.00f, -1.00f},
};
static const Seg CLUB_STEM[] = {
    {0.07f, 0.05f, 0.09f, 0.55f, 0.20f, 0.84f, 0.40f, 0.98f},
    {0.40f, 0.98f, 0.13f, 0.98f, -0.13f, 0.98f, -0.40f, 0.98f},
    {-0.40f, 0.98f, -0.20f, 0.84f, -0.09f, 0.55f, -0.07f, 0.05f},
    {-0.07f, 0.05f, -0.02f, 0.05f, 0.02f, 0.05f, 0.07f, 0.05f},
};

static void fill_segs(sr_canvas *c, const Seg *segs, size_t n, float cx, float cy, float k,
                      float ky, uint32_t rgb, float alpha)
{
    float xs[512], ys[512];
    size_t count = 0;
    float tol = k > 40 ? 0.25f : 0.15f;
    for (size_t i = 0; i < n; i++) {
        const Seg *s = &segs[i];
        float px[80], py[80];
        size_t m = sr_flatten_cubic(cx + s->x0 * k, cy + s->y0 * ky, cx + s->x1 * k, cy + s->y1 * ky,
                                    cx + s->x2 * k, cy + s->y2 * ky, cx + s->x3 * k, cy + s->y3 * ky,
                                    tol, px, py, 80);
        if (m > 80) m = 80;
        for (size_t j = (i ? 1 : 0); j < m && count < 512; j++) {
            xs[count] = px[j];
            ys[count] = py[j];
            count++;
        }
    }
    if (count >= 3) sr_fill_polygon_aa(c, xs, ys, count, rgb, alpha);
}

void draw_suit_flip(sr_canvas *c, int suit, float cx, float cy, float s, uint32_t rgb,
                    float alpha, bool flip)
{
    float k = s * 0.5f, ky = flip ? -k : k;
    switch (suit & 3) {
    case 0: fill_segs(c, SPADE, 7, cx, cy, k, ky, rgb, alpha); break;
    case 1: fill_segs(c, HEART, 4, cx, cy, k, ky, rgb, alpha); break;
    case 2: fill_segs(c, DIAMOND, 4, cx, cy, k, ky, rgb, alpha); break;
    default:
        sr_fill_circle(c, cx, cy - 0.50f * ky, 0.43f * k, rgb, alpha);
        sr_fill_circle(c, cx - 0.50f * k, cy + 0.08f * ky, 0.43f * k, rgb, alpha);
        sr_fill_circle(c, cx + 0.50f * k, cy + 0.08f * ky, 0.43f * k, rgb, alpha);
        {
            float tx[3] = {cx, cx - 0.4f * k, cx + 0.4f * k};
            float ty[3] = {cy - 0.4f * ky, cy + 0.2f * ky, cy + 0.2f * ky};
            sr_fill_polygon_aa(c, tx, ty, 3, rgb, alpha);
        }
        fill_segs(c, CLUB_STEM, 4, cx, cy, k, ky, rgb, alpha);
        break;
    }
}

void draw_suit(sr_canvas *c, int suit, float cx, float cy, float s, uint32_t rgb, float alpha)
{
    draw_suit_flip(c, suit, cx, cy, s, rgb, alpha, false);
}

/* ------------------------------------------------------------ fast rounded rectangles
 *
 * Same coverage as soft-raster's sr_fill_round_rect/sr_stroke_round_rect (the
 * signed distance of each pixel centre), but each row only evaluates the
 * distance near the edges: the solid middle of a fill is one span blend, and
 * the empty middle of a stroke is skipped. The SDK version evaluates every
 * pixel of the bounding box, which made full-screen panels cost ~50 ms each.
 * See .briefs/SDK-CHANGES.md; --ui-test checks the two agree pixel for pixel. */

static float rr_sd(float px, float py, float cx, float cy, float ex, float ey, float r)
{
    float qx = fabsf(px - cx) - (ex - r);
    float qy = fabsf(py - cy) - (ey - r);
    float mx = qx > 0.0f ? qx : 0.0f;
    float my = qy > 0.0f ? qy : 0.0f;
    float outer = sqrtf(mx * mx + my * my);
    float inner = fmaxf(qx, qy);
    if (inner > 0.0f) inner = 0.0f;
    return outer + inner - r;
}

static inline void rr_blend(uint32_t *p, uint32_t rgb, int ai)
{
    uint32_t d = *p;
    int dr = (int)((d >> 16) & 255u), dg = (int)((d >> 8) & 255u), db = (int)(d & 255u), da = (int)(d >> 24);
    int r = (int)((rgb >> 16) & 255u), g = (int)((rgb >> 8) & 255u), b = (int)(rgb & 255u);
    dr += ((r - dr) * ai) >> 8;
    dg += ((g - dg) * ai) >> 8;
    db += ((b - db) * ai) >> 8;
    da += ((255 - da) * ai) >> 8;
    *p = ((uint32_t)da << 24) | ((uint32_t)dr << 16) | ((uint32_t)dg << 8) | (uint32_t)db;
}

static inline int rr_ai(float a)
{
    return a >= 1.0f ? 256 : (int)(a * 256.0f + 0.5f);
}

static inline float rr_sat(float v)
{
    return v < 0.0f ? 0.0f : v > 1.0f ? 1.0f : v;
}

/* Half-width of the row at vertical offset dy from the centre inside which
 * the signed distance is <= -s; negative when no pixel of the row qualifies. */
static float rr_half(float dy, float ex, float ey, float r, float s)
{
    float qy = dy - (ey - r);
    if (qy > r - s) return -1.0f;
    if (qy <= 0.0f) return ex - s;
    float k = (r - s) * (r - s) - qy * qy;
    return k < 0.0f ? -1.0f : ex - r + sqrtf(k);
}

static void rr_shape(sr_canvas *c, float x, float y, float w, float h, float r, float band, uint32_t rgb,
                     float alpha)
{
    if (!c || !c->px || !isfinite(x) || !isfinite(y) || !isfinite(w) || !isfinite(h) || !isfinite(r) ||
        !(alpha > 0.0f) || !(w > 0.0f) || !(h > 0.0f))
        return;
    float ex = w * 0.5f, ey = h * 0.5f, cx = x + ex, cy = y + ey;
    float rr = r > 0.0f ? r : 0.0f;
    rr = fminf(rr, fminf(ex, ey));
    float pad = (band > 0.0f ? band : 0.0f) + 1.0f;
    double fx0 = floor((double)(cx - ex - pad)), fx1 = ceil((double)(cx + ex + pad));
    double fy0 = floor((double)(cy - ey - pad)), fy1 = ceil((double)(cy + ey + pad));
    int bx0 = fx0 < c->clip_x0 ? c->clip_x0 : fx0 > c->clip_x1 ? c->clip_x1 : (int)fx0;
    int bx1 = fx1 < c->clip_x0 ? c->clip_x0 : fx1 > c->clip_x1 ? c->clip_x1 : (int)fx1;
    int by0 = fy0 < c->clip_y0 ? c->clip_y0 : fy0 > c->clip_y1 ? c->clip_y1 : (int)fy0;
    int by1 = fy1 < c->clip_y0 ? c->clip_y0 : fy1 > c->clip_y1 ? c->clip_y1 : (int)fy1;
    int solid_ai = rr_ai(alpha);
    /* outer reach (any coverage) and inner span (fill: full; stroke: empty) */
    float s_out = band < 0.0f ? -0.5f : -(band + 0.5f);
    float s_in = band < 0.0f ? 0.5f : band + 0.5f;
    for (int py = by0; py < by1; py++) {
        uint32_t *row = c->px + (size_t)py * (size_t)c->w;
        float fy = (float)py + 0.5f, dy = fabsf(fy - cy);
        float ho = rr_half(dy, ex, ey, rr, s_out) + 1.0f;   /* +1: slack for rounding */
        if (ho < 0.0f) continue;
        float hi = rr_half(dy, ex, ey, rr, s_in) - 1.0f;
        int xo0 = (int)floorf(cx - ho - 0.5f), xo1 = (int)ceilf(cx + ho - 0.5f) + 1;
        if (xo0 < bx0) xo0 = bx0;
        if (xo1 > bx1) xo1 = bx1;
        int xi0 = xo1, xi1 = xo1;                           /* empty inner span */
        if (hi > 0.0f) {
            xi0 = (int)ceilf(cx - hi - 0.5f);
            xi1 = (int)floorf(cx + hi - 0.5f) + 1;
            if (xi0 < xo0) xi0 = xo0;
            if (xi0 > xo1) xi0 = xo1;
            if (xi1 > xo1) xi1 = xo1;
            if (xi1 < xi0) xi1 = xi0;
        }
        for (int px = xo0; px < xi0; px++) {
            float d = rr_sd((float)px + 0.5f, fy, cx, cy, ex, ey, rr);
            float cov = band < 0.0f ? rr_sat(0.5f - d) : rr_sat(0.5f - (fabsf(d) - band));
            int ai = cov > 0.0f ? rr_ai(alpha * cov) : 0;
            if (ai > 0) rr_blend(row + px, rgb, ai);
        }
        if (band < 0.0f) {
            if (solid_ai > 0)
                for (int px = xi0; px < xi1; px++) rr_blend(row + px, rgb, solid_ai);
        }
        for (int px = xi1; px < xo1; px++) {
            float d = rr_sd((float)px + 0.5f, fy, cx, cy, ex, ey, rr);
            float cov = band < 0.0f ? rr_sat(0.5f - d) : rr_sat(0.5f - (fabsf(d) - band));
            int ai = cov > 0.0f ? rr_ai(alpha * cov) : 0;
            if (ai > 0) rr_blend(row + px, rgb, ai);
        }
    }
}

void gfx_fill_round_rect(sr_canvas *c, float x, float y, float w, float h, float r, uint32_t rgb, float alpha)
{
    rr_shape(c, x, y, w, h, r, -1.0f, rgb, alpha);
}

void gfx_stroke_round_rect(sr_canvas *c, float x, float y, float w, float h, float r, float line, uint32_t rgb,
                           float alpha)
{
    float band = line * 0.5f;
    if (!(band > 0.5f)) band = 0.5f;
    rr_shape(c, x, y, w, h, r, band, rgb, alpha);
}

/* ------------------------------------------------------------ fast alpha blit
 *
 * Bit-identical to sr_blit_alpha (premultiplied source-over with a global
 * alpha), with the divisions by 255 done as shifts and transparent pixels
 * skipped early. Card sprites and shadows go through here every frame. */

static inline int div255(int v)
{
    return (v + 1 + (v >> 8)) >> 8;      /* exact floor(v / 255) for 0..65025 */
}

void gfx_blit_alpha(sr_canvas *dst, const sr_canvas *src, int x, int y, float alpha)
{
    if (!dst || !src || !dst->px || !src->px || !(alpha > 0.0f)) return;
    if (dst->px == src->px) {
        sr_blit_alpha(dst, src, x, y, alpha);
        return;
    }
    int ga = (int)((alpha > 1.0f ? 1.0f : alpha) * 255.0f + 0.5f);
    if (ga <= 0) return;
    int sx0 = x < 0 ? -x : 0, sy0 = y < 0 ? -y : 0;
    int sx1 = src->w < dst->w - x ? src->w : dst->w - x;
    int sy1 = src->h < dst->h - y ? src->h : dst->h - y;
    if (sx0 >= sx1 || sy0 >= sy1) return;
    for (int sy = sy0; sy < sy1; sy++) {
        const uint32_t *s = src->px + (size_t)sy * src->w;
        uint32_t *d = dst->px + (size_t)(y + sy) * dst->w + x;
        for (int sx = sx0; sx < sx1; sx++) {
            uint32_t p = s[sx];
            if (p < 0x01000000u) continue;                 /* alpha 0 */
            int sa = ga == 255 ? (int)(p >> 24) : div255((int)(p >> 24) * ga);
            if (sa <= 0) continue;
            if (sa >= 255) {
                d[sx] = p;
                continue;
            }
            int inv = 255 - sa;
            uint32_t q = d[sx];
            int r = div255((int)((p >> 16) & 255u) * ga) + div255((int)((q >> 16) & 255u) * inv);
            int g = div255((int)((p >> 8) & 255u) * ga) + div255((int)((q >> 8) & 255u) * inv);
            int b = div255((int)(p & 255u) * ga) + div255((int)(q & 255u) * inv);
            int a = sa + div255((int)(q >> 24) * inv);
            d[sx] = ((uint32_t)a << 24) | ((uint32_t)r << 16) | ((uint32_t)g << 8) | (uint32_t)b;
        }
    }
}

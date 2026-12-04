/* The frame: painted backgrounds, the stone board, glowing animated marks,
 * player panels, menus and overlays, drawn into a soft-raster canvas. */
#include "gfx.h"
#include "kilix_assets.h"

#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

/* ---------- palette ---------- */

#define C_INK      0x0a0e1eu
#define C_PANEL    0x121a33u
#define C_EDGE     0x3b4878u
#define C_TEXT     0xe9edf8u
#define C_DIM      0x8e97b8u
#define C_FAINT    0x5a6488u
#define C_GOLD     0xf5d47eu
#define C_GOLD_HI  0xfff1c8u
#define C_X        0xffb050u
#define C_X_CORE   0xfff0d6u
#define C_O        0x5fe6e0u
#define C_O_CORE   0xe2fffdu
#define C_GRID     0xa9bbecu

static uint32_t mark_col(int mark) { return mark == P_X ? C_X : C_O; }
static uint32_t mark_core(int mark) { return mark == P_X ? C_X_CORE : C_O_CORE; }

static float ease_out(float t) { t = clampf_(t, 0, 1); return 1.0f - (1.0f - t) * (1.0f - t) * (1.0f - t); }
static float ease_back(float t)
{
    t = clampf_(t, 0, 1);
    const float c1 = 1.70158f, c3 = c1 + 1.0f;
    return 1.0f + c3 * powf(t - 1.0f, 3.0f) + c1 * powf(t - 1.0f, 2.0f);
}
static float ease_bounce(float t)
{
    t = clampf_(t, 0, 1);
    const float n = 7.5625f, d = 2.75f;
    if (t < 1 / d) return n * t * t;
    if (t < 2 / d) { t -= 1.5f / d; return n * t * t + 0.75f; }
    if (t < 2.5f / d) { t -= 2.25f / d; return n * t * t + 0.9375f; }
    t -= 2.625f / d;
    return n * t * t + 0.984375f;
}

/* ---------- fast rounded rectangles ----------
 *
 * soft-raster's round rectangles evaluate a signed distance at every pixel
 * of the bounding box, which costs ~13 ms for a full-height panel. These
 * evaluate it only along the edges and corners and fill the rest by spans.
 * (Proposed upstream in .briefs/SDK-CHANGES.md.) */

static inline void blend_span(sr_canvas *c, int y, int x0, int x1, uint32_t rgb, float alpha)
{
    int a = (int)(alpha * 256.0f + 0.5f);
    if (a <= 0 || x0 >= x1) return;
    if (a > 256) a = 256;
    int sr = (int)(rgb >> 16 & 0xffu), sg = (int)(rgb >> 8 & 0xffu), sb = (int)(rgb & 0xffu);
    uint32_t *row = c->px + y * c->w;
    for (int x = x0; x < x1; x++) {
        uint32_t d = row[x];
        int dr = (int)(d >> 16 & 0xffu), dg = (int)(d >> 8 & 0xffu), db = (int)(d & 0xffu);
        dr += ((sr - dr) * a) >> 8;
        dg += ((sg - dg) * a) >> 8;
        db += ((sb - db) * a) >> 8;
        row[x] = (d & 0xff000000u) | (uint32_t)dr << 16 | (uint32_t)dg << 8 | (uint32_t)db;
    }
}

static inline float rr_sd(float px, float py, float cx, float cy, float ex, float ey, float r)
{
    float qx = fabsf(px - cx) - (ex - r), qy = fabsf(py - cy) - (ey - r);
    float ox = fmaxf(qx, 0.0f), oy = fmaxf(qy, 0.0f);
    return sqrtf(ox * ox + oy * oy) + fminf(fmaxf(qx, qy), 0.0f) - r;
}

static void rr_shape(sr_canvas *c, float x, float y, float w, float h, float r, float band,
                     uint32_t rgb, float alpha)
{
    if (!(w > 0) || !(h > 0) || !(alpha > 0)) return;
    float ex = w * 0.5f, ey = h * 0.5f, cx = x + ex, cy = y + ey;
    r = clampf_(r, 0.0f, fminf(ex, ey));
    float pad = (band > 0 ? band : 0) + 1.0f;
    int by0 = (int)fmaxf((float)c->clip_y0, floorf(y - pad));
    int by1 = (int)fminf((float)c->clip_y1, ceilf(y + h + pad));
    int bx0 = (int)fmaxf((float)c->clip_x0, floorf(x - pad));
    int bx1 = (int)fminf((float)c->clip_x1, ceilf(x + w + pad));
    if (bx0 >= bx1 || by0 >= by1) return;
    float edge = r + pad + 1.0f;
    for (int py = by0; py < by1; py++) {
        float fy = (float)py + 0.5f;
        bool corner = fy < y + edge || fy > y + h - edge;
        float reach = corner ? edge : pad + 1.0f;
        int l1 = (int)fminf((float)bx1, ceilf(x + reach));
        int r0 = (int)fmaxf((float)bx0, floorf(x + w - reach));
        if (l1 > r0) { l1 = bx1; r0 = bx1; }
        for (int px = bx0; px < l1; px++) {
            float d = rr_sd((float)px + 0.5f, fy, cx, cy, ex, ey, r);
            float cov = band < 0 ? clampf_(0.5f - d, 0, 1) : clampf_(0.5f - (fabsf(d) - band), 0, 1);
            if (cov > 0) blend_span(c, py, px, px + 1, rgb, alpha * cov);
        }
        for (int px = r0; px < bx1; px++) {
            float d = rr_sd((float)px + 0.5f, fy, cx, cy, ex, ey, r);
            float cov = band < 0 ? clampf_(0.5f - d, 0, 1) : clampf_(0.5f - (fabsf(d) - band), 0, 1);
            if (cov > 0) blend_span(c, py, px, px + 1, rgb, alpha * cov);
        }
        if (l1 < r0) {
            float d = rr_sd(cx, fy, cx, cy, ex, ey, r);
            float cov = band < 0 ? clampf_(0.5f - d, 0, 1) : clampf_(0.5f - (fabsf(d) - band), 0, 1);
            if (cov > 0) blend_span(c, py, l1, r0, rgb, alpha * cov);
        }
    }
}

static void rr_fill(sr_canvas *c, float x, float y, float w, float h, float r, uint32_t rgb, float alpha)
{
    rr_shape(c, x, y, w, h, r, -1.0f, rgb, alpha);
}

static void rr_stroke(sr_canvas *c, float x, float y, float w, float h, float r, float line,
                      uint32_t rgb, float alpha)
{
    rr_shape(c, x, y, w, h, r, fmaxf(0.5f, line * 0.5f), rgb, alpha);
}

/* ---------- art ---------- */

static bool load_one(Image *img, const char *root, const char *name, char *err,
                     size_t err_len, int *missing)
{
    char path[1024];
    kilix_asset_image raw = { 0 };
    kilix_asset_limits limits;
    kilix_asset_limits_init(&limits);
    snprintf(path, sizeof path, "%s/gfx/%s", root, name);
    kilix_asset_status st = kilix_asset_image_load_png(&raw, path, &limits);
    if (st != KILIX_ASSET_OK) {
        if (*missing == 0 && err)
            snprintf(err, err_len, "%s: %s", path, kilix_asset_status_string(st));
        (*missing)++;
        return false;
    }
    img->w = (int)raw.width;
    img->h = (int)raw.height;
    img->px = malloc((size_t)img->w * (size_t)img->h * sizeof *img->px);
    if (!img->px) {
        kilix_asset_image_clear(&raw);
        (*missing)++;
        return false;
    }
    for (int y = 0; y < img->h; y++) {
        const uint8_t *row = raw.pixels + (size_t)y * raw.stride;
        for (int x = 0; x < img->w; x++) {
            const uint8_t *p = row + x * 4;
            img->px[y * img->w + x] = (uint32_t)p[3] << 24 | (uint32_t)p[0] << 16 |
                                      (uint32_t)p[1] << 8 | p[2];
        }
    }
    kilix_asset_image_clear(&raw);
    return true;
}

bool art_load(Art *art, const char *root, char *err, size_t err_len)
{
    static const char *const portraits[OPP_COUNT] = {
        "portrait_sprout.png", "portrait_wren.png", "portrait_fennel.png",
        "portrait_basalt.png", "portrait_vesper.png"
    };
    memset(art, 0, sizeof *art);
    if (err && err_len) err[0] = 0;
    int missing = 0, loaded = 0;
    loaded += load_one(&art->bg_title, root, "bg_title.png", err, err_len, &missing);
    loaded += load_one(&art->bg_play, root, "bg_play.png", err, err_len, &missing);
    loaded += load_one(&art->stone, root, "board_stone.png", err, err_len, &missing);
    loaded += load_one(&art->lantern, root, "lantern.png", err, err_len, &missing);
    for (int i = 0; i < OPP_COUNT; i++)
        loaded += load_one(&art->portrait[i], root, portraits[i], err, err_len, &missing);
    art->loaded = loaded;
    art->missing = missing;
    return missing == 0;
}

void art_free(Art *art)
{
    free(art->bg_title.px);
    free(art->bg_play.px);
    free(art->stone.px);
    free(art->lantern.px);
    for (int i = 0; i < OPP_COUNT; i++) free(art->portrait[i].px);
    memset(art, 0, sizeof *art);
}

static uint32_t img_sample(const Image *img, float u, float v)
{
    /* bilinear, u/v in source pixels, clamped */
    u = clampf_(u - 0.5f, 0, (float)img->w - 1.001f);
    v = clampf_(v - 0.5f, 0, (float)img->h - 1.001f);
    int x = (int)u, y = (int)v;
    float tx = u - (float)x, ty = v - (float)y;
    int x1 = x + 1 < img->w ? x + 1 : x, y1 = y + 1 < img->h ? y + 1 : y;
    uint32_t p[4] = { img->px[y * img->w + x], img->px[y * img->w + x1],
                      img->px[y1 * img->w + x], img->px[y1 * img->w + x1] };
    float w[4] = { (1 - tx) * (1 - ty), tx * (1 - ty), (1 - tx) * ty, tx * ty };
    float ch[4] = { 0, 0, 0, 0 };
    for (int i = 0; i < 4; i++)
        for (int k = 0; k < 4; k++)
            ch[k] += (float)((p[i] >> (k * 8)) & 0xffu) * w[i];
    return (uint32_t)(ch[3] + 0.5f) << 24 | (uint32_t)(ch[2] + 0.5f) << 16 |
           (uint32_t)(ch[1] + 0.5f) << 8 | (uint32_t)(ch[0] + 0.5f);
}

/* Draw an image scaled into (x, y, w, h), respecting its alpha. */
static void blit_image(sr_canvas *c, const Image *img, float x, float y, float w, float h,
                       float alpha)
{
    if (!img->px || w < 1 || h < 1 || alpha <= 0) return;
    int x0 = (int)fmaxf(x, (float)c->clip_x0), y0 = (int)fmaxf(y, (float)c->clip_y0);
    int x1 = (int)fminf(x + w, (float)c->clip_x1), y1 = (int)fminf(y + h, (float)c->clip_y1);
    float sx = (float)img->w / w, sy = (float)img->h / h;
    for (int py = y0; py < y1; py++)
        for (int px = x0; px < x1; px++) {
            uint32_t s = img_sample(img, ((float)px + 0.5f - x) * sx, ((float)py + 0.5f - y) * sy);
            float a = (float)(s >> 24) / 255.0f * alpha;
            if (a > 0.004f) sr_blend(c, px, py, s & 0xffffffu, a);
        }
}

/* The image's shape, filled with one colour shaded by its brightness. */
static void blit_image_tint(sr_canvas *c, const Image *img, float x, float y, float w, float h,
                            uint32_t rgb, float alpha)
{
    if (!img->px || w < 1 || h < 1 || alpha <= 0) return;
    int x0 = (int)fmaxf(x, (float)c->clip_x0), y0 = (int)fmaxf(y, (float)c->clip_y0);
    int x1 = (int)fminf(x + w, (float)c->clip_x1), y1 = (int)fminf(y + h, (float)c->clip_y1);
    float sx = (float)img->w / w, sy = (float)img->h / h;
    for (int py = y0; py < y1; py++)
        for (int px = x0; px < x1; px++) {
            uint32_t s = img_sample(img, ((float)px + 0.5f - x) * sx, ((float)py + 0.5f - y) * sy);
            float a = (float)(s >> 24) / 255.0f * alpha;
            if (a <= 0.004f) continue;
            float lum = (0.3f * (float)(s >> 16 & 0xffu) + 0.59f * (float)(s >> 8 & 0xffu) +
                         0.11f * (float)(s & 0xffu)) / 255.0f;
            sr_blend(c, px, py, sr_scale_rgb(rgb, 0.5f + lum * 0.7f), a);
        }
}

/* An image cropped to a circle (anti-aliased edge). */
static void blit_circle(sr_canvas *c, const Image *img, float cx, float cy, float r, float alpha)
{
    if (!img->px || r < 2) return;
    int x0 = (int)fmaxf(cx - r, (float)c->clip_x0), y0 = (int)fmaxf(cy - r, (float)c->clip_y0);
    int x1 = (int)fminf(cx + r + 1, (float)c->clip_x1), y1 = (int)fminf(cy + r + 1, (float)c->clip_y1);
    /* the art keeps its subject inside the central 230/256 circle */
    float src_r = (float)img->w * 0.45f;
    float k = src_r / r;
    for (int py = y0; py < y1; py++)
        for (int px = x0; px < x1; px++) {
            float dx = (float)px + 0.5f - cx, dy = (float)py + 0.5f - cy;
            float d = sqrtf(dx * dx + dy * dy);
            float edge = clampf_(r - d, 0, 1);
            if (edge <= 0) continue;
            uint32_t s = img_sample(img, (float)img->w * 0.5f + dx * k, (float)img->h * 0.5f + dy * k);
            sr_blend(c, px, py, s & 0xffffffu, edge * alpha);
        }
}

/* ---------- cached layers ---------- */

typedef struct {
    sr_canvas canvas;
    const void *key;
    int w, h, variant;
    float bx, by, bw, bh;
    bool valid;
} Layer;

static Layer bg_cache[2];
static Layer slab_cache;

static uint32_t vignette(uint32_t rgb, float x, float y, float w, float h, float strength)
{
    float dx = (x / w - 0.5f) * 2.0f, dy = (y / h - 0.5f) * 2.0f;
    float d = clampf_((dx * dx * 0.55f + dy * dy * 0.75f), 0, 1.4f);
    return sr_scale_rgb(rgb, 1.0f - strength * d * d * 0.6f);
}

static const sr_canvas *background(const Art *art, int which, int w, int h)
{
    Layer *L = &bg_cache[which];
    const Image *img = which == 0 ? &art->bg_title : &art->bg_play;
    if (L->valid && L->w == w && L->h == h && L->key == img->px) return &L->canvas;
    if (L->valid) sr_canvas_free(&L->canvas);
    L->valid = false;
    if (!sr_canvas_init(&L->canvas, w, h)) return NULL;
    L->valid = true;
    L->w = w;
    L->h = h;
    L->key = img->px;
    float fw = (float)w, fh = (float)h;
    if (img->px) {
        /* cover: scale to fill, crop the overflow evenly */
        float k = fmaxf(fw / (float)img->w, fh / (float)img->h);
        float ox = ((float)img->w * k - fw) / 2, oy = ((float)img->h * k - fh) / 2;
        for (int y = 0; y < h; y++)
            for (int x = 0; x < w; x++) {
                uint32_t s = img_sample(img, ((float)x + 0.5f + ox) / k, ((float)y + 0.5f + oy) / k);
                L->canvas.px[y * w + x] = 0xff000000u |
                    vignette(s & 0xffffffu, (float)x, (float)y, fw, fh, which ? 0.9f : 0.6f);
            }
    } else {
        /* no art: a quiet gradient night */
        for (int y = 0; y < h; y++)
            for (int x = 0; x < w; x++) {
                float t = (float)y / fh;
                uint32_t col = sr_mix(0x18224au, 0x070a16u, t);
                L->canvas.px[y * w + x] = 0xff000000u | vignette(col, (float)x, (float)y, fw, fh, 0.8f);
            }
    }
    return &L->canvas;
}

static void slab_rect(const Layout *l, const Pos *p, float *x, float *y, float *w, float *h)
{
    float pad = 18.0f * l->scale;
    if (p->variant == VAR_GRAVITY) pad = 14.0f * l->scale;
    *x = l->board.x - pad;
    *y = l->board.y - pad;
    *w = l->board.w + 2 * pad;
    *h = l->board.h + 2 * pad;
}

static void draw_grid_lines(sr_canvas *c, const Layout *l, const Pos *p)
{
    float s = l->scale;
    Rect b = l->board;
    if (p->variant == VAR_GRAVITY) {
        /* sockets: dark round wells for every cell */
        for (int cell = 0; cell < p->w * p->h; cell++) {
            Rect r = cell_rect(l, p, cell);
            float cx = r.x + r.w / 2, cy = r.y + r.h / 2, rad = fminf(r.w, r.h) * 0.40f;
            sr_fill_circle(c, cx, cy + 1.5f * s, rad, 0x000000u, 0.35f);
            sr_fill_circle(c, cx, cy, rad, 0x060914u, 0.55f);
            sr_ring(c, cx, cy, rad, 1.2f * s, C_GRID, 0.18f);
        }
        return;
    }
    if (p->variant == VAR_ULTIMATE) {
        for (int bd = 0; bd < 9; bd++) {
            Rect r0 = cell_rect(l, p, ult_cell(bd, 0)), r8 = cell_rect(l, p, ult_cell(bd, 8));
            float x0 = r0.x, y0 = r0.y, x1 = r8.x + r8.w, y1 = r8.y + r8.h;
            float cs = r0.w;
            rr_fill(c, x0 - 3 * s, y0 - 3 * s, x1 - x0 + 6 * s, y1 - y0 + 6 * s,
                               8 * s, 0x000000u, 0.16f);
            for (int i = 1; i < 3; i++) {
                float gx = x0 + cs * (float)i, gy = y0 + cs * (float)i;
                sr_line(c, gx, y0 + cs * 0.12f, gx, y1 - cs * 0.12f, 2.2f * s, C_GRID, 0.30f, 0, 0);
                sr_line(c, x0 + cs * 0.12f, gy, x1 - cs * 0.12f, gy, 2.2f * s, C_GRID, 0.30f, 0, 0);
            }
        }
        return;
    }
    float cw = b.w / (float)p->w, ch = b.h / (float)p->h;
    float lw = p->w >= 9 ? 1.6f * s : 3.2f * s;
    float inset = p->w >= 9 ? 0.0f : 0.06f;
    for (int i = 1; i < p->w; i++) {
        float gx = b.x + cw * (float)i;
        sr_line(c, gx, b.y + b.h * inset, gx, b.y + b.h * (1 - inset), lw * 2.6f, C_GRID, 0.05f, 0, 0);
        sr_line(c, gx, b.y + b.h * inset, gx, b.y + b.h * (1 - inset), lw, C_GRID, 0.34f, 0, 0);
    }
    for (int i = 1; i < p->h; i++) {
        float gy = b.y + ch * (float)i;
        sr_line(c, b.x + b.w * inset, gy, b.x + b.w * (1 - inset), gy, lw * 2.6f, C_GRID, 0.05f, 0, 0);
        sr_line(c, b.x + b.w * inset, gy, b.x + b.w * (1 - inset), gy, lw, C_GRID, 0.34f, 0, 0);
    }
    if (p->variant == VAR_FIVE) {
        /* outer frame and the five star points of a 9x9 board */
        sr_stroke_rect(c, b.x, b.y, b.w, b.h, lw, C_GRID, 0.30f);
        static const int stars[5][2] = { { 2, 2 }, { 6, 2 }, { 4, 4 }, { 2, 6 }, { 6, 6 } };
        for (int i = 0; i < 5; i++)
            sr_fill_circle(c, b.x + cw * ((float)stars[i][0] + 0.5f), b.y + ch * ((float)stars[i][1] + 0.5f),
                           2.4f * s, C_GRID, 0.35f);
    }
}

/* The stone slab with its grid, rebuilt only when the board moves. */
static const sr_canvas *slab(const Art *art, const Layout *l, const Pos *p, float *ox, float *oy)
{
    float x, y, w, h;
    slab_rect(l, p, &x, &y, &w, &h);
    *ox = floorf(x);
    *oy = floorf(y);
    Layer *L = &slab_cache;
    if (L->valid && L->bx == x && L->by == y && L->bw == w && L->bh == h &&
        L->variant == p->variant && L->key == art->stone.px) {
        float margin = ceilf(28.0f * l->scale);
        *ox -= margin;
        *oy -= margin;
        return &L->canvas;
    }
    if (L->valid) sr_canvas_free(&L->canvas);
    L->valid = false;
    float s = l->scale, rad = 22.0f * s;
    float margin = ceilf(28.0f * s);
    int iw = (int)ceilf(w + 2 * margin) + 2, ih = (int)ceilf(h + 2 * margin) + 2;
    *ox -= margin;
    *oy -= margin;
    if (!sr_canvas_init(&L->canvas, iw, ih)) return NULL;
    L->valid = true;
    L->bx = x; L->by = y; L->bw = w; L->bh = h;
    L->variant = p->variant;
    L->key = art->stone.px;
    sr_canvas *c = &L->canvas;
    for (int i = 0; i < iw * ih; i++) c->px[i] = 0;   /* transparent */
    /* stone surface with a soft top light */
    sr_canvas tmp;
    if (!sr_canvas_init(&tmp, iw, ih)) return c;
    for (int py = 0; py < ih; py++)
        for (int px = 0; px < iw; px++) {
            uint32_t base;
            if (art->stone.px) {
                /* mirrored repeat: no seams even if the tile is not perfect */
                int sw2 = art->stone.w * 2, sh2 = art->stone.h * 2;
                int tx = (int)((float)px * 0.9f) % sw2, ty = (int)((float)py * 0.9f) % sh2;
                if (tx >= art->stone.w) tx = sw2 - 1 - tx;
                if (ty >= art->stone.h) ty = sh2 - 1 - ty;
                base = art->stone.px[ty * art->stone.w + tx] & 0xffffffu;
                base = sr_mix(base, 0x1b2440u, 0.25f);
            } else {
                base = sr_mix(0x26304fu, 0x161d33u, (float)py / (float)ih);
            }
            float light = 1.08f - 0.30f * (float)py / (float)ih;
            tmp.px[py * iw + px] = 0xff000000u | sr_scale_rgb(base, light);
        }
    /* mask by a rounded rectangle, with an anti-aliased edge, over a soft
       shadow that falls a little below it */
    float shadow_soft = 14.0f * s, drop = 9.0f * s;
    for (int py = 0; py < ih; py++)
        for (int px = 0; px < iw; px++) {
            float fx = (float)px + 0.5f - margin, fy = (float)py + 0.5f - margin;
            float d = rr_sd(fx, fy, w / 2, h / 2, w / 2, h / 2, rad);
            float a = clampf_(0.5f - d, 0, 1);
            float sd = rr_sd(fx, fy - drop, w / 2, h / 2, w / 2 + 2 * s, h / 2, rad);
            float sa = 0.55f * clampf_(1.0f - sd / shadow_soft, 0, 1);
            sa *= sa;
            float oa = a + sa * (1 - a);
            if (oa <= 0.002f) continue;
            uint32_t col = tmp.px[py * iw + px] & 0xffffffu;
            if (d > -3.0f * s)
                col = sr_mix(col, sr_mix(0x8e9cc8u, 0x05070du, clampf_(fy / h * 1.6f - 0.3f, 0, 1)), 0.35f);
            col = sr_scale_rgb(col, a / oa);   /* the shadow is black */
            c->px[py * iw + px] = (uint32_t)(oa * 255.0f) << 24 | col;
        }
    sr_canvas_free(&tmp);
    /* grid, drawn in slab coordinates */
    Layout shifted = *l;
    shifted.board.x -= *ox;
    shifted.board.y -= *oy;
    sr_canvas paint;
    if (sr_canvas_init(&paint, iw, ih)) {
        memcpy(paint.px, c->px, (size_t)iw * (size_t)ih * 4);
        draw_grid_lines(&paint, &shifted, p);
        /* keep the slab's alpha; take the painted colour */
        for (int i = 0; i < iw * ih; i++)
            c->px[i] = (c->px[i] & 0xff000000u) | (paint.px[i] & 0xffffffu);
        sr_canvas_free(&paint);
    }
    return c;
}

static void blit_layer(sr_canvas *dst, const sr_canvas *src, float x, float y, float alpha)
{
    int ox = (int)floorf(x), oy = (int)floorf(y);
    for (int py = 0; py < src->h; py++) {
        int dy = oy + py;
        if (dy < dst->clip_y0 || dy >= dst->clip_y1) continue;
        for (int px = 0; px < src->w; px++) {
            int dx = ox + px;
            if (dx < dst->clip_x0 || dx >= dst->clip_x1) continue;
            uint32_t s = src->px[py * src->w + px];
            uint32_t a8 = s >> 24;
            if (!a8) continue;
            if (a8 == 255 && alpha >= 1.0f) dst->px[dy * dst->w + dx] = s | 0xff000000u;
            else sr_blend(dst, dx, dy, s & 0xffffffu, (float)a8 / 255.0f * alpha);
        }
    }
}

/* ---------- marks ---------- */

static void glow_polyline(sr_canvas *c, const float *xs, const float *ys, size_t n,
                          float width, int mark, float alpha)
{
    if (n < 2) return;
    uint32_t col = mark_col(mark), core = mark_core(mark);
    sr_polyline(c, xs, ys, n, width * 3.2f, col, 0.07f * alpha, 0, 0, 0, SR_CAP_ROUND);
    sr_polyline(c, xs, ys, n, width * 1.9f, col, 0.16f * alpha, 0, 0, 0, SR_CAP_ROUND);
    sr_polyline(c, xs, ys, n, width, col, 0.95f * alpha, 0, 0, 0, SR_CAP_ROUND);
    sr_polyline(c, xs, ys, n, width * 0.38f, core, 0.85f * alpha, 0, 0, 0, SR_CAP_ROUND);
}

/* progress 0..1 draws the mark stroke by stroke; size is the cell size. */
static void draw_mark_live(sr_canvas *c, int mark, float cx, float cy, float size,
                           float progress, float alpha)
{
    float width = fmaxf(2.0f, size * 0.105f);
    float pop = 0.86f + 0.14f * ease_back(clampf_(progress * 1.25f, 0, 1));
    float r = size * 0.30f * pop;
    if (mark == P_X) {
        float t1 = ease_out(clampf_(progress / 0.5f, 0, 1));
        float t2 = ease_out(clampf_((progress - 0.5f) / 0.5f, 0, 1));
        /* a slight brush tilt keeps the X from looking mechanical */
        float xs[2], ys[2];
        if (t1 > 0) {
            xs[0] = cx - r; ys[0] = cy - r * 1.02f;
            xs[1] = cx - r + 2 * r * t1; ys[1] = cy - r * 1.02f + 2.04f * r * t1;
            glow_polyline(c, xs, ys, 2, width, mark, alpha);
        }
        if (t2 > 0) {
            xs[0] = cx + r * 1.02f; ys[0] = cy - r;
            xs[1] = cx + r * 1.02f - 2.04f * r * t2; ys[1] = cy - r + 2 * r * t2;
            glow_polyline(c, xs, ys, 2, width, mark, alpha);
        }
    } else {
        float t = ease_out(progress);
        if (t <= 0) return;
        int seg = (int)(48 * t) + 2;
        float xs[52], ys[52];
        float start = -1.5708f - 0.4f, sweep = 6.2832f * t;
        for (int i = 0; i < seg; i++) {
            float a = start + sweep * (float)i / (float)(seg - 1);
            xs[i] = cx + cosf(a) * r * 1.03f;
            ys[i] = cy + sinf(a) * r;
        }
        glow_polyline(c, xs, ys, (size_t)seg, width, mark, alpha);
    }
}

/* Marks are drawn onto black in a scratch sprite and added to the frame,
 * which suits glowing light; finished marks are cached per size. */
typedef struct {
    sr_canvas img;
    int mark, size;
    bool valid;
} Sprite;

#define SPRITES 24
static Sprite sprites[SPRITES];
static sr_canvas scratch;

static void blit_add(sr_canvas *dst, const sr_canvas *src, int x, int y, float alpha)
{
    int a = (int)(alpha * 256.0f);
    if (a <= 0) return;
    if (a > 256) a = 256;
    for (int sy = 0; sy < src->h; sy++) {
        int dy = y + sy;
        if (dy < dst->clip_y0 || dy >= dst->clip_y1) continue;
        const uint32_t *s = src->px + sy * src->w;
        uint32_t *d = dst->px + dy * dst->w;
        for (int sx = 0; sx < src->w; sx++) {
            uint32_t v = s[sx] & 0xffffffu;
            if (!v) continue;
            int dx = x + sx;
            if (dx < dst->clip_x0 || dx >= dst->clip_x1) continue;
            uint32_t o = d[dx];
            int r = (int)(o >> 16 & 0xffu) + (((int)(v >> 16 & 0xffu) * a) >> 8);
            int g = (int)(o >> 8 & 0xffu) + (((int)(v >> 8 & 0xffu) * a) >> 8);
            int b = (int)(o & 0xffu) + (((int)(v & 0xffu) * a) >> 8);
            d[dx] = (o & 0xff000000u) | (uint32_t)(r > 255 ? 255 : r) << 16 |
                    (uint32_t)(g > 255 ? 255 : g) << 8 | (uint32_t)(b > 255 ? 255 : b);
        }
    }
}

static void draw_mark(sr_canvas *c, int mark, float cx, float cy, float size,
                      float progress, float alpha)
{
    if (size < 4 || alpha <= 0.003f) return;
    int isz = (int)lroundf(size);
    int dim = (int)ceilf((float)isz * 1.25f) + 4;
    float half = (float)dim / 2.0f;
    const sr_canvas *img = NULL;
    if (progress >= 1.0f) {
        unsigned slot = ((unsigned)isz * 31u + (unsigned)mark) % SPRITES;
        Sprite *sp = &sprites[slot];
        if (!sp->valid || sp->mark != mark || sp->size != isz) {
            if (sp->valid) sr_canvas_free(&sp->img);
            sp->valid = sr_canvas_init(&sp->img, dim, dim);
            if (!sp->valid) return;
            sp->mark = mark;
            sp->size = isz;
            sr_clear(&sp->img, 0);
            draw_mark_live(&sp->img, mark, half, half, (float)isz, 1.0f, 1.0f);
        }
        img = &sp->img;
    } else {
        if (scratch.w != dim || scratch.h != dim) {
            sr_canvas_free(&scratch);
            if (!sr_canvas_init(&scratch, dim, dim)) return;
        }
        sr_clear(&scratch, 0);
        draw_mark_live(&scratch, mark, half, half, (float)isz, progress, 1.0f);
        img = &scratch;
    }
    blit_add(c, img, (int)lroundf(cx - half), (int)lroundf(cy - half), alpha);
}

#define MARK_TIME 0.34f

static float cell_progress(float anim)
{
    return clampf_(anim / MARK_TIME, 0, 1);
}

/* ---------- the board ---------- */

typedef struct {
    float dx, dy;   /* shake offset */
} View;

static void draw_slab(sr_canvas *c, const Art *art, const Layout *lay, const Pos *p)
{
    float ox, oy;
    const sr_canvas *sl = slab(art, lay, p, &ox, &oy);
    if (sl) blit_layer(c, sl, ox, oy, 1.0f);
}

static void draw_board(sr_canvas *c, const App *a, const Art *art, const Pos *p,
                       Layout lay, bool interactive, const float *anims, float dim)
{
    float s = lay.scale;
    float sx, sy, sw, sh;
    slab_rect(&lay, p, &sx, &sy, &sw, &sh);
    if (!interactive) draw_slab(c, art, &lay, p);   /* the game's slab is in its base layer */

    int last = pos_last(p);
    int mover = p->to_move;
    bool human_turn = interactive && !a->round_over && a->overlay == OV_NONE &&
                      slot_human(a, mover_slot(a));

    /* ultimate: where the next move may go */
    if (p->variant == VAR_ULTIMATE) {
        float pulse = 0.55f + 0.45f * sinf((float)a->time * 3.2f);
        for (int bd = 0; bd < 9; bd++) {
            Rect r0 = cell_rect(&lay, p, ult_cell(bd, 0)), r8 = cell_rect(&lay, p, ult_cell(bd, 8));
            float x0 = r0.x - 4 * s, y0 = r0.y - 4 * s;
            float w = r8.x + r8.w - r0.x + 8 * s, h = r8.y + r8.h - r0.y + 8 * s;
            bool picked = interactive && a->digit_board >= 0;
            if (pos_board_active(p, bd) && !p->result && (!picked || bd == a->digit_board)) {
                if (picked) rr_fill(c, x0, y0, w, h, 10 * s, mark_col(mover), 0.10f);
                rr_fill(c, x0, y0, w, h, 10 * s, mark_col(mover), 0.06f + 0.05f * pulse);
                rr_stroke(c, x0, y0, w, h, 10 * s, 2.0f * s, mark_col(mover), 0.35f + 0.35f * pulse);
            }
        }
    }

    /* squares and five: column and row numbers in the slab's margin, for
       entering a cell as two digits (column, then row from the top) */
    if (interactive && (p->variant == VAR_SQUARES || p->variant == VAR_FIVE)) {
        float px = fmaxf(9.0f, 13.0f * s);
        bool picking = human_turn && a->digit_board >= 0;
        char num[2] = { 0, 0 };
        for (int i = 0; i < p->w; i++) {
            Rect r = cell_rect(&lay, p, i);
            bool hot = picking && i == a->digit_board;
            if (hot)
                rr_fill(c, r.x + r.w * 0.08f, lay.board.y, r.w * 0.84f, lay.board.h,
                        r.w * 0.3f, mark_col(mover), 0.07f);
            num[0] = (char)('1' + i);
            text_draw_shadow(c, r.x + r.w / 2, sy + (lay.board.y - sy - px) / 2, num, px,
                             hot ? C_GOLD_HI : C_DIM, hot ? 1.0f : 0.85f, ALIGN_CENTER);
        }
        for (int j = 0; j < p->h; j++) {
            Rect r = cell_rect(&lay, p, j * p->w);
            num[0] = (char)('1' + j);
            text_draw_shadow(c, sx + (lay.board.x - sx) / 2, r.y + (r.h - px) / 2, num, px,
                             picking ? C_GOLD : C_DIM, picking ? 0.95f : 0.85f, ALIGN_CENTER);
        }
    }

    /* hover / cursor */
    if (human_turn) {
        int target = -1;
        if (p->variant == VAR_GRAVITY) {
            int col = a->cursor;
            Rect r = cell_rect(&lay, p, col);
            rr_fill(c, r.x + r.w * 0.08f, lay.board.y, r.w * 0.84f, lay.board.h,
                               r.w * 0.3f, mark_col(mover), 0.07f);
            target = pos_drop_cell(p, col);
        } else {
            target = a->mouse_active ? a->hover : a->cursor;
        }
        if (target >= 0) {
            Rect r = cell_rect(&lay, p, target);
            float pulse = 0.5f + 0.5f * sinf((float)a->time * 5.0f);
            bool legal = pos_legal(p, target);
            if (p->variant != VAR_GRAVITY)
                rr_fill(c, r.x + r.w * 0.07f, r.y + r.h * 0.07f, r.w * 0.86f, r.h * 0.86f,
                                   r.w * 0.16f, legal ? mark_col(mover) : 0x803040u, 0.10f + 0.05f * pulse);
            if (!a->mouse_active && p->variant != VAR_GRAVITY)
                rr_stroke(c, r.x + r.w * 0.07f, r.y + r.h * 0.07f, r.w * 0.86f, r.h * 0.86f,
                                     r.w * 0.16f, fmaxf(1.5f, 2.0f * s), mark_col(mover), 0.45f + 0.3f * pulse);
            if (legal && a->set.hints)
                draw_mark(c, mover, r.x + r.w / 2, r.y + r.h / 2, fminf(r.w, r.h), 1.0f, 0.22f);
        }
    }
    if (interactive && a->hint >= 0 && pos_legal(p, a->hint)) {
        Rect r = cell_rect(&lay, p, a->hint);
        float pulse = 0.5f + 0.5f * sinf((float)a->hint_t * 6.0f);
        sr_ring(c, r.x + r.w / 2, r.y + r.h / 2, fminf(r.w, r.h) * (0.38f + 0.04f * pulse),
                fmaxf(2.0f, 3.0f * s), C_GOLD, 0.5f + 0.4f * pulse);
        draw_mark(c, mover, r.x + r.w / 2, r.y + r.h / 2, fminf(r.w, r.h), 1.0f, 0.35f);
    }

    /* marks */
    WinLine win = { 0 };
    bool won = p->result == RES_X || p->result == RES_O;
    if (won) pos_win_line(p, &win);
    for (int cell = 0; cell < p->w * p->h; cell++) {
        int m = p->cell[cell];
        if (!m) continue;
        Rect r = cell_rect(&lay, p, cell);
        float size = fminf(r.w, r.h), cx = r.x + r.w / 2, cy = r.y + r.h / 2;
        float an = anims ? anims[cell] : 10.0f;
        float prog = cell_progress(an);
        float alpha = 1.0f;
        if (p->variant == VAR_GRAVITY) {
            /* falls in from above the board, with a little bounce */
            int row = cell / p->w;
            float fall = 0.22f + 0.035f * (float)row;
            float t = clampf_(an / fall, 0, 1);
            float top = lay.board.y - r.h * 0.8f;
            cy = top + (cy - top) * ease_bounce(t);
            prog = 1.0f;
            if (an < fall) alpha = 0.6f + 0.4f * t;
        }
        if (p->variant == VAR_ULTIMATE) {
            int bd = ult_board_of(cell);
            if (p->sub[bd] != RES_NONE) alpha *= 0.42f;
        }
        if (won && p->variant != VAR_ULTIMATE) {
            bool in_line = false;
            for (int i = 0; i < win.n; i++) in_line |= win.cells[i] == cell;
            if (!in_line) alpha *= 1.0f - 0.45f * clampf_((float)a->over_t * 2.0f, 0, 1);
        }
        if (cell == last && !p->result && interactive) {
            float glow = 0.5f + 0.5f * sinf((float)a->time * 2.4f);
            sr_fill_circle(c, cx, cy, size * 0.42f, mark_col(m), 0.04f + 0.03f * glow);
        }
        draw_mark(c, m, cx, cy, size, prog, alpha * dim);
    }

    /* ultimate: captured boards carry one big mark */
    if (p->variant == VAR_ULTIMATE)
        for (int bd = 0; bd < 9; bd++) {
            Rect r0 = cell_rect(&lay, p, ult_cell(bd, 0)), r8 = cell_rect(&lay, p, ult_cell(bd, 8));
            float cx = (r0.x + r8.x + r8.w) / 2, cy = (r0.y + r8.y + r8.h) / 2;
            float size = r8.x + r8.w - r0.x;
            float an = interactive ? a->sub_anim[bd] : 10.0f;
            if (p->sub[bd] == RES_X || p->sub[bd] == RES_O) {
                float t = clampf_(an / 0.5f, 0, 1);
                rr_fill(c, r0.x - 2 * s, r0.y - 2 * s, size + 4 * s, size + 4 * s, 10 * s,
                                   0x05070fu, 0.35f * t);
                draw_mark(c, p->sub[bd], cx, cy, size, t, dim);
            } else if (p->sub[bd] == RES_DRAW) {
                rr_fill(c, r0.x - 2 * s, r0.y - 2 * s, size + 4 * s, size + 4 * s, 10 * s,
                                   0x05070fu, 0.45f);
            }
        }

    /* the winning line sweeps across */
    if (won && win.n > 0 && interactive) {
        float t = ease_out(clampf_((float)a->over_t * anim_speed(a) / 0.55f, 0, 1));
        uint32_t col = mark_col(p->result);
        float pts[WIN_MAX][2];
        for (int i = 0; i < win.n; i++) {
            Rect r;
            if (p->variant == VAR_ULTIMATE) {
                Rect r0 = cell_rect(&lay, p, ult_cell(win.cells[i], 0));
                Rect r8 = cell_rect(&lay, p, ult_cell(win.cells[i], 8));
                r.x = r0.x; r.y = r0.y; r.w = r8.x + r8.w - r0.x; r.h = r8.y + r8.h - r0.y;
            } else {
                r = cell_rect(&lay, p, win.cells[i]);
            }
            pts[i][0] = r.x + r.w / 2;
            pts[i][1] = r.y + r.h / 2;
        }
        bool square = p->variant == VAR_SQUARES && win.n == 4 &&
                      (win.cells[1] - win.cells[0] == 1) && (win.cells[2] - win.cells[0] == p->w);
        float width = fmaxf(4.0f, cell_rect(&lay, p, 0).w * 0.09f);
        if (square) {
            Rect r0 = cell_rect(&lay, p, win.cells[0]), r3 = cell_rect(&lay, p, win.cells[3]);
            float pulse = 0.5f + 0.5f * sinf((float)a->time * 4.0f);
            rr_stroke(c, r0.x + 4 * s, r0.y + 4 * s, r3.x + r3.w - r0.x - 8 * s,
                                 r3.y + r3.h - r0.y - 8 * s, 18 * s, width * t, col, 0.5f + 0.3f * pulse);
        } else {
            float x0 = pts[0][0], y0 = pts[0][1];
            float x1 = pts[win.n - 1][0], y1 = pts[win.n - 1][1];
            /* extend a little past the end cells */
            float dx = x1 - x0, dy = y1 - y0, len = sqrtf(dx * dx + dy * dy);
            if (len > 1) {
                float ext = cell_rect(&lay, p, win.cells[0]).w * (p->variant == VAR_ULTIMATE ? 1.2f : 0.38f);
                x0 -= dx / len * ext; y0 -= dy / len * ext;
                x1 += dx / len * ext; y1 += dy / len * ext;
            }
            float xs[2] = { x0, x0 + (x1 - x0) * t }, ys[2] = { y0, y0 + (y1 - y0) * t };
            sr_polyline(c, xs, ys, 2, width * 4.0f, col, 0.10f, 0, 0, 0, SR_CAP_ROUND);
            sr_polyline(c, xs, ys, 2, width * 2.0f, col, 0.25f, 0, 0, 0, SR_CAP_ROUND);
            sr_polyline(c, xs, ys, 2, width, C_GOLD_HI, 0.9f, 0, 0, 0, SR_CAP_ROUND);
        }
    }
    if (interactive && a->flash > 0)
        rr_fill(c, sx, sy, sw, sh, 22 * s, 0xffffffu, a->flash * 0.18f);
}

/* ---------- light ---------- */

/* An additive radial glow: light adds to what is beneath it. */
static void glow_dot(sr_canvas *c, float cx, float cy, float r, uint32_t rgb, float intensity)
{
    if (r < 0.5f || intensity <= 0.003f) return;
    int x0 = (int)fmaxf((float)c->clip_x0, floorf(cx - r)), x1 = (int)fminf((float)c->clip_x1, ceilf(cx + r));
    int y0 = (int)fmaxf((float)c->clip_y0, floorf(cy - r)), y1 = (int)fminf((float)c->clip_y1, ceilf(cy + r));
    float inv = 1.0f / r;
    int cr = (int)(rgb >> 16 & 0xffu), cg = (int)(rgb >> 8 & 0xffu), cb = (int)(rgb & 0xffu);
    for (int y = y0; y < y1; y++) {
        float dy = ((float)y + 0.5f - cy) * inv;
        uint32_t *row = c->px + y * c->w;
        for (int x = x0; x < x1; x++) {
            float dx = ((float)x + 0.5f - cx) * inv;
            float d2 = dx * dx + dy * dy;
            if (d2 >= 1.0f) continue;
            float f = (1.0f - d2);
            int k = (int)(f * f * intensity * 256.0f);
            uint32_t o = row[x];
            int rr = (int)(o >> 16 & 0xffu) + ((cr * k) >> 8);
            int gg = (int)(o >> 8 & 0xffu) + ((cg * k) >> 8);
            int bb = (int)(o & 0xffu) + ((cb * k) >> 8);
            row[x] = (o & 0xff000000u) | (uint32_t)(rr > 255 ? 255 : rr) << 16 |
                     (uint32_t)(gg > 255 ? 255 : gg) << 8 | (uint32_t)(bb > 255 ? 255 : bb);
        }
    }
}

/* ---------- particles and ambience ---------- */

static void draw_particles(sr_canvas *c, const App *a, Rect b)
{
    float s = a->lay.scale;
    for (int i = 0; i < a->part_count; i++) {
        const Particle *p = &a->parts[i];
        float t = p->life / p->max_life;
        float x = b.x + p->x * b.w, y = b.y + p->y * b.h;
        if (p->kind == 2) {
            float r = b.w * 0.05f * (0.6f + 2.2f * ease_out(t));
            sr_ring(c, x, y, r, 2.5f * s * (1 - t) + 0.5f, p->color, 0.55f * (1 - t));
            continue;
        }
        float fade = p->kind == 1 ? sinf(t * 3.14159f) : (1 - t) * (1 - t);
        float r = p->size * 2.6f * s * (p->kind == 1 ? 1.0f : (1.0f - 0.5f * t));
        glow_dot(c, x, y, r * 3.2f, p->color, 0.35f * fade);
        sr_fill_circle(c, x, y, r * 0.8f, p->color, 0.85f * fade);
        sr_fill_circle(c, x, y, r * 0.4f, 0xffffffu, 0.7f * fade);
    }
}

static void draw_fireflies(sr_canvas *c, const App *a, int count)
{
    if (a->set.particles == FX_OFF) return;
    if (a->set.particles == FX_LOW) count /= 2;
    float w = (float)c->w, h = (float)c->h, s = a->lay.scale, t = (float)a->time;
    for (int i = 0; i < count; i++) {
        float k = (float)i * 12.9898f;
        float bx = fmodf(fabsf(sinf(k) * 43758.5453f), 1.0f);
        float by = fmodf(fabsf(sinf(k * 1.7f) * 24634.6345f), 1.0f);
        float sp = 0.012f + 0.02f * fmodf(fabsf(sinf(k * 3.1f) * 9631.0f), 1.0f);
        float x = fmodf(bx + t * sp * 0.6f + 0.03f * sinf(t * 0.7f + k), 1.0f);
        float y = by + 0.025f * sinf(t * 0.9f + k * 2.0f);
        float tw = 0.5f + 0.5f * sinf(t * (1.3f + bx) + k);
        tw = tw * tw;
        float px = x * w, py = y * h;
        if (a->screen == SCR_GAME) {
            Rect b = a->lay.board;
            float m = 30 * s;
            Rect bb = { b.x - m, b.y - m, b.w + 2 * m, b.h + 2 * m };
            if (rect_has(bb, px, py) || rect_has(a->lay.panel[0], px, py) ||
                rect_has(a->lay.panel[1], px, py))
                continue;
        }
        uint32_t col = i % 3 ? 0xffd27au : 0xb8ffcbu;
        glow_dot(c, px, py, 9.0f * s, col, 0.22f * tw);
        sr_fill_circle(c, px, py, 1.6f * s, col, 0.8f * tw);
    }
}

/* ---------- UI pieces ---------- */

static void panel(sr_canvas *c, float x, float y, float w, float h, float s, float alpha)
{
    rr_fill(c, x + 3 * s, y + 5 * s, w, h, 16 * s, 0x000000u, 0.30f * alpha);
    rr_fill(c, x, y, w, h, 16 * s, C_PANEL, alpha > 1.0f ? 0.97f : 0.82f * alpha);
    if (alpha > 1.0f) alpha = 1.0f;
    rr_stroke(c, x, y, w, h, 16 * s, fmaxf(1.0f, 1.4f * s), C_EDGE, 0.75f * alpha);
    sr_line(c, x + 16 * s, y + 1.5f * s, x + w - 16 * s, y + 1.5f * s, 1.0f * s, 0x8ea0d8u, 0.22f * alpha, 0, 0);
}

static void draw_item(sr_canvas *c, const App *a, const UiItem *it, bool focus)
{
    float s = a->lay.scale;
    Rect r = it->r;
    float pulse = 0.5f + 0.5f * sinf((float)a->time * 4.0f);
    float txt = 19.0f * s;
    if (focus && !it->disabled) {
        rr_fill(c, r.x - 3 * s, r.y - 3 * s, r.w + 6 * s, r.h + 6 * s, 14 * s, C_GOLD, 0.06f + 0.04f * pulse);
        rr_fill(c, r.x, r.y, r.w, r.h, 12 * s, 0x2a3358u, 0.92f);
        rr_stroke(c, r.x, r.y, r.w, r.h, 12 * s, 2.0f * s, C_GOLD, 0.65f + 0.3f * pulse);
    } else {
        rr_fill(c, r.x, r.y, r.w, r.h, 12 * s, 0x141b36u, 0.80f);
        rr_stroke(c, r.x, r.y, r.w, r.h, 12 * s, 1.2f * s, C_EDGE, 0.6f);
    }
    uint32_t col = it->disabled ? C_FAINT : focus ? C_GOLD_HI : C_TEXT;
    float ty = r.y + (r.h - txt) / 2 + 1 * s;
    if (it->kind == UI_BUTTON) {
        text_draw_shadow(c, r.x + r.w / 2, ty, it->label, txt, col, 1.0f, ALIGN_CENTER);
        return;
    }
    text_draw_shadow(c, r.x + 18 * s, ty, it->label, txt, focus ? C_GOLD_HI : C_DIM, 1.0f, ALIGN_LEFT);
    if (it->kind == UI_CHOICE) {
        float right = r.x + r.w - 18 * s;
        float vx = r.x + r.w * 0.62f + (right - r.x - r.w * 0.62f) / 2;
        text_draw_shadow(c, vx, ty, it->value, txt, col, 1.0f, ALIGN_CENTER);
        float ay = r.y + r.h / 2;
        float aw = 6 * s;
        sr_fill_triangle(c, r.x + r.w * 0.62f - 6 * s, ay, r.x + r.w * 0.62f + aw - 6 * s, ay - aw,
                         r.x + r.w * 0.62f + aw - 6 * s, ay + aw, focus ? C_GOLD : C_FAINT, 0.9f);
        sr_fill_triangle(c, right + 4 * s, ay, right - aw + 4 * s, ay - aw, right - aw + 4 * s, ay + aw,
                         focus ? C_GOLD : C_FAINT, 0.9f);
    } else {
        int v = atoi(it->value);
        float x0 = r.x + r.w * 0.5f, tw = r.w * 0.42f, cy = r.y + r.h / 2;
        for (int i = 0; i < 10; i++) {
            float px = x0 + tw * ((float)i + 0.5f) / 10.0f;
            bool on = i < v;
            rr_fill(c, px - tw / 26, cy - 7 * s, tw / 13, 14 * s, 3 * s,
                               on ? (focus ? C_GOLD : 0xc8b070u) : 0x2c3558u, on ? 0.95f : 0.9f);
        }
        char buf[8];
        snprintf(buf, sizeof buf, "%d", v);
        text_draw_shadow(c, r.x + r.w - 14 * s, ty, buf, txt, col, 1.0f, ALIGN_RIGHT);
    }
}

static void draw_items(sr_canvas *c, const App *a)
{
    UiItem items[UI_MAX];
    int n = app_items(a, items);
    layout_items(a, items, n);
    for (int i = 0; i < n; i++) draw_item(c, a, &items[i], i == a->focus);
}

/* Wrap `text` to `width`, drawing lines from y; returns the y after it. */
static float paragraph(sr_canvas *c, float x, float y, float width, const char *text, float px,
                       uint32_t col, float alpha, float line_gap)
{
    char line[160];
    const char *p = text;
    while (*p) {
        int len = 0, last_space = -1;
        while (p[len] && p[len] != '\n') {
            if (p[len] == ' ') last_space = len;
            if (len >= 158) break;
            char tmp[160];
            memcpy(tmp, p, (size_t)len + 1);
            tmp[len + 1] = 0;
            if (text_width(tmp, px) > width && last_space > 0) {
                len = last_space;
                break;
            }
            len++;
        }
        memcpy(line, p, (size_t)len);
        line[len] = 0;
        text_draw_shadow(c, x, y, line, px, col, alpha, ALIGN_LEFT);
        y += px * line_gap;
        p += len;
        while (*p == ' ' || *p == '\n') {
            if (*p == '\n' && p[1] == '\n') y += px * 0.5f;
            p++;
        }
    }
    return y;
}

static void human_avatar(sr_canvas *c, float cx, float cy, float r, int mark, float s)
{
    sr_fill_circle(c, cx, cy, r, 0x1b2546u, 1.0f);
    sr_fill_circle(c, cx, cy - r * 0.25f, r * 0.8f, mark_col(mark), 0.06f);
    draw_mark(c, mark, cx, cy, r * 1.6f, 1.0f, 1.0f);
    (void)s;
}

static void portrait(sr_canvas *c, const Art *art, int opp, float cx, float cy, float r,
                     float s, uint32_t ring, float ring_alpha)
{
    sr_fill_circle(c, cx, cy + 3 * s, r + 3 * s, 0x000000u, 0.35f);
    if (art->portrait[opp].px) blit_circle(c, &art->portrait[opp], cx, cy, r, 1.0f);
    else {
        sr_fill_circle(c, cx, cy, r, 0x1b2546u, 1.0f);
        char ch[2] = { opponent(opp)->name[0], 0 };
        text_draw(c, cx, cy - r * 0.55f, ch, r * 1.1f, opponent(opp)->color, 1.0f, ALIGN_CENTER);
    }
    sr_ring(c, cx, cy, r + 1.5f * s, 3.0f * s, ring, ring_alpha);
}

/* small lantern icon: the art, or a drawn stand-in */
static void lantern_icon(sr_canvas *c, const Art *art, float cx, float cy, float h, bool lit, float t)
{
    float w = h * 128.0f / 192.0f;
    if (lit) {
        float flick = 0.85f + 0.15f * sinf(t * 7.0f + cx * 0.1f);
        glow_dot(c, cx, cy, h * 0.75f, 0xffa040u, 0.32f * flick);
        if (art->lantern.px) blit_image(c, &art->lantern, cx - w / 2, cy - h / 2, w, h, 1.0f);
        else sr_fill_ellipse(c, cx, cy, w * 0.4f, h * 0.36f, 0xffb050u, 0.9f);
    } else {
        /* unlit: a cold paper silhouette */
        if (art->lantern.px) blit_image_tint(c, &art->lantern, cx - w / 2, cy - h / 2, w, h, 0x7a86a8u, 0.7f);
        else sr_ring(c, cx, cy + h * 0.04f, w * 0.36f, 1.2f, C_FAINT, 0.6f);
    }
}

/* ---------- screens ---------- */

static void title_word(sr_canvas *c, float cx, float y, float px, float t)
{
    /* TIC TAC TOE, with the two O-ish letters drawn as marks */
    const char *words[3] = { "TIC", "TAC", "TOE" };
    uint32_t cols[3] = { C_X, C_GOLD, C_O };
    float gap = px * 0.42f;
    float total = 0;
    for (int i = 0; i < 3; i++) total += text_width(words[i], px);
    total += gap * 2;
    float x = cx - total / 2;
    for (int i = 0; i < 3; i++) {
        float bob = sinf(t * 1.4f + (float)i * 1.1f) * px * 0.03f;
        text_draw_glow(c, x, y + bob, words[i], px, C_GOLD_HI, cols[i], 1.0f, ALIGN_LEFT);
        x += text_width(words[i], px) + gap;
        if (i < 2) {
            float dx = x - gap / 2, dy = y + px * 0.52f + bob;
            sr_fill_circle(c, dx, dy, px * 0.06f, cols[i], 0.9f);
        }
    }
}

static void draw_title(sr_canvas *c, const App *a, const Art *art)
{
    float s = a->lay.scale, w = (float)c->w, h = (float)c->h, t = (float)a->time;
    /* lanterns drifting over the garden */
    if (a->set.particles != FX_OFF && art->lantern.px) {
        for (int i = 0; i < 5; i++) {
            float k = (float)i * 1.618f;
            float lx = fmodf(0.1f + k * 0.37f + t * 0.004f * (1.0f + (float)i * 0.3f), 1.0f);
            float ly = 0.58f - 0.07f * (float)(i % 3) + 0.02f * sinf(t * 0.5f + k * 3.0f);
            float lh = (34.0f + 10.0f * (float)(i % 3)) * s;
            float flick = 0.8f + 0.2f * sinf(t * 5.0f + k * 9.0f);
            float px = lx * w, py = ly * h;
            if (fabsf(px - w / 2) < 210 * s && py > h * 0.35f) continue;  /* keep clear of the menu */
            glow_dot(c, px, py, lh * 1.1f, 0xffa040u, 0.22f * flick);
            blit_image(c, &art->lantern, px - lh * 0.33f, py - lh / 2, lh * 0.667f, lh, 0.9f);
        }
    }
    float px = fminf(92.0f * s, w / 9.5f);
    title_word(c, w / 2, h * 0.13f, px, t);
    text_draw_glow(c, w / 2, h * 0.13f + px * 1.25f, "A LANTERN GARDEN GAME", 20 * s, C_GOLD,
                   0x806020u, 0.95f, ALIGN_CENTER);
    draw_items(c, a);

    /* the attract board: two of the garden folk playing in the corner */
    if (!a->lay.narrow && w > 700) {
        Layout mini = a->lay;
        float bs = fminf(h * 0.26f, w * 0.17f);
        Pos tmp = a->demo;
        float aspect = (float)tmp.w / (float)tmp.h;
        mini.board.w = bs * (aspect > 1 ? 1.0f : aspect);
        mini.board.h = mini.board.w / aspect;
        mini.board.x = w - mini.board.w - 40 * s;
        mini.board.y = h - mini.board.h - 70 * s;
        mini.scale = s * 0.5f;
        float anims[POS_MAX_CELLS];
        for (int i = 0; i < POS_MAX_CELLS; i++) anims[i] = 10.0f;
        int last = pos_last(&tmp);
        if (last >= 0 && !tmp.result) anims[last] = (float)a->demo_t;
        draw_board(c, a, art, &tmp, mini, false, anims, 0.95f);
        char cap[64];
        snprintf(cap, sizeof cap, "%s  -  FENNEL VS BASALT", variant_name(tmp.variant));
        text_draw_shadow(c, mini.board.x + mini.board.w / 2, mini.board.y + mini.board.h + 22 * s, cap,
                         13 * s, C_DIM, 0.9f, ALIGN_CENTER);
    }
    text_draw(c, w - 12 * s, h - 22 * s, "v" GFX_VERSION, 14 * s, C_FAINT, 0.8f, ALIGN_RIGHT);
    text_draw(c, 14 * s, h - 22 * s, "ARROWS / MOUSE / PAD  -  ENTER TO CHOOSE", 14 * s, C_FAINT, 0.8f, ALIGN_LEFT);
}

static void header(sr_canvas *c, const App *a, const char *title)
{
    float s = a->lay.scale;
    text_draw_glow(c, (float)c->w / 2, 26 * s, title, 40 * s, C_GOLD_HI, C_GOLD, 1.0f, ALIGN_CENTER);
}

/* A sample position for each variant, for the setup preview. */
static void preview_pos(Pos *p, int v)
{
    static const uint8_t classic[] = { 4, 0, 2, 6, 3, 5 };
    static const uint8_t squares[] = { 5, 6, 9, 10, 0, 15, 4 };
    static const uint8_t gravity[] = { 3, 3, 4, 2, 2, 4, 5 };
    static const uint8_t five[] = { 40, 41, 31, 49, 22, 50, 32, 30 };
    static const uint8_t ult[] = { 40, 36, 4, 44, 76, 10, 12, 30, 28, 20 };
    pos_init(p, v);
    const uint8_t *m = classic;
    int n = 6;
    switch (v) {
    case VAR_SQUARES: m = squares; n = 7; break;
    case VAR_FIVE: m = five; n = 8; break;
    case VAR_ULTIMATE: m = ult; n = 10; break;
    case VAR_GRAVITY:
        for (int i = 0; i < 7; i++) pos_play(p, pos_drop_cell(p, gravity[i]));
        return;
    default: break;
    }
    for (int i = 0; i < n; i++) pos_play(p, m[i]);
}

static void opponent_card(sr_canvas *c, const App *a, const Art *art, int opp, Rect r, int variant)
{
    float s = a->lay.scale;
    const Opponent *o = opponent(opp);
    panel(c, r.x, r.y, r.w, r.h, s, 1.0f);
    float pr = fminf(r.h * 0.36f, 64 * s);
    portrait(c, art, opp, r.x + 20 * s + pr, r.y + r.h / 2, pr, s, o->color, 0.8f);
    float tx = r.x + 40 * s + 2 * pr;
    text_draw_shadow(c, tx, r.y + 16 * s, o->name, 28 * s, o->color, 1.0f, ALIGN_LEFT);
    text_draw_shadow(c, tx, r.y + 50 * s, o->rank, 16 * s, C_DIM, 1.0f, ALIGN_LEFT);
    char rec[64];
    int v = variant;
    snprintf(rec, sizeof rec, "VS YOU  %d-%d-%d", a->stats.win[v][opp], a->stats.draw[v][opp],
             a->stats.loss[v][opp]);
    text_draw_shadow(c, tx, r.y + 72 * s, rec, 15 * s, C_TEXT, 0.9f, ALIGN_LEFT);
    float qy = r.y + 98 * s;
    if (qy + 20 * s < r.y + r.h)
        paragraph(c, tx, qy, r.x + r.w - tx - 16 * s, o->line, 15 * s, C_GOLD_HI, 0.85f, 1.3f);
    lantern_icon(c, art, r.x + r.w - 26 * s, r.y + 30 * s, 34 * s, a->stats.win[v][opp] > 0, (float)a->time);
}

static void draw_setup(sr_canvas *c, const App *a, const Art *art)
{
    float s = a->lay.scale, w = (float)c->w, h = (float)c->h;
    header(c, a, "NEW GAME");
    draw_items(c, a);
    const Settings *st = &a->set;
    float px0 = w * 0.05f + fminf(500.0f * s, w * 0.52f) + 26 * s;
    float pw = w - px0 - w * 0.04f;
    if (pw < 160 * s) return;
    float py = 96 * s;
    /* variant preview */
    float ph = h * 0.46f;
    panel(c, px0, py, pw, ph, s, 1.0f);
    text_draw_shadow(c, px0 + 18 * s, py + 14 * s, variant_name(st->variant), 26 * s, C_GOLD_HI, 1.0f, ALIGN_LEFT);
    text_draw_shadow(c, px0 + pw - 18 * s, py + 20 * s, variant_short(st->variant), 16 * s, C_DIM, 1.0f, ALIGN_RIGHT);
    Pos prev;
    preview_pos(&prev, st->variant);
    Layout mini = a->lay;
    float bs = fminf(ph - 130 * s, pw * 0.55f);
    float aspect = (float)prev.w / (float)prev.h;
    mini.board.w = aspect >= 1 ? bs : bs * aspect;
    mini.board.h = mini.board.w / aspect;
    mini.board.x = px0 + 30 * s;
    mini.board.y = py + 64 * s;
    mini.scale = s * 0.6f;
    draw_board(c, a, art, &prev, mini, false, NULL, 1.0f);
    float tx = mini.board.x + mini.board.w + 34 * s;
    paragraph(c, tx, py + 66 * s, px0 + pw - tx - 16 * s, variant_rule(st->variant), 17 * s, C_TEXT, 0.95f, 1.35f);
    /* who you face */
    float cy = py + ph + 14 * s, ch = h - cy - 24 * s;
    if (ch < 90 * s) return;
    if (ch > 170 * s) ch = 170 * s;
    if (st->mode == MODE_CPU) {
        Rect r = { px0, cy, pw, ch };
        opponent_card(c, a, art, st->opponent, r, st->variant);
    } else if (st->mode == MODE_WATCH) {
        Rect r1 = { px0, cy, pw / 2 - 6 * s, ch }, r2 = { px0 + pw / 2 + 6 * s, cy, pw / 2 - 6 * s, ch };
        panel(c, r1.x, r1.y, r1.w, r1.h, s, 1.0f);
        panel(c, r2.x, r2.y, r2.w, r2.h, s, 1.0f);
        int opps[2] = { st->opponent, st->opponent2 };
        Rect rs[2] = { r1, r2 };
        for (int i = 0; i < 2; i++) {
            float pr = fminf(ch * 0.3f, 46 * s);
            const Opponent *o = opponent(opps[i]);
            portrait(c, art, opps[i], rs[i].x + rs[i].w / 2, rs[i].y + 14 * s + pr, pr, s, o->color, 0.8f);
            text_draw_shadow(c, rs[i].x + rs[i].w / 2, rs[i].y + 24 * s + 2 * pr, o->name, 22 * s, o->color, 1, ALIGN_CENTER);
            text_draw_shadow(c, rs[i].x + rs[i].w / 2, rs[i].y + 50 * s + 2 * pr, o->rank, 14 * s, C_DIM, 1, ALIGN_CENTER);
        }
    } else {
        panel(c, px0, cy, pw, ch, s, 1.0f);
        float r = fminf(ch * 0.28f, 40 * s);
        human_avatar(c, px0 + pw * 0.25f, cy + ch * 0.42f, r, P_X, s);
        human_avatar(c, px0 + pw * 0.75f, cy + ch * 0.42f, r, P_O, s);
        text_draw_shadow(c, px0 + pw * 0.25f, cy + ch * 0.42f + r + 10 * s, "PLAYER 1", 18 * s, C_TEXT, 1, ALIGN_CENTER);
        text_draw_shadow(c, px0 + pw * 0.75f, cy + ch * 0.42f + r + 10 * s, "PLAYER 2", 18 * s, C_TEXT, 1, ALIGN_CENTER);
        text_draw_shadow(c, px0 + pw / 2, cy + ch * 0.42f - 8 * s, "VS", 20 * s, C_GOLD, 1, ALIGN_CENTER);
    }
}

static void draw_settings(sr_canvas *c, const App *a)
{
    float s = a->lay.scale;
    header(c, a, "SETTINGS");
    draw_items(c, a);
    UiItem items[UI_MAX];
    int n = app_items(a, items);
    layout_items(a, items, n);
    float y = items[n - 1].r.y + items[n - 1].r.h + 22 * s;
    if (y < (float)c->h - 40 * s)
        text_draw_shadow(c, (float)c->w / 2, y, "LEFT / RIGHT CHANGES A SETTING  -  ESC GOES BACK", 15 * s,
                         C_DIM, 0.9f, ALIGN_CENTER);
}

static void draw_stats(sr_canvas *c, const App *a, const Art *art)
{
    float s = a->lay.scale, w = (float)c->w, h = (float)c->h;
    header(c, a, "LANTERN TRAIL");
    char buf[96];
    int lit = stats_lanterns(&a->stats);
    snprintf(buf, sizeof buf, "%d OF %d LANTERNS LIT", lit, VAR_COUNT * OPP_COUNT);
    text_draw_glow(c, w / 2, 76 * s, buf, 20 * s, C_GOLD_HI, 0x806020u, 1.0f, ALIGN_CENTER);
    text_draw(c, w / 2, 102 * s, "WIN ONCE AGAINST AN OPPONENT IN A GAME TO LIGHT ITS LANTERN", 14 * s,
              C_DIM, 0.9f, ALIGN_CENTER);
    /* grid: variants down, opponents across */
    float gx = w * 0.06f, gy = 130 * s, gw = w * 0.88f, gh = h - gy - 140 * s;
    panel(c, gx, gy, gw, gh, s, 1.0f);
    float lab = fminf(170 * s, gw * 0.2f);
    float colw = (gw - lab - 20 * s) / OPP_COUNT, rowh = (gh - 50 * s) / VAR_COUNT;
    for (int o = 0; o < OPP_COUNT; o++) {
        float cx = gx + lab + colw * ((float)o + 0.5f);
        text_draw_shadow(c, cx, gy + 14 * s, opponent(o)->name, 16 * s, opponent(o)->color, 1, ALIGN_CENTER);
    }
    for (int v = 0; v < VAR_COUNT; v++) {
        float ry = gy + 44 * s + rowh * (float)v;
        if (v & 1) sr_fill_rect(c, gx + 8 * s, ry, gw - 16 * s, rowh, 0xffffffu, 0.025f);
        text_draw_shadow(c, gx + 20 * s, ry + rowh / 2 - 9 * s, variant_name(v), 17 * s, C_TEXT, 1, ALIGN_LEFT);
        for (int o = 0; o < OPP_COUNT; o++) {
            float cx = gx + lab + colw * ((float)o + 0.5f);
            bool on = a->stats.win[v][o] > 0;
            float lh = fminf(rowh * 0.72f, 40 * s);
            lantern_icon(c, art, cx - colw * 0.22f, ry + rowh / 2, lh, on, (float)a->time + (float)(v * 5 + o));
            snprintf(buf, sizeof buf, "%d-%d-%d", a->stats.win[v][o], a->stats.draw[v][o], a->stats.loss[v][o]);
            text_draw(c, cx + colw * 0.02f, ry + rowh / 2 - 8 * s, buf, 15 * s,
                      on ? C_TEXT : C_DIM, 0.95f, ALIGN_LEFT);
        }
    }
    int hot = 0;
    for (int v = 0; v < VAR_COUNT; v++) hot += a->stats.hotseat[v];
    snprintf(buf, sizeof buf, "WIN STREAK %d    BEST %d    HOT-SEAT GAMES %d    WATCHED %d",
             a->stats.streak, a->stats.best_streak, hot, a->stats.watched);
    text_draw_shadow(c, w / 2, gy + gh + 16 * s, buf, 16 * s, C_TEXT, 0.95f, ALIGN_CENTER);
    text_draw(c, w / 2, gy + gh + 40 * s, "W-D-L: WINS, DRAWS AND LOSSES AGAINST EACH OPPONENT", 13 * s, C_FAINT,
              0.9f, ALIGN_CENTER);
    draw_items(c, a);
}

static void draw_help(sr_canvas *c, const App *a, const Art *art)
{
    float s = a->lay.scale, w = (float)c->w, h = (float)c->h;
    static const char *const titles[4] = { "CONTROLS", "THE GAMES", "ULTIMATE", "OPPONENTS & LANTERNS" };
    int pg = a->help_page;
    header(c, a, titles[pg]);
    float px = w * 0.08f, pw = w * 0.84f, py = 86 * s, ph = h - py - 96 * s;
    panel(c, px, py, pw, ph, s, 1.0f);
    float x = px + 26 * s, y = py + 22 * s, tw = pw - 52 * s, fs = 17 * s;
    char buf[48];
    snprintf(buf, sizeof buf, "PAGE %d / 4   LEFT / RIGHT TURNS", pg + 1);
    text_draw(c, px + pw - 20 * s, py + ph - 26 * s, buf, 13 * s, C_FAINT, 0.9f, ALIGN_RIGHT);
    if (pg == 0) {
        static const char *const rows[][2] = {
            { "ARROWS  WASD", "move the cursor / the menu selection" },
            { "ENTER  SPACE", "place a mark / choose" },
            { "1 - 9", "place by number, numpad layout; GRAVITY: column; ULTIMATE: board, cell" },
            { "TWO DIGITS", "SQUARES, FIVE: column, then row (numbered on the board edge)" },
            { "MOUSE", "hover to aim, click to place or choose" },
            { "U  BACKSPACE", "take back your last move" },
            { "H", "ask VESPER for a hint" },
            { "V  TAB", "hide the result to look at the board" },
            { "ESC  P", "pause menu; ESC goes back in menus" },
            { "GAMEPAD", "stick / d-pad, A choose, B back, X undo, Y hint, START pause" },
            { "CTRL+C", "leave at once (the match is saved)" },
        };
        for (size_t i = 0; i < sizeof rows / sizeof rows[0]; i++) {
            if (y + fs > py + ph - 30 * s) break;
            text_draw_shadow(c, x, y, rows[i][0], fs, C_GOLD_HI, 1, ALIGN_LEFT);
            text_draw_shadow(c, x + tw * 0.34f, y, rows[i][1], fs * 0.92f, C_TEXT, 0.95f, ALIGN_LEFT);
            y += fs * 1.75f;
        }
    } else if (pg == 1) {
        static const int vs[5] = { VAR_CLASSIC, VAR_ULTIMATE, VAR_SQUARES, VAR_GRAVITY, VAR_FIVE };
        for (int i = 0; i < 5; i++) {
            text_draw_shadow(c, x, y, variant_name(vs[i]), fs * 1.1f, C_GOLD_HI, 1, ALIGN_LEFT);
            y = paragraph(c, x + tw * 0.22f, y, tw * 0.78f,
                          vs[i] == VAR_ULTIMATE ? "Nine small boards in one; the next page explains."
                                                : variant_rule(vs[i]), fs, C_TEXT, 0.95f, 1.35f);
            y += fs * 0.9f;
        }
        y = paragraph(c, x, y, tw, "X always moves first. Choose X, O, or ALTERNATE to swap who starts "
                      "each round.", fs, C_DIM, 0.95f, 1.35f);
    } else if (pg == 2) {
        Pos prev;
        preview_pos(&prev, VAR_ULTIMATE);
        Layout mini = a->lay;
        float bs = fminf(ph - 60 * s, tw * 0.38f);
        mini.board = (Rect){ x + 10 * s, y + 10 * s, bs, bs };
        mini.scale = s * 0.6f;
        draw_board(c, a, art, &prev, mini, false, NULL, 1.0f);
        paragraph(c, x + bs + 50 * s, y, tw - bs - 50 * s,
                  "The board is nine small boards.\n\n"
                  "The cell you play in a small board sends your rival to the matching "
                  "small board: play the top-right cell and they must play in the top-right "
                  "board. The glowing outline shows where the next move may go.\n\n"
                  "Win a small board with three in a row and it becomes yours. If you are "
                  "sent to a board that is already won or full, you may play anywhere.\n\n"
                  "Win three small boards in a row to win the game.", fs, C_TEXT, 0.95f, 1.35f);
    } else {
        float rowh = (ph - 60 * s) / OPP_COUNT;
        for (int o = 0; o < OPP_COUNT; o++) {
            const Opponent *op = opponent(o);
            float cy = y + rowh * ((float)o + 0.5f);
            float r = fminf(rowh * 0.42f, 30 * s);
            portrait(c, art, o, x + r, cy, r, s, op->color, 0.7f);
            text_draw_shadow(c, x + 2 * r + 18 * s, cy - fs * 0.9f, op->name, fs * 1.05f, op->color, 1, ALIGN_LEFT);
            text_draw_shadow(c, x + 2 * r + 18 * s, cy + fs * 0.25f, op->rank, fs * 0.8f, C_DIM, 1, ALIGN_LEFT);
            text_draw_shadow(c, x + tw * 0.34f, cy - fs * 0.5f, op->line, fs * 0.95f, C_TEXT, 0.95f, ALIGN_LEFT);
        }
        text_draw(c, x, py + ph - 28 * s, "Beat an opponent once in a game to light a lantern. Light all 25.",
                  14 * s, C_GOLD, 0.9f, ALIGN_LEFT);
    }
    draw_items(c, a);
}

static void player_panel(sr_canvas *c, const App *a, const Art *art, int slot)
{
    float s = a->lay.scale;
    Rect r = a->lay.panel[slot];
    int mark = a->mark[slot];
    bool turn = !a->round_over && mover_slot(a) == slot;
    float pulse = 0.5f + 0.5f * sinf((float)a->time * 3.0f);
    if (turn) {
        rr_stroke(c, r.x - 2 * s, r.y - 2 * s, r.w + 4 * s, r.h + 4 * s, 18 * s, 3.0f * s,
                             mark_col(mark), 0.45f + 0.4f * pulse);
        rr_fill(c, r.x, r.y, r.w, r.h, 16 * s, mark_col(mark), 0.05f + 0.03f * pulse);
    }
    if (a->round_over && a->winner_slot == slot)
        rr_stroke(c, r.x - 2 * s, r.y - 2 * s, r.w + 4 * s, r.h + 4 * s, 18 * s, 3.0f * s,
                             C_GOLD, 0.8f);
    const char *name = slot_name(a, slot);
    char score[16];
    snprintf(score, sizeof score, "%d", a->score[slot]);
    if (!a->lay.narrow) {
        float pr = fminf(r.w * 0.30f, 62 * s);
        float cx = r.x + r.w / 2, cy = r.y + 22 * s + pr;
        if (a->kind[slot] >= 0) portrait(c, art, a->kind[slot], cx, cy, pr, s, mark_col(mark), 0.85f);
        else {
            human_avatar(c, cx, cy, pr, mark, s);
            sr_ring(c, cx, cy, pr + 1.5f * s, 3.0f * s, mark_col(mark), 0.85f);
        }
        /* the mark badge */
        float bx = cx + pr * 0.78f, by = cy + pr * 0.78f, br = pr * 0.32f;
        sr_fill_circle(c, bx, by, br, 0x0c1124u, 1.0f);
        sr_ring(c, bx, by, br, 2 * s, mark_col(mark), 0.9f);
        draw_mark(c, mark, bx, by, br * 1.7f, 1.0f, 1.0f);
        float y = cy + pr + 16 * s;
        text_draw_shadow(c, cx, y, name, 24 * s, C_TEXT, 1, ALIGN_CENTER);
        y += 30 * s;
        if (a->kind[slot] >= 0) {
            text_draw_shadow(c, cx, y, opponent(a->kind[slot])->rank, 14 * s, opponent(a->kind[slot])->color, 1, ALIGN_CENTER);
        }
        y += 28 * s;
        text_draw_glow(c, cx, y, score, 48 * s, C_GOLD_HI, mark_col(mark), 1.0f, ALIGN_CENTER);
        y += 64 * s;
        const char *status = NULL;
        char dots[24];
        if (turn) {
            if (!slot_human(a, slot)) {
                int n = (int)(a->time * 3.0) % 4;
                snprintf(dots, sizeof dots, "THINKING%.*s", n, "...");
                status = dots;
            } else {
                status = a->mode == MODE_CPU ? "YOUR TURN" : "TO MOVE";
            }
        }
        if (status && y + 16 * s < r.y + r.h)
            text_draw_shadow(c, cx - text_width("THINKING...", 16 * s) / 2, y, status, 16 * s,
                             mark_col(mark), 0.6f + 0.4f * pulse, ALIGN_LEFT);
        if (a->round_over && a->winner_slot == slot && y + 16 * s < r.y + r.h)
            text_draw_glow(c, cx, y, "WINNER", 18 * s, C_GOLD_HI, C_GOLD, 1, ALIGN_CENTER);
        y += 36 * s;
        if (a->mode == MODE_CPU && slot == 0 && a->kind[1] >= 0 && y + 130 * s < r.y + r.h) {
            /* the lantern this match can light */
            bool lit = a->stats.win[a->variant][a->kind[1]] > 0;
            float ly = y + 46 * s;
            lantern_icon(c, art, cx, ly, 92 * s, lit, (float)a->time);
            text_draw_shadow(c, cx, ly + 50 * s, lit ? "LANTERN LIT" : "WIN TO LIGHT IT", 15 * s,
                             lit ? C_GOLD : C_DIM, 0.95f, ALIGN_CENTER);
        }
        if (a->say[slot] && y + 60 * s < r.y + r.h) {
            /* a speech card: fades in, stays a while, then settles dimmer */
            float age = (float)(a->time - a->say_t[slot]);
            float in = clampf_(age / 0.35f, 0, 1);
            float alpha = in * (age < 6.0f ? 1.0f : 0.55f);
            float bw = r.w - 28 * s, bx = r.x + 14 * s;
            float bh = fminf(r.y + r.h - 14 * s - y, 68 * s);
            uint32_t acc = opponent(a->kind[slot])->color;
            float rise = (1 - in) * 8 * s;
            rr_fill(c, bx, y + rise, bw, bh, 12 * s, 0x0a0f20u, 0.75f * alpha);
            rr_stroke(c, bx, y + rise, bw, bh, 12 * s, 1.2f * s, acc, 0.45f * alpha);
            /* the little tail pointing up at the portrait */
            float tx = cx, ty = y + rise;
            float xs[3] = { tx - 8 * s, tx, tx + 8 * s }, ys[3] = { ty, ty - 8 * s, ty };
            sr_polyline(c, xs, ys, 3, 1.2f * s, acc, 0.45f * alpha, 0, 0, 0, SR_CAP_ROUND);
            paragraph(c, bx + 12 * s, y + rise + 12 * s, bw - 24 * s, a->say[slot], 15 * s,
                      C_TEXT, 0.92f * alpha, 1.35f);
        }
    } else {
        float pr = fminf(r.h * 0.36f, 34 * s);
        float cx = r.x + 14 * s + pr, cy = r.y + r.h / 2;
        if (a->kind[slot] >= 0) portrait(c, art, a->kind[slot], cx, cy, pr, s, mark_col(mark), 0.85f);
        else human_avatar(c, cx, cy, pr, mark, s);
        text_draw_shadow(c, cx + pr + 14 * s, cy - 22 * s, name, 20 * s, C_TEXT, 1, ALIGN_LEFT);
        if (turn)
            text_draw_shadow(c, cx + pr + 14 * s, cy + 6 * s, slot_human(a, slot) ? "TO MOVE" : "THINKING",
                             14 * s, mark_col(mark), 0.6f + 0.4f * pulse, ALIGN_LEFT);
        text_draw_glow(c, r.x + r.w - 18 * s, cy - 18 * s, score, 34 * s, C_GOLD_HI, mark_col(mark), 1, ALIGN_RIGHT);
    }
}

/* Everything on the game screen that only changes with the layout: the
 * background, the panel bodies and the slab with its grid and shadow. */
static Layer game_base;

static void game_base_draw(sr_canvas *c, const App *a, const Art *art)
{
    Layer *L = &game_base;
    const Layout *l = &a->lay;
    if (!(L->valid && L->w == c->w && L->h == c->h && L->variant == a->pos.variant &&
          L->bx == l->board.x && L->by == l->board.y && L->bw == l->board.w &&
          L->bh == l->panel[0].h && L->key == art->bg_play.px)) {
        if (L->valid) sr_canvas_free(&L->canvas);
        L->valid = sr_canvas_init(&L->canvas, c->w, c->h);
        if (!L->valid) return;
        L->w = c->w;
        L->h = c->h;
        L->variant = a->pos.variant;
        L->bx = l->board.x;
        L->by = l->board.y;
        L->bw = l->board.w;
        L->bh = l->panel[0].h;
        L->key = art->bg_play.px;
        const sr_canvas *bg = background(art, 1, c->w, c->h);
        if (bg) memcpy(L->canvas.px, bg->px, (size_t)c->w * (size_t)c->h * 4);
        else sr_clear(&L->canvas, C_INK);
        for (int i = 0; i < 2; i++)
            panel(&L->canvas, l->panel[i].x, l->panel[i].y, l->panel[i].w, l->panel[i].h, l->scale, 1.0f);
        draw_slab(&L->canvas, art, l, &a->pos);
    }
    memcpy(c->px, L->canvas.px, (size_t)c->w * (size_t)c->h * 4);
}

/* Screen shake moves the whole picture; the uncovered edge goes dark. */
static void shake_frame(sr_canvas *c, const App *a)
{
    float k = a->shake * a->shake * 10.0f * a->lay.scale;
    int dx = (int)lroundf(sinf((float)a->time * 71.0f) * k);
    int dy = (int)lroundf(cosf((float)a->time * 53.0f) * k);
    if (!dx && !dy) return;
    int w = c->w, h = c->h;
    if (abs(dx) >= w || abs(dy) >= h) return;
    if (dy > 0) {
        for (int y = h - 1; y >= dy; y--) memmove(c->px + y * w, c->px + (y - dy) * w, (size_t)w * 4);
        for (int y = 0; y < dy; y++) memset(c->px + y * w, 0, (size_t)w * 4);
    } else if (dy < 0) {
        for (int y = 0; y < h + dy; y++) memmove(c->px + y * w, c->px + (y - dy) * w, (size_t)w * 4);
        for (int y = h + dy; y < h; y++) memset(c->px + y * w, 0, (size_t)w * 4);
    }
    if (dx) {
        for (int y = 0; y < h; y++) {
            uint32_t *row = c->px + y * w;
            if (dx > 0) {
                memmove(row + dx, row, (size_t)(w - dx) * 4);
                memset(row, 0, (size_t)dx * 4);
            } else {
                memmove(row, row - dx, (size_t)(w + dx) * 4);
                memset(row + w + dx, 0, (size_t)(-dx) * 4);
            }
        }
    }
}

static void draw_game(sr_canvas *c, const App *a, const Art *art)
{
    float s = a->lay.scale, w = (float)c->w, h = (float)c->h;
    /* top strip */
    char buf[96];
    text_draw_glow(c, 20 * s, 14 * s, variant_name(a->variant), 26 * s, C_GOLD_HI, C_GOLD, 1, ALIGN_LEFT);
    text_draw_shadow(c, 24 * s + text_width(variant_name(a->variant), 26 * s) + 12 * s, 22 * s,
                     variant_short(a->variant), 15 * s, C_DIM, 1, ALIGN_LEFT);
    snprintf(buf, sizeof buf, "ROUND %d   DRAWS %d", a->round, a->draws);
    text_draw_shadow(c, w - 20 * s, 20 * s, buf, 16 * s, C_TEXT, 0.9f, ALIGN_RIGHT);

    player_panel(c, a, art, 0);
    player_panel(c, a, art, 1);

    Layout lay = a->lay;
    draw_board(c, a, art, &a->pos, lay, true, a->anim, 1.0f);
    draw_particles(c, a, lay.board);

    /* bottom strip: what the keys do right now */
    const char *help;
    if (a->round_over) help = "ENTER  CONTINUE     V  VIEW BOARD";
    else if (a->mode == MODE_WATCH) help = "ENTER  HURRY     ESC  PAUSE";
    else if (a->pos.variant == VAR_GRAVITY) help = "LEFT/RIGHT  AIM     ENTER  DROP     U  UNDO     H  HINT     ESC  PAUSE";
    else help = "ARROWS  AIM     ENTER  PLACE     U  UNDO     H  HINT     ESC  PAUSE";
    text_draw(c, w / 2, h - 26 * s, help, 14 * s, C_DIM, 0.85f, ALIGN_CENTER);
}

static void dim_screen(sr_canvas *c, float alpha)
{
    sr_fill_rect(c, 0, 0, (float)c->w, (float)c->h, 0x03040au, alpha);
}

static void draw_overlay(sr_canvas *c, const App *a, const Art *art)
{
    float s = a->lay.scale, w = (float)c->w, h = (float)c->h;
    if (a->overlay == OV_PAUSE) {
        dim_screen(c, 0.55f);
        UiItem items[UI_MAX];
        int n = app_items(a, items);
        layout_items(a, items, n);
        float top = items[0].r.y - 80 * s, bottom = items[n - 1].r.y + items[n - 1].r.h + 24 * s;
        panel(c, w / 2 - 190 * s, top, 380 * s, bottom - top, s, 2.0f);
        text_draw_glow(c, w / 2, top + 22 * s, "PAUSED", 34 * s, C_GOLD_HI, C_GOLD, 1, ALIGN_CENTER);
        draw_items(c, a);
    } else if (a->overlay == OV_CONFIRM) {
        dim_screen(c, 0.6f);
        UiItem items[UI_MAX];
        int n = app_items(a, items);
        layout_items(a, items, n);
        const char *q = a->confirm == CONFIRM_QUIT ? "LEAVE THE GARDEN?" : "FORGET ALL STATS?";
        const char *sub = a->confirm == CONFIRM_QUIT ? "An unfinished match is kept for next time."
                                                     : "Every lantern goes dark again.";
        float top = items[0].r.y - 110 * s, bottom = items[n - 1].r.y + items[n - 1].r.h + 24 * s;
        panel(c, w / 2 - 230 * s, top, 460 * s, bottom - top, s, 2.0f);
        text_draw_glow(c, w / 2, top + 22 * s, q, 28 * s, C_GOLD_HI, C_GOLD, 1, ALIGN_CENTER);
        text_draw_shadow(c, w / 2, top + 62 * s, sub, 15 * s, C_DIM, 1, ALIGN_CENTER);
        draw_items(c, a);
    } else if (a->overlay == OV_RESULT && !a->view_board) {
        float t = clampf_((float)(a->over_t - 1.5 / anim_speed(a)) * 3.0f, 0, 1);
        dim_screen(c, 0.55f * t);
        char title[64];
        uint32_t col = C_GOLD;
        if (a->winner_slot < 0) snprintf(title, sizeof title, "A DRAW");
        else {
            col = mark_col(a->mark[a->winner_slot]);
            if (a->mode == MODE_CPU && a->winner_slot == 0) snprintf(title, sizeof title, "YOU WIN!");
            else snprintf(title, sizeof title, "%s WINS", slot_name(a, a->winner_slot));
        }
        float by = h * 0.5f - 150 * s;
        float bw = fminf(w * 0.8f, 620 * s);
        UiItem items[UI_MAX];
        int n = app_items(a, items);
        layout_items(a, items, n);
        float bottom = items[n - 1].r.y + items[n - 1].r.h + 24 * s;
        panel(c, w / 2 - bw / 2, by - 20 * s, bw, bottom - by + 20 * s, s, t >= 1.0f ? 2.0f : t);
        float pop = 0.7f + 0.3f * ease_back(t);
        text_draw_glow(c, w / 2, by + 6 * s, title, 54 * s * pop, C_GOLD_HI, col, t, ALIGN_CENTER);
        char line[96];
        snprintf(line, sizeof line, "%s  %d : %d  %s      DRAWS %d", slot_name(a, 0), a->score[0],
                 a->score[1], slot_name(a, 1), a->draws);
        text_draw_shadow(c, w / 2, by + 78 * s, line, 17 * s, C_TEXT, t, ALIGN_CENTER);
        if (a->lantern_new) {
            float lt = (float)a->time;
            lantern_icon(c, art, w / 2 - 150 * s, by + 128 * s, 44 * s, true, lt);
            text_draw_glow(c, w / 2 + 10 * s, by + 118 * s, "A NEW LANTERN IS LIT", 20 * s, C_GOLD_HI, C_X, t,
                           ALIGN_CENTER);
        } else if (a->mode == MODE_CPU && a->say[1]) {
            char said[96];
            snprintf(said, sizeof said, "%s: \"%s\"", opponent(a->kind[1])->name, a->say[1]);
            text_draw_shadow(c, w / 2, by + 120 * s, said, 16 * s, opponent(a->kind[1])->color, t, ALIGN_CENTER);
        } else if (a->mode == MODE_CPU && a->winner_slot == 0 && a->stats.streak > 1) {
            snprintf(line, sizeof line, "WIN STREAK %d", a->stats.streak);
            text_draw_glow(c, w / 2, by + 118 * s, line, 20 * s, C_GOLD_HI, C_GOLD, t, ALIGN_CENTER);
        }
        draw_items(c, a);
    } else if (a->overlay == OV_RESULT && a->view_board) {
        text_draw_shadow(c, w / 2, 62 * s, "VIEWING THE BOARD  -  ENTER TO RETURN", 16 * s, C_GOLD_HI, 1, ALIGN_CENTER);
    }
}

void draw_frame(sr_canvas *c, const App *a, const Art *art)
{
    int which = a->screen == SCR_TITLE ? 0 : 1;
    if (a->screen == SCR_GAME) {
        game_base_draw(c, a, art);
    } else {
        const sr_canvas *bg = background(art, which, c->w, c->h);
        if (bg) memcpy(c->px, bg->px, (size_t)c->w * (size_t)c->h * 4);
        else sr_clear(c, C_INK);
    }
    draw_fireflies(c, a, a->screen == SCR_TITLE ? 34 : 16);
    switch (a->screen) {
    case SCR_TITLE: draw_title(c, a, art); break;
    case SCR_SETUP: draw_setup(c, a, art); break;
    case SCR_SETTINGS: draw_settings(c, a); break;
    case SCR_STATS: draw_stats(c, a, art); break;
    case SCR_HELP: draw_help(c, a, art); break;
    case SCR_GAME: draw_game(c, a, art); break;
    default: break;
    }
    draw_overlay(c, a, art);
    if (a->screen == SCR_GAME && a->shake > 0) shake_frame(c, a);
}

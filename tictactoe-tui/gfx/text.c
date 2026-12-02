/* Text. Large text (18 px and up, capitals, digits and common marks) uses a
 * small stroked vector font drawn with soft-raster's anti-aliased polylines,
 * so titles look like the glowing marks. Everything else uses the SDK's 8x16
 * bitmap font, sampled smoothly. Either way each glyph is rendered once per
 * size into a coverage mask (plus a blurred glow mask) and cached, so a
 * frame's text costs little more than copying those masks. */
#include "gfx.h"

#include <math.h>
#include <stdlib.h>
#include <string.h>

/* ---------- the vector font ----------
 *
 * Glyphs live in a box 6 units wide and 10 tall (y down), on a baseline at
 * 10. Commands: M x y (move), L x y (line), A cx cy rx ry a0 a1 (arc from
 * angle a0 to a1 in degrees, 0 = right, 90 = down), joined into the current
 * stroke. */
typedef struct {
    char ch;
    float width;
    const char *path;
} VGlyph;

static const VGlyph VFONT[] = {
    { 'A', 6.4f, "M0 10 L3.2 0 L6.4 10 M1.2 6.6 L5.2 6.6" },
    { 'B', 6, "M0 5 L3.4 5 A3.4 2.5 2.3 2.5 90 -90 L0 0 L0 10 L3.7 10 A3.7 7.5 2.3 2.5 90 -90 L0 5" },
    { 'C', 6, "A3.2 5 3.2 5 -42 -318" },
    { 'D', 6, "M0 0 L0 10 L2.4 10 A2.4 5 3.6 5 90 -90 L0 0" },
    { 'E', 5.6f, "M5.6 0 L0 0 L0 10 L5.6 10 M0 5 L4.4 5" },
    { 'F', 5.6f, "M5.6 0 L0 0 L0 10 M0 5 L4.4 5" },
    { 'G', 6.2f, "A3.2 5 3.2 5 -40 -360 L3.6 5" },
    { 'H', 6, "M0 0 L0 10 M6 0 L6 10 M0 5 L6 5" },
    { 'I', 3, "M1.5 0 L1.5 10 M0 0 L3 0 M0 10 L3 10" },
    { 'J', 5.4f, "M5.2 0 L5.2 7 A2.6 7 2.6 3 0 180" },
    { 'K', 6, "M0 0 L0 10 M6 0 L0 6.2 M2.2 4.4 L6 10" },
    { 'L', 5.4f, "M0 0 L0 10 L5.4 10" },
    { 'M', 7, "M0 10 L0 0 L3.5 6.4 L7 0 L7 10" },
    { 'N', 6, "M0 10 L0 0 L6 10 L6 0" },
    { 'O', 6.6f, "A3.3 5 3.3 5 0 360" },
    { 'P', 6, "M0 10 L0 0 L3.4 0 A3.4 2.7 2.6 2.7 -90 90 L0 5.4" },
    { 'Q', 6.6f, "A3.3 5 3.3 5 0 360 M4 7.2 L6.6 10.4" },
    { 'R', 6, "M0 10 L0 0 L3.4 0 A3.4 2.7 2.6 2.7 -90 90 L0 5.4 M3 5.4 L6 10" },
    { 'S', 6, "A3 2.6 2.8 2.6 -15 -270 A3 7.6 3 2.4 -90 165" },
    { 'T', 6, "M0 0 L6 0 M3 0 L3 10" },
    { 'U', 6, "M0 0 L0 6.8 A3 6.8 3 3.2 180 0 L6 0" },
    { 'V', 6.4f, "M0 0 L3.2 10 L6.4 0" },
    { 'W', 8, "M0 0 L1.8 10 L4 3 L6.2 10 L8 0" },
    { 'X', 6, "M0 0 L6 10 M6 0 L0 10" },
    { 'Y', 6, "M0 0 L3 5 L6 0 M3 5 L3 10" },
    { 'Z', 6, "M0 0 L6 0 L0 10 L6 10" },
    { '0', 6, "A3 5 3 5 0 360" },
    { '1', 5, "M0.8 2 L3 0 L3 10 M0.6 10 L5 10" },
    { '2', 6, "A3 3 2.9 3 -165 25 L0 10 L6 10" },
    { '3', 6, "A3 2.6 2.7 2.6 -160 90 A3 7.6 3 2.4 -90 160" },
    { '4', 6, "M4.6 10 L4.6 0 L0 7 L6 7" },
    { '5', 6, "M5.6 0 L0.8 0 L0.4 4.7 A3 6.9 3 3.1 -140 155" },
    { '6', 6, "M4.8 0 L0.7 5.9 M6 6.9 A3 6.9 3 3.1 0 360" },
    { '7', 6, "M0 0 L6 0 L2.2 10" },
    { '8', 6, "A3 2.5 2.5 2.5 90 450 A3 7.4 2.9 2.6 -90 270" },
    { '9', 6, "A3 3.1 3 3.1 0 360 M5.3 4.1 L1.2 10" },
    { '-', 4, "M0.5 5.4 L3.5 5.4" },
    { '+', 5, "M2.5 2.8 L2.5 7.8 M0 5.3 L5 5.3" },
    { '.', 1.6f, "M0.8 9.7 L0.8 9.75" },
    { ',', 1.6f, "M1 9.4 L0.3 11.2" },
    { ':', 1.6f, "M0.8 3.2 L0.8 3.25 M0.8 9.7 L0.8 9.75" },
    { '!', 1.6f, "M0.8 0 L0.8 6.8 M0.8 9.7 L0.8 9.75" },
    { '?', 5.4f, "A2.7 2.7 2.7 2.7 -165 60 L2.7 6.4 L2.7 7 M2.7 9.7 L2.7 9.75" },
    { '/', 5, "M5 0 L0 10" },
    { '\'', 1.6f, "M0.9 0 L0.6 2.6" },
    { '(', 3, "A4.8 5 4.2 6 -128 -232" },
    { ')', 3, "A-1.8 5 4.2 6 -52 52" },
    { '<', 5, "M5 1.5 L0 5 L5 8.5" },
    { '>', 5, "M0 1.5 L5 5 L0 8.5" },
    { '&', 6.4f, "M6.4 10 L1.2 3.8 A2.6 2.3 1.6 2.3 160 380 L0.7 7.4 A2.8 7.6 2.2 2.4 180 60 L5.6 5.6" },
};

#define SPACE_W 4.0f
#define TRACK 2.7f      /* space between glyphs, in units */

static const VGlyph *vglyph(char ch)
{
    if (ch >= 'a' && ch <= 'z') ch = (char)(ch - 32);
    for (size_t i = 0; i < sizeof VFONT / sizeof VFONT[0]; i++)
        if (VFONT[i].ch == ch) return &VFONT[i];
    return NULL;
}

static bool vector_ok(const char *s, float px)
{
    if (px < 18.0f) return false;
    for (; *s; s++) {
        if (*s == ' ') continue;
        if (*s >= 'a' && *s <= 'z' && *s != 'x') return false;   /* keep real lower case */
        if (!vglyph(*s)) return false;
    }
    return true;
}

/* Units to pixels: capitals are ~62% of the nominal size, like the bitmap. */
static float unit_of(float px) { return px * 0.064f; }

static float vchar_adv(char ch, float px)
{
    float u = unit_of(px);
    if (ch == ' ') return SPACE_W * u;
    const VGlyph *g = vglyph(ch);
    float w = g ? g->width : 6.0f;
    if (ch >= 'a' && ch <= 'z') w *= 0.78f;
    return (w + TRACK) * u;
}

/* ---------- path to polylines ---------- */

#define PATH_PTS 160

static int emit_path(const char *path, float ox, float oy, float u, float sx, float sy,
                     void (*fn)(const float *, const float *, size_t, void *), void *ctx)
{
    float xs[PATH_PTS], ys[PATH_PTS];
    size_t n = 0;
    const char *p = path;
    while (*p) {
        while (*p == ' ') p++;
        char cmd = *p;
        if (!cmd) break;
        p++;
        float v[6];
        int need = cmd == 'A' ? 6 : 2;
        for (int i = 0; i < need; i++) {
            char *end;
            v[i] = strtof(p, &end);
            p = end;
        }
        if (cmd == 'M') {
            if (n > 1) fn(xs, ys, n, ctx);
            n = 0;
            xs[n] = ox + v[0] * u * sx;
            ys[n++] = oy + v[1] * u * sy;
        } else if (cmd == 'L') {
            if (n < PATH_PTS) {
                xs[n] = ox + v[0] * u * sx;
                ys[n++] = oy + v[1] * u * sy;
            }
        } else if (cmd == 'A') {
            float a0 = v[4] * 0.0174533f, a1 = v[5] * 0.0174533f;
            int seg = (int)(fabsf(a1 - a0) / 0.13f) + 2;
            for (int i = 0; i <= seg && n < PATH_PTS; i++) {
                float a = a0 + (a1 - a0) * (float)i / (float)seg;
                xs[n] = ox + (v[0] + cosf(a) * v[2]) * u * sx;
                ys[n++] = oy + (v[1] + sinf(a) * v[3]) * u * sy;
            }
        }
    }
    if (n > 1) fn(xs, ys, n, ctx);
    return 0;
}

typedef struct {
    sr_canvas *c;
    float width;
} StrokeCtx;

static void stroke_fn(const float *xs, const float *ys, size_t n, void *ctx)
{
    StrokeCtx *s = ctx;
    sr_polyline(s->c, xs, ys, n, s->width, 0xffffffu, 1.0f, 0, 0, 0.0f, SR_CAP_ROUND);
}

/* ---------- glyph masks ---------- */

typedef struct {
    int key_ch, key_size, key_font;
    int w, h;              /* mask size */
    float ox, oy;          /* mask origin relative to the pen (x, top) */
    uint8_t *cov;          /* coverage */
    uint8_t *glow;         /* blurred, dilated coverage (same size) */
    bool used;
} Mask;

#define CACHE 1024
static Mask cache[CACHE];

static void box_blur(uint8_t *dst, const uint8_t *src, int w, int h, int r)
{
    /* two passes of a separable box blur, horizontal then vertical */
    uint16_t *tmp = malloc((size_t)w * (size_t)h * sizeof *tmp);
    if (!tmp) {
        memcpy(dst, src, (size_t)w * (size_t)h);
        return;
    }
    for (int y = 0; y < h; y++) {
        int acc = 0;
        for (int x = -r; x <= r; x++) acc += (x >= 0 && x < w) ? src[y * w + x] : 0;
        for (int x = 0; x < w; x++) {
            tmp[y * w + x] = (uint16_t)(acc / (2 * r + 1));
            int out = x - r, in = x + r + 1;
            if (out >= 0) acc -= src[y * w + out];
            if (in < w) acc += src[y * w + in];
        }
    }
    for (int x = 0; x < w; x++) {
        int acc = 0;
        for (int y = -r; y <= r; y++) acc += (y >= 0 && y < h) ? tmp[y * w + x] : 0;
        for (int y = 0; y < h; y++) {
            int v = acc / (2 * r + 1) * 2;   /* brighten: a dilated glow */
            dst[y * w + x] = (uint8_t)(v > 255 ? 255 : v);
            int out = y - r, in = y + r + 1;
            if (out >= 0) acc -= tmp[out * w + x];
            if (in < h) acc += tmp[in * w + x];
        }
    }
    free(tmp);
}

static float bit_at(const uint8_t *g, int x, int y)
{
    if (x < 0 || x >= 8 || y < 0 || y >= 16) return 0.0f;
    return (g[y] >> (7 - x)) & 1u ? 1.0f : 0.0f;
}

static float bitmap_sample(const uint8_t *g, float gx, float gy)
{
    float fx = gx - 0.5f, fy = gy - 0.5f;
    int x0 = (int)floorf(fx), y0 = (int)floorf(fy);
    float tx = fx - (float)x0, ty = fy - (float)y0;
    float a = bit_at(g, x0, y0), b = bit_at(g, x0 + 1, y0);
    float c = bit_at(g, x0, y0 + 1), d = bit_at(g, x0 + 1, y0 + 1);
    float top = a + (b - a) * tx, bottom = c + (d - c) * tx;
    float v = top + (bottom - top) * ty;
    float t = clampf_((v - 0.28f) / 0.44f, 0.0f, 1.0f);
    return t * t * (3.0f - 2.0f * t);
}

#define BITMAP_ADVANCE 0.5f

static void build_mask(Mask *m, int font, unsigned char ch, float px)
{
    int pad = (int)ceilf(px * 0.22f) + 2;
    if (font == 1) {
        float u = unit_of(px);
        const VGlyph *g = vglyph((char)ch);
        float gw = (g ? g->width : 6.0f) * u;
        bool lower = ch >= 'a' && ch <= 'z';
        float sx = lower ? 0.78f : 1.0f, sy = lower ? 0.72f : 1.0f;
        float top = px * 0.19f + (lower ? 10.0f * u * (1 - sy) : 0);
        m->w = (int)ceilf(gw * sx) + 2 * pad;
        m->h = (int)ceilf(px * 1.15f) + 2 * pad;
        m->ox = (float)-pad;
        m->oy = (float)-pad;
        m->cov = calloc((size_t)m->w * (size_t)m->h, 1);
        sr_canvas c;
        if (!m->cov || !sr_canvas_init(&c, m->w, m->h)) return;
        sr_clear(&c, 0);
        StrokeCtx sc = { &c, fmaxf(1.4f, px * 0.085f) };
        if (g) emit_path(g->path, (float)pad, (float)pad + top, u, sx, sy, stroke_fn, &sc);
        for (int i = 0; i < m->w * m->h; i++) m->cov[i] = (uint8_t)((c.px[i] >> 16) & 0xffu);
        sr_canvas_free(&c);
    } else {
        const uint8_t *g = sr_font_glyph(ch);
        float sy = px / 16.0f, sx = px * BITMAP_ADVANCE / 8.0f;
        m->w = (int)ceilf(8 * sx) + 2 * pad;
        m->h = (int)ceilf(px) + 2 * pad;
        m->ox = (float)-pad;
        m->oy = (float)-pad;
        m->cov = calloc((size_t)m->w * (size_t)m->h, 1);
        if (!m->cov || !g) return;
        for (int y = 0; y < m->h; y++)
            for (int x = 0; x < m->w; x++) {
                float cov = 0;
                for (int s = 0; s < 4; s++) {
                    float ox = (s & 1) ? 0.75f : 0.25f, oy = (s & 2) ? 0.75f : 0.25f;
                    cov += bitmap_sample(g, ((float)(x - pad) + ox) / sx, ((float)(y - pad) + oy) / sy);
                }
                m->cov[y * m->w + x] = (uint8_t)(cov * 0.25f * 255.0f + 0.5f);
            }
    }
    m->glow = malloc((size_t)m->w * (size_t)m->h);
    if (m->glow) box_blur(m->glow, m->cov, m->w, m->h, (int)fmaxf(1.0f, px * 0.09f));
}

static const Mask *mask_for(int font, unsigned char ch, float px)
{
    int size = (int)lroundf(px * 2.0f);
    unsigned h = ((unsigned)ch * 2654435761u) ^ ((unsigned)size * 40503u) ^ (unsigned)font * 977u;
    Mask *m = &cache[h % CACHE];
    if (m->used && m->key_ch == ch && m->key_size == size && m->key_font == font) return m;
    free(m->cov);
    free(m->glow);
    memset(m, 0, sizeof *m);
    m->used = true;
    m->key_ch = ch;
    m->key_size = size;
    m->key_font = font;
    build_mask(m, font, ch, (float)size / 2.0f);
    return m;
}

void text_cache_free(void);
void text_cache_free(void)
{
    for (int i = 0; i < CACHE; i++) {
        free(cache[i].cov);
        free(cache[i].glow);
        memset(&cache[i], 0, sizeof cache[i]);
    }
}

static void blit_mask(sr_canvas *c, const Mask *m, const uint8_t *cov, float x, float y,
                      uint32_t rgb, float alpha)
{
    if (!cov) return;
    int x0 = (int)lroundf(x + m->ox), y0 = (int)lroundf(y + m->oy);
    int a = (int)(alpha * 256.0f);
    if (a <= 0) return;
    if (a > 256) a = 256;
    int sr = (int)(rgb >> 16 & 0xffu), sg = (int)(rgb >> 8 & 0xffu), sb = (int)(rgb & 0xffu);
    for (int my = 0; my < m->h; my++) {
        int py = y0 + my;
        if (py < c->clip_y0 || py >= c->clip_y1) continue;
        const uint8_t *row = cov + my * m->w;
        uint32_t *dst = c->px + py * c->w;
        for (int mx = 0; mx < m->w; mx++) {
            int k = row[mx];
            if (!k) continue;
            int px = x0 + mx;
            if (px < c->clip_x0 || px >= c->clip_x1) continue;
            int t = (k * a) >> 8;   /* 0..255 */
            uint32_t d = dst[px];
            int dr = (int)(d >> 16 & 0xffu), dg = (int)(d >> 8 & 0xffu), db = (int)(d & 0xffu);
            dr += (sr - dr) * t / 255;
            dg += (sg - dg) * t / 255;
            db += (sb - db) * t / 255;
            dst[px] = (d & 0xff000000u) | (uint32_t)dr << 16 | (uint32_t)dg << 8 | (uint32_t)db;
        }
    }
}

/* ---------- drawing ---------- */

static float snap(float px)
{
    /* small bitmap text is crispest at its native 16 px */
    if (px < 13.0f) return 13.0f;
    if (px < 18.0f) return 16.0f;
    return px;
}

float text_width(const char *s, float px)
{
    if (!s || !*s) return 0.0f;
    px = snap(px);
    if (vector_ok(s, px)) {
        float w = 0;
        for (const char *p = s; *p; p++) w += vchar_adv(*p, px);
        return w - TRACK * unit_of(px);
    }
    return (float)strlen(s) * px * BITMAP_ADVANCE;
}

static void run(sr_canvas *c, float x, float y, const char *s, float px, uint32_t rgb,
                float alpha, int align, bool glow)
{
    if (!s || alpha <= 0.0f) return;
    px = snap(px);
    float w = text_width(s, px);
    if (align == ALIGN_CENTER) x -= w * 0.5f;
    else if (align == ALIGN_RIGHT) x -= w;
    bool vec = vector_ok(s, px);
    for (const unsigned char *p = (const unsigned char *)s; *p; p++) {
        if (*p != ' ') {
            const Mask *m = mask_for(vec ? 1 : 0, *p, px);
            blit_mask(c, m, glow ? m->glow : m->cov, x, y, rgb, alpha);
        }
        x += vec ? vchar_adv((char)*p, px) : px * BITMAP_ADVANCE;
    }
}

void text_draw(sr_canvas *c, float x, float y, const char *s, float px,
               uint32_t rgb, float alpha, int align)
{
    run(c, x, y, s, px, rgb, alpha, align, false);
}

void text_draw_shadow(sr_canvas *c, float x, float y, const char *s, float px,
                      uint32_t rgb, float alpha, int align)
{
    float o = fmaxf(1.0f, px / 16.0f);
    run(c, x + o * 0.5f, y + o, s, px, 0x02030au, alpha * 0.55f, align, true);
    run(c, x, y, s, px, rgb, alpha, align, false);
}

void text_draw_glow(sr_canvas *c, float x, float y, const char *s, float px,
                    uint32_t rgb, uint32_t glow, float alpha, int align)
{
    run(c, x + px * 0.03f, y + px * 0.06f, s, px, 0x02030au, alpha * 0.6f, align, true);
    run(c, x, y, s, px, glow, alpha * 0.85f, align, true);
    run(c, x, y, s, px, rgb, alpha, align, false);
}

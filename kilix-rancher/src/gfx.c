/*
 * Drawing kit for the renderer: primitives, the two text faces, alpha
 * sprites with mipmaps and bilinear sampling, particles, pointer hotspots,
 * and the filtered scale from the 960x540 logical canvas to the terminal's
 * framebuffer.
 */
#include "gfx.h"
#include "kilix_assets.h"

#include <math.h>
#include <stdlib.h>
#include <string.h>

sr_canvas canvas;

static uint8_t *output;
static int output_width, output_height;
static uint32_t *scratch;          /* horizontal pass of the final scale */
static size_t scratch_size;
static int dest_x, dest_y, dest_w, dest_h;

/* ---- small helpers ------------------------------------------------------ */

float smoothstep(float edge0, float edge1, float value)
{
    if (edge1 == edge0) return value >= edge1 ? 1.0f : 0.0f;
    float t = clampf((value - edge0) / (edge1 - edge0), 0.0f, 1.0f);
    return t * t * (3.0f - 2.0f * t);
}

float ease_out(float t)
{
    t = clampf(t, 0.0f, 1.0f);
    return 1.0f - (1.0f - t) * (1.0f - t) * (1.0f - t);
}

uint32_t color_mix(uint32_t a, uint32_t b, float t)
{
    return sr_mix(a & 0xFFFFFFu, b & 0xFFFFFFu, clampf(t, 0.0f, 1.0f)) & 0xFFFFFFu;
}

uint32_t color_scale(uint32_t c, float k)
{
    return sr_scale_rgb(c & 0xFFFFFFu, k) & 0xFFFFFFu;
}

/* One row of a filled shape: [xa, xb) on pixel row `row`, with fractional
 * edge coverage, blended two channels at a time.  Panels and rows cover
 * most of the screen every frame, so this is the hottest loop we own. */
static inline uint32_t blend_ai(uint32_t d, uint32_t src_rb, uint32_t src_g, unsigned ai)
{
    unsigned inv = 256u - ai;
    uint32_t rb = (((d & 0xFF00FFu) * inv + src_rb * ai) >> 8) & 0xFF00FFu;
    uint32_t g = (((d & 0x00FF00u) * inv + src_g * ai) >> 8) & 0x00FF00u;
    return 0xFF000000u | rb | g;
}

static void hspan(float xa, float xb, int row, uint32_t color, float alpha)
{
    if (row < canvas.clip_y0 || row >= canvas.clip_y1 || !(xb > xa) || alpha <= 0.0f)
        return;
    float lo = (float)canvas.clip_x0, hi = (float)canvas.clip_x1;
    if (xa < lo) xa = lo;
    if (xb > hi) xb = hi;
    if (!(xb > xa)) return;
    uint32_t *line = canvas.px + (size_t)row * (size_t)canvas.w;
    uint32_t src_rb = color & 0xFF00FFu, src_g = color & 0x00FF00u;
    float a = alpha > 1.0f ? 1.0f : alpha;
    int full0 = (int)ceilf(xa), full1 = (int)floorf(xb);
    if (full0 > full1) {                       /* inside a single pixel */
        int px = (int)floorf(xa);
        unsigned ai = (unsigned)((xb - xa) * a * 256.0f + 0.5f);
        if (ai) line[px] = blend_ai(line[px], src_rb, src_g, ai > 256u ? 256u : ai);
        return;
    }
    if ((float)full0 > xa) {
        unsigned ai = (unsigned)(((float)full0 - xa) * a * 256.0f + 0.5f);
        if (ai) line[full0 - 1] = blend_ai(line[full0 - 1], src_rb, src_g, ai);
    }
    if (xb > (float)full1 && full1 < canvas.clip_x1) {
        unsigned ai = (unsigned)((xb - (float)full1) * a * 256.0f + 0.5f);
        if (ai) line[full1] = blend_ai(line[full1], src_rb, src_g, ai);
    }
    unsigned ai = (unsigned)(a * 256.0f + 0.5f);
    if (ai >= 256u) {
        uint32_t value = 0xFF000000u | (color & 0xFFFFFFu);
        for (int px = full0; px < full1; px++) line[px] = value;
    } else if (ai) {
        for (int px = full0; px < full1; px++)
            line[px] = blend_ai(line[px], src_rb, src_g, ai);
    }
}

/* Vertical coverage of pixel row `row` by [y, y + h). */
static inline float row_cover(int row, float y, float h)
{
    float top = (float)row < y ? (float)row + 1.0f - y : 1.0f;
    float bottom = (float)row + 1.0f > y + h ? y + h - (float)row : 1.0f;
    return clampf(top, 0.0f, 1.0f) * clampf(bottom, 0.0f, 1.0f);
}

void fill_rect(float x, float y, float w, float h, uint32_t color, float alpha)
{
    if (!(w > 0) || !(h > 0) || alpha <= 0.0f) return;
    int y0 = (int)floorf(y), y1 = (int)ceilf(y + h);
    for (int row = y0; row < y1; row++) {
        float cover = row_cover(row, y, h);
        if (cover > 0.0f) hspan(x, x + w, row, color, alpha * cover);
    }
}

void fill_gradient(float x, float y, float w, float h, uint32_t top,
                   uint32_t bottom, float alpha)
{
    int y0 = (int)floorf(y), y1 = (int)ceilf(y + h);
    if (h <= 0) return;
    for (int row = y0; row < y1; row++) {
        float t = ((float)row + 0.5f - y) / h;
        float cover = row_cover(row, y, h);
        if (cover > 0.0f)
            hspan(x, x + w, row, color_mix(top, bottom, t), alpha * cover);
    }
}

void fill_circle(float cx, float cy, float r, uint32_t color, float alpha)
{
    if (r <= 0.0f || alpha <= 0.0f) return;
    sr_fill_circle(&canvas, cx, cy, r, color, alpha);
}

void fill_ellipse(float cx, float cy, float rx, float ry, uint32_t color, float alpha)
{
    if (rx <= 0.0f || ry <= 0.0f || alpha <= 0.0f) return;
    sr_fill_ellipse(&canvas, cx, cy, rx, ry, color, alpha);
}

void fill_triangle(float ax, float ay, float bx, float by, float cx, float cy,
                   uint32_t color, float alpha)
{
    sr_fill_triangle(&canvas, ax, ay, bx, by, cx, cy, color, alpha);
}

void draw_line(float x0, float y0, float x1, float y1, float width,
               uint32_t color, float alpha)
{
    sr_line(&canvas, x0, y0, x1, y1, width, color, alpha, 0, 0);
}

/* Rounded rectangles are drawn as one span per row: the kit's general
 * shape filler is exact but far too slow for full-screen panels. */
static float corner_inset(float r, float h, float cy)
{
    float d = cy < r ? r - cy : cy > h - r ? cy - (h - r) : 0.0f;
    if (d <= 0.0f) return 0.0f;
    if (d >= r) return r;
    return r - sqrtf(r * r - d * d);
}

static void round_rows(float x, float y, float w, float h, float r,
                       uint32_t top, uint32_t bottom, bool gradient, float alpha)
{
    if (w <= 0 || h <= 0 || alpha <= 0.0f) return;
    if (r > w * 0.5f) r = w * 0.5f;
    if (r > h * 0.5f) r = h * 0.5f;
    int y0 = (int)floorf(y), y1 = (int)ceilf(y + h);
    for (int row = y0; row < y1; row++) {
        float cover = row_cover(row, y, h);
        if (cover <= 0.0f) continue;
        float cy = (float)row + 0.5f - y;
        float inset = corner_inset(r, h, cy);
        uint32_t c = gradient ? color_mix(top, bottom, cy / h) : top;
        hspan(x + inset, x + w - inset, row, c, alpha * cover);
    }
}

void rounded_rect(float x, float y, float w, float h, float r, uint32_t color,
                  float alpha)
{
    round_rows(x, y, w, h, r, color, color, false, alpha);
}

void stroke_round(float x, float y, float w, float h, float r, float line,
                  uint32_t color, float alpha)
{
    if (w <= 0 || h <= 0 || alpha <= 0.0f || line <= 0.0f) return;
    if (r > w * 0.5f) r = w * 0.5f;
    if (r > h * 0.5f) r = h * 0.5f;
    float ir = r - line > 0.0f ? r - line : 0.0f;
    int y0 = (int)floorf(y), y1 = (int)ceilf(y + h);
    for (int row = y0; row < y1; row++) {
        float cy = (float)row + 0.5f - y;
        if (cy < 0.0f || cy > h) continue;
        float outer = corner_inset(r, h, cy);
        if (cy < line || cy > h - line) {
            hspan(x + outer, x + w - outer, row, color, alpha);
            continue;
        }
        float inner = line + corner_inset(ir, h - 2.0f * line, cy - line);
        hspan(x + outer, x + inner, row, color, alpha);
        hspan(x + w - inner, x + w - outer, row, color, alpha);
    }
}

void ring(float cx, float cy, float r, float width, uint32_t color, float alpha)
{
    if (r <= 0.0f || alpha <= 0.0f) return;
    sr_ring(&canvas, cx, cy, r, width, color, alpha);
}

void glow(float cx, float cy, float r, uint32_t color, float alpha)
{
    for (int i = 4; i >= 1; i--) {
        float k = (float)i / 4.0f;
        fill_circle(cx, cy, r * k, color, alpha * 0.22f);
    }
}

void fill_round_gradient(float x, float y, float w, float h, float r,
                         uint32_t top, uint32_t bottom, float alpha)
{
    round_rows(x, y, w, h, r, top, bottom, true, alpha);
}

void panel_tinted(float x, float y, float w, float h, uint32_t top,
                  uint32_t bottom, float alpha)
{
    float r = 12.0f;
    rounded_rect(x + 3, y + 5, w, h, r, 0x000000, 0.30f * alpha);
    rounded_rect(x - 2, y - 2, w + 4, h + 4, r + 2, 0x0B1318, 0.80f * alpha);
    fill_round_gradient(x, y, w, h, r, top, bottom, 0.95f * alpha);
    rounded_rect(x + 6, y + 2, w - 12, 2, 1.0f, color_mix(top, 0xFFFFFF, 0.3f), 0.35f * alpha);
    stroke_round(x, y, w, h, r, 1.5f, GOLD, 0.28f * alpha);
}

void panel(float x, float y, float w, float h, float alpha)
{
    panel_tinted(x, y, w, h, 0x203B4C, 0x14232E, alpha);
}

void bar(float x, float y, float w, float h, float fraction, uint32_t color,
         uint32_t back, float alpha)
{
    fraction = clampf(fraction, 0.0f, 1.0f);
    rounded_rect(x, y, w, h, h * 0.5f, back, alpha);
    if (fraction > 0.0f) {
        float fw = w * fraction;
        if (fw < h) fw = h;
        rounded_rect(x, y, fw, h, h * 0.5f, color, alpha);
        rounded_rect(x + 2, y + 1.5f, fw - 4, h * 0.32f, h * 0.16f,
                     color_mix(color, 0xFFFFFF, 0.45f), alpha * 0.6f);
    }
}

/* ---- body text: the kit's bitmap faces ---------------------------------- */

static sr_font_id face(Font font)
{
    return font == FONT_SMALL ? SR_FONT_COMPACT_7X14 : SR_FONT_FIXED_8X16;
}

static int face_scale(Font font)
{
    return font == FONT_LARGE ? 2 : 1;
}

int line_height(Font font)
{
    switch (font) {
    case FONT_SMALL: return 16;
    case FONT_BODY: return 19;
    default: return 36;
    }
}

int text_width(const char *s, Font font)
{
    return sr_text_width_in(face(font), s ? s : "", face_scale(font));
}

void text(float x, float y, const char *s, uint32_t color, float alpha, Font font)
{
    if (!s || !*s || alpha <= 0.0f) return;
    sr_text_in(face(font), &canvas, roundf(x), roundf(y), s, color, alpha,
               face_scale(font));
}

void text_shadow(float x, float y, const char *s, uint32_t color, float alpha, Font font)
{
    float o = (float)face_scale(font);
    text(x + o, y + o, s, 0x000000, alpha * 0.65f, font);
    text(x, y, s, color, alpha, font);
}

void text_center(float cx, float y, const char *s, uint32_t color, float alpha, Font font)
{
    text(cx - (float)text_width(s, font) * 0.5f, y, s, color, alpha, font);
}

void text_center_shadow(float cx, float y, const char *s, uint32_t color, float alpha,
                        Font font)
{
    text_shadow(cx - (float)text_width(s, font) * 0.5f, y, s, color, alpha, font);
}

void text_right(float rx, float y, const char *s, uint32_t color, float alpha, Font font)
{
    text(rx - (float)text_width(s, font), y, s, color, alpha, font);
}

/* Word-wrap into lines no wider than w.  Draws when color != 0 or alpha > 0
 * and returns the number of lines used (capped at max_lines, the last line
 * gaining an ellipsis when text was cut). */
static int wrap_impl(float x, float y, float w, const char *s, uint32_t color,
                     float alpha, Font font, int max_lines, int align, bool draw)
{
    char line[256];
    int lines = 0;
    const char *p = s ? s : "";
    int lh = line_height(font);
    int cw = text_width("M", font);
    if (cw <= 0) cw = 8;
    int max_chars = (int)(w / (float)cw);
    if (max_chars < 4) max_chars = 4;
    if (max_chars > (int)sizeof line - 4) max_chars = (int)sizeof line - 4;

    while (*p && (max_lines <= 0 || lines < max_lines)) {
        while (*p == ' ') p++;
        if (!*p) break;
        int len = 0, last_space = -1;
        while (p[len] && p[len] != '\n' && len < max_chars) {
            if (p[len] == ' ') last_space = len;
            len++;
        }
        int take = len;
        if (p[len] && p[len] != '\n' && p[len] != ' ' && last_space > 0)
            take = last_space;
        memcpy(line, p, (size_t)take);
        line[take] = '\0';
        while (take > 0 && line[take - 1] == ' ') line[--take] = '\0';
        p += take;
        if (*p == '\n') p++;
        bool cut = max_lines > 0 && lines == max_lines - 1;
        if (cut) {
            const char *rest = p;
            while (*rest == ' ' || *rest == '\n') rest++;
            if (*rest) {
                while (take > 0 && take + 3 > max_chars) line[--take] = '\0';
                memcpy(line + take, "...", 4);
            }
        }
        if (draw) {
            float ly = y + (float)(lines * lh);
            if (align == 1)
                text_center(x + w * 0.5f, ly, line, color, alpha, font);
            else
                text(x, ly, line, color, alpha, font);
        }
        lines++;
    }
    return lines;
}

int text_wrapped(float x, float y, float w, const char *s, uint32_t color,
                 float alpha, Font font, int max_lines, int align)
{
    return wrap_impl(x, y, w, s, color, alpha, font, max_lines, align, true);
}

int text_wrap_count(float w, const char *s, Font font)
{
    return wrap_impl(0, 0, w, s, 0, 0.0f, font, 0, 0, false);
}

/* ---- images -------------------------------------------------------------- */

static void image_free(Image *image)
{
    free(image->px);
    memset(image, 0, sizeof *image);
}

static bool image_alloc(Image *image, int w, int h)
{
    memset(image, 0, sizeof *image);
    if (w <= 0 || h <= 0 || w > 8192 || h > 8192) return false;
    image->px = calloc((size_t)w * (size_t)h, sizeof(uint32_t));
    if (!image->px) return false;
    image->w = w;
    image->h = h;
    return true;
}

static void build_mips(Sprite *sprite)
{
    sprite->levels = 1;
    for (int l = 1; l < 4; l++) {
        const Image *src = &sprite->level[l - 1];
        int w = src->w / 2, h = src->h / 2;
        if (w < 8 || h < 8) break;
        Image *dst = &sprite->level[l];
        if (!image_alloc(dst, w, h)) break;
        for (int y = 0; y < h; y++)
            for (int x = 0; x < w; x++) {
                const uint32_t *a = &src->px[(2 * y) * src->w + 2 * x];
                const uint32_t *b = a + src->w;
                uint32_t q[4] = { a[0], a[1], b[0], b[1] };
                unsigned s[4] = { 0, 0, 0, 0 };
                for (int i = 0; i < 4; i++)
                    for (int c = 0; c < 4; c++)
                        s[c] += (q[i] >> (24 - 8 * c)) & 255u;
                dst->px[y * w + x] = ((s[0] + 2) / 4) << 24 | ((s[1] + 2) / 4) << 16 |
                                     ((s[2] + 2) / 4) << 8 | ((s[3] + 2) / 4);
            }
        sprite->levels = l + 1;
    }
}

static bool is_chroma(uint32_t c)
{
    int r = (c >> 16) & 255, g = (c >> 8) & 255, b = c & 255;
    return r > 215 && b > 215 && g < 90;
}

static uint32_t premul(int r, int g, int b, int a)
{
    r = r * a / 255; g = g * a / 255; b = b * a / 255;
    return (uint32_t)a << 24 | (uint32_t)r << 16 | (uint32_t)g << 8 | (uint32_t)b;
}

/* A magenta-keyed PPM becomes premultiplied RGBA.  Pixels touching the key
 * have the magenta fringe unmixed out of them and become partly clear. */
static bool load_keyed_ppm(Image *image, const char *path)
{
    sr_canvas src;
    if (!sr_load_ppm(&src, path)) return false;
    if (!image_alloc(image, src.w, src.h)) {
        sr_canvas_free(&src);
        return false;
    }
    for (int y = 0; y < src.h; y++)
        for (int x = 0; x < src.w; x++) {
            uint32_t c = src.px[y * src.w + x];
            if (is_chroma(c)) continue;
            int r = (c >> 16) & 255, g = (c >> 8) & 255, b = c & 255;
            bool edge = false;
            for (int dy = -1; dy <= 1 && !edge; dy++)
                for (int dx = -1; dx <= 1; dx++) {
                    int nx = x + dx, ny = y + dy;
                    if (nx < 0 || ny < 0 || nx >= src.w || ny >= src.h) continue;
                    if (is_chroma(src.px[ny * src.w + nx])) { edge = true; break; }
                }
            int a = 255;
            if (edge) {
                int m = (r < b ? r : b) - g;
                float t = clampf((float)(m - 40) / 200.0f, 0.0f, 0.85f);
                if (t > 0.0f) {
                    float k = 1.0f / (1.0f - t);
                    r = clampi((int)(((float)r - 255.0f * t) * k), 0, 255);
                    g = clampi((int)((float)g * k), 0, 255);
                    b = clampi((int)(((float)b - 255.0f * t) * k), 0, 255);
                }
                a = (int)(255.0f * (1.0f - t) * 0.85f);
            }
            image->px[y * src.w + x] = premul(r, g, b, a);
        }
    sr_canvas_free(&src);
    return true;
}

static bool load_png(Image *image, const char *path)
{
    kilix_asset_image png;
    memset(&png, 0, sizeof png);
    if (kilix_asset_image_load_png(&png, path, NULL) != KILIX_ASSET_OK)
        return false;
    bool ok = image_alloc(image, (int)png.width, (int)png.height);
    if (ok)
        for (uint32_t y = 0; y < png.height; y++) {
            const uint8_t *row = png.pixels + y * png.stride;
            for (uint32_t x = 0; x < png.width; x++)
                image->px[y * png.width + x] =
                    premul(row[4 * x], row[4 * x + 1], row[4 * x + 2], row[4 * x + 3]);
        }
    kilix_asset_image_clear(&png);
    return ok;
}

bool sprite_load(Sprite *sprite, const char *relative_path)
{
    memset(sprite, 0, sizeof *sprite);
    if (!relative_path) return false;
    const char *path = asset_path(relative_path);
    size_t n = strlen(relative_path);
    bool ok = n > 4 && !strcmp(relative_path + n - 4, ".png")
                  ? load_png(&sprite->level[0], path)
                  : load_keyed_ppm(&sprite->level[0], path);
    if (!ok) return false;
    build_mips(sprite);
    sprite->ok = true;
    return true;
}

void sprite_free(Sprite *sprite)
{
    for (int i = 0; i < 4; i++)
        image_free(&sprite->level[i]);
    memset(sprite, 0, sizeof *sprite);
}

static inline uint32_t texel(const Image *im, int x, int y)
{
    return im->px[y * im->w + x];
}

/* Bilinear sample of premultiplied pixels inside [x0, x1) columns. */
static inline void sample(const Image *im, float u, float v, int x0, int x1,
                          unsigned out[4])
{
    u -= 0.5f; v -= 0.5f;
    int iu = (int)floorf(u), iv = (int)floorf(v);
    float fu = u - (float)iu, fv = v - (float)iv;
    int ua = clampi(iu, x0, x1 - 1), ub = clampi(iu + 1, x0, x1 - 1);
    int va = clampi(iv, 0, im->h - 1), vb = clampi(iv + 1, 0, im->h - 1);
    uint32_t p00 = texel(im, ua, va), p10 = texel(im, ub, va);
    uint32_t p01 = texel(im, ua, vb), p11 = texel(im, ub, vb);
    int w00 = (int)((1.0f - fu) * (1.0f - fv) * 256.0f);
    int w10 = (int)(fu * (1.0f - fv) * 256.0f);
    int w01 = (int)((1.0f - fu) * fv * 256.0f);
    int w11 = 256 - w00 - w10 - w01;
    for (int c = 0; c < 4; c++) {
        int sh = 24 - 8 * c;
        out[c] = ((unsigned)(w00 * (int)((p00 >> sh) & 255u) + w10 * (int)((p10 >> sh) & 255u) +
                             w01 * (int)((p01 >> sh) & 255u) + w11 * (int)((p11 >> sh) & 255u)) + 128u) >> 8;
    }
}

typedef struct {
    uint32_t mul;            /* multiply colour (0xFFFFFF none) */
    uint32_t tint;           /* mix-toward colour */
    float tint_amount;
    float alpha;
} DrawStyle;

static void draw_image_region(const Sprite *sprite, float sx0, float sw,
                              float x, float y, float w, float h, bool flip,
                              const DrawStyle *style)
{
    if (!sprite->ok || w < 1.0f || h < 1.0f || style->alpha <= 0.0f) return;
    float ratio = sw / w;
    int level = 0;
    while (level + 1 < sprite->levels && ratio > 1.6f) {
        ratio *= 0.5f;
        level++;
    }
    const Image *im = &sprite->level[level];
    float scale = (float)im->w / (float)sprite->level[0].w;
    float rx0 = sx0 * scale, rw = sw * scale;
    int col0 = (int)floorf(rx0), col1 = (int)ceilf(rx0 + rw);
    col0 = clampi(col0, 0, im->w - 1);
    col1 = clampi(col1, col0 + 1, im->w);
    float vh = (float)im->h;
    int px0 = (int)floorf(x), py0 = (int)floorf(y);
    int px1 = (int)ceilf(x + w), py1 = (int)ceilf(y + h);
    if (px0 < canvas.clip_x0) px0 = canvas.clip_x0;
    if (py0 < canvas.clip_y0) py0 = canvas.clip_y0;
    if (px1 > canvas.clip_x1) px1 = canvas.clip_x1;
    if (py1 > canvas.clip_y1) py1 = canvas.clip_y1;
    unsigned ga = (unsigned)(clampf(style->alpha, 0.0f, 1.0f) * 256.0f);
    unsigned mr = (style->mul >> 16) & 255u, mg = (style->mul >> 8) & 255u,
             mb = style->mul & 255u;
    bool multiply = (style->mul & 0xFFFFFFu) != 0xFFFFFFu;
    unsigned tr = (style->tint >> 16) & 255u, tg = (style->tint >> 8) & 255u,
             tb = style->tint & 255u;
    int ta = (int)(clampf(style->tint_amount, 0.0f, 1.0f) * 256.0f);

    /* 16.16 fixed-point texture walk; bilinear in two packed lanes. */
    const int64_t one = 65536;
    int64_t du = (int64_t)((double)rw / (double)w * (double)one) * (flip ? -1 : 1);
    int64_t u_left = (int64_t)(((double)rx0 + ((double)px0 + 0.5 - (double)x) / (double)w *
                                (double)rw - 0.5) * (double)one);
    if (flip)
        u_left = (int64_t)(((double)rx0 + (1.0 - ((double)px0 + 0.5 - (double)x) / (double)w) *
                            (double)rw - 0.5) * (double)one);
    int umax = col1 - 1, vmax = im->h - 1;
    for (int py = py0; py < py1; py++) {
        int64_t vf = (int64_t)((((double)py + 0.5 - (double)y) / (double)h * (double)vh - 0.5) *
                               (double)one);
        int iv = (int)(vf >> 16);
        unsigned fv = (unsigned)((vf >> 8) & 255);
        if (vf < 0) { iv = 0; fv = 0; }
        int va = iv > vmax ? vmax : iv, vb = iv + 1 > vmax ? vmax : iv + 1;
        const uint32_t *row_a = im->px + (size_t)va * (size_t)im->w;
        const uint32_t *row_b = im->px + (size_t)vb * (size_t)im->w;
        uint32_t *dst = canvas.px + (size_t)py * (size_t)canvas.w;
        int64_t uf = u_left;
        for (int px = px0; px < px1; px++, uf += du) {
            int iu = (int)(uf >> 16);
            unsigned fu = (unsigned)((uf >> 8) & 255);
            if (iu < col0) { iu = col0; fu = 0; }
            int ua = iu > umax ? umax : iu, ub = iu + 1 > umax ? umax : iu + 1;
            uint32_t p00 = row_a[ua], p10 = row_a[ub], p01 = row_b[ua], p11 = row_b[ub];
            if (!((p00 | p10 | p01 | p11) >> 24)) continue;
            unsigned iu8 = 256u - fu, iv8 = 256u - fv;
            uint32_t rb0 = (((p00 & 0xFF00FFu) * iu8 + (p10 & 0xFF00FFu) * fu) >> 8) & 0xFF00FFu;
            uint32_t ag0 = ((((p00 >> 8) & 0xFF00FFu) * iu8 + ((p10 >> 8) & 0xFF00FFu) * fu) >> 8) & 0xFF00FFu;
            uint32_t rb1 = (((p01 & 0xFF00FFu) * iu8 + (p11 & 0xFF00FFu) * fu) >> 8) & 0xFF00FFu;
            uint32_t ag1 = ((((p01 >> 8) & 0xFF00FFu) * iu8 + ((p11 >> 8) & 0xFF00FFu) * fu) >> 8) & 0xFF00FFu;
            uint32_t rb = ((rb0 * iv8 + rb1 * fv) >> 8) & 0xFF00FFu;
            uint32_t ag = ((ag0 * iv8 + ag1 * fv) >> 8) & 0xFF00FFu;
            unsigned a = ag >> 16, r = rb >> 16, g = ag & 255u, bl = rb & 255u;
            if (a == 0) continue;
            if (multiply) {
                r = r * mr / 255u; g = g * mg / 255u; bl = bl * mb / 255u;
            }
            if (ta > 0) {
                r = (unsigned)((int)r + (((int)(tr * a / 255u) - (int)r) * ta >> 8));
                g = (unsigned)((int)g + (((int)(tg * a / 255u) - (int)g) * ta >> 8));
                bl = (unsigned)((int)bl + (((int)(tb * a / 255u) - (int)bl) * ta >> 8));
            }
            if (ga < 256) {
                a = a * ga >> 8; r = r * ga >> 8; g = g * ga >> 8; bl = bl * ga >> 8;
            }
            if (a > 255u) a = 255u;
            uint32_t d = dst[px];
            unsigned inv = 256u - a - (a >> 7);
            uint32_t drb = ((d & 0xFF00FFu) * inv >> 8) & 0xFF00FFu;
            uint32_t dg = ((d & 0x00FF00u) * inv >> 8) & 0x00FF00u;
            unsigned or_ = (drb >> 16) + r, og = (dg >> 8) + g, ob = (drb & 255u) + bl;
            if (or_ > 255u) or_ = 255u;
            if (og > 255u) og = 255u;
            if (ob > 255u) ob = 255u;
            dst[px] = 0xFF000000u | or_ << 16 | og << 8 | ob;
        }
    }
}

void sprite_draw(const Sprite *sprite, int frame, int frames, float x, float y,
                 float w, float h, bool flip, uint32_t tint, float tint_amount,
                 float alpha)
{
    if (!sprite->ok) return;
    if (frames < 1) frames = 1;
    float fw = (float)sprite->level[0].w / (float)frames;
    frame = clampi(frame, 0, frames - 1);
    DrawStyle style = { 0xFFFFFFu, tint, tint_amount, alpha };
    draw_image_region(sprite, fw * (float)frame, fw, x, y, w, h, flip, &style);
}

void sprite_draw_center(const Sprite *sprite, float cx, float cy, float size,
                        uint32_t tint, float tint_amount, float alpha)
{
    if (!sprite->ok) return;
    float aspect = (float)sprite->level[0].w / (float)sprite->level[0].h;
    float w = aspect >= 1.0f ? size : size * aspect;
    float h = aspect >= 1.0f ? size / aspect : size;
    sprite_draw(sprite, 0, 1, cx - w * 0.5f, cy - h * 0.5f, w, h, false, tint,
                tint_amount, alpha);
}

/* Backdrops are opaque and drawn every frame, so they are resampled to the
 * logical canvas once, at load. */
bool backdrop_load(Sprite *backdrop, const char *relative_path)
{
    Sprite raw;
    memset(backdrop, 0, sizeof *backdrop);
    if (!sprite_load(&raw, relative_path)) return false;
    if (!image_alloc(&backdrop->level[0], LW, LH)) {
        sprite_free(&raw);
        return false;
    }
    const Image *src = &raw.level[0];
    for (int y = 0; y < LH; y++) {
        float v = ((float)y + 0.5f) * (float)src->h / (float)LH;
        for (int x = 0; x < LW; x++) {
            float u = ((float)x + 0.5f) * (float)src->w / (float)LW;
            unsigned s[4];
            sample(src, u, v, 0, src->w, s);
            backdrop->level[0].px[y * LW + x] = 0xFF000000u | s[1] << 16 | s[2] << 8 | s[3];
        }
    }
    sprite_free(&raw);
    backdrop->levels = 1;
    backdrop->ok = true;
    return true;
}

static struct {
    const Sprite *source;
    float darken, amount, desat;
    uint32_t grade;
    uint32_t *px;
} graded;

void backdrop_draw(const Sprite *backdrop, float darken, uint32_t grade,
                   float grade_amount)
{
    backdrop_draw_ex(backdrop, darken, grade, grade_amount, 0.0f);
}

void backdrop_draw_ex(const Sprite *backdrop, float darken, uint32_t grade,
                      float grade_amount, float desaturate)
{
    if (!backdrop->ok) {
        fill_gradient(0, 0, LW, LH, 0x3A5F6E, 0xB0794A, 1.0f);
        return;
    }
    if (!graded.px)
        graded.px = malloc((size_t)LW * LH * sizeof(uint32_t));
    if (graded.px && graded.source == backdrop && graded.darken == darken &&
        graded.grade == grade && graded.amount == grade_amount &&
        graded.desat == desaturate) {
        memcpy(canvas.px, graded.px, (size_t)LW * LH * sizeof(uint32_t));
        return;
    }
    int keep = (int)((1.0f - clampf(darken, 0.0f, 1.0f)) * 256.0f);
    int gk = (int)(clampf(grade_amount, 0.0f, 1.0f) * 256.0f);
    int dk = (int)(clampf(desaturate, 0.0f, 1.0f) * 256.0f);
    int gr = (grade >> 16) & 255, gg = (grade >> 8) & 255, gb = grade & 255;
    int nr = (NIGHT >> 16) & 255, ng = (NIGHT >> 8) & 255, nb = NIGHT & 255;
    const uint32_t *src = backdrop->level[0].px;
    for (int i = 0; i < LW * LH; i++) {
        uint32_t c = src[i];
        int r = (c >> 16) & 255, g = (c >> 8) & 255, b = c & 255;
        if (dk) {
            int luma = (r * 77 + g * 150 + b * 29) >> 8;
            r += (luma - r) * dk >> 8;
            g += (luma - g) * dk >> 8;
            b += (luma - b) * dk >> 8;
        }
        if (gk) {
            /* multiply toward the grade colour, lifting the shadows a touch */
            r += ((r * gr / 255 + 12) - r) * gk >> 8;
            g += ((g * gg / 255 + 12) - g) * gk >> 8;
            b += ((b * gb / 255 + 12) - b) * gk >> 8;
        }
        r = nr + ((r - nr) * keep >> 8);
        g = ng + ((g - ng) * keep >> 8);
        b = nb + ((b - nb) * keep >> 8);
        canvas.px[i] = 0xFF000000u | (uint32_t)clampi(r, 0, 255) << 16 |
                       (uint32_t)clampi(g, 0, 255) << 8 | (uint32_t)clampi(b, 0, 255);
    }
    if (graded.px) {
        memcpy(graded.px, canvas.px, (size_t)LW * LH * sizeof(uint32_t));
        graded.source = backdrop;
        graded.darken = darken;
        graded.grade = grade;
        graded.amount = grade_amount;
        graded.desat = desaturate;
    }
}

void backdrop_forget(void)
{
    free(graded.px);
    memset(&graded, 0, sizeof graded);
}

/* ---- display face -------------------------------------------------------- */

#define DISPLAY_CELL_W 40
#define DISPLAY_CELL_H 56
static const char DISPLAY_ORDER[] =
    "ABCDEFGHIJKLMNOPQRSTUVWXYZabcdefghijklmnopqrstuvwxyz0123456789.,!?:'-/%+&;()";
#define DISPLAY_CELLS ((int)sizeof DISPLAY_ORDER - 1)

static Sprite display_glyph[DISPLAY_CELLS];
static int display_ink0[DISPLAY_CELLS], display_ink1[DISPLAY_CELLS];
static bool display_ok;

/* Glyphs drawn from the atlas; the rest of its punctuation is drawn by hand
 * below, and lowercase letters use the capitals. */
static bool display_from_atlas(char c)
{
    return (c >= 'A' && c <= 'Z') || (c >= '0' && c <= '9') ||
           c == '!' || c == '?' || c == ':' || c == '/' || c == '%' ||
           c == '+' || c == '&' || c == '(' || c == ')';
}

static int display_cell(char c)
{
    if (c >= 'a' && c <= 'z') c = (char)(c - 'a' + 'A');
    if (!display_from_atlas(c)) return -1;
    const char *f = strchr(DISPLAY_ORDER, c);
    return f ? (int)(f - DISPLAY_ORDER) : -1;
}

static void display_load(void)
{
    sr_canvas atlas;
    display_ok = false;
    if (!sr_load_ppm(&atlas, asset_path("font.ppm"))) return;
    if (atlas.h < DISPLAY_CELL_H || atlas.w < DISPLAY_CELLS * DISPLAY_CELL_W) {
        sr_canvas_free(&atlas);
        return;
    }
    for (int cell = 0; cell < DISPLAY_CELLS; cell++) {
        Sprite *g = &display_glyph[cell];
        memset(g, 0, sizeof *g);
        if (!display_from_atlas(DISPLAY_ORDER[cell])) continue;
        if (!image_alloc(&g->level[0], DISPLAY_CELL_W, DISPLAY_CELL_H)) continue;
        int ink0 = DISPLAY_CELL_W, ink1 = 0;
        for (int y = 0; y < DISPLAY_CELL_H; y++)
            for (int x = 0; x < DISPLAY_CELL_W; x++) {
                uint32_t c = atlas.px[y * atlas.w + cell * DISPLAY_CELL_W + x];
                int r = (c >> 16) & 255, gr = (c >> 8) & 255, b = c & 255;
                /* Unmix the magenta key from a grey glyph: p = t*M + (1-t)*v. */
                int m = ((r < b ? r : b) - gr);
                float t = clampf((float)m / 255.0f, 0.0f, 1.0f);
                if (t > 0.97f) continue;
                int lum = clampi((int)((float)gr / (1.0f - t)), 0, 255);
                int a = (int)(255.0f * (1.0f - t));
                g->level[0].px[y * DISPLAY_CELL_W + x] = premul(lum, lum, lum, a);
                if (a > 60) {
                    if (x < ink0) ink0 = x;
                    if (x + 1 > ink1) ink1 = x + 1;
                }
            }
        if (ink1 <= ink0) { ink0 = 4; ink1 = DISPLAY_CELL_W - 4; }
        display_ink0[cell] = ink0;
        display_ink1[cell] = ink1;
        build_mips(g);
        g->ok = true;
    }
    sr_canvas_free(&atlas);
    display_ok = true;
}

static void display_free(void)
{
    for (int i = 0; i < DISPLAY_CELLS; i++)
        sprite_free(&display_glyph[i]);
    display_ok = false;
}

/* Advance of one display character at the given cell height. */
static float display_advance(char c, float height)
{
    float k = height / (float)DISPLAY_CELL_H;
    float gap = height * 0.04f;
    int cell = display_cell(c);
    if (cell >= 0 && display_ok)
        return (float)(display_ink1[cell] - display_ink0[cell]) * k + gap;
    switch (c) {
    case ' ': return height * 0.30f;
    case '.': case ',': case '\'': return height * 0.22f + gap;
    case '-': return height * 0.40f + gap;
    case ';': return height * 0.22f + gap;
    default: return height * 0.55f + gap;
    }
}

int display_width(const char *s, float height)
{
    float w = 0.0f;
    for (const char *p = s ? s : ""; *p; p++)
        w += display_advance(*p, height);
    if (w > 0.0f) w -= height * 0.04f;
    return (int)ceilf(w);
}

float display_fit(const char *s, float height, float max_width)
{
    float w = (float)display_width(s, height);
    if (w <= max_width || w <= 0.0f) return height;
    return height * max_width / w;
}

/* Hand-drawn punctuation in the display face's style: a pale fill inside a
 * dark outline. */
static void display_punct(char c, float x, float y, float height, uint32_t color,
                          float alpha)
{
    float k = height / (float)DISPLAY_CELL_H;
    float ol = 2.4f * k + 0.6f;
    float base = y + 44.0f * k;
    float r = 4.6f * k + 0.8f;
    uint32_t dark = color_scale(color, 0.12f);
    float cx = x + height * 0.11f;
    switch (c) {
    case '.':
        fill_circle(cx, base - r, r + ol, dark, alpha);
        fill_circle(cx, base - r, r, color, alpha);
        break;
    case ',':
        fill_circle(cx, base - r, r + ol, dark, alpha);
        draw_line(cx + r * 0.4f, base - r, cx - r * 0.6f, base + r * 1.6f, r + ol, dark, alpha);
        fill_circle(cx, base - r, r, color, alpha);
        draw_line(cx + r * 0.4f, base - r, cx - r * 0.5f, base + r * 1.4f, r * 0.9f, color, alpha);
        break;
    case ';':
        display_punct(',', x, y, height, color, alpha);
        fill_circle(cx, y + 22.0f * k, r + ol, dark, alpha);
        fill_circle(cx, y + 22.0f * k, r, color, alpha);
        break;
    case '\'': {
        float top = y + 8.0f * k;
        draw_line(cx, top, cx - r * 0.3f, top + 12.0f * k, r * 1.3f + ol, dark, alpha);
        draw_line(cx, top, cx - r * 0.3f, top + 12.0f * k, r * 1.1f, color, alpha);
        break;
    }
    case '-': {
        float w = height * 0.40f;
        float my = y + 28.0f * k;
        rounded_rect(x - ol, my - r - ol, w + 2 * ol, 2 * (r + ol), r + ol, dark, alpha);
        rounded_rect(x, my - r, w, 2 * r, r, color, alpha);
        break;
    }
    default:
        break;
    }
}

void display(float x, float y, const char *s, uint32_t color, float alpha, float height)
{
    if (!s || alpha <= 0.0f || height < 4.0f) return;
    float k = height / (float)DISPLAY_CELL_H;
    float pen = x;
    for (const char *p = s; *p; p++) {
        int cell = display_cell(*p);
        if (cell >= 0 && display_ok && display_glyph[cell].ok) {
            DrawStyle style = { color, 0, 0.0f, alpha };
            float ink0 = (float)display_ink0[cell];
            float ink_w = (float)(display_ink1[cell] - display_ink0[cell]);
            draw_image_region(&display_glyph[cell], ink0, ink_w, pen, y,
                              ink_w * k, height, false, &style);
        } else if (*p != ' ') {
            if (display_ok || strchr(".,;'-", *p))
                display_punct(*p, pen, y, height, color, alpha);
            else {
                /* No atlas: fall back to the bitmap face, scaled. */
                char one[2] = { *p, 0 };
                int sc = clampi((int)(height / 16.0f + 0.5f), 1, 6);
                sr_text(&canvas, pen, y + (height - 16.0f * (float)sc) * 0.5f, one,
                        color, alpha, sc);
            }
        }
        pen += display_advance(*p, height);
    }
}

void display_center(float cx, float y, const char *s, uint32_t color, float alpha,
                    float height)
{
    display(cx - (float)display_width(s, height) * 0.5f, y, s, color, alpha, height);
}

/* ---- particles ----------------------------------------------------------- */

#define PARTICLE_MAX 320
typedef struct {
    ParticleKind kind;
    float x, y, vx, vy, life, max_life, size, spin;
    uint32_t color;
} Particle;

#define FLOATER_MAX 12
typedef struct {
    float x, y, life;
    float height;
    uint32_t color;
    char s[24];
} Floater;

static Particle particles[PARTICLE_MAX];
static int particle_count;
static Floater floaters[FLOATER_MAX];

static float frand(void)
{
    /* Presentation randomness: never touches the rules' RNG. */
    static uint32_t state = 0x9e3779b9u;
    state ^= state << 13; state ^= state >> 17; state ^= state << 5;
    return (float)(state & 0xFFFFFF) / (float)0x1000000;
}

void particles_spawn(ParticleKind kind, float x, float y, float vx, float vy,
                     float life, float size, uint32_t color)
{
    Particle *p;
    if (particle_count < PARTICLE_MAX)
        p = &particles[particle_count++];
    else
        p = &particles[(int)(frand() * PARTICLE_MAX) % PARTICLE_MAX];
    p->kind = kind; p->x = x; p->y = y; p->vx = vx; p->vy = vy;
    p->life = p->max_life = life > 0.01f ? life : 0.01f;
    p->size = size; p->color = color; p->spin = frand() * 6.28f;
}

void particles_burst(ParticleKind kind, float x, float y, int count, float speed,
                     float life, float size, uint32_t color)
{
    for (int i = 0; i < count; i++) {
        float a = frand() * 6.2831853f;
        float s = speed * (0.35f + 0.65f * frand());
        particles_spawn(kind, x, y, cosf(a) * s, sinf(a) * s - speed * 0.25f,
                        life * (0.6f + 0.4f * frand()), size * (0.6f + 0.6f * frand()),
                        color);
    }
}

void floater_spawn(float x, float y, const char *s, uint32_t color, float height)
{
    int slot = 0;
    for (int i = 0; i < FLOATER_MAX; i++)
        if (floaters[i].life <= 0.0f) { slot = i; break; }
    Floater *f = &floaters[slot];
    f->x = x; f->y = y; f->life = 1.0f; f->height = height; f->color = color;
    copy_text(f->s, sizeof f->s, s);
}

void particles_update(float dt)
{
    for (int i = 0; i < particle_count;) {
        Particle *p = &particles[i];
        p->life -= dt;
        if (p->life <= 0.0f) {
            particles[i] = particles[--particle_count];
            continue;
        }
        switch (p->kind) {
        case P_EMBER: p->vy -= 30.0f * dt; p->vx += sinf(p->spin + p->life * 4.0f) * 10.0f * dt; break;
        case P_SMOKE: p->vy -= 10.0f * dt; p->size += 14.0f * dt; break;
        case P_CONFETTI: p->vy += 160.0f * dt; p->vx *= 1.0f - 1.4f * dt; break;
        case P_PETAL: p->vy += 14.0f * dt; p->vx += sinf(p->spin + p->life * 2.0f) * 18.0f * dt; break;
        case P_RING: p->size += 220.0f * dt; break;
        default: p->vy += 260.0f * dt; break;
        }
        p->spin += dt * 5.0f;
        p->x += p->vx * dt;
        p->y += p->vy * dt;
        i++;
    }
    for (int i = 0; i < FLOATER_MAX; i++)
        if (floaters[i].life > 0.0f) {
            floaters[i].life -= dt * 0.9f;
            floaters[i].y -= 42.0f * dt;
        }
}

void particles_draw(void)
{
    for (int i = 0; i < particle_count; i++) {
        const Particle *p = &particles[i];
        float t = p->life / p->max_life;
        switch (p->kind) {
        case P_SPARK:
            draw_line(p->x, p->y, p->x - p->vx * 0.03f, p->y - p->vy * 0.03f,
                      p->size, p->color, t);
            break;
        case P_EMBER:
            fill_circle(p->x, p->y, p->size * 2.2f, p->color, 0.18f * t);
            fill_circle(p->x, p->y, p->size, color_mix(p->color, 0xFFF4C0, 0.5f), 0.9f * t);
            break;
        case P_SMOKE:
            fill_circle(p->x, p->y, p->size, p->color, 0.22f * t);
            break;
        case P_CONFETTI: {
            float w = p->size * (0.4f + 0.6f * fabsf(sinf(p->spin)));
            fill_rect(p->x - w * 0.5f, p->y - p->size * 0.3f, w, p->size * 0.6f,
                      p->color, clampf(t * 2.0f, 0.0f, 1.0f));
            break;
        }
        case P_PETAL:
            fill_ellipse(p->x, p->y, p->size, p->size * 0.55f * (0.4f + 0.6f * fabsf(cosf(p->spin))),
                         p->color, 0.85f * clampf(t * 3.0f, 0.0f, 1.0f));
            break;
        case P_RING:
            ring(p->x, p->y, p->size, 3.0f * t + 1.0f, p->color, 0.8f * t);
            break;
        }
    }
    for (int i = 0; i < FLOATER_MAX; i++) {
        const Floater *f = &floaters[i];
        if (f->life <= 0.0f) continue;
        float pop = f->life > 0.85f ? 1.0f + (f->life - 0.85f) * 2.4f : 1.0f;
        display_center(f->x, f->y, f->s, f->color, clampf(f->life * 2.2f, 0.0f, 1.0f),
                       f->height * pop);
    }
}

void particles_clear(void)
{
    particle_count = 0;
    memset(floaters, 0, sizeof floaters);
}

/* ---- hotspots ------------------------------------------------------------ */

void hot_reset(void)
{
    G.hot_count = 0;
}

void hot_add(float x, float y, float w, float h, int id)
{
    if (G.hot_count >= HOTSPOT_MAX) return;
    Hotspot *h_ = &G.hot[G.hot_count++];
    h_->x = (int)x; h_->y = (int)y; h_->w = (int)w; h_->h = (int)h; h_->id = id;
}

bool hot_hover(float x, float y, float w, float h)
{
    return G.mouse_x >= 0 && (float)G.mouse_x >= x && (float)G.mouse_x < x + w &&
           (float)G.mouse_y >= y && (float)G.mouse_y < y + h;
}

int render_hotspot_at(int lx, int ly)
{
    for (int i = G.hot_count - 1; i >= 0; i--) {
        const Hotspot *h = &G.hot[i];
        if (lx >= h->x && lx < h->x + h->w && ly >= h->y && ly < h->y + h->h)
            return h->id;
    }
    return 0;
}

/* ---- output -------------------------------------------------------------- */

#define TAP_MAX 8
typedef struct {
    int start, count;
    uint16_t w[TAP_MAX];        /* weights out of 256 */
} Taps;

static Taps *taps_x, *taps_y;

/* Tent-filter taps: bilinear when enlarging, a box-ish area average when
 * shrinking, so neither direction shimmers or blurs more than it must. */
static Taps *build_taps(int src, int dst, int shift)
{
    Taps *t = calloc((size_t)dst, sizeof *t);
    if (!t) return NULL;
    float scale = (float)src / (float)dst;
    float support = scale > 1.0f ? scale : 1.0f;
    for (int i = 0; i < dst; i++) {
        float center = ((float)i + 0.5f) * scale - 0.5f + (float)shift;
        int lo = (int)ceilf(center - support), hi = (int)floorf(center + support);
        if (hi - lo + 1 > TAP_MAX) {
            lo = (int)floorf(center) - TAP_MAX / 2 + 1;
            hi = lo + TAP_MAX - 1;
        }
        float folded[TAP_MAX] = { 0 };
        int start = clampi(lo, 0, src - 1), end = clampi(hi, 0, src - 1);
        float sum = 0.0f;
        for (int j = lo; j <= hi; j++) {
            float wgt = 1.0f - fabsf((float)j - center) / support;
            if (wgt <= 0.0f) continue;
            folded[clampi(j, 0, src - 1) - start] += wgt;
            sum += wgt;
        }
        if (sum <= 0.0f) { folded[clampi((int)lroundf(center), start, end) - start] = 1.0f; sum = 1.0f; }
        /* Trim zero-weight ends. */
        int first = 0, last = end - start;
        while (first < last && folded[first] * 256.0f / sum < 0.5f) first++;
        while (last > first && folded[last] * 256.0f / sum < 0.5f) last--;
        t[i].start = start + first;
        t[i].count = last - first + 1;
        int total = 0;
        for (int k = 0; k < t[i].count; k++) {
            t[i].w[k] = (uint16_t)(folded[first + k] / sum * 256.0f + 0.5f);
            total += t[i].w[k];
        }
        t[i].w[0] = (uint16_t)(t[i].w[0] + 256 - total);
    }
    return t;
}

static int taps_shift_x, taps_shift_y;

static void layout_output(void)
{
    dest_w = output_width;
    dest_h = dest_w * LH / LW;
    if (dest_h > output_height) {
        dest_h = output_height;
        dest_w = dest_h * LW / LH;
    }
    if (dest_w < 1) dest_w = 1;
    if (dest_h < 1) dest_h = 1;
    dest_x = (output_width - dest_w) / 2;
    dest_y = (output_height - dest_h) / 2;
    free(taps_x);
    free(taps_y);
    taps_x = build_taps(LW, dest_w, taps_shift_x);
    taps_y = build_taps(LH, dest_h, taps_shift_y);
}

bool gfx_init(int width, int height)
{
    if (!sr_canvas_init(&canvas, LW, LH)) return false;
    display_load();
    gfx_resize(width, height);
    return output != NULL && taps_x && taps_y;
}

void gfx_resize(int width, int height)
{
    if (width < 1 || height < 1) return;
    size_t bytes = (size_t)width * (size_t)height * 4u;
    uint8_t *resized = realloc(output, bytes);
    if (!resized) return;
    output = resized;
    output_width = width;
    output_height = height;
    G.W = width;
    G.H = height;
    layout_output();
    size_t need = (size_t)dest_w * LH;
    if (need > scratch_size) {
        uint32_t *s = realloc(scratch, need * sizeof *s);
        if (s) { scratch = s; scratch_size = need; }
    }
}

void gfx_shutdown(void)
{
    sr_canvas_free(&canvas);
    free(output); output = NULL;
    free(scratch); scratch = NULL; scratch_size = 0;
    free(taps_x); taps_x = NULL;
    free(taps_y); taps_y = NULL;
    display_free();
    particles_clear();
    backdrop_forget();
}

void gfx_set_shake(float x, float y)
{
    int sx = (int)lroundf(x), sy = (int)lroundf(y);
    if (sx == taps_shift_x && sy == taps_shift_y) return;
    taps_shift_x = sx;
    taps_shift_y = sy;
    if (output) layout_output();
}

static inline uint32_t blend_taps(const uint32_t *src, size_t stride, const Taps *t)
{
    const uint32_t *p = src + (size_t)t->start * stride;
    uint32_t rb = 0, g = 0;
    for (int k = 0; k < t->count; k++, p += stride) {
        uint32_t c = *p, w = t->w[k];
        rb += (c & 0x00FF00FFu) * w;
        g += (c & 0x0000FF00u) * w;
    }
    return ((rb >> 8) & 0x00FF00FFu) | ((g >> 8) & 0x0000FF00u);
}

static void horizontal_pass(const uint32_t *restrict src, uint32_t *restrict dst,
                            const Taps *restrict taps, int width)
{
    for (int x = 0; x < width; x++) {
        const Taps *t = &taps[x];
        if (t->count == 1) {
            dst[x] = src[t->start] & 0x00FFFFFFu;
            continue;
        }
        dst[x] = blend_taps(src, 1, t);
    }
}

/* RGBA bytes in memory order from 0x00RRGGBB. */
static inline uint32_t to_rgba(uint32_t c)
{
    uint32_t r = (c >> 16) & 255u, g = (c >> 8) & 255u, b = c & 255u;
    return r | g << 8 | b << 16 | 0xFF000000u;
}

void gfx_present(void)
{
    if (!output || !taps_x || !taps_y || !scratch) return;
    const int dw = dest_w, dh = dest_h, dx = dest_x, dy = dest_y;
    const int ow = output_width, oh = output_height;
    const Taps *restrict tx = taps_x;
    const Taps *restrict ty = taps_y;
    uint32_t *restrict tmp = scratch;
    const uint32_t *restrict src = canvas.px;
    uint32_t *restrict out = (uint32_t *)(void *)output;   /* malloc-aligned */
    for (int y = 0; y < LH; y++)
        horizontal_pass(src + (size_t)y * LW, tmp + (size_t)y * (size_t)dw, tx, dw);
    const uint32_t bar = to_rgba(0x0A1115u);
    for (int y = 0; y < oh; y++) {
        uint32_t *restrict line = out + (size_t)y * (size_t)ow;
        if (y < dy || y >= dy + dh) {
            for (int x = 0; x < ow; x++) line[x] = bar;
            continue;
        }
        for (int x = 0; x < dx; x++) line[x] = bar;
        for (int x = dx + dw; x < ow; x++) line[x] = bar;
        const Taps *t = &ty[y - dy];
        uint32_t *restrict dst = line + dx;
        if (t->count == 1) {
            const uint32_t *restrict row = tmp + (size_t)t->start * (size_t)dw;
            for (int x = 0; x < dw; x++) dst[x] = to_rgba(row[x]);
            continue;
        }
        const uint32_t *restrict base = tmp + (size_t)t->start * (size_t)dw;
        const int n = t->count;
        uint32_t w[TAP_MAX];
        for (int k = 0; k < n; k++) w[k] = t->w[k];
        for (int x = 0; x < dw; x++) {
            const uint32_t *p = base + x;
            uint32_t rb = 0, g = 0;
            for (int k = 0; k < n; k++, p += dw) {
                uint32_t c = *p;
                rb += (c & 0x00FF00FFu) * w[k];
                g += (c & 0x0000FF00u) * w[k];
            }
            dst[x] = to_rgba(((rb >> 8) & 0x00FF00FFu) | ((g >> 8) & 0x0000FF00u));
        }
    }
}

const uint8_t *gfx_output(void)
{
    return output;
}

bool gfx_dump(const char *path)
{
    if (!output) return false;
    FILE *f = fopen(path, "wb");
    if (!f) return false;
    fprintf(f, "P6\n%d %d\n255\n", output_width, output_height);
    bool ok = true;
    for (size_t i = 0; i < (size_t)output_width * (size_t)output_height && ok; i++)
        ok = fwrite(output + i * 4u, 1, 3, f) == 3;
    return fclose(f) == 0 && ok;
}

void gfx_logical_to_output(int lx, int ly, int *ox, int *oy)
{
    *ox = dest_x + lx * dest_w / LW;
    *oy = dest_y + ly * dest_h / LH;
}

bool gfx_output_to_logical(int ox, int oy, int *lx, int *ly)
{
    if (dest_w <= 0 || dest_h <= 0) return false;
    int x = (ox - dest_x) * LW / dest_w;
    int y = (oy - dest_y) * LH / dest_h;
    if (x < 0 || y < 0 || x >= LW || y >= LH) return false;
    *lx = x;
    *ly = y;
    return true;
}


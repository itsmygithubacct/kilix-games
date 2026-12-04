#include "joustix.h"
#include "soft_raster.h"

#include <ctype.h>
#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

static uint8_t *fb;
static sr_canvas canvas;
static int W, H;
static float scale_px, origin_x, origin_y, shake_x, shake_y;
static int clip_x0, clip_y0, clip_x1, clip_y1;
static Bitmap cover_img, wings_img, specialists_img;
static Bitmap stage_img, gameover_img, rider_img[3], props_img, platform_img;

typedef struct { int x, y, w, h; bool ok; } SpriteBounds;
enum { RIDER_ATLAS_COLS = 2, RIDER_ATLAS_ROWS = 4, RIDER_POSES = 8 };
static SpriteBounds wing_bounds[4], specialist_bounds[2], rider_bounds[3][RIDER_POSES], prop_bounds[4], platform_bounds;

typedef struct { char c; uint8_t row[7]; } Glyph;

/* Compact original 5x7 terminal-game font. */
static const Glyph glyphs[] = {
    {'A',{14,17,17,31,17,17,17}}, {'B',{30,17,17,30,17,17,30}},
    {'C',{14,17,16,16,16,17,14}}, {'D',{30,17,17,17,17,17,30}},
    {'E',{31,16,16,30,16,16,31}}, {'F',{31,16,16,30,16,16,16}},
    {'G',{14,17,16,23,17,17,15}}, {'H',{17,17,17,31,17,17,17}},
    {'I',{31,4,4,4,4,4,31}},      {'J',{7,2,2,2,18,18,12}},
    {'K',{17,18,20,24,20,18,17}}, {'L',{16,16,16,16,16,16,31}},
    {'M',{17,27,21,21,17,17,17}}, {'N',{17,25,21,19,17,17,17}},
    {'O',{14,17,17,17,17,17,14}}, {'P',{30,17,17,30,16,16,16}},
    {'Q',{14,17,17,17,21,18,13}}, {'R',{30,17,17,30,20,18,17}},
    {'S',{15,16,16,14,1,1,30}},   {'T',{31,4,4,4,4,4,4}},
    {'U',{17,17,17,17,17,17,14}}, {'V',{17,17,17,17,17,10,4}},
    {'W',{17,17,17,21,21,21,10}}, {'X',{17,17,10,4,10,17,17}},
    {'Y',{17,17,10,4,4,4,4}},     {'Z',{31,1,2,4,8,16,31}},
    {'0',{14,17,19,21,25,17,14}}, {'1',{4,12,4,4,4,4,14}},
    {'2',{14,17,1,2,4,8,31}},     {'3',{30,1,1,14,1,1,30}},
    {'4',{2,6,10,18,31,2,2}},     {'5',{31,16,16,30,1,1,30}},
    {'6',{14,16,16,30,17,17,14}}, {'7',{31,1,2,4,8,8,8}},
    {'8',{14,17,17,14,17,17,14}}, {'9',{14,17,17,15,1,1,14}},
    {'!',{4,4,4,4,4,0,4}},        {'?',{14,17,1,2,4,0,4}},
    {'.',{0,0,0,0,0,0,4}},        {',',{0,0,0,0,0,4,8}},
    {':',{0,4,0,0,4,0,0}},        {'-',{0,0,0,31,0,0,0}},
    {'/',{1,2,2,4,8,8,16}},       {'<',{2,4,8,16,8,4,2}},
    {'>',{8,4,2,1,2,4,8}},        {'+',{0,4,4,31,4,4,0}},
    {'=',{0,31,0,31,0,0,0}},      {'(',{2,4,8,8,8,4,2}},
    {')',{8,4,2,2,2,4,8}},        {'\'',{4,4,2,0,0,0,0}},
};

uint8_t *render_fb(void)
{
    if (fb != NULL)
        (void)sr_pack_rgba(&canvas, fb, (size_t)W * (size_t)H * 4u);
    return fb;
}

static float sx(float x) { return origin_x + shake_x + x * scale_px; }
static float sy(float y) { return origin_y + shake_y + y * scale_px; }

static void px_blend(int x, int y, uint32_t rgb, float a)
{
    sr_blend(&canvas, x, y, rgb, a);
}

static void px_set(int x, int y, uint32_t rgb)
{
    sr_px(&canvas, x, y, rgb);
}

static void rect_px(int x, int y, int w, int h, uint32_t rgb, float a)
{
    sr_fill_rect(&canvas, (float)x, (float)y, (float)w, (float)h, rgb, a);
}

static void circle_px(float cx, float cy, float r, uint32_t rgb, float a)
{
    sr_fill_circle(&canvas, cx, cy, r, rgb, a);
}

static void line_px(float x0, float y0, float x1, float y1, float width,
                    uint32_t rgb, float a)
{
    sr_line(&canvas, x0, y0, x1, y1, width, rgb, a, 0, 0);
}

static void rect_l(float x, float y, float w, float h, uint32_t c, float a)
{
    rect_px((int)sx(x), (int)sy(y), (int)ceilf(w * scale_px),
            (int)ceilf(h * scale_px), c, a);
}

static void circle_l(float x, float y, float r, uint32_t c, float a)
{
    circle_px(sx(x), sy(y), r * scale_px, c, a);
}

static void line_l(float x0, float y0, float x1, float y1, float width,
                   uint32_t c, float a)
{
    line_px(sx(x0), sy(y0), sx(x1), sy(y1), width * scale_px, c, a);
}

static const uint8_t *glyph_for(char c)
{
    static const uint8_t blank[7] = {0};
    c = (char)toupper((unsigned char)c);
    for (size_t i = 0; i < sizeof glyphs / sizeof glyphs[0]; i++)
        if (glyphs[i].c == c) return glyphs[i].row;
    return blank;
}

static int text_width_px(const char *s, int size) { return (int)strlen(s) * 6 * size; }

static void text_px(int x, int y, const char *s, uint32_t c, float a, int size)
{
    for (; *s; s++, x += 6 * size) {
        const uint8_t *rows = glyph_for(*s);
        for (int gy = 0; gy < 7; gy++)
            for (int gx = 0; gx < 5; gx++)
                if (rows[gy] & (1u << (4 - gx)))
                    rect_px(x + gx * size, y + gy * size, size, size, c, a);
    }
}

static void text_l(float x, float y, const char *s, uint32_t c, float a, float mult)
{
    int size = (int)fmaxf(1.0f, floorf(scale_px * mult + 0.25f));
    text_px((int)sx(x), (int)sy(y), s, c, a, size);
}

static void text_center_l(float x, float y, const char *s, uint32_t c, float a,
                          float mult)
{
    int size = (int)fmaxf(1.0f, floorf(scale_px * mult + 0.25f));
    text_px((int)sx(x) - text_width_px(s, size) / 2, (int)sy(y), s, c, a, size);
}

static Bitmap load_ppm(const char *path)
{
    Bitmap image = {0};
    sr_canvas loaded;
    if (!sr_load_ppm(&loaded, path)) return image;
    if (loaded.w > 4096 || loaded.h > 4096) {
        sr_canvas_free(&loaded);
        return image;
    }
    image.w = loaded.w;
    image.h = loaded.h;
    image.px = loaded.px;
    image.ok = true;
    return image;
}

static void free_bitmap(Bitmap *image)
{
    free(image->px);
    memset(image, 0, sizeof *image);
}

static bool key_magenta(uint32_t rgb)
{
    int r = (rgb >> 16) & 255, g = (rgb >> 8) & 255, b = rgb & 255;
    /* Include the bright antialiased fringe around the generated key while
     * preserving the darker violet/cyan palette inside the Shadow Lord. */
    return r > 135 && b > 150 && g < 100;
}

static SpriteBounds find_bounds(const Bitmap *image, int cols, int rows,
                                int col, int row)
{
    SpriteBounds out = {0};
    if (!image->ok || col < 0 || row < 0 || col >= cols || row >= rows) return out;
    int cell_w = image->w / cols, cell_h = image->h / rows;
    int min_x = cell_w, min_y = cell_h, max_x = -1, max_y = -1;
    int source_x = col * cell_w, source_y = row * cell_h;
    for (int y = 0; y < cell_h; y++)
        for (int x = 0; x < cell_w; x++) {
            uint32_t rgb = image->px[(source_y + y) * image->w + source_x + x];
            if (key_magenta(rgb)) continue;
            if (x < min_x) min_x = x;
            if (x > max_x) max_x = x;
            if (y < min_y) min_y = y;
            if (y > max_y) max_y = y;
        }
    if (max_x < min_x || max_y < min_y) return out;
    out.x = source_x + min_x;
    out.y = source_y + min_y;
    out.w = max_x - min_x + 1;
    out.h = max_y - min_y + 1;
    out.ok = true;
    return out;
}

static void cache_sprite_bounds(void)
{
    for (int set = 0; set < 3; set++)
        for (int cell = 0; cell < RIDER_POSES; cell++)
            rider_bounds[set][cell] = find_bounds(&rider_img[set],
                                                   RIDER_ATLAS_COLS,
                                                   RIDER_ATLAS_ROWS,
                                                   cell & 1, cell >> 1);
    for (int cell = 0; cell < 4; cell++)
        prop_bounds[cell] = find_bounds(&props_img, 2, 2, cell & 1, cell >> 1);
    for (int i = 0; i < 4; i++)
        wing_bounds[i] = find_bounds(&wings_img, 2, 2, i % 2, i / 2);
    for (int i = 0; i < 2; i++)
        specialist_bounds[i] = find_bounds(&specialists_img, 2, 1, i, 0);
    platform_bounds = find_bounds(&platform_img, 1, 1, 0, 0);
}

static void build_wing_map(int index);

static void draw_background(const Bitmap *image)
{
    if (!image->ok) return;
    int x0 = (int)sx(0), y0 = (int)sy(0);
    int width = (int)ceilf(LOGICAL_W * scale_px);
    int height = (int)ceilf(LOGICAL_H * scale_px);
    for (int dy = 0; dy < height; dy++) {
        int source_y = dy * image->h / height;
        for (int dx = 0; dx < width; dx++) {
            int source_x = dx * image->w / width;
            px_set(x0 + dx, y0 + dy, image->px[source_y * image->w + source_x]);
        }
    }
}

static void draw_sprite(const Bitmap *image, SpriteBounds bounds,
                        float center_x, float center_y, float max_w, float max_h,
                        float alpha, bool flip, bool bottom_anchor)
{
    if (!image->ok || !bounds.ok) return;
    float draw_w = max_w, draw_h = draw_w * bounds.h / bounds.w;
    if (draw_h > max_h) { draw_h = max_h; draw_w = draw_h * bounds.w / bounds.h; }
    int width = (int)fmaxf(1, roundf(draw_w * scale_px));
    int height = (int)fmaxf(1, roundf(draw_h * scale_px));
    int x0 = (int)roundf(sx(center_x) - width * .5f);
    int y0 = bottom_anchor ? (int)roundf(sy(center_y) - height)
                           : (int)roundf(sy(center_y) - height * .5f);
    for (int dy = 0; dy < height; dy++) {
        int source_y = bounds.y + dy * bounds.h / height;
        for (int dx = 0; dx < width; dx++) {
            int sample_x = flip ? width - 1 - dx : dx;
            int source_x = bounds.x + sample_x * bounds.w / width;
            uint32_t rgb = image->px[source_y * image->w + source_x];
            if (!key_magenta(rgb)) px_blend(x0 + dx, y0 + dy, rgb, alpha);
        }
    }
}

static void draw_stretched_keyed(const Bitmap *image, SpriteBounds bounds,
                                 float x, float y, float width_l, float height_l)
{
    if (!image->ok || !bounds.ok) return;
    int width = (int)fmaxf(1, roundf(width_l * scale_px));
    int height = (int)fmaxf(1, roundf(height_l * scale_px));
    int x0 = (int)roundf(sx(x)), y0 = (int)roundf(sy(y));
    for (int dy = 0; dy < height; dy++) {
        int source_y = bounds.y + dy * bounds.h / height;
        for (int dx = 0; dx < width; dx++) {
            int source_x = bounds.x + dx * bounds.w / width;
            uint32_t rgb = image->px[source_y * image->w + source_x];
            if (!key_magenta(rgb)) px_blend(x0 + dx, y0 + dy, rgb, 1);
        }
    }
}

static void draw_platform(const Platform *p)
{
    draw_stretched_keyed(&platform_img, platform_bounds,
                         p->x, p->y - .7f, p->w, 9.2f);
}

/* ---- Procedural motion: specialist wings and the lava sea ------------------
 *
 * The specialist sheet holds one still pose per insect. Their pale wing
 * membranes are found once at load time (connected pale regions on the
 * insect's back half, plus the dark outline around them) so the wings can be
 * beaten about their roots while the body bobs, pitches into an attack dive
 * and squashes through a turn. Everything is a function of G.scene_time and
 * the rider state, so render fixtures stay deterministic. */

enum { MAX_WINGS = 2 };
typedef struct {
    uint8_t *label;              /* bounds.w * bounds.h; 0 body, 1..2 wing */
    int count;
    float root_u[MAX_WINGS], root_v[MAX_WINGS];
} WingMap;
static WingMap wing_maps[2];
static int seen_dir[MAX_ENEMIES];
static float turn_start[MAX_ENEMIES], last_seen[MAX_ENEMIES];

static bool pale_membrane(uint32_t rgb)
{
    int r = (rgb >> 16) & 255, g = (rgb >> 8) & 255, b = rgb & 255;
    return !key_magenta(rgb) && r > 150 && g > 130 && b > 90 && r - b < 120;
}

static bool dark_outline(uint32_t rgb)
{
    int r = (rgb >> 16) & 255, g = (rgb >> 8) & 255, b = rgb & 255;
    return !key_magenta(rgb) && r * 3 + g * 6 + b < 800;
}

static void free_wing_maps(void)
{
    for (int i = 0; i < 2; i++) {
        free(wing_maps[i].label);
        memset(&wing_maps[i], 0, sizeof wing_maps[i]);
    }
}

static void build_wing_map(int index)
{
    WingMap *map = &wing_maps[index];
    SpriteBounds b = specialist_bounds[index];
    free(map->label);
    memset(map, 0, sizeof *map);
    if (!specialists_img.ok || !b.ok) return;
    int n = b.w * b.h, cell_w = specialists_img.w / 2;
    int *comp = calloc((size_t)n, sizeof *comp);
    int *stack = malloc((size_t)n * sizeof *stack);
    map->label = calloc((size_t)n, 1);
    if (!comp || !stack || !map->label) {
        free(comp); free(stack); free(map->label); map->label = NULL;
        return;
    }
#define SPEC_PX(u, v) specialists_img.px[(b.y + (v)) * specialists_img.w + b.x + (u)]
    int best_id[MAX_WINGS] = {0}, best_area[MAX_WINGS] = {0}, next_id = 0;
    for (int start = 0; start < n; start++) {
        if (comp[start] || !pale_membrane(SPEC_PX(start % b.w, start / b.w))) continue;
        int id = ++next_id, top = 0, area = 0;
        double sum_x = 0;
        comp[start] = id;
        stack[top++] = start;
        while (top) {
            int at = stack[--top], u = at % b.w, v = at / b.w;
            area++;
            sum_x += b.x + u - index * cell_w;
            const int du[4] = { 1, -1, 0, 0 }, dv[4] = { 0, 0, 1, -1 };
            for (int k = 0; k < 4; k++) {
                int nu = u + du[k], nv = v + dv[k];
                if (nu < 0 || nv < 0 || nu >= b.w || nv >= b.h) continue;
                int next = nv * b.w + nu;
                if (!comp[next] && pale_membrane(SPEC_PX(nu, nv))) {
                    comp[next] = id;
                    stack[top++] = next;
                }
            }
        }
        /* Wings are the large pale areas on the back half of the insect;
         * stripes and shield markings are smaller or sit further forward. */
        if (area * 77 < cell_w * specialists_img.h || sum_x / area > cell_w * .45) continue;
        for (int slot = 0; slot < MAX_WINGS; slot++)
            if (area > best_area[slot]) {
                for (int move = MAX_WINGS - 1; move > slot; move--) {
                    best_area[move] = best_area[move - 1];
                    best_id[move] = best_id[move - 1];
                }
                best_area[slot] = area;
                best_id[slot] = id;
                break;
            }
    }
    for (int i = 0; i < n; i++)
        for (int w = 0; w < MAX_WINGS; w++)
            if (best_id[w] && comp[i] == best_id[w]) map->label[i] = (uint8_t)(w + 1);
    /* Take the inked outline (two pixels) with each membrane. */
    for (int pass = 0; pass < 2; pass++) {
        for (int i = 0; i < n; i++) comp[i] = map->label[i];
        for (int v = 0; v < b.h; v++)
            for (int u = 0; u < b.w; u++) {
                int i = v * b.w + u;
                if (comp[i] || !dark_outline(SPEC_PX(u, v))) continue;
                for (int k = 0; k < 4 && !map->label[i]; k++) {
                    int nu = u + (k == 0) - (k == 1), nv = v + (k == 2) - (k == 3);
                    if (nu >= 0 && nv >= 0 && nu < b.w && nv < b.h && comp[nv * b.w + nu])
                        map->label[i] = (uint8_t)comp[nv * b.w + nu];
                }
            }
    }
#undef SPEC_PX
    for (int w = 0; w < MAX_WINGS; w++) {
        if (!best_id[w]) continue;
        int max_u = -1;
        for (int i = 0; i < n; i++)
            if (map->label[i] == w + 1 && i % b.w > max_u) max_u = i % b.w;
        double sum_v = 0;
        int count = 0;
        for (int i = 0; i < n; i++)
            if (map->label[i] == w + 1 && i % b.w >= max_u - 4) { sum_v += i / b.w; count++; }
        map->root_u[w] = (float)max_u;
        map->root_v[w] = count ? (float)(sum_v / count) : b.h * .5f;
        map->count = w + 1;
    }
    free(comp);
    free(stack);
}

/* Wing beat as a vertical scale about the wing root: 1 is the painted
 * pose, negative values fold the membrane below the root on the downstroke. */
static float wing_scale(float phase) { return .28f + .82f * cosf(phase); }

static void draw_specialist(const Rider *r, int type, int slot)
{
    int index = type - EN_DART;
    SpriteBounds b = specialist_bounds[index];
    const WingMap *map = &wing_maps[index];
    if (!specialists_img.ok || !b.ok) return;
    float dw = 24.8f, dh = dw * b.h / b.w;
    if (dh > 16.8f) { dh = 16.8f; dw = dh * b.w / b.h; }

    float now = G.scene_time, t = now + slot * .37f;
    int facing = r->dir < 0 ? -1 : 1;
    if (slot >= 0 && slot < MAX_ENEMIES) {
        if (seen_dir[slot] != facing) {
            /* only animate a turn the player could have watched */
            turn_start[slot] = seen_dir[slot] && now - last_seen[slot] < .25f ? now : -10;
            seen_dir[slot] = facing;
        }
        last_seen[slot] = now;
    }
    float turn = slot >= 0 && slot < MAX_ENEMIES ? (now - turn_start[slot]) / .22f : 1;
    float xscale = turn < 1 ? facing * -cosf(turn * 3.14159265f) : (float)facing;
    if (fabsf(xscale) < .07f) xscale = xscale < 0 ? -.07f : .07f;

    bool airborne = !r->on_platform;
    bool attack = type == EN_DART && r->vy > 40;
    float beat = (type == EN_DART ? 10.5f : 7.0f) * (r->flap_anim > 0 || attack ? 1.45f : 1);
    float phase = t * beat * 6.2831853f;
    float bob = airborne ? sinf(t * 10.7f) * 1.1f + sinf(t * 3.1f) * .5f : 0;
    float pitch = clampf(r->vy * .0055f, -.30f, .42f);
    float lunge = 1;
    if (attack) { pitch = .62f; lunge = 1.10f; }
    float angle = pitch * (xscale < 0 ? -1 : 1);
    float ca = cosf(angle), sa = sinf(angle);
    float cx = r->x + 9, cy = r->y + 13 - dh * .5f + bob;

    float s[MAX_WINGS], ghost[MAX_WINGS];
    for (int w = 0; w < MAX_WINGS; w++) {
        s[w] = airborne ? wing_scale(phase + w * .55f) : .92f + .06f * sinf(t * 3 + w);
        ghost[w] = airborne ? wing_scale(phase + w * .55f + 2.1f) : 9;
    }

    if (attack) {   /* speed streaks trailing up and behind the dive */
        for (int i = 0; i < 4; i++) {
            float off = (i - 1.5f) * 3.2f, len = 9 + 3 * sinf(t * 17 + i);
            float x0 = cx - facing * 7 + off * .3f, y0 = cy - 4 + off;
            line_l(x0, y0, x0 - facing * len * .8f, y0 - len * .6f, .35f, 0xffe2c4, .45f);
        }
    }

    float radius = .5f * sqrtf(dw * dw + dh * dh) * lunge + dh * .55f;
    int x0 = (int)floorf(sx(cx - radius)), x1 = (int)ceilf(sx(cx + radius));
    int y0 = (int)floorf(sy(cy - radius)), y1 = (int)ceilf(sy(cy + radius));
    float inv = 1.0f / scale_px;
    for (int y = y0; y <= y1; y++) {
        for (int x = x0; x <= x1; x++) {
            float qx = (x + .5f - origin_x - shake_x) * inv - cx;
            float qy = (y + .5f - origin_y - shake_y) * inv - cy;
            float px = (ca * qx + sa * qy) / (xscale * lunge);
            float py = -sa * qx + ca * qy;
            float u = (px / dw + .5f) * b.w, v = (py / dh + .5f) * b.h;
            int iu = (int)floorf(u), iv = (int)floorf(v);
            if (iu >= 0 && iv >= 0 && iu < b.w && iv < b.h) {
                uint32_t rgb = specialists_img.px[(b.y + iv) * specialists_img.w + b.x + iu];
                bool wing = map->label && map->label[iv * b.w + iu];
                if (!wing && !key_magenta(rgb)) { px_blend(x, y, rgb, 1); continue; }
            }
            if (!map->label) continue;
            bool drawn = false;
            for (int pass = 0; pass < 2 && !drawn; pass++)
                for (int w = 0; w < map->count && !drawn; w++) {
                    float k = pass ? ghost[w] : s[w];
                    if (fabsf(k) < .12f || k > 8) continue;
                    float wv = map->root_v[w] + (v - map->root_v[w]) / k;
                    float wu = map->root_u[w] + (u - map->root_u[w]) / (.86f + .14f * fabsf(k));
                    int su = (int)floorf(wu), svv = (int)floorf(wv);
                    if (su < 0 || svv < 0 || su >= b.w || svv >= b.h ||
                        map->label[svv * b.w + su] != w + 1) continue;
                    uint32_t rgb = specialists_img.px[(b.y + svv) * specialists_img.w + b.x + su];
                    /* the downstroke shows the shaded underside */
                    if (k < 0) rgb = sr_scale_rgb(rgb, .78f);
                    px_blend(x, y, rgb, pass ? .26f : .93f);
                    drawn = true;
                }
        }
    }
}

/* ---- The lava sea ---------------------------------------------------------- */

static inline float clamp_fast(float v, float lo, float hi)
{
    return v < lo ? lo : v > hi ? hi : v;
}

static float hash01(uint32_t i)
{
    i = i * 2654435761u + 0x9e3779b9u;
    i ^= i >> 15; i *= 2246822519u; i ^= i >> 13; i *= 3266489917u; i ^= i >> 16;
    return (i & 0xffffu) / 65535.0f;
}

static float smooth01(float a, float b, float x)
{
    float t = clamp_fast((x - a) / (b - a), 0, 1);
    return t * t * (3 - 2 * t);
}

static float lava_wrap_dx(float a, float b)
{
    float d = a - b;
    if (d > LOGICAL_W * .5f) d -= LOGICAL_W;
    if (d < -LOGICAL_W * .5f) d += LOGICAL_W;
    return d;
}

/* How strongly the creature is rising (0..1) and the vent warning/eruption. */
static float troll_rise(void)
{
    float t = G.lava_troll_phase;
    if (t <= 0) return 0;
    return t < 1.0f ? t : t < 1.75f ? 1.0f : fmaxf(0, (2.8f - t) / 1.05f);
}

static bool vents_running(void) { return G.wave >= 3 || G.mode == DUEL; }

static float vent_warning(void)
{
    if (!vents_running() || G.vent_clock < 4.5f || G.vent_clock >= 6) return 0;
    return (G.vent_clock - 4.5f) / 1.5f;
}

static bool vent_live(void)
{
    return vents_running() && G.vent_clock >= 6 && G.vent_clock < 7;
}

/* A slow bright swell that rolls along the sea every few seconds. */
static float surge_band(float x)
{
    float t = G.scene_time, cycle = 7.3f;
    float age = fmodf(t, cycle);
    float head = -60 + age * 62;
    float d = lava_wrap_dx(x, fmodf(head + 640, LOGICAL_W));
    return age < 6.4f ? expf(-d * d / 300.0f) * sinf(age / 6.4f * 3.14159f) : 0;
}

/* Extra heat where something is breaking the surface. */
static float lava_heat(float x)
{
    float heat = surge_band(x) * .8f;
    float rise = troll_rise();
    if (rise > 0) {
        float d = lava_wrap_dx(x, G.lava_troll_x);
        heat += rise * expf(-d * d / 160.0f) * 1.3f;
    }
    float warn = vent_warning();
    if (warn > 0 || vent_live()) {
        float d = x - G.vent_x;
        heat += (vent_live() ? 1.4f : warn) * expf(-d * d / 90.0f);
    }
    return heat;
}

static float lava_surface(float x)
{
    float t = G.scene_time;
    float y = LAVA_TOP + sinf(x * .15f + t * 3.2f) * 1.1f + sinf(x * .37f - t * 2.3f) * .55f +
              sinf(x * .061f + t * .9f) * .8f;
    return y - lava_heat(x) * 2.2f;
}

static uint32_t lava_lut[256];

static uint32_t lava_color(float temp)
{
    static const float stop[] = { 0, .22f, .42f, .6f, .76f, .9f, 1.0f };
    static const uint32_t col[] = { 0x1c0604, 0x5e1206, 0xb3280b, 0xea5a12,
                                    0xff9a26, 0xffd65e, 0xfff4cc };
    if (!lava_lut[255]) {
        for (int i = 0; i < 256; i++) {
            float v = i / 255.0f;
            int k = 1;
            while (k < 6 && v > stop[k]) k++;
            lava_lut[i] = sr_mix(col[k - 1], col[k], (v - stop[k - 1]) / (stop[k] - stop[k - 1]));
        }
    }
    int index = (int)(clamp_fast(temp, 0, 1) * 255.0f + .5f);
    return lava_lut[index];
}

/* Per-frame caches: surface height and heat for every screen column, and the
 * sea's temperature field sampled once per logical pixel (bilinearly
 * upsampled when drawn), so the effect costs little at any window size. */
enum { SEA_COLS = 322, SEA_ROWS = 20 };
static float sea_temp[SEA_ROWS][SEA_COLS];
static float *column_surface, *column_heat;
static float grid_heat[SEA_COLS], grid_surface[SEA_COLS];
static int column_count;

static bool prepare_lava_columns(void)
{
    if (column_count != canvas.w) {
        float *surface = realloc(column_surface, (size_t)canvas.w * sizeof *surface);
        if (surface) column_surface = surface;
        float *heat = surface ? realloc(column_heat, (size_t)canvas.w * sizeof *heat) : NULL;
        if (heat) column_heat = heat;
        if (!surface || !heat) { column_count = 0; return false; }
        column_count = canvas.w;
    }
    /* sample once per logical pixel, interpolate per screen column */
    for (int gx = 0; gx < SEA_COLS; gx++) {
        grid_heat[gx] = lava_heat(gx - 1.0f);
        grid_surface[gx] = lava_surface(gx - 1.0f);
    }
    for (int x = 0; x < canvas.w; x++) {
        float g = clamp_fast((x + .5f - origin_x - shake_x) / scale_px + 1.0f, 0, SEA_COLS - 1.001f);
        int i = (int)g;
        float f = g - i;
        column_heat[x] = grid_heat[i] + (grid_heat[i + 1] - grid_heat[i]) * f;
        column_surface[x] = grid_surface[i] + (grid_surface[i + 1] - grid_surface[i]) * f;
    }
    float t = G.scene_time;
    /* sin(a + b) = sin a cos b + cos a sin b keeps the inner waves to table
     * lookups; only the two warped outer waves need a sine per cell */
    static float col_tab[SEA_COLS][8], row_tab[SEA_ROWS][8];
    for (int gx = 0; gx < SEA_COLS; gx++) {
        float lx = gx - 1.0f;
        float angle[4] = { lx * .045f + t * .6f, lx * .29f + t * 1.9f,
                           lx * .63f - t * 3.1f, lx * .13f - t * .2f };
        for (int k = 0; k < 4; k++) {
            col_tab[gx][k * 2] = sinf(angle[k]);
            col_tab[gx][k * 2 + 1] = cosf(angle[k]);
        }
    }
    for (int gy = 0; gy < SEA_ROWS; gy++) {
        float d = (float)gy;
        float angle[4] = { d * .35f, -d * .8f, d * 1.3f, d * .5f };
        for (int k = 0; k < 4; k++) {
            row_tab[gy][k * 2] = sinf(angle[k]);
            row_tab[gy][k * 2 + 1] = cosf(angle[k]);
        }
    }
    for (int gy = 0; gy < SEA_ROWS; gy++) {
        float d = (float)gy;
        const float *r = row_tab[gy];
        float meniscus = .32f * expf(-d * .9f) - .012f * d;
        for (int gx = 0; gx < SEA_COLS; gx++) {
            float lx = gx - 1.0f;
            const float *c = col_tab[gx];
            float warp = c[0] * r[1] + c[1] * r[0];
            float flow = sinf(lx * .11f - t * 1.1f + 1.7f * warp) +
                         .55f * (c[2] * r[3] + c[3] * r[2]) +
                         .30f * (c[4] * r[5] + c[5] * r[4]);
            float ridge = 1 - fminf(1, fabsf(flow) * .9f);
            float veins = ridge * ridge * ridge * ridge;
            float plate = .5f + .5f * sinf(lx * .07f + t * .35f + .9f * (c[6] * r[7] + c[7] * r[6]));
            float heat = grid_heat[gx];
            float crust = smooth01(.62f, .86f, plate) * (1 - heat * .6f);
            sea_temp[gy][gx] = .50f + .42f * veins - .30f * crust + meniscus + .22f * heat;
        }
    }
    return true;
}

/* Heat shimmer on the painted background just above the sea, then glow. */
static void draw_lava_air(void)
{
    if (!canvas.px || !prepare_lava_columns()) return;
    float t = G.scene_time;
    int left = clip_x0 > 0 ? clip_x0 : 0, right = clip_x1 < canvas.w ? clip_x1 : canvas.w;
    int top = (int)floorf(sy(LAVA_TOP - 26)), bottom = (int)ceilf(sy(LAVA_TOP + 3));
    if (top < clip_y0) top = clip_y0;
    if (bottom > clip_y1) bottom = clip_y1;
    if (top < 0) top = 0;
    if (bottom > canvas.h) bottom = canvas.h;
    int width = right - left;
    if (width <= 0) return;
    uint32_t *row = malloc((size_t)width * sizeof *row);
    float *wobble = malloc((size_t)width * 4 * sizeof *wobble);
    if (row && wobble && !G.log.simple) {
        /* sin(a + b) = sin a cos b + cos a sin b: one table per column,
         * two sines per row, no trigonometry per pixel */
        for (int x = 0; x < width; x++) {
            float lx = (x + left + .5f - origin_x - shake_x) / scale_px;
            wobble[x * 4 + 0] = sinf(lx * .21f + t * 7.5f) * (1 + column_heat[x + left]);
            wobble[x * 4 + 1] = cosf(lx * .21f + t * 7.5f) * (1 + column_heat[x + left]);
            wobble[x * 4 + 2] = sinf(-lx * .09f - t * 4.1f) * .5f;
            wobble[x * 4 + 3] = cosf(-lx * .09f - t * 4.1f) * .5f;
        }
        for (int y = top; y < bottom; y++) {
            float ly = (y + .5f - origin_y - shake_y) / scale_px;
            float lift = clampf((ly - (LAVA_TOP - 26)) / 26.0f, 0, 1);
            float amp = lift * lift * scale_px * .75f;
            if (amp < .5f) continue;
            float s1 = sinf(ly * 1.15f) * amp, c1 = cosf(ly * 1.15f) * amp;
            float s2 = sinf(ly * .53f) * amp, c2 = cosf(ly * .53f) * amp;
            uint32_t *dst = canvas.px + (size_t)y * canvas.w + left;
            memcpy(row, dst, (size_t)width * sizeof *row);
            for (int x = 0; x < width; x++) {
                const float *w = wobble + x * 4;
                float off = s1 * w[1] + c1 * w[0] + s2 * w[3] + c2 * w[2];
                int from = x + (int)(off + 64.5f) - 64;
                if (from < 0) from = 0;
                if (from >= width) from = width - 1;
                dst[x] = row[from];
            }
        }
    }
    free(row);
    free(wobble);
    /* glow rising off the surface, brighter over surges; alpha falls off
     * exponentially with height (stepped by a per-column factor), and the
     * pass runs row by row so writes stay sequential in memory */
    float *glow = malloc((size_t)width * 3 * sizeof *glow);
    if (!glow) return;
    int glow_top = bottom;
    for (int x = 0; x < width; x++) {
        float lx = (x + left + .5f - origin_x - shake_x) / scale_px;
        float surface = column_surface[x + left], heat = column_heat[x + left];
        float flicker = .85f + .15f * sinf(lx * .7f + t * 11) * sinf(lx * .23f - t * 5);
        float reach = 4.5f + heat * 6;
        int ye = (int)ceilf(sy(surface));
        float a = (.26f + .30f * heat) * flicker *
                  expf(-(surface - (ye - .5f - origin_y - shake_y) / scale_px) / reach);
        glow[x * 3 + 0] = (float)ye;
        glow[x * 3 + 1] = a;
        glow[x * 3 + 2] = expf(-1.0f / (reach * scale_px));
        int span = a > .02f ? (int)ceilf(logf(a / .02f) * reach * scale_px) : 0;
        if (ye - span < glow_top) glow_top = ye - span;
    }
    if (glow_top < clip_y0) glow_top = clip_y0;
    int glow_bottom = clip_y1 < canvas.h ? clip_y1 : canvas.h;
    for (int y = glow_bottom - 1; y >= glow_top; y--) {
        uint32_t *row_px = canvas.px + (size_t)y * canvas.w + left;
        for (int x = 0; x < width; x++) {
            float *g = glow + x * 3;
            if (y >= (int)g[0]) continue;
            float a = g[1];
            g[1] *= g[2];
            if (a <= .02f) continue;
            uint32_t color = column_heat[x + left] > .6f ? 0xff9433 : 0xff6a1f;
            int w = (int)((a < .8f ? a : .8f) * 256.0f);
            uint32_t d = row_px[x];
            int r = (d >> 16) & 255, gg = (d >> 8) & 255, bb = d & 255;
            r += ((int)((color >> 16) & 255) - r) * w >> 8;
            gg += ((int)((color >> 8) & 255) - gg) * w >> 8;
            bb += ((int)(color & 255) - bb) * w >> 8;
            row_px[x] = 0xff000000u | (uint32_t)r << 16 | (uint32_t)gg << 8 | (uint32_t)bb;
        }
    }
    free(glow);
}

static void lava_flare(float x, float y, float strength, float t)
{
    if (strength <= 0) return;
    float pulse = .8f + .2f * sinf(t * 23);
    for (int i = 2; i >= 0; i--)
        circle_l(x, y, 3.0f + i * 4.0f * strength, i < 1 ? 0xffe08a : 0xff7a24,
                 .11f * strength * pulse);
    line_l(x, y - 22 * strength, x, y + 2, 1.4f * strength, 0xfff0c0, .18f * strength * pulse);
}

static void draw_lava_sea(void)
{
    float t = G.scene_time;
    if (!column_count) return;
    int left = clip_x0 > 0 ? clip_x0 : 0, right = clip_x1 < canvas.w ? clip_x1 : canvas.w;
    int bottom = clip_y1 < canvas.h ? clip_y1 : canvas.h;
    /* The sea is shaded at the arena art's own resolution (two samples per
     * logical pixel, like the 640x360 stage painting) and scaled up nearest
     * neighbour, so it reads as part of the painting and costs one copy per
     * screen pixel. */
    enum { ART = 2, ART_COLS = 320 * ART, ART_ROWS = 40 * ART };
    static uint32_t art[ART_ROWS][ART_COLS];
    float art_top = LAVA_TOP;
    for (int g = 0; g < SEA_COLS; g++)
        if (grid_surface[g] < art_top) art_top = grid_surface[g];
    art_top = floorf(art_top * ART) / ART;
    int rows = (int)ceilf((LOGICAL_H - art_top) * ART);
    if (rows > ART_ROWS) rows = ART_ROWS;
    for (int c = 0; c < ART_COLS; c++) {
        float lx = (c + .5f) / ART;
        float g = lx + 1.0f;
        int gx = (int)g;
        float fx = g - gx;
        float surface = grid_surface[gx] + (grid_surface[gx + 1] - grid_surface[gx]) * fx;
        for (int r = 0; r < rows; r++) {
            float d = art_top + (r + .5f) / ART - surface;
            if (d < 0) { art[r][c] = 0; continue; }
            if (d > SEA_ROWS - 1.001f) d = SEA_ROWS - 1.001f;
            int gy = (int)d;
            float fy = d - gy;
            float top = sea_temp[gy][gx] + (sea_temp[gy][gx + 1] - sea_temp[gy][gx]) * fx;
            float low = sea_temp[gy + 1][gx] + (sea_temp[gy + 1][gx + 1] - sea_temp[gy + 1][gx]) * fx;
            art[r][c] = lava_color(top + (low - top) * fy) | 0xff000000u;
        }
    }
    int width = right - left;
    if (width <= 0) return;
    int *source = malloc((size_t)width * sizeof *source);
    if (!source) return;
    for (int x = 0; x < width; x++) {
        int c = (int)floorf(((x + left + .5f - origin_x - shake_x) / scale_px) * ART);
        source[x] = c < 0 ? 0 : c >= ART_COLS ? ART_COLS - 1 : c;
    }
    int first = (int)floorf(sy(art_top));
    if (first < clip_y0) first = clip_y0;
    for (int y = first; y < bottom; y++) {
        int r = (int)floorf(((y + .5f - origin_y - shake_y) / scale_px - art_top) * ART);
        if (r < 0 || r >= rows) continue;
        const uint32_t *src = art[r];
        uint32_t *row_px = canvas.px + (size_t)y * canvas.w + left;
        for (int x = 0; x < width; x++) {
            uint32_t v = src[source[x]];
            if (v) row_px[x] = v;
        }
    }
    free(source);

    /* bubbles that swell on the surface and burst into droplets */
    for (int i = 0; i < 16; i++) {
        float period = 2.1f + (i % 5) * .37f;
        float clock = t + i * .731f * period;
        float age = fmodf(clock, period);
        int cycle = (int)floorf(clock / period);
        float x = 6 + hash01((uint32_t)(i * 977 + cycle * 131)) * 308;
        float surface = lava_surface(x);
        if (age < 1.0f) {
            float r = .35f + 1.7f * age * (.7f + .3f * hash01((uint32_t)i));
            circle_l(x, surface + .3f, r, 0xd23d0e, 1);
            circle_l(x, surface + .3f - r * .15f, r * .78f, 0xff8a24, 1);
            circle_l(x - r * .35f, surface - r * .45f, r * .28f, 0xfff0b8, .9f);
        } else if (age < 1.45f) {
            float p = (age - 1.0f) / .45f;
            sr_ring(&canvas, sx(x), sy(surface), (1.4f + p * 3.5f) * scale_px,
                    .5f * scale_px, 0xffc04a, .7f * (1 - p));
            for (int k = 0; k < 5; k++) {
                float a = 3.14159f * (.15f + .7f * k / 4.0f);
                float v = 9 + 6 * hash01((uint32_t)(i * 31 + k + cycle * 7));
                float dx = cosf(a) * v * p * .45f, dy = -sinf(a) * v * p * .45f + 22 * p * p * .45f;
                circle_l(x + dx, surface + dy, .55f * (1 - p * .5f), 0xffb238, 1 - p * .6f);
            }
        }
    }

    /* embers: steady drift everywhere, heavy sprays over surges */
    for (int i = 0; i < 46; i++) {
        float life = 1.5f + (i % 7) * .23f;
        float clock = t + i * .377f * life;
        float age = fmodf(clock, life) / life;
        int cycle = (int)floorf(clock / life);
        float x = hash01((uint32_t)(i * 7919 + cycle * 104729)) * 320;
        float heat = lava_heat(x);
        float climb = (12 + (i % 5) * 5) * (1 + heat * 1.6f);
        float ex = x + sinf(age * 6 + i) * 2.5f + (hash01((uint32_t)i * 3u) - .5f) * 14 * age;
        float ey = lava_surface(x) - age * climb;
        float a = (1 - age) * (.6f + .4f * sinf(t * 19 + i * 2.3f));
        uint32_t c = sr_mix(0xfff1a8, 0xff4a12, age);
        line_l(ex, ey, ex - sinf(age * 6 + i) * .6f, ey + 1.6f, .3f, c, a * .5f);
        circle_l(ex, ey, .28f + .42f * (1 - age), c, a);
    }

    /* flares where the sea surges */
    float band_t = fmodf(t, 7.3f);
    if (band_t < 6.4f) {
        float head = fmodf(-60 + band_t * 62 + 640, LOGICAL_W);
        lava_flare(head, lava_surface(head), .55f * sinf(band_t / 6.4f * 3.14159f), t);
    }
    float rise = troll_rise();
    if (rise > 0) lava_flare(G.lava_troll_x, lava_surface(G.lava_troll_x), .6f + .5f * rise, t);
    if (vent_live()) lava_flare(G.vent_x, lava_surface(G.vent_x), 1.0f, t);
    else if (vent_warning() > 0) lava_flare(G.vent_x, lava_surface(G.vent_x), vent_warning() * .55f, t);
}

/* The lava hand: a molten column that heaves up, opens a grasping head and
 * sinks back, drawn from layered blobs with a hot core. */
static void draw_lava_creature(void)
{
    float phase = G.lava_troll_phase;
    if (phase <= 0) return;
    float rise = troll_rise(), t = G.scene_time;
    float base_x = G.lava_troll_x, base_y = lava_surface(base_x) + 1.5f;
    float height = 4 + rise * 25;
    float grab = phase > .78f && phase < 2.05f ? sinf((phase - .78f) / 1.27f * 3.14159f) : 0;
    enum { SEGMENTS = 18 };
    float px[SEGMENTS + 1], py[SEGMENTS + 1], pr[SEGMENTS + 1];
    for (int k = 0; k <= SEGMENTS; k++) {
        float f = (float)k / SEGMENTS;
        px[k] = base_x + sinf(t * 2.1f + f * 2.4f) * f * 2.6f + sinf(t * 5.3f + k) * .2f;
        py[k] = base_y - f * height;
        /* bulges travel up the column like pumped magma */
        pr[k] = (6.4f - 2.2f * f) * (.72f + .28f * rise) + .7f * sinf(k * .8f - t * 8.5f);
    }
    /* halo */
    for (int i = 0; i < 2; i++)
        circle_l(px[SEGMENTS], py[SEGMENTS], 9 + i * 6 + grab * 3, 0xff7424, .08f * (rise + .3f));
    /* fingers reach up and curl in while grabbing */
    float hx = px[SEGMENTS], hy = py[SEGMENTS] - 1.0f;
    float head_r = pr[SEGMENTS] + 1.6f;
    float reach = .55f + .25f * rise + .45f * grab;
    for (int f = 0; f < 5; f++) {
        float a = -1.25f + f * .62f + sinf(t * 4 + f) * .08f;
        float curl = (f - 2) * -(.03f + grab * .19f);
        float x = hx + sinf(a) * head_r * .8f, y = hy - cosf(a) * head_r * .8f;
        for (int j = 0; j < 7; j++) {
            float r = (f == 2 ? 1.75f : 1.55f) - j * .17f;
            circle_l(x, y, r + .5f, 0x5a1006, 1);
            a += curl;
            x += sinf(a) * r * reach * 1.25f;
            y -= cosf(a) * r * reach * 1.25f;
        }
        x = hx + sinf(a - curl * 7) * head_r * .8f;
        y = hy - cosf(a - curl * 7) * head_r * .8f;
        a -= curl * 7;
        for (int j = 0; j < 7; j++) {
            float r = (f == 2 ? 1.75f : 1.55f) - j * .17f;
            circle_l(x, y, r, j > 4 ? 0xff9a26 : 0xe0480f, 1);
            circle_l(x - .25f, y - .2f, r * .42f, 0xffc04c, 1);
            a += curl;
            x += sinf(a) * r * reach * 1.25f;
            y -= cosf(a) * r * reach * 1.25f;
        }
    }
    /* body: crust, molten mid layer, white-hot core */
    /* (outlines of the wobbling column, filled as polygons: far cheaper than
     * stacking a circle per segment) */
    static const float layer_scale[3] = { 1, 1, .52f }, layer_pad[3] = { .9f, 0, 0 };
    static const uint32_t layer_color[3] = { 0x5a1006, 0xd9420e, 0xff9a2a };
    for (int layer = 0; layer < 3; layer++) {
        float xs[2 * (SEGMENTS + 1)], ys[2 * (SEGMENTS + 1)];
        for (int k = 0; k <= SEGMENTS; k++) {
            float shift = layer == 2 ? -pr[k] * .22f : 0;
            float w = pr[k] * layer_scale[layer] + layer_pad[layer];
            if (layer == 2) w *= .9f + .2f * sinf(k * .9f - t * 9);
            xs[k] = sx(px[k] + shift - w);
            ys[k] = sy(py[k]);
            xs[2 * SEGMENTS + 1 - k] = sx(px[k] + shift + w);
            ys[2 * SEGMENTS + 1 - k] = sy(py[k]);
        }
        sr_fill_polygon_aa(&canvas, xs, ys, 2 * (SEGMENTS + 1), layer_color[layer], 1);
        circle_l(px[0], py[0], pr[0] * layer_scale[layer] + layer_pad[layer], layer_color[layer], 1);
    }
    /* hot blobs riding up the column */
    for (int i = 0; i < 5; i++) {
        float f = fmodf(t * .85f + i * .2f, 1.0f);
        float k = f * SEGMENTS;
        int k0 = (int)k;
        if (k0 >= SEGMENTS) k0 = SEGMENTS - 1;
        float w = k - k0;
        float bx = px[k0] + (px[k0 + 1] - px[k0]) * w, by = py[k0] + (py[k0 + 1] - py[k0]) * w;
        float br = pr[k0] * (.32f + .1f * sinf(i * 2.1f));
        sr_fill_ellipse(&canvas, sx(bx - br * .4f), sy(by), br * .7f * scale_px,
                        br * 1.6f * scale_px, 0xffe48a, .85f * sinf(f * 3.14159f));
    }
    /* head with glowing eyes that narrow on the grab */
    circle_l(hx, hy + .6f, head_r + .8f, 0x5a1006, 1);
    circle_l(hx, hy + .6f, head_r, 0xe24a10, 1);
    circle_l(hx - head_r * .25f, hy, head_r * .55f, 0xffa22c, 1);
    float eye_h = .85f - grab * .45f;
    for (int e = -1; e <= 1; e += 2) {
        sr_fill_ellipse(&canvas, sx(hx + e * 1.9f), sy(hy + .4f), .75f * scale_px,
                        eye_h * scale_px, 0x2a0603, 1);
        sr_fill_ellipse(&canvas, sx(hx + e * 1.9f), sy(hy + .4f), .5f * scale_px,
                        eye_h * .7f * scale_px, 0xfff2b0, 1);
    }
    /* drips falling off the column and a splash crown at the base */
    for (int i = 0; i < 6; i++) {
        float age = fmodf(t * 1.25f + i * .37f, 1);
        int k = 3 + (i * 5) % (SEGMENTS - 3);
        float side = i & 1 ? 1 : -1;
        float x = px[k] + side * pr[k] * .9f, y = py[k] + age * age * (base_y - py[k]);
        circle_l(x, y, .55f * (1 - age * .4f), 0xffa630, 1 - age * .5f);
    }
    for (int i = 0; i < 9; i++) {
        float age = fmodf(t * 1.8f + i * .21f, 1);
        float a = 3.14159f * (.1f + .8f * i / 8.0f);
        float v = 6 + (i % 3) * 2;
        circle_l(base_x + cosf(a) * v * age * 1.4f,
                 base_y - sinf(a) * v * age + 9 * age * age,
                 .7f * (1 - age), 0xffb43a, 1 - age);
    }
    sr_fill_ellipse(&canvas, sx(base_x), sy(base_y), (7 + rise * 3) * scale_px,
                    1.6f * scale_px, 0xffcf5a, .55f);
}

/* Vents: a warning boil, then an erupting lava column up to the kill line. */
static void draw_vent(void)
{
    if (!vents_running() || G.vent_clock < 4.5f) return;
    float t = G.scene_time, clock = G.vent_clock, vx = G.vent_x;
    float base = lava_surface(vx);
    float warn = vent_warning();
    if (warn > 0) {
        /* telegraph: rising heat column outline and spurts */
        float a = .10f + .28f * warn * (.7f + .3f * sinf(t * 18));
        rect_l(vx - 7, 100, 14, base - 100, 0xff902b, a * .35f);
        for (int i = 0; i < 6; i++) {
            float y = base - fmodf(i * 11 + clock * (20 + 40 * warn), 64);
            line_l(vx - 3.5f, y + 3.5f, vx, y, .8f, 0xffe99c, a * 1.6f);
            line_l(vx, y, vx + 3.5f, y + 3.5f, .8f, 0xffe99c, a * 1.6f);
        }
        for (int i = 0; i < 5; i++) {
            float age = fmodf(t * 2.2f + i * .29f, 1);
            float h = (4 + 10 * warn) * sinf(age * 3.14159f);
            circle_l(vx + (i - 2) * 2.2f, base - h, .8f, 0xffa634, .9f * (1 - age * .4f));
        }
        return;
    }
    if (clock < 7) {
        float grow = clampf((clock - 6) / .08f, 0, 1);
        float fall = clampf((7 - clock) / .12f, 0, 1);
        float top = base - (base - 100) * grow;
        if (fall < 1) top = base - (base - 100) * fall;
        int ys = (int)floorf(sy(top - 2)), ye = (int)ceilf(sy(base + 1));
        int xs = (int)floorf(sx(vx - 9)), xe = (int)ceilf(sx(vx + 9));
        if (xs < clip_x0) xs = clip_x0;
        if (xe > clip_x1) xe = clip_x1;
        if (ys < clip_y0) ys = clip_y0;
        if (ye > clip_y1) ye = clip_y1;
        enum { VENT_MAX_W = 512 };
        if (xe - xs > VENT_MAX_W) xe = xs + VENT_MAX_W;
        /* flow = sin(a(y) + b(x)) + .6 sin(c(y) + e(x)): per-column tables
         * and angle addition keep trigonometry out of the pixel loop */
        float cs[VENT_MAX_W][4], dxs[VENT_MAX_W];
        for (int x = xs; x < xe; x++) {
            float dx = fabsf((x + .5f - origin_x - shake_x) / scale_px - vx);
            dxs[x - xs] = dx;
            cs[x - xs][0] = sinf(dx * .9f);  cs[x - xs][1] = cosf(dx * .9f);
            cs[x - xs][2] = sinf(-dx * 1.7f); cs[x - xs][3] = cosf(-dx * 1.7f);
        }
        for (int y = ys; y < ye; y++) {
            float ly = (y + .5f - origin_y - shake_y) / scale_px;
            float hw = 6.0f + .9f * sinf(ly * .35f + t * 20) + .5f * sinf(ly * .9f - t * 31);
            if (ly < top + 3) hw *= clamp_fast((ly - top + 1) / 4, 0, 1);
            float scroll = ly + t * 95;
            float sa = sinf(scroll * .42f), ca2 = cosf(scroll * .42f);
            float sc = sinf(scroll * .17f + t * 3), cc = cosf(scroll * .17f + t * 3);
            float inv_hw = 1.0f / (hw + .01f);
            for (int x = xs; x < xe; x++) {
                float dx = dxs[x - xs];
                if (dx > hw + 1) continue;
                const float *c = cs[x - xs];
                float edge = clamp_fast(hw + 1 - dx, 0, 1);
                float flow = sa * c[1] + ca2 * c[0] + .6f * (sc * c[3] + cc * c[2]);
                float ridge = 1 - fminf(1, fabsf(flow) * .8f);
                float veins = ridge * ridge * ridge;
                float core = 1 - dx * inv_hw;
                float temp = .52f + .40f * core * core + .22f * veins;
                if (edge >= 1) canvas.px[(size_t)y * canvas.w + x] = lava_color(temp) | 0xff000000u;
                else px_blend(x, y, lava_color(temp), edge);
            }
        }
        /* spray crown at the top of the column */
        for (int i = 0; i < 14; i++) {
            float age = fmodf(t * 2.6f + i * .137f, 1);
            float a = 3.14159f * (.05f + .9f * hash01((uint32_t)i * 13u));
            float v = 10 + 8 * hash01((uint32_t)i * 29u);
            circle_l(vx + cosf(a) * v * age, top - sinf(a) * v * age + 16 * age * age,
                     .9f * (1 - age * .5f), age < .5f ? 0xffe27a : 0xff8a24, 1 - age * .7f);
        }
        lava_flare(vx, top, .8f * grow, t);
        return;
    }
    /* afterglow and falling droplets */
    float after = clampf((8 - clock), 0, 1);
    for (int i = 0; i < 8; i++) {
        float age = clampf(clock - 7 + i * .05f, 0, 1);
        circle_l(vx + (i - 3.5f) * 1.8f, 100 + age * age * (base - 100), .7f,
                 0xff9a26, after * (1 - age * .5f));
    }
}

static void draw_rider(const Rider *r, bool player, int type, int slot)
{
    if (!r->active) return;
    if (r->spawn_timer > 0) {
        float t = r->spawn_timer;
        if (((int)(t * 18)) & 1) return;
        for (int i = 0; i < 3; i++)
            circle_l(r->x + 9, r->y + 7, 5 + i * 3 + t * 3,
                     player ? 0xb7f3ff : 0xc7f9b7, .10f);
    }
    int pose;
    if (r->on_platform) {
        /* Frames 0-3 are a four-step ground cycle. Deriving the phase from
         * distance traveled keeps the feet still when the rider stops and
         * naturally reverses the cycle when the rider turns around. */
        pose = fabsf(r->vx) > 2.0f
             ? ((int)floorf((r->x + LOGICAL_W + 32.0f) * .18f) & 3)
             : 1;
    } else {
        /* Frames 4-7 are glide, wing-up, wing-down, and dive. */
        pose = r->flap_anim > .12f ? 5 : r->flap_anim > 0 ? 6
                                                    : r->vy > 35 ? 7 : 4;
    }
    const Bitmap *image;
    SpriteBounds bounds;
    if (player) {
        int cell = (r == &G.partner ? 2 : 0) + (r->flap_anim <= .11f);
        image = &wings_img;
        bounds = wing_bounds[cell];
    } else if (type >= EN_DART) {
        draw_specialist(r, type, slot);
        return;
    } else {
        image = &rider_img[type];
        bounds = rider_bounds[type][pose];
    }
    draw_sprite(image, bounds, r->x + 9, r->y + 13, 24.8f, 16.8f, 1, r->dir < 0, true);
    if (player && r->invuln > 0 && r->spawn_timer <= 0) {
        float a = .18f + .18f * sinf(G.scene_time * 15.0f);
        circle_l(r->x + 9, r->y + 6.5f, 10, 0x9ceeff, a * .35f);
    }
}

static void draw_egg(const Egg *e)
{
    if (!e->active) return;
    int pose = e->hatch_timer < 2.0f && ((int)(e->hatch_timer * 7) & 1) ? 1 : 0;
    draw_sprite(&props_img, prop_bounds[pose], e->x + 2.5f, e->y + 6.0f,
                6.0f, 7.0f, 1, false, true);
}

static void draw_particles(void)
{
    for (int i = 0; i < MAX_PARTICLES; i++) {
        Particle *p = &G.particles[i];
        if (!p->active) continue;
        float a = clampf(p->life / p->max_life, 0, 1);
        circle_l(p->x, p->y, .45f + .6f * a, p->color, a);
    }
}

static void draw_hud(void)
{
    rect_l(0, 0, LOGICAL_W, 14, 0x050814, .64f);
    line_l(0, 14, 320, 14, .45f, 0x59657e, .75f);
    char b[64];
    snprintf(b, sizeof b, "SCORE %06d", G.score);
    text_l(5, 4.2f, b, 0xf8fafc, 1, .70f);
    snprintf(b, sizeof b, "%02d / %s", G.wave, G.mode == DUEL ? "DUEL" : wave_name());
    text_center_l(160, 4.2f, b, 0xfacc15, 1, .70f);
    snprintf(b, sizeof b, "LIVES %d", G.lives);
    if (G.mode != SOLO) snprintf(b, sizeof b, "P1 %d   P2 %d", G.lives, G.partner_lives);
    int size = (int)fmaxf(1.0f, floorf(scale_px * .70f + .25f));
    text_px((int)sx(315) - text_width_px(b, size), (int)sy(4.2f), b,
            G.lives > 1 ? 0xb9f6c7 : 0xff7770, 1, size);
    if (G.mode != DUEL && G.bell_timer > 0 && G.bell_timer <= 10) {
        snprintf(b, sizeof b, "BELL %02d", (int)ceilf(G.bell_timer));
        text_l(5, 25, b, 0xffdf61, 1, .7f);
    }
    if (!G.sound_on) text_l(5, 17, "SOUND OFF", 0x94a3b8, .85f, .55f);
    if (G.demo) text_center_l(160, 17, "DEMO   PRESS A KEY TO RETURN", 0xffe7a7, 1, .70f);
    else if (G.flying != PILOT_YOU)
        text_center_l(160, 17, G.flying == PILOT_NEURAL ? "NEURAL RIDER   N TAKE OVER" : "AUTOPILOT   N TAKE OVER",
                      G.flying == PILOT_NEURAL ? 0xc084fc : 0x7dd3fc, .9f, .5f);
    else if (G.mode == SOLO && G.pilot != PILOT_YOU)
        text_center_l(160, 17, "N HAND BACK", 0x94a3b8, .8f, .5f);
}

static void panel(float x, float y, float w, float h)
{
    rect_l(x + 1.5f, y + 1.5f, w, h, 0x000000, .45f);
    rect_l(x, y, w, h, 0x08272b, .95f);
    line_l(x, y, x + w, y, .8f, 0xffd795, 1);
    line_l(x, y + h, x + w, y + h, .8f, 0x517273, 1);
    line_l(x, y, x, y + h, .8f, 0x9e967a, 1);
    line_l(x + w, y, x + w, y + h, .8f, 0x9e967a, 1);
}

static void draw_game_scene(void)
{
    draw_lava_air();
    for (int i = 0; i < PLATFORM_COUNT; i++) draw_platform(&G.platforms[i]);
    draw_vent();
    draw_lava_creature();
    draw_lava_sea();
    for (int i = 0; i < MAX_EGGS; i++) draw_egg(&G.eggs[i]);
    for (int i = 0; i < MAX_ENEMIES; i++)
        draw_rider(&G.enemies[i].rider, false, G.enemies[i].type, i);
    draw_rider(&G.partner, true, 0, -1);
    draw_rider(&G.player, true, 0, -1);
    draw_particles();
    draw_hud();
    if (G.message_timer > 0 && G.message[0] &&
        G.state == GS_PLAYING) {
        float a = clampf(G.message_timer * 2, 0, 1);
        text_center_l(160, 19, G.message, 0xffdf61, a, 1.05f);
    }
}

static const char *const difficulty_names[] = { "CALM", "BRISK", "GALE" };

static void desk_row(int row, int selected, const char *label, const char *value)
{
    float y = 57 + row * 12;
    if (row == selected) {
        rect_l(10, y - 2, 134, 11, 0xffd795, 1);
        rect_l(10, y - 2, 2, 11, 0xf17c35, 1);
    }
    uint32_t ink = row == selected ? 0x123335 : 0xffe8c6;
    text_l(16, y, label, ink, 1, .78f);
    if (value) text_l(83, y, value, ink, 1, .66f);
}

static void draw_title(void)
{
    rect_l(0, 0, 151, 180, 0x09272b, .94f);
    rect_l(10, 12, 22, 2, 0xffa955, 1);
    text_l(10, 22, "JOUSTIX", 0xffdda0, 1, 2.6f);
    text_l(11, 46, "THE BASALT CIRCUIT", 0x9bcebf, 1, .70f);
    if (G.state == GS_TITLE) {
        static const char *const names[] = {
            "LAUNCH", "WIND", "PILOT", "FLIGHT", "SETTINGS", "RECORDS", "CONTROLS", "QUIT"
        };
        for (int i = 0; i < MENU_ROWS; i++) {
            const char *value = NULL;
            if (i == MENU_DIFFICULTY) value = difficulty_names[G.difficulty];
            if (i == MENU_PILOT) value = G.mode == SOLO ? PILOT_NAMES[G.pilot] : "LOCAL";
            if (i == MENU_MODE) value = mode_names[G.mode];
            desk_row(i, G.menu_row, names[i], value);
        }
        text_l(11, 162, "ARROWS SELECT   ENTER LAUNCH", 0xaccac1, 1, .55f);
    } else if (G.state == GS_SETTINGS) {
        char volume[16];
        snprintf(volume, sizeof volume, "%d PCT", G.log.volume * 25);
        desk_row(0, G.settings_row, "VOLUME", volume);
        desk_row(1, G.settings_row, "WIND", difficulty_names[G.difficulty]);
        desk_row(2, G.settings_row, "RENDERER", G.log.simple ? "FLAT" : "ART");
        snprintf(volume, sizeof volume, "%02d", G.departure + 1);
        desk_row(3, G.settings_row, "DEPARTURE", G.mode == DUEL ? "DUEL" : volume);
        desk_row(4, G.settings_row, "BACK", NULL);
        text_l(11, 162, "LEFT / RIGHT TO ADJUST", 0xaccac1, 1, .55f);
    } else if (G.state == GS_RECORDS) {
        text_l(11, 60, "FLIGHT RECORDS", 0xffd795, 1, 1);
        char line[64];
        for (int i = 0; i < 2; i++) {
            text_l(11, 79 + i * 26, mode_names[i], 0x9bcebf, 1, .7f);
            snprintf(line, sizeof line, "%06d PTS   WAVE %02d", G.log.best[i], G.log.furthest[i]);
            text_l(11, 89 + i * 26, line, 0xffe8c6, 1, .7f);
        }
        snprintf(line, sizeof line, "DUELS WON   P1 %d   P2 %d", G.log.duel_wins[0], G.log.duel_wins[1]);
        text_l(11, 138, line, 0xffd795, 1, .65f);
        text_l(11, 162, "ENTER / CLICK  BACK", 0xaccac1, 1, .55f);
    } else {
        const char *lines[] = { "FLIGHT SCHOOL", "FLY ABOVE TO WIN A JOUST.", "CATCH EGGS BEFORE THEY HATCH.",
            "P1   A/D STEER   W/SPACE FLAP", "P2   ARROWS STEER   UP FLAP",
            "SOLO ALSO USES ARROW KEYS.", "CLICK TO STEER AND FLAP.", "P PAUSE   M MUTE   N HANDOVER",
            "ENTER / CLICK  BACK" };
        for (int i = 0; i < 9; i++)
            text_l(11, 60 + i * 12, lines[i], i ? 0xffe8c6 : 0xffd795, 1, i ? .7f : 1);
    }
}

static void draw_overlay(void)
{
    if (G.state == GS_WAVE) {
        panel(81, 58, 158, 60);
        text_center_l(160, 67, G.escaped ? "PASSAGE OPEN" : "CLEAN SWEEP", 0xffdda0, 1, 1.45f);
        char line[48];
        snprintf(line, sizeof line, "%s    +%d", wave_name(), (G.escaped ? 0 : 1000) + G.wave * 100);
        text_center_l(160, 88, line, 0xffe8c6, 1, .76f);
        snprintf(line, sizeof line, "NEXT DEPARTURE   %02d", G.wave + 1);
        text_center_l(160, 103, line, 0x9bcebf, 1, .68f);
    } else if (G.state == GS_PAUSED) {
        static const char *items[PAUSE_ROWS] = { "RESUME", "RESTART", "MAIN MENU", "QUIT" };
        panel(96, 46, 128, 86);
        text_center_l(160, 54, "PAUSED", 0xffdb58, 1, 1.35f);
        for (int row = 0; row < PAUSE_ROWS; row++) {
            bool sel = row == G.pause_row;
            char line[32];
            snprintf(line, sizeof line, sel ? "> %s <" : "%s", items[row]);
            text_center_l(160, 76 + row * 12, line, sel ? 0xffdd67 : 0x94a3b8, 1, .66f);
        }
    } else if (G.state == GS_GAMEOVER) {
        rect_l(0, 0, 320, 180, 0x280506, .18f);
        panel(74, 33, 172, 114);
        text_center_l(160, 42, G.mode == DUEL ? (G.duel_winner == 1 ? "GOLD WINS" : "BLUE WINS") : "FLIGHT ENDED", 0xffad77, 1, 1.55f);
        char b[64];
        snprintf(b, sizeof b, "SCORE %06d", G.score);
        if (G.mode == DUEL) snprintf(b, sizeof b, "GOLD %d   BLUE %d", G.lives, G.partner_lives);
        text_center_l(160, 68, b, 0xf8fafc, 1, .64f);
        snprintf(b, sizeof b, "BEST  %06d", G.high_score);
        if (G.mode == DUEL) snprintf(b, sizeof b, "DUELS WON   %d - %d", G.log.duel_wins[0], G.log.duel_wins[1]);
        text_center_l(160, 80, b, 0xcbd5e1, 1, .60f);
        static const char *items[GAMEOVER_OPTION_COUNT] = { "RIDE AGAIN", "MAIN MENU", "QUIT" };
        for (int row = 0; row < GAMEOVER_OPTION_COUNT; row++) {
            bool sel = row == G.gameover_choice;
            char line[32];
            snprintf(line, sizeof line, sel ? "> %s <" : "%s", items[row]);
            text_center_l(160, 96 + row * 12, line, sel ? 0xffdd67 : 0x94a3b8, 1, .66f);
        }
        if (G.autoplay_timer > 0) {
            snprintf(b, sizeof b, "NEXT GAME IN %d   ANY KEY STAYS", (int)ceilf(G.autoplay_timer));
            text_center_l(160, 137, b, 0xffdd67, 1, .44f);
        } else {
            text_center_l(160, 137, "ARROWS CHOOSE   ENTER SELECT", 0x94a3b8, 1, .44f);
        }
    }
}

void render_init(int w, int h)
{
    fb = NULL;
    W = H = 0;
    stage_img = load_ppm(asset_path("stage.ppm"));
    gameover_img = load_ppm(asset_path("gameover.ppm"));
    cover_img = load_ppm(asset_path("cover.ppm"));
    wings_img = load_ppm(asset_path("wings.ppm"));
    specialists_img = load_ppm(asset_path("specialists.ppm"));
    rider_img[0] = load_ppm(asset_path("bounder.ppm"));
    rider_img[1] = load_ppm(asset_path("hunter.ppm"));
    rider_img[2] = load_ppm(asset_path("shadow.ppm"));
    props_img = load_ppm(asset_path("props.ppm"));
    platform_img = load_ppm(asset_path("platform.ppm"));
    cache_sprite_bounds();
    for (int i = 0; i < 2; i++) build_wing_map(i);
    render_resize(w, h);
}

void render_resize(int w, int h)
{
    W = w; H = h;
    uint8_t *next = realloc(fb, (size_t)W * H * 4);
    if (!next) { free(fb); fb = NULL; return; }
    fb = next;
    sr_canvas_free(&canvas);
    if (!sr_canvas_init(&canvas, W, H)) { free(fb); fb = NULL; return; }
    scale_px = fminf(W / LOGICAL_W, H / LOGICAL_H);
    origin_x = (W - LOGICAL_W * scale_px) * .5f;
    origin_y = (H - LOGICAL_H * scale_px) * .5f;
    clip_x0 = (int)floorf(origin_x);
    clip_y0 = (int)floorf(origin_y);
    clip_x1 = (int)ceilf(origin_x + LOGICAL_W * scale_px);
    clip_y1 = (int)ceilf(origin_y + LOGICAL_H * scale_px);
    sr_canvas_set_clip(&canvas, clip_x0, clip_y0,
                       clip_x1 - clip_x0, clip_y1 - clip_y0);
}

void render_shutdown(void)
{
    free_bitmap(&stage_img);
    free_bitmap(&gameover_img);
    free_bitmap(&cover_img);
    free_bitmap(&wings_img);
    free_bitmap(&specialists_img);
    for (int i = 0; i < 3; i++) free_bitmap(&rider_img[i]);
    free_bitmap(&props_img);
    free_bitmap(&platform_img);
    free_wing_maps();
    free(column_surface); free(column_heat);
    column_surface = column_heat = NULL;
    column_count = 0;
    free(fb); fb = NULL; W = H = 0;
    sr_canvas_free(&canvas);
}

static bool expect_bitmap(const Bitmap *image, const char *name, int width, int height,
                          char *error, size_t error_len)
{
    if (!image->ok) {
        snprintf(error, error_len, "required production image %s is missing or corrupt", name);
        return false;
    }
    if (image->w != width || image->h != height) {
        snprintf(error, error_len, "production image %s is %dx%d; expected %dx%d",
                 name, image->w, image->h, width, height);
        return false;
    }
    return true;
}

bool render_validate_assets(char *error, size_t error_len)
{
    if (!expect_bitmap(&stage_img, "stage.ppm", 640, 360, error, error_len) ||
        !expect_bitmap(&gameover_img, "gameover.ppm", 640, 360, error, error_len) ||
        !expect_bitmap(&cover_img, "cover.ppm", 640, 360, error, error_len) ||
        !expect_bitmap(&wings_img, "wings.ppm", 384, 288, error, error_len) ||
        !expect_bitmap(&specialists_img, "specialists.ppm", 320, 144, error, error_len) ||
        !expect_bitmap(&rider_img[0], "bounder.ppm", 512, 768, error, error_len) ||
        !expect_bitmap(&rider_img[1], "hunter.ppm", 512, 768, error, error_len) ||
        !expect_bitmap(&rider_img[2], "shadow.ppm", 512, 768, error, error_len) ||
        !expect_bitmap(&props_img, "props.ppm", 512, 512, error, error_len) ||
        !expect_bitmap(&platform_img, "platform.ppm", 640, 128, error, error_len))
        return false;
    for (int i = 0; i < 4; i++) {
        if (!wing_bounds[i].ok || (i < 2 && !specialist_bounds[i].ok)) {
            snprintf(error, error_len, "empty courier or specialist sprite %d", i);
            return false;
        }
    }
    for (int i = 0; i < 2; i++)
        if (wing_maps[i].count < 1) {
            snprintf(error, error_len, "specialist sprite %d has no wing membrane to animate", i);
            return false;
        }
    for (int set = 0; set < 3; set++)
        for (int cell = 0; cell < RIDER_POSES; cell++)
            if (!rider_bounds[set][cell].ok) {
                snprintf(error, error_len, "rider atlas %d has an empty pose %d", set, cell);
                return false;
            }
    for (int cell = 0; cell < 4; cell++)
        if (!prop_bounds[cell].ok) {
            snprintf(error, error_len, "props.ppm has an empty cell %d", cell);
            return false;
        }
    if (!platform_bounds.ok) {
        snprintf(error, error_len, "platform.ppm contains no keyed sprite");
        return false;
    }
    error[0] = '\0';
    return true;
}

void render_frame(void)
{
    if (!fb) return;
    clip_x0 = clip_y0 = 0; clip_x1 = W; clip_y1 = H;
    sr_canvas_reset_clip(&canvas);
    sr_clear(&canvas, 0x010207u);
    clip_x0 = (int)floorf(origin_x); clip_y0 = (int)floorf(origin_y);
    clip_x1 = (int)ceilf(origin_x + LOGICAL_W * scale_px);
    clip_y1 = (int)ceilf(origin_y + LOGICAL_H * scale_px);
    sr_canvas_set_clip(&canvas, clip_x0, clip_y0,
                       clip_x1 - clip_x0, clip_y1 - clip_y0);
    if (G.shake > 0 && G.state != GS_PAUSED) {
        float strength = G.shake * 3.2f;
        shake_x = sinf(G.ticks * 2.17f) * strength * scale_px;
        shake_y = cosf(G.ticks * 1.61f) * strength * .55f * scale_px;
    } else shake_x = shake_y = 0;
    if (G.state == GS_GAMEOVER) {
        draw_background(&gameover_img);
        draw_overlay();
    } else {
        if (G.state == GS_TITLE || G.state >= GS_SETTINGS) {
            draw_background(&cover_img);
            draw_title();
        } else {
            if (G.log.simple) rect_l(0, 0, 320, 180, 0x19404a, 1);
            else draw_background(&stage_img);
            draw_game_scene();
            draw_overlay();
        }
    }
    if (G.flash > 0) rect_l(0, 0, 320, 180, 0xffd27a, G.flash * 1.8f);
}

bool render_dump_ppm(const char *path)
{
    return sr_write_ppm(&canvas, path);
}

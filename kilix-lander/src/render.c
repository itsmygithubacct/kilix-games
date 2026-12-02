/* Software renderer: draws the game into an RGBA framebuffer for term.c.
 *
 * Generic rasterization (pixels, rects, circles, rings, lines, text,
 * color helpers) is delegated to the vendored soft-raster library, which
 * draws into a 0xAARRGGBB canvas with math byte-identical to the
 * renderer this game originally carried.  The thin shims below add the
 * camera-shake offset and keep the historical call signatures; the end
 * of render_frame() unpacks the canvas into the RGBA byte buffer that
 * term_present() and the PPM dumps consume.
 */
#include "terminal_lander.h"
#include "soft_raster.h"
#include <math.h>
#include <zlib.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

static sr_canvas canvas;
static uint32_t *sky = NULL;
static uint8_t *fb = NULL;
static int W = 0, H = 0;
static int OX = 0, OY = 0;

static uint32_t *panorama;
static uint8_t craft[48 * 48 * 4];
static bool hasCraft;

static bool load_art(const char *name, uint8_t *data, unsigned bytes)
{
    char path[768];
    snprintf(path, sizeof path, "%s/atlas/%s", asset_root(), name);
    gzFile f = gzopen(path, "rb");
    if (!f) return false;
    int read = gzread(f, data, bytes);
    int status = gzclose(f);
    return read == (int)bytes && status == Z_OK;
}

uint8_t *render_fb(void) { return fb; }

static int skySite = -1;

static void load_panorama(int site)
{
    static const char *files[] = {"horizon.rgb.gz","rill.rgb.gz","veil.rgb.gz","flint.rgb.gz","glass.rgb.gz","veil.rgb.gz"};
    int aw=site==0 ? 960 : 640, ah=site==0 ? 600 : 400;
    unsigned bytes=(unsigned)(aw*ah*3);
    uint8_t *source = malloc(bytes);
    if (source && load_art(files[site], source, bytes)) {
        if (!panorama) panorama = malloc((size_t)W * H * sizeof *panorama);
        if (panorama) for (int y = 0; y < H; y++) for (int x = 0; x < W; x++) {
            const uint8_t *p = source + 3 * ((y * ah / H) * aw + (site==5 ? W-1-x : x) * aw / W);
            panorama[y*W+x] = 0xff000000u | sr_rgb(p[0], p[1], p[2]);
        }
    }
    else { free(panorama); panorama=NULL; }
    free(source);
    skySite=site;
}

void render_init(int w, int h)
{
    W = w;
    H = h;
    if (!sr_canvas_init(&canvas, w, h)) return;
    sky = malloc((size_t)W * H * sizeof *sky);
    fb = malloc((size_t)W * H * 4);
    if (!sky || !fb) return;

    for (int y = 0; y < H; y++) {
        float t = (float)y / H;
        float band = floorf(t * 18.0f) / 18.0f;
        float u = t * 0.65f + band * 0.35f;
        uint8_t r = (uint8_t)(4 + 10 * u);
        uint8_t g = (uint8_t)(5 + 10 * u);
        uint8_t b = (uint8_t)(17 + 34 * u);
        uint32_t col = 0xff000000u | sr_rgb(r, g, b);
        for (int x = 0; x < W; x++)
            sky[(size_t)y * W + x] = col;
    }
    hasCraft = load_art("capsule.rgba.gz", craft, sizeof craft);
}

void render_shutdown(void)
{
    sr_canvas_free(&canvas);
    free(panorama);
    skySite = -1;
    panorama = NULL;
    free(sky);
    free(fb);
    sky = NULL;
    fb = NULL;
}

/* ---- shims: historical names over soft-raster, shifted by the camera
 * shake offset (OX, OY are whole pixels, so coverage is unaffected) ---- */

static inline void set_px(int x, int y, uint32_t rgb)
{
    sr_px(&canvas, x + OX, y + OY, rgb);
}

static inline void px_blend(int x, int y, uint32_t rgb, float a)
{
    sr_blend(&canvas, x + OX, y + OY, rgb, a);
}

static void fill_rect(float fx, float fy, float fw, float fh, uint32_t rgb, float a)
{
    sr_fill_rect(&canvas, fx + OX, fy + OY, fw, fh, rgb, a);
}

static void fill_circle(float cx, float cy, float r, uint32_t rgb, float a)
{
    sr_fill_circle(&canvas, cx + OX, cy + OY, r, rgb, a);
}

static void draw_line(float x0, float y0, float x1, float y1, float width,
                      uint32_t rgb, float a, int dashOn, int dashOff)
{
    sr_line(&canvas, x0 + OX, y0 + OY, x1 + OX, y1 + OY, width,
            rgb, a, dashOn, dashOff);
}

static void ring(float cx, float cy, float r, float width, uint32_t rgb, float a)
{
    sr_ring(&canvas, cx + OX, cy + OY, r, width, rgb, a);
}

static int text_width(const char *s, int scale)
{
    return sr_text_width(s, scale);
}

static void draw_text(float fx, float fy, const char *s, uint32_t rgb, float a, int scale)
{
    sr_text(&canvas, fx + OX, fy + OY, s, rgb, a, scale);
}

static void draw_text_outlined(float x, float y, const char *s, uint32_t rgb,
                               float a, int scale)
{
    sr_text_outlined(&canvas, x + OX, y + OY, s, rgb, a, scale);
}

static void draw_text_center(float cx, float y, const char *s,
                             uint32_t rgb, float a, int scale)
{
    sr_text_center(&canvas, cx + OX, y + OY, s, rgb, a, scale);
}

static uint32_t mix_rgb(uint32_t a, uint32_t b, float t)
{
    return sr_mix(a, b, t);
}

static uint32_t scale_rgb(uint32_t rgb, float k)
{
    return sr_scale_rgb(rgb, k);
}

/* ---- game-specific drawing ---- */

static void pixel_block(float fx, float fy, float size, uint32_t rgb)
{
    int x0 = (int)floorf(fx);
    int y0 = (int)floorf(fy);
    int s = (int)ceilf(size);
    if (s < 1) s = 1;
    for (int y = 0; y < s; y++)
        for (int x = 0; x < s; x++)
            set_px(x0 + x, y0 + y, rgb);
}

static void pixel_rect(float fx, float fy, float fw, float fh, uint32_t rgb)
{
    int x0 = (int)floorf(fx);
    int y0 = (int)floorf(fy);
    int x1 = (int)ceilf(fx + fw);
    int y1 = (int)ceilf(fy + fh);
    for (int y = y0; y < y1; y++)
        for (int x = x0; x < x1; x++)
            set_px(x, y, rgb);
}

static void draw_stars(void)
{
    float t = G.frameCount / 60.0f;
    for (int i = 0; i < G.numStars; i++) {
        Star *s = &G.stars[i];
        int b = (int)(s->brightness + sinf(t * s->speed + s->phase) * 38.0f);
        if (b < 35) b = 35;
        if (b > 255) b = 255;
        uint32_t col = ((uint32_t)b << 16) | ((uint32_t)b << 8) | (uint32_t)clampf(b + 12, 0, 255);
        set_px((int)s->x, (int)s->y, col);
        if (s->size > 1 && b > 150) {
            int d = (int)(b * 0.35f);
            uint32_t dim = ((uint32_t)d << 16) | ((uint32_t)d << 8) | (uint32_t)d;
            set_px((int)s->x + 1, (int)s->y, dim);
            set_px((int)s->x, (int)s->y + 1, dim);
        }
    }
}

static bool ellipse_mask(float x, float y, float cx, float cy,
                         float rx, float ry, float rot)
{
    float s = sinf(rot), c = cosf(rot);
    float px = x - cx, py = y - cy;
    float qx = px * c + py * s;
    float qy = -px * s + py * c;
    return (qx * qx) / (rx * rx) + (qy * qy) / (ry * ry) < 1.0f;
}

static void draw_earth(void)
{
    int block = (int)clampf(H / 360.0f, 1.0f, 2.0f);
    int r = (int)clampf(H * 0.055f, 24.0f, 44.0f);
    bool hud = G.state == GS_PLAYING || G.state == GS_CRASHING || G.state == GS_PAUSED ||
               G.state == GS_LEVEL_COMPLETE || G.state == GS_GAMEOVER;
    int cx = W - (int)(r * 2.45f);
    int cy = hud ? (int)(H * 0.255f) : (int)(r * 2.15f);

    fill_circle(cx - r * 0.10f, cy - r * 0.08f, r + block * 2.2f, 0x2563eb, 0.08f);
    fill_circle(cx - r * 0.18f, cy - r * 0.16f, r + block * 0.9f, 0x93c5fd, 0.05f);

    for (int y = cy - r - block; y <= cy + r + block; y += block) {
        for (int x = cx - r - block; x <= cx + r + block; x += block) {
            float dx = x + block * 0.5f - cx;
            float dy = y + block * 0.5f - cy;
            float u = dx / r, v = dy / r;
            float d2 = u * u + v * v;
            if (d2 > 1.0f) continue;

            float z = sqrtf(1.0f - d2);
            float light = clampf(-u * 0.42f - v * 0.30f + z * 0.82f, 0, 1);
            float limb = clampf((1.0f - sqrtf(d2)) * 4.0f, 0, 1);
            uint32_t col = mix_rgb(0x0b1f5d, 0x1d70d6, 0.45f + 0.45f * light);
            col = mix_rgb(col, 0x38bdf8, 0.16f * limb);

            bool land =
                ellipse_mask(u, v, -0.38f, -0.18f, 0.25f, 0.18f, -0.55f) ||
                ellipse_mask(u, v, -0.18f,  0.28f, 0.16f, 0.33f, -0.18f) ||
                ellipse_mask(u, v,  0.13f, -0.07f, 0.18f, 0.30f,  0.08f) ||
                ellipse_mask(u, v,  0.34f, -0.22f, 0.34f, 0.19f,  0.28f) ||
                ellipse_mask(u, v,  0.50f,  0.35f, 0.16f, 0.09f, -0.20f);
            bool coast =
                ellipse_mask(u, v, -0.38f, -0.18f, 0.30f, 0.22f, -0.55f) ||
                ellipse_mask(u, v, -0.18f,  0.28f, 0.20f, 0.38f, -0.18f) ||
                ellipse_mask(u, v,  0.13f, -0.07f, 0.22f, 0.35f,  0.08f) ||
                ellipse_mask(u, v,  0.34f, -0.22f, 0.39f, 0.24f,  0.28f) ||
                ellipse_mask(u, v,  0.50f,  0.35f, 0.20f, 0.13f, -0.20f);

            if (coast && !land)
                col = mix_rgb(col, 0x7dd3fc, 0.45f);
            if (land) {
                float dry = clampf(v * 0.8f + u * 0.25f + 0.35f, 0, 1);
                col = mix_rgb(0x16a34a, 0xb6a35a, dry);
            }
            if (fabsf(v) > 0.72f)
                col = mix_rgb(col, 0xf8fafc, clampf((fabsf(v) - 0.68f) * 3.5f, 0, 0.78f));

            float cloud1 = 1.0f - fabsf(v + 0.22f + 0.08f * sinf(u * 8.0f));
            float cloud2 = 1.0f - fabsf(v - 0.28f + 0.10f * sinf(u * 7.0f + 1.8f));
            float clouds = 0.0f;
            if (cloud1 > 0.93f && u > -0.82f && u < 0.58f) clouds = 0.38f;
            if (cloud2 > 0.91f && u > -0.52f && u < 0.86f) clouds = fmaxf(clouds, 0.45f);
            if ((((int)((u + 1.2f) * 31.0f) + (int)((v + 1.0f) * 37.0f)) & 7) == 0)
                clouds *= 0.45f;
            col = mix_rgb(col, 0xf8fafc, clouds);

            float shade = 0.34f + 0.74f * light;
            shade *= 0.78f + 0.22f * limb;
            if (u > 0.46f) shade *= 1.0f - clampf((u - 0.46f) * 1.25f, 0, 0.45f);
            col = scale_rgb(col, shade);

            pixel_rect(x, y, block, block, col);
        }
    }
    ring(cx, cy, r + 0.5f, fmaxf(1.0f, block * 0.9f), 0xbfdbfe, 0.42f);
    ring(cx - r * 0.10f, cy - r * 0.08f, r - block * 0.5f, 1.0f, 0xeff6ff, 0.10f);
}

static void draw_terrain(void)
{
    if (!G.terrain) return;
    for (int x = 0; x < W; x++) {
        int sx = x + OX;
        if (sx < 0 || sx >= W) continue;
        int top = (int)G.terrain[x];
        for (int y = top; y < H; y++) {
            int sy = y + OY;
            if (sy < 0 || sy >= H) continue;
            float depth = (float)(y - top) / (H - top + 1);
            uint32_t col = depth < 0.10f ? 0xbdb6a5
                         : depth < 0.28f ? 0x928b7c
                         : depth < 0.58f ? 0x6f695f : 0x4c4740;
            if (((x * 3 + y * 5) & 31) == 0 && depth > 0.08f)
                col = depth < 0.35f ? 0xa69e8d : 0x5f594f;
            if (G.expedition) {
                float seam = depth + .034f * sinf(x*.034f) + .014f * sinf(x*.11f);
                float light = seam < .08f ? 1.2f : seam < .23f ? .89f : seam < .51f ? .72f : .5f;
                unsigned grit = ((unsigned)x * 2654435761u ^ (unsigned)y * 2246822519u);
                col = scale_rgb(current_site()->rock, light + (grit >> 28) * .004f);
            }
            set_px(x, y, col);
        }
        set_px(x, top - 2, 0xf1f5d0);
        set_px(x, top - 1, 0xd7d1b8);
        set_px(x, top, 0x8b8679);
    }

    LandingPad *p = &G.pad;
    pixel_rect(p->x, p->y - 2 * G.scale, p->width, 5 * G.scale,
               p->points >= 100 ? 0x22c55e : 0xfacc15);
    for (int x = p->x; x <= p->x + p->width; x += (int)fmaxf(8, 10 * G.scale)) {
        pixel_block(x, p->y - 7 * G.scale, 3.0f * G.scale,
                    ((G.frameCount / 18) & 1) ? 0xffff66 : 0x777711);
    }
    char buf[32];
    if (G.expedition) {
        const char *mark = current_site()->type==RESCUE ? "CREW" :
                           current_site()->type==FREIGHT ? "DEPOT" : "SURVEY";
        snprintf(buf,sizeof buf,"%s %02d",mark,G.level);
    } else snprintf(buf,sizeof buf,"%d",p->points);
    fill_rect(p->x+p->width/2-text_width(buf,1)/2-5,p->y+6*G.scale,text_width(buf,1)+10,18,0x10282f,.9f);
    draw_text_center(p->x + p->width / 2.0f, p->y + 7 * G.scale, buf, 0xffdeb3, 1, 1);
    if (G.expedition && current_site()->type==RESCUE && !G.aboard && !G.extracting && !G.lander.landed && G.state!=GS_LEVEL_COMPLETE) {
        for (int i=0;i<2;i++) {
            float x=p->x+10+i*9, y=p->y-4;
            fill_circle(x,y-8,3,0xeac8a1,1);
            fill_rect(x-2,y-5,5,6,0xb5d4d1,1);
            draw_line(x+2,y-3,x+6,y-7-sinf(G.frameCount*.09f)*2,1.5,0xfce3b9,1,0,0);
        }
    }
}

static bool render_lander_over_pad(void)
{
    float grace = G.padGrace;
    float left = G.lander.x + G.lander.w * 0.16f;
    float right = G.lander.x + G.lander.w * 0.84f;
    return left >= G.pad.x - grace && right <= G.pad.x + G.pad.width + grace;
}

static void draw_landing_guides(void)
{
    if (!(G.state == GS_PLAYING || G.state == GS_LEVEL_COMPLETE)) return;

    LandingPad *p = &G.pad;
    bool over = render_lander_over_pad();
    bool speedOk = game_lander_speed() <= G.maxSafeSpeed;
    bool angleOk = fabsf(G.lander.angle) <= G.maxLandingAngle;
    uint32_t guide = over && speedOk && angleOk ? 0x22c55e
                   : over ? 0xfacc15 : 0x38bdf8;
    float top = p->y - 145.0f * G.scale;
    if (top < 90.0f * G.scale) top = 90.0f * G.scale;

    for (int side = 0; side < 2; side++) {
        float x = side == 0 ? p->x : p->x + p->width;
        draw_line(x, top, x, p->y - 8 * G.scale, 1.2f * G.scale,
                  guide, 0.28f, 7, 8);
        for (float y = p->y - 18 * G.scale; y > top; y -= 24 * G.scale) {
            float pulse = ((G.frameCount / 12) & 1) ? 1.0f : 0.45f;
            fill_circle(x, y, 2.6f * G.scale, guide, 0.55f * pulse);
        }
    }

    float cx = p->x + p->width * 0.5f;
    draw_line(cx, top, cx, p->y - 5 * G.scale, 1.0f * G.scale,
              guide, over ? 0.20f : 0.11f, 3, 10);
    draw_line(p->x - 12 * G.scale, p->y - 20 * G.scale,
              p->x - 12 * G.scale, p->y - 4 * G.scale, 2.0f * G.scale,
              guide, 0.65f, 0, 0);
    draw_line(p->x + p->width + 12 * G.scale, p->y - 20 * G.scale,
              p->x + p->width + 12 * G.scale, p->y - 4 * G.scale, 2.0f * G.scale,
              guide, 0.65f, 0, 0);
}

static void draw_flight_vectors(void)
{
    if (G.state != GS_PLAYING) return;
    Lander *l = &G.lander;
    float cx = l->x + l->w * 0.5f;
    float cy = l->y + l->h * 0.5f;
    float ground = terrain_height_at(cx);
    float bottom = l->y + l->h;
    if (ground > bottom && ground < H) {
        uint32_t altCol = game_lander_altitude() < 75 * G.scale ? 0xfacc15 : 0x64748b;
        draw_line(cx, bottom, cx, ground, 1.0f * G.scale, altCol, 0.34f, 5, 7);
        draw_line(cx - l->w * 0.38f, ground, cx + l->w * 0.38f, ground,
                  2.2f * G.scale, altCol, 0.28f, 0, 0);
    }

    float speed = game_lander_speed();
    if (speed > 8 * G.scale) {
        float vx = clampf(l->vx * 0.18f, -90 * G.scale, 90 * G.scale);
        float vy = clampf(l->vy * 0.18f, -90 * G.scale, 90 * G.scale);
        uint32_t col = speed <= G.maxSafeSpeed ? 0x22c55e : 0xef4444;
        draw_line(cx, cy, cx + vx, cy + vy, 2.0f * G.scale, col, 0.75f, 0, 0);
        fill_circle(cx + vx, cy + vy, 3.0f * G.scale, col, 0.85f);
    }
}

static void lander_point(const Lander *l, float lx, float ly, float *ox, float *oy)
{
    float ca = cosf(l->angle);
    float sa = sinf(l->angle);
    float cx = l->x + l->w * 0.5f;
    float cy = l->y + l->h * 0.5f;
    *ox = cx + lx * ca - ly * sa;
    *oy = cy + lx * sa + ly * ca;
}

static void draw_lander_flames(const Lander *l)
{
    if (l->mainThrust) {
        float nx, ny;
        lander_point(l, 0, l->h * 0.52f, &nx, &ny);
        float dx = -sinf(l->angle);
        float dy = cosf(l->angle);
        float pix = fmaxf(2.0f, l->w * 0.11f);
        for (int i = 0; i < 5; i++) {
            float d = (i + 1) * l->h * 0.13f;
            uint32_t col = i == 0 ? 0xfff4c4 : i < 3 ? 0xffd166 : 0xff6b00;
            pixel_block(nx + dx * d - pix * 0.5f, ny + dy * d - pix * 0.5f,
                        pix * (i < 2 ? 1.15f : 0.85f), col);
        }
    }

    if (l->leftThrust || l->rightThrust) {
        float lx = l->leftThrust ? l->w * 0.56f : -l->w * 0.56f;
        float vx = l->leftThrust ? cosf(l->angle) : -cosf(l->angle);
        float vy = l->leftThrust ? sinf(l->angle) : -sinf(l->angle);
        float px, py;
        lander_point(l, lx, -l->h * 0.05f, &px, &py);
        for (int i = 0; i < 3; i++)
            pixel_block(px + vx * i * l->w * 0.13f,
                        py + vy * i * l->w * 0.13f,
                        fmaxf(1.5f, l->w * 0.09f), i == 0 ? 0xffe08a : 0xff8a00);
    }
}

static void lander_pixel(const Lander *l, float lx, float ly, float size, uint32_t col)
{
    float px, py;
    lander_point(l, lx, ly, &px, &py);
    pixel_block(px - size * 0.5f, py - size * 0.5f, size, col);
}

static void draw_lander(void)
{
    const Lander *l = &G.lander;
    if (G.state == GS_CRASHING || l->crashed) return;

    draw_lander_flames(l);

    uint32_t body = l->landed ? 0x80ff9a : 0xd9d9e8;
    if (G.state == GS_PLAYING) {
        bool over = render_lander_over_pad();
        bool safe = game_lander_can_land();
        if (over)
            ring(l->x + l->w * 0.5f, l->y + l->h * 0.50f,
                 l->w * 0.86f, 1.6f * G.scale,
                 safe ? 0x22c55e : 0xfacc15, safe ? 0.28f : 0.22f);
    }

    if (hasCraft) {
        float cx = l->x + l->w/2, cy = l->y + l->h/2;
        float a = cosf(l->angle), b = sinf(l->angle);
        int radius = (int)ceilf(l->w);
        for (int y = -radius; y <= radius; y++) for (int x = -radius; x <= radius; x++) {
            int u = (int)floorf(24 + 48*(a*x+b*y)/l->w);
            int v = (int)floorf(24 + 48*(a*y-b*x)/l->h);
            if (u < 0 || v < 0 || u >= 48 || v >= 48) continue;
            const uint8_t *p = craft + 4*(v*48+u);
            if (p[3]) px_blend((int)cx+x, (int)cy+y, sr_rgb(p[0],p[1],p[2]), p[3]/255.f);
        }
        return;
    }
    float px = fmaxf(2.0f, l->w / 6.8f);
    static const signed char bodyCells[][2] = {
        { 0,-2 }, { -1,-1 }, { 0,-1 }, { 1,-1 },
        { -1,0 }, { 0,0 }, { 1,0 },
        { -1,1 }, { 0,1 }, { 1,1 },
        { 0,2 }
    };
    for (size_t i = 0; i < sizeof bodyCells / sizeof bodyCells[0]; i++)
        lander_pixel(l, bodyCells[i][0] * px, bodyCells[i][1] * px, px, body);

    lander_pixel(l, 0, -3 * px, px, 0x7dd3fc);
    lander_pixel(l, -px, -3 * px, px, 0x2563eb);
    lander_pixel(l, px, -3 * px, px, 0x93c5fd);
    lander_pixel(l, 0, 3 * px, px, 0x64748b);

    static const signed char legCells[][2] = {
        { -2,2 }, { 2,2 }, { -3,3 }, { 3,3 }
    };
    for (size_t i = 0; i < sizeof legCells / sizeof legCells[0]; i++)
        lander_pixel(l, legCells[i][0] * px, legCells[i][1] * px, px * 0.82f, 0xcbd5e1);

    if (l->landed)
        ring(l->x + l->w * 0.5f, l->y + l->h * 0.52f,
             l->w * 0.82f, 2.0f * G.scale, 0x22c55e, 0.55f);
}

static void draw_particles(void)
{
    for (int i = 0; i < MAX_PARTICLES; i++) {
        Particle *p = &G.particles[i];
        if (!p->active) continue;
        float a = p->maxLife > 0 ? clampf(p->life / p->maxLife, 0, 1) : 1;
        if (p->type == PT_SMOKE) a *= 0.35f;
        if (a < 0.18f) continue;
        pixel_block(p->x, p->y, fmaxf(2.0f, p->size), p->color);
    }
}

static void draw_hud(void)
{
    char buf[128];
    Lander *l = &G.lander;

    const Site *site = current_site();
    int fuel = (int)(100*l->fuel/l->maxFuel);
    fill_rect(0, 0, W, 52, 0x082631, .97f);
    fill_rect(0, 51, W, 1, 0x92b7b1, .75f);
    snprintf(buf,sizeof buf,"%02d  /  %s",G.level,G.expedition ? site->name : "Free flight");
    draw_text(16,7,buf,0xffde9c,1,1);
    draw_text(16,28,G.extracting ? "Climb clear of the sky" : G.expedition ? site->order : "Find the lit shelf",0xc6d9d3,1,1);
    int fx = W / 2 - 50;
    snprintf(buf,sizeof buf,"FUEL  %d%%",fuel);
    draw_text(fx,7,buf,0xffde9c,1,1);
    fill_rect(fx,33,104,5,0x46616a,1);
    fill_rect(fx,33,1.04f*fuel,5,0xf0ab64,1);
    if (G.expedition) fill_rect(fx+1.04f*site->reserve,30,2,11,0xfaf1d8,1);
    snprintf(buf,sizeof buf,"%05d PTS   HULLS %d",G.score,G.lives);
    draw_text(W-182,7,buf,0xffde9c,1,1);
    snprintf(buf,sizeof buf,"%s  /  %s",G.demo ? "Demo" : PILOT_NAMES[G.flying],DIFFICULTY_NAMES[G.difficulty]);
    draw_text(W-182,28,buf,0xc6d9d3,1,1);
    fill_rect(0,H-30,W,30,0x082631,.96f);
    float speed = game_lander_speed();
    snprintf(buf,sizeof buf,"SPD %d/%d   TILT %d/%d   ALT %d",(int)(speed/G.scale),
             (int)(G.maxSafeSpeed/G.scale),(int)fabsf(l->angle*57.3f),(int)(G.maxLandingAngle*57.3f),
             (int)fmaxf(0,game_lander_altitude()/G.scale));
    draw_text(12,H-23,buf,game_lander_can_land()?0xb8e4b9:0xffb087,1,1);
    if (l->y+l->h<53 && G.state==GS_PLAYING) {
        float x=clampf(l->x+l->w/2,12,W-12);
        draw_line(x-5,62,x,55,2,0xffde9c,1,0,0);
        draw_line(x,55,x+5,62,2,0xffde9c,1,0,0);
    }
    const char *status = G.state==GS_CRASHING ? "CONTACT LOST" : G.demo ? "DEMO  /  ANY KEY TO EXIT" : G.extracting ? "BURN FOR ORBIT" :
        render_lander_over_pad() ? "PAD ALIGNED" : "SEEK BEACON";
    draw_text(W-14-text_width(status,1),H-23,status,0xffde9c,1,1);
}

/* One menu row: the selected row sits on a lit bar with arrows on values. */
static void menu_row(int px, int pw, float y, const char *label, const char *value,
                     bool selected)
{
    if (selected) {
        fill_rect(px + 40, y - 7, pw - 80, 28, 0x1e3a5f, 0.95f);
        fill_rect(px + 40, y + 21, pw - 80, 2, 0xfacc15, 0.8f);
    }
    uint32_t color = selected ? 0xfef9c3 : 0xd4d4d8;
    if (!value) {
        draw_text_center(px + pw / 2.0f, y, label, color, 1, 1);
        return;
    }
    char shown[64];
    snprintf(shown, sizeof shown, selected ? "< %s >" : "%s", value);
    draw_text(px + 70, y, label, selected ? 0xfef9c3 : 0xa1a1aa, 1, 1);
    draw_text(px + pw - 70 - text_width(shown, 1), y, shown, selected ? 0xfacc15 : 0xf8fafc, 1, 1);
}

static void panel(int pw, int ph, int *px, int *py)
{
    *px = (W - pw) / 2;
    *py = (H - ph) / 2;
    fill_rect(*px - 2, *py - 2, pw + 4, ph + 4, 0xe1bb82, 0.92f);
    fill_rect(*px, *py, pw, ph, 0x082632, 0.96f);
}

static void draw_title(void)
{
    int x = W/18, y = (H-364)/2;
    draw_text(x,y,"SURFACE DISPATCH   /   FLIGHT ATLAS",0xe6bd85,1,1);
    draw_text_outlined(x,y+17,"KILIX LANDER",0xffebc7,1,4);
    static const char *labels[MENU_ROWS] = {"Launch", "Difficulty", "Pilot", "Departure",
        "Volume", "Renderer", "Watch flight", "Flight controls", "Quit"};
    const char *volume[] = {"Silent","25%","50%","75%","100%"};
    for (int i=0;i<MENU_ROWS;i++) {
        int ry=y+89+i*26;
        bool selected = i==G.menuRow;
        fill_rect(x,ry-4,304,24,selected ? 0xe3bb83 : 0x082632,selected ? 1 : .89f);
        const char *val = i==MENU_ROUTE ? (G.expedition ? sites[G.departure-1].name : "Free flight") :
            i==MENU_VOLUME ? volume[G.volume] : i==MENU_DETAIL ? (G.simple ? "Schematic" : "Illustrated") :
            i==MENU_DIFFICULTY ? DIFFICULTY_NAMES[G.difficulty] : i==MENU_PILOT ? PILOT_NAMES[G.pilot] : "";
        uint32_t ink=selected?0x102d38:0xe8e0c6;
        draw_text(x+10,ry,labels[i],ink,1,1);
        draw_text(x+294-text_width(val,1),ry,val,ink,1,1);
    }
    char log[80];
    snprintf(log,sizeof log,"SITES %02d / 06    SEALS %d    BEST %05d",G.unlocked,
             __builtin_popcount(G.seals),G.best);
    fill_rect(x,y+330,330,44,0x082632,.92f);
    draw_text_outlined(x+6,y+334,log,0xf9e1b8,1,1);
    draw_text_outlined(x+6,y+354,"Arrows select or adjust   Enter chooses",0xe1eae4,1,1);
}

static void draw_pause(void)
{
    static const char *items[PAUSE_ROWS] = { "RESUME", "RESTART LEVEL", "MAIN MENU", "QUIT" };
    int px, py;
    panel(460, 280, &px, &py);
    draw_text_center(W / 2.0f, py + 26, "PAUSED", 0xfacc15, 1, 2);
    for (int row = 0; row < PAUSE_ROWS; row++)
        menu_row(px, 460, py + 88 + row * 40, items[row], NULL, row == G.pauseRow);
    draw_text_center(W / 2.0f, py + 250, "ESC resume", 0x52525b, 1, 1);
}

static void draw_controls(void)
{
    int px, py;
    panel(620, 380, &px, &py);
    draw_text_center(W / 2.0f, py + 24, "CONTROLS", 0x7dd3fc, 1, 2);
    draw_text(px + 70, py + 78,  "UP / W       main thrust", 0xf8fafc, 1, 1);
    draw_text(px + 70, py + 108, "LEFT / A     rotate left and push left", 0xf8fafc, 1, 1);
    draw_text(px + 70, py + 138, "RIGHT / D    rotate right and push right", 0xf8fafc, 1, 1);
    draw_text(px + 70, py + 168, "ESC / P      pause menu (resume, restart, menu, quit)", 0xf8fafc, 1, 1);
    draw_text(px + 70, py + 190, "N            swap with the neural or auto pilot", 0xf8fafc, 1, 1);
    draw_text(px + 70, py + 218, "Mouse: hold to burn, drag sideways to steer.", 0xa1a1aa, 1, 1);
    draw_text(px + 70, py + 248, "Pad: stick steers, button 1 burns, button 2 pauses.", 0xa1a1aa, 1, 1);
    draw_text(px + 70, py + 278, "Stay below both limits. Fuel marker earns +100.", 0xa1a1aa, 1, 1);
    draw_text(px + 70, py + 308, "Freight needs a soft landing. Rescue needs a return burn.", 0xa1a1aa, 1, 1);
    draw_text_center(W / 2.0f, py + 350, "ENTER / ESC  BACK", 0x71717a, 1, 1);
}

static void draw_level_complete(void)
{
    int px, py;
    panel(440, 210, &px, &py);
    const char *title = G.aboard ? "CREW ABOARD" : "DISPATCH FILED";
    draw_text_center(W/2,py+24,title,0xffdfa1,1,2);
    char buf[80];
    if (G.aboard) {
        draw_text_center(W/2,py+83,"Launch and hold thrust to reach orbit.",0xd8eade,1,1);
        snprintf(buf,sizeof buf,"FUEL REMAINING   %d%%",(int)(100*G.lander.fuel/G.lander.maxFuel));
    } else {
        snprintf(buf,sizeof buf,"PAD +%d    TOUCH +%d    RESERVE +%d",G.pad.points,G.touchBonus,G.reserveBonus);
        draw_text_center(W/2,py+83,buf,0xd8eade,1,1);
        snprintf(buf,sizeof buf,"FLIGHT SCORE   %05d",G.score);
    }
    draw_text_center(W/2,py+113,buf,0xffdfa1,1,1);
    if (G.expedition && !G.aboard && G.touchBonus+G.reserveBonus>=150)
        draw_text_center(W/2,py+137,"SURVEY SEAL EARNED",0xb8e4b9,1,1);
    draw_text_center(W/2,py+163,G.aboard ? "ENTER  /  launch" : "ENTER  /  continue",0xbad6d3,1,1);
}

static void draw_gameover(void)
{
    int px, py;
    panel(500, 300, &px, &py);
    draw_text_center(W / 2.0f, py + 32, G.finished ? "ROUTE COMPLETE" : "GAME OVER", 0xffbc83, 1, 3);
    char buf[96];
    snprintf(buf, sizeof buf, "FINAL SCORE %d", G.score);
    draw_text_center(W / 2.0f, py + 104, buf, 0xf8fafc, 1, 1);
    snprintf(buf, sizeof buf, "REACHED LEVEL %d", G.level);
    draw_text_center(W / 2.0f, py + 134, buf, 0xa1a1aa, 1, 1);
    static const char *items[OVER_ROWS] = { "PLAY AGAIN", "MAIN MENU", "QUIT" };
    for (int row = 0; row < OVER_ROWS; row++)
        menu_row(px, 500, py + 172 + row * 36, items[row], NULL, row == G.overRow);
}

static void draw_flash(void)
{
    if (G.screenFlash <= 0) return;
    int ai = (int)(G.screenFlash * 0.34f * 256);
    if (ai <= 0) return;
    if (ai > 256) ai = 256;
    uint32_t *p = canvas.px;
    for (size_t i = 0, n = (size_t)W * H; i < n; i++) {
        uint32_t v = p[i];
        int r = (int)((v >> 16) & 255u);
        int g = (int)((v >> 8) & 255u);
        int b = (int)(v & 255u);
        r += ((255 - r) * ai) >> 8;
        g += ((220 - g) * ai) >> 8;
        b += ((160 - b) * ai) >> 8;
        p[i] = (v & 0xff000000u) | ((uint32_t)r << 16) |
               ((uint32_t)g << 8) | (uint32_t)b;
    }
}

void render_frame(void)
{
    if (!canvas.px || !sky || !fb) return;
    int site = G.expedition && G.state!=GS_TITLE && G.state!=GS_CONTROLS ? G.level-1 : 0;
    if (!G.simple && site!=skySite) load_panorama(site);
    bool illustrated = panorama && !G.simple;
    memcpy(canvas.px, illustrated ? panorama : sky, (size_t)W * H * sizeof *sky);

    float shake = G.cameraShake;
    OX = (int)(sinf(G.frameCount * 12.989f) * shake);
    OY = (int)(cosf(G.frameCount * 9.173f) * shake);

    if (!illustrated) {
        draw_stars();
        draw_earth();
    }
    if (G.state != GS_TITLE && G.state != GS_CONTROLS) {
        draw_terrain();
        draw_landing_guides();
        draw_particles();
        draw_flight_vectors();
        draw_lander();
    }
    OX = OY = 0;

    if (G.state == GS_PLAYING || G.state == GS_CRASHING || G.state == GS_PAUSED ||
        G.state == GS_LEVEL_COMPLETE || G.state == GS_GAMEOVER) {
        draw_hud();
    }

    switch (G.state) {
    case GS_CRASHING:
        if (G.crashReason) {
            int width=text_width(G.crashReason,1)+24;
            fill_rect((W-width)/2, H/3, width, 48, 0x082632, .94f);
            draw_text_center(W/2,H/3+5,"HULL LOST",0xffb087,1,1);
            draw_text_center(W/2,H/3+25,G.crashReason,0xf8ead5,1,1);
        }
        break;
    case GS_TITLE: draw_title(); break;
    case GS_CONTROLS: draw_controls(); break;
    case GS_LEVEL_COMPLETE: draw_level_complete(); break;
    case GS_GAMEOVER: draw_gameover(); break;
    case GS_PAUSED: draw_pause(); break;
    default: break;
    }

    draw_flash();

    /* unpack the 0xAARRGGBB canvas into the R,G,B,A byte order that
     * term_present() and the PPM dumps consume */
    const uint32_t *s = canvas.px;
    uint8_t *d = fb;
    for (size_t i = 0, n = (size_t)W * H; i < n; i++, d += 4) {
        uint32_t v = s[i];
        d[0] = (uint8_t)((v >> 16) & 255u);
        d[1] = (uint8_t)((v >> 8) & 255u);
        d[2] = (uint8_t)(v & 255u);
        d[3] = 255u;
    }
}

void render_click(int x, int y)
{
    if (G.demo) { game_reset_to_title(); return; }
    int row, start, count, step, width;
    if (G.state == GS_TITLE) {
        start=(H-364)/2+85; step=26; count=MENU_ROWS;
        if (x<W/18 || x>=W/18+304) return;
    } else if (G.state == GS_PAUSED || G.state == GS_GAMEOVER) {
        bool pause = G.state == GS_PAUSED;
        width=pause ? 460 : 500;
        if (abs(x-W/2)>width/2-40) return;
        start=pause ? (H-280)/2+81 : (H-300)/2+165;
        step=pause ? 40 : 36;
        count=pause ? PAUSE_ROWS : OVER_ROWS;
    } else {
        if (G.state==GS_CONTROLS || G.state==GS_LEVEL_COMPLETE) game_handle_key(KEY_ENTER);
        return;
    }
    if (y<start || y>=start+step*count) return;
    row=(y-start)/step;
    if (G.state==GS_TITLE) G.menuRow=row;
    else if (G.state==GS_PAUSED) G.pauseRow=row;
    else G.overRow=row;
    game_handle_key(KEY_ENTER);
}

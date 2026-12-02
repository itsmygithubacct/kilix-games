/* art.c - strict P6 loading and sprite-shaped composition/picking. */
#include "art.h"

#include "draw.h"
#include "paths.h"
#include "soft_raster.h"

#include <limits.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>

#ifndef PATH_MAX
#define PATH_MAX 4096
#endif

enum { SWITCH_W = 96, SWITCH_H = 96 };

static const char *const backdrop_files[BACKDROP_COUNT] = {
    "title.ppm", "room.ppm", "greenhouse.ppm", "observatory.ppm",
    "theatre.ppm", "power-station.ppm"
};
/* Fallback gradients when a backdrop is missing: top, bottom. */
static const uint32_t backdrop_fallback[BACKDROP_COUNT][2] = {
    {0x0d1f2c, 0x1c140e}, {0x14252a, 0x20170f}, {0x18291d, 0x1d1a12},
    {0x111531, 0x1a1028}, {0x2a0f14, 0x1b0c0a}, {0x0f2a2a, 0x10161c}
};

static sr_canvas backdrops[BACKDROP_COUNT];
static sr_canvas switch_rgb;
static sr_canvas switch_mask;
static bool loaded;
static int loaded_backdrops;

static bool load_bundle_from(const char *directory, bool verbose)
{
    char path[PATH_MAX];
    sr_canvas new_room = {0};
    int extra = 0;
    sr_canvas new_switch = {0};
    sr_canvas new_mask = {0};
    size_t clear = 0;
    size_t solid = 0;
    size_t partial = 0;
    bool ok = true;

    if (!paths_join(path, sizeof path, directory, "room.ppm") ||
        !sr_load_ppm(&new_room, path) || new_room.w != CANVAS_W ||
        new_room.h != CANVAS_H)
        ok = false;
    if (ok && (!paths_join(path, sizeof path, directory, "switch.ppm") ||
               !sr_load_ppm(&new_switch, path) ||
               new_switch.w != SWITCH_W || new_switch.h != SWITCH_H))
        ok = false;
    if (ok && (!paths_join(path, sizeof path, directory, "switch-mask.ppm") ||
               !sr_load_ppm(&new_mask, path) || new_mask.w != SWITCH_W ||
               new_mask.h != SWITCH_H))
        ok = false;
    if (ok) {
        for (int i = 0; i < SWITCH_W * SWITCH_H; i++) {
            uint32_t rgb = new_mask.px[i] & 0xffffffu;
            unsigned a = rgb & 0xffu;
            if (((rgb >> 16) & 0xffu) != a || ((rgb >> 8) & 0xffu) != a) {
                ok = false;
                break;
            }
            if (a == 0u) clear++;
            else if (a == 255u) solid++;
            else partial++;
            if (a == 0u && (new_switch.px[i] & 0xffffffu) != 0u) {
                ok = false;
                break;
            }
        }
        if (clear < 100u || solid < 2000u || partial < 10u) ok = false;
    }
    if (!ok) {
        sr_canvas_free(&new_room);
        sr_canvas_free(&new_switch);
        sr_canvas_free(&new_mask);
        return false;
    }
    backdrops[BACKDROP_WORKSHOP] = new_room;
    switch_rgb = new_switch;
    switch_mask = new_mask;
    loaded = true;
    /* The other rooms are optional at run time: a missing one falls back
     * to a gradient, and --asset-test reports it. */
    for (int i = 0; i < BACKDROP_COUNT; i++) {
        sr_canvas extra_room = {0};
        if (i == BACKDROP_WORKSHOP) continue;
        if (paths_join(path, sizeof path, directory, backdrop_files[i]) &&
            sr_load_ppm(&extra_room, path) && extra_room.w == CANVAS_W &&
            extra_room.h == CANVAS_H) {
            backdrops[i] = extra_room;
            extra++;
        } else {
            sr_canvas_free(&extra_room);
            if (verbose)
                fprintf(stderr, "art: %s missing or malformed\n",
                        backdrop_files[i]);
        }
    }
    loaded_backdrops = 1 + extra;
    if (verbose)
        printf("art: loaded %d rooms and the switch from %s\n",
               loaded_backdrops, directory);
    return true;
}

static bool try_asset_locations(const char *argv0, bool verbose)
{
    char root[PATH_MAX];
    char directory[PATH_MAX];
    if (!paths_assets_root(argv0, root, sizeof root) ||
        !paths_join(directory, sizeof directory, root, "art"))
        return false;
    return load_bundle_from(directory, verbose);
}

bool art_init(const char *argv0, bool verbose)
{
    art_shutdown();
    if (try_asset_locations(argv0, verbose)) return true;
    if (verbose)
        fprintf(stderr, "art: generated asset bundle missing or malformed; "
                        "using built-in fallback\n");
    return false;
}

void art_shutdown(void)
{
    for (int i = 0; i < BACKDROP_COUNT; i++) sr_canvas_free(&backdrops[i]);
    loaded_backdrops = 0;
    sr_canvas_free(&switch_rgb);
    sr_canvas_free(&switch_mask);
    loaded = false;
}

bool art_ready(void)
{
    return loaded;
}

bool art_validate(const char *argv0, bool verbose)
{
    bool was_loaded = loaded;
    bool complete;
    if (!was_loaded && !art_init(argv0, verbose)) return false;
    complete = loaded_backdrops == BACKDROP_COUNT;
    if (!was_loaded) art_shutdown();
    return complete;
}

static uint8_t mix_channel(uint8_t a, uint8_t b, unsigned alpha)
{
    return (uint8_t)(((unsigned)a * (255u - alpha) +
                      (unsigned)b * alpha + 127u) / 255u);
}

static void blend_pixel(Canvas *canvas, int x, int y, uint32_t rgb,
                        unsigned alpha)
{
    uint32_t old;
    uint8_t r, g, b;
    if (x < 0 || y < 0 || x >= canvas->w || y >= canvas->h) return;
    if (alpha > 255u) alpha = 255u;
    old = canvas->px[(size_t)y * (size_t)canvas->w + (size_t)x];
    r = mix_channel((uint8_t)(old >> 16), (uint8_t)(rgb >> 16), alpha);
    g = mix_channel((uint8_t)(old >> 8), (uint8_t)(rgb >> 8), alpha);
    b = mix_channel((uint8_t)old, (uint8_t)rgb, alpha);
    canvas->px[(size_t)y * (size_t)canvas->w + (size_t)x] =
        0xff000000u | ((uint32_t)r << 16) | ((uint32_t)g << 8) | b;
}

void art_draw_backdrop(Canvas *canvas, Backdrop which)
{
    int index = iclampi((int)which, 0, BACKDROP_COUNT - 1);
    if (canvas == NULL || canvas->px == NULL) return;
    if (backdrops[index].px != NULL) {
        memcpy(canvas->px, backdrops[index].px,
               (size_t)CANVAS_W * CANVAS_H * sizeof canvas->px[0]);
        return;
    }
    draw_gradient_v(canvas, 0, 0, CANVAS_W, CANVAS_H,
                    backdrop_fallback[index][0], backdrop_fallback[index][1]);
    for (int y = 0; y < CANVAS_H; y += 4)
        draw_blend_rect(canvas, 0, y, CANVAS_W, 1, 0x000000, 18u);
}

void art_draw_room(Canvas *canvas)
{
    art_draw_backdrop(canvas, BACKDROP_WORKSHOP);
}

static unsigned mask_at_scaled(int dx, int dy, int size)
{
    int sx;
    int sy;
    if (!loaded || size <= 0 || dx < 0 || dy < 0 || dx >= size || dy >= size)
        return 0u;
    sx = iclampi(dx * SWITCH_W / size, 0, SWITCH_W - 1);
    sy = iclampi(dy * SWITCH_H / size, 0, SWITCH_H - 1);
    return switch_mask.px[sy * SWITCH_W + sx] & 0xffu;
}

bool art_switch_hit(int x, int y, int size, int px, int py)
{
    int dx = px - x;
    int dy = py - y;
    if (dx < 0 || dy < 0 || dx >= size || dy >= size) return false;
    if (!loaded) {
        int corner = imaxi(2, size / 9);
        return !((dx < corner && dy < corner) ||
                 (dx >= size - corner && dy < corner) ||
                 (dx < corner && dy >= size - corner) ||
                 (dx >= size - corner && dy >= size - corner));
    }
    return mask_at_scaled(dx, dy, size) >= 96u;
}

static unsigned lerp_channel(unsigned a, unsigned b, float t)
{
    return (unsigned)((float)a + ((float)b - (float)a) * t + 0.5f);
}

static uint32_t tinted(uint32_t rgb, float light, bool pressed)
{
    unsigned r = (rgb >> 16) & 0xffu;
    unsigned g = (rgb >> 8) & 0xffu;
    unsigned b = rgb & 0xffu;
    unsigned on_r = (unsigned)imini(255, (int)(r * 110u / 100u + 12u));
    unsigned on_g = (unsigned)imini(255, (int)(g * 103u / 100u + 5u));
    unsigned on_b = b * 78u / 100u;
    unsigned off_r = r * 48u / 100u;
    unsigned off_g = (unsigned)imini(255, (int)(g * 58u / 100u + 6u));
    unsigned off_b = (unsigned)imini(255, (int)(b * 66u / 100u + 10u));
    if (light < 0.0f) light = 0.0f;
    if (light > 1.0f) light = 1.0f;
    r = lerp_channel(off_r, on_r, light);
    g = lerp_channel(off_g, on_g, light);
    b = lerp_channel(off_b, on_b, light);
    if (pressed) {
        r = r * 72u / 100u;
        g = g * 72u / 100u;
        b = b * 72u / 100u;
    }
    return (r << 16) | (g << 8) | b;
}

void art_draw_switch(Canvas *canvas, int x, int y, int size,
                     float light, bool hover, bool focused, bool pressed)
{
    uint32_t halo = focused ? 0x9de8ffu : 0xf4c66au;
    bool on = light >= 0.5f;
    if (canvas == NULL || canvas->px == NULL || size <= 0) return;

    if (!loaded) {
        if (on) draw_blend_disc(canvas, x + size / 2, y + size / 2,
                                size * 3 / 5, 0xffbd58, 45u);
        draw_round_rect(canvas, x, y, size, size, imaxi(3, size / 8),
                        on ? 0xd9aa52 : 0x274b50);
        draw_frame(canvas, x + 2, y + 2, size - 4, size - 4, 2,
                   hover || focused ? halo : 0x8a6730);
        return;
    }

    if (hover || focused) {
        int radius = focused ? 3 : 2;
        for (int dy = -radius; dy < size + radius; dy++) {
            for (int dx = -radius; dx < size + radius; dx++) {
                if (mask_at_scaled(dx, dy, size) >= 96u) continue;
                bool neighbor = false;
                for (int oy = -radius; oy <= radius && !neighbor; oy++)
                    for (int ox = -radius; ox <= radius; ox++)
                        if (mask_at_scaled(dx + ox, dy + oy, size) >= 160u) {
                            neighbor = true;
                            break;
                        }
                if (neighbor)
                    blend_pixel(canvas, x + dx, y + dy, halo,
                                focused ? 225u : 165u);
            }
        }
    }

    for (int dy = 0; dy < size; dy++) {
        int sy = iclampi(dy * SWITCH_H / size, 0, SWITCH_H - 1);
        for (int dx = 0; dx < size; dx++) {
            int sx = iclampi(dx * SWITCH_W / size, 0, SWITCH_W - 1);
            size_t source = (size_t)sy * SWITCH_W + (size_t)sx;
            unsigned alpha = switch_mask.px[source] & 0xffu;
            if (alpha == 0u) continue;
            blend_pixel(canvas, x + dx, y + dy,
                        tinted(switch_rgb.px[source], light, pressed), alpha);
        }
    }
}

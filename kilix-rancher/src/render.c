/*
 * Renderer core: assets, shared widgets, the frame and its overlays.
 * Screens live in render_menus.c, render_ranch.c and render_play.c.
 */
#include "render.h"

#include <math.h>
#include <stdlib.h>
#include <string.h>

Assets A;
float render_dt;
static float last_frame_time = -1.0f;

static const char *const CARE_FILES[ITEM_COUNT] = {
    "care/stew.ppm", "care/brush.ppm", "care/tonic.ppm", "care/treat.ppm",
};
static const char *const ICON_FILES[STAT_COUNT] = {
    "icons/heart.ppm", "icons/claw.ppm", "icons/flame.ppm",
    "icons/guard.ppm", "icons/agility.ppm", "icons/focus.ppm",
};
static const char *const TROPHY_FILES[SEASON_COUNT] = {
    "trophies/bloomtide.png", "trophies/highsun.png",
    "trophies/harvestglow.png", "trophies/frostfall.png",
};

/* ---- assets -------------------------------------------------------------- */

typedef struct {
    const char *path;
    int w, h;
} Expected;

static const Expected REQUIRED[] = {
    {"backgrounds/ranch.ppm", 640, 360},
    {"backgrounds/arena.ppm", 640, 360},
    {"kilix.ppm", 384, 384},
    {"kilix_atlas.ppm", 2304, 384},
    {"font.ppm", 3040, 56},
};

/* An incomplete strip used to fall back to a static portrait unnoticed.
 * Check the actual decoded cells, including the older keyed sheets. */
static bool valid_rival_strip(const Image *strip, int ground)
{
    if (strip->w != KILIX_FRAMES * 320 || strip->h != 320) return false;
    for (int i = 0; i < KILIX_FRAMES; i++) {
        int ink = 0, bottom = 0;
        for (int y = 0; y < 320; y++) {
            const uint32_t *row = strip->px + y * strip->w + i * 320;
            for (int x = 0; x < 320; x++) {
                if ((row[x] >> 24) < 32u) continue;
                if (!x || !y || x == 319) return false;
                ink++;
                bottom = y + 1;
            }
        }
        int expected = ground - (ground == 304 && i == KF_POUNCE ? 18 : 0);
        if (ink < 5000 || abs(bottom - expected) > 2) return false;
        for (int prev = 0; prev < i; prev++) {
            int y = 0;
            for (; y < 320; y++) {
                const uint32_t *row = strip->px + y * strip->w;
                if (memcmp(row + i * 320, row + prev * 320, 320 * sizeof(*row))) break;
            }
            if (y == 320) return false;
        }
    }
    return true;
}

bool render_validate_assets(char *error, size_t error_len)
{
    for (size_t i = 0; i < sizeof REQUIRED / sizeof REQUIRED[0]; i++) {
        Sprite s;
        bool ok = sprite_load(&s, REQUIRED[i].path) &&
                  s.level[0].w == REQUIRED[i].w && s.level[0].h == REQUIRED[i].h;
        sprite_free(&s);
        if (!ok) {
            snprintf(error, error_len, "asset %s is missing or not %dx%d",
                     REQUIRED[i].path, REQUIRED[i].w, REQUIRED[i].h);
            return false;
        }
    }
    for (int i = 0; i < OPPONENT_COUNT; i++) {
        Sprite s;
        bool ok = sprite_load(&s, OPPONENTS[i].sprite) && s.level[0].w == 320 &&
                  s.level[0].h == 320;
        sprite_free(&s);
        if (!ok) {
            snprintf(error, error_len, "rival plate %s is missing or not 320x320",
                     OPPONENTS[i].sprite);
            return false;
        }
        ok = sprite_load(&s, OPPONENTS[i].atlas) &&
             valid_rival_strip(&s.level[0], OPPONENTS[i].ground);
        sprite_free(&s);
        if (!ok) {
            snprintf(error, error_len, "rival atlas %s needs six distinct anchored poses",
                     OPPONENTS[i].atlas);
            return false;
        }
    }
    for (int i = 0; i < SEASON_COUNT; i++) {
        Sprite s;
        bool ok = sprite_load(&s, TROPHY_FILES[i]) && s.level[0].w == 256 &&
                  s.level[0].h == 256;
        sprite_free(&s);
        if (!ok) {
            snprintf(error, error_len, "trophy %s is missing or not 256x256",
                     TROPHY_FILES[i]);
            return false;
        }
    }
    Sprite title;
    bool ok = sprite_load(&title, "title.png") && title.level[0].w == 960 &&
              title.level[0].h == 540;
    sprite_free(&title);
    if (!ok) {
        snprintf(error, error_len, "title.png is missing or not 960x540");
        return false;
    }
    return true;
}

bool render_init(int width, int height, char *error, size_t error_len)
{
    memset(&A, 0, sizeof A);
    if (!gfx_init(width, height)) {
        snprintf(error, error_len, "could not allocate the framebuffers");
        render_shutdown();
        return false;
    }
    if (!backdrop_load(&A.ranch_bg, "backgrounds/ranch.ppm") ||
        !backdrop_load(&A.arena_bg, "backgrounds/arena.ppm") ||
        !sprite_load(&A.kilix, "kilix.ppm")) {
        snprintf(error, error_len,
                 "required assets are missing; run --validate-assets for details");
        render_shutdown();
        return false;
    }
    /* Everything else has a drawn fallback, so a stripped install still runs. */
    (void)sprite_load(&A.kilix_atlas, "kilix_atlas.ppm");
    (void)backdrop_load(&A.journal_bg, "journal.ppm");
    (void)backdrop_load(&A.title_bg, "title.png");
    (void)backdrop_load(&A.hall_bg, "backgrounds/hall.png");
    for (int i = 0; i < OPPONENT_COUNT; i++) {
        (void)sprite_load(&A.rival[i], OPPONENTS[i].sprite);
        (void)sprite_load(&A.rival_atlas[i], OPPONENTS[i].atlas);
    }
    for (int i = 0; i < ITEM_COUNT; i++)
        (void)sprite_load(&A.care[i], CARE_FILES[i]);
    for (int i = 0; i < STAT_COUNT; i++)
        (void)sprite_load(&A.icon[i], ICON_FILES[i]);
    for (int i = 0; i < SEASON_COUNT; i++)
        (void)sprite_load(&A.trophy[i], TROPHY_FILES[i]);
    (void)sprite_load(&A.rent, "rent.ppm");
    (void)sprite_load(&A.mg_board, "minigame/board.ppm");
    (void)sprite_load(&A.mg_num[0], "minigame/num1.ppm");
    (void)sprite_load(&A.mg_num[1], "minigame/num2.ppm");
    (void)sprite_load(&A.mg_num[2], "minigame/num3.ppm");
    (void)sprite_load(&A.mg_flame, "minigame/flame.ppm");
    (void)sprite_load(&A.mg_bell, "minigame/bell.ppm");
    (void)sprite_load(&A.mg_shelter, "minigame/shelter.ppm");
    last_frame_time = -1.0f;
    return true;
}

void render_resize(int width, int height)
{
    gfx_resize(width, height);
}

void render_shutdown(void)
{
    Sprite *all = (Sprite *)&A;
    for (size_t i = 0; i < sizeof A / sizeof(Sprite); i++)
        sprite_free(&all[i]);
    gfx_shutdown();
}

const uint8_t *render_fb(void)
{
    return gfx_output();
}

bool render_dump_ppm(const char *path)
{
    return gfx_dump(path);
}

bool render_output_to_logical(int ox, int oy, int *lx, int *ly)
{
    return gfx_output_to_logical(ox, oy, lx, ly);
}

void render_logical_to_output(int lx, int ly, int *ox, int *oy)
{
    gfx_logical_to_output(lx, ly, ox, oy);
}

/* ---- shared widgets ------------------------------------------------------ */

uint32_t season_grade(void)
{
    static const uint32_t grade[SEASON_COUNT] = {
        0xFFE4EC, 0xFFF2D4, 0xFFBC80, 0xC4D8FF
    };
    return grade[(int)game_season()];
}

void draw_scene(const Sprite *backdrop, float darken)
{
    static const float amount[SEASON_COUNT] = { 0.32f, 0.28f, 0.55f, 0.70f };
    static const float desat[SEASON_COUNT] = { 0.0f, 0.0f, 0.10f, 0.55f };
    Season season = game_season();
    backdrop_draw_ex(backdrop, darken, season_grade(), amount[(int)season],
                     desat[(int)season]);
    /* Winter mornings: a pale frost haze settles over the upper scene. */
    if (season == SEASON_FROST) {
        for (int row = 0; row < (int)(LH * 0.6f); row += 2) {
            float a = 0.22f * (1.0f - (float)row / (LH * 0.6f)) * (1.0f - darken);
            fill_rect(0, (float)row, LW, 2, 0xE8F2FF, a);
        }
    }
}

static float hash01(int i, int salt)
{
    unsigned h = (unsigned)i * 2654435761u ^ (unsigned)salt * 2246822519u;
    h ^= h >> 15; h *= 2246822519u; h ^= h >> 13;
    return (float)(h & 0xFFFF) / 65535.0f;
}

/* Seasonal weather, computed from the clock so a frame is reproducible. */
void draw_weather(float strength)
{
    Season season = game_season();
    float t = G.time;
    int count = (int)((season == SEASON_FROST ? 64.0f : 36.0f) * strength);
    for (int i = 0; i < count; i++) {
        float a = hash01(i, 1), b = hash01(i, 2), c = hash01(i, 3);
        switch (season) {
        case SEASON_BLOOM: {
            float x = fmodf(a * LW + t * (18.0f + 20.0f * b) + 40.0f * sinf(t * 0.7f + c * 6.0f), LW + 40) - 20;
            float y = fmodf(b * LH + t * (22.0f + 18.0f * c), LH + 40) - 20;
            float s = 2.5f + 2.5f * c;
            fill_ellipse(x, y, s, s * (0.45f + 0.4f * fabsf(sinf(t * 2.0f + a * 9.0f))),
                         c > 0.5f ? 0xFFC6DA : 0xFFF2F6, 0.75f);
            break;
        }
        case SEASON_SUN: {
            float x = a * LW + 26.0f * sinf(t * (0.4f + b) + c * 6.0f);
            float y = 120.0f + b * (LH - 160.0f) + 18.0f * cosf(t * (0.5f + c) + a * 6.0f);
            float pulse = 0.5f + 0.5f * sinf(t * (2.0f + 2.0f * c) + a * 12.0f);
            fill_circle(x, y, 7.0f, 0xFFE27A, 0.10f * pulse);
            fill_circle(x, y, 2.0f, 0xFFF6B8, 0.85f * pulse);
            break;
        }
        case SEASON_HARVEST: {
            float x = fmodf(a * LW + t * (30.0f + 16.0f * b) + 30.0f * sinf(t + c * 6.0f), LW + 40) - 20;
            float y = fmodf(b * LH + t * (34.0f + 20.0f * c), LH + 40) - 20;
            float s = 3.0f + 3.0f * c;
            uint32_t leaf = c > 0.66f ? 0xD9662B : c > 0.33f ? 0xE8A33A : 0xB8452A;
            fill_ellipse(x, y, s, s * (0.35f + 0.5f * fabsf(sinf(t * 3.0f + a * 9.0f))), leaf, 0.85f);
            break;
        }
        case SEASON_FROST: {
            float x = fmodf(a * LW + t * (8.0f + 10.0f * b) + 14.0f * sinf(t * 0.9f + c * 6.0f), LW + 20) - 10;
            float y = fmodf(b * LH + t * (26.0f + 26.0f * c), LH + 20) - 10;
            fill_circle(x, y, 1.2f + 2.0f * c, 0xF4FAFF, 0.85f);
            break;
        }
        }
    }
}

void draw_money(float rx, float y)
{
    char money[48];
    snprintf(money, sizeof money, "%d G", G.money);
    float w = (float)text_width(money, FONT_BODY) + 34.0f;
    rounded_rect(rx - w, y, w, 26, 13, 0x0E171C, 0.82f);
    fill_circle(rx - w + 14, y + 13, 7, GOLD, 1.0f);
    fill_circle(rx - w + 14, y + 13, 4, 0xC98A1E, 1.0f);
    text(rx - w + 26, y + 5, money, GOLD, 1.0f, FONT_BODY);
}

void draw_header(const char *title)
{
    fill_gradient(0, 0, LW, 50, 0x0B1419, 0x0B1419, 0.78f);
    fill_rect(0, 50, LW, 2, ORANGE, 0.55f);
    float h = display_fit(title, 34, 430);
    display(22, 8 + (34 - h) * 0.5f, title, GOLD, 1.0f, h);
    if (G.kilix.name[0] && G.screen != SCREEN_TITLE && G.screen != SCREEN_NAMING &&
        G.screen != SCREEN_HALL && G.screen != SCREEN_HELP &&
        G.screen != SCREEN_SETTINGS && G.screen != SCREEN_CREDITS) {
        char when[64];
        snprintf(when, sizeof when, "%s  Wk %d  Yr %d", game_season_name(),
                 game_week_of_year(), game_year());
        draw_money(LW - 18, 12);
        float w = (float)text_width(when, FONT_BODY);
        float x = LW - 18 - (float)text_width("0000000 G", FONT_BODY) - 60 - w;
        text(x, 17, when, CREAM, 0.85f, FONT_BODY);
    }
}

void draw_keycap(float x, float y, const char *key, int code)
{
    float w = (float)text_width(key, FONT_SMALL) + 12.0f;
    bool hover = code && hot_hover(x, y, w, 20);
    rounded_rect(x, y + 2, w, 20, 5, 0x05090B, 0.6f);
    rounded_rect(x, y, w, 20, 5, hover ? 0x4A6A78 : 0x2C3F49, 1.0f);
    text(x + 6, y + 3, key, hover ? 0xFFFFFF : CREAM, 1.0f, FONT_SMALL);
    if (code)
        hot_add(x, y, w, 22, HOT_KEY(code));
}

void draw_footer(const Hint *hints, int count)
{
    fill_rect(0, LH - 32, LW, 32, 0x0B1419, 0.82f);
    fill_rect(0, LH - 32, LW, 1, GOLD, 0.25f);
    float total = 0.0f;
    for (int i = 0; i < count; i++)
        total += (float)text_width(hints[i].key, FONT_SMALL) + 12.0f + 6.0f +
                 (float)text_width(hints[i].label, FONT_SMALL) + 22.0f;
    float x = (LW - total) * 0.5f;
    if (x < 12) x = 12;
    for (int i = 0; i < count; i++) {
        draw_keycap(x, LH - 26, hints[i].key, hints[i].code);
        x += (float)text_width(hints[i].key, FONT_SMALL) + 18.0f;
        text(x, LH - 23, hints[i].label, MUTED, 1.0f, FONT_SMALL);
        x += (float)text_width(hints[i].label, FONT_SMALL) + 22.0f;
    }
}

void draw_row(float x, float y, float w, float h, const char *label,
              const char *detail, bool selected, bool enabled, int hot_id)
{
    float pulse = 0.5f + 0.5f * sinf(G.time * 5.0f);
    if (selected) {
        rounded_rect(x - 2, y - 2, w + 4, h + 4, 9, GOLD, 0.30f + 0.20f * pulse);
        fill_round_gradient(x, y, w, h, 8, 0x9A4220, 0x5A2414, 1.0f);
        fill_triangle(x + 10, y + h * 0.5f - 6, x + 10, y + h * 0.5f + 6,
                      x + 18, y + h * 0.5f, GOLD, 1.0f);
    } else {
        rounded_rect(x, y, w, h, 8, 0x0E1A21, 0.62f);
    }
    uint32_t col = !enabled ? 0x6F7F86 : selected ? 0xFFFFFF : CREAM;
    float ty = y + (h - 16.0f) * 0.5f;
    text(x + 26, ty, label, col, 1.0f, FONT_BODY);
    if (detail && *detail)
        text_right(x + w - 12, ty + 1, detail,
                   !enabled ? 0x5F6D73 : selected ? GOLD : 0xC9A86A, 1.0f, FONT_SMALL);
    if (hot_id)
        hot_add(x, y, w, h, hot_id);
}

void draw_chip(float x, float y, const char *label, uint32_t color)
{
    float w = (float)text_width(label, FONT_SMALL) + 16.0f;
    rounded_rect(x, y, w, 20, 10, color, 0.22f);
    stroke_round(x, y, w, 20, 10, 1.0f, color, 0.6f);
    text(x + 8, y + 3, label, color_mix(color, 0xFFFFFF, 0.55f), 1.0f, FONT_SMALL);
}

float draw_chip_right(float rx, float y, const char *label, uint32_t color)
{
    float w = (float)text_width(label, FONT_SMALL) + 16.0f;
    draw_chip(rx - w, y, label, color);
    return rx - w;
}

void draw_bubble(float x, float y, float w, float h, float tail_x, const char *message)
{
    rounded_rect(x + 3, y + 4, w, h, 14, 0x000000, 0.25f);
    fill_triangle(tail_x - 14, y + h - 1, tail_x + 14, y + h - 1, tail_x + 4, y + h + 18,
                  PARCH, 0.97f);
    rounded_rect(x, y, w, h, 14, PARCH, 0.97f);
    text_wrapped(x + 16, y + 12, w - 32, message, INK, 1.0f, FONT_BODY,
                 (int)((h - 16) / 19), 0);
}

void draw_stars(float x, float y, int filled, int total, float size)
{
    for (int i = 0; i < total; i++) {
        float cx = x + (float)i * size * 1.15f + size * 0.5f, cy = y + size * 0.5f;
        uint32_t col = i < filled ? GOLD : 0x3A4A52;
        float r = size * 0.5f, ri = r * 0.45f;
        for (int k = 0; k < 5; k++) {
            float a0 = -1.5708f + (float)k * 1.2566f;
            float a1 = a0 + 0.6283f, a2 = a0 - 0.6283f;
            fill_triangle(cx + cosf(a0) * r, cy + sinf(a0) * r,
                          cx + cosf(a1) * ri, cy + sinf(a1) * ri,
                          cx + cosf(a2) * ri, cy + sinf(a2) * ri, col, 1.0f);
        }
        fill_circle(cx, cy, ri, col, 1.0f);
    }
}

void draw_stat_icon(int stat, float cx, float cy, float size)
{
    stat = clampi(stat, 0, STAT_COUNT - 1);
    if (A.icon[stat].ok) {
        sprite_draw_center(&A.icon[stat], cx, cy, size, 0, 0.0f, 1.0f);
        return;
    }
    static const uint32_t col[STAT_COUNT] = {
        0xE9566B, 0xE88A3A, 0xF2C443, 0x6FA7D8, 0x7BD18E, 0xB58CE0
    };
    fill_circle(cx, cy, size * 0.42f, col[stat], 1.0f);
}

static int kilix_frame(int pose)
{
    switch (pose) {
    case POSE_IDLE:
        return G.kilix.fatigue > 78 ? KF_NAP : (((int)(G.time * 1.4f) & 1) ? KF_WALK : KF_IDLE);
    case POSE_HAPPY: return ((int)(G.time * 5.0f) & 1) ? KF_WALK : KF_IDLE;
    case POSE_TIRED: return KF_NAP;
    case POSE_ATTACK: return KF_POUNCE;
    case POSE_HURT: return KF_HURT;
    case POSE_GUARD: return KF_CROUCH;
    default: return KF_IDLE;
    }
}

void draw_kilix(float cx, float ground, float size, bool flip, int pose)
{
    float bob = sinf(G.time * 2.7f + G.ambient_phase) * size * 0.008f;
    float squash = 1.0f, stretch = 1.0f;
    uint32_t tint = 0xFFFFFF;
    float tint_amount = 0.0f;

    if (pose == POSE_HAPPY) {
        float jump = fabsf(sinf(G.time * 5.5f));
        bob -= jump * size * 0.06f;
        squash = 1.04f - jump * 0.06f;
        stretch = 0.96f + jump * 0.08f;
    } else if (pose == POSE_TIRED) {
        bob = size * 0.02f;
        tint = 0x8395A4;
        tint_amount = 0.17f;
    } else if (pose == POSE_HURT) {
        cx += sinf(G.time * 54.0f) * size * 0.025f;
        tint = 0xFFF2C2;
        tint_amount = 0.5f;
    } else if (pose == POSE_GUARD) {
        squash = 1.06f;
        stretch = 0.93f;
    }
    float w = size * squash, h = size * stretch;
    fill_ellipse(cx, ground + 2.0f, size * 0.26f, size * 0.045f, 0x120E0B, 0.38f);
    /* Tail-flame glow behind the body. */
    float tail_x = cx + (flip ? 1.0f : -1.0f) * size * 0.30f;
    float flicker = 0.75f + 0.25f * sinf(G.time * 9.0f) * sinf(G.time * 5.3f);
    glow(tail_x, ground - size * 0.50f, size * 0.20f, ORANGE, 0.22f * flicker);
    if (A.kilix_atlas.ok)
        sprite_draw(&A.kilix_atlas, kilix_frame(pose), KILIX_FRAMES, cx - w * 0.5f,
                    ground - h + bob, w, h, flip, tint, tint_amount, 1.0f);
    else
        sprite_draw(&A.kilix, 0, 1, cx - w * 0.5f, ground - h + bob, w, h, flip,
                    tint, tint_amount, 1.0f);
    for (int i = 0; i < 5; i++) {
        float phase = G.time * (2.0f + (float)i * 0.12f) + (float)i * 1.31f;
        float ex = tail_x + sinf(phase) * size * 0.025f;
        float ey = ground - size * 0.53f - fmodf(G.time * (11.0f + (float)i * 2.0f) +
                                                 (float)i * 21.0f, size * 0.25f);
        float pulse = 0.7f + 0.3f * sinf(phase);
        fill_circle(ex, ey, size * 0.012f + 1.0f, GOLD, 0.8f * pulse);
    }
}

void draw_rival(int index, float cx, float ground, float size, int pose, float lunge,
                uint32_t tint, float tint_amount, float alpha)
{
    index = clampi(index, 0, OPPONENT_COUNT - 1);
    const OpponentInfo *r = &OPPONENTS[index];
    float bob = sinf(G.time * (2.0f + (float)index * 0.12f) + (float)index) * size * 0.01f;
    float x = cx + lunge;
    if (pose == POSE_HURT) {
        x += sinf(G.time * 49.0f) * size * 0.03f;
        if (tint_amount <= 0.0f) { tint = 0xFFC9C2; tint_amount = 0.5f; }
    }
    fill_ellipse(x, ground + 2.0f, size * 0.30f, size * 0.05f, 0x120E0B, 0.38f * alpha);
    float squash = pose == POSE_GUARD ? 1.06f : 1.0f;
    float stretch = pose == POSE_GUARD ? 0.94f : 1.0f;
    float w = size * squash, h = size * stretch;
    if (A.rival_atlas[index].ok) {
        int frame = pose == POSE_ATTACK ? (fabsf(lunge) > size * 0.05f ? KF_POUNCE : KF_CROUCH)
                  : pose == POSE_HURT ? KF_HURT
                  : pose == POSE_TIRED ? KF_NAP
                  : pose == POSE_GUARD ? KF_CROUCH
                  : (((int)(G.time * 1.2f) & 1) ? KF_WALK : KF_IDLE);
        sprite_draw(&A.rival_atlas[index], frame, KILIX_FRAMES, x - w * 0.5f,
                    ground - h * ((float)r->ground / 320.0f) + bob, w, h,
                    false, tint, tint_amount, alpha);
    } else if (A.rival[index].ok) {
        /* The new plates stand on y=304 of 320. */
        float foot = 304.0f / 320.0f;
        if (pose == POSE_ATTACK) { w *= 1.04f; h *= 0.97f; }
        sprite_draw(&A.rival[index], 0, 1, x - w * 0.5f, ground - h * foot + bob, w, h,
                    false, tint, tint_amount, alpha);
    } else {
        uint32_t body = r->color & 0xFFFFFFu, accent = r->accent & 0xFFFFFFu;
        fill_ellipse(x, ground - size * 0.30f + bob, size * 0.30f, size * 0.26f, body, alpha);
        fill_circle(x - size * 0.10f, ground - size * 0.38f + bob, size * 0.05f, accent, alpha);
        fill_circle(x - size * 0.10f, ground - size * 0.38f + bob, size * 0.02f, INK, alpha);
    }
}

/* ---- overlays and the frame ---------------------------------------------- */

static void draw_toast(void)
{
    if (G.save_failed) {
        const char *msg = "Save failed - check disk space and permissions";
        float w = (float)text_width(msg, FONT_BODY) + 40.0f;
        rounded_rect((LW - w) * 0.5f, 58, w, 30, 8, 0x3A1216, 0.94f);
        text_center(LW / 2, 65, msg, CORAL, 1.0f, FONT_BODY);
    }
    if (G.toast_timer <= 0.0f || !G.toast[0] || G.screen == SCREEN_RANCH)
        return;
    float a = clampf(G.toast_timer * 3.0f, 0.0f, 1.0f);
    float w = clampf((float)text_width(G.toast, FONT_BODY) + 44.0f, 220.0f, 820.0f);
    float y = 62.0f - (1.0f - a) * 12.0f;
    rounded_rect((LW - w) * 0.5f + 2, y + 3, w, 36, 10, 0x000000, 0.3f * a);
    rounded_rect((LW - w) * 0.5f, y, w, 36, 10, 0x1B2C36, 0.96f * a);
    fill_rect((LW - w) * 0.5f + 10, y + 34, w - 20, 2, GOLD, 0.6f * a);
    text_wrapped((LW - w) * 0.5f + 22, y + 10, w - 44, G.toast, CREAM, a, FONT_BODY, 1, 1);
}

static void draw_demo_banner(void)
{
    float pulse = 0.6f + 0.4f * sinf(G.time * 3.0f);
    fill_rect(0, LH - 74, LW, 40, 0x0B1419, 0.80f);
    display_center(LW / 2, LH - 70, "Exhibition Match", GOLD, 1.0f, 30);
    text_center(LW / 2, LH - 26, "Press any key to play", CREAM, pulse, FONT_BODY);
}

static void draw_transition(void)
{
    float t = G.screen_time;
    if (t >= 0.30f) return;
    float k = smoothstep(0.0f, 0.30f, t);
    /* A warm wipe: the old frame's dusk slides off to the right. */
    float edge = k * (LW + 160.0f) - 80.0f;
    fill_rect(edge, 0, LW - edge + 2, LH, NIGHT, 1.0f - k * 0.35f);
    for (int i = 0; i < 6; i++) {
        float x = edge - (float)i * 10.0f;
        fill_rect(x, 0, 10, LH, color_mix(ORANGE, NIGHT, (float)i / 6.0f),
                  0.35f * (1.0f - (float)i / 6.0f) * (1.0f - k));
    }
}

void render_frame(void)
{
    /* Effects belong to the screen that spawned them. */
    static int last_screen = -1;
    if (G.screen != last_screen) {
        bool overlay_swap = (last_screen == (int)SCREEN_BATTLE || last_screen == (int)SCREEN_DRILL) &&
                            G.paused;
        if (!overlay_swap) particles_clear();
        last_screen = G.screen;
    }
    if (last_frame_time < 0.0f || G.time < last_frame_time)
        render_dt = 0.0f;
    else
        render_dt = clampf(G.time - last_frame_time, 0.0f, 0.1f);
    last_frame_time = G.time;
    particles_update(render_dt);
    hot_reset();
    sr_canvas_reset_clip(&canvas);
    sr_clear(&canvas, NIGHT);
    gfx_set_shake(0.0f, 0.0f);

    switch (G.screen) {
    case SCREEN_TITLE: draw_title(); break;
    case SCREEN_NAMING: draw_naming(); break;
    case SCREEN_RANCH: draw_ranch(); break;
    case SCREEN_TRAINING: draw_training(); break;
    case SCREEN_CARE: draw_care(); break;
    case SCREEN_ARENA: draw_arena(); break;
    case SCREEN_BATTLE: draw_battle(); break;
    case SCREEN_DRILL: draw_drill(); break;
    case SCREEN_ACADEMY: draw_academy(); break;
    case SCREEN_DOJO: draw_dojo(); break;
    case SCREEN_BANK: draw_bank(); break;
    case SCREEN_EVENT: draw_event(); break;
    case SCREEN_JOURNAL: draw_journal(); break;
    case SCREEN_CREDITS: draw_credits(); break;
    case SCREEN_CHAMPION: draw_champion(); break;
    case SCREEN_SETTINGS: draw_settings(); break;
    case SCREEN_HELP: draw_help(); break;
    case SCREEN_HALL: draw_hall(); break;
    default: draw_title(); break;
    }
    particles_draw();
    if (G.demo_active)
        draw_demo_banner();
    if (G.paused) {
        hot_reset();
        draw_pause();
    }
    draw_toast();
    if (!G.paused && !G.demo_active)
        draw_transition();
    gfx_present();
}

void render_reset_effects(void)
{
    particles_clear();
}

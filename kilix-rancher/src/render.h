/* Renderer-internal declarations shared by render*.c. */
#ifndef KILIX_RENDER_H
#define KILIX_RENDER_H

#include "gfx.h"

/* Frame order inside kilix_atlas.ppm and every rival atlas. */
enum { KF_IDLE, KF_WALK, KF_NAP, KF_CROUCH, KF_POUNCE, KF_HURT, KILIX_FRAMES };

/* Kilix poses the screens ask for. */
enum { POSE_IDLE, POSE_HAPPY, POSE_TIRED, POSE_ATTACK, POSE_HURT, POSE_GUARD };

typedef struct {
    Sprite ranch_bg, arena_bg, journal_bg, title_bg, hall_bg;
    Sprite kilix, kilix_atlas;
    Sprite rival[OPPONENT_COUNT];
    Sprite rival_atlas[OPPONENT_COUNT];
    Sprite care[ITEM_COUNT];
    Sprite icon[STAT_COUNT];
    Sprite trophy[SEASON_COUNT];
    Sprite rent;
    Sprite mg_board, mg_num[3], mg_flame, mg_bell, mg_shelter;
} Assets;

extern Assets A;

typedef struct {
    const char *key;
    const char *label;
    int code;                  /* key sent when clicked, 0 = not clickable */
} Hint;

#define FOOTER(...) do { \
        static const Hint hints_[] = { __VA_ARGS__ }; \
        draw_footer(hints_, (int)(sizeof hints_ / sizeof hints_[0])); \
    } while (0)

/* Shared widgets (render.c). */
uint32_t season_grade(void);
void draw_scene(const Sprite *backdrop, float darken);
void draw_weather(float strength);
void draw_header(const char *title);
void draw_footer(const Hint *hints, int count);
void draw_keycap(float x, float y, const char *key, int code);
void draw_row(float x, float y, float w, float h, const char *label,
              const char *detail, bool selected, bool enabled, int hot_id);
void draw_chip(float x, float y, const char *label, uint32_t color);
float draw_chip_right(float rx, float y, const char *label, uint32_t color);
void draw_kilix(float cx, float ground, float size, bool flip, int pose);
void draw_rival(int index, float cx, float ground, float size, int pose, float lunge,
                uint32_t tint, float tint_amount, float alpha);
void draw_stat_icon(int stat, float cx, float cy, float size);
void draw_stars(float x, float y, int filled, int total, float size);
void draw_money(float rx, float y);
void draw_bubble(float x, float y, float w, float h, float tail_x, const char *message);

/* Screens. */
void draw_title(void);
void draw_naming(void);
void draw_settings(void);
void draw_help(void);
void draw_hall(void);
void draw_journal(void);
void draw_credits(void);
void draw_champion(void);
void draw_event(void);
void draw_pause(void);
void draw_ranch(void);
void draw_training(void);
void draw_care(void);
void draw_arena(void);
void draw_academy(void);
void draw_dojo(void);
void draw_bank(void);
void draw_battle(void);
void draw_drill(void);

/* Presentation clock shared by animated screens. */
extern float render_dt;

#endif

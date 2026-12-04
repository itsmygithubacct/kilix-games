/*
 * Kilix JPAK: Deep Salvage
 *
 * A side-scrolling jetpack platformer for Kitty-protocol terminals.
 * Shared types for the simulation (levels, physics, entities, bosses) and
 * the presentation layers (render, ui, sound, terminal).
 */
#ifndef KILIX_JPAK_H
#define KILIX_JPAK_H

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#include "kitty_keyboard.h"

#define KJ_VERSION "1.0.0"

#define TILE 16
#define TICK_DT (1.0f / 60.0f)
#define MAX_LW 220
#define MAX_LH 72
#define MAX_ENTITIES 640
#define MAX_SHOTS 48
#define MAX_PARTICLES 700
#define MAX_POPUPS 16

#define WORLD_COUNT 4
#define LEVELS_PER_WORLD 5     /* three stages, a boss arena, a secret vault */
#define LEVEL_COUNT (WORLD_COUNT * LEVELS_PER_WORLD)
#define RELICS_PER_LEVEL 3

/* Player hitbox, in world pixels. */
#define PW 10
#define PH 14

enum {
    KEY_ENTER = 1000, KEY_BACKSPACE, KEY_TAB, KEY_ESC,
    KEY_UP, KEY_DOWN, KEY_RIGHT, KEY_LEFT
};

enum {
    GS_TITLE,
    GS_MAP,
    GS_SETTINGS,
    GS_HELP,
    GS_INTRO,
    GS_PLAY,
    GS_PAUSE,
    GS_RESULTS,
    GS_GAMEOVER,
    GS_VICTORY,
    GS_RECORDS,
    GS_COUNT
};

enum { LK_STAGE, LK_BOSS, LK_SECRET };

/* Terrain.  Each is a semantic cell drawn by render.c and given exactly one
 * behaviour by physics.c / game.c. */
enum {
    T_EMPTY,
    T_SOLID,        /* #  */
    T_BACK,         /* +  background wall, no collision */
    T_PLATFORM,     /* =  one-way, stand on top */
    T_SPIKE_UP,     /* ^  */
    T_SPIKE_DOWN,   /* v  */
    T_LIQUID,       /* ~  molten scrap / plasma: lethal */
    T_WATER,        /* w  swimmable */
    T_CRACKED,      /* C  solid until shot */
    T_FAKE,         /* F  drawn solid, passable: secrets */
    T_CONV_L,       /* <  */
    T_CONV_R,       /* >  */
    T_CRUMBLE,      /* _  gives way shortly after landing */
    T_SPRING,       /* S  */
    T_FAN,          /* !  updraft column above */
    T_LASER,        /* L  ceiling emitter, timed beam downward */
    T_THORN,        /* %  bramble: hurts on touch */
    TILE_KIND_COUNT
};

enum {
    E_NONE,
    /* pickups */
    E_BOLT, E_RELIC, E_HEART, E_CHECKPOINT, E_EXIT, E_ONEUP, E_HINT,
    /* moving platforms */
    E_PLAT_H, E_PLAT_V,
    /* enemies */
    E_CRAWLER, E_HOPPER, E_TURRET, E_BAT, E_SPORE, E_BEETLE, E_SENTINEL,
    E_DRIPPER,
    /* boss-owned */
    E_BOSS, E_DEBRIS, E_SHOCKWAVE, E_ORB,
    E_KIND_COUNT
};

enum { BOSS_CRANE, BOSS_WARDEN, BOSS_THORNBACK, BOSS_HOARDER, BOSS_COUNT };

enum { DIFF_EASY, DIFF_NORMAL, DIFF_HARD, DIFF_COUNT };

enum {
    SFX_MENU,
    SFX_JET,
    SFX_BOLT,
    SFX_PICKUP,
    SFX_JUMP,
    SFX_SHOOT,
    SFX_STOMP,
    SFX_ENEMY_HIT,
    SFX_EXPLODE,
    SFX_HURT,
    SFX_RELIC,
    SFX_SECRET,
    SFX_CHECKPOINT,
    SFX_SPRING,
    SFX_BREAK,
    SFX_LAND,
    SFX_EXIT,
    SFX_CLEAR,
    SFX_LIFE,
    SFX_GAMEOVER,
    SFX_VICTORY,
    SFX_BOSS_ROAR,
    SFX_BOSS_HIT,
    SFX_ZAP,
    SFX_SPLASH,
    SFX_SELECT,
    SFX_COUNT
};

enum {
    PART_SPARK,
    PART_FLAME,
    PART_SMOKE,
    PART_DUST,
    PART_DEBRIS,
    PART_GLOW,
    PART_BUBBLE,
    PART_RING
};

typedef struct {
    uint8_t kind;
    int16_t x, y;            /* tile coordinates */
    int8_t arg;              /* per-kind parameter (direction, range) */
} EntSpawn;

/* A parsed level.  Static terrain plus entity spawns. */
typedef struct {
    int index;
    int world;
    int kind;                /* LK_* */
    int boss;                /* BOSS_* for LK_BOSS */
    int w, h;
    uint8_t t[MAX_LH][MAX_LW];
    uint16_t secret_id[MAX_LH][MAX_LW];   /* 0 or region id for F cells */
    int spawn_x, spawn_y;
    int exit_x, exit_y;
    int ent_count;
    EntSpawn ents[MAX_ENTITIES];
    int bolt_total, relic_total, secret_total, enemy_total;
    const char *name;
    const char *tagline;
    const char *const *hints;
    int hint_count;
} Level;

typedef struct {
    const char *name;
    const char *tagline;
    int world, kind, boss;
    const char *const *rows;
    const char *const *hints;
} LevelDef;

/* Mutable terrain: what has broken, crumbled or been discovered. */
typedef struct {
    float timer[MAX_LH][MAX_LW];     /* crumble / regrow countdown */
    uint8_t state[MAX_LH][MAX_LW];   /* 0 intact, 1 crumbling, 2 gone */
    bool lasers_on;
    float laser_clock;
} TileState;

/* A solid rectangle that moves (platforms, the crane's body top...). */
typedef struct {
    float x, y, w, h, vx, vy;
    int owner;
} Mover;

typedef struct {
    bool left, right, up, down;
    bool jump, shoot;
    bool jump_pressed, shoot_pressed;
    bool aim_valid;
    float aim_x, aim_y;      /* world-space aim point (mouse) */
} Input;

typedef struct {
    float x, y, vx, vy;      /* x, y: top-left of the hitbox */
    int facing;
    bool grounded, in_water, jetting, on_spring, in_fan;
    float fuel, max_fuel;
    float coyote, jump_buffer;
    bool jump_cut_ready;     /* a jump is rising and may be cut short */
    bool jet_ready;          /* jump was released or a jump didn't start */
    float jet_ramp;
    int riding;              /* mover index or -1 */
    float ground_vx;         /* conveyor / platform carry */
    /* cosmetic, but stored with the player so the renderer stays stateless */
    float anim, squash, land_impact, air_time;
} Player;

typedef struct {
    bool landed, jumped, jet_started, jet_stopped, sprung, splashed, bonked;
    float land_speed;
} PhysEvents;

typedef struct {
    bool active;
    uint8_t kind;
    float x, y, w, h, vx, vy;
    float home_x, home_y;
    float t, t2, flash, stun;
    int hp, dir, state, arg;
    int spawn_index;
    bool grounded;
} Entity;

typedef struct {
    bool active, hostile;
    float x, y, vx, vy, life;
    int kind;                /* 0 bolt, 1 enemy pellet, 2 shard, 3 seed */
} Shot;

typedef struct {
    bool active;
    float x, y, vx, vy, life, max_life, size, gravity;
    uint32_t color;
    int kind;
} Particle;

typedef struct {
    bool active;
    float x, y, life;
    char text[16];
    uint32_t color;
} Popup;

typedef struct {
    bool active;
    int type;
    int hp, max_hp;
    int phase;               /* 1 or 2 */
    int state;
    float x, y, w, h, vx, vy;
    float t, timer, t2, flash, intro, dying;
    int dir;
    float aim_x, aim_y;
    float arm_angle, sweep;
    int anchor, pattern;
    bool defeated, vulnerable;
} Boss;

typedef struct {
    int volume;              /* 0..10 */
    bool music, sfx;
    int difficulty;
    bool shake, particles;
    bool mouse_aim;
} Settings;

typedef struct {
    bool cleared;
    uint8_t relics;          /* bit mask */
    uint8_t secrets;         /* bit mask of secret regions found */
    int best_time_ms;        /* 0 = none */
    int best_bolts;
} LevelRecord;

typedef struct {
    int high_score;
    int total_clears;
    int total_deaths;
    int total_bolts;
    int bosses;
    int victories;
    int play_seconds;
    int unlocked;            /* highest playable campaign index (stages+bosses) */
    LevelRecord level[LEVEL_COUNT];
} Profile;

typedef struct {
    float x, y;              /* top-left of the view in world pixels */
    float shake, shake_x, shake_y;
    float look;              /* smoothed facing lookahead */
} Camera;

/* Menu hit regions published by the UI renderer for mouse hover/click. */
#define MAX_HOTSPOTS 24
typedef struct {
    float x, y, w, h;        /* logical pixels */
    int id;
} Hotspot;

typedef struct {
    int state, prev_state;
    int W, H;                /* framebuffer pixels */
    int view_w, view_h;      /* logical pixels */
    int pixel_scale;
    bool quit, headless, demo, practice;
    uint32_t rng, fx_rng;
    uint64_t ticks;
    float scene_time, state_timer, idle_timer;

    Level level;
    TileState ts;
    Player player;
    Entity ents[MAX_ENTITIES];
    int ent_count;
    Mover movers[64];
    int mover_count;
    Shot shots[MAX_SHOTS];
    Particle parts[MAX_PARTICLES];
    Popup popups[MAX_POPUPS];
    Boss boss;
    Camera cam;
    Input in;

    int level_index;
    int hearts, max_hearts, lives;
    int score, run_score_at_level_start;
    int bolts, bolts_level, relics_level, secrets_level, kills_level;
    uint8_t relic_mask, secret_mask;
    int deaths_level;
    float level_time;
    float shoot_cd, hurt_timer, dead_timer, hitstop;
    bool dead;
    float checkpoint_x, checkpoint_y;
    int checkpoint_ent;
    float flash, flash_color_t;
    uint32_t flash_color;
    float banner_timer;
    char banner[48];
    bool exit_open, level_done;
    float exit_timer;

    /* results */
    int clear_bonus_time, clear_bonus_relics, clear_bonus_bolts;
    bool new_record;

    /* menus */
    int menu, map_world, map_sel, settings_sel, help_page, pause_sel;
    int demo_next;
    int records_page;
    float menu_anim;
    float transition;        /* 1 → 0 fade-in after a state change */
    int pending_state;
    Hotspot hotspots[MAX_HOTSPOTS];
    int hotspot_count;
    int hover;
    float mouse_x, mouse_y;  /* logical pixels */
    bool mouse_seen;

    Settings settings;
    Profile profile;
    bool profile_dirty;

    /* held-key bookkeeping */
    bool held_controls;
    bool k_left, k_right, k_up, k_down, k_jump, k_shoot;
    float l_left, l_right, l_up, l_down, l_jump, l_shoot;
    bool pad_left, pad_right, pad_up, pad_down, pad_jump, pad_shoot;
    bool mouse_fire;
    bool prev_jump, prev_shoot;
    bool scripted;           /* tests and the demo drive G.in directly */
} GameState;

extern GameState G;

/* levels.c */
const LevelDef *level_def(int index);
bool level_parse(int index, Level *out, char *error, size_t error_len);
const char *world_name(int world);
const char *level_code(int index, char *buf, size_t len);
int level_campaign_next(int index);
bool level_is_secret(int index);

/* physics.c */
bool phys_solid_at(const Level *L, const TileState *ts, int tx, int ty);
int phys_tile(const Level *L, int tx, int ty);
bool phys_rect_hits_solid(const Level *L, const TileState *ts,
                          float x, float y, float w, float h);
bool phys_rect_touches(const Level *L, float x, float y, float w, float h,
                       int tile);
bool phys_hazard(const Level *L, const TileState *ts,
                 float x, float y, float w, float h);
bool phys_laser_at(const Level *L, const TileState *ts, int tx, int ty);
void phys_player_reset(Player *p, float x, float y);
void phys_player_step(const Level *L, const TileState *ts,
                      const Mover *movers, int mover_count,
                      Player *p, const Input *in, float dt, PhysEvents *ev);
void phys_tiles_step(const Level *L, TileState *ts, float dt);
void phys_tiles_reset(const Level *L, TileState *ts);

/* game.c */
float clampf(float value, float low, float high);
float frand(void);
float fxrand(void);
void game_init(int width, int height, uint32_t seed);
void game_shutdown(void);
void game_set_view(int width, int height);
void game_start_level(int index);
void game_tick(void);
void game_handle_key(int key);
void game_handle_mouse(float x, float y, int button, int action, int wheel);
void game_set_held(bool available, bool left, bool right, bool up, bool down,
                   bool jump, bool shoot);
void game_set_pad(bool left, bool right, bool up, bool down, bool jump,
                  bool shoot);
void game_goto(int state);
void game_hurt(const char *why);
void game_kill_player(const char *why);
void game_add_score(int points, float x, float y);
void game_spawn_particles(float x, float y, int count, int kind,
                          uint32_t color, float speed, float life);
void game_popup(float x, float y, const char *text, uint32_t color);
void game_shake(float amount);
void game_start_demo(void);
void game_apply_settings(void);
bool game_level_unlocked(int index);
int game_difficulty_hearts(void);
void game_force_clear(void);

/* entities.c */
void ents_spawn_all(void);
void ents_step(float dt);
void ents_lift_step(Entity *e, float dt);
void ents_damage(Entity *e, int amount, float from_x);
bool ents_stompable(const Entity *e);
void shots_step(float dt);
void shot_fire(float x, float y, float vx, float vy, bool hostile, int kind);
const char *ent_name(int kind);
Entity *ent_alloc(int kind);

/* boss.c */
void boss_init(int type, float x, float y);
void boss_step(float dt);
void boss_damage(int amount, float hit_x, float hit_y);
const char *boss_name(int type);
const char *boss_title(int type);
bool boss_hits_rect(float x, float y, float w, float h);
bool boss_shot_hits(float x, float y, float vx, float vy);
int boss_shields(float *xs, float *ys, int cap);
bool boss_is_intro(void);
bool boss_is_telling(void);
bool boss_is_attacking(void);
bool boss_is_faded(void);
bool boss_is_dying(void);

/* bot.c */
void bot_reset(void);
void bot_prepare(int level_index, double budget_ms);
void bot_shutdown(void);
void bot_think(Input *in);
void bot_measure(bool on);
bool bot_ready(void);
int bot_min_window(float *x, float *y);
typedef struct {
    bool exit_reachable;
    int relics_reachable, relics_total;
    int bolts_reachable, bolts_total;
    int checkpoints_reachable, checkpoints_total;
    int states;
    int missing_count;               /* unreachable pickups, for level authors */
    int16_t missing_x[16], missing_y[16];
} Reach;
void validate_reach(const Level *L, Reach *out);

/* profile.c */
void profile_defaults(Settings *s, Profile *p);
size_t profile_encode(const Settings *s, const Profile *p, char *out, size_t cap);
bool profile_decode(const char *text, size_t len, Settings *s, Profile *p);
void profile_load(void);
void profile_save(void);

/* render.c */
bool render_init(int width, int height);
bool render_resize(int width, int height);
void render_shutdown(void);
void render_frame(void);
uint8_t *render_fb(void);
bool render_dump_ppm(const char *path);
void render_level_changed(void);
void render_screen_to_logical(float sx, float sy, float *lx, float *ly);

/* art.c */
enum { ART_TITLE, ART_BG1, ART_BG2, ART_BG3, ART_BG4,
       ART_BOSS1, ART_BOSS2, ART_BOSS3, ART_BOSS4, ART_PORTRAIT,
       ART_KILIX, ART_ENEMIES, ART_ITEMS,
       ART_TILES1, ART_TILES2, ART_TILES3, ART_TILES4, ART_COUNT };
void art_init(void);
void art_shutdown(void);
bool art_ready(int id);
const uint8_t *art_pixels(int id, int *w, int *h);

/* term.c */
typedef struct {
    int kind;                /* 1 key, 2 mouse */
    kittykb_event key;
    float mx, my;            /* framebuffer pixels */
    int button, action, wheel;
} TermEvent;
enum { PAD_A = 1, PAD_B = 2, PAD_X = 4, PAD_Y = 8, PAD_START = 16,
       PAD_UP = 32, PAD_DOWN = 64, PAD_LEFT = 128, PAD_RIGHT = 256 };
bool term_init(int *out_width, int *out_height);
bool term_check_resize(int *out_width, int *out_height);
void term_present(const uint8_t *rgba, int width, int height);
int term_read_input(void);
bool term_next_event(TermEvent *event);
bool term_key_down(uint32_t key);
bool term_has_release_events(void);
void term_poll_gamepads(unsigned *pressed, unsigned *held);
void term_shutdown(void);
void term_emergency_restore(void);

/* sound.c */
bool sound_init(void);
void sound_shutdown(void);
void sound_set_volume(float master, bool sfx, bool music);
void sound_play(int id, float volume, float pitch);
void sound_jet(bool active, float intensity);
void sound_music(int track);   /* -1 silence, 0 title, 1..4 worlds, 5 boss */
void sound_tick(float dt);
bool sound_selftest(char *error, size_t len);

#endif

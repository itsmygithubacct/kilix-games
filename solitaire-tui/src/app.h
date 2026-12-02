/* app.h - the whole interactive game: screens, input, animation, drawing. */
#ifndef KS_APP_H
#define KS_APP_H

#include "cards.h"
#include "layout.h"
#include "rules.h"
#include "soft_raster.h"

#include <stdbool.h>
#include <stdint.h>

enum { UNDO_MAX = 400, MAX_PARTICLES = 600, MAX_BUTTONS = 48, MAX_POPUPS = 12 };

typedef enum Screen {
    SCR_TITLE = 0, SCR_PICK, SCR_GAME, SCR_STATS, SCR_SETTINGS, SCR_HELP
} Screen;

typedef enum Overlay { OV_NONE = 0, OV_PAUSE, OV_WIN, OV_CONFIRM } Overlay;

typedef enum AnimSpeed { ANIM_RELAXED = 0, ANIM_NORMAL, ANIM_BRISK, ANIM_INSTANT, ANIM_COUNT } AnimSpeed;

typedef struct Settings {
    uint8_t volume;        /* 0..10 */
    uint8_t back;          /* 0..BACK_COUNT-1 */
    uint8_t table;         /* 0..TABLE_COUNT-1 */
    uint8_t anim;          /* AnimSpeed */
    uint8_t auto_play;     /* safe cards fly home by themselves */
    uint8_t four_color;
    uint8_t show_timer;
    uint8_t last_variant;
} Settings;

typedef struct VStats {
    uint32_t played, won, streak, best_streak;
    uint32_t best_time;    /* seconds, 0 = none */
    uint32_t best_moves;   /* 0 = none */
    int32_t best_score;
    uint32_t total_time;
} VStats;

typedef struct Vis {
    float x, y;            /* drawn position */
    float fx, fy;          /* tween start */
    float tx, ty;          /* tween end (layout target) */
    float t, dur, delay;
    float flip;            /* 0..1 while turning over */
    float wiggle;          /* invalid-move shake, seconds left */
    uint32_t seq;          /* start order while moving: later draws on top */
    bool moving, flipping, shown_up, placed;
} Vis;

typedef struct Particle {
    float x, y, vx, vy, life, max, size, spin;
    uint32_t color;
    uint8_t kind;          /* 0 spark, 1 suit confetti */
    uint8_t suit;
} Particle;

typedef struct Popup { float x, y, t; int value; char text[24]; } Popup;

typedef struct Flyer { float x, y, vx, vy, spin, spin_v; int face; bool live; } Flyer;

typedef enum ButtonStyle { BS_MENU = 0, BS_HUD, BS_ARROW, BS_TILE, BS_ROW, BS_SMALL } ButtonStyle;

typedef struct Button {
    float x, y, w, h;
    int action;
    int arg;
    bool enabled;
    bool focusable;            /* reachable with the arrow keys */
    uint8_t style;
    char label[40];
} Button;

typedef struct App {
    Screen screen;
    Overlay overlay;
    float overlay_t, screen_t;
    Settings set;
    VStats stats[V_COUNT];

    Game g;
    Game *undo;               /* UNDO_MAX snapshots, heap */
    int undo_n;
    bool game_live;           /* a deal is on the table */
    bool counted;             /* this deal already counts as played */
    bool won_recorded;
    double elapsed;
    bool timer_on;

    Layout L;
    CardSet cs;
    CardSet title_cs;         /* showcase cards on the title and settings */
    int cs_w;                 /* card width the sprites were built for */
    sr_canvas bg;             /* table background scaled to the screen */
    sr_canvas layer;          /* cached table + resting cards (see draw_game) */
    uint64_t layer_key;       /* what the cached layer shows; 0 = nothing */
    uint32_t layout_gen;      /* bumped whenever the layout or theme changes */
    sr_canvas bg_dim;         /* the background under a menu's dimming, cached */
    float bg_dim_val;
    uint32_t bg_dim_gen;
    sr_canvas mini[V_COUNT];  /* picker previews, drawn once per tile size */
    uint32_t mini_key[V_COUNT];
    int bg_key;               /* table index + size the bg was built for */
    sr_canvas title_bg;
    int title_key;
    sr_canvas table_src[TABLE_COUNT];
    sr_canvas title_src;
    bool table_loaded[TABLE_COUNT];

    Vis vis[MAX_CARDS];
    uint32_t vis_seq;
    bool snap_next;           /* place cards without animating (resize) */

    /* pointer */
    float mx, my;
    bool mouse_in;
    int press_pile, press_idx;     /* -1 when not pressing */
    float press_x, press_y, grab_dx, grab_dy;
    bool dragging;
    int drop_pile;
    double last_click_time;

    /* keyboard */
    int focus_pile, focus_idx;
    int held_pile, held_idx;       /* keyboard pick-up, -1 none */
    bool keyboard_mode;

    /* hints */
    Move hint;
    float hint_t;
    int hint_index;

    /* automatic play and the win */
    float auto_cool;
    bool finishing;
    float win_t;
    Flyer fly[MAX_CARDS];
    int fly_order[MAX_CARDS];
    int fly_count, fly_next;
    float fly_timer;
    bool new_best_time, new_best_score, new_best_moves;

    /* effects */
    Particle parts[MAX_PARTICLES];
    int nparts;
    Popup popups[MAX_POPUPS];
    float shake;
    char toast[120];
    float toast_t;
    bool stuck_warned;
    uint64_t fx_rng;

    /* menus */
    Button buttons[MAX_BUTTONS];
    int nbuttons;
    int hover;                 /* index into buttons, -1 */
    int menu_index;
    int pick_index;
    int settings_index;
    int help_page;
    int stats_page;
    int confirm_action;
    Screen return_screen;

    /* the player's own deal, set aside while the demo plays */
    Game stash_g;
    bool stash_live, stash_counted;
    double stash_elapsed;
    float deal_delay[MAX_CARDS];

    /* attract mode */
    float idle_t;
    bool demo;
    Autoplayer *ap;
    float demo_t;

    bool dirty;
    bool quit;
    bool headless;
    bool has_saved_game;
    bool save_pending;
    float save_t;
    double time;
    uint32_t seed_counter;
    uint32_t fixed_seed;       /* --seed: first deal uses this */
    bool use_fixed_seed;
    uint64_t frames;
} App;

/* actions for buttons */
enum {
    ACT_NONE = 0, ACT_CONTINUE, ACT_NEW_GAME, ACT_PICK, ACT_STATS, ACT_SETTINGS, ACT_HELP,
    ACT_QUIT, ACT_UNDO, ACT_HINT, ACT_MENU, ACT_RESUME, ACT_RESTART, ACT_TITLE, ACT_FINISH,
    ACT_PLAY_VARIANT, ACT_BACK, ACT_SETTING_PREV, ACT_SETTING_NEXT, ACT_SETTING_ROW,
    ACT_PAGE_PREV, ACT_PAGE_NEXT, ACT_RESET_STATS, ACT_CONFIRM_YES, ACT_CONFIRM_NO,
    ACT_NEW_DEAL
};

/* key codes the app understands (kitty PUA values for specials) */
enum {
    K_ESC = 0xe000, K_ENTER = 0xe001, K_TAB = 0xe002, K_BACKSPACE = 0xe003,
    K_DELETE = 0xe005, K_LEFT = 0xe006, K_RIGHT = 0xe007, K_UP = 0xe008, K_DOWN = 0xe009,
    K_PGUP = 0xe00a, K_PGDN = 0xe00b, K_HOME = 0xe00c, K_END = 0xe00d, K_F1 = 0xe014,
    K_F2 = 0xe015
};
enum { KM_SHIFT = 1, KM_ALT = 2, KM_CTRL = 4 };

void app_init(App *a, bool headless);
void app_shutdown(App *a);
void app_resize(App *a, int w, int h);
void app_update(App *a, float dt);
void app_key(App *a, uint32_t key, uint32_t mods);
void app_mouse_move(App *a, float x, float y);
void app_mouse_down(App *a, float x, float y, int button);
void app_mouse_up(App *a, float x, float y, int button);
void app_mouse_wheel(App *a, int dy);
void app_mouse_leave(App *a);
void app_render(App *a, sr_canvas *fb);
bool app_wants_frame(const App *a);   /* something is changing on screen */

/* game control (also used by tests) */
void app_new_game(App *a, Variant v, uint32_t seed);
uint32_t app_random_seed(App *a);
bool app_player_move(App *a, Move m);       /* with undo, sound, stats */
bool app_undo(App *a);
void app_show_hint(App *a);
bool app_animating(const App *a);
void app_settle(App *a);                     /* finish every animation now */
void app_layout(App *a);
void app_save_now(App *a);
const char *app_table_name(int table);

/* draw.c */
void ui_build(App *a);
void draw_app(App *a, sr_canvas *fb);

/* sound.c */
typedef enum Sound {
    SND_PLACE = 0, SND_PICK, SND_FLIP, SND_SHUFFLE, SND_TICK, SND_HOME, SND_INVALID,
    SND_CLICK, SND_HINT, SND_UNDO, SND_STUCK, SND_WIN, SND_START, SND_COUNT
} Sound;
bool sound_init(bool offline);
void sound_shutdown(void);
void sound_play(Sound s, float gain, float pitch);
void sound_set_volume(int volume);   /* 0..10 */
void sound_update(float dt);
int  sound_loaded(void);
int  sound_expected(void);

/* save.c */
void save_defaults(App *a);
bool save_load(App *a);
bool save_write(App *a);

#endif

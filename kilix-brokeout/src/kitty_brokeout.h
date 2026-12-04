/*
 * Kilix Brokeout - kitty-protocol brick breaker.
 */
#ifndef KITTY_BROKEOUT_H
#define KITTY_BROKEOUT_H

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#include "kitty_keyboard.h"

#define TICK_DT  (1.0f / 60.0f)
#define TICK_MS  16.666666f

#define MAX_BRICKS    192
#define MAX_BALLS     5
#define MAX_PARTICLES 900
#define MAX_POWERUPS  24
#define MAX_STARS     180
#define MAX_SHOTS     24
#define MAX_POPUPS    24
#define MAX_UI_ROWS   12

enum {
    KEY_ENTER = 1000, KEY_BACKSPACE, KEY_TAB, KEY_ESC,
    KEY_UP, KEY_DOWN, KEY_RIGHT, KEY_LEFT,
    KEY_PAGE_UP, KEY_PAGE_DOWN
};

enum {
    GS_TITLE,
    GS_CONTROLS,            /* the help screens */
    GS_PLAYING,
    GS_PAUSED,
    GS_LEVEL_CLEAR,
    GS_BALL_LOST,
    GS_GAMEOVER,
    GS_SETTINGS,
    GS_RECORDS,
    GS_VICTORY
};
#define GS_HELP GS_CONTROLS

/* Who plays. YOU is the keyboard, NEURAL the trained network in player.c,
   AUTOPILOT the scripted game_autopilot_tick(). */
enum { PLAYER_YOU, PLAYER_NEURAL, PLAYER_AUTOPILOT, PLAYER_COUNT };

/* Game modes. ENDLESS is the procedural run the neural player was trained
   on; CAMPAIGN plays the designed levels in levels.c; RUSH is a timed score
   attack over procedural waves. */
enum { MODE_CAMPAIGN, MODE_ENDLESS, MODE_RUSH, MODE_COUNT };
enum { DIFF_EASY, DIFF_NORMAL, DIFF_HARD, DIFF_COUNT };

/* Menus. The title is a main menu, P/Esc pauses, game over offers the same
   way out. The game is left through QUIT (or Ctrl+C), not a key. */
enum { MENU_START, MENU_MODE, MENU_ZONE, MENU_PLAYER, MENU_SETTINGS, MENU_HELP,
       MENU_RECORDS, MENU_QUIT, MENU_ROWS };
enum { PAUSE_RESUME, PAUSE_RESTART, PAUSE_SETTINGS, PAUSE_HELP, PAUSE_MENU,
       PAUSE_QUIT, PAUSE_ROWS };
enum { OVER_AGAIN, OVER_MENU, OVER_QUIT, OVER_ROWS };
enum { SET_VOLUME, SET_MUTE, SET_DIFFICULTY, SET_SHAKE, SET_PARTICLES, SET_MOUSE,
       SET_BACKDROP, SET_BACK, SET_ROWS };
/* Backdrops: the art, or plain gradients that keep frames small where they
   travel inline through the terminal (tmux, no shared memory). AUTO picks. */
enum { BACKDROP_AUTO, BACKDROP_ART, BACKDROP_PLAIN, BACKDROP_COUNT };
#define HELP_PAGES 3

enum {
    BRICK_NORMAL,
    BRICK_METAL,
    BRICK_EXPLOSIVE,
    BRICK_SPEED,
    BRICK_GOLD,
    BRICK_COUNT
};

/* The first four are the capsules the neural player was trained with; its
   capsule feature sees every later type as the last of those. */
enum {
    PU_WIDE,
    PU_SLOW,
    PU_MULTI,
    PU_SHIELD,
    PU_LASER,
    PU_CATCH,
    PU_FIRE,
    PU_LIFE,
    PU_SHRINK,
    PU_FAST,
    PU_COUNT
};

enum {
    SND_PADDLE,
    SND_BRICK,
    SND_METAL,
    SND_EXPLODE,
    SND_POWERUP,
    SND_LAUNCH,
    SND_LOSE,
    SND_CLEAR,
    SND_MENU,
    SND_LASER,
    SND_BAD,
    SND_LIFE,
    SND_TICK,
    SOUND_COUNT
};

typedef struct {
    bool alive;
    int type;
    int hits, maxHits;
    float x, y, w, h;
    float pulse;
    float homeX;            /* drifting bricks swing around homeX */
    float driftAmp, driftSpeed, driftPhase;
    float spawnDelay;       /* level intro: seconds before it drops in */
    int tint;               /* row colour, 0..5 of the zone palette */
} Brick;

typedef struct {
    bool active;
    bool attached;
    float x, y, vx, vy, radius;
    float speed;
    float trailX[10], trailY[10];
    int trailHead;
    float catchOffset;      /* attached: x offset from the paddle centre */
    float catchTimer;       /* caught by CATCH: auto-release countdown */
    float squash;           /* 0..1 visual impact squash */
} Ball;

typedef struct {
    float x, y, w, h;
    float moveAxis;
    float intentTimer;
    float wideTimer;
    float shieldTimer;
    float shrinkTimer;
    float laserTimer;
    float catchTimer;
    float laserCooldown;
    float squash;           /* visual bounce when struck */
    float baseW;            /* normal width at the current scale */
} Paddle;

typedef struct {
    bool active;
    int type;
    float x, y, vy;
    float phase;
} Powerup;

typedef struct {
    bool active;
    float x, y, vx, vy;
    float life, maxLife, size;
    uint32_t color;
    int kind;               /* 0 spark, 1 shard, 2 ember, 3 ring */
    float angle, spin;
} Particle;

typedef struct {
    bool active;
    float x, y;
} Shot;

typedef struct {
    bool active;
    float x, y, life, maxLife;
    uint32_t color;
    int big;
    char text[24];
} Popup;

typedef struct {
    float x, y;
    uint8_t brightness;
    float phase, speed;
    int size;
} Star;

/* A clickable rectangle the renderer laid out last frame. */
typedef struct {
    float x, y, w, h;
    int row;
} UiRect;

typedef struct {
    int volume;             /* 0..10 */
    bool muted;
    int difficulty;         /* DIFF_* */
    bool shake;
    bool fullParticles;
    bool mouse;
    int backdrop;           /* BACKDROP_* */
    int player;
    int mode;
} Settings;

#define RECORDS_PER_MODE 10
typedef struct {
    int score;
    int level;
    int difficulty;
    uint32_t day;           /* days since 1970-01-01 */
} Record;

typedef struct {
    Record top[MODE_COUNT][RECORDS_PER_MODE];
    uint32_t games, bricks, levels, capsules, bestCombo, seconds, victories;
    int campaignReached;    /* highest campaign level reached, 1-based */
} Records;

/* Per-level tally shown on the clear screen. */
typedef struct {
    int bricks, timeBonus, livesBonus, perfectBonus, total;
    bool perfect;
} Tally;

typedef struct {
    int state;
    int W, H;
    bool quit, headless;
    bool renderTest;        /* headless, but draw the cosmetic effects */
    bool inlineFrames;      /* frames are sent inline: AUTO backdrops are plain */

    float scale;
    float playX, playY, playW, playH;

    Paddle paddle;
    Ball balls[MAX_BALLS];
    Brick bricks[MAX_BRICKS];
    Powerup powerups[MAX_POWERUPS];
    Particle particles[MAX_PARTICLES];
    Shot shots[MAX_SHOTS];
    Popup popups[MAX_POPUPS];
    Star stars[MAX_STARS];
    int numBricks, numStars;

    int score, highScore, savedHighScore, level, lives;
    int combo, levelCombo;
    float comboTimer;
    float stateTimer;
    float levelTimer;
    float introTimer;       /* level intro: bricks drop in */
    float launchAngle;
    float speedBoostTimer;
    float fireTimer;
    float slowTimer;
    float screenFlash;
    float cameraShake;
    float hitStop;          /* interactive only: frames freeze briefly */
    float slowMo;           /* interactive only: last-brick slow motion */
    float rushTime;         /* RUSH: seconds left */
    float displayScore;     /* rolling HUD counter */
    int frameCount;
    bool soundEnabled;
    bool heldControls, heldLeft, heldRight;
    int player;             /* PLAYER_* chosen on the menu */
    int controller;         /* PLAYER_* in control now (N swaps YOU and player) */
    int mode, difficulty;   /* of the run being played */
    int startZone;          /* campaign zone chosen on the menu, 0-based */
    int menuRow, pauseRow, overRow, setRow, helpPage, recordsMode;
    int pausedFrom;         /* GS_* that Resume returns to */
    int returnState;        /* GS_* that settings/help/records go back to */
    bool demo;              /* attract mode: a computer plays behind the title */
    float idleTimer;        /* title idle time before the demo starts */
    bool assisted;          /* a computer player held the paddle this run */
    bool lostThisLevel;
    bool newRecord;
    int recordRank;         /* 0-based rank of the finished run, -1 none */
    Tally tally;

    /* mouse, in framebuffer pixels */
    bool mouseSeen;
    float mouseX, mouseY;
    float mouseIdle;        /* seconds since the pointer moved */
    UiRect ui[MAX_UI_ROWS];
    int uiCount;

    /* the current run */
    uint32_t runBricks, runCapsules, runBestCombo;
    float runSeconds;

    Settings settings;
    Records records;

    uint32_t rng;           /* gameplay randomness */
    uint32_t fxRng;         /* cosmetic randomness: never changes the game */
} GameState;

extern GameState G;
extern const char *POWERUP_NAMES[PU_COUNT];
extern const char *PLAYER_NAMES[PLAYER_COUNT];
extern const char *MODE_NAMES[MODE_COUNT];
extern const char *DIFF_NAMES[DIFF_COUNT];

/* ---------- utilities / game ---------- */
void frand_seed(uint32_t seed);
float frandf(void);
float fxrandf(void);
float clampf(float v, float lo, float hi);

void game_init(int w, int h, uint32_t seed);
void game_resize(int w, int h);
void game_shutdown(void);
void game_reset_to_title(void);
void game_start_run(void);
/* A run that begins at `level` (tests and the neural lab). */
void game_start_level(int level);
void game_tick(void);
void game_handle_key(int key);
void game_set_held_controls(bool available, bool left, bool right);
void game_autopilot_tick(void);
void game_force_level_clear(void);
void game_force_gameover(void);
bool game_capsule_is_bad(int type);
void game_apply_powerup(int type);   /* tests */
void game_start_demo(void);
/* Flow and input entry points for ui.c and the main loop. */
void game_abandon_run(void);         /* records a run left from the pause menu */
void game_advance_level(void);
void game_move_intent(float axis);   /* a press-only direction key */
void game_aim(float delta);
void game_center_aim(void);
void game_action_press(void);        /* launch a resting ball, else fire the laser */
extern bool game_fire_held;          /* launch key or mouse button held (laser) */
void game_stop_demo(void);
/* Mouse: pointer moved to (x, y); button 1 pressed/released; wheel. */
void game_mouse_move(float x, float y);
void game_mouse_click(float x, float y);
void game_mouse_wheel(int dy);
/* Main-menu rows shown right now (ZONE only in a campaign with zones open). */
bool ui_title_row_visible(int row);
/* Settings changed: push them to sound and persist. */
void game_settings_changed(void);
/* Levels in the campaign and zone names. */
int game_zone_of_level(int level);
const char *game_zone_name(int zone);
int game_zone_for_render(void);
/* Rush: seconds per run, and seconds a lost ball costs. */
#define RUSH_SECONDS 180.0f
#define RUSH_PENALTY 15.0f

/* Neural player contract, shared by the game and tools/neural/brokeout_lab.c:
   screen-independent features, and POLICY_ACTIONS actions that each choose
   where on the paddle face to strike the most urgent ball, from the far left
   edge (0) through the centre to the far right edge. game_apply_action()
   moves the paddle there; the network decides the shot. The player launches a
   ball resting on the paddle by itself after NEURAL_LAUNCH_DELAY seconds. */
#define POLICY_FEATURES 38
#define POLICY_ACTIONS  9
#define NEURAL_MAX_OFFSET 0.8f      /* the outermost strike point, x paddle half-width */
#define NEURAL_LAUNCH_DELAY 0.35f
/* The strike offset (-1..1 of the paddle half-width) that action a aims for. */
float game_action_offset(int action);
void game_policy_features(float out[POLICY_FEATURES]);
void game_apply_action(int action);

int game_active_ball_count(void);
int game_remaining_breakable_bricks(void);
/* A brick's colour: special types are fixed, ordinary ones take their row's
   colour from the current zone's palette. */
uint32_t game_brick_color(const Brick *b);
float game_ball_speed_target(void);

/* ---------- levels.c ---------- */
#define CAMPAIGN_ZONES 3
#define LEVELS_PER_ZONE 8
#define CAMPAIGN_LEVELS (CAMPAIGN_ZONES * LEVELS_PER_ZONE)
#define LEVEL_COLS 13
#define LEVEL_ROWS 12
typedef struct {
    const char *name;
    const char *rows[LEVEL_ROWS];   /* NULL ends the layout */
    const char *drift;              /* per row: '.' still, '<' or '>' swinging */
} LevelDef;
const LevelDef *levels_get(int level);   /* 1-based campaign level */
/* Fills G.bricks from a layout; returns the number of bricks placed. */
int levels_build(const LevelDef *def);

/* ---------- profile.c ---------- */
void profile_defaults(Settings *s, Records *r);
void profile_load(void);
void profile_save(void);
/* Serialization (tests round-trip these). Returns bytes written / success. */
size_t profile_encode(const Settings *s, const Records *r, char *out, size_t cap);
bool profile_decode(const char *text, size_t len, Settings *s, Records *r);
/* Inserts a finished run; returns its rank (0-based) or -1. */
int records_insert(Records *r, int mode, int score, int level, int difficulty,
                   uint32_t day);
uint32_t profile_today(void);

/* ---------- player.c ---------- */
/* The compiled-in network (src/neural_policy_blob.h via kilix_game_policy). */
bool player_neural_ready(void);
const char *player_neural_status(void);
int  player_neural_action(void);
/* Before each game_tick: lets a computer player act when it has the
   controls. Returns true when it did (the keyboard is then ignored). */
bool player_tick(void);

/* ---------- render.c ---------- */
void render_init(int w, int h);
void render_resize(int w, int h);
void render_shutdown(void);
void render_frame(void);
/* --render-test only: run fades and panel easing although headless, so a
   fixture can catch a transition mid-way. */
void render_show_transitions(bool on);
uint8_t *render_fb(void);

/* ---------- art.c ---------- */
enum { ART_TITLE, ART_ZONE1, ART_ZONE2, ART_ZONE3, ART_CAPSULES, ART_EMBLEM, ART_COUNT };
/* Loads the PNG art once; missing files leave procedural fallbacks. */
void art_init(void);
void art_shutdown(void);
bool art_ready(int id);
/* Straight-alpha RGBA8 pixels of an image (NULL when missing). */
const uint8_t *art_pixels(int id, int *w, int *h);
const char *art_root(void);

/* ---------- term.c ---------- */
bool term_init(int *outW, int *outH);
bool term_check_resize(int *outW, int *outH);
bool term_inline_frames(void);
void term_present(const uint8_t *rgba, int w, int h);
int term_read_input(void);
/* Next decoded input. Returns 1 for a key (in *key), 2 for a mouse event,
   0 when the queue is empty. */
typedef struct {
    int kind;               /* 1 key, 2 mouse */
    kittykb_event key;
    float mx, my;           /* framebuffer pixels */
    int button;             /* 1 left, 2 middle, 3 right, 0 none */
    int action;             /* 1 press, 2 release, 3 move, 4 wheel */
    int wheel;
} TermEvent;
bool term_next_event(TermEvent *event);
bool term_key_down(uint32_t key);
bool term_has_release_events(void);
/* Gamepad: polled each frame; stick/d-pad axes, buttons pressed since the
   last poll and buttons held now (PAD_* bits). */
void term_poll_gamepads(int *axisX, int *axisY, unsigned *pressed, unsigned *held);
void term_shutdown(void);
void term_emergency_restore(void);
enum { PAD_A = 1u, PAD_B = 2u, PAD_START = 4u, PAD_X = 8u, PAD_UP = 16u, PAD_DOWN = 32u,
       PAD_LEFT = 64u, PAD_RIGHT = 128u };
/* The joystick mapping on its own, so --input-test can drive it with
   synthetic Linux joystick events. pad_map_event() folds one kitty-input
   gamepad event (kind, control, value, initial) into the state and returns
   the button bits newly pressed; pad_map_poll() turns stick/d-pad axes into
   direction presses and reports held bits. */
typedef struct {
    int axisX, axisY;       /* -32767..32767, stick or d-pad */
    unsigned held;          /* PAD_A/B/X/START held */
    unsigned dirHeld;       /* PAD_UP/DOWN/LEFT/RIGHT held at the last poll */
} PadMap;
unsigned pad_map_event(PadMap *pad, int kind, int control, int value, bool initial);
unsigned pad_map_poll(PadMap *pad, unsigned *held);
/* Stick dead zone for paddle movement (direction presses use 16000). */
#define PAD_MOVE_THRESHOLD 12000
/* Applies gamepad presses to the game: menus, launch/fire, pause. */
void game_handle_pad(unsigned pressed);

/* ---------- sound.c ---------- */
bool sound_init(void);
void sound_shutdown(void);
void sound_set_enabled(bool on);
bool sound_is_enabled(void);
void sound_set_volume(float volume);   /* 0..1 master */
void sound_play(int id, float vol, float pitch);
void sound_loop(int id, bool on, float vol, float pitch);

/* ---------- tests.c ---------- */
int tests_rules(void);
int tests_input(void);
int tests_menu(void);
int tests_player(void);

#endif

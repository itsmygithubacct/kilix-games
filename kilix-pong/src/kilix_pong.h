/* Kilix Pong: a two-paddle rally game for kitty-protocol terminals. */
#ifndef KILIX_PONG_H
#define KILIX_PONG_H

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#define LOGICAL_W 320.0f
#define LOGICAL_H 180.0f
#define TICK_DT   (1.0f / 60.0f)

#define PADDLE_W        4.0f
#define PADDLE_H        30.0f
#define PADDLE_INSET    10.0f
#define PADDLE_SPEED    150.0f
#define BALL_RADIUS     2.0f
#define BALL_SPEED_MIN  110.0f   /* CLASSIC serve speed */
#define BALL_SPEED_MAX  420.0f   /* hard cap: anti-tunneling bound */
#define BALL_SPEED_GAIN 8.0f     /* CLASSIC gain per paddle contact */
#define BALL_MIN_VX     0.35f    /* fraction of speed; forbids vertical stalls */
#define WIN_SCORE       11       /* CLASSIC match length */
#define WIN_SCORE_MAX   21       /* longest selectable match */
#define BALL_TRAIL_LEN  12
#define MAX_PARTICLES   128

/* Substepping keeps the ball from tunneling a paddle at BALL_SPEED_MAX. The
   cap and this bound are a pair: raising one without the other reopens it. */
#define MAX_SUBSTEP     1.5f     /* logical units of travel per collision step */

/* Legacy terminals report no key release. game.c then expires a held key this
   many ticks after its last press/repeat. Ticks, never wall-clock: a
   wall-clock timeout would desynchronize --selftest across machines. */
#define LEGACY_HOLD_TICKS 8

enum {
    KEY_INTERRUPT = 3,
    KEY_ENTER = 1000, KEY_BACKSPACE, KEY_TAB, KEY_ESC,
    KEY_UP, KEY_DOWN, KEY_RIGHT, KEY_LEFT
};

/* Kitty CSI-u modifier bits, already decoded from the wire's (value - 1). */
enum {
    KEY_MOD_SHIFT = 1, KEY_MOD_ALT = 2, KEY_MOD_CTRL = 4, KEY_MOD_SUPER = 8
};

/* Values match the kitty keyboard protocol event types verbatim. */
typedef enum {
    KEY_ACTION_PRESS   = 1,
    KEY_ACTION_REPEAT  = 2,
    KEY_ACTION_RELEASE = 3
} KeyAction;

/* term.c emits these; game.c reduces them to held state. Under the legacy
   fallback term.c never emits KEY_ACTION_RELEASE — see term_has_key_release. */
typedef struct {
    int       key;   /* ASCII/unicode, or a KEY_* special */
    int       mods;  /* KEY_MOD_* bitmask */
    KeyAction action;
} KeyEvent;

enum { GS_TITLE, GS_SERVE, GS_PLAYING, GS_PAUSED, GS_POINT, GS_GAMEOVER };
enum { SIDE_LEFT, SIDE_RIGHT, SIDE_COUNT };

/* Who drives a paddle. Any combination is legal: two humans is local 2P,
   CPU vs NEURAL (or NEURAL vs NEURAL) is a watchable exhibition. */
enum { CTRL_HUMAN, CTRL_CPU, CTRL_NEURAL, CTRL_D3,
       CTRL_NEEDLE2, CTRL_NEEDLE3, CTRL_LFM2, CTRL_QWEN, CTRL_COUNT };
/* A controller played by a language model through the shared decision
   interface (docs/model-players.md): D3 over HTTP, the others through a
   helper process. */
#define CTRL_IS_MODEL(c) ((c) >= CTRL_D3 && (c) <= CTRL_QWEN)
#define CTRL_IS_HELPER(c) ((c) >= CTRL_NEEDLE2 && (c) <= CTRL_QWEN)

/* CPU skill. Every level is beatable; see cpu_levels in game.c. */
enum { LEVEL_EASY, LEVEL_NORMAL, LEVEL_HARD, LEVEL_COUNT };

/* Match options beyond the controllers. Each option's CLASSIC entry is the
   physics the CPU levels and the neural player were tuned and tested on;
   game_init selects it, so headless tests and the training lab never see
   the others unless they ask. */
enum { OPT_SPEEDUP, OPT_SERVE, OPT_POINTS, OPT_PADDLE, OPT_COUNT };
enum { SPEEDUP_OFF, SPEEDUP_CLASSIC, SPEEDUP_FAST, SPEEDUP_WILD, SPEEDUP_COUNT };
enum { SERVE_SLOW, SERVE_CLASSIC, SERVE_FAST, SERVE_COUNT };
enum { POINTS_5, POINTS_7, POINTS_11, POINTS_15, POINTS_21, POINTS_COUNT };
enum { PADDLE_SMALL, PADDLE_CLASSIC, PADDLE_LARGE, PADDLE_COUNT };

/* Main-menu rows, top to bottom. */
enum {
    MENU_PLAY, MENU_LEFT, MENU_RIGHT, MENU_LEVEL, MENU_D3MODEL, MENU_SPEEDUP, MENU_SERVE,
    MENU_POINTS, MENU_PADDLE, MENU_SOUND, MENU_QUIT, MENU_ROWS
};
/* Pause and game-over menus. */
enum { PAUSE_RESUME, PAUSE_RESTART, PAUSE_MENU, PAUSE_QUIT, PAUSE_ROWS };
enum { OVER_REMATCH, OVER_MENU, OVER_QUIT, OVER_ROWS };

/* Neural policy input width: mirrored per side, so one network plays both.
   game_policy_features() is the single definition the game and the training
   lab (tools/neural) share. */
#define POLICY_FEATURES 11
#define POLICY_ACTIONS  3     /* 0 up, 1 stay, 2 down */

/* Held-state slots. game.c owns these; term.c knows nothing about them. */
enum { ACT_P1_UP, ACT_P1_DOWN, ACT_P2_UP, ACT_P2_DOWN, ACT_COUNT };

/* The python-authored bank in assets/sfx/. There is deliberately no C-synth
   fallback: a missing bank degrades to silence with a diagnostic rather than
   quietly substituting sounds the generator did not produce. */
enum {
    SFX_PADDLE, SFX_WALL, SFX_SCORE, SFX_SERVE, SFX_MISS, SFX_MENU,
    SFX_GAMEOVER, SFX_COUNT
};
#define SFX_VARIANTS 3   /* per cue; rotated so rallies do not machine-gun one sample */

/* CPU opponent state. It lives in the paddle (and so in G) rather than in
   file statics, so copying G copies the whole simulation -- which is what
   the training lab's exact lookahead relies on. */
enum { CPU_IDLE, CPU_REACTING, CPU_TRACKING };
typedef struct {
    int   phase;    /* CPU_* */
    int   timer;    /* ticks left in the reaction delay / until the next replan */
    int   refines;  /* error refinements left for this shot */
    float error;    /* current aim error in logical units */
    float aim;      /* strike offset it plays for, -1 (top) .. +1 (bottom) */
    float target;   /* paddle-centre target */
} CpuBrain;

/* D3 executor state: the model's latest decision for the shot in flight.
   See docs/d3-player.md. Not part of the replay digest: a D3 side is
   driven by wall-clock answers and is never in a deterministic test. */
typedef struct {
    unsigned shot;      /* inbound shots seen; answers for older shots are stale */
    unsigned asked;     /* request sequence: shot << 8 | event within the shot */
    bool     inbound;
    int      vy_sign;   /* last vertical direction, to notice wall bounces */
    bool     decided;   /* an answer for this shot has arrived */
    float    target;    /* expected arrival height of the ball centre */
    float    aim;       /* strike offset, -1 (top) .. +1 (bottom) */
    unsigned last_ask_tick;  /* helper models re-ask while the shot comes */
} D3Brain;

typedef struct {
    float x, y, w, h;
    float vy;
    float input;       /* -1..1, from keys, the CPU or the neural policy */
    int   score;
    int   controller;  /* CTRL_* */
    CpuBrain cpu;
    D3Brain  d3;
} Paddle;

typedef struct {
    float x, y, vx, vy;
    float speed;
    float trail_x[BALL_TRAIL_LEN], trail_y[BALL_TRAIL_LEN];
    int   trail_head;
    bool  active;
} Ball;

typedef struct {
    float x, y, vx, vy, life, max_life;
    uint32_t color;
    bool active;
} Particle;

typedef struct {
    int  state;
    int  W, H;
    bool quit, headless, sound_on;

    /* Match setup, chosen on the title menu (or the command line). */
    int  setup[SIDE_COUNT];   /* CTRL_* per side */
    int  level;               /* LEVEL_*, used by every CPU side */
    int  d3_model;            /* D3_MODEL_* index, used by every D3 side */
    int  option[OPT_COUNT];   /* index into each option's table */
    int  menu_row;            /* MENU_* */
    int  pause_row;           /* PAUSE_* */
    int  over_row;            /* OVER_* */
    int  paused_from;         /* state a pause resumes into */

    uint32_t rng;
    uint64_t ticks;

    Paddle   paddles[SIDE_COUNT];
    Ball     ball;
    Particle particles[MAX_PARTICLES];

    bool     act_held[ACT_COUNT];
    uint64_t act_tick[ACT_COUNT];   /* tick of last press/repeat; legacy expiry */

    /* SIDE_* receiving the next serve; serve_ball() aims toward this side.
       After a point, this is the side that conceded. Not the server. */
    int   serve_to;
    int   winner;         /* SIDE_* once GS_GAMEOVER, else -1 */
    int   rally;
    float state_timer, shake, flash;
} GameState;

extern GameState G;

/* ---------- game.c ---------- */
float clampf(float v, float lo, float hi);
float game_randf(void);
void  game_init(int w, int h, uint32_t seed);
/* Starts a match with the current G.setup and G.level. */
void  game_start(void);
/* Validated setters; out-of-range values are clamped to the defaults. */
void  game_configure(int left_controller, int right_controller, int level);
void  game_set_option(int option, int value);
/* Option tables: count, display name, and the physical value in effect. */
int   game_option_count(int option);
const char *game_option_name(int option, int value);
float game_speed_gain(void);
float game_serve_speed(void);
int   game_win_score(void);
float game_paddle_height(void);
void  game_tick(void);
void  game_handle_event(const KeyEvent *ev);
void  game_autopilot(void);
/* Mirrored policy inputs for `side`: that side always sees itself on the
   left, so one network plays both paddles. */
void  game_policy_features(int side, float out[POLICY_FEATURES]);
/* True when the compiled-in neural policy loaded and matches the feature
   and action widths; otherwise NEURAL sides fall back to the CPU. */
bool  game_neural_ready(void);
const char *game_neural_status(void);
const char *game_controller_name(int controller);
const char *game_level_name(int level);
bool  game_validate(char *error, size_t error_len);
/* Order-independent digest of simulation state. Same seed + same tick count
   must yield an identical value on every run and platform; --selftest prints
   it and `make test` compares two runs of one seed. */
uint64_t game_state_digest(void);

/* Text the D3 model reads for `side`'s inbound shot (docs/d3-player.md). */
void  game_d3_state_text(int side, char *out, size_t cap);
/* Scoreboard/menu label for a side's controller, e.g. "D3 2B", "D3 OFFLINE". */
const char *game_d3_label(int side);
/* The shorter text a helper model reads: the arrival point is stated. */
void  game_model_state_text(int side, char *out, size_t cap);

/* ---------- d3.c ---------- */
/* A d3 decision model (Ollama POST /v1/systemone) as a controller. All
   network I/O runs on per-side worker threads; these calls never block. */
#define D3_DEFAULT_URL  "http://127.0.0.1:11434"
#define D3_MODEL_COUNT  4         /* d3:2b, d3:4b, d3:9b, d3:27b */
#define D3_MODEL_CUSTOM D3_MODEL_COUNT   /* a --d3-model tag outside the table */
#define D3_ARRIVE_BINS  5         /* top, upper, middle, lower, bottom */
#define D3_AIM_CHOICES  3         /* up, straight, down */
#define D3_STATE_TEXT_MAX 1024
enum { D3_CONNECTING, D3_ONLINE, D3_OFFLINE };
typedef struct {
    float    arrive[D3_ARRIVE_BINS];
    float    aim[D3_AIM_CHOICES];
    bool     has_target;   /* helper models answer a height, not bins */
    float    target;       /* arrival height, 0 (top) .. 1 (bottom) */
    unsigned seq;
    double   latency_ms;
} D3Answer;
typedef struct {
    int      status;
    unsigned requests, answers, failures;
    double   mean_latency_ms, max_latency_ms;
    char     last_error[96];
} D3Stats;
int         d3_model_count(void);
const char *d3_model_name(int index);
/* Index of a model tag, or D3_MODEL_CUSTOM for another valid tag, or -1. */
int         d3_model_parse(const char *name);
/* http://HOST[:PORT]. Non-loopback hosts need allow_remote. */
bool        d3_set_url(const char *url, bool allow_remote, char *error, size_t error_len);
const char *d3_url(void);
size_t      d3_build_body(const char *model, const char *state, char *out, size_t cap);
/* Parses a raw HTTP response (or bare JSON body); keeps seq/latency. */
bool        d3_parse_response(const char *raw, D3Answer *answer);
void        d3_ask(int side, unsigned seq, const char *model, const char *state_text);
/* The same mailbox for a helper-process model (CTRL_NEEDLE2/3, CTRL_LFM2). */
void        model_ask(int side, unsigned seq, int controller, const char *state_text);
/* Helper protocol: parses one "ANS <seq> <percent> <up|straight|down>" line
   for `seq`; anything else is unusable. */
bool        model_parse_line(const char *line, unsigned seq, D3Answer *answer);
/* The helper script (tools/models/kilix_pong_models.py, installed under
   share/kilix-pong/models). --model-helper or KILIX_PONG_MODEL_HELPER. */
void        model_set_helper(const char *path);
const char *model_helper(void);
/* Backend name passed to the helper ("needle2", "needle3", "lfm2"). */
const char *model_backend_name(int controller);
/* A quick file check, no process: the helper and the model's files exist.
   Fills `why` with a short upper-case note when not. */
bool        model_available(int controller, char *why, size_t why_len);
bool        d3_take(int side, D3Answer *out);
void        d3_reset(int side);
int         d3_status(int side);
void        d3_stats(int side, D3Stats *out);
void        d3_shutdown(void);

/* ---------- render.c ---------- */
void     render_init(int w, int h);
void     render_resize(int w, int h);
void     render_shutdown(void);
void     render_frame(void);
uint8_t *render_fb(void);
bool     render_dump_ppm(const char *path);

/* ---------- term.c ---------- */
bool term_init(int *out_w, int *out_h);
bool term_check_resize(int *out_w, int *out_h);
void term_present(const uint8_t *rgba, int w, int h);
/* Dequeues one event; returns false when none is pending. */
bool term_poll_event(KeyEvent *out);
/* True only when the kitty keyboard mode is actually active, i.e. releases are
   real. game.c uses LEGACY_HOLD_TICKS expiry when this is false. Local 2P is
   only honest when this is true. */
bool term_has_key_release(void);
void term_shutdown(void);
void term_emergency_restore(void);

/* ---------- sound.c ---------- */
bool        sound_init(void);
void        sound_shutdown(void);
void        sound_play(int id, float volume, float pitch);
void        sound_set_enabled(bool enabled);
bool        sound_is_enabled(void);
bool        sound_bank_loaded(void);
/* Name of the sink actually opened, or NULL. --sound-test reports this rather
   than claiming a sink that was merely probed. */
const char *sound_sink_name(void);

/* ---------- main.c ---------- */
/* KILIX_PONG_ASSETS override, then checkout-adjacent, then installed
   ../share/kilix-pong/assets. sound.c consumes asset_path only. */
void        asset_paths_init(void);
const char *asset_path(const char *relative_path);

#endif

/* tictactoe-gfx: the graphical (Kitty graphics) edition of tictactoe-tui.
 *
 * rules.c    the five variants: positions, legal moves, wins, undo
 * ai.c       the five computer opponents (solver/network, alpha-beta, MCTS)
 * app.c      screens, menus, turns, animation state; pure and testable
 * layout.c   where everything goes for a given canvas size; hit tests
 * draw.c     the frame, drawn into a soft-raster canvas
 * text.c     smooth scaled text from the SDK bitmap font
 * audio.c    sound cues and music through kilix-game-kit audio
 * save.c     settings, statistics and the unfinished match (kilix-state)
 * main.c     the terminal host, the AI worker thread, CLI and headless tests
 */
#ifndef TTT_GFX_H
#define TTT_GFX_H

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#include "soft_raster.h"

#define GFX_VERSION "1.1.0"

/* ---------- rules (rules.c) ---------- */

enum { VAR_CLASSIC, VAR_ULTIMATE, VAR_SQUARES, VAR_GRAVITY, VAR_FIVE, VAR_COUNT };
enum { P_NONE = 0, P_X = 1, P_O = 2 };
enum { RES_NONE = 0, RES_X = 1, RES_O = 2, RES_DRAW = 3 };

#define POS_MAX_CELLS 81
#define WIN_MAX 9

/* A position. Cells are row-major from the top left of a w x h grid; the
 * ultimate board is the 9x9 grid of all its small boards' cells. X always
 * moves first; which player holds X is the app's business. */
typedef struct {
    int variant, w, h, k;          /* k: marks in a row that win */
    uint8_t cell[POS_MAX_CELLS];   /* P_* */
    uint8_t sub[9];                /* ultimate: RES_* of each small board */
    int8_t forced;                 /* ultimate: board the mover must use, -1 any */
    int8_t forced_hist[POS_MAX_CELLS + 1];
    uint8_t hist[POS_MAX_CELLS];   /* cells played, in order */
    int moves;
    int to_move;                   /* P_X or P_O */
    int result;                    /* RES_* */
} Pos;

/* Cells of a winning line (for the ultimate board: the small boards). */
typedef struct {
    int n;
    uint8_t cells[WIN_MAX];
} WinLine;

void rules_init(void);
const char *variant_name(int variant);
const char *variant_short(int variant);
const char *variant_rule(int variant);
void pos_init(Pos *p, int variant);
bool pos_legal(const Pos *p, int cell);
int  pos_legal_moves(const Pos *p, uint8_t *out);
bool pos_play(Pos *p, int cell);
void pos_unplay(Pos *p);
int  pos_last(const Pos *p);
/* Gravity: the cell a mark dropped in `column` lands on, or -1. */
int  pos_drop_cell(const Pos *p, int column);
bool pos_win_line(const Pos *p, WinLine *out);
/* Ultimate: the winning line inside small board `board` (global cells). */
bool pos_sub_line(const Pos *p, int board, WinLine *out);
int  ult_board_of(int cell);
int  ult_local_of(int cell);
int  ult_cell(int board, int local);
/* Ultimate: true when small board `board` accepts the next move. */
bool pos_board_active(const Pos *p, int board);
uint32_t pos_digest(const Pos *p, uint32_t h);

/* Windows: every set of cells that wins when one player fills it. */
typedef struct {
    int count, len;
    const uint8_t (*cells)[5];
} WindowSet;
const WindowSet *variant_windows(int variant);
/* Indices into variant_windows()->cells of the windows through `cell`. */
int windows_through(int variant, int cell, const uint16_t **out);

/* ---------- opponents (ai.c) ---------- */

enum { OPP_SPROUT, OPP_WREN, OPP_FENNEL, OPP_BASALT, OPP_VESPER, OPP_COUNT };

typedef struct {
    const char *name;
    const char *rank;      /* NOVICE .. MASTER */
    const char *line;      /* one line of character */
    uint32_t color;        /* accent */
    int think_ms;          /* minimum time it takes over a move */
} Opponent;

const Opponent *opponent(int id);
enum { SAY_START, SAY_CAPTURE, SAY_WIN, SAY_LOSE, SAY_DRAW, SAY_COUNT };
const char *opponent_says(int id, int event, uint32_t pick);
/* A move for the side to play in a non-finished position. `cancel`, when
 * not NULL, is polled during long searches; a cancelled search returns
 * some legal move. Deterministic for a given (position, level, seed). */
int ai_choose(const Pos *p, int level, uint32_t seed, volatile int *cancel);
/* Static evaluation, exposed for tests: positive favours the mover. */
int ai_evaluate(const Pos *p);

/* ---------- settings, stats, saved match (save.c) ---------- */

enum { MODE_CPU, MODE_HOTSEAT, MODE_WATCH, MODE_COUNT };
enum { YOU_X, YOU_O, YOU_ALTERNATE, YOU_COUNT };
enum { ANIM_RELAXED, ANIM_NORMAL, ANIM_BRISK, ANIM_COUNT };
enum { FX_OFF, FX_LOW, FX_FULL, FX_COUNT };

typedef struct {
    int master, sfx, music;  /* 0..10 */
    int anim;                /* ANIM_* */
    int particles;           /* FX_* */
    bool shake;
    bool hints;              /* the hint key and the hover preview */
    int variant, mode, opponent, opponent2, you;
} Settings;

typedef struct {
    uint16_t win[VAR_COUNT][OPP_COUNT];
    uint16_t draw[VAR_COUNT][OPP_COUNT];
    uint16_t loss[VAR_COUNT][OPP_COUNT];
    uint16_t hotseat[VAR_COUNT];
    uint16_t watched;
    uint16_t streak, best_streak;
} Stats;

void settings_default(Settings *s);
bool settings_valid(const Settings *s);
int  stats_lanterns(const Stats *st);   /* (variant, opponent) pairs beaten */

/* ---------- the app (app.c) ---------- */

enum { SCR_TITLE, SCR_SETUP, SCR_GAME, SCR_STATS, SCR_SETTINGS, SCR_HELP, SCR_COUNT };
enum { OV_NONE, OV_PAUSE, OV_RESULT, OV_CONFIRM };
enum { CONFIRM_RESET_STATS, CONFIRM_QUIT, CONFIRM_ABANDON };

/* Input, decoded from keys, mouse and gamepads by main.c. */
enum {
    IN_NONE, IN_UP, IN_DOWN, IN_LEFT, IN_RIGHT, IN_OK, IN_BACK, IN_PAUSE,
    IN_UNDO, IN_HINT, IN_VIEW, IN_DIGIT, IN_NEXT, IN_PREV,
    IN_MOUSE_MOVE, IN_MOUSE_DOWN, IN_MOUSE_UP, IN_WHEEL
};
typedef struct {
    int type;
    int x, y;    /* mouse: canvas pixels */
    int value;   /* IN_DIGIT: 1..9; IN_WHEEL: -1 up, +1 down */
} AppInput;

/* Sound cues; the order matches audio.c's table. */
enum {
    SFX_PLACE_X, SFX_PLACE_O, SFX_DROP, SFX_HOVER, SFX_SELECT, SFX_BACK,
    SFX_WIN, SFX_LOSE, SFX_DRAW, SFX_UNDO, SFX_DENY, SFX_CAPTURE, SFX_LANTERN,
    SFX_MUSIC, SFX_COUNT
};

typedef struct { float x, y, w, h; } Rect;

enum { UI_BUTTON, UI_CHOICE, UI_SLIDER };
typedef struct {
    int id, kind;
    const char *label;
    char value[24];
    bool disabled;
    Rect r;
} UiItem;
#define UI_MAX 16

typedef struct {
    float x, y, vx, vy;    /* board units: 0..1 across the board */
    float life, max_life;
    float size;
    uint32_t color;
    int kind;              /* 0 spark, 1 ember (rises), 2 ring */
} Particle;
#define PARTICLE_MAX 400

typedef struct {
    int w, h;                    /* canvas */
    float scale;                 /* UI scale: 1.0 at a 960x600 canvas */
    Rect board;                  /* the square the grid is drawn in */
    Rect panel[2];               /* player panels, slot 0 and 1 */
    Rect top, bottom;            /* title strip and key-help strip */
    bool narrow;                 /* panels above/below the board */
} Layout;

/* A computer move being worked out off the main thread. */
typedef struct {
    bool busy;
    bool ready;
    int cell;
    bool for_hint;
} AiPort;

typedef struct App App;
typedef void (*AiRequestFn)(App *app, const Pos *p, int level, uint32_t seed);
typedef void (*AiCancelFn)(App *app);
typedef void (*SoundFn)(App *app, int cue, float gain, float pitch, float pan);

struct App {
    int screen, overlay, confirm;
    int focus;                  /* focused UiItem on the screen/overlay */
    int help_page;
    bool quit;
    Settings set;
    Stats stats;
    bool stats_dirty, settings_dirty;
    Layout lay;
    double time;                /* seconds since start */
    double idle;                /* seconds since the last input */
    uint32_t rng;

    /* the match */
    Pos pos;
    int variant, mode;
    int kind[2];                /* -1 human, else OPP_* */
    int mark[2];                /* P_X / P_O of slot 0 and 1 this round */
    int score[2], draws, round;
    int cursor;                 /* keyboard cursor cell (gravity: column) */
    int digit_board;            /* first of two digits, or -1: ultimate the board,
                                   squares/five the column (0 = left) */
    int hover;                  /* cell under the mouse, or -1 */
    bool mouse_active;
    int hint;                   /* hinted cell, or -1 */
    double hint_t;
    double cpu_wait;            /* seconds left before a computer may move */
    bool match_live;            /* a match exists (resume from title) */
    bool round_over;
    double over_t;              /* seconds since the round ended */
    int winner_slot;            /* -1 draw */
    bool lantern_new;           /* this round lit a new lantern */
    const char *say[2];         /* what each computer player last said */
    double say_t[2];            /* when they said it */
    bool view_board;            /* result overlay hidden to look at the board */
    float anim[POS_MAX_CELLS];  /* seconds since each mark was placed */
    float sub_anim[9];          /* ultimate: seconds since a board was won */
    double turn_t;              /* seconds since the turn began */

    /* juice */
    Particle parts[PARTICLE_MAX];
    int part_count;
    float shake;                /* screen-shake strength, decays */
    float flash;                /* full-board flash, decays */

    /* title attract board */
    Pos demo;
    double demo_t;
    int demo_variant;

    AiPort ai;
    AiRequestFn ai_request;
    AiCancelFn ai_cancel;
    SoundFn sound;
    void *host;                 /* main.c's context */
    bool headless;
};

void app_init(App *a, uint32_t seed, bool headless);
void app_resize(App *a, int w, int h);
void app_input(App *a, const AppInput *in);
/* Advance by dt seconds: animations, timers, computer turns. */
void app_update(App *a, double dt);
/* True while something on screen is moving (draw at full frame rate). */
bool app_animating(const App *a);
void app_start_match(App *a);
void app_new_round(App *a);
void app_ai_done(App *a, int cell);
/* Build the focusable items of the current screen/overlay. */
int  app_items(const App *a, UiItem *items);
float anim_speed(const App *a);
const char *slot_name(const App *a, int slot);
bool slot_human(const App *a, int slot);
int  mover_slot(const App *a);
bool app_can_undo(const App *a);
void app_restore_match(App *a, int variant, int mode, int k0, int k1,
                       int you, int score0, int score1, int draws, int round,
                       const uint8_t *hist, int moves);

/* ---------- layout (layout.c) ---------- */

void layout_compute(Layout *l, int w, int h, int variant);
void layout_items(const App *a, UiItem *items, int n);
/* The cell under canvas point (x, y), or -1 (gravity: the landing cell of
 * the column). */
int  layout_hit_cell(const App *a, float x, float y);
Rect cell_rect(const Layout *l, const Pos *p, int cell);
bool rect_has(Rect r, float x, float y);

/* ---------- drawing (draw.c, text.c) ---------- */

typedef struct {
    uint32_t *px;
    int w, h;
} Image;

typedef struct {
    Image bg_title, bg_play, stone, lantern;
    Image portrait[OPP_COUNT];
    int loaded, missing;
} Art;

bool art_load(Art *art, const char *root, char *err, size_t err_len);
void art_free(Art *art);
void draw_frame(sr_canvas *c, const App *a, const Art *art);

enum { ALIGN_LEFT, ALIGN_CENTER, ALIGN_RIGHT };
/* Text `px` pixels tall (the font's 16-row cell scaled), smooth edges. */
float text_width(const char *s, float px);
void text_draw(sr_canvas *c, float x, float y, const char *s, float px,
               uint32_t rgb, float alpha, int align);
void text_draw_shadow(sr_canvas *c, float x, float y, const char *s, float px,
                      uint32_t rgb, float alpha, int align);
void text_draw_glow(sr_canvas *c, float x, float y, const char *s, float px,
                    uint32_t rgb, uint32_t glow, float alpha, int align);

/* Keyboard-style repeats for a held stick or d-pad. */
struct kittyin_gamepad_event;
typedef struct {
    int held[2];
    uint8_t owner[2];
} PadDirections;
int gfx_pad_direction(PadDirections *pad, const struct kittyin_gamepad_event *event);

/* Changed tiles for the Kitty terminal host (main.c). A null previous
 * frame calls for a full repaint. */
#define GFX_DAMAGE_MAX_RECTS 8
struct kittyfb_rect;
size_t gfx_damage(const uint32_t *cur, const uint32_t *old, int w, int h,
                  struct kittyfb_rect *rects, bool *full);

/* ---------- audio (audio.c) ---------- */

bool audio_start(const char *root, char *err, size_t err_len);
bool audio_bank_complete(void);
void audio_apply_volumes(const Settings *s);
void audio_play(int cue, float gain, float pitch, float pan);
void audio_music(bool on);
void audio_update(float dt);
void audio_stop(void);
const char *audio_cue_file(int cue);

/* ---------- persistence (save.c) ---------- */

void save_settings(const Settings *s);
bool load_settings(Settings *s);
void save_stats(const Stats *st);
bool load_stats(Stats *st);
void save_match(const App *a);
bool load_match(App *a);
void clear_match(void);
/* Serialization, exposed for tests. */
size_t settings_pack(const Settings *s, uint8_t *out, size_t cap);
bool settings_unpack(Settings *s, const uint8_t *in, size_t n);
size_t stats_pack(const Stats *st, uint8_t *out, size_t cap);
bool stats_unpack(Stats *st, const uint8_t *in, size_t n);

/* ---------- small helpers ---------- */

static inline float clampf_(float v, float lo, float hi)
{
    return v < lo ? lo : v > hi ? hi : v;
}
uint32_t gfx_rng(uint32_t *state);
float gfx_rngf(uint32_t *state);

#endif

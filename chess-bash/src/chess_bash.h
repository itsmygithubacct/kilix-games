/*
 * Chess Bash - animated Kitty-terminal chess in C.
 *
 * The terminal layer follows the Bashed Earth / Terminal Lander style:
 * software RGBA framebuffer, zlib/base64 kitty graphics, raw keyboard input.
 */
#ifndef CHESS_BASH_H
#define CHESS_BASH_H

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>
#include <stdio.h>
#include <sys/types.h>

#define TICK_DT  (1.0f / 60.0f)
#define MAX_MOVES 256
/* longest practical game with automatic draw rules is far below this */
#define UCI_HISTORY_MAX 32768
#define MAX_PLIES 1024
#define BOARD_THEME_COUNT 6
#define AI_LEVELS 6
#define DIFF_COUNT AI_LEVELS
#define AI_START_FEN "rnbqkbnr/pppppppp/8/8/8/8/PPPPPPPP/RNBQKBNR w KQkq - 0 1"
#define CAMPAIGN_STAGES 6
#define PUZZLE_MAX 64
#define CLOCK_KINDS 5
#define MAX_PARTICLES 384
#define MAX_HITS 48

enum {
    KEY_ENTER = 1000, KEY_BACKSPACE, KEY_TAB, KEY_ESC,
    KEY_UP, KEY_DOWN, KEY_RIGHT, KEY_LEFT,
    KEY_PAGE_UP, KEY_PAGE_DOWN, KEY_HOME, KEY_END, KEY_F1
};

/* what kind of game is on the board */
enum { KIND_QUICK, KIND_CAMPAIGN, KIND_PUZZLE, KIND_DEMO };

/* pages of the title screen */
enum { PAGE_MAIN, PAGE_SETUP, PAGE_CAMPAIGN, PAGE_PUZZLES, PAGE_RECORDS };

/* modal overlays, drawn over any screen */
enum { OV_NONE, OV_PAUSE, OV_SETTINGS, OV_HELP, OV_CONFIRM };

/* main menu rows */
enum {
    MAIN_QUICK, MAIN_CAMPAIGN, MAIN_PUZZLES, MAIN_RECORDS,
    MAIN_SETTINGS, MAIN_HELP, MAIN_QUIT, MAIN_COUNT
};

/* pause menu rows */
enum {
    PAUSE_RESUME, PAUSE_HINT, PAUSE_UNDO, PAUSE_SETTINGS, PAUSE_HELP,
    PAUSE_RESIGN, PAUSE_LEAVE, PAUSE_QUIT, PAUSE_COUNT
};

/* settings rows */
enum {
    SET_MUSIC_VOL, SET_SFX_VOL, SET_BATTLES, SET_LEGAL, SET_COORDS,
    SET_SHAKE, SET_PARTICLES, SET_HINTS, SET_BACK, SET_COUNT
};

/* clickable regions published by the renderer each frame */
enum {
    HIT_NONE = 0,
    HIT_MAIN = 100,       /* + row */
    HIT_SETUP = 200,      /* + row */
    HIT_SETUP_LEFT = 250, /* + row: the < arrow of a value */
    HIT_PAUSE = 300,      /* + row */
    HIT_SETTINGS = 400,   /* + row */
    HIT_SETTINGS_LEFT = 450,
    HIT_CAMPAIGN = 500,   /* + stage */
    HIT_PUZZLE = 600,     /* + puzzle */
    HIT_PROMO = 700,      /* + choice */
    HIT_BACK = 800,
    HIT_HELP_NEXT, HIT_HELP_PREV,
    HIT_CONFIRM_YES, HIT_CONFIRM_NO,
    HIT_GAMEOVER_MENU, HIT_GAMEOVER_AGAIN, HIT_GAMEOVER_VIEW,
    HIT_GAMEOVER_UNDO, HIT_GAMEOVER_NEXT,
    HIT_HUD_MENU, HIT_HUD_HINT, HIT_HUD_UNDO,
    HIT_RECORDS_RESET
};

enum { SIDE_WHITE, SIDE_BLACK };
enum { PT_PAWN, PT_KNIGHT, PT_BISHOP, PT_ROOK, PT_QUEEN, PT_KING, PT_COUNT };

enum {
    GS_TITLE,
    GS_PLAYING,
    GS_ANIMATING,
    GS_GAMEOVER,
    GS_INTRO,
    GS_PROMOTING
};

/* mouse actions handed to game_handle_mouse */
enum { MOUSE_MOVE, MOUSE_PRESS, MOUSE_RELEASE, MOUSE_WHEEL_UP, MOUSE_WHEEL_DOWN };

enum {
    MODE_HUMAN_HUMAN,
    MODE_HUMAN_AI,
    MODE_AI_AI,
    MODE_COUNT
};

enum {
    SND_SELECT,
    SND_MOVE,
    SND_CAPTURE,
    SND_FALL,
    SND_START_TRUMPET,
    SND_WIN_TRUMPET,
    SND_CHECK,
    SND_PUZZLE_SOLVED,
    SND_UNLOCK,
    SND_CLOCK_TICK,
    SND_CLOCK_WARN,
    SOUND_COUNT
};

enum {
    MUS_THINKING,
    MUS_BATTLE,
    MUS_VICTORY,
    MUSIC_COUNT
};

/* quick-battle setup rows */
enum {
    MENU_MODE,
    MENU_SIDE,
    MENU_DIFF,
    MENU_BOARD,
    MENU_CLOCK,
    MENU_SPEED,
    MENU_START,
    MENU_COUNT
};

enum {
    RESULT_NONE,
    RESULT_CHECKMATE,
    RESULT_STALEMATE,
    RESULT_FIFTY_MOVE,
    RESULT_REPETITION,
    RESULT_MATERIAL,
    RESULT_RESIGN,
    RESULT_TIMEOUT,        /* flag fell; winner_side holds the other side */
    RESULT_TIMEOUT_DRAW    /* flag fell but the other side cannot mate */
};

typedef struct { int depth, score; uint64_t nodes; int ms; } AiInfo;

typedef struct {
    float x, y, vx, vy;
    float life, max_life;
    float size;
    float gravity;
    uint32_t color;
    uint8_t kind;          /* PK_* in render.c */
    bool screen;           /* drawn over the HUD (confetti) */
} Particle;

typedef struct {
    int id;
    int x, y, w, h;
} HitRect;

/* everything that survives between runs */
typedef struct {
    /* settings */
    int music_vol;         /* 0..10 */
    int sfx_vol;           /* 0..10 */
    bool fast_anim;
    bool show_legal;
    bool show_coords;
    bool shake;
    bool particles;
    bool hints;
    int difficulty;
    int board_theme;
    int mode;
    bool human_white;
    int clock_kind;
    /* records */
    uint32_t games, wins, losses, draws;
    uint32_t level_wins[AI_LEVELS], level_losses[AI_LEVELS], level_draws[AI_LEVELS];
    uint32_t streak, best_streak;
    uint32_t captures;
    uint32_t fastest_mate;   /* fewest of the player's moves to mate; 0 none */
    uint32_t campaign_unlocked;   /* stages available, 1..CAMPAIGN_STAGES */
    uint32_t campaign_cleared;    /* bit per stage */
    uint64_t puzzles_solved;      /* bit per puzzle */
    uint32_t demo_seen;
} Profile;

typedef struct {
    int from, to;
    char promo;
    bool capture;
    bool castle;
    bool en_passant;
    bool double_push;
} Move;

typedef struct {
    pid_t pid;
    int in_fd;          /* nonblocking command pipe: cancellation-safe writes */
    int out_fd;         /* raw fd + own line buffer: stdio buffering would
                           strand lines already read past a select() wakeup */
    char rdbuf[4096];
    int rdlen;
    bool ok;
    char name[96];
} Engine;

typedef struct {
    int w, h;
    uint32_t *px;
    bool ok;
} Bitmap;

typedef struct {
    bool active;
    Move move;
    char attacker;
    char victim;
    int attacker_type;
    int victim_type;
    int victim_sq;          /* real square of the victim (en passant aware) */
    int rook_from, rook_to; /* castling companion move, -1 when unused */
    int effect;
    float t;
    float duration;
    uint32_t sound_flags;
    char caption[128];
} BattleAnim;

typedef struct {
    int state;
    int W, H;
    bool quit;
    bool headless;

    char board[64];
    int side;
    int cursor;
    int selected;
    int mode;
    bool human_white;
    bool fast_anim;
    bool music_on;
    int difficulty;         /* index into difficulty table */
    int board_theme;
    int kind;               /* KIND_* */

    /* title menu */
    int title_row;
    float intro_t;
    float title_t;
    int page;               /* PAGE_* while state == GS_TITLE */
    int page_row[5];        /* cursor per page */
    int overlay;            /* OV_* */
    int overlay_row;
    int help_page;
    int confirm_action;     /* what OV_CONFIRM will do */
    float idle_t;           /* seconds without input on the title */
    float fade_t;           /* screen transition, counts down */
    char start_fen[100];    /* position the move history starts from */

    /* mouse */
    int mouse_x, mouse_y;
    bool mouse_seen;
    int hover_sq;
    int hover_hit;
    HitRect hits[MAX_HITS];
    int hit_count;

    Profile profile;
    bool profile_dirty;

    /* chess clock */
    int clock_kind;
    float clock[2];         /* seconds left per side; < 0 means untimed */
    float clock_inc;
    bool clock_running;
    bool clock_warned[2];   /* the low-time warning has sounded for a side */

    /* campaign / puzzle */
    int campaign_stage;
    int puzzle_index;
    int puzzle_moves;       /* mate-in */
    int puzzle_done;        /* human moves played toward the mate */
    int puzzle_fails;
    float puzzle_revert_t;  /* a wrong puzzle move is shown, then undone */
    float puzzle_msg_t;
    char puzzle_msg[96];

    /* hint arrow */
    int hint_from, hint_to;
    float hint_t;
    bool hint_pending;
    int hint_ply;

    /* SAN move list */
    char san[MAX_PLIES][8];
    int san_count;

    /* juice */
    float shake_t;          /* extra camera shake seconds */
    float shake_amp;
    float toast_t;
    char toast[96];
    int human_moves;        /* moves the human played this game */
    bool stats_recorded;
    int over_cue;           /* cue that follows the result fanfare, or -1 */
    float over_cue_t;       /* over_t at which it sounds */
    bool puzzle_solved_now; /* this game ended by solving its puzzle */

    bool castle_wk, castle_wq, castle_bk, castle_bq;
    int ep_square;
    int halfmove_clock;
    int fullmove_number;

    Move legal[MAX_MOVES];
    int legal_count;
    char uci_history[UCI_HISTORY_MAX];
    int ply_count;
    char last_move[8];
    char status[160];
    char result[80];
    int result_kind;
    int winner_side;        /* side index or -1 for draw */
    int loser_king_sq;      /* fallen king shown on the gameover board */
    float over_t;           /* seconds since the game ended */
    bool over_hidden;       /* result banner put aside to see the board */

    /* check feedback */
    float check_flash;      /* seconds remaining on the king flash */
    int check_sq;

    /* pawn promotion chooser */
    int promo_from, promo_to;
    int promo_cursor;       /* 0=Q 1=R 2=B 3=N */

    /* resign confirmation */
    float resign_arm;
    float leave_arm;

    /* captured pieces trays */
    char captured[2][16];   /* [capturing side][n] */
    int captured_count[2];

    Engine engines[2];
    bool engine_attempted[2];
    int ai_movetime_ms;
    bool ai_thinking;       /* async request outstanding */
    int frame_count;
    float ai_delay;
    bool ai_builtin;        /* the outstanding request is the built-in AI */
    float ai_think_t;       /* seconds the current request has run */
    char ai_ready[8];       /* reply held back until a short think time */
    float last_eval;        /* Red's advantage in pawns, for the HUD bar */

    BattleAnim anim;
} GameState;

extern GameState G;

/* ---------- utilities / game ---------- */
void asset_paths_init(void);
const char *asset_path(const char *rel);
float clampf(float v, float lo, float hi);
int sq_file(int sq);
int sq_rank(int sq);
int make_sq(int file, int rank);
const char *side_name(int side);
const char *mode_name(int mode);
const char *difficulty_name(int diff);
int piece_color(char p);
int piece_type(char p);
char piece_upper(char p);
const char *piece_name(int type);
const char *clock_kind_name(int kind);
void game_move_to_san(Move m, char out[8]);
bool game_current_fen(char *out, size_t len);
void game_handle_mouse(int action, int x, int y);
void game_start_campaign(int stage);
void game_start_puzzle(int index);
void game_start_demo(void);
void game_apply_settings(void);
void game_toast(const char *text);
int game_human_side(void);
bool game_human_plays(void);

void game_init(int w, int h, uint32_t seed);
void game_shutdown(void);
void game_reset_to_title(void);
void game_start(int mode);
void game_tick(void);
void game_handle_key(int key);
bool game_key_repeats(int key);
bool game_can_take_back(void);
void game_generate_legal(void);
bool game_apply_human_target(int from, int to);
bool game_apply_uci_move(const char *uci);
void game_move_to_uci(Move m, char out[8]);
bool game_is_human_turn(void);
bool game_view_flipped(void);
bool game_side_in_check(int side);
int game_king_square(int side);
bool game_load_fen(const char *fen);
uint64_t game_perft(int depth);

/* ---------- engine.c ---------- */
bool engine_start(Engine *e);
void engine_stop(Engine *e);
bool engine_bestmove(Engine *e, const char *history, int movetime_ms,
                     char out_move[8], char *status, size_t status_len);
/* async wrapper: start/search on a worker thread, poll for the reply */
bool engine_request(Engine *e, const char *history, int movetime_ms);
int engine_poll(Engine *e, char out_move[8], char *status, size_t status_len);
void engine_cancel_all(void);
void engine_set_skill(int skill);
enum { ENGINE_PENDING, ENGINE_DONE, ENGINE_FAILED };

/* ---------- ai.c (built-in engine) ---------- */
const char *ai_level_name(int level);
int ai_level_time_ms(int level);
bool ai_think(const char *fen, const char *moves, int level, uint32_t seed,
              int time_ms, char out[8], AiInfo *info);
bool ai_start(const char *fen, const char *moves, int level, uint32_t seed,
              int time_ms);
int ai_poll(char out[8], AiInfo *info);
bool ai_busy(void);
void ai_cancel(void);
int ai_mating_moves(const char *fen, int mate_in, char out[][8], int max_out);
bool ai_forced_mate(const char *fen, const char *moves, int plies);
int ai_static_eval(const char *fen, const char *moves);
uint64_t ai_perft(const char *fen, int depth);

/* ---------- campaign / puzzles (content.c) ---------- */
typedef struct {
    const char *name;
    const char *title;
    int level;
    int theme;
    const char *greeting;
    const char *win_line;    /* said when the player wins */
    const char *lose_line;   /* said when the general wins */
} General;
const General *campaign_general(int stage);
typedef struct {
    const char *fen;
    int mate_in;
    const char *name;
} Puzzle;
int puzzle_count(void);
const Puzzle *puzzle_get(int index);

/* ---------- profile.c ---------- */
void profile_defaults(Profile *p);
bool profile_load(Profile *p);
bool profile_save(const Profile *p);
size_t profile_encode(const Profile *p, uint8_t *out, size_t cap);
bool profile_decode(Profile *p, const uint8_t *in, size_t len);
void profile_record_game(Profile *p, int level, int outcome, bool counts,
                         int player_moves, bool by_mate);
const char *profile_path_hint(void);

/* ---------- render.c ---------- */
void render_init(int w, int h);
void render_resize(int w, int h);
void render_shutdown(void);
void render_frame(void);
uint8_t *render_fb(void);
bool render_dump_ppm(const char *path);
bool render_validate_assets(char *error, size_t error_len);
const char *board_theme_name(int i);
void render_set_theme(int i);
int render_pick_square(int x, int y);
bool render_square_screen(int sq, float *x, float *y);
int render_hit_test(int x, int y);
void fx_tick(float dt);
void fx_clear(void);
void fx_burst(int kind, float x, float y, int count, uint32_t color);
void fx_square_burst(int kind, int sq, int count, uint32_t color);
void fx_confetti(int count);
int fx_count(void);
void fx_draw(bool screen_layer);
void hit_reset(void);
void hit_add(int id, int x, int y, int w, int h);

/* ---------- term.c ---------- */
bool term_init(int *outW, int *outH);
bool term_check_resize(int *outW, int *outH);
void term_present(const uint8_t *rgba, int w, int h);
int term_poll_key(void);
int term_mouse_axis(int coordinate, bool pixels, int cell_size, int origin);
int term_key_from_gamepad(int control_kind, int control, int value);
void term_shutdown(void);
void term_emergency_restore(void);

/* ---------- sound.c ---------- */
bool sound_init(void);
void sound_shutdown(void);
void sound_play(int id, float vol, float pitch);
unsigned sound_request_count(void);
unsigned sound_cue_count(int id);
int sound_export(const char *dir);
int sound_check(void);
float sound_momentary_lufs(const int16_t *pcm, const float *src, int n);
void sound_music_play(int id, float vol, bool loop);
void sound_music_stop(float fade_seconds);
int sound_music_current(void);
void sound_set_volumes(int music_vol, int sfx_vol);

#endif

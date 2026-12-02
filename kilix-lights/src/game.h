/* game.h - one play session: board, moves, undo, hints, timer, ripple. */
#ifndef KILIX_LIGHTS_GAME_H
#define KILIX_LIGHTS_GAME_H

#include "levels.h"

typedef struct GameRect {
    int x, y, w, h;
} GameRect;

typedef enum PlayMode {
    MODE_CAMPAIGN = 0,
    MODE_QUICK,
    MODE_DAILY,
    MODE_RUSH,
    MODE_DEMO
} PlayMode;

enum { HISTORY_CAP = 256 };

typedef struct Game {
    PlayMode mode;
    int level;                  /* campaign level, or rush index */
    Puzzle puzzle;
    Board board;
    int moves;
    int hints;
    double elapsed;             /* seconds of unpaused play */
    int history_len;
    Board history[HISTORY_CAP];
    int focus_cell;
    int hover_cell;
    int pressed_cell;
    int hint_cell;
    double hint_time;
    bool keyboard_focus;
    bool won;
    double win_time;
    double pulse;
    /* Presentation: each cell shows `visual` once its ripple delay has run
     * out; `glow` eases towards it so lights fade instead of popping. */
    uint8_t visual[MAX_CELLS];
    float delay[MAX_CELLS];
    float glow[MAX_CELLS];
    float bounce[MAX_CELLS];
} Game;

void game_start(Game *game, PlayMode mode, int level, const Puzzle *puzzle);
void game_restart(Game *game);
/* Press a cell. ended_on reports whether the pressed cell is now lit. */
bool game_press(Game *game, int cell, bool *ended_on);
bool game_undo(Game *game);
/* Next press of a minimum solution from the current board, preferring the
 * cell nearest the focus; -1 when already dark. Counts a hint. */
int game_hint(Game *game);
bool game_cell_present(const Game *game, int cell);
int game_lit(const Game *game);
int game_cells(const Game *game);
void game_move_focus(Game *game, int dx, int dy);

/* Advance timers and the ripple. Returns cells whose shown state changed
 * this step; *went_dark receives those that turned off. */
uint64_t game_update(Game *game, double dt, bool reduced_motion,
                     uint64_t *went_dark);
/* Snap all presentation state to the board (no animation). */
void game_settle(Game *game);

/* Board geometry: cell size and gap that fit `area`, centred. */
GameRect board_cell_rect(const PuzzleRules *rules, GameRect area, int cell);
int board_cell_at(const PuzzleRules *rules, GameRect area, int x, int y);

bool game_selftest(void);

#endif

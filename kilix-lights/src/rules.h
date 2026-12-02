/* rules.h - the generic switch-board model, solver and generator.
 *
 * A board is w x h cells (3..7 each), optionally with holes (shape mask).
 * Pressing a present cell advances every cell its wiring reaches by one
 * state, modulo `states` (2 = on/off, 3 = off/dim/bright). The goal is every
 * cell at state zero. Because every puzzle is built by pressing switches on
 * a dark board, every supplied puzzle is solvable; the solver finds the
 * minimum number of presses (the par) by elimination over GF(2) or GF(3).
 */
#ifndef KILIX_LIGHTS_RULES_H
#define KILIX_LIGHTS_RULES_H

#include "types.h"

typedef enum Wiring {
    WIRE_PLUS = 0,   /* itself and the four orthogonal neighbours  */
    WIRE_CROSS,      /* itself and the four diagonal neighbours    */
    WIRE_BLOCK,      /* itself and all eight surrounding neighbours */
    WIRE_COUNT
} Wiring;

typedef struct PuzzleRules {
    uint8_t w;
    uint8_t h;
    uint8_t wiring;   /* Wiring */
    uint8_t states;   /* 2 or 3 */
    bool wrap;        /* edges connect to the opposite edge */
    uint64_t shape;   /* bit i set: cell i exists */
} PuzzleRules;

typedef struct Board {
    uint8_t v[MAX_CELLS];
} Board;

enum { RULES_MIN_SIDE = 3, RULES_MAX_SIDE = MAX_BOARD };

/* A full w x h rectangle with the given wiring. */
PuzzleRules rules_make(int w, int h, Wiring wiring, int states, bool wrap);
/* Parse rows of '#' (cell) and '.' (hole); NULL means a full rectangle.
 * Returns false (and leaves rules untouched) on a malformed shape. */
bool rules_apply_shape(PuzzleRules *rules, const char *rows);
bool rules_valid(const PuzzleRules *rules);
int rules_cells(const PuzzleRules *rules);        /* w * h */
int rules_present(const PuzzleRules *rules);      /* cells that exist */
bool rules_has_cell(const PuzzleRules *rules, int cell);
const char *rules_wiring_name(int wiring);

/* Cells reached by pressing `cell` (only present cells). 0 if invalid. */
uint64_t rules_reach(const PuzzleRules *rules, int cell);
/* Press once. False (and no change) for an absent cell. */
bool rules_press(const PuzzleRules *rules, Board *board, int cell);
bool rules_board_dark(const PuzzleRules *rules, const Board *board);
int rules_board_lit(const PuzzleRules *rules, const Board *board);
bool rules_board_equal(const PuzzleRules *rules, const Board *a,
                       const Board *b);

/* Minimum presses that darken `board`; presses[i] = times to press cell i.
 * Returns -1 when the board cannot be darkened. `exact` (optional) reports
 * whether the null space was small enough to search completely. */
int rules_solve(const PuzzleRules *rules, const Board *board,
                uint8_t presses[MAX_CELLS], bool *exact);
/* Dimension of the press null space (presses that change nothing). */
int rules_nullity(const PuzzleRules *rules);

/* Deterministically scramble a dark board with presses until its par lies in
 * [par_min, par_max]. Falls back to the closest attempt. Returns the par. */
int rules_generate(const PuzzleRules *rules, uint32_t seed, int par_min,
                   int par_max, Board *out);

/* Small deterministic generator shared by puzzle generation and modes. */
uint32_t rules_random(uint32_t *state);

bool rules_selftest(void);

#endif

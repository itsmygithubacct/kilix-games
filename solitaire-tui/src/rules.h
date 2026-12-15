/* rules.h - the card games as pure data: deal, legality, moves, hints.
 *
 * No I/O, no clocks, no globals. A Game is a plain value that can be copied
 * for undo, search and tests. Every card has a unique id (0..ncards-1) that
 * keeps its identity across moves, so the renderer can animate it; face[id]
 * says which of the 52 faces it shows (suit * 13 + rank - 1, suits in the
 * order spade, heart, diamond, club; hearts and diamonds are red).
 */
#ifndef KS_RULES_H
#define KS_RULES_H

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

enum { MAX_CARDS = 104, MAX_PILES = 40, PILE_CAP = 104, MAX_MOVES = 512 };

typedef enum Variant {
    V_KLONDIKE1 = 0,
    V_KLONDIKE3,
    V_SPIDER1,
    V_SPIDER2,
    V_SPIDER4,
    V_FREECELL,
    V_PYRAMID,
    V_TRIPEAKS,
    V_COUNT
} Variant;

typedef enum PileKind {
    PK_STOCK = 0,
    PK_WASTE,
    PK_FOUND,
    PK_TABLEAU,
    PK_CELL,
    PK_SLOT       /* one card on a pyramid/peaks grid: (row, x) geometry */
} PileKind;

typedef struct Pile {
    uint8_t kind;
    uint8_t n;
    uint8_t down;          /* the first `down` cards are face down */
    uint8_t row, x;        /* slot geometry (half-card x units) */
    uint8_t c[PILE_CAP];
} Pile;

typedef enum MoveKind { MV_NONE = 0, MV_MOVE, MV_STOCK } MoveKind;

/* MV_MOVE takes cards src[idx..] onto dst. Pyramid pairs: src and dst each
 * name one available card that together make 13; both go to the discard. */
typedef struct Move {
    uint8_t kind, src, idx, dst;
} Move;

typedef struct Game {
    uint8_t variant;
    uint8_t npiles;
    uint8_t ncards;
    uint8_t stock, waste, found0, nfound, tab0, ntab, cell0, ncell, slot0, nslot;
    uint8_t fan;           /* waste cards shown fanned (deal three) */
    uint8_t passes;        /* times the waste went back to the stock */
    uint8_t chain;         /* peaks: current run of plays from the board */
    uint8_t face[MAX_CARDS];
    uint32_t seed;
    int32_t score;
    uint32_t moves;
    Pile p[MAX_PILES];
} Game;

/* ---- faces ---- */
static inline int face_rank(int face) { return face % 13 + 1; }
static inline int face_suit(int face) { return face / 13; }
static inline bool face_red(int face) { int s = face / 13; return s == 1 || s == 2; }

const char *variant_name(Variant v);       /* "Klondike", "Spider", ... */
const char *variant_detail(Variant v);     /* "Draw one", "Two suits", ... */
const char *variant_blurb(Variant v);      /* one-line goal for the picker */
const char *variant_key(Variant v);        /* stable id for saves: "klondike1" */

/* ---- deal and queries ---- */
void game_deal(Game *g, Variant v, uint32_t seed);
int  game_card_face(const Game *g, int id);
int  game_top(const Game *g, int pile);            /* card id, or -1 */
bool game_face_up(const Game *g, int pile, int idx);
bool game_won(const Game *g);
int  game_cards_home(const Game *g);               /* progress measure */
bool game_slot_free(const Game *g, int pile);      /* slot uncovered */

/* ---- legality ---- */
bool game_can_lift(const Game *g, int pile, int idx);
bool game_can_move(const Game *g, int src, int idx, int dst);
bool game_can_stock(const Game *g);
/* Most cards one free-cell move may carry to dst (FreeCell supermove). */
int  game_move_capacity(const Game *g, int dst);

/* ---- change ---- */
bool game_apply(Game *g, Move m);          /* false (and no change) if illegal */
/* Forced or automatic follow-ups (Spider runs going home, safe foundation
 * plays when `auto_play`, the Klondike finish when everything is revealed).
 * Fills *m and returns true if one is due; the caller applies it. */
bool game_next_auto(const Game *g, bool auto_play, Move *m);
bool game_can_finish(const Game *g);       /* Klondike: all revealed, stock empty */

/* ---- search ---- */
int  game_list_moves(const Game *g, Move *out, int cap);
/* A plan contains only legal moves replayed through to a win, including
 * automatic foundation moves. A bounded search may return no plan. */
enum { FREECELL_PLAN_CAP = 256 };
typedef struct FreeCellPlan {
    uint64_t positions[FREECELL_PLAN_CAP];
    Move moves[FREECELL_PLAN_CAP];
    uint64_t missed;
    int count;
} FreeCellPlan;
bool freecell_solve(const Game *g, FreeCellPlan *plan);

/* Zero the plan once. Reuses the winning line after moves or undo.
 * Pass NULL for quick heuristic hints without a search. */
int  game_hints_with_plan(const Game *g, Move *out, int cap, FreeCellPlan *plan);
/* Useful moves best first (pointless shuffles dropped); the stock last. */
int  game_hints(const Game *g, Move *out, int cap);
/* True when no move can ever make progress again (stock cycles included). */
bool game_stuck(const Game *g);
uint64_t game_hash(const Game *g);
/* Every card id appears exactly once and every pile is within bounds. */
bool game_check(const Game *g, char *why, size_t why_size);

/* Deterministic auto-player used by the self-test. */
typedef struct Autoplayer {
    uint64_t seen[4096];
    FreeCellPlan freecell;
} Autoplayer;
void autoplayer_reset(Autoplayer *ap);
bool autoplayer_choose(Autoplayer *ap, const Game *g, Move *m);

/* splitmix64, used by deals and tests */
uint64_t rng_next(uint64_t *state);

#endif

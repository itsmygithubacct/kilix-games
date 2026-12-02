/* levels.h - campaign chapters, quick-play, daily and rush puzzle sources. */
#ifndef KILIX_LIGHTS_LEVELS_H
#define KILIX_LIGHTS_LEVELS_H

#include "rules.h"

enum {
    CHAPTER_COUNT = 5,
    LEVELS_PER_CHAPTER = 10,
    LEVEL_COUNT = CHAPTER_COUNT * LEVELS_PER_CHAPTER,
    CHAPTER_UNLOCK_SOLVES = 6,
    RUSH_SECONDS = 180,
    RUSH_SOLVE_BONUS_SECONDS = 8
};

typedef enum QuickWiring {
    QUICK_PLUS = 0,
    QUICK_CROSS,
    QUICK_BLOCK,
    QUICK_WRAP,
    QUICK_DIMMER,
    QUICK_WIRING_COUNT
} QuickWiring;

typedef enum Difficulty {
    DIFF_EASY = 0,
    DIFF_NORMAL,
    DIFF_HARD,
    DIFF_COUNT
} Difficulty;

typedef struct Puzzle {
    PuzzleRules rules;
    Board start;
    int par;
    char title[32];        /* e.g. "FIRST SWITCH" */
    const char *tip;       /* optional teaching line, may be NULL */
} Puzzle;

typedef struct ChapterInfo {
    const char *name;      /* "THE WORKSHOP" */
    const char *twist;     /* one-line description of the chapter rule */
    uint32_t accent;       /* UI accent colour for the chapter */
} ChapterInfo;

const ChapterInfo *levels_chapter(int chapter);
const char *levels_name(int level);           /* level = 0..LEVEL_COUNT-1 */
/* Build a campaign puzzle. Deterministic and cached after the first call. */
bool levels_campaign(int level, Puzzle *out);

const char *levels_quick_wiring_name(int wiring);
const char *levels_difficulty_name(int difficulty);
PuzzleRules levels_quick_rules(int size, int wiring);
void levels_quick(int size, int wiring, int difficulty, uint32_t seed,
                  Puzzle *out);

/* Daily puzzle for a local calendar day encoded as YYYYMMDD. */
void levels_daily(uint32_t yyyymmdd, Puzzle *out);
/* Days since 1970-01-01 for a YYYYMMDD value (for streaks); -1 if invalid. */
int32_t levels_day_number(uint32_t yyyymmdd);

/* The index-th puzzle of a rush run (index 0 is the first). */
void levels_rush(int index, uint32_t run_seed, Puzzle *out);
int levels_rush_points(int par, int moves);

/* Stars for a finished puzzle: 3 at par without hints, hints cap at 2. */
int levels_stars(int par, int moves, int hints);
/* Highest move count that still earns `stars` stars (stars 2 or 3). */
int levels_star_limit(int par, int stars);

bool levels_selftest(void);

#endif

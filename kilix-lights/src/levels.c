/* levels.c - the authored campaign and the generated puzzle modes.
 * Contract: src/levels.h. */
#include "levels.h"

#include <stdio.h>
#include <string.h>

typedef struct LevelDef {
    const char *name;
    uint8_t w, h, wiring, states;
    bool wrap;
    const char *shape;     /* NULL: full rectangle */
    const char *presses;   /* hand-built start: cells pressed from dark */
    uint8_t par_min, par_max;
    const char *tip;
} LevelDef;

#define P WIRE_PLUS
#define X WIRE_CROSS
#define B WIRE_BLOCK

static const ChapterInfo chapters[CHAPTER_COUNT] = {
    {"THE WORKSHOP", "EACH SWITCH FLIPS ITSELF AND ITS FOUR NEIGHBOURS", 0xf2b950},
    {"THE GREENHOUSE", "ODD-SHAPED BEDS - GAPS BREAK THE WIRING", 0x8fd694},
    {"THE OBSERVATORY", "DIAGONAL AND BLOCK WIRING", 0x8fb8ff},
    {"THE THEATRE", "DIMMERS CYCLE DIM, BRIGHT, THEN OFF", 0xff8a7a},
    {"THE POWER STATION", "WIRES WRAP AROUND TO THE FAR EDGE", 0x6fe0d8},
};

static const LevelDef defs[LEVEL_COUNT] = {
    /* 1 - The Workshop: the classic wiring, growing boards. */
    {"FIRST SWITCH", 3, 3, P, 2, false, NULL, "4", 0, 0,
     "PRESS THE MIDDLE SWITCH - IT FLIPS ITS FOUR NEIGHBOURS TOO"},
    {"TWO CORNERS", 3, 3, P, 2, false, NULL, "0,8", 0, 0,
     "CORNER SWITCHES REACH ONLY TWO NEIGHBOURS"},
    {"THE EDGE", 3, 3, P, 2, false, NULL, "1,3,5", 0, 0,
     "STUCK? T SHOWS A HINT, U TAKES A MOVE BACK"},
    {"BENCH TEST", 4, 4, P, 2, false, NULL, NULL, 3, 4, NULL},
    {"LOOSE WIRE", 4, 4, P, 2, false, NULL, NULL, 4, 5, NULL},
    {"CLASSIC", 5, 5, P, 2, false, NULL, NULL, 4, 5,
     "ORDER NEVER MATTERS - ONLY WHICH SWITCHES YOU PRESS"},
    {"FUSE BOX", 5, 5, P, 2, false, NULL, NULL, 6, 7, NULL},
    {"OVERTIME", 5, 5, P, 2, false, NULL, NULL, 8, 9, NULL},
    {"WIDE PANEL", 6, 5, P, 2, false, NULL, NULL, 7, 9, NULL},
    {"MASTER PANEL", 7, 7, P, 2, false, NULL, NULL, 10, 12, NULL},

    /* 2 - The Greenhouse: shaped boards. */
    {"SEEDLING", 3, 3, P, 2, false, "###/#.#/###", "1", 0, 0,
     "GAPS IN THE BED CARRY NO WIRING"},
    {"SPROUT", 5, 5, P, 2, false, "..#../..#../#####/..#../..#..", NULL,
     2, 3, NULL},
    {"FLOWERBED", 5, 5, P, 2, false, ".###./#####/#####/#####/.###.", NULL,
     4, 5, NULL},
    {"TRELLIS", 5, 5, P, 2, false, "#.#.#/#####/#.#.#/#####/#.#.#", NULL,
     4, 6, NULL},
    {"WINDOW BOX", 7, 3, P, 2, false, "#######/#.#.#.#/#######", NULL,
     4, 5, NULL},
    {"HEDGE MAZE", 5, 5, P, 2, false, "#####/#...#/#.#.#/#...#/#####", NULL,
     5, 6, "A LONE SWITCH FLIPS ONLY ITSELF"},
    {"IVY", 6, 6, P, 2, false,
     "##..../###.../.###../..###./...###/....##", NULL, 5, 7, NULL},
    {"GLASSHOUSE", 6, 6, P, 2, false,
     ".####./######/##..##/##..##/######/.####.", NULL, 6, 8, NULL},
    {"BLOSSOM", 7, 7, P, 2, false,
     ".#.#.#./#######/.#####./#######/.#####./#######/.#.#.#.", NULL,
     7, 9, NULL},
    {"ARBORETUM", 7, 7, P, 2, false,
     "..###../.#####./#######/###.###/#######/.#####./..###..", NULL,
     9, 12, NULL},

    /* 3 - The Observatory: diagonal (cross) and block wiring. */
    {"STARLIGHT", 3, 3, X, 2, false, NULL, "4", 0, 0,
     "CROSS WIRING FLIPS THE DIAGONALS, NOT THE SIDES"},
    {"TWIN STARS", 3, 3, X, 2, false, NULL, NULL, 2, 3, NULL},
    {"CONSTELLATION", 4, 4, X, 2, false, NULL, NULL, 3, 4, NULL},
    {"NEBULA", 3, 3, B, 2, false, NULL, "0,8", 0, 0,
     "BLOCK WIRING FLIPS ALL EIGHT SURROUNDING SWITCHES"},
    {"CLUSTER", 4, 4, B, 2, false, NULL, NULL, 3, 4, NULL},
    {"ORBIT", 5, 5, X, 2, false, NULL, NULL, 4, 6, NULL},
    {"ECLIPSE", 5, 5, B, 2, false, NULL, NULL, 4, 6, NULL},
    {"COMET TAIL", 6, 6, X, 2, false, NULL, NULL, 6, 8, NULL},
    {"GALAXY", 6, 6, B, 2, false, NULL, NULL, 6, 8, NULL},
    {"STAR CHART", 7, 7, X, 2, false, NULL, NULL, 8, 11, NULL},

    /* 4 - The Theatre: three-state dimmers. */
    {"SPOTLIGHT", 3, 3, P, 3, false, NULL, "4,4", 0, 0,
     "DIMMERS GO DIM, BRIGHT, OFF - ONE PRESS TURNS BRIGHT TO OFF"},
    {"HOUSE LIGHTS", 3, 3, P, 3, false, NULL, "4", 0, 0,
     "A DIM LIGHT NEEDS TWO MORE PRESSES TO GO OUT"},
    {"FOOTLIGHTS", 4, 3, P, 3, false, NULL, NULL, 2, 3, NULL},
    {"CURTAIN CALL", 4, 4, P, 3, false, NULL, NULL, 3, 4, NULL},
    {"ENCORE", 5, 3, P, 3, false, NULL, NULL, 3, 5, NULL},
    {"MATINEE", 5, 5, P, 3, false, NULL, NULL, 4, 6, NULL},
    {"BALCONY", 5, 5, P, 3, false, ".###./#####/#####/#.#.#/#.#.#", NULL,
     5, 7, NULL},
    {"DRESS CIRCLE", 5, 5, X, 3, false, NULL, NULL, 5, 7, NULL},
    {"LIMELIGHT", 6, 6, P, 3, false, NULL, NULL, 7, 9, NULL},
    {"GRAND FINALE", 6, 6, P, 3, false, NULL, NULL, 9, 12, NULL},

    /* 5 - The Power Station: wrap-around wiring. */
    {"LOOPBACK", 4, 4, P, 2, true, NULL, "0", 0, 0,
     "EDGE SWITCHES REACH ROUND TO THE OPPOSITE SIDE"},
    {"RING MAIN", 4, 4, P, 2, true, NULL, NULL, 2, 3, NULL},
    {"TURBINE", 5, 5, P, 2, true, NULL, NULL, 3, 4, NULL},
    {"FEEDBACK", 4, 4, X, 2, true, NULL, NULL, 3, 4, NULL},
    {"SUBSTATION", 5, 5, P, 2, true, NULL, NULL, 5, 6, NULL},
    {"GRID LOCK", 6, 6, P, 2, true, NULL, NULL, 5, 7, NULL},
    {"HIGH VOLTAGE", 5, 5, P, 3, true, NULL, NULL, 5, 7, NULL},
    {"DYNAMO", 7, 7, P, 2, true, NULL, NULL, 8, 10, NULL},
    {"OVERLOAD", 6, 6, P, 3, true, NULL, NULL, 8, 10, NULL},
    {"POWER DOWN", 7, 7, P, 2, true, NULL, NULL, 12, 15, NULL},
};

#undef P
#undef X
#undef B

static Puzzle cache[LEVEL_COUNT];
static bool cached[LEVEL_COUNT];

const ChapterInfo *levels_chapter(int chapter)
{
    return &chapters[iclampi(chapter, 0, CHAPTER_COUNT - 1)];
}

static const LevelDef *def_for(int level)
{
    return &defs[level];
}

const char *levels_name(int level)
{
    if (level < 0 || level >= LEVEL_COUNT) return "";
    return def_for(level)->name;
}

static bool build(const LevelDef *def, uint32_t seed, Puzzle *out)
{
    memset(out, 0, sizeof *out);
    out->rules = rules_make(def->w, def->h, (Wiring)def->wiring, def->states,
                            def->wrap);
    if (!rules_apply_shape(&out->rules, def->shape)) return false;
    if (def->presses != NULL) {
        const char *p = def->presses;
        while (*p != '\0') {
            int cell = 0;
            if (*p < '0' || *p > '9') return false;
            while (*p >= '0' && *p <= '9') cell = cell * 10 + (*p++ - '0');
            if (!rules_press(&out->rules, &out->start, cell)) return false;
            if (*p == ',') p++;
        }
        out->par = rules_solve(&out->rules, &out->start, NULL, NULL);
    } else {
        out->par = rules_generate(&out->rules, seed, def->par_min,
                                  def->par_max, &out->start);
    }
    snprintf(out->title, sizeof out->title, "%s", def->name);
    out->tip = def->tip;
    return out->par >= 1;
}

bool levels_campaign(int level, Puzzle *out)
{
    if (level < 0 || level >= LEVEL_COUNT || out == NULL) return false;
    if (!cached[level]) {
        uint32_t seed = 0x51u + (uint32_t)level * 7919u;
        if (!build(def_for(level), seed, &cache[level])) return false;
        cached[level] = true;
    }
    *out = cache[level];
    return true;
}

const char *levels_quick_wiring_name(int wiring)
{
    static const char *names[QUICK_WIRING_COUNT] = {
        "PLUS", "CROSS", "BLOCK", "WRAP", "DIMMER"
    };
    return names[iclampi(wiring, 0, QUICK_WIRING_COUNT - 1)];
}

const char *levels_difficulty_name(int difficulty)
{
    static const char *names[DIFF_COUNT] = {"EASY", "NORMAL", "HARD"};
    return names[iclampi(difficulty, 0, DIFF_COUNT - 1)];
}

PuzzleRules levels_quick_rules(int size, int wiring)
{
    size = iclampi(size, 3, 7);
    switch (wiring) {
    case QUICK_CROSS: return rules_make(size, size, WIRE_CROSS, 2, false);
    case QUICK_BLOCK: return rules_make(size, size, WIRE_BLOCK, 2, false);
    case QUICK_WRAP:
        /* 3x3 wrap-around wiring degenerates; use a 4x4 ring there. */
        return rules_make(size == 3 ? 4 : size, size == 3 ? 4 : size,
                          WIRE_PLUS, 2, true);
    case QUICK_DIMMER: return rules_make(size, size, WIRE_PLUS, 3, false);
    default: return rules_make(size, size, WIRE_PLUS, 2, false);
    }
}

static void par_range(int present, int difficulty, int *lo, int *hi)
{
    switch (difficulty) {
    case DIFF_EASY:
        *lo = imaxi(1, present / 9);
        *hi = imaxi(2, present / 6);
        break;
    case DIFF_HARD:
        *lo = present / 4 + 2;
        *hi = present / 3 + 2;
        break;
    default:
        *lo = present / 6 + 1;
        *hi = present / 4 + 1;
        break;
    }
}

void levels_quick(int size, int wiring, int difficulty, uint32_t seed,
                  Puzzle *out)
{
    int lo;
    int hi;
    memset(out, 0, sizeof *out);
    out->rules = levels_quick_rules(size, wiring);
    par_range(rules_present(&out->rules), difficulty, &lo, &hi);
    out->par = rules_generate(&out->rules, seed, lo, hi, &out->start);
    snprintf(out->title, sizeof out->title, "%dX%d %s %s",
             out->rules.w, out->rules.h, levels_quick_wiring_name(wiring),
             levels_difficulty_name(difficulty));
}

int32_t levels_day_number(uint32_t yyyymmdd)
{
    int y = (int)(yyyymmdd / 10000u);
    int m = (int)(yyyymmdd / 100u % 100u);
    int d = (int)(yyyymmdd % 100u);
    int era;
    int yoe;
    int doy;
    int doe;
    if (y < 1970 || y > 9999 || m < 1 || m > 12 || d < 1 || d > 31) return -1;
    y -= m <= 2;
    era = y / 400;
    yoe = y - era * 400;
    doy = (153 * (m + (m > 2 ? -3 : 9)) + 2) / 5 + d - 1;
    doe = yoe * 365 + yoe / 4 - yoe / 100 + doy;
    return era * 146097 + doe - 719468;
}

void levels_daily(uint32_t yyyymmdd, Puzzle *out)
{
    static const struct {
        int size;
        int wiring;
        int difficulty;
    } week[7] = {
        {6, QUICK_BLOCK, DIFF_NORMAL},  /* Sunday */
        {5, QUICK_PLUS, DIFF_NORMAL},
        {5, QUICK_CROSS, DIFF_NORMAL},
        {5, QUICK_WRAP, DIFF_NORMAL},
        {5, QUICK_DIMMER, DIFF_NORMAL},
        {6, QUICK_PLUS, DIFF_HARD},
        {7, QUICK_PLUS, DIFF_HARD},     /* Saturday */
    };
    int32_t day = levels_day_number(yyyymmdd);
    int weekday = day < 0 ? 1 : (int)((day + 4) % 7);
    uint32_t seed = yyyymmdd * 2654435761u ^ 0x44a11eu;
    levels_quick(week[weekday].size, week[weekday].wiring,
                 week[weekday].difficulty, seed, out);
    snprintf(out->title, sizeof out->title, "DAILY %04u-%02u-%02u",
             yyyymmdd / 10000u, yyyymmdd / 100u % 100u, yyyymmdd % 100u);
}

void levels_rush(int index, uint32_t run_seed, Puzzle *out)
{
    int size = 3 + imini(4, imaxi(0, index) / 3);
    uint32_t seed = run_seed * 747796405u + (uint32_t)index * 2891336453u;
    levels_quick(size, QUICK_PLUS, index % 3 == 2 ? DIFF_HARD : DIFF_NORMAL,
                 seed, out);
    snprintf(out->title, sizeof out->title, "RUSH %d", index + 1);
}

int levels_rush_points(int par, int moves)
{
    int base = 10 * imaxi(1, par);
    int bonus = moves <= par ? base : imaxi(0, base - 5 * (moves - par));
    return base + bonus;
}

int levels_star_limit(int par, int stars)
{
    if (stars >= 3) return par;
    return par + imaxi(2, (par + 1) / 2);
}

int levels_stars(int par, int moves, int hints)
{
    if (moves <= levels_star_limit(par, 3) && hints == 0) return 3;
    if (moves <= levels_star_limit(par, 2)) return 2;
    return 1;
}

bool levels_selftest(void)
{
    Puzzle a;
    Puzzle b;
    uint8_t presses[MAX_CELLS];
    for (int level = 0; level < LEVEL_COUNT; level++) {
        bool exact = false;
        const LevelDef *def = def_for(level);
        if (!levels_campaign(level, &a) || !rules_valid(&a.rules)) return false;
        if (rules_board_dark(&a.rules, &a.start)) return false;
        if (rules_solve(&a.rules, &a.start, presses, &exact) != a.par ||
            !exact)
            return false;
        if (def->presses == NULL &&
            (a.par < def->par_min || a.par > def->par_max))
            return false;
        /* Cached and rebuilt puzzles agree. */
        cached[level] = false;
        if (!levels_campaign(level, &b) || b.par != a.par ||
            !rules_board_equal(&a.rules, &a.start, &b.start))
            return false;
    }
    for (int size = 3; size <= 7; size++)
        for (int wiring = 0; wiring < QUICK_WIRING_COUNT; wiring++)
            for (int diff = 0; diff < DIFF_COUNT; diff++) {
                bool exact = false;
                levels_quick(size, wiring, diff, 99u, &a);
                if (a.par < 1 || rules_board_dark(&a.rules, &a.start) ||
                    rules_solve(&a.rules, &a.start, NULL, &exact) != a.par ||
                    !exact)
                    return false;
            }
    if (levels_day_number(19700101u) != 0 ||
        levels_day_number(20261201u) - levels_day_number(20261130u) != 1 ||
        levels_day_number(20270101u) - levels_day_number(20261231u) != 1 ||
        levels_day_number(20261301u) != -1)
        return false;
    levels_daily(20261201u, &a);
    levels_daily(20261201u, &b);
    if (a.par < 1 || !rules_board_equal(&a.rules, &a.start, &b.start))
        return false;
    levels_rush(0, 5u, &a);
    levels_rush(12, 5u, &b);
    if (a.rules.w != 3 || b.rules.w != 7) return false;
    if (levels_stars(5, 5, 0) != 3 || levels_stars(5, 5, 1) != 2 ||
        levels_stars(5, 8, 0) != 2 || levels_stars(5, 9, 0) != 1 ||
        levels_rush_points(4, 4) != 80 || levels_rush_points(4, 20) != 40)
        return false;
    return true;
}

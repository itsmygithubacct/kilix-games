/* rules.c - wiring, presses, the GF(2)/GF(3) solver and the generator.
 * Contract: src/rules.h. */
#include "rules.h"

#include <string.h>

/* The null space is searched exhaustively up to this many combinations. */
enum { SOLVE_COMBINATION_LIMIT = 20000 };

static int popcount64(uint64_t value)
{
    int count = 0;
    while (value != 0u) {
        value &= value - 1u;
        count++;
    }
    return count;
}

uint32_t rules_random(uint32_t *state)
{
    uint32_t x = (*state += 0x9e3779b9u);
    x ^= x >> 16;
    x *= 0x85ebca6bu;
    x ^= x >> 13;
    x *= 0xc2b2ae35u;
    x ^= x >> 16;
    return x;
}

static uint64_t full_mask(int cells)
{
    return cells >= 64 ? UINT64_MAX : ((UINT64_C(1) << cells) - 1u);
}

PuzzleRules rules_make(int w, int h, Wiring wiring, int states, bool wrap)
{
    PuzzleRules rules;
    memset(&rules, 0, sizeof rules);
    rules.w = (uint8_t)iclampi(w, RULES_MIN_SIDE, RULES_MAX_SIDE);
    rules.h = (uint8_t)iclampi(h, RULES_MIN_SIDE, RULES_MAX_SIDE);
    rules.wiring = (uint8_t)((int)wiring >= 0 && wiring < WIRE_COUNT ?
                             wiring : WIRE_PLUS);
    rules.states = (uint8_t)(states == 3 ? 3 : 2);
    rules.wrap = wrap;
    rules.shape = full_mask(rules.w * rules.h);
    return rules;
}

bool rules_apply_shape(PuzzleRules *rules, const char *rows)
{
    uint64_t shape = 0u;
    int row = 0;
    int col = 0;
    if (rules == NULL) return false;
    if (rows == NULL) {
        rules->shape = full_mask(rules->w * rules->h);
        return true;
    }
    for (const char *p = rows;; p++) {
        if (*p == '/' || *p == '\0') {
            if (col != rules->w) return false;
            row++;
            col = 0;
            if (*p == '\0') break;
            continue;
        }
        if (row >= rules->h || col >= rules->w) return false;
        if (*p == '#') shape |= UINT64_C(1) << (row * rules->w + col);
        else if (*p != '.') return false;
        col++;
    }
    if (row != rules->h || shape == 0u) return false;
    rules->shape = shape;
    return true;
}

bool rules_valid(const PuzzleRules *rules)
{
    return rules != NULL && rules->w >= RULES_MIN_SIDE &&
           rules->w <= RULES_MAX_SIDE && rules->h >= RULES_MIN_SIDE &&
           rules->h <= RULES_MAX_SIDE && rules->wiring < WIRE_COUNT &&
           (rules->states == 2 || rules->states == 3) &&
           rules->shape != 0u &&
           (rules->shape & ~full_mask(rules->w * rules->h)) == 0u;
}

int rules_cells(const PuzzleRules *rules)
{
    return rules != NULL ? rules->w * rules->h : 0;
}

int rules_present(const PuzzleRules *rules)
{
    return rules != NULL ? popcount64(rules->shape) : 0;
}

bool rules_has_cell(const PuzzleRules *rules, int cell)
{
    return rules != NULL && cell >= 0 && cell < rules->w * rules->h &&
           (rules->shape & (UINT64_C(1) << cell)) != 0u;
}

const char *rules_wiring_name(int wiring)
{
    switch (wiring) {
    case WIRE_CROSS: return "CROSS";
    case WIRE_BLOCK: return "BLOCK";
    default: return "PLUS";
    }
}

uint64_t rules_reach(const PuzzleRules *rules, int cell)
{
    static const int plus[][2] = {{0, 0}, {-1, 0}, {1, 0}, {0, -1}, {0, 1}};
    static const int cross[][2] = {{0, 0}, {-1, -1}, {1, -1}, {-1, 1}, {1, 1}};
    static const int block[][2] = {{0, 0}, {-1, 0}, {1, 0}, {0, -1}, {0, 1},
                                   {-1, -1}, {1, -1}, {-1, 1}, {1, 1}};
    const int (*offsets)[2] = plus;
    int count = 5;
    uint64_t mask = 0u;
    int row;
    int col;

    if (!rules_valid(rules) || !rules_has_cell(rules, cell)) return 0u;
    if (rules->wiring == WIRE_CROSS) offsets = cross;
    else if (rules->wiring == WIRE_BLOCK) {
        offsets = block;
        count = 9;
    }
    row = cell / rules->w;
    col = cell % rules->w;
    for (int i = 0; i < count; i++) {
        int x = col + offsets[i][0];
        int y = row + offsets[i][1];
        int target;
        if (rules->wrap) {
            x = (x + rules->w) % rules->w;
            y = (y + rules->h) % rules->h;
        } else if (x < 0 || y < 0 || x >= rules->w || y >= rules->h) {
            continue;
        }
        target = y * rules->w + x;
        if (rules_has_cell(rules, target)) mask |= UINT64_C(1) << target;
    }
    return mask;
}

bool rules_press(const PuzzleRules *rules, Board *board, int cell)
{
    uint64_t reach = rules_reach(rules, cell);
    if (reach == 0u || board == NULL) return false;
    for (int i = 0; i < rules->w * rules->h; i++)
        if ((reach & (UINT64_C(1) << i)) != 0u)
            board->v[i] = (uint8_t)((board->v[i] + 1u) % rules->states);
    return true;
}

bool rules_board_dark(const PuzzleRules *rules, const Board *board)
{
    return rules_board_lit(rules, board) == 0;
}

int rules_board_lit(const PuzzleRules *rules, const Board *board)
{
    int lit = 0;
    if (rules == NULL || board == NULL) return 0;
    for (int i = 0; i < rules->w * rules->h; i++)
        if (rules_has_cell(rules, i) && board->v[i] != 0u) lit++;
    return lit;
}

bool rules_board_equal(const PuzzleRules *rules, const Board *a,
                       const Board *b)
{
    for (int i = 0; i < rules->w * rules->h; i++)
        if (rules_has_cell(rules, i) && a->v[i] != b->v[i]) return false;
    return true;
}

/* ---- elimination over GF(q), q = 2 or 3 ---- */

typedef struct Elimination {
    int n;                         /* variables = equations = present cells */
    int q;
    int rank;
    int cell_of[MAX_CELLS];        /* variable index -> board cell */
    int pivot_col[MAX_CELLS];      /* row -> pivot variable */
    bool is_pivot[MAX_CELLS];
    uint8_t m[MAX_CELLS][MAX_CELLS + 1];
} Elimination;

static uint8_t inverse_mod(uint8_t value, int q)
{
    /* GF(2): 1 -> 1. GF(3): 1 -> 1, 2 -> 2. */
    (void)q;
    return value;
}

static bool eliminate(const PuzzleRules *rules, const Board *board,
                      Elimination *e)
{
    int index_of[MAX_CELLS];
    int cells = rules->w * rules->h;

    memset(e, 0, sizeof *e);
    e->q = rules->states;
    for (int i = 0; i < cells; i++) {
        index_of[i] = -1;
        if (rules_has_cell(rules, i)) {
            index_of[i] = e->n;
            e->cell_of[e->n++] = i;
        }
    }
    for (int var = 0; var < e->n; var++) {
        uint64_t reach = rules_reach(rules, e->cell_of[var]);
        for (int cell = 0; cell < cells; cell++)
            if ((reach & (UINT64_C(1) << cell)) != 0u)
                e->m[index_of[cell]][var] = 1u;
    }
    for (int row = 0; row < e->n; row++) {
        uint8_t value = board != NULL ? board->v[e->cell_of[row]] : 0u;
        e->m[row][e->n] = (uint8_t)((e->q - value % e->q) % e->q);
    }

    for (int col = 0; col < e->n && e->rank < e->n; col++) {
        int found = -1;
        uint8_t inverse;
        for (int row = e->rank; row < e->n; row++)
            if (e->m[row][col] != 0u) {
                found = row;
                break;
            }
        if (found < 0) continue;
        if (found != e->rank) {
            uint8_t temp[MAX_CELLS + 1];
            memcpy(temp, e->m[found], sizeof temp);
            memcpy(e->m[found], e->m[e->rank], sizeof temp);
            memcpy(e->m[e->rank], temp, sizeof temp);
        }
        inverse = inverse_mod(e->m[e->rank][col], e->q);
        for (int k = 0; k <= e->n; k++)
            e->m[e->rank][k] = (uint8_t)(e->m[e->rank][k] * inverse % e->q);
        for (int row = 0; row < e->n; row++) {
            uint8_t factor = e->m[row][col];
            if (row == e->rank || factor == 0u) continue;
            for (int k = 0; k <= e->n; k++)
                e->m[row][k] = (uint8_t)((e->m[row][k] +
                    (e->q - factor) * e->m[e->rank][k]) % e->q);
        }
        e->pivot_col[e->rank] = col;
        e->is_pivot[col] = true;
        e->rank++;
    }
    for (int row = e->rank; row < e->n; row++)
        if (e->m[row][e->n] != 0u) return false;
    return true;
}

int rules_nullity(const PuzzleRules *rules)
{
    Elimination e;
    if (!rules_valid(rules)) return -1;
    (void)eliminate(rules, NULL, &e);
    return e.n - e.rank;
}

int rules_solve(const PuzzleRules *rules, const Board *board,
                uint8_t presses[MAX_CELLS], bool *exact)
{
    static Elimination e;   /* large; the game is single-threaded */
    uint8_t x[MAX_CELLS];
    uint8_t best[MAX_CELLS];
    uint8_t basis[MAX_CELLS][MAX_CELLS];
    uint8_t digit[MAX_CELLS];
    int free_count = 0;
    int weight = 0;
    int best_weight;
    long combinations = 1;
    long steps;

    if (exact != NULL) *exact = false;
    if (!rules_valid(rules) || board == NULL) return -1;
    if (!eliminate(rules, board, &e)) return -1;

    memset(x, 0, sizeof x);
    for (int row = 0; row < e.rank; row++) x[e.pivot_col[row]] = e.m[row][e.n];
    for (int col = 0; col < e.n; col++) {
        if (e.is_pivot[col]) continue;
        memset(basis[free_count], 0, sizeof basis[free_count]);
        basis[free_count][col] = 1u;
        for (int row = 0; row < e.rank; row++)
            basis[free_count][e.pivot_col[row]] =
                (uint8_t)((e.q - e.m[row][col]) % e.q);
        free_count++;
    }
    for (int i = 0; i < e.n; i++) weight += x[i];
    best_weight = weight;
    memcpy(best, x, sizeof best);

    for (int k = 0; k < free_count && combinations <= SOLVE_COMBINATION_LIMIT;
         k++)
        combinations *= e.q;
    if (exact != NULL) *exact = combinations <= SOLVE_COMBINATION_LIMIT;
    if (combinations > SOLVE_COMBINATION_LIMIT)
        combinations = SOLVE_COMBINATION_LIMIT;

    /* Odometer over the null-space coefficients: advancing digit d adds
     * basis vector d once; a digit wrapping to zero has added it q times,
     * which is the identity, so x always equals x0 + sum(digit * basis). */
    memset(digit, 0, sizeof digit);
    for (steps = 1; steps < combinations; steps++) {
        for (int d = 0; d < free_count; d++) {
            for (int i = 0; i < e.n; i++) {
                if (basis[d][i] == 0u) continue;
                weight -= x[i];
                x[i] = (uint8_t)((x[i] + basis[d][i]) % e.q);
                weight += x[i];
            }
            digit[d] = (uint8_t)((digit[d] + 1u) % e.q);
            if (digit[d] != 0u) break;
        }
        if (weight < best_weight) {
            best_weight = weight;
            memcpy(best, x, sizeof best);
        }
    }

    if (presses != NULL) {
        memset(presses, 0, MAX_CELLS);
        for (int i = 0; i < e.n; i++) presses[e.cell_of[i]] = best[i];
    }
    return best_weight;
}

int rules_generate(const PuzzleRules *rules, uint32_t seed, int par_min,
                   int par_max, Board *out)
{
    uint32_t state = seed ^ 0x6c696768u;
    int present[MAX_CELLS];
    int count = 0;
    int best_distance = 1 << 30;
    int best_par = -1;
    Board best;

    if (!rules_valid(rules) || out == NULL) return -1;
    for (int i = 0; i < rules->w * rules->h; i++)
        if (rules_has_cell(rules, i)) present[count++] = i;
    par_min = iclampi(par_min, 1, count * (rules->states - 1));
    par_max = iclampi(par_max, par_min, count * (rules->states - 1));
    memset(&best, 0, sizeof best);

    for (int attempt = 0; attempt < 400; attempt++) {
        Board board;
        int order[MAX_CELLS];
        int span = par_max - par_min + 1;
        int k = par_min + (int)(rules_random(&state) % (uint32_t)span);
        int par;
        int distance;
        bool exact = false;

        /* Overshoot now and then: with a non-trivial null space a random
         * press set often has a cheaper equivalent. */
        if (attempt % 3 == 2) k += 1 + (int)(rules_random(&state) % 3u);
        k = iclampi(k, 1, count);
        memcpy(order, present, sizeof order);
        memset(&board, 0, sizeof board);
        for (int i = 0; i < k; i++) {
            int j = i + (int)(rules_random(&state) % (uint32_t)(count - i));
            int temp = order[i];
            int presses = 1;
            order[i] = order[j];
            order[j] = temp;
            /* A dimmer pressed twice is undone by one more press; pressed
             * once it needs two. Mostly use the former so par tracks k. */
            if (rules->states == 3)
                presses = (rules_random(&state) & 3u) == 0u ? 1 : 2;
            for (int p = 0; p < presses; p++)
                (void)rules_press(rules, &board, order[i]);
        }
        if (rules_board_dark(rules, &board)) continue;
        par = rules_solve(rules, &board, NULL, &exact);
        if (par < 1) continue;
        distance = par < par_min ? par_min - par :
                   (par > par_max ? par - par_max : 0);
        if (distance < best_distance) {
            best_distance = distance;
            best_par = par;
            best = board;
            if (distance == 0) break;
        }
    }
    if (best_par < 0) {
        /* Unreachable for valid rules, but stay solvable regardless. */
        memset(&best, 0, sizeof best);
        (void)rules_press(rules, &best, present[count / 2]);
        best_par = rules_solve(rules, &best, NULL, NULL);
    }
    *out = best;
    return best_par;
}

/* ---- self-test ---- */

static bool check_solution(const PuzzleRules *rules, const Board *board,
                           const uint8_t presses[MAX_CELLS])
{
    Board copy = *board;
    for (int i = 0; i < rules->w * rules->h; i++)
        for (int p = 0; p < presses[i]; p++)
            if (!rules_press(rules, &copy, i)) return false;
    return rules_board_dark(rules, &copy);
}

bool rules_selftest(void)
{
    PuzzleRules r = rules_make(5, 5, WIRE_PLUS, 2, false);
    PuzzleRules shaped = rules_make(5, 5, WIRE_PLUS, 2, false);
    Board board;
    uint8_t presses[MAX_CELLS];
    int par;
    bool exact;

    /* Wiring reach: corner 3, edge 4, centre 5 for PLUS. */
    if (popcount64(rules_reach(&r, 0)) != 3 ||
        popcount64(rules_reach(&r, 2)) != 4 ||
        popcount64(rules_reach(&r, 12)) != 5)
        return false;
    if ((rules_reach(&r, 4) & (UINT64_C(1) << 5)) != 0u) return false;
    r.wiring = WIRE_CROSS;
    if (popcount64(rules_reach(&r, 0)) != 2 ||
        popcount64(rules_reach(&r, 12)) != 5 ||
        (rules_reach(&r, 12) & (UINT64_C(1) << 13)) != 0u)
        return false;
    r.wiring = WIRE_BLOCK;
    if (popcount64(rules_reach(&r, 0)) != 4 ||
        popcount64(rules_reach(&r, 12)) != 9)
        return false;
    r.wiring = WIRE_PLUS;
    r.wrap = true;
    if (popcount64(rules_reach(&r, 0)) != 5 ||
        (rules_reach(&r, 0) & (UINT64_C(1) << 4)) == 0u ||
        (rules_reach(&r, 0) & (UINT64_C(1) << 20)) == 0u)
        return false;
    r.wrap = false;

    /* Known null spaces of the classic puzzle. */
    if (rules_nullity(&r) != 2) return false;
    {
        PuzzleRules four = rules_make(4, 4, WIRE_PLUS, 2, false);
        PuzzleRules seven = rules_make(7, 7, WIRE_PLUS, 2, false);
        if (rules_nullity(&four) != 4 || rules_nullity(&seven) != 0)
            return false;
    }

    /* A single press from dark has par 1 and the solver finds that press. */
    memset(&board, 0, sizeof board);
    rules_press(&r, &board, 12);
    par = rules_solve(&r, &board, presses, &exact);
    if (par != 1 || !exact || presses[12] != 1u ||
        !check_solution(&r, &board, presses))
        return false;

    /* A board needing a quiet-pattern reduction: pressing a null-space
     * pattern plus one switch must still solve in one press. */
    {
        /* Classic 5x5 quiet pattern (a press set that changes nothing). */
        static const char *quiet = "#.#.#/#.#.#/...../#.#.#/#.#.#";
        PuzzleRules q = r;
        Board b;
        memset(&b, 0, sizeof b);
        if (!rules_apply_shape(&q, quiet)) return false;
        for (int i = 0; i < 25; i++)
            if ((q.shape & (UINT64_C(1) << i)) != 0u) rules_press(&r, &b, i);
        if (!rules_board_dark(&r, &b)) return false;
        rules_press(&r, &b, 7);
        if (rules_solve(&r, &b, presses, NULL) != 1) return false;
    }

    /* Shapes: holes are never reached and cannot be pressed. */
    if (!rules_apply_shape(&shaped, ".###./#####/##.##/#####/.###.") ||
        rules_present(&shaped) != 20 || rules_has_cell(&shaped, 12) ||
        (rules_reach(&shaped, 7) & (UINT64_C(1) << 12)) != 0u)
        return false;
    memset(&board, 0, sizeof board);
    if (rules_press(&shaped, &board, 12) || rules_press(&shaped, &board, 0))
        return false;
    if (rules_apply_shape(&shaped, "###/###") ||
        rules_apply_shape(&shaped, "#####/#####/##x##/#####/#####"))
        return false;

    /* Three-state dimmers cycle off -> dim -> bright -> off. */
    {
        PuzzleRules d = rules_make(3, 3, WIRE_PLUS, 3, false);
        memset(&board, 0, sizeof board);
        rules_press(&d, &board, 4);
        rules_press(&d, &board, 4);
        if (board.v[4] != 2u || board.v[1] != 2u || board.v[0] != 0u)
            return false;
        par = rules_solve(&d, &board, presses, &exact);
        if (par != 1 || presses[4] != 1u || !check_solution(&d, &board, presses))
            return false;
        rules_press(&d, &board, 4);
        if (!rules_board_dark(&d, &board)) return false;
    }

    /* Generation: deterministic, in range, solvable, every wiring. */
    for (int wiring = 0; wiring < WIRE_COUNT; wiring++) {
        for (int states = 2; states <= 3; states++) {
            for (int size = 3; size <= 7; size += 2) {
                PuzzleRules g = rules_make(size, size, (Wiring)wiring, states,
                                           wiring == WIRE_PLUS && size == 5);
                Board a;
                Board b;
                int pa = rules_generate(&g, 77u + (uint32_t)size, 2, 6, &a);
                int pb = rules_generate(&g, 77u + (uint32_t)size, 2, 6, &b);
                if (pa < 1 || pa != pb || !rules_board_equal(&g, &a, &b))
                    return false;
                if (rules_solve(&g, &a, presses, NULL) != pa ||
                    !check_solution(&g, &a, presses))
                    return false;
            }
        }
    }
    return true;
}

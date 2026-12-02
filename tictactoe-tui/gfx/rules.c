/* The five variants: positions, legal moves, wins, undo. */
#include "gfx.h"

#include <string.h>

typedef struct {
    int w, h, k;
    bool squares;     /* any 2x2 square also wins (SQUARES) */
} Shape;

static const Shape SHAPES[VAR_COUNT] = {
    [VAR_CLASSIC]  = { 3, 3, 3, false },
    [VAR_ULTIMATE] = { 9, 9, 3, false },
    [VAR_SQUARES]  = { 4, 4, 4, true },
    [VAR_GRAVITY]  = { 7, 6, 4, false },
    [VAR_FIVE]     = { 9, 9, 5, false },
};

static const char *const NAMES[VAR_COUNT] = {
    "CLASSIC", "ULTIMATE", "SQUARES", "GRAVITY", "FIVE"
};
static const char *const SHORT[VAR_COUNT] = {
    "3x3", "9 boards", "4x4", "7x6 drop", "9x9"
};
static const char *const RULES[VAR_COUNT] = {
    "Three in a row on a 3x3 board.",
    "Nine small boards. Your cell picks the board your rival must play next. "
    "Win three boards in a row.",
    "A 4x4 board. Four in a row wins, and so does any 2x2 square.",
    "Marks drop to the lowest free cell of a column. Four in a row wins.",
    "A 9x9 board. Five in a row wins.",
};

const char *variant_name(int v) { return v >= 0 && v < VAR_COUNT ? NAMES[v] : "?"; }
const char *variant_short(int v) { return v >= 0 && v < VAR_COUNT ? SHORT[v] : "?"; }
const char *variant_rule(int v) { return v >= 0 && v < VAR_COUNT ? RULES[v] : ""; }

/* ---------- windows ---------- */

#define MAX_WINDOWS 200
#define MAX_PER_CELL 24

typedef struct {
    uint8_t cells[MAX_WINDOWS][5];
    WindowSet set;
    uint16_t through[POS_MAX_CELLS][MAX_PER_CELL];
    int through_n[POS_MAX_CELLS];
} Tables;

static Tables tables[VAR_COUNT];
static void ult_tables(void);
static bool tables_ready;

static void add_window(Tables *t, const uint8_t *cells, int len)
{
    int i = t->set.count++;
    memcpy(t->cells[i], cells, (size_t)len);
    for (int j = 0; j < len; j++) {
        int c = cells[j];
        if (t->through_n[c] < MAX_PER_CELL)
            t->through[c][t->through_n[c]++] = (uint16_t)i;
    }
}

static void build_lines(Tables *t, int w, int h, int k)
{
    static const int dirs[4][2] = { { 1, 0 }, { 0, 1 }, { 1, 1 }, { 1, -1 } };
    for (int d = 0; d < 4; d++)
        for (int y = 0; y < h; y++)
            for (int x = 0; x < w; x++) {
                int ex = x + dirs[d][0] * (k - 1), ey = y + dirs[d][1] * (k - 1);
                if (ex < 0 || ex >= w || ey < 0 || ey >= h) continue;
                uint8_t cells[5];
                for (int i = 0; i < k; i++)
                    cells[i] = (uint8_t)((y + dirs[d][1] * i) * w + x + dirs[d][0] * i);
                add_window(t, cells, k);
            }
}

void rules_init(void)
{
    if (tables_ready) return;
    ult_tables();
    for (int v = 0; v < VAR_COUNT; v++) {
        Tables *t = &tables[v];
        memset(t, 0, sizeof *t);
        const Shape *s = &SHAPES[v];
        if (v == VAR_ULTIMATE) {
            /* Lines inside each small board, in global cells. */
            for (int b = 0; b < 9; b++) {
                Tables tmp;
                memset(&tmp, 0, sizeof tmp);
                build_lines(&tmp, 3, 3, 3);
                for (int i = 0; i < tmp.set.count; i++) {
                    uint8_t cells[5];
                    for (int j = 0; j < 3; j++)
                        cells[j] = (uint8_t)ult_cell(b, tmp.cells[i][j]);
                    add_window(t, cells, 3);
                }
            }
            t->set.len = 3;
        } else {
            build_lines(t, s->w, s->h, s->k);
            t->set.len = s->k;
            if (s->squares)
                for (int y = 0; y + 1 < s->h; y++)
                    for (int x = 0; x + 1 < s->w; x++) {
                        uint8_t cells[4] = {
                            (uint8_t)(y * s->w + x), (uint8_t)(y * s->w + x + 1),
                            (uint8_t)((y + 1) * s->w + x),
                            (uint8_t)((y + 1) * s->w + x + 1)
                        };
                        add_window(t, cells, 4);
                    }
        }
        t->set.cells = (const uint8_t (*)[5])t->cells;
    }
    tables_ready = true;
}

const WindowSet *variant_windows(int variant)
{
    rules_init();
    return &tables[variant].set;
}

int windows_through(int variant, int cell, const uint16_t **out)
{
    rules_init();
    *out = tables[variant].through[cell];
    return tables[variant].through_n[cell];
}

/* ---------- ultimate geometry ---------- */

static uint8_t BOARD_OF[81], LOCAL_OF[81], CELL_OF[9][9];

static void ult_tables(void)
{
    for (int c = 0; c < 81; c++) {
        int r = c / 9, col = c % 9;
        BOARD_OF[c] = (uint8_t)((r / 3) * 3 + col / 3);
        LOCAL_OF[c] = (uint8_t)((r % 3) * 3 + col % 3);
        CELL_OF[BOARD_OF[c]][LOCAL_OF[c]] = (uint8_t)c;
    }
}

int ult_board_of(int cell) { return BOARD_OF[cell]; }
int ult_local_of(int cell) { return LOCAL_OF[cell]; }
int ult_cell(int board, int local) { return CELL_OF[board][local]; }

static const uint8_t LINES3[8][3] = {
    { 0, 1, 2 }, { 3, 4, 5 }, { 6, 7, 8 }, { 0, 3, 6 },
    { 1, 4, 7 }, { 2, 5, 8 }, { 0, 4, 8 }, { 2, 4, 6 }
};

static int small_result(const Pos *p, int board)
{
    for (int i = 0; i < 8; i++) {
        int a = p->cell[ult_cell(board, LINES3[i][0])];
        if (a && a == p->cell[ult_cell(board, LINES3[i][1])] &&
            a == p->cell[ult_cell(board, LINES3[i][2])])
            return a;
    }
    for (int l = 0; l < 9; l++)
        if (!p->cell[ult_cell(board, l)]) return RES_NONE;
    return RES_DRAW;
}

static int meta_result(const Pos *p)
{
    for (int i = 0; i < 8; i++) {
        int a = p->sub[LINES3[i][0]];
        if ((a == RES_X || a == RES_O) && a == p->sub[LINES3[i][1]] &&
            a == p->sub[LINES3[i][2]])
            return a;
    }
    for (int b = 0; b < 9; b++)
        if (p->sub[b] == RES_NONE) return RES_NONE;
    return RES_DRAW;
}

bool pos_board_active(const Pos *p, int board)
{
    if (p->variant != VAR_ULTIMATE || p->result) return false;
    if (p->sub[board] != RES_NONE) return false;
    return p->forced < 0 || p->forced == board;
}

/* ---------- positions ---------- */

void pos_init(Pos *p, int variant)
{
    rules_init();
    if (variant < 0 || variant >= VAR_COUNT) variant = VAR_CLASSIC;
    memset(p, 0, sizeof *p);
    p->variant = variant;
    p->w = SHAPES[variant].w;
    p->h = SHAPES[variant].h;
    p->k = SHAPES[variant].k;
    p->to_move = P_X;
    p->forced = -1;
}

bool pos_legal(const Pos *p, int cell)
{
    if (p->result || cell < 0 || cell >= p->w * p->h || p->cell[cell]) return false;
    switch (p->variant) {
    case VAR_ULTIMATE:
        return pos_board_active(p, ult_board_of(cell));
    case VAR_GRAVITY:
        return cell / p->w == p->h - 1 || p->cell[cell + p->w] != P_NONE;
    default:
        return true;
    }
}

int pos_legal_moves(const Pos *p, uint8_t *out)
{
    int n = 0;
    if (p->result) return 0;
    if (p->variant == VAR_GRAVITY) {
        for (int c = 0; c < p->w; c++) {
            int cell = pos_drop_cell(p, c);
            if (cell >= 0) out[n++] = (uint8_t)cell;
        }
        return n;
    }
    if (p->variant == VAR_ULTIMATE) {
        for (int b = 0; b < 9; b++) {
            if (p->sub[b] != RES_NONE || (p->forced >= 0 && p->forced != b)) continue;
            for (int l = 0; l < 9; l++) {
                int c = ult_cell(b, l);
                if (!p->cell[c]) out[n++] = (uint8_t)c;
            }
        }
        return n;
    }
    for (int c = 0; c < p->w * p->h; c++)
        if (pos_legal(p, c)) out[n++] = (uint8_t)c;
    return n;
}

int pos_drop_cell(const Pos *p, int column)
{
    if (p->variant != VAR_GRAVITY || column < 0 || column >= p->w || p->result)
        return -1;
    for (int r = p->h - 1; r >= 0; r--)
        if (!p->cell[r * p->w + column]) return r * p->w + column;
    return -1;
}

static bool wins_through(const Pos *p, int cell, int who)
{
    const uint16_t *idx;
    int n = windows_through(p->variant, cell, &idx);
    const Tables *t = &tables[p->variant];
    for (int i = 0; i < n; i++) {
        const uint8_t *w = t->cells[idx[i]];
        int len = t->set.len;
        bool all = true;
        for (int j = 0; j < len && all; j++) all = p->cell[w[j]] == who;
        if (all) return true;
    }
    return false;
}

bool pos_play(Pos *p, int cell)
{
    if (!pos_legal(p, cell)) return false;
    int who = p->to_move;
    p->forced_hist[p->moves] = p->forced;
    p->cell[cell] = (uint8_t)who;
    p->hist[p->moves++] = (uint8_t)cell;
    p->to_move = who == P_X ? P_O : P_X;
    if (p->variant == VAR_ULTIMATE) {
        int b = ult_board_of(cell);
        p->sub[b] = (uint8_t)small_result(p, b);
        if (p->sub[b] != RES_NONE) p->result = meta_result(p);
        int next = ult_local_of(cell);
        p->forced = (int8_t)(p->sub[next] == RES_NONE ? next : -1);
    } else if (wins_through(p, cell, who)) {
        p->result = who;
    } else if (p->moves == p->w * p->h) {
        p->result = RES_DRAW;
    }
    return true;
}

void pos_unplay(Pos *p)
{
    if (p->moves <= 0) return;
    int cell = p->hist[--p->moves];
    p->to_move = p->cell[cell];
    p->cell[cell] = P_NONE;
    p->result = RES_NONE;
    p->forced = p->forced_hist[p->moves];
    if (p->variant == VAR_ULTIMATE) p->sub[ult_board_of(cell)] = RES_NONE;
}

int pos_last(const Pos *p)
{
    return p->moves > 0 ? p->hist[p->moves - 1] : -1;
}

bool pos_win_line(const Pos *p, WinLine *out)
{
    out->n = 0;
    if (p->result != RES_X && p->result != RES_O) return false;
    if (p->variant == VAR_ULTIMATE) {
        for (int i = 0; i < 8; i++)
            if (p->sub[LINES3[i][0]] == p->result && p->sub[LINES3[i][1]] == p->result &&
                p->sub[LINES3[i][2]] == p->result) {
                out->n = 3;
                memcpy(out->cells, LINES3[i], 3);
                return true;
            }
        return false;
    }
    const Tables *t = &tables[p->variant];
    /* Prefer a line through the last move: it is the one that just won. */
    int last = pos_last(p);
    for (int pass = 0; pass < 2; pass++)
        for (int i = 0; i < t->set.count; i++) {
            int len = t->set.len;
            bool all = true, has_last = false;
            for (int j = 0; j < len && all; j++) {
                all = p->cell[t->cells[i][j]] == p->result;
                if (t->cells[i][j] == last) has_last = true;
            }
            if (all && (pass == 1 || has_last)) {
                out->n = len;
                memcpy(out->cells, t->cells[i], (size_t)len);
                return true;
            }
        }
    return false;
}

bool pos_sub_line(const Pos *p, int board, WinLine *out)
{
    out->n = 0;
    if (p->variant != VAR_ULTIMATE || board < 0 || board > 8) return false;
    int who = p->sub[board];
    if (who != RES_X && who != RES_O) return false;
    for (int i = 0; i < 8; i++) {
        int c0 = ult_cell(board, LINES3[i][0]), c1 = ult_cell(board, LINES3[i][1]),
            c2 = ult_cell(board, LINES3[i][2]);
        if (p->cell[c0] == who && p->cell[c1] == who && p->cell[c2] == who) {
            out->n = 3;
            out->cells[0] = (uint8_t)c0;
            out->cells[1] = (uint8_t)c1;
            out->cells[2] = (uint8_t)c2;
            return true;
        }
    }
    return false;
}

uint32_t pos_digest(const Pos *p, uint32_t h)
{
    /* FNV-1a over the move list and the result. */
    if (!h) h = 2166136261u;
    h = (h ^ (uint32_t)p->variant) * 16777619u;
    for (int i = 0; i < p->moves; i++) h = (h ^ p->hist[i]) * 16777619u;
    h = (h ^ (uint32_t)p->result) * 16777619u;
    return h;
}

uint32_t gfx_rng(uint32_t *state)
{
    /* xorshift32; a zero state is nudged so it never sticks. */
    uint32_t x = *state ? *state : 0x9e3779b9u;
    x ^= x << 13;
    x ^= x >> 17;
    x ^= x << 5;
    *state = x;
    return x;
}

float gfx_rngf(uint32_t *state)
{
    return (float)(gfx_rng(state) >> 8) / 16777216.0f;
}

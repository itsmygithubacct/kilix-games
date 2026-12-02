/* The five computer opponents.
 *
 * CLASSIC reuses tictactoe-tui's engine: the exact solver and the trained
 * network (whose PERFECT level --neural-test proves never loses).
 * SQUARES, GRAVITY and FIVE use negamax with alpha-beta over a window
 * evaluation; ULTIMATE uses Monte Carlo tree search. Every search is
 * bounded by a node or iteration budget, never by the clock, so a given
 * (position, level, seed) always gives the same move.
 */
#include "gfx.h"
#include "../src/ttt.h"

#include <math.h>
#include <stdlib.h>
#include <string.h>

static const Opponent OPPONENTS[OPP_COUNT] = {
    { "SPROUT", "NOVICE", "Ooh, an empty square! I'll take it.", 0x9fe07au, 450 },
    { "WREN",   "EASY",   "I'll try my very best for you.",      0xe6b873u, 550 },
    { "FENNEL", "NORMAL", "Careful now. I can smell a trap.",    0xf28a4cu, 650 },
    { "BASALT", "HARD",   "Slow and steady holds every line.",   0x7fd0a8u, 800 },
    { "VESPER", "MASTER", "Every line ends where I choose.",     0xcdb8ffu, 950 },
};

/* Three lines per opponent for each moment of a round. */
static const char *const SAYS[OPP_COUNT][SAY_COUNT][3] = {
    [OPP_SPROUT] = {
        { "Hello! I brought snacks.", "Which square is the comfy one?", "I am ready. Probably." },
        { "Look, a whole board! For me?", "I did a thing!", "Ooh, that one glows now." },
        { "Wait, I won? Hooray!", "Beginner's luck counts!", "I am telling everyone." },
        { "Good game! You are so quick.", "I will grow into it.", "Can we go again?" },
        { "Everybody wins! Sort of.", "A tie is like sharing.", "Nobody fell over. Nice." },
    },
    [OPP_WREN] = {
        { "I'll try my very best.", "Shall we? I'm all a-flutter.", "Good luck to us both." },
        { "Oh! I took that one.", "A little board of my own.", "I hope that was allowed." },
        { "Oh my, I did it!", "Thank you for the game!", "I could hardly believe it." },
        { "Well played, truly.", "You saw that coming. I didn't.", "I'll watch closer next time." },
        { "Even. How tidy.", "Neither of us slipped.", "A lovely, careful game." },
    },
    [OPP_FENNEL] = {
        { "Careful now. I smell a trap.", "Let's see what you've got.", "Watch the corners." },
        { "That board is mine.", "Snatched it.", "Quick paws, quick claws." },
        { "Caught you out!", "Two ways to win. You saw one.", "The trap was the middle." },
        { "Hm. Sharper than you look.", "You out-foxed me.", "Fine. Rematch." },
        { "Stalemate. Cunning.", "Both traps sprung.", "Nobody blinked." },
    },
    [OPP_BASALT] = {
        { "Slow and steady.", "I have all evening.", "Take your time. I will." },
        { "Another stone settles.", "This board rests with me.", "Patience pays." },
        { "The line held.", "Steady wins.", "Every step counted." },
        { "You moved faster than stone.", "Well earned.", "A rare crack in the wall." },
        { "Neither of us gave way.", "A wall meets a wall.", "Balanced, as it should be." },
    },
    [OPP_VESPER] = {
        { "Every line ends where I choose.", "I have seen this board before.", "Begin." },
        { "As foreseen.", "That board was always mine.", "One more piece in place." },
        { "As it was written.", "You played well. Not well enough.", "The night is long." },
        { "Remarkable. I did not see it.", "A lantern well earned.", "You have my attention." },
        { "A perfect game, from both.", "Nothing was lost tonight.", "Even the stars agree." },
    },
};

const char *opponent_says(int id, int event, uint32_t pick)
{
    if (id < 0 || id >= OPP_COUNT || event < 0 || event >= SAY_COUNT) return NULL;
    return SAYS[id][event][pick % 3u];
}

const Opponent *opponent(int id)
{
    if (id < 0 || id >= OPP_COUNT) id = OPP_SPROUT;
    return &OPPONENTS[id];
}

/* ---------- shared helpers ---------- */

static int pick_random(const uint8_t *moves, int n, uint32_t *rng)
{
    return n > 0 ? moves[gfx_rng(rng) % (uint32_t)n] : -1;
}

/* A move that wins on the spot for the side to play, or -1. */
static int winning_move(const Pos *p)
{
    uint8_t moves[POS_MAX_CELLS];
    int n = pos_legal_moves(p, moves);
    Pos t = *p;
    for (int i = 0; i < n; i++) {
        pos_play(&t, moves[i]);
        bool won = t.result == p->to_move;
        pos_unplay(&t);
        if (won) return moves[i];
    }
    return -1;
}

/* A cell the opponent would win on if it were their move, or -1. Only
 * meaningful where any empty cell could be played (not ULTIMATE). */
static int blocking_move(const Pos *p)
{
    Pos t = *p;
    t.to_move = p->to_move == P_X ? P_O : P_X;
    t.forced = -1;
    int cell = winning_move(&t);
    return cell >= 0 && pos_legal(p, cell) ? cell : -1;
}

/* ---------- CLASSIC: the solver and the network ---------- */

static int classic_move(const Pos *p, int level, uint32_t *rng)
{
    Board b;
    board_init(&b, MARK_X);
    for (int c = 0; c < 9; c++) {
        if (p->cell[c] == P_X) b.x |= (uint16_t)(1u << c);
        if (p->cell[c] == P_O) b.o |= (uint16_t)(1u << c);
    }
    uint8_t moves[9];
    int n = pos_legal_moves(p, moves);
    switch (level) {
    case OPP_SPROUT: {
        int win = winning_move(p);
        if (win >= 0 && gfx_rngf(rng) < 0.5f) return win;
        int block = blocking_move(p);
        if (block >= 0 && gfx_rngf(rng) < 0.25f) return block;
        return pick_random(moves, n, rng);
    }
    case OPP_WREN: return choose_move(&b, PLAYER_NEURAL, LEVEL_EASY, rng);
    case OPP_FENNEL: return choose_move(&b, PLAYER_NEURAL, LEVEL_NORMAL, rng);
    case OPP_BASALT: {
        if (gfx_rngf(rng) < 0.12f) return choose_move(&b, PLAYER_NEURAL, LEVEL_NORMAL, rng);
        uint16_t own, opp;
        board_relative(&b, &own, &opp);
        uint16_t best = solve_optimal(own, opp);
        uint8_t opt[9];
        int k = 0;
        for (int c = 0; c < 9; c++)
            if (best >> c & 1u) opt[k++] = (uint8_t)c;
        return k ? pick_random(opt, k, rng) : pick_random(moves, n, rng);
    }
    default: return choose_move(&b, PLAYER_NEURAL, LEVEL_PERFECT, rng);
    }
}

/* ---------- SQUARES, GRAVITY, FIVE: alpha-beta ---------- */

#define WIN_SCORE 1000000
#define INF_SCORE 2000000

/* Value of a window holding n of one side's marks and none of the other's,
   by how many are still missing: one missing is a threat. */
static const int MISSING_WEIGHT[6] = { 0, 900, 90, 12, 3, 1 };

int ai_evaluate(const Pos *p)
{
    const WindowSet *ws = variant_windows(p->variant);
    int sx = 0, so = 0;
    for (int i = 0; i < ws->count; i++) {
        int x = 0, o = 0;
        for (int j = 0; j < ws->len; j++) {
            int v = p->cell[ws->cells[i][j]];
            x += v == P_X;
            o += v == P_O;
        }
        if (x && o) continue;
        if (x) sx += MISSING_WEIGHT[ws->len - x];
        if (o) so += MISSING_WEIGHT[ws->len - o];
    }
    /* A small tempo bonus for the side to move. */
    return p->to_move == P_X ? sx - so + 2 : so - sx + 2;
}

/* How promising a cell is for the side to move: what it builds plus what
 * it blocks, so wins and blocks sort first. */
static int cell_priority(const Pos *p, int cell)
{
    const uint16_t *idx;
    int n = windows_through(p->variant, cell, &idx);
    const WindowSet *ws = variant_windows(p->variant);
    int me = p->to_move, score = 0;
    for (int i = 0; i < n; i++) {
        const uint8_t *w = ws->cells[idx[i]];
        int mine = 0, theirs = 0;
        for (int j = 0; j < ws->len; j++) {
            int v = p->cell[w[j]];
            mine += v == me;
            theirs += v != P_NONE && v != me;
        }
        if (!theirs) score += mine + 1 == ws->len ? 100000 : MISSING_WEIGHT[ws->len - mine] * 3;
        if (!mine && theirs) score += theirs + 1 == ws->len ? 50000 : MISSING_WEIGHT[ws->len - theirs] * 2;
    }
    /* Prefer the middle when nothing else separates two cells. */
    int x = cell % p->w, y = cell / p->w;
    int dx = 2 * x - (p->w - 1), dy = 2 * y - (p->h - 1);
    score -= (abs(dx) + abs(dy));
    return score;
}

static int candidate_moves(const Pos *p, uint8_t *out)
{
    if (p->variant != VAR_FIVE) return pos_legal_moves(p, out);
    if (p->moves == 0) {
        out[0] = (uint8_t)(p->h / 2 * p->w + p->w / 2);
        return 1;
    }
    /* Only cells within two of a mark are worth considering. */
    int n = 0;
    for (int c = 0; c < p->w * p->h; c++) {
        if (p->cell[c]) continue;
        int x = c % p->w, y = c / p->w;
        bool near = false;
        for (int dy = -2; dy <= 2 && !near; dy++)
            for (int dx = -2; dx <= 2 && !near; dx++) {
                int nx = x + dx, ny = y + dy;
                if (nx >= 0 && nx < p->w && ny >= 0 && ny < p->h &&
                    p->cell[ny * p->w + nx])
                    near = true;
            }
        if (near) out[n++] = (uint8_t)c;
    }
    return n;
}

static int ordered_moves(const Pos *p, uint8_t *out, int beam, int first)
{
    uint8_t moves[POS_MAX_CELLS];
    int pri[POS_MAX_CELLS];
    int n = candidate_moves(p, moves);
    for (int i = 0; i < n; i++)
        pri[i] = moves[i] == first ? INT32_MAX : cell_priority(p, moves[i]);
    /* insertion sort, highest first; ties keep cell order (deterministic) */
    for (int i = 1; i < n; i++) {
        uint8_t m = moves[i];
        int s = pri[i], j = i - 1;
        while (j >= 0 && pri[j] < s) {
            moves[j + 1] = moves[j];
            pri[j + 1] = pri[j];
            j--;
        }
        moves[j + 1] = m;
        pri[j + 1] = s;
    }
    if (beam > 0 && n > beam) n = beam;
    memcpy(out, moves, (size_t)n);
    return n;
}

typedef struct {
    Pos p;
    long nodes, budget;
    int beam;
    volatile int *cancel;
    bool abort;
} Search;

static int negamax(Search *s, int depth, int alpha, int beta, int ply)
{
    Pos *p = &s->p;
    if (p->result) return p->result == RES_DRAW ? 0 : -(WIN_SCORE - ply);
    if (depth == 0) return ai_evaluate(p);
    if (++s->nodes > s->budget || (s->cancel && *s->cancel)) {
        s->abort = true;
        return 0;
    }
    uint8_t moves[POS_MAX_CELLS];
    int n = ordered_moves(p, moves, s->beam, -1);
    int best = -INF_SCORE;
    for (int i = 0; i < n; i++) {
        pos_play(p, moves[i]);
        int v = -negamax(s, depth - 1, -beta, -alpha, ply + 1);
        pos_unplay(p);
        if (s->abort) return 0;
        if (v > best) best = v;
        if (v > alpha) alpha = v;
        if (alpha >= beta) break;
    }
    return best;
}

typedef struct {
    int depth;      /* deepest iteration */
    long budget;    /* nodes */
    int beam;       /* moves searched per node, 0 = all */
    float slip;     /* chance of a lesser move */
} Strength;

static Strength strength(int variant, int level)
{
    static const Strength squares[OPP_COUNT] = {
        { 0, 0, 0, 1.0f }, { 1, 2000, 0, 0.45f }, { 2, 20000, 0, 0.2f },
        { 4, 120000, 0, 0.05f }, { 9, 250000, 0, 0.0f } };
    static const Strength gravity[OPP_COUNT] = {
        { 0, 0, 0, 1.0f }, { 1, 2000, 0, 0.45f }, { 3, 20000, 0, 0.2f },
        { 6, 150000, 0, 0.05f }, { 10, 350000, 0, 0.0f } };
    static const Strength five[OPP_COUNT] = {
        { 0, 0, 0, 1.0f }, { 1, 4000, 0, 0.45f }, { 2, 30000, 12, 0.18f },
        { 4, 150000, 8, 0.04f }, { 6, 500000, 10, 0.0f } };
    if (level < 0) level = 0;
    if (level >= OPP_COUNT) level = OPP_COUNT - 1;
    switch (variant) {
    case VAR_GRAVITY: return gravity[level];
    case VAR_FIVE: return five[level];
    default: return squares[level];
    }
}

/* True when the opponent can win immediately after `cell`. */
static bool gives_win(const Pos *p, int cell)
{
    Pos t = *p;
    pos_play(&t, cell);
    if (t.result) return false;
    return winning_move(&t) >= 0;
}

static int grid_move(const Pos *p, int level, uint32_t *rng, volatile int *cancel)
{
    Strength st = strength(p->variant, level);
    uint8_t moves[POS_MAX_CELLS];
    int n = candidate_moves(p, moves);
    if (n == 0) return -1;
    int win = winning_move(p);
    if (st.depth == 0) {   /* SPROUT: mostly random, sometimes sees a win */
        if (win >= 0 && gfx_rngf(rng) < 0.5f) return win;
        int block = blocking_move(p);
        if (block >= 0 && gfx_rngf(rng) < 0.3f) return block;
        return pick_random(moves, n, rng);
    }
    if (win >= 0) return win;
    if (gfx_rngf(rng) < st.slip) {
        /* A plausible lesser move: one of the better-looking cells that
           does not hand over an immediate win. */
        uint8_t top[POS_MAX_CELLS];
        int k = ordered_moves(p, top, 6, -1);
        int block = blocking_move(p);
        if (block >= 0 && level >= OPP_FENNEL) return block;
        for (int tries = 0; tries < 6; tries++) {
            int c = top[gfx_rng(rng) % (uint32_t)k];
            if (!gives_win(p, c)) return c;
        }
    }
    Search s;
    memset(&s, 0, sizeof s);
    s.p = *p;
    s.budget = st.budget;
    s.beam = st.beam;
    s.cancel = cancel;
    int best = -1;
    for (int depth = 1; depth <= st.depth; depth++) {
        uint8_t root[POS_MAX_CELLS];
        int rn = ordered_moves(&s.p, root, depth > 1 ? st.beam : 0, best);
        int alpha = -INF_SCORE, iter_best = -1;
        for (int i = 0; i < rn; i++) {
            pos_play(&s.p, root[i]);
            int v = -negamax(&s, depth - 1, -INF_SCORE, -alpha, 1);
            pos_unplay(&s.p);
            if (s.abort) break;
            if (v > alpha || iter_best < 0) {
                alpha = v;
                iter_best = root[i];
            }
        }
        if (s.abort) {
            if (best < 0) best = iter_best;
            break;
        }
        best = iter_best;
        if (alpha >= WIN_SCORE - 100 || alpha <= -(WIN_SCORE - 100)) break;
    }
    if (best < 0) {
        uint8_t top[POS_MAX_CELLS];
        best = ordered_moves(p, top, 1, -1) ? top[0] : moves[0];
    }
    return best;
}

/* ---------- ULTIMATE: Monte Carlo tree search ---------- */

typedef struct {
    int parent, child;     /* child: first of nchild consecutive nodes */
    uint32_t visits;
    float wins;            /* for the player who made `move` */
    uint8_t nchild, move, who;
    bool expanded;
} Node;

/* Lines of a 3x3 board through each local cell (as pairs of the others). */
static const uint8_t PAIRS[9][4][2] = {
    { { 1, 2 }, { 3, 6 }, { 4, 8 }, { 0, 0 } },
    { { 0, 2 }, { 4, 7 }, { 0, 0 }, { 0, 0 } },
    { { 0, 1 }, { 5, 8 }, { 4, 6 }, { 0, 0 } },
    { { 4, 5 }, { 0, 6 }, { 0, 0 }, { 0, 0 } },
    { { 3, 5 }, { 1, 7 }, { 0, 8 }, { 2, 6 } },
    { { 3, 4 }, { 2, 8 }, { 0, 0 }, { 0, 0 } },
    { { 7, 8 }, { 0, 3 }, { 2, 4 }, { 0, 0 } },
    { { 6, 8 }, { 1, 4 }, { 0, 0 }, { 0, 0 } },
    { { 6, 7 }, { 2, 5 }, { 0, 4 }, { 0, 0 } },
};
static const uint8_t PAIR_COUNT[9] = { 3, 2, 3, 2, 4, 2, 3, 2, 3 };

/* Would `who` playing `cell` win its small board? */
static bool takes_board(const Pos *t, int cell, int who)
{
    int b = ult_board_of(cell), l = ult_local_of(cell);
    for (int i = 0; i < PAIR_COUNT[l]; i++)
        if (t->cell[ult_cell(b, PAIRS[l][i][0])] == who &&
            t->cell[ult_cell(b, PAIRS[l][i][1])] == who)
            return true;
    return false;
}

static int rollout(Pos *t, uint32_t *rng)
{
    uint8_t moves[POS_MAX_CELLS];
    while (!t->result) {
        int n = pos_legal_moves(t, moves);
        /* Light policy: usually take a small board when one can be taken. */
        int pick = -1;
        if (gfx_rng(rng) & 3u)
            for (int i = 0; i < n && pick < 0; i++)
                if (takes_board(t, moves[i], t->to_move)) pick = moves[i];
        pos_play(t, pick >= 0 ? pick : moves[gfx_rng(rng) % (uint32_t)n]);
    }
    return t->result;
}

static int mcts_move(const Pos *p, int iterations, uint32_t *rng, volatile int *cancel)
{
    long cap = (long)iterations * 30 + 128;
    if (cap > 600000) cap = 600000;
    Node *nodes = malloc((size_t)cap * sizeof *nodes);
    uint8_t moves[POS_MAX_CELLS];
    int n = pos_legal_moves(p, moves);
    if (!nodes) return pick_random(moves, n, rng);
    long used = 1;
    nodes[0] = (Node){ -1, 0, 0, 0.0f, 0, 0, 0, false };
    for (int it = 0; it < iterations; it++) {
        if (cancel && *cancel) break;
        Pos t = *p;
        int cur = 0;
        /* selection */
        while (nodes[cur].expanded && nodes[cur].nchild > 0 && !t.result) {
            int best = -1;
            float best_v = -1.0f;
            float logn = logf((float)nodes[cur].visits + 1.0f);
            for (int i = 0; i < nodes[cur].nchild; i++) {
                const Node *ch = &nodes[nodes[cur].child + i];
                float v = ch->visits == 0
                    ? 1e9f + (float)(gfx_rng(rng) & 1023u)
                    : ch->wins / (float)ch->visits +
                      1.3f * sqrtf(logn / (float)ch->visits);
                if (v > best_v) {
                    best_v = v;
                    best = nodes[cur].child + i;
                }
            }
            cur = best;
            pos_play(&t, nodes[cur].move);
            if (nodes[cur].visits == 0) break;
        }
        /* expansion */
        if (!t.result && !nodes[cur].expanded && (cur == 0 || nodes[cur].visits > 0)) {
            uint8_t ms[POS_MAX_CELLS];
            int k = pos_legal_moves(&t, ms);
            if (used + k <= cap) {
                nodes[cur].expanded = true;
                nodes[cur].child = (int)used;
                nodes[cur].nchild = (uint8_t)k;
                for (int i = 0; i < k; i++)
                    nodes[used + i] = (Node){ cur, 0, 0, 0.0f, 0, ms[i],
                                              (uint8_t)t.to_move, false };
                used += k;
                cur = nodes[cur].child + (int)(gfx_rng(rng) % (uint32_t)k);
                pos_play(&t, nodes[cur].move);
            }
        }
        int result = t.result ? t.result : rollout(&t, rng);
        /* backpropagation */
        for (int i = cur; i >= 0; i = nodes[i].parent) {
            nodes[i].visits++;
            if (result == RES_DRAW) nodes[i].wins += 0.5f;
            else if (result == nodes[i].who) nodes[i].wins += 1.0f;
        }
    }
    int best = -1;
    uint32_t most = 0;
    for (int i = 0; i < nodes[0].nchild; i++) {
        const Node *ch = &nodes[nodes[0].child + i];
        if (best < 0 || ch->visits > most) {
            most = ch->visits;
            best = ch->move;
        }
    }
    free(nodes);
    return best >= 0 ? best : pick_random(moves, n, rng);
}

static int ultimate_move(const Pos *p, int level, uint32_t *rng, volatile int *cancel)
{
    static const int ITERATIONS[OPP_COUNT] = { 0, 120, 600, 2500, 7000 };
    uint8_t moves[POS_MAX_CELLS];
    int n = pos_legal_moves(p, moves);
    int win = winning_move(p);
    if (level <= OPP_SPROUT) {
        if (win >= 0 && gfx_rngf(rng) < 0.5f) return win;
        return pick_random(moves, n, rng);
    }
    if (win >= 0) return win;
    if (n == 1) return moves[0];
    return mcts_move(p, ITERATIONS[level < OPP_COUNT ? level : OPP_COUNT - 1], rng, cancel);
}

/* ---------- entry ---------- */

int ai_choose(const Pos *p, int level, uint32_t seed, volatile int *cancel)
{
    if (p->result) return -1;
    uint32_t rng = seed ^ 0x6a09e667u;
    if (!rng) rng = 1;
    for (int i = 0; i < 3; i++) (void)gfx_rng(&rng);
    switch (p->variant) {
    case VAR_CLASSIC: return classic_move(p, level, &rng);
    case VAR_ULTIMATE: return ultimate_move(p, level, &rng, cancel);
    default: return grid_move(p, level, &rng, cancel);
    }
}

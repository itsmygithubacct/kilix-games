/*
 * Chess Bash's built-in engine.
 *
 * Independent of the game state: it parses a FEN plus a UCI move list, keeps
 * its own 0x88 board, and searches with iterative deepening, alpha-beta (PVS),
 * a transposition table, null-move pruning, late-move reductions, quiescence
 * and a tapered evaluation.  Searches run on a worker thread with a deadline,
 * so the interface never waits for a move.  The six levels range from a
 * deliberately careless recruit to a full-strength search.
 */
#include "chess_bash.h"

#include <pthread.h>
#include <stdatomic.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>

enum { E = 0, P = 1, N = 2, B = 3, R = 4, Q = 5, K = 6 };
#define WHITE 0
#define BLACK 1
#define PC(c, t) ((uint8_t)((t) | ((c) << 3)))
#define PTYPE(p) ((p) & 7)
#define PCOLOR(p) ((p) >> 3)
#define OFF(s) ((s) & 0x88)
#define SQ(f, r) ((r) * 16 + (f))
#define FILE_OF(s) ((s) & 7)
#define RANK_OF(s) ((s) >> 4)

enum { MF_CAPTURE = 1, MF_EP = 2, MF_CASTLE = 4, MF_DOUBLE = 8 };
#define MV(from, to, promo, flags) \
    ((uint32_t)(from) | ((uint32_t)(to) << 7) | ((uint32_t)(promo) << 14) | \
     ((uint32_t)(flags) << 17))
#define MV_FROM(m) ((int)((m) & 127))
#define MV_TO(m) ((int)(((m) >> 7) & 127))
#define MV_PROMO(m) ((int)(((m) >> 14) & 7))
#define MV_FLAGS(m) ((int)(((m) >> 17) & 15))

enum { INF = 32000, MATE = 30000, MATE_BOUND = 29000, MAX_PLY = 96 };
#define HIST_MAX (MAX_PLIES + MAX_PLY + 8)

typedef struct {
    uint8_t sq[128];
    int side;
    int castle;          /* 1 WK, 2 WQ, 4 BK, 8 BQ */
    int ep;              /* 0x88 square or -1 */
    int halfmove;
    int king[2];
    uint64_t hash;
} Pos;

typedef struct {
    uint32_t move;
    uint8_t captured;
    int castle, ep, halfmove;
    uint64_t hash;
} Undo;

/* ---------- Zobrist ---------- */

static uint64_t z_piece[16][128];
static uint64_t z_side, z_castle[16], z_ep[8];
static pthread_once_t z_once = PTHREAD_ONCE_INIT;

static uint64_t splitmix(uint64_t *s)
{
    uint64_t z = (*s += 0x9e3779b97f4a7c15ull);
    z = (z ^ (z >> 30)) * 0xbf58476d1ce4e5b9ull;
    z = (z ^ (z >> 27)) * 0x94d049bb133111ebull;
    return z ^ (z >> 31);
}

static void z_init(void)
{
    uint64_t s = 0xc4e55ba5u;
    for (int p = 0; p < 16; p++)
        for (int q = 0; q < 128; q++) z_piece[p][q] = splitmix(&s);
    z_side = splitmix(&s);
    for (int i = 0; i < 16; i++) z_castle[i] = splitmix(&s);
    for (int i = 0; i < 8; i++) z_ep[i] = splitmix(&s);
}

static uint64_t pos_hash(const Pos *p)
{
    uint64_t h = 0;
    for (int s = 0; s < 128; s++)
        if (!OFF(s) && p->sq[s]) h ^= z_piece[p->sq[s]][s];
    if (p->side) h ^= z_side;
    h ^= z_castle[p->castle];
    if (p->ep >= 0) h ^= z_ep[FILE_OF(p->ep)];
    return h;
}

/* ---------- FEN / UCI ---------- */

static int piece_from_char(char c)
{
    const char *w = " PNBRQK", *b = " pnbrqk";
    for (int t = 1; t <= 6; t++) {
        if (c == w[t]) return PC(WHITE, t);
        if (c == b[t]) return PC(BLACK, t);
    }
    return -1;
}

static bool pos_from_fen(Pos *p, const char *fen)
{
    memset(p, 0, sizeof *p);
    p->ep = -1;
    p->king[0] = p->king[1] = -1;
    int f = 0, r = 7;
    const char *c = fen;
    for (; *c && *c != ' '; c++) {
        if (*c == '/') { r--; f = 0; if (r < 0) return false; continue; }
        if (*c >= '1' && *c <= '8') { f += *c - '0'; if (f > 8) return false; continue; }
        int pc = piece_from_char(*c);
        if (pc < 0 || f > 7) return false;
        p->sq[SQ(f, r)] = (uint8_t)pc;
        if (PTYPE(pc) == K) p->king[PCOLOR(pc)] = SQ(f, r);
        f++;
    }
    if (p->king[0] < 0 || p->king[1] < 0 || *c != ' ') return false;
    c++;
    p->side = *c == 'b' ? BLACK : WHITE;
    while (*c && *c != ' ') c++;
    while (*c == ' ') c++;
    for (; *c && *c != ' '; c++) {
        if (*c == 'K') p->castle |= 1;
        else if (*c == 'Q') p->castle |= 2;
        else if (*c == 'k') p->castle |= 4;
        else if (*c == 'q') p->castle |= 8;
    }
    while (*c == ' ') c++;
    if (*c >= 'a' && *c <= 'h' && c[1] >= '1' && c[1] <= '8') {
        p->ep = SQ(c[0] - 'a', c[1] - '1');
        c += 2;
    } else if (*c == '-') {
        c++;
    }
    while (*c == ' ') c++;
    p->halfmove = atoi(c);
    if (p->halfmove < 0) p->halfmove = 0;
    p->hash = pos_hash(p);
    return true;
}

static void move_to_uci(uint32_t m, char out[8])
{
    int from = MV_FROM(m), to = MV_TO(m);
    out[0] = (char)('a' + FILE_OF(from));
    out[1] = (char)('1' + RANK_OF(from));
    out[2] = (char)('a' + FILE_OF(to));
    out[3] = (char)('1' + RANK_OF(to));
    int pr = MV_PROMO(m);
    if (pr) {
        out[4] = " pnbrqk"[pr];
        out[5] = '\0';
    } else {
        out[4] = '\0';
    }
}

/* ---------- attacks and move generation ---------- */

static const int knight_d[8] = { 14, 18, 31, 33, -14, -18, -31, -33 };
static const int king_d[8] = { 1, 15, 16, 17, -1, -15, -16, -17 };
static const int diag_d[4] = { 15, 17, -15, -17 };
static const int orth_d[4] = { 1, 16, -1, -16 };

static bool attacked(const Pos *p, int s, int by)
{
    if (by == WHITE) {
        if (!OFF(s - 15) && p->sq[s - 15] == PC(WHITE, P)) return true;
        if (!OFF(s - 17) && p->sq[s - 17] == PC(WHITE, P)) return true;
    } else {
        if (!OFF(s + 15) && p->sq[s + 15] == PC(BLACK, P)) return true;
        if (!OFF(s + 17) && p->sq[s + 17] == PC(BLACK, P)) return true;
    }
    uint8_t kn = PC(by, N), kg = PC(by, K);
    for (int i = 0; i < 8; i++) {
        int t = s + knight_d[i];
        if (!OFF(t) && p->sq[t] == kn) return true;
        t = s + king_d[i];
        if (!OFF(t) && p->sq[t] == kg) return true;
    }
    uint8_t bi = PC(by, B), qu = PC(by, Q), ro = PC(by, R);
    for (int i = 0; i < 4; i++) {
        for (int t = s + diag_d[i]; !OFF(t); t += diag_d[i]) {
            uint8_t q = p->sq[t];
            if (q) { if (q == bi || q == qu) return true; break; }
        }
        for (int t = s + orth_d[i]; !OFF(t); t += orth_d[i]) {
            uint8_t q = p->sq[t];
            if (q) { if (q == ro || q == qu) return true; break; }
        }
    }
    return false;
}

static bool in_check(const Pos *p, int side)
{
    return attacked(p, p->king[side], side ^ 1);
}

static int add_pawn_moves(uint32_t *mv, int n, int from, int to, int flags, int side)
{
    int r = RANK_OF(to);
    if ((side == WHITE && r == 7) || (side == BLACK && r == 0)) {
        mv[n++] = MV(from, to, Q, flags);
        mv[n++] = MV(from, to, N, flags);
        mv[n++] = MV(from, to, R, flags);
        mv[n++] = MV(from, to, B, flags);
    } else {
        mv[n++] = MV(from, to, 0, flags);
    }
    return n;
}

/* Pseudo-legal moves; captures (and promotions) only when noisy_only. */
static int gen_moves(const Pos *p, uint32_t *mv, bool noisy_only)
{
    int n = 0, us = p->side, them = us ^ 1;
    for (int s = 0; s < 128; s++) {
        if (OFF(s)) { s += 7; continue; }
        uint8_t pc = p->sq[s];
        if (!pc || PCOLOR(pc) != us) continue;
        int t = PTYPE(pc);
        if (t == P) {
            int dir = us == WHITE ? 16 : -16;
            int start = us == WHITE ? 1 : 6;
            int last = us == WHITE ? 6 : 1;
            int to = s + dir;
            if (!OFF(to) && !p->sq[to]) {
                if (!noisy_only || RANK_OF(s) == last)
                    n = add_pawn_moves(mv, n, s, to, 0, us);
                if (!noisy_only && RANK_OF(s) == start && !p->sq[to + dir])
                    mv[n++] = MV(s, to + dir, 0, MF_DOUBLE);
            }
            for (int k = -1; k <= 1; k += 2) {
                int c = s + dir + k;
                if (OFF(c)) continue;
                if (p->sq[c] && PCOLOR(p->sq[c]) == them)
                    n = add_pawn_moves(mv, n, s, c, MF_CAPTURE, us);
                else if (c == p->ep)
                    mv[n++] = MV(s, c, 0, MF_CAPTURE | MF_EP);
            }
        } else if (t == N || t == K) {
            const int *d = t == N ? knight_d : king_d;
            for (int i = 0; i < 8; i++) {
                int to = s + d[i];
                if (OFF(to)) continue;
                uint8_t q = p->sq[to];
                if (!q) { if (!noisy_only) mv[n++] = MV(s, to, 0, 0); }
                else if (PCOLOR(q) == them) mv[n++] = MV(s, to, 0, MF_CAPTURE);
            }
            if (t == K && !noisy_only) {
                if (us == WHITE && s == SQ(4, 0)) {
                    if ((p->castle & 1) && !p->sq[5] && !p->sq[6] &&
                        p->sq[7] == PC(WHITE, R) &&
                        !attacked(p, 4, BLACK) && !attacked(p, 5, BLACK) &&
                        !attacked(p, 6, BLACK))
                        mv[n++] = MV(4, 6, 0, MF_CASTLE);
                    if ((p->castle & 2) && !p->sq[3] && !p->sq[2] && !p->sq[1] &&
                        p->sq[0] == PC(WHITE, R) &&
                        !attacked(p, 4, BLACK) && !attacked(p, 3, BLACK) &&
                        !attacked(p, 2, BLACK))
                        mv[n++] = MV(4, 2, 0, MF_CASTLE);
                } else if (us == BLACK && s == SQ(4, 7)) {
                    if ((p->castle & 4) && !p->sq[0x75] && !p->sq[0x76] &&
                        p->sq[0x77] == PC(BLACK, R) &&
                        !attacked(p, 0x74, WHITE) && !attacked(p, 0x75, WHITE) &&
                        !attacked(p, 0x76, WHITE))
                        mv[n++] = MV(0x74, 0x76, 0, MF_CASTLE);
                    if ((p->castle & 8) && !p->sq[0x73] && !p->sq[0x72] &&
                        !p->sq[0x71] && p->sq[0x70] == PC(BLACK, R) &&
                        !attacked(p, 0x74, WHITE) && !attacked(p, 0x73, WHITE) &&
                        !attacked(p, 0x72, WHITE))
                        mv[n++] = MV(0x74, 0x72, 0, MF_CASTLE);
                }
            }
        } else {
            int first = t == R ? 4 : 0, last = t == B ? 4 : 8;
            for (int i = first; i < last; i++) {
                int d = i < 4 ? diag_d[i] : orth_d[i - 4];
                for (int to = s + d; !OFF(to); to += d) {
                    uint8_t q = p->sq[to];
                    if (!q) {
                        if (!noisy_only) mv[n++] = MV(s, to, 0, 0);
                        continue;
                    }
                    if (PCOLOR(q) == them) mv[n++] = MV(s, to, 0, MF_CAPTURE);
                    break;
                }
            }
        }
    }
    return n;
}

static int castle_mask(int s)
{
    switch (s) {
    case 0x00: return ~2;
    case 0x07: return ~1;
    case 0x04: return ~3;
    case 0x70: return ~8;
    case 0x77: return ~4;
    case 0x74: return ~12;
    default: return ~0;
    }
}

static void put(Pos *p, int s, uint8_t pc)
{
    if (p->sq[s]) p->hash ^= z_piece[p->sq[s]][s];
    p->sq[s] = pc;
    if (pc) p->hash ^= z_piece[pc][s];
}

/* Returns false (with the move undone) when it leaves the mover in check. */
static bool make_move(Pos *p, uint32_t m, Undo *u)
{
    int from = MV_FROM(m), to = MV_TO(m), flags = MV_FLAGS(m), us = p->side;
    u->move = m;
    u->castle = p->castle;
    u->ep = p->ep;
    u->halfmove = p->halfmove;
    u->hash = p->hash;
    uint8_t pc = p->sq[from];
    int cap_sq = (flags & MF_EP) ? to + (us == WHITE ? -16 : 16) : to;
    u->captured = p->sq[cap_sq];

    if (p->ep >= 0) p->hash ^= z_ep[FILE_OF(p->ep)];
    p->ep = -1;
    if (u->captured) put(p, cap_sq, 0);
    put(p, from, 0);
    int promo = MV_PROMO(m);
    put(p, to, promo ? PC(us, promo) : pc);
    if (flags & MF_CASTLE) {
        int rf = to > from ? to + 1 : to - 2;
        int rt = to > from ? to - 1 : to + 1;
        uint8_t rook = p->sq[rf];
        put(p, rf, 0);
        put(p, rt, rook);
    }
    if (PTYPE(pc) == K) p->king[us] = to;
    p->hash ^= z_castle[p->castle];
    p->castle &= castle_mask(from) & castle_mask(to);
    p->hash ^= z_castle[p->castle];
    if (flags & MF_DOUBLE) {
        p->ep = (from + to) / 2;
        p->hash ^= z_ep[FILE_OF(p->ep)];
    }
    p->halfmove = (PTYPE(pc) == P || u->captured) ? 0 : p->halfmove + 1;
    p->side ^= 1;
    p->hash ^= z_side;
    if (attacked(p, p->king[us], us ^ 1)) {
        /* undo inline: callers only unmake legal moves */
        p->side ^= 1;
        int un_to = MV_TO(m);
        if (flags & MF_CASTLE) {
            int rf = un_to > from ? un_to + 1 : un_to - 2;
            int rt = un_to > from ? un_to - 1 : un_to + 1;
            p->sq[rf] = p->sq[rt];
            p->sq[rt] = 0;
        }
        p->sq[from] = pc;
        p->sq[un_to] = 0;
        p->sq[cap_sq] = u->captured;
        if (PTYPE(pc) == K) p->king[us] = from;
        p->castle = u->castle;
        p->ep = u->ep;
        p->halfmove = u->halfmove;
        p->hash = u->hash;
        return false;
    }
    return true;
}

static void unmake_move(Pos *p, const Undo *u)
{
    uint32_t m = u->move;
    int from = MV_FROM(m), to = MV_TO(m), flags = MV_FLAGS(m);
    p->side ^= 1;
    int us = p->side;
    uint8_t pc = p->sq[to];
    if (MV_PROMO(m)) pc = PC(us, P);
    if (flags & MF_CASTLE) {
        int rf = to > from ? to + 1 : to - 2;
        int rt = to > from ? to - 1 : to + 1;
        p->sq[rf] = p->sq[rt];
        p->sq[rt] = 0;
    }
    p->sq[from] = pc;
    p->sq[to] = 0;
    int cap_sq = (flags & MF_EP) ? to + (us == WHITE ? -16 : 16) : to;
    p->sq[cap_sq] = u->captured;
    if (PTYPE(pc) == K) p->king[us] = from;
    p->castle = u->castle;
    p->ep = u->ep;
    p->halfmove = u->halfmove;
    p->hash = u->hash;
}

static bool apply_uci(Pos *p, const char *uci, Undo *u)
{
    if (strlen(uci) < 4) return false;
    int from = SQ(uci[0] - 'a', uci[1] - '1');
    int to = SQ(uci[2] - 'a', uci[3] - '1');
    int promo = 0;
    if (uci[4]) {
        int pc = piece_from_char(uci[4]);
        promo = pc < 0 ? Q : PTYPE(pc);
    }
    uint32_t mv[256];
    int n = gen_moves(p, mv, false);
    for (int i = 0; i < n; i++) {
        if (MV_FROM(mv[i]) != from || MV_TO(mv[i]) != to) continue;
        if (MV_PROMO(mv[i]) != promo) continue;
        return make_move(p, mv[i], u);
    }
    return false;
}

/* ---------- evaluation ---------- */

static const int val_mg[7] = { 0, 100, 320, 335, 495, 960, 0 };
static const int val_eg[7] = { 0, 125, 300, 320, 540, 990, 0 };
static const int phase_w[7] = { 0, 0, 1, 1, 2, 4, 0 };
static const int passed_eg[8] = { 0, 12, 18, 32, 55, 90, 140, 0 };

/* distance-from-centre score, 0 (corner) .. 6 (centre) */
static int centrality(int f, int r)
{
    int df = 2 * f - 7, dr = 2 * r - 7;
    if (df < 0) df = -df;
    if (dr < 0) dr = -dr;
    return 7 - (df + dr) / 2;
}

static int mobility(const Pos *p, int s, int t, int us)
{
    int n = 0;
    if (t == N) {
        for (int i = 0; i < 8; i++) {
            int to = s + knight_d[i];
            if (!OFF(to) && (!p->sq[to] || PCOLOR(p->sq[to]) != us)) n++;
        }
        return n;
    }
    int first = t == R ? 4 : 0, last = t == B ? 4 : 8;
    for (int i = first; i < last; i++) {
        int d = i < 4 ? diag_d[i] : orth_d[i - 4];
        for (int to = s + d; !OFF(to); to += d) {
            if (!p->sq[to]) { n++; continue; }
            if (PCOLOR(p->sq[to]) != us) n++;
            break;
        }
    }
    return n;
}

/* Static evaluation from the side to move's point of view. */
static int evaluate(const Pos *p)
{
    int mg[2] = { 0, 0 }, eg[2] = { 0, 0 }, phase = 0;
    int pawns[2][8] = { { 0 } };
    int pawn_lo[2][8], pawn_hi[2][8];   /* least / most advanced rank */
    int bishops[2] = { 0, 0 };
    for (int c = 0; c < 2; c++)
        for (int f = 0; f < 8; f++) { pawn_lo[c][f] = 9; pawn_hi[c][f] = -1; }

    for (int s = 0; s < 128; s++) {
        if (OFF(s)) { s += 7; continue; }
        uint8_t pc = p->sq[s];
        if (PTYPE(pc) != P) continue;
        int c = PCOLOR(pc), f = FILE_OF(s);
        int rr = c == WHITE ? RANK_OF(s) : 7 - RANK_OF(s);
        pawns[c][f]++;
        if (rr < pawn_lo[c][f]) pawn_lo[c][f] = rr;
        if (rr > pawn_hi[c][f]) pawn_hi[c][f] = rr;
    }

    for (int s = 0; s < 128; s++) {
        if (OFF(s)) { s += 7; continue; }
        uint8_t pc = p->sq[s];
        if (!pc) continue;
        int c = PCOLOR(pc), t = PTYPE(pc);
        int f = FILE_OF(s), r = RANK_OF(s);
        int rr = c == WHITE ? r : 7 - r;    /* rank from own side */
        int cen = centrality(f, r);
        mg[c] += val_mg[t];
        eg[c] += val_eg[t];
        phase += phase_w[t];
        switch (t) {
        case P: {
            int centre = (f == 3 || f == 4) ? 10 : (f == 2 || f == 5) ? 4 : 0;
            mg[c] += rr * 4 + (rr >= 3 ? centre : centre / 2);
            eg[c] += rr * 8;
            /* passed: no enemy pawn ahead on this or adjacent files */
            bool passed = true;
            for (int df = -1; df <= 1 && passed; df++) {
                int ff = f + df;
                if (ff < 0 || ff > 7 || !pawns[c ^ 1][ff]) continue;
                /* enemy pawn ranks expressed from our side */
                if (7 - pawn_lo[c ^ 1][ff] > rr) passed = false;
            }
            if (passed) {
                mg[c] += passed_eg[rr] / 2;
                eg[c] += passed_eg[rr];
            }
            bool isolated = (f == 0 || !pawns[c][f - 1]) && (f == 7 || !pawns[c][f + 1]);
            if (isolated) { mg[c] -= 10; eg[c] -= 12; }
            break;
        }
        case N: {
            int mob = mobility(p, s, t, c);
            mg[c] += cen * 6 - 18 + mob * 3;
            eg[c] += cen * 4 - 12 + mob * 3;
            break;
        }
        case B: {
            int mob = mobility(p, s, t, c);
            bishops[c]++;
            mg[c] += cen * 3 + mob * 4 - 14;
            eg[c] += cen * 2 + mob * 4 - 14;
            break;
        }
        case R: {
            int mob = mobility(p, s, t, c);
            mg[c] += mob * 2;
            eg[c] += mob * 3;
            if (!pawns[c][f]) {
                int open = pawns[c ^ 1][f] ? 8 : 18;
                mg[c] += open;
                eg[c] += open / 2;
            }
            if (rr == 6) { mg[c] += 16; eg[c] += 24; }
            break;
        }
        case Q: {
            int mob = mobility(p, s, t, c);
            mg[c] += cen * 2 + mob;
            eg[c] += cen * 3 + mob * 2;
            break;
        }
        case K: {
            /* middlegame: tucked away behind pawns; endgame: active */
            int home = rr == 0 ? 1 : 0;
            int wing = (f <= 2 || f >= 5) ? 1 : 0;
            mg[c] += home * (wing ? 30 : 4) - rr * 14;
            int shield = 0;
            if (rr <= 1) {
                int fwd = c == WHITE ? 16 : -16;
                for (int df = -1; df <= 1; df++) {
                    int ff = f + df;
                    if (ff < 0 || ff > 7) continue;
                    int a = s + df + fwd, b2 = s + df + 2 * fwd;
                    if (!OFF(a) && p->sq[a] == PC(c, P)) shield += 12;
                    else if (!OFF(b2) && p->sq[b2] == PC(c, P)) shield += 6;
                    if (!pawns[c][ff]) shield -= 10;
                }
            }
            mg[c] += shield;
            eg[c] += cen * 7 - 20;
            break;
        }
        }
    }
    for (int c = 0; c < 2; c++) {
        if (bishops[c] >= 2) { mg[c] += 28; eg[c] += 44; }
        for (int f = 0; f < 8; f++)
            if (pawns[c][f] > 1) {
                mg[c] -= 12 * (pawns[c][f] - 1);
                eg[c] -= 18 * (pawns[c][f] - 1);
            }
    }
    if (phase > 24) phase = 24;
    int mgs = mg[WHITE] - mg[BLACK];
    int egs = eg[WHITE] - eg[BLACK];
    int score = (mgs * phase + egs * (24 - phase)) / 24;

    /* drawish material: a lone minor cannot win */
    int nonpawn[2] = { 0, 0 }, pawn_total[2] = { 0, 0 };
    for (int c = 0; c < 2; c++)
        for (int f = 0; f < 8; f++) pawn_total[c] += pawns[c][f];
    for (int s = 0; s < 128; s++) {
        if (OFF(s)) { s += 7; continue; }
        uint8_t pc = p->sq[s];
        if (pc && PTYPE(pc) != P && PTYPE(pc) != K)
            nonpawn[PCOLOR(pc)] += val_mg[PTYPE(pc)];
    }
    if (score > 0 && !pawn_total[WHITE] && nonpawn[WHITE] <= 335) score /= 8;
    if (score < 0 && !pawn_total[BLACK] && nonpawn[BLACK] <= 335) score /= 8;

    score += p->side == WHITE ? 12 : -12;   /* tempo */
    return p->side == WHITE ? score : -score;
}

/* ---------- search ---------- */

typedef struct {
    uint64_t key;
    uint32_t move;
    int16_t score;
    int8_t depth;
    uint8_t bound;
} TTEntry;

enum { TT_EXACT = 1, TT_LOWER = 2, TT_UPPER = 3 };
#define TT_BITS 18
#define TT_SIZE (1u << TT_BITS)

typedef struct {
    Pos pos;
    uint64_t hist[HIST_MAX];
    int hist_len;
    int game_ply;        /* moves already played in the game */
    TTEntry *tt;
    uint32_t killers[MAX_PLY][2];
    int history[16][128];
    uint64_t nodes;
    int64_t deadline_ns;
    int max_depth;
    int noise;
    uint32_t seed;
    bool stopped;
    atomic_bool *abort;
    uint32_t root_best;
    int root_score;
    int completed_depth;
} Search;

static int64_t mono_ns(void)
{
    struct timespec ts;
    clock_gettime(CLOCK_MONOTONIC, &ts);
    return (int64_t)ts.tv_sec * 1000000000ll + ts.tv_nsec;
}

static bool time_up(Search *s)
{
    if (s->stopped) return true;
    if ((s->nodes & 1023) == 0) {
        if ((s->abort && atomic_load_explicit(s->abort, memory_order_relaxed)) ||
            (s->deadline_ns && mono_ns() >= s->deadline_ns))
            s->stopped = true;
    }
    return s->stopped;
}

static int eval_noisy(Search *s)
{
    int v = evaluate(&s->pos);
    if (s->noise > 0) {
        uint64_t z = s->pos.hash ^ ((uint64_t)s->seed * 0x9e3779b97f4a7c15ull);
        z = (z ^ (z >> 31)) * 0xbf58476d1ce4e5b9ull;
        z ^= z >> 29;
        v += (int)(z % (uint64_t)(2 * s->noise + 1)) - s->noise;
    }
    return v;
}

static bool is_repetition(const Search *s)
{
    int limit = s->pos.halfmove;
    for (int i = s->hist_len - 3, back = 2; i >= 0 && back <= limit; i -= 2, back += 2)
        if (s->hist[i] == s->pos.hash) return true;
    return false;
}

static int score_move(Search *s, uint32_t m, uint32_t tt_move, int ply)
{
    if (m == tt_move) return 2000000;
    int flags = MV_FLAGS(m);
    if (flags & MF_CAPTURE) {
        int victim = (flags & MF_EP) ? P : PTYPE(s->pos.sq[MV_TO(m)]);
        int attacker = PTYPE(s->pos.sq[MV_FROM(m)]);
        return 1000000 + victim * 100 - attacker + (MV_PROMO(m) == Q ? 5000 : 0);
    }
    if (MV_PROMO(m) == Q) return 950000;
    if (ply < MAX_PLY) {
        if (s->killers[ply][0] == m) return 900000;
        if (s->killers[ply][1] == m) return 800000;
    }
    return s->history[s->pos.sq[MV_FROM(m)]][MV_TO(m)];
}

static void pick_next(uint32_t *mv, int *sc, int n, int i)
{
    int best = i;
    for (int j = i + 1; j < n; j++)
        if (sc[j] > sc[best]) best = j;
    if (best != i) {
        uint32_t tm = mv[i]; mv[i] = mv[best]; mv[best] = tm;
        int ts = sc[i]; sc[i] = sc[best]; sc[best] = ts;
    }
}

static void push_hist(Search *s)
{
    if (s->hist_len < HIST_MAX) s->hist[s->hist_len++] = s->pos.hash;
}

static int qsearch(Search *s, int alpha, int beta, int ply)
{
    s->nodes++;
    if (time_up(s)) return 0;
    int stand = eval_noisy(s);
    if (ply >= MAX_PLY - 1) return stand;
    if (stand >= beta) return stand;
    if (stand > alpha) alpha = stand;
    uint32_t mv[256];
    int sc[256];
    int n = gen_moves(&s->pos, mv, true);
    for (int i = 0; i < n; i++) sc[i] = score_move(s, mv[i], 0, MAX_PLY - 1);
    for (int i = 0; i < n; i++) {
        pick_next(mv, sc, n, i);
        /* delta pruning: even winning this piece cannot lift alpha */
        int flags = MV_FLAGS(mv[i]);
        int victim = (flags & MF_EP) ? P : PTYPE(s->pos.sq[MV_TO(mv[i])]);
        if (!MV_PROMO(mv[i]) && stand + val_eg[victim] + 200 < alpha) continue;
        Undo u;
        if (!make_move(&s->pos, mv[i], &u)) continue;
        int v = -qsearch(s, -beta, -alpha, ply + 1);
        unmake_move(&s->pos, &u);
        if (s->stopped) return 0;
        if (v > stand) {
            stand = v;
            if (v > alpha) {
                alpha = v;
                if (v >= beta) break;
            }
        }
    }
    return stand;
}

static bool has_non_pawn(const Pos *p, int side)
{
    for (int s = 0; s < 128; s++) {
        if (OFF(s)) { s += 7; continue; }
        uint8_t pc = p->sq[s];
        if (pc && PCOLOR(pc) == side && PTYPE(pc) != P && PTYPE(pc) != K)
            return true;
    }
    return false;
}

static int search(Search *s, int depth, int alpha, int beta, int ply, bool null_ok)
{
    if (ply > 0) {
        if (s->pos.halfmove >= 100 || is_repetition(s)) return 0;
        /* mate distance pruning */
        int ma = -MATE + ply, mb = MATE - ply - 1;
        if (ma > alpha) alpha = ma;
        if (mb < beta) beta = mb;
        if (alpha >= beta) return alpha;
    }
    bool check = in_check(&s->pos, s->pos.side);
    if (check && ply < MAX_PLY - 8) depth++;
    if (depth <= 0) return qsearch(s, alpha, beta, ply);
    s->nodes++;
    if (time_up(s)) return 0;
    if (ply >= MAX_PLY - 2) return eval_noisy(s);

    bool pv = beta - alpha > 1;
    TTEntry *te = &s->tt[s->pos.hash & (TT_SIZE - 1)];
    uint32_t tt_move = 0;
    if (te->key == s->pos.hash) {
        tt_move = te->move;
        if (!pv && te->depth >= depth && ply > 0) {
            int v = te->score;
            if (v > MATE_BOUND) v -= ply;
            else if (v < -MATE_BOUND) v += ply;
            if (te->bound == TT_EXACT ||
                (te->bound == TT_LOWER && v >= beta) ||
                (te->bound == TT_UPPER && v <= alpha))
                return v;
        }
    }

    if (!pv && !check && null_ok && depth >= 3 && has_non_pawn(&s->pos, s->pos.side) &&
        eval_noisy(s) >= beta) {
        int old_ep = s->pos.ep;
        uint64_t old_hash = s->pos.hash;
        if (old_ep >= 0) s->pos.hash ^= z_ep[FILE_OF(old_ep)];
        s->pos.ep = -1;
        s->pos.side ^= 1;
        s->pos.hash ^= z_side;
        push_hist(s);
        int v = -search(s, depth - 3, -beta, -beta + 1, ply + 1, false);
        s->hist_len--;
        s->pos.side ^= 1;
        s->pos.ep = old_ep;
        s->pos.hash = old_hash;
        if (s->stopped) return 0;
        if (v >= beta && v < MATE_BOUND) return beta;
    }

    uint32_t mv[256];
    int sc[256];
    int n = gen_moves(&s->pos, mv, false);
    for (int i = 0; i < n; i++) sc[i] = score_move(s, mv[i], tt_move, ply);

    int best = -INF, legal = 0, orig_alpha = alpha;
    uint32_t best_move = 0;
    for (int i = 0; i < n; i++) {
        pick_next(mv, sc, n, i);
        uint32_t m = mv[i];
        Undo u;
        if (!make_move(&s->pos, m, &u)) continue;
        legal++;
        push_hist(s);
        bool quiet = !(MV_FLAGS(m) & MF_CAPTURE) && !MV_PROMO(m);
        int v;
        if (legal == 1) {
            v = -search(s, depth - 1, -beta, -alpha, ply + 1, true);
        } else {
            int red = 0;
            if (depth >= 3 && legal > 3 && quiet && !check &&
                !in_check(&s->pos, s->pos.side))
                red = legal > 8 ? 2 : 1;
            v = -search(s, depth - 1 - red, -alpha - 1, -alpha, ply + 1, true);
            if (v > alpha && red)
                v = -search(s, depth - 1, -alpha - 1, -alpha, ply + 1, true);
            if (v > alpha && v < beta)
                v = -search(s, depth - 1, -beta, -alpha, ply + 1, true);
        }
        s->hist_len--;
        unmake_move(&s->pos, &u);
        if (s->stopped) return 0;
        if (v > best) {
            best = v;
            best_move = m;
            if (ply == 0) {
                s->root_best = m;
                s->root_score = v;
            }
            if (v > alpha) {
                alpha = v;
                if (v >= beta) {
                    if (quiet && ply < MAX_PLY) {
                        if (s->killers[ply][0] != m) {
                            s->killers[ply][1] = s->killers[ply][0];
                            s->killers[ply][0] = m;
                        }
                        int *h = &s->history[s->pos.sq[MV_FROM(m)]][MV_TO(m)];
                        *h += depth * depth;
                        if (*h > 700000) *h /= 2;
                    }
                    break;
                }
            }
        }
    }
    if (!legal) return check ? -MATE + ply : 0;

    int stored = best;
    if (stored > MATE_BOUND) stored += ply;
    else if (stored < -MATE_BOUND) stored -= ply;
    te->key = s->pos.hash;
    te->move = best_move;
    te->score = (int16_t)stored;
    te->depth = (int8_t)(depth > 127 ? 127 : depth);
    te->bound = (uint8_t)(best >= beta ? TT_LOWER : best > orig_alpha ? TT_EXACT : TT_UPPER);
    return best;
}

/* ---------- levels ---------- */

static const struct {
    const char *name;
    int max_depth;
    int time_ms;
    int noise;           /* +/- centipawns of evaluation noise */
    int blunder_pct;     /* chance to play a near-best shallow move instead */
    int blunder_margin;  /* how much worse that move may be */
} levels[AI_LEVELS] = {
    { "Recruit",     1,  250, 170, 30, 260 },
    { "Squire",      2,  350,  90, 15, 150 },
    { "Knight",      4,  500,  40,  6,  80 },
    { "Captain",     6,  700,  18,  0,   0 },
    { "Warlord",    64,  900,   5,  0,   0 },
    { "Grandmaster",64, 2200,   0,  0,   0 },
};

const char *ai_level_name(int level)
{
    if (level < 0) level = 0;
    if (level >= AI_LEVELS) level = AI_LEVELS - 1;
    return levels[level].name;
}

int ai_level_time_ms(int level)
{
    if (level < 0) level = 0;
    if (level >= AI_LEVELS) level = AI_LEVELS - 1;
    return levels[level].time_ms;
}

static uint32_t xr(uint32_t *s)
{
    *s ^= *s << 13;
    *s ^= *s >> 17;
    *s ^= *s << 5;
    return *s;
}

static bool setup_search(Search *s, const char *fen, const char *moves)
{
    pthread_once(&z_once, z_init);
    if (!pos_from_fen(&s->pos, fen && *fen ? fen : AI_START_FEN)) return false;
    s->hist_len = 0;
    push_hist(s);
    if (moves && *moves) {
        char buf[8];
        const char *c = moves;
        while (*c) {
            while (*c == ' ') c++;
            if (!*c) break;
            int len = 0;
            while (c[len] && c[len] != ' ') len++;
            if (len < 4 || len > 5) return false;
            memcpy(buf, c, (size_t)len);
            buf[len] = '\0';
            Undo u;
            if (!apply_uci(&s->pos, buf, &u)) return false;
            if (s->pos.halfmove == 0) s->hist_len = 0;   /* irreversible */
            push_hist(s);
            s->game_ply++;
            c += len;
        }
    }
    return true;
}

static int legal_root_moves(Pos *p, uint32_t *out)
{
    uint32_t mv[256];
    int n = gen_moves(p, mv, false), k = 0;
    for (int i = 0; i < n; i++) {
        Undo u;
        if (!make_move(p, mv[i], &u)) continue;
        unmake_move(p, &u);
        out[k++] = mv[i];
    }
    return k;
}

static bool run_search(const char *fen, const char *moves, int level, uint32_t seed,
                       int time_ms, atomic_bool *abort, char out[8], AiInfo *info)
{
    if (level < 0) level = 0;
    if (level >= AI_LEVELS) level = AI_LEVELS - 1;
    Search *s = calloc(1, sizeof *s);
    if (!s) return false;
    s->tt = calloc(TT_SIZE, sizeof *s->tt);
    if (!s->tt || !setup_search(s, fen, moves)) {
        free(s->tt);
        free(s);
        return false;
    }
    uint32_t root[256];
    int nroot = legal_root_moves(&s->pos, root);
    if (!nroot) {
        free(s->tt);
        free(s);
        return false;
    }
    s->seed = seed ? seed : 0x2545f491u;
    s->noise = levels[level].noise;
    /* even the strongest levels vary their openings a little */
    if (s->game_ply < 8 && s->noise < 14) s->noise = 14;
    s->max_depth = levels[level].max_depth;
    s->abort = abort;
    int64_t start = mono_ns();
    int budget = time_ms > 0 ? time_ms : levels[level].time_ms;
    s->deadline_ns = start + (int64_t)budget * 1000000ll;

    uint32_t best = root[0];
    int best_score = 0, depth_done = 0;
    for (int d = 1; d <= s->max_depth && d < MAX_PLY - 10; d++) {
        s->root_best = 0;
        int v = search(s, d, -INF, INF, 0, false);
        if (s->stopped) {
            /* a partial iteration that already found a better first move
             * is still trustworthy for that move */
            if (s->root_best && d > 1 && s->root_score > best_score) best = s->root_best;
            break;
        }
        best = s->root_best ? s->root_best : best;
        best_score = v;
        depth_done = d;
        if (v > MATE_BOUND || v < -MATE_BOUND) {
            /* a found mate cannot get shorter by searching deeper twice */
            if (d >= 2 * (MATE - (v < 0 ? -v : v)) + 2) break;
        }
        int64_t spent = mono_ns() - start;
        if (spent * 2 > (int64_t)budget * 1000000ll && d >= 3) break;
    }

    /* lower levels sometimes settle for a plausible but weaker move */
    uint32_t rng = s->seed ^ (uint32_t)s->pos.hash;
    if (levels[level].blunder_pct > 0 && best_score < MATE_BOUND &&
        (int)(xr(&rng) % 100u) < levels[level].blunder_pct) {
        uint32_t cand[256];
        int nc = 0;
        int scores[256];
        int top = -INF;
        s->deadline_ns = 0;
        s->stopped = false;
        s->abort = NULL;
        for (int i = 0; i < nroot; i++) {
            Undo u;
            if (!make_move(&s->pos, root[i], &u)) continue;
            push_hist(s);
            scores[i] = -search(s, 1, -INF, INF, 1, false);
            s->hist_len--;
            unmake_move(&s->pos, &u);
            if (scores[i] > top) top = scores[i];
        }
        for (int i = 0; i < nroot; i++)
            if (scores[i] >= top - levels[level].blunder_margin && scores[i] > -MATE_BOUND)
                cand[nc++] = root[i];
        if (nc > 0) best = cand[xr(&rng) % (uint32_t)nc];
    }

    move_to_uci(best, out);
    if (info) {
        info->depth = depth_done;
        info->score = best_score;
        info->nodes = s->nodes;
        info->ms = (int)((mono_ns() - start) / 1000000ll);
    }
    free(s->tt);
    free(s);
    return true;
}

bool ai_think(const char *fen, const char *moves, int level, uint32_t seed,
              int time_ms, char out[8], AiInfo *info)
{
    return run_search(fen, moves, level, seed, time_ms, NULL, out, info);
}

/* ---------- exact mate solver (puzzle validation) ---------- */

static bool forced_mate(Pos *p, int plies_left);

/* side to move (the attacker) mates within plies_left plies */
static bool attacker_mates(Pos *p, int plies_left)
{
    uint32_t mv[256];
    int n = gen_moves(p, mv, false);
    for (int i = 0; i < n; i++) {
        Undo u;
        if (!make_move(p, mv[i], &u)) continue;
        bool ok = forced_mate(p, plies_left - 1);
        unmake_move(p, &u);
        if (ok) return true;
    }
    return false;
}

/* defender to move: every reply loses to mate within plies_left */
static bool forced_mate(Pos *p, int plies_left)
{
    uint32_t mv[256];
    int n = gen_moves(p, mv, false), legal = 0;
    for (int i = 0; i < n; i++) {
        Undo u;
        if (!make_move(p, mv[i], &u)) continue;
        legal++;
        bool ok = plies_left > 1 && attacker_mates(p, plies_left - 1);
        unmake_move(p, &u);
        if (!ok) return false;
    }
    if (!legal) return in_check(p, p->side);
    return true;
}

int ai_mating_moves(const char *fen, int mate_in, char out[][8], int max_out)
{
    Pos p;
    pthread_once(&z_once, z_init);
    if (!fen || !pos_from_fen(&p, fen) || mate_in < 1 || mate_in > 4) return -1;
    if (in_check(&p, p.side ^ 1)) return -1;
    uint32_t mv[256];
    int n = gen_moves(&p, mv, false), found = 0;
    for (int i = 0; i < n; i++) {
        Undo u;
        if (!make_move(&p, mv[i], &u)) continue;
        bool ok = forced_mate(&p, 2 * mate_in - 1);
        unmake_move(&p, &u);
        if (ok) {
            if (out && found < max_out) move_to_uci(mv[i], out[found]);
            found++;
        }
    }
    return found;
}

int ai_static_eval(const char *fen, const char *moves)
{
    Search *s = calloc(1, sizeof *s);
    if (!s) return 0;
    int v = 0;
    if (setup_search(s, fen, moves)) {
        v = evaluate(&s->pos);
        if (s->pos.side == BLACK) v = -v;
    }
    free(s);
    return v;   /* White's (Red's) point of view */
}

uint64_t ai_perft(const char *fen, int depth)
{
    Search *s = calloc(1, sizeof *s);
    if (!s) return 0;
    uint64_t total = 0;
    if (setup_search(s, fen, NULL)) {
        /* iterative stack-free perft via recursion helper */
        struct Frame { uint32_t mv[256]; int n, i; Undo u; } *st =
            calloc((size_t)depth + 1, sizeof *st);
        if (st) {
            if (depth == 0) {
                total = 1;
            } else {
                int d = 0;
                st[0].n = gen_moves(&s->pos, st[0].mv, false);
                st[0].i = 0;
                while (d >= 0) {
                    struct Frame *f = &st[d];
                    if (f->i >= f->n) {
                        d--;
                        if (d >= 0) unmake_move(&s->pos, &st[d].u);
                        continue;
                    }
                    uint32_t m = f->mv[f->i++];
                    if (!make_move(&s->pos, m, &f->u)) continue;
                    if (d + 1 == depth) {
                        total++;
                        unmake_move(&s->pos, &f->u);
                        continue;
                    }
                    d++;
                    st[d].n = gen_moves(&s->pos, st[d].mv, false);
                    st[d].i = 0;
                }
            }
            free(st);
        }
    }
    free(s);
    return total;
}

/* ---------- async worker ---------- */

static struct {
    pthread_t thread;
    char fen[128];
    char *moves;
    int level, time_ms;
    uint32_t seed;
    char move[8];
    AiInfo info;
    atomic_int state;    /* -1 idle, ENGINE_PENDING, ENGINE_DONE, ENGINE_FAILED */
    atomic_bool abort;
} job = { .state = ATOMIC_VAR_INIT(-1), .abort = ATOMIC_VAR_INIT(false) };

static void *job_main(void *arg)
{
    (void)arg;
    char mv[8] = { 0 };
    AiInfo info = { 0 };
    bool ok = run_search(job.fen, job.moves, job.level, job.seed, job.time_ms,
                         &job.abort, mv, &info);
    if (ok && !atomic_load(&job.abort)) {
        memcpy(job.move, mv, sizeof mv);
        job.info = info;
        atomic_store(&job.state, ENGINE_DONE);
    } else {
        atomic_store(&job.state, ENGINE_FAILED);
    }
    return NULL;
}

bool ai_start(const char *fen, const char *moves, int level, uint32_t seed, int time_ms)
{
    if (atomic_load(&job.state) != -1) return false;
    snprintf(job.fen, sizeof job.fen, "%s", fen && *fen ? fen : AI_START_FEN);
    free(job.moves);
    job.moves = strdup(moves ? moves : "");
    if (!job.moves) return false;
    job.level = level;
    job.seed = seed;
    job.time_ms = time_ms;
    job.move[0] = '\0';
    atomic_store(&job.abort, false);
    atomic_store(&job.state, ENGINE_PENDING);
    if (pthread_create(&job.thread, NULL, job_main, NULL) != 0) {
        atomic_store(&job.state, -1);
        return false;
    }
    return true;
}

bool ai_busy(void)
{
    return atomic_load(&job.state) != -1;
}

int ai_poll(char out[8], AiInfo *info)
{
    int st = atomic_load(&job.state);
    if (st == -1) return ENGINE_FAILED;
    if (st == ENGINE_PENDING) return ENGINE_PENDING;
    pthread_join(job.thread, NULL);
    if (st == ENGINE_DONE) {
        memcpy(out, job.move, 8);
        if (info) *info = job.info;
    }
    atomic_store(&job.state, -1);
    return st;
}

void ai_cancel(void)
{
    if (atomic_load(&job.state) == -1) return;
    atomic_store(&job.abort, true);
    pthread_join(job.thread, NULL);
    atomic_store(&job.state, -1);
}

bool ai_forced_mate(const char *fen, const char *moves, int plies)
{
    Search *s = calloc(1, sizeof *s);
    if (!s) return false;
    bool r = setup_search(s, fen, moves) && plies >= 1 && plies <= 7 &&
             forced_mate(&s->pos, plies);
    free(s);
    return r;
}

#include "chess_bash.h"
#include <ctype.h>
#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

GameState G;

static uint32_t rng_state = 0x5eed1234u;

/* position hashes since the last irreversible move, for threefold detection */
static uint64_t pos_hashes[MAX_PLIES];
static int pos_hash_count;

/* seconds per side and increment for each clock choice */
static const struct { const char *name; float base, inc; } clock_kinds[CLOCK_KINDS] = {
    { "Untimed", -1, 0 },
    { "Bullet 1+1", 60, 1 },
    { "Blitz 3+2", 180, 2 },
    { "Blitz 5+0", 300, 0 },
    { "Rapid 10+5", 600, 5 },
};

const char *clock_kind_name(int kind)
{
    if (kind < 0 || kind >= CLOCK_KINDS) kind = 0;
    return clock_kinds[kind].name;
}

static void cancel_ai(void);
static void record_result(void);

/* Search and legality checks only mutate the chess position.  Keeping this
 * compact avoids copying the 32 KiB UCI history at every search node. */
typedef struct {
    char board[64];
    int side;
    bool castle_wk, castle_wq, castle_bk, castle_bq;
    int ep_square;
    int halfmove_clock;
    int fullmove_number;
} PositionSnapshot;

static void position_save(PositionSnapshot *p)
{
    memcpy(p->board, G.board, sizeof p->board);
    p->side = G.side;
    p->castle_wk = G.castle_wk;
    p->castle_wq = G.castle_wq;
    p->castle_bk = G.castle_bk;
    p->castle_bq = G.castle_bq;
    p->ep_square = G.ep_square;
    p->halfmove_clock = G.halfmove_clock;
    p->fullmove_number = G.fullmove_number;
}

static void position_restore(const PositionSnapshot *p)
{
    memcpy(G.board, p->board, sizeof p->board);
    G.side = p->side;
    G.castle_wk = p->castle_wk;
    G.castle_wq = p->castle_wq;
    G.castle_bk = p->castle_bk;
    G.castle_bq = p->castle_bq;
    G.ep_square = p->ep_square;
    G.halfmove_clock = p->halfmove_clock;
    G.fullmove_number = p->fullmove_number;
}

float clampf(float v, float lo, float hi)
{
    return v < lo ? lo : v > hi ? hi : v;
}

static uint32_t xrng(void)
{
    rng_state ^= rng_state << 13;
    rng_state ^= rng_state >> 17;
    rng_state ^= rng_state << 5;
    return rng_state;
}

int sq_file(int sq) { return sq & 7; }
int sq_rank(int sq) { return sq >> 3; }
int make_sq(int file, int rank) { return rank * 8 + file; }

const char *side_name(int side) { return side == SIDE_WHITE ? "Red" : "Blue"; }

const char *mode_name(int mode)
{
    switch (mode) {
    case MODE_HUMAN_HUMAN: return "Human vs Human";
    case MODE_HUMAN_AI: return "Human vs Computer";
    case MODE_AI_AI: return "Computer vs Computer";
    default: return "Unknown";
    }
}

const char *difficulty_name(int diff)
{
    return ai_level_name(diff);
}

char piece_upper(char p) { return (char)toupper((unsigned char)p); }

int piece_color(char p)
{
    if (p >= 'A' && p <= 'Z') return SIDE_WHITE;
    if (p >= 'a' && p <= 'z') return SIDE_BLACK;
    return -1;
}

int piece_type(char p)
{
    switch (piece_upper(p)) {
    case 'P': return PT_PAWN;
    case 'N': return PT_KNIGHT;
    case 'B': return PT_BISHOP;
    case 'R': return PT_ROOK;
    case 'Q': return PT_QUEEN;
    case 'K': return PT_KING;
    default: return -1;
    }
}

const char *piece_name(int t)
{
    static const char *names[PT_COUNT] = {
        "Pawn", "Knight", "Bishop", "Rook", "Queen", "King"
    };
    return (t >= 0 && t < PT_COUNT) ? names[t] : "Piece";
}

static void square_name(int sq, char out[3])
{
    if (sq < 0 || sq >= 64) {
        snprintf(out, 3, "??");
        return;
    }
    out[0] = (char)('a' + sq_file(sq));
    out[1] = (char)('1' + sq_rank(sq));
    out[2] = '\0';
}

static bool on_board(int f, int r)
{
    return f >= 0 && f < 8 && r >= 0 && r < 8;
}

static bool is_empty_at(const GameState *s, int sq)
{
    return sq >= 0 && sq < 64 && s->board[sq] == '.';
}

static bool enemy_at(const GameState *s, int sq, int side)
{
    return sq >= 0 && sq < 64 && piece_color(s->board[sq]) == 1 - side &&
           piece_type(s->board[sq]) != PT_KING;
}

static void add_move(Move *moves, int *count, Move m)
{
    if (*count < MAX_MOVES)
        moves[(*count)++] = m;
}

static bool square_attacked(const GameState *s, int sq, int by_side)
{
    int f = sq_file(sq);
    int r = sq_rank(sq);
    char pawn = by_side == SIDE_WHITE ? 'P' : 'p';
    char knight = by_side == SIDE_WHITE ? 'N' : 'n';
    char bishop = by_side == SIDE_WHITE ? 'B' : 'b';
    char rook = by_side == SIDE_WHITE ? 'R' : 'r';
    char queen = by_side == SIDE_WHITE ? 'Q' : 'q';
    char king = by_side == SIDE_WHITE ? 'K' : 'k';

    int pawn_dir = by_side == SIDE_WHITE ? 1 : -1;
    for (int df = -1; df <= 1; df += 2) {
        int pf = f - df;
        int pr = r - pawn_dir;
        if (on_board(pf, pr) && s->board[make_sq(pf, pr)] == pawn)
            return true;
    }

    static const int knight_d[8][2] = {
        { 1, 2 }, { 2, 1 }, { 2,-1 }, { 1,-2 },
        {-1,-2 }, {-2,-1 }, {-2, 1 }, {-1, 2 }
    };
    for (int i = 0; i < 8; i++) {
        int nf = f + knight_d[i][0];
        int nr = r + knight_d[i][1];
        if (on_board(nf, nr) && s->board[make_sq(nf, nr)] == knight)
            return true;
    }

    static const int diag_d[4][2] = { {1,1}, {1,-1}, {-1,1}, {-1,-1} };
    for (int i = 0; i < 4; i++) {
        int nf = f + diag_d[i][0], nr = r + diag_d[i][1];
        while (on_board(nf, nr)) {
            char p = s->board[make_sq(nf, nr)];
            if (p != '.') {
                if (p == bishop || p == queen) return true;
                break;
            }
            nf += diag_d[i][0];
            nr += diag_d[i][1];
        }
    }

    static const int line_d[4][2] = { {1,0}, {-1,0}, {0,1}, {0,-1} };
    for (int i = 0; i < 4; i++) {
        int nf = f + line_d[i][0], nr = r + line_d[i][1];
        while (on_board(nf, nr)) {
            char p = s->board[make_sq(nf, nr)];
            if (p != '.') {
                if (p == rook || p == queen) return true;
                break;
            }
            nf += line_d[i][0];
            nr += line_d[i][1];
        }
    }

    for (int dr = -1; dr <= 1; dr++) {
        for (int df = -1; df <= 1; df++) {
            if (!df && !dr) continue;
            int kf = f + df, kr = r + dr;
            if (on_board(kf, kr) && s->board[make_sq(kf, kr)] == king)
                return true;
        }
    }
    return false;
}

int game_king_square(int side)
{
    char king = side == SIDE_WHITE ? 'K' : 'k';
    for (int i = 0; i < 64; i++)
        if (G.board[i] == king) return i;
    return -1;
}

static int king_square_state(const GameState *s, int side)
{
    char king = side == SIDE_WHITE ? 'K' : 'k';
    for (int i = 0; i < 64; i++)
        if (s->board[i] == king) return i;
    return -1;
}

bool game_side_in_check(int side)
{
    int k = game_king_square(side);
    return k >= 0 && square_attacked(&G, k, 1 - side);
}

static void apply_move_state(GameState *s, Move m)
{
    char moved = s->board[m.from];
    bool moved_pawn = piece_upper(moved) == 'P';
    int side = piece_color(moved);
    char captured = m.en_passant
        ? s->board[make_sq(sq_file(m.to), sq_rank(m.from))]
        : s->board[m.to];

    s->board[m.from] = '.';
    if (m.en_passant)
        s->board[make_sq(sq_file(m.to), sq_rank(m.from))] = '.';

    if (m.castle) {
        if (m.to == make_sq(6, 0)) {
            s->board[make_sq(5, 0)] = s->board[make_sq(7, 0)];
            s->board[make_sq(7, 0)] = '.';
        } else if (m.to == make_sq(2, 0)) {
            s->board[make_sq(3, 0)] = s->board[make_sq(0, 0)];
            s->board[make_sq(0, 0)] = '.';
        } else if (m.to == make_sq(6, 7)) {
            s->board[make_sq(5, 7)] = s->board[make_sq(7, 7)];
            s->board[make_sq(7, 7)] = '.';
        } else if (m.to == make_sq(2, 7)) {
            s->board[make_sq(3, 7)] = s->board[make_sq(0, 7)];
            s->board[make_sq(0, 7)] = '.';
        }
    }

    if (m.promo) {
        char pc = (char)toupper((unsigned char)m.promo);
        moved = side == SIDE_WHITE ? pc : (char)tolower((unsigned char)pc);
    }
    s->board[m.to] = moved;

    if (m.from == make_sq(4, 0) || moved == 'K') {
        s->castle_wk = false;
        s->castle_wq = false;
    }
    if (m.from == make_sq(4, 7) || moved == 'k') {
        s->castle_bk = false;
        s->castle_bq = false;
    }
    if (m.from == make_sq(0, 0) || (m.to == make_sq(0, 0) && captured == 'R'))
        s->castle_wq = false;
    if (m.from == make_sq(7, 0) || (m.to == make_sq(7, 0) && captured == 'R'))
        s->castle_wk = false;
    if (m.from == make_sq(0, 7) || (m.to == make_sq(0, 7) && captured == 'r'))
        s->castle_bq = false;
    if (m.from == make_sq(7, 7) || (m.to == make_sq(7, 7) && captured == 'r'))
        s->castle_bk = false;

    s->ep_square = -1;
    if (piece_upper(s->board[m.to]) == 'P' && abs(m.to - m.from) == 16)
        s->ep_square = (m.from + m.to) / 2;

    if (moved_pawn || captured != '.')
        s->halfmove_clock = 0;
    else
        s->halfmove_clock++;
    if (side == SIDE_BLACK)
        s->fullmove_number++;
    s->side = 1 - s->side;
}

static bool legal_after_move(Move m, int moving_side)
{
    PositionSnapshot saved;
    position_save(&saved);
    apply_move_state(&G, m);
    int k = king_square_state(&G, moving_side);
    bool legal = k >= 0 && !square_attacked(&G, k, 1 - moving_side);
    position_restore(&saved);
    return legal;
}

static void add_pawn_push(Move *moves, int *count, int from, int to,
                          bool capture, bool ep)
{
    int rank = sq_rank(to);
    bool promote = rank == 0 || rank == 7;
    if (promote) {
        static const char promos[] = { 'q', 'r', 'b', 'n' };
        for (int i = 0; i < 4; i++)
            add_move(moves, count, (Move){ from, to, promos[i], capture, false, ep, false });
    } else {
        add_move(moves, count, (Move){ from, to, 0, capture, false, ep, false });
    }
}

static int generate_pseudo(Move *moves)
{
    int count = 0;
    int side = G.side;
    for (int sq = 0; sq < 64; sq++) {
        char p = G.board[sq];
        if (piece_color(p) != side) continue;
        int f = sq_file(sq), r = sq_rank(sq);
        int type = piece_type(p);

        if (type == PT_PAWN) {
            int dir = side == SIDE_WHITE ? 1 : -1;
            int start = side == SIDE_WHITE ? 1 : 6;
            int nr = r + dir;
            if (on_board(f, nr) && is_empty_at(&G, make_sq(f, nr))) {
                add_pawn_push(moves, &count, sq, make_sq(f, nr), false, false);
                if (r == start && is_empty_at(&G, make_sq(f, r + 2 * dir)))
                    add_move(moves, &count, (Move){ sq, make_sq(f, r + 2 * dir), 0, false, false, false, true });
            }
            for (int df = -1; df <= 1; df += 2) {
                int nf = f + df;
                if (!on_board(nf, nr)) continue;
                int to = make_sq(nf, nr);
                if (enemy_at(&G, to, side))
                    add_pawn_push(moves, &count, sq, to, true, false);
                else if (to == G.ep_square)
                    add_pawn_push(moves, &count, sq, to, true, true);
            }
        } else if (type == PT_KNIGHT) {
            static const int d[8][2] = {
                {1,2},{2,1},{2,-1},{1,-2},{-1,-2},{-2,-1},{-2,1},{-1,2}
            };
            for (int i = 0; i < 8; i++) {
                int nf = f + d[i][0], nr = r + d[i][1];
                if (!on_board(nf, nr)) continue;
                int to = make_sq(nf, nr);
                int c = piece_color(G.board[to]);
                if (c == side) continue;
                if (c != 1 - side || piece_type(G.board[to]) != PT_KING)
                    add_move(moves, &count, (Move){ sq, to, 0, c == 1 - side, false, false, false });
            }
        } else if (type == PT_BISHOP || type == PT_ROOK || type == PT_QUEEN) {
            static const int dirs[8][2] = {
                {1,1},{1,-1},{-1,1},{-1,-1},{1,0},{-1,0},{0,1},{0,-1}
            };
            int first = type == PT_BISHOP ? 0 : type == PT_ROOK ? 4 : 0;
            int last = type == PT_BISHOP ? 4 : type == PT_ROOK ? 8 : 8;
            for (int i = first; i < last; i++) {
                int nf = f + dirs[i][0], nr = r + dirs[i][1];
                while (on_board(nf, nr)) {
                    int to = make_sq(nf, nr);
                    int c = piece_color(G.board[to]);
                    if (c == side) break;
                    if (c != 1 - side || piece_type(G.board[to]) != PT_KING)
                        add_move(moves, &count, (Move){ sq, to, 0, c == 1 - side, false, false, false });
                    if (c == 1 - side) break;
                    nf += dirs[i][0];
                    nr += dirs[i][1];
                }
            }
        } else if (type == PT_KING) {
            for (int dr = -1; dr <= 1; dr++) {
                for (int df = -1; df <= 1; df++) {
                    if (!df && !dr) continue;
                    int nf = f + df, nr = r + dr;
                    if (!on_board(nf, nr)) continue;
                    int to = make_sq(nf, nr);
                    int c = piece_color(G.board[to]);
                    if (c == side) continue;
                    if (c != 1 - side || piece_type(G.board[to]) != PT_KING)
                        add_move(moves, &count, (Move){ sq, to, 0, c == 1 - side, false, false, false });
                }
            }
            if (side == SIDE_WHITE && sq == make_sq(4, 0) &&
                !square_attacked(&G, sq, SIDE_BLACK)) {
                if (G.castle_wk && G.board[make_sq(7,0)] == 'R' &&
                    G.board[make_sq(5,0)] == '.' && G.board[make_sq(6,0)] == '.' &&
                    !square_attacked(&G, make_sq(5,0), SIDE_BLACK) &&
                    !square_attacked(&G, make_sq(6,0), SIDE_BLACK))
                    add_move(moves, &count, (Move){ sq, make_sq(6,0), 0, false, true, false, false });
                if (G.castle_wq && G.board[make_sq(0,0)] == 'R' &&
                    G.board[make_sq(3,0)] == '.' && G.board[make_sq(2,0)] == '.' &&
                    G.board[make_sq(1,0)] == '.' &&
                    !square_attacked(&G, make_sq(3,0), SIDE_BLACK) &&
                    !square_attacked(&G, make_sq(2,0), SIDE_BLACK))
                    add_move(moves, &count, (Move){ sq, make_sq(2,0), 0, false, true, false, false });
            } else if (side == SIDE_BLACK && sq == make_sq(4, 7) &&
                       !square_attacked(&G, sq, SIDE_WHITE)) {
                if (G.castle_bk && G.board[make_sq(7,7)] == 'r' &&
                    G.board[make_sq(5,7)] == '.' && G.board[make_sq(6,7)] == '.' &&
                    !square_attacked(&G, make_sq(5,7), SIDE_WHITE) &&
                    !square_attacked(&G, make_sq(6,7), SIDE_WHITE))
                    add_move(moves, &count, (Move){ sq, make_sq(6,7), 0, false, true, false, false });
                if (G.castle_bq && G.board[make_sq(0,7)] == 'r' &&
                    G.board[make_sq(3,7)] == '.' && G.board[make_sq(2,7)] == '.' &&
                    G.board[make_sq(1,7)] == '.' &&
                    !square_attacked(&G, make_sq(3,7), SIDE_WHITE) &&
                    !square_attacked(&G, make_sq(2,7), SIDE_WHITE))
                    add_move(moves, &count, (Move){ sq, make_sq(2,7), 0, false, true, false, false });
            }
        }
    }
    return count;
}

void game_generate_legal(void)
{
    Move pseudo[MAX_MOVES];
    int n = generate_pseudo(pseudo);
    G.legal_count = 0;
    int moving_side = G.side;
    for (int i = 0; i < n; i++) {
        if (legal_after_move(pseudo[i], moving_side))
            G.legal[G.legal_count++] = pseudo[i];
    }
}

static int battle_effect_for(int attacker, int victim)
{
    static const int table[PT_COUNT][PT_COUNT] = {
        { 0, 11,  0, 12,  1,  4 },
        {10,  1,  6, 10,  1,  4 },
        { 8,  8,  3,  8,  9,  4 },
        { 2,  7,  2,  2,  7,  4 },
        { 9,  3,  9,  9,  9,  4 },
        { 1,  1,  4,  2,  4,  4 },
    };
    if (attacker < 0 || attacker >= PT_COUNT || victim < 0 || victim >= PT_COUNT)
        return -1;
    return table[attacker][victim];
}

static const char *battle_verb(int attacker, int victim)
{
    static const char *verbs[PT_COUNT][PT_COUNT] = {
        { "jabs", "trips", "pokes", "chips", "ambushes", "storms" },
        { "charges", "duels", "rides down", "circles", "lances", "checks" },
        { "blesses", "sears", "banishes", "cracks", "exorcises", "judges" },
        { "flattens", "walls off", "crushes", "collides with", "swallows", "topples" },
        { "zaps", "charms", "unmakes", "shatters", "outspells", "crowns" },
        { "cuts down", "commands", "sentences", "orders", "outlaws", "confronts" },
    };
    if (attacker < 0 || attacker >= PT_COUNT || victim < 0 || victim >= PT_COUNT)
        return "takes";
    return verbs[attacker][victim];
}

static void start_animation(Move m)
{
    memset(&G.anim, 0, sizeof G.anim);
    G.anim.active = true;
    G.anim.move = m;
    G.anim.attacker = G.board[m.from];
    G.anim.victim_sq = m.en_passant
        ? make_sq(sq_file(m.to), sq_rank(m.from))
        : m.to;
    G.anim.victim = m.capture ? G.board[G.anim.victim_sq] : '.';
    G.anim.attacker_type = piece_type(G.anim.attacker);
    G.anim.victim_type = piece_type(G.anim.victim);
    G.anim.effect = battle_effect_for(G.anim.attacker_type, G.anim.victim_type);
    G.anim.rook_from = G.anim.rook_to = -1;
    if (m.castle) {
        int r = sq_rank(m.to);
        bool kingside = sq_file(m.to) == 6;
        G.anim.rook_from = make_sq(kingside ? 7 : 0, r);
        G.anim.rook_to = make_sq(kingside ? 5 : 3, r);
    }

    int dist = abs(sq_file(m.to) - sq_file(m.from));
    int dr = abs(sq_rank(m.to) - sq_rank(m.from));
    if (dr > dist) dist = dr;
    if (m.capture)
        G.anim.duration = 2.05f;
    else if (m.castle)
        G.anim.duration = 0.95f;
    else
        G.anim.duration = 0.34f + 0.11f * dist;
    if (G.fast_anim)
        G.anim.duration = m.capture ? 0.24f : 0.14f;
    G.anim.t = 0;
    G.resign_arm = 0;
    G.leave_arm = 0;

    if (m.capture) {
        snprintf(G.anim.caption, sizeof G.anim.caption, "%s %s %s",
                 piece_name(G.anim.attacker_type),
                 battle_verb(G.anim.attacker_type, G.anim.victim_type),
                 piece_name(G.anim.victim_type));
    } else if (m.castle) {
        snprintf(G.anim.caption, sizeof G.anim.caption, "%s castles %s",
                 side_name(piece_color(G.anim.attacker)),
                 sq_file(m.to) == 6 ? "short" : "long");
    } else if (m.promo) {
        snprintf(G.anim.caption, sizeof G.anim.caption, "Pawn ascends");
    } else {
        snprintf(G.anim.caption, sizeof G.anim.caption, "%s marches",
                 piece_name(G.anim.attacker_type));
    }
    G.state = GS_ANIMATING;
}

void game_move_to_uci(Move m, char out[8])
{
    out[0] = (char)('a' + sq_file(m.from));
    out[1] = (char)('1' + sq_rank(m.from));
    out[2] = (char)('a' + sq_file(m.to));
    out[3] = (char)('1' + sq_rank(m.to));
    if (m.promo) {
        out[4] = (char)tolower((unsigned char)m.promo);
        out[5] = '\0';
    } else {
        out[4] = '\0';
    }
}

static void append_history(const char *uci)
{
    size_t len = strlen(G.uci_history);
    size_t need = strlen(uci) + (len ? 1 : 0) + 1;
    if (len + need >= sizeof G.uci_history) return;
    if (len) strcat(G.uci_history, " ");
    strcat(G.uci_history, uci);
    snprintf(G.last_move, sizeof G.last_move, "%s", uci);
    G.ply_count++;
}

/* the ep square only distinguishes positions when a pawn could actually
 * take it (FIDE 9.2); a phantom ep after any double push would make the
 * first occurrence hash differently and delay repetition draws */
static bool ep_capture_possible(void)
{
    if (G.ep_square < 0) return false;
    int f = sq_file(G.ep_square);
    int r = sq_rank(G.ep_square);
    char pawn = G.side == SIDE_WHITE ? 'P' : 'p';
    int pr = G.side == SIDE_WHITE ? r - 1 : r + 1;
    for (int df = -1; df <= 1; df += 2) {
        int nf = f + df;
        if (!on_board(nf, pr)) continue;
        int from = make_sq(nf, pr);
        if (G.board[from] != pawn) continue;
        /* FIDE repetition identity includes an en-passant square only when
         * the capture is genuinely legal.  An adjacent pawn pinned to its
         * king cannot exercise the right and must not split the hash. */
        Move ep = { from, G.ep_square, 0, true, false, true, false };
        if (legal_after_move(ep, G.side))
            return true;
    }
    return false;
}

static uint64_t position_hash(void)
{
    uint64_t h = 0xcbf29ce484222325ull;
    for (int i = 0; i < 64; i++) {
        h ^= (uint8_t)G.board[i];
        h *= 0x100000001b3ull;
    }
    uint8_t tail[6] = {
        (uint8_t)G.side,
        G.castle_wk, G.castle_wq, G.castle_bk, G.castle_bq,
        (uint8_t)(ep_capture_possible() ? G.ep_square + 1 : 0)
    };
    for (int i = 0; i < 6; i++) {
        h ^= tail[i];
        h *= 0x100000001b3ull;
    }
    return h;
}

static void push_position_hash(bool irreversible)
{
    /* an irreversible move (pawn push, capture, castle-rights change) means
     * earlier positions can never recur; restart the window */
    if (irreversible)
        pos_hash_count = 0;
    if (pos_hash_count < MAX_PLIES)
        pos_hashes[pos_hash_count++] = position_hash();
}

static int repetition_count(void)
{
    if (!pos_hash_count) return 0;
    uint64_t cur = pos_hashes[pos_hash_count - 1];
    int n = 0;
    for (int i = 0; i < pos_hash_count; i++)
        if (pos_hashes[i] == cur) n++;
    return n;
}

static bool insufficient_material(void)
{
    int knights = 0, bishops[2] = {0, 0}; /* bishops by square color */
    for (int sq = 0; sq < 64; sq++) {
        switch (piece_upper(G.board[sq])) {
        case '.': case 'K': break;
        case 'N': knights++; break;
        case 'B': bishops[(sq_file(sq) + sq_rank(sq)) & 1]++; break;
        default: return false;   /* pawn, rook or queen: mate is possible */
        }
    }
    int minors = knights + bishops[0] + bishops[1];
    if (minors <= 1) return true;                       /* K, KN, KB vs K */
    if (!knights && (!bishops[0] || !bishops[1]))
        return true;                                    /* same-color bishops */
    return false;
}

static void game_over(int kind, int winner)
{
    G.result_kind = kind;
    G.winner_side = winner;
    G.over_t = 0;
    G.over_hidden = false;
    G.loser_king_sq = winner >= 0 ? game_king_square(1 - winner) : -1;
    switch (kind) {
    case RESULT_CHECKMATE:
        snprintf(G.result, sizeof G.result, "Checkmate - %s wins", side_name(winner));
        break;
    case RESULT_STALEMATE:
        snprintf(G.result, sizeof G.result, "Stalemate - draw");
        break;
    case RESULT_FIFTY_MOVE:
        snprintf(G.result, sizeof G.result, "Draw - fifty quiet moves");
        break;
    case RESULT_REPETITION:
        snprintf(G.result, sizeof G.result, "Draw - threefold repetition");
        break;
    case RESULT_MATERIAL:
        snprintf(G.result, sizeof G.result, "Draw - bare armies");
        break;
    case RESULT_RESIGN:
        snprintf(G.result, sizeof G.result, "%s resigns - %s wins",
                 side_name(1 - winner), side_name(winner));
        break;
    case RESULT_TIMEOUT:
        snprintf(G.result, sizeof G.result, "%s's flag falls - %s wins",
                 side_name(1 - winner), side_name(winner));
        break;
    case RESULT_TIMEOUT_DRAW:
        snprintf(G.result, sizeof G.result, "Flag falls - draw, no mating force");
        break;
    default:
        snprintf(G.result, sizeof G.result, "Game over");
        break;
    }
    snprintf(G.status, sizeof G.status, "%s", G.result);
    G.state = GS_GAMEOVER;
    G.selected = -1;
    G.clock_running = false;
    G.hint_from = G.hint_to = -1;
    G.hint_pending = false;
    if (kind == RESULT_CHECKMATE) {
        G.shake_t = 0.45f;
        G.shake_amp = 1.0f;
    }
    if (winner >= 0 && (G.mode == MODE_HUMAN_HUMAN || winner == game_human_side()))
        fx_confetti(G.kind == KIND_DEMO ? 60 : 160);
    G.over_cue = -1;
    G.puzzle_solved_now = false;
    record_result();
    if (G.puzzle_solved_now) {
        /* a solved puzzle rings its own bells instead of the battle fanfare */
        sound_play(SND_PUZZLE_SOLVED, 0.80f, 1.0f);
        if (G.music_on)
            sound_music_play(MUS_VICTORY, 0.6f, false);
    } else if (winner >= 0) {
        sound_play(SND_WIN_TRUMPET, 0.85f, 1.0f);
        if (G.music_on)
            sound_music_play(MUS_VICTORY, 0.6f, false);
    } else {
        sound_play(SND_WIN_TRUMPET, 0.55f, 0.82f);
        if (G.music_on)
            sound_music_stop(1.2f);
    }
}

static void set_turn_status(void)
{
    G.check_flash = 0;
    if (game_side_in_check(G.side)) {
        snprintf(G.status, sizeof G.status, "%s to move - CHECK", side_name(G.side));
        G.check_sq = game_king_square(G.side);
    } else {
        snprintf(G.status, sizeof G.status, "%s to move", side_name(G.side));
        G.check_sq = -1;
    }
}

/* Load a complete chess position for headless rule/perft tests.  Parsing into
 * locals first keeps a rejected FEN from partially corrupting the live game. */
bool game_load_fen(const char *fen)
{
    if (!fen) return false;

    char board[64];
    memset(board, '.', sizeof board);
    int rank = 7, file = 0;
    int white_kings = 0, black_kings = 0;
    const char *p = fen;
    while (*p && *p != ' ') {
        unsigned char c = (unsigned char)*p++;
        if (c == '/') {
            if (file != 8 || rank <= 0) return false;
            rank--;
            file = 0;
            continue;
        }
        if (c >= '1' && c <= '8') {
            file += c - '0';
            if (file > 8) return false;
            continue;
        }
        if (!strchr("PNBRQKpnbrqk", c) || file >= 8) return false;
        board[make_sq(file++, rank)] = (char)c;
        if (c == 'K') white_kings++;
        if (c == 'k') black_kings++;
    }
    if (rank != 0 || file != 8 || *p++ != ' ' ||
        white_kings != 1 || black_kings != 1)
        return false;

    int side;
    if (*p == 'w') side = SIDE_WHITE;
    else if (*p == 'b') side = SIDE_BLACK;
    else return false;
    p++;
    if (*p++ != ' ') return false;

    bool wk = false, wq = false, bk = false, bq = false;
    if (*p == '-') {
        p++;
    } else {
        int rights = 0;
        while (*p && *p != ' ') {
            unsigned bit;
            switch (*p++) {
            case 'K': bit = 1u; wk = true; break;
            case 'Q': bit = 2u; wq = true; break;
            case 'k': bit = 4u; bk = true; break;
            case 'q': bit = 8u; bq = true; break;
            default: return false;
            }
            if (rights & (int)bit) return false;
            rights |= (int)bit;
        }
    }
    if (*p++ != ' ') return false;

    int ep = -1;
    if (*p == '-') {
        p++;
    } else {
        if (p[0] < 'a' || p[0] > 'h' ||
            (p[1] != '3' && p[1] != '6'))
            return false;
        ep = make_sq(p[0] - 'a', p[1] - '1');
        p += 2;
        /* The square must be the one a pawn of the side that just moved
         * skipped over; anything else would let the side to move capture
         * en passant onto its own third rank, or take a pawn that is not
         * there. */
        int behind = side == SIDE_WHITE ? ep - 8 : ep + 8;
        int origin = side == SIDE_WHITE ? ep + 8 : ep - 8;
        if (sq_rank(ep) != (side == SIDE_WHITE ? 5 : 2) ||
            board[ep] != '.' || board[origin] != '.' ||
            board[behind] != (side == SIDE_WHITE ? 'p' : 'P'))
            return false;
    }
    if (*p++ != ' ') return false;

    char *end;
    long halfmove = strtol(p, &end, 10);
    if (end == p || halfmove < 0 || halfmove > 1000000 || *end != ' ')
        return false;
    p = end + 1;
    long fullmove = strtol(p, &end, 10);
    if (end == p || fullmove < 1 || fullmove > 1000000) return false;
    while (*end == ' ') end++;
    if (*end) return false;

    memcpy(G.board, board, sizeof G.board);
    G.side = side;
    G.castle_wk = wk;
    G.castle_wq = wq;
    G.castle_bk = bk;
    G.castle_bq = bq;
    G.ep_square = ep;
    G.halfmove_clock = (int)halfmove;
    G.fullmove_number = (int)fullmove;
    G.selected = -1;
    G.anim.active = false;
    G.uci_history[0] = '\0';
    G.last_move[0] = '\0';
    G.ply_count = 0;
    G.result[0] = '\0';
    G.result_kind = RESULT_NONE;
    G.winner_side = -1;
    G.loser_king_sq = -1;
    G.over_t = 0;
    G.over_cue = -1;
    G.over_hidden = false;
    G.check_flash = 0;
    G.check_sq = -1;
    G.resign_arm = G.leave_arm = 0;
    memset(G.captured, 0, sizeof G.captured);
    G.captured_count[0] = G.captured_count[1] = 0;
    G.san_count = 0;
    G.clock[0] = G.clock[1] = -1;
    G.clock_warned[0] = G.clock_warned[1] = false;
    G.clock_running = false;
    G.hint_from = G.hint_to = -1;
    snprintf(G.start_fen, sizeof G.start_fen, "%s", fen);
    pos_hash_count = 0;
    push_position_hash(false);
    game_generate_legal();
    set_turn_status();
    G.state = GS_PLAYING;
    return true;
}

static uint64_t perft_nodes(int depth)
{
    if (depth == 0) return 1;
    game_generate_legal();
    if (depth == 1) return (uint64_t)G.legal_count;

    Move moves[MAX_MOVES];
    int count = G.legal_count;
    memcpy(moves, G.legal, (size_t)count * sizeof *moves);
    PositionSnapshot saved;
    position_save(&saved);
    uint64_t nodes = 0;
    for (int i = 0; i < count; i++) {
        apply_move_state(&G, moves[i]);
        nodes += perft_nodes(depth - 1);
        position_restore(&saved);
    }
    return nodes;
}

uint64_t game_perft(int depth)
{
    if (depth < 0) return 0;
    PositionSnapshot saved;
    position_save(&saved);
    uint64_t nodes = perft_nodes(depth);
    position_restore(&saved);
    game_generate_legal();
    return nodes;
}

/* Make a move on the board and record it: history, captured tray and the
 * repetition window.  A finished animation and a take-back replay share it. */
static void commit_move(Move m)
{
    char attacker = G.board[m.from];
    char victim = '.';
    if (m.capture)
        victim = G.board[m.en_passant
            ? make_sq(sq_file(m.to), sq_rank(m.from)) : m.to];
    char uci[8];
    game_move_to_uci(m, uci);
    if (G.san_count < MAX_PLIES)
        game_move_to_san(m, G.san[G.san_count++]);
    append_history(uci);
    if (G.clock[0] >= 0 && piece_color(attacker) >= 0)
        G.clock[piece_color(attacker)] += G.clock_inc;

    if (victim != '.') {
        int capturer = piece_color(attacker);
        if (capturer >= 0 && G.captured_count[capturer] < 16)
            G.captured[capturer][G.captured_count[capturer]++] = victim;
    }

    bool irreversible = m.capture || m.castle || m.promo ||
                        piece_type(attacker) == PT_PAWN;
    apply_move_state(&G, m);
    push_position_hash(irreversible);
}

static void puzzle_after_human_move(void);

static void finish_animation(void)
{
    int mover = piece_color(G.anim.attacker);
    bool human_moved = mover >= 0 && G.mode != MODE_AI_AI &&
                       (G.mode == MODE_HUMAN_HUMAN || mover == game_human_side());
    bool was_capture = G.anim.move.capture;
    int to_sq = G.anim.move.to;
    commit_move(G.anim.move);
    G.selected = -1;
    G.anim.active = false;
    G.hint_from = G.hint_to = -1;
    G.hint_pending = false;
    if (human_moved) G.human_moves++;
    if (was_capture) {
        fx_square_burst(1, to_sq, 18, 0xb8a58a);
        if (human_moved && G.kind != KIND_DEMO) G.profile.captures++;
    }
    game_generate_legal();

    if (G.legal_count == 0) {
        if (game_side_in_check(G.side))
            game_over(RESULT_CHECKMATE, 1 - G.side);
        else
            game_over(RESULT_STALEMATE, -1);
        return;
    }
    if (G.halfmove_clock >= 100) {
        game_over(RESULT_FIFTY_MOVE, -1);
        return;
    }
    if (repetition_count() >= 3) {
        game_over(RESULT_REPETITION, -1);
        return;
    }
    if (insufficient_material()) {
        game_over(RESULT_MATERIAL, -1);
        return;
    }

    if (game_side_in_check(G.side)) {
        set_turn_status();
        G.check_flash = 1.4f;
        sound_play(SND_CHECK, 0.85f, 1.0f);
    } else {
        set_turn_status();
    }
    G.state = GS_PLAYING;
    G.ai_delay = 0.20f;
    if (G.clock[0] >= 0) G.clock_running = true;
    if (G.kind == KIND_PUZZLE && human_moved)
        puzzle_after_human_move();
}

bool game_is_human_turn(void)
{
    if (G.state != GS_PLAYING) return false;
    if (G.mode == MODE_HUMAN_HUMAN) return true;
    if (G.mode == MODE_AI_AI) return false;
    return G.side == (G.human_white ? SIDE_WHITE : SIDE_BLACK);
}

bool game_view_flipped(void)
{
    return G.mode == MODE_HUMAN_AI && !G.human_white;
}

static bool same_move_target(Move m, int from, int to, char promo)
{
    if (m.from != from || m.to != to) return false;
    if (!m.promo) return true;
    if (!promo) return m.promo == 'q';
    return (char)tolower((unsigned char)promo) == m.promo;
}

bool game_apply_human_target(int from, int to)
{
    if (from < 0 || from >= 64 || to < 0 || to >= 64) {
        snprintf(G.status, sizeof G.status, "Invalid board square");
        return false;
    }
    game_generate_legal();
    for (int i = 0; i < G.legal_count; i++) {
        Move m = G.legal[i];
        if (same_move_target(m, from, to, 0)) {
            if (m.promo) {
                /* several legal promotions share from/to: ask the player */
                G.promo_from = from;
                G.promo_to = to;
                G.promo_cursor = 0;
                G.state = GS_PROMOTING;
                sound_play(SND_SELECT, 0.6f, 1.2f);
                snprintf(G.status, sizeof G.status, "Choose the pawn's new rank");
                return true;
            }
            start_animation(m);
            return true;
        }
    }
    char a[3], b[3];
    square_name(from, a);
    square_name(to, b);
    snprintf(G.status, sizeof G.status, "%s cannot move %s-%s",
             piece_name(piece_type(G.board[from])), a, b);
    return false;
}

static void confirm_promotion(void)
{
    static const char promo_chars[4] = { 'q', 'r', 'b', 'n' };
    char promo = promo_chars[G.promo_cursor & 3];
    for (int i = 0; i < G.legal_count; i++) {
        Move m = G.legal[i];
        if (m.from == G.promo_from && m.to == G.promo_to && m.promo == promo) {
            start_animation(m);
            return;
        }
    }
    G.state = GS_PLAYING;   /* should not happen; fail open */
}

/* Match UCI text against the legal moves of the current position. */
static bool find_uci_move(const char *uci, Move *out)
{
    if (!uci) return false;
    size_t len = strlen(uci);
    if ((len != 4 && len != 5) ||
        uci[0] < 'a' || uci[0] > 'h' || uci[1] < '1' || uci[1] > '8' ||
        uci[2] < 'a' || uci[2] > 'h' || uci[3] < '1' || uci[3] > '8')
        return false;
    if (len == 5 && !strchr("qrbnQRBN", uci[4]))
        return false;
    int from = make_sq(uci[0] - 'a', uci[1] - '1');
    int to = make_sq(uci[2] - 'a', uci[3] - '1');
    char promo = len == 5 ? uci[4] : 0;
    game_generate_legal();
    for (int i = 0; i < G.legal_count; i++) {
        Move m = G.legal[i];
        /* UCI requires a promotion suffix exactly when the move promotes. */
        if ((m.promo != 0) != (promo != 0)) continue;
        if (same_move_target(m, from, to, promo)) {
            *out = m;
            return true;
        }
    }
    return false;
}

bool game_apply_uci_move(const char *uci)
{
    Move m;
    if (!find_uci_move(uci, &m)) return false;
    start_animation(m);
    return true;
}

/* ---------- positions ---------- */

/* The position the game started from, with no history: a new game and a
 * take-back replay both start here.  The clocks belong to the game, not to
 * the position, so they survive the reload. */
static void position_reset(void)
{
    char fen[sizeof G.start_fen];
    snprintf(fen, sizeof fen, "%s", G.start_fen[0] ? G.start_fen : AI_START_FEN);
    float c0 = G.clock[0], c1 = G.clock[1];
    bool running = G.clock_running;
    if (!game_load_fen(fen))
        (void)game_load_fen(AI_START_FEN);
    G.clock[0] = c0;
    G.clock[1] = c1;
    G.clock_running = running;
}

bool game_current_fen(char *out, size_t len)
{
    if (!out || len < 90) return false;
    size_t n = 0;
    for (int r = 7; r >= 0; r--) {
        int empty = 0;
        for (int f = 0; f < 8; f++) {
            char p = G.board[make_sq(f, r)];
            if (p == '.') { empty++; continue; }
            if (empty) { out[n++] = (char)('0' + empty); empty = 0; }
            out[n++] = p;
        }
        if (empty) out[n++] = (char)('0' + empty);
        if (r) out[n++] = '/';
    }
    out[n++] = ' ';
    out[n++] = G.side == SIDE_WHITE ? 'w' : 'b';
    out[n++] = ' ';
    size_t c = n;
    if (G.castle_wk) out[n++] = 'K';
    if (G.castle_wq) out[n++] = 'Q';
    if (G.castle_bk) out[n++] = 'k';
    if (G.castle_bq) out[n++] = 'q';
    if (n == c) out[n++] = '-';
    out[n++] = ' ';
    if (G.ep_square >= 0 && ep_capture_possible()) {
        out[n++] = (char)('a' + sq_file(G.ep_square));
        out[n++] = (char)('1' + sq_rank(G.ep_square));
    } else {
        out[n++] = '-';
    }
    snprintf(out + n, len - n, " %d %d", G.halfmove_clock, G.fullmove_number);
    return true;
}

/* Standard algebraic notation for a legal move of the current position. */
void game_move_to_san(Move m, char out[8])
{
    char buf[16];
    int n = 0;
    char p = G.board[m.from];
    int t = piece_type(p);
    if (m.castle) {
        n = snprintf(buf, sizeof buf, "%s", sq_file(m.to) == 6 ? "O-O" : "O-O-O");
    } else {
        Move legal_saved[MAX_MOVES];
        int legal_n = G.legal_count;
        memcpy(legal_saved, G.legal, sizeof legal_saved);
        game_generate_legal();
        if (t != PT_PAWN) {
            buf[n++] = "PNBRQK"[t];
            bool other = false, same_file = false, same_rank = false;
            for (int i = 0; i < G.legal_count; i++) {
                Move l = G.legal[i];
                if (l.to != m.to || l.from == m.from || G.board[l.from] != p) continue;
                other = true;
                if (sq_file(l.from) == sq_file(m.from)) same_file = true;
                if (sq_rank(l.from) == sq_rank(m.from)) same_rank = true;
            }
            if (other) {
                if (!same_file) buf[n++] = (char)('a' + sq_file(m.from));
                else if (!same_rank) buf[n++] = (char)('1' + sq_rank(m.from));
                else {
                    buf[n++] = (char)('a' + sq_file(m.from));
                    buf[n++] = (char)('1' + sq_rank(m.from));
                }
            }
        } else if (m.capture) {
            buf[n++] = (char)('a' + sq_file(m.from));
        }
        if (m.capture) buf[n++] = 'x';
        buf[n++] = (char)('a' + sq_file(m.to));
        buf[n++] = (char)('1' + sq_rank(m.to));
        if (m.promo) {
            buf[n++] = '=';
            buf[n++] = piece_upper(m.promo);
        }
        buf[n] = '\0';
        memcpy(G.legal, legal_saved, sizeof legal_saved);
        G.legal_count = legal_n;
    }
    /* check or mate suffix */
    PositionSnapshot saved;
    Move legal_saved[MAX_MOVES];
    int legal_n = G.legal_count;
    memcpy(legal_saved, G.legal, sizeof legal_saved);
    position_save(&saved);
    apply_move_state(&G, m);
    if (game_side_in_check(G.side)) {
        game_generate_legal();
        if (n < 7) buf[n++] = G.legal_count ? '+' : '#';
        buf[n] = '\0';
    }
    position_restore(&saved);
    memcpy(G.legal, legal_saved, sizeof legal_saved);
    G.legal_count = legal_n;
    snprintf(out, 8, "%s", buf);
}

/* Back to a live position with nothing selected, armed or decided. */
static void resume_play(void)
{
    G.selected = -1;
    G.anim.active = false;
    G.result[0] = '\0';
    G.result_kind = RESULT_NONE;
    G.winner_side = -1;
    G.loser_king_sq = -1;
    G.over_t = 0;
    G.over_cue = -1;
    G.over_hidden = false;
    G.check_flash = 0;
    G.check_sq = -1;
    G.resign_arm = 0;
    G.leave_arm = 0;
    G.ai_thinking = false;
    G.ai_ready[0] = '\0';
    G.ai_delay = 0.35f;
    G.hint_from = G.hint_to = -1;
    G.hint_pending = false;
    G.stats_recorded = false;
    game_generate_legal();
    set_turn_status();
    G.state = GS_PLAYING;
}

int game_human_side(void)
{
    if (G.mode == MODE_HUMAN_AI) return G.human_white ? SIDE_WHITE : SIDE_BLACK;
    if (G.mode == MODE_HUMAN_HUMAN) return G.side;
    return -1;
}

bool game_human_plays(void)
{
    return G.mode != MODE_AI_AI;
}

static int ai_level_now(void)
{
    switch (G.kind) {
    case KIND_CAMPAIGN: {
        const General *g = campaign_general(G.campaign_stage);
        return g ? g->level : G.difficulty;
    }
    case KIND_PUZZLE: return AI_LEVELS - 1;
    case KIND_DEMO: return 2 + (G.side == SIDE_WHITE ? 1 : 0);
    default: return G.difficulty;
    }
}

static void game_music(int track)
{
    if (G.music_on) sound_music_play(track, track == MUS_BATTLE ? 0.38f : 0.42f, true);
}

static void start_game(int mode, int kind, const char *fen)
{
    cancel_ai();
    G.mode = mode;
    G.kind = kind;
    snprintf(G.start_fen, sizeof G.start_fen, "%s", fen && *fen ? fen : AI_START_FEN);
    G.clock[0] = G.clock[1] = -1;
    G.clock_warned[0] = G.clock_warned[1] = false;
    G.clock_running = false;
    G.clock_inc = 0;
    position_reset();
    int human = mode == MODE_HUMAN_AI ? (G.human_white ? SIDE_WHITE : SIDE_BLACK)
                                       : SIDE_WHITE;
    G.cursor = game_king_square(human);
    for (int f = 0; f < 8 && G.cursor >= 0; f++) {
        /* start on a pawn in front of the king when there is one */
        int sq = G.cursor + (human == SIDE_WHITE ? 8 : -8);
        if (sq >= 0 && sq < 64 && piece_type(G.board[sq]) == PT_PAWN &&
            piece_color(G.board[sq]) == human) G.cursor = sq;
        break;
    }
    if (G.cursor < 0) G.cursor = make_sq(4, 1);
    for (int i = 0; i < 2; i++)
        if (!G.engines[i].ok)
            G.engine_attempted[i] = false;
    G.ai_movetime_ms = ai_level_time_ms(ai_level_now());
    if (kind == KIND_QUICK && G.clock_kind > 0 && G.clock_kind < CLOCK_KINDS) {
        G.clock[0] = G.clock[1] = clock_kinds[G.clock_kind].base;
        G.clock_inc = clock_kinds[G.clock_kind].inc;
    }
    G.human_moves = 0;
    G.overlay = OV_NONE;
    G.fade_t = 0.45f;
    G.puzzle_done = 0;
    G.puzzle_fails = 0;
    G.puzzle_msg_t = 0;
    G.shake_t = 0;
    G.toast_t = 0;
    fx_clear();
    resume_play();
    sound_play(SND_START_TRUMPET, 0.85f, 1.0f);
    game_music(MUS_THINKING);
}

void game_start(int mode)
{
    start_game(mode, KIND_QUICK, NULL);
}

void game_start_campaign(int stage)
{
    const General *g = campaign_general(stage);
    if (!g) return;
    G.campaign_stage = stage;
    G.human_white = true;
    G.board_theme = g->theme;
    render_set_theme(g->theme);
    start_game(MODE_HUMAN_AI, KIND_CAMPAIGN, NULL);
    char line[96];
    snprintf(line, sizeof line, "%s: \"%s\"", g->name, g->greeting);
    game_toast(line);
}

void game_start_puzzle(int index)
{
    const Puzzle *p = puzzle_get(index);
    if (!p) return;
    G.puzzle_index = index;
    G.puzzle_moves = p->mate_in;
    G.human_white = strstr(p->fen, " w ") != NULL;
    G.board_theme = index % BOARD_THEME_COUNT;
    render_set_theme(G.board_theme);
    start_game(MODE_HUMAN_AI, KIND_PUZZLE, p->fen);
    snprintf(G.puzzle_msg, sizeof G.puzzle_msg, "%s to move: checkmate in %d",
             side_name(G.side), p->mate_in);
    G.puzzle_msg_t = 4.0f;
}

void game_start_demo(void)
{
    G.board_theme = (int)(xrng() % BOARD_THEME_COUNT);
    render_set_theme(G.board_theme);
    G.human_white = true;
    start_game(MODE_AI_AI, KIND_DEMO, NULL);
    G.profile.demo_seen++;
}

void game_toast(const char *text)
{
    snprintf(G.toast, sizeof G.toast, "%s", text ? text : "");
    G.toast_t = text && *text ? 3.2f : 0;
}

/* How many plies a take-back keeps, or -1 when there is nothing to take
 * back.  Against the computer it returns to the human's previous turn, so
 * the reply goes with the move that provoked it. */
static int take_back_target(void)
{
    if (G.mode == MODE_AI_AI || G.ply_count <= 0) return -1;
    if (G.state != GS_PLAYING &&
        !(G.state == GS_GAMEOVER && G.result_kind != RESULT_RESIGN &&
          G.result_kind != RESULT_TIMEOUT && G.result_kind != RESULT_TIMEOUT_DRAW))
        return -1;
    int target = G.ply_count - 1;
    if (G.mode == MODE_HUMAN_AI) {
        int human = G.human_white ? SIDE_WHITE : SIDE_BLACK;
        /* the side to move at ply k is the start side flipped k times */
        int start_side = strstr(G.start_fen, " b ") ? SIDE_BLACK : SIDE_WHITE;
        while (target >= 0 && ((target & 1) ? 1 - start_side : start_side) != human)
            target--;
    }
    return target;
}

bool game_can_take_back(void)
{
    return take_back_target() >= 0;
}

/* Rebuild the position by replaying the recorded moves from the start.
 * That restores castling rights, the en-passant square, the captured trays,
 * the fifty-move clock and the repetition window without a second copy of
 * the rules to keep in step. */
static void replay_to(int target)
{
    static char replay[UCI_HISTORY_MAX];
    memcpy(replay, G.uci_history, sizeof replay);
    position_reset();
    char *rest = NULL;
    int kept = 0;
    for (char *tok = strtok_r(replay, " ", &rest); tok && kept < target;
         tok = strtok_r(NULL, " ", &rest)) {
        Move m;
        if (!find_uci_move(tok, &m)) break;   /* recorded moves were legal */
        commit_move(m);
        kept++;
    }
}

static void take_back(void)
{
    int target = take_back_target();
    if (target < 0) {
        if (G.state == GS_PLAYING && G.mode != MODE_AI_AI)
            snprintf(G.status, sizeof G.status, "No move to take back");
        return;
    }
    bool was_over = G.state == GS_GAMEOVER;
    cancel_ai();
    float c0 = G.clock[0], c1 = G.clock[1];
    replay_to(target);
    /* a take-back does not refund the increments it replayed */
    G.clock[0] = c0;
    G.clock[1] = c1;
    if (G.human_moves > 0) G.human_moves--;
    resume_play();
    char turn[sizeof G.status];
    snprintf(turn, sizeof turn, "%s", G.status);
    snprintf(G.status, sizeof G.status, "Move taken back - %.120s", turn);
    sound_play(SND_SELECT, 0.50f, 0.75f);
    if (was_over)
        game_music(MUS_THINKING);
}

void game_reset_to_title(void)
{
    cancel_ai();
    bool from_game = G.state != GS_TITLE && G.state != GS_INTRO;
    G.state = GS_TITLE;
    G.page = PAGE_MAIN;
    G.overlay = OV_NONE;
    G.title_t = 0;
    G.idle_t = 0;
    G.selected = -1;
    G.anim.active = false;
    G.ai_thinking = false;
    G.result[0] = '\0';
    G.result_kind = RESULT_NONE;
    G.resign_arm = G.leave_arm = 0;
    G.check_flash = 0;
    G.check_sq = -1;
    G.clock_running = false;
    if (from_game) G.fade_t = 0.45f;
    /* the quick-battle choices come back after a campaign or puzzle */
    G.human_white = G.profile.human_white;
    G.board_theme = G.profile.board_theme;
    render_set_theme(G.board_theme);
    G.kind = KIND_QUICK;
    fx_clear();
    snprintf(G.status, sizeof G.status, "Choose a mode");
    game_music(MUS_BATTLE);
}

/* Push the profile's settings into the live game. */
void game_apply_settings(void)
{
    Profile *p = &G.profile;
    G.fast_anim = p->fast_anim;
    G.difficulty = p->difficulty >= 0 && p->difficulty < AI_LEVELS ? p->difficulty : 2;
    G.board_theme = p->board_theme >= 0 && p->board_theme < BOARD_THEME_COUNT
        ? p->board_theme : 0;
    G.mode = p->mode >= 0 && p->mode < MODE_COUNT ? p->mode : MODE_HUMAN_AI;
    G.human_white = p->human_white;
    G.clock_kind = p->clock_kind >= 0 && p->clock_kind < CLOCK_KINDS ? p->clock_kind : 0;
    sound_set_volumes(p->music_vol, p->sfx_vol);
}

/* Copy the live choices back into the profile before it is written. */
static void profile_capture(void)
{
    Profile *p = &G.profile;
    p->fast_anim = G.fast_anim;
    if (G.kind == KIND_QUICK) {
        p->difficulty = G.difficulty;
        p->mode = G.mode;
    }
    p->clock_kind = G.clock_kind;
    G.profile_dirty = true;
}

void game_init(int w, int h, uint32_t seed)
{
    memset(&G, 0, sizeof G);
    G.over_cue = -1;
    for (int i = 0; i < 2; i++) {
        G.engines[i].in_fd = -1;
        G.engines[i].out_fd = -1;
    }
    G.W = w;
    G.H = h;
    G.cursor = make_sq(4, 1);
    G.selected = -1;
    G.hover_sq = -1;
    G.mode = MODE_HUMAN_AI;
    G.title_row = 0;
    G.human_white = true;
    G.fast_anim = false;
    G.music_on = true;
    G.difficulty = 2;
    G.board_theme = 0;
    G.ai_movetime_ms = 450;
    G.winner_side = -1;
    G.loser_king_sq = -1;
    G.check_sq = -1;
    G.hint_from = G.hint_to = -1;
    G.clock[0] = G.clock[1] = -1;
    G.clock_warned[0] = G.clock_warned[1] = false;
    snprintf(G.start_fen, sizeof G.start_fen, "%s", AI_START_FEN);
    profile_defaults(&G.profile);
    G.profile.fast_anim = false;
    G.headless = true;   /* run_interactive clears this: no demo in tests */
    rng_state = seed ? seed : 0x5eed1234u;
    game_reset_to_title();
    G.state = GS_INTRO;
    G.intro_t = 0;
    G.fade_t = 0;
}

void game_shutdown(void)
{
    cancel_ai();
    engine_stop(&G.engines[SIDE_WHITE]);
    engine_stop(&G.engines[SIDE_BLACK]);
}

/* ---------- results and records ---------- */

static void record_result(void)
{
    if (G.stats_recorded || G.kind == KIND_DEMO) return;
    G.stats_recorded = true;
    Profile *p = &G.profile;
    int human = game_human_side();
    if (G.kind == KIND_PUZZLE) {
        if (G.result_kind == RESULT_CHECKMATE && G.winner_side == human &&
            G.puzzle_index >= 0 && G.puzzle_index < 64) {
            bool first = !(p->puzzles_solved & (1ull << G.puzzle_index));
            p->puzzles_solved |= 1ull << G.puzzle_index;
            game_toast(first ? "Puzzle solved - well struck!" : "Solved again!");
            G.puzzle_solved_now = true;
            G.profile_dirty = true;
        }
        return;
    }
    if (G.mode == MODE_AI_AI) return;
    if (G.mode == MODE_HUMAN_HUMAN) {
        p->games++;
        G.profile_dirty = true;
        return;
    }
    int outcome = G.winner_side < 0 ? 0 : G.winner_side == human ? 1 : -1;
    profile_record_game(p, ai_level_now(), outcome, true, G.human_moves,
                        G.result_kind == RESULT_CHECKMATE);
    if (G.kind == KIND_CAMPAIGN && outcome > 0) {
        int stage = G.campaign_stage;
        p->campaign_cleared |= 1u << stage;
        if (stage + 2 > (int)p->campaign_unlocked && stage + 1 < CAMPAIGN_STAGES) {
            p->campaign_unlocked = (uint32_t)(stage + 2);
            const General *next = campaign_general(stage + 1);
            char line[96];
            snprintf(line, sizeof line, "New challenger: %s", next ? next->name : "?");
            game_toast(line);
            G.over_cue = SND_UNLOCK;
            G.over_cue_t = 1.1f;
        } else if (stage + 1 == CAMPAIGN_STAGES) {
            game_toast("The realm is yours - campaign complete!");
        }
    }
    G.profile_dirty = true;
}

/* A side that runs out of time loses, unless its opponent could never
 * deliver mate: then the game is drawn. */
static bool can_mate(int side)
{
    int minors = 0;
    for (int sq = 0; sq < 64; sq++) {
        char p = G.board[sq];
        if (piece_color(p) != side) continue;
        switch (piece_type(p)) {
        case PT_PAWN: case PT_ROOK: case PT_QUEEN: return true;
        case PT_KNIGHT: case PT_BISHOP: minors++; break;
        default: break;
        }
    }
    return minors >= 2;
}

static void flag_fall(int side)
{
    cancel_ai();
    if (can_mate(1 - side))
        game_over(RESULT_TIMEOUT, 1 - side);
    else
        game_over(RESULT_TIMEOUT_DRAW, -1);
}

/* ---------- puzzles ---------- */

static void puzzle_after_human_move(void)
{
    int left = G.puzzle_moves - ++G.puzzle_done;
    if (left > 0 && ai_forced_mate(G.start_fen, G.uci_history, 2 * left + 1)) {
        snprintf(G.puzzle_msg, sizeof G.puzzle_msg, "Good! Mate in %d more", left);
        G.puzzle_msg_t = 2.5f;
        return;
    }
    /* the mate slipped away: show the move a moment, then take it back */
    G.puzzle_fails++;
    G.puzzle_done--;
    snprintf(G.puzzle_msg, sizeof G.puzzle_msg,
             left > 0 ? "The king slips away - try again" : "Not mate - try again");
    G.puzzle_msg_t = 2.4f;
    G.puzzle_revert_t = 1.1f;
    G.leave_arm = 0;
    G.resign_arm = 0;
    G.check_flash = 0;
    G.state = GS_PLAYING;
}

static void puzzle_revert(void)
{
    int keep = G.ply_count - 1;
    if (keep < 0) keep = 0;
    replay_to(keep);
    resume_play();
    snprintf(G.status, sizeof G.status, "%s to move: checkmate in %d",
             side_name(G.side), G.puzzle_moves - G.puzzle_done);
    sound_play(SND_SELECT, 0.5f, 0.7f);
}

/* ---------- computer players ---------- */

static void cancel_ai(void)
{
    engine_cancel_all();
    ai_cancel();
    G.ai_thinking = false;
    G.hint_pending = false;
    G.ai_ready[0] = '\0';
}

static bool use_stockfish(void)
{
    const char *off = getenv("CHESS_BASH_NO_STOCKFISH");
    return (G.kind == KIND_QUICK) && !(off && *off && *off != '0');
}

static const char *thinker_name(int side)
{
    static char buf[64];
    if (G.kind == KIND_CAMPAIGN) {
        const General *g = campaign_general(G.campaign_stage);
        if (g) return g->name;
    }
    snprintf(buf, sizeof buf, "%s %s", side_name(side), ai_level_name(ai_level_now()));
    return buf;
}

static void emergency_move(void)
{
    game_generate_legal();
    if (G.legal_count > 0)
        start_animation(G.legal[xrng() % (unsigned)G.legal_count]);
}

static int ai_time_now(void)
{
    if (G.kind == KIND_PUZZLE) return 450;   /* the defence only needs to resist */
    return 0;                                /* the level's own budget */
}

static void start_builtin(void)
{
    G.ai_builtin = true;
    if (ai_start(G.start_fen, G.uci_history, ai_level_now(), xrng(), ai_time_now())) {
        G.ai_thinking = true;
        snprintf(G.status, sizeof G.status, "%s is thinking", thinker_name(G.side));
        return;
    }
    char move[8];
    if (ai_think(G.start_fen, G.uci_history, ai_level_now(), xrng(), ai_time_now(),
                 move, NULL) &&
        game_apply_uci_move(move))
        return;
    emergency_move();
}

static float ai_min_think(void)
{
    if (G.kind == KIND_DEMO) return 0.35f;
    return G.fast_anim ? 0.25f : 0.55f;
}

static void ai_turn(void)
{
    int side = G.side;
    if (G.ai_ready[0]) {
        if (G.ai_think_t < ai_min_think()) return;
        char move[8];
        memcpy(move, G.ai_ready, sizeof move);
        G.ai_ready[0] = '\0';
        G.ai_thinking = false;
        if (!game_apply_uci_move(move)) emergency_move();
        return;
    }
    if (G.ai_thinking) {
        char move[8] = {0};
        int r = G.ai_builtin ? ai_poll(move, NULL)
                             : engine_poll(&G.engines[side], move, NULL, 0);
        if (r == ENGINE_PENDING) return;
        Move check;
        if (r == ENGINE_DONE && find_uci_move(move, &check)) {
            memcpy(G.ai_ready, move, sizeof move);
            return;
        }
        G.ai_thinking = false;
        if (!G.ai_builtin) start_builtin();
        else emergency_move();
        return;
    }

    G.ai_think_t = 0;
    if (use_stockfish()) {
        static const int skill[AI_LEVELS] = { 0, 3, 6, 10, 15, 20 };
        engine_set_skill(skill[ai_level_now()]);
        if (!G.engine_attempted[side]) {
            G.engine_attempted[side] = true;
            if (engine_request(&G.engines[side], G.uci_history, G.ai_movetime_ms)) {
                G.ai_thinking = true;
                G.ai_builtin = false;
                snprintf(G.status, sizeof G.status, "%s computer engine starting",
                         side_name(side));
                return;
            }
        } else if (G.engines[side].ok &&
                   engine_request(&G.engines[side], G.uci_history, G.ai_movetime_ms)) {
            G.ai_thinking = true;
            G.ai_builtin = false;
            snprintf(G.status, sizeof G.status, "%s %s thinking", side_name(side),
                     G.engines[side].name[0] ? G.engines[side].name : "engine");
            return;
        }
    }
    start_builtin();
}

static void request_hint(void)
{
    if (G.state != GS_PLAYING || !game_is_human_turn() || G.puzzle_revert_t > 0) return;
    if (G.kind == KIND_PUZZLE) {
        char fen[100], mv[4][8];
        int left = G.puzzle_moves - G.puzzle_done;
        if (game_current_fen(fen, sizeof fen) &&
            ai_mating_moves(fen, left, mv, 4) > 0) {
            G.hint_from = make_sq(mv[0][0] - 'a', mv[0][1] - '1');
            G.hint_to = make_sq(mv[0][2] - 'a', mv[0][3] - '1');
            G.hint_t = 0;
        }
        return;
    }
    if (!G.profile.hints) {
        game_toast("Hints are switched off in Settings");
        return;
    }
    if (G.hint_from >= 0 || G.hint_pending || ai_busy()) return;
    if (ai_start(G.start_fen, G.uci_history, 4, xrng(), 700)) {
        G.hint_pending = true;
        G.hint_ply = G.ply_count;
        snprintf(G.status, sizeof G.status, "The war council considers...");
    }
}

static void poll_hint(void)
{
    if (!G.hint_pending) return;
    char mv[8] = {0};
    int r = ai_poll(mv, NULL);
    if (r == ENGINE_PENDING) return;
    G.hint_pending = false;
    if (r != ENGINE_DONE || G.hint_ply != G.ply_count || G.state != GS_PLAYING) return;
    Move m;
    if (!find_uci_move(mv, &m)) return;
    G.hint_from = m.from;
    G.hint_to = m.to;
    G.hint_t = 0;
    G.cursor = m.from;
    char san[8];
    game_move_to_san(m, san);
    snprintf(G.status, sizeof G.status, "The council advises %s", san);
    sound_play(SND_SELECT, 0.45f, 1.3f);
}

/* ---------- animation sound ---------- */

enum {
    ANIM_SND_STEP_1 = 1u << 0,
    ANIM_SND_STEP_2 = 1u << 1,
    ANIM_SND_STEP_3 = 1u << 2,
    ANIM_SND_STEP_4 = 1u << 3,
    ANIM_SND_HIT    = 1u << 4,
    ANIM_SND_FALL   = 1u << 5,
};

static void play_anim_sound_at(float threshold, uint32_t flag, int id, float vol, float pitch)
{
    if (G.anim.t < threshold || (G.anim.sound_flags & flag)) return;
    G.anim.sound_flags |= flag;
    sound_play(id, vol, pitch);
}

static void update_animation_sounds(void)
{
    if (!G.anim.active) return;
    if (G.fast_anim) {
        if (!(G.anim.sound_flags & ANIM_SND_HIT)) {
            G.anim.sound_flags |= ANIM_SND_HIT;
            sound_play(G.anim.move.capture ? SND_CAPTURE : SND_MOVE,
                       G.anim.move.capture ? 0.82f : 0.62f, 1.0f);
        }
        return;
    }

    if (G.anim.move.capture) {
        play_anim_sound_at(0.07f, ANIM_SND_STEP_1, SND_MOVE, 0.52f, 0.92f);
        play_anim_sound_at(0.18f, ANIM_SND_STEP_2, SND_MOVE, 0.48f, 1.04f);
        play_anim_sound_at(0.28f, ANIM_SND_STEP_3, SND_MOVE, 0.50f, 0.98f);
        /* the clash lands on the visible strike, slightly leading it to
         * cover the remaining sink latency; pitch varies per battle */
        if (G.anim.t >= 0.49f && !(G.anim.sound_flags & ANIM_SND_HIT)) {
            G.anim.sound_flags |= ANIM_SND_HIT;
            sound_play(SND_CAPTURE, 0.92f, 0.94f + (xrng() & 7) * 0.02f);
            G.shake_t = 0.22f;
            G.shake_amp = 0.6f + 0.1f * (float)G.anim.victim_type;
            fx_square_burst(0, G.anim.victim_sq, 22, 0xfacc15);
        }
        play_anim_sound_at(0.78f, ANIM_SND_FALL, SND_FALL, 0.72f, 1.0f);
        if (G.anim.t >= 0.80f && !(G.anim.sound_flags & ANIM_SND_STEP_4)) {
            G.anim.sound_flags |= ANIM_SND_STEP_4;
            fx_square_burst(1, G.anim.victim_sq, 14, 0xa08a6c);
        }
    } else {
        play_anim_sound_at(0.08f, ANIM_SND_STEP_1, SND_MOVE, 0.52f, 0.92f);
        play_anim_sound_at(0.30f, ANIM_SND_STEP_2, SND_MOVE, 0.48f, 1.02f);
        play_anim_sound_at(0.54f, ANIM_SND_STEP_3, SND_MOVE, 0.50f, 0.96f);
        play_anim_sound_at(0.78f, ANIM_SND_STEP_4, SND_MOVE, 0.44f, 1.06f);
        if (G.anim.t >= 0.92f && !(G.anim.sound_flags & ANIM_SND_FALL)) {
            G.anim.sound_flags |= ANIM_SND_FALL;
            fx_square_burst(1, G.anim.move.to,
                            G.anim.attacker_type == PT_KNIGHT ? 14 : 6, 0xa08a6c);
        }
    }
}

/* Jump to the end of the move.  The cues the animation has not reached yet
 * would otherwise all pass their thresholds on the next tick and play on top
 * of each other; a skipped move makes one sound, as a fast one does. */
static void skip_animation(void)
{
    if (!G.anim.active) return;
    if (!(G.anim.sound_flags & ANIM_SND_HIT))
        sound_play(G.anim.move.capture ? SND_CAPTURE : SND_MOVE,
                   G.anim.move.capture ? 0.82f : 0.62f, 1.0f);
    G.anim.sound_flags = ~0u;
    G.anim.t = 1.0f;
}

/* ---------- tick ---------- */

void game_tick(void)
{
    G.frame_count++;
    fx_tick(TICK_DT);
    if (G.fade_t > 0) G.fade_t -= TICK_DT;
    if (G.toast_t > 0) G.toast_t -= TICK_DT;
    if (G.shake_t > 0) G.shake_t -= TICK_DT;
    if (G.puzzle_msg_t > 0) G.puzzle_msg_t -= TICK_DT;
    if (G.hint_from >= 0) G.hint_t += TICK_DT;
    if (G.overlay != OV_NONE) {
        G.title_t += TICK_DT;   /* keeps menu animations alive */
        return;                 /* the game is paused under a menu */
    }
    if (G.check_flash > 0)
        G.check_flash -= TICK_DT;
    if (G.resign_arm > 0) {
        G.resign_arm -= TICK_DT;
        if (G.resign_arm <= 0 && G.state == GS_PLAYING &&
            !strncmp(G.status, "Press R again", 13))
            set_turn_status();
    }
    if (G.leave_arm > 0) {
        G.leave_arm -= TICK_DT;
        if (G.leave_arm <= 0 && G.state == GS_PLAYING &&
            !strncmp(G.status, "Press N again", 13))
            set_turn_status();
    }

    if (G.state == GS_INTRO) {
        G.intro_t += TICK_DT;
        if (G.intro_t > 5.2f)
            game_reset_to_title();
        return;
    }
    if (G.state == GS_TITLE) {
        G.title_t += TICK_DT;
        G.idle_t += TICK_DT;
        if (G.idle_t > 40.0f && G.page == PAGE_MAIN && !G.headless)
            game_start_demo();
        return;
    }
    if (G.state == GS_GAMEOVER) {
        G.over_t += TICK_DT;
        if (G.over_cue >= 0 && G.over_t >= G.over_cue_t) {
            sound_play(G.over_cue, 0.80f, 1.0f);
            G.over_cue = -1;
        }
        if (G.kind == KIND_DEMO && G.over_t > 7.0f) game_reset_to_title();
        return;
    }
    if (G.state == GS_ANIMATING && G.anim.active) {
        G.anim.t += TICK_DT / G.anim.duration;
        update_animation_sounds();
        if (G.anim.t >= 1.0f)
            finish_animation();
        return;
    }
    if (G.state != GS_PLAYING) return;

    if (G.puzzle_revert_t > 0) {
        G.puzzle_revert_t -= TICK_DT;
        if (G.puzzle_revert_t <= 0) {
            G.puzzle_revert_t = 0;
            puzzle_revert();
        }
        return;
    }
    poll_hint();

    if (G.clock_running && G.clock[0] >= 0) {
        float before = G.clock[G.side];
        G.clock[G.side] -= TICK_DT;
        /* low time, for the side whose clock runs: one warning at 20 s,
         * then a tick each second under 10 s, sharper in the last five */
        if (G.clock[G.side] > 0 && game_is_human_turn()) {
            if (!G.clock_warned[G.side] && before > 20.0f &&
                G.clock[G.side] <= 20.0f) {
                G.clock_warned[G.side] = true;
                sound_play(SND_CLOCK_WARN, 0.70f, 1.0f);
            } else if (G.clock[G.side] < 10.0f &&
                       (int)before != (int)G.clock[G.side]) {
                sound_play(SND_CLOCK_TICK, G.clock[G.side] < 5.0f ? 0.70f : 0.55f,
                           G.clock[G.side] < 5.0f ? 1.12f : 1.0f);
            }
        }
        if (G.clock[G.side] <= 0) {
            G.clock[G.side] = 0;
            flag_fall(G.side);
            return;
        }
    }

    if (!game_is_human_turn() && G.resign_arm <= 0 && G.leave_arm <= 0) {
        if (G.ai_thinking || G.ai_ready[0]) G.ai_think_t += TICK_DT;
        G.ai_delay -= TICK_DT;
        if (G.ai_delay <= 0)
            ai_turn();
    }
}

/* ---------- board input ---------- */

static int legal_target_count(int from)
{
    int count = 0;
    bool seen[64] = { false };
    for (int i = 0; i < G.legal_count; i++) {
        if (G.legal[i].from != from || seen[G.legal[i].to]) continue;
        seen[G.legal[i].to] = true;
        count++;
    }
    return count;
}

static bool is_legal_target(int from, int to)
{
    for (int i = 0; i < G.legal_count; i++)
        if (G.legal[i].from == from && G.legal[i].to == to) return true;
    return false;
}

static void set_cursor_status(void)
{
    char sq[3];
    square_name(G.cursor, sq);
    if (G.selected >= 0) {
        char selected_sq[3];
        square_name(G.selected, selected_sq);
        snprintf(G.status, sizeof G.status, "%s %s selected - choose a highlighted square",
                 piece_name(piece_type(G.board[G.selected])), selected_sq);
        return;
    }
    char p = G.board[G.cursor];
    int color = piece_color(p);
    if (color == G.side) {
        snprintf(G.status, sizeof G.status, "%s %s - ENTER to select",
                 sq, piece_name(piece_type(p)));
    } else if (color >= 0) {
        snprintf(G.status, sizeof G.status, "%s %s %s - choose a %s piece",
                 sq, side_name(color), piece_name(piece_type(p)), side_name(G.side));
    } else {
        snprintf(G.status, sizeof G.status, "%s empty - choose a %s piece",
                 sq, side_name(G.side));
    }
}

static void select_square(int sq)
{
    G.selected = sq;
    G.resign_arm = G.leave_arm = 0;
    sound_play(SND_SELECT, 0.55f, 1.10f);
    char name[3];
    square_name(sq, name);
    int targets = legal_target_count(sq);
    snprintf(G.status, sizeof G.status, "%s %s selected - %d legal move%s",
             piece_name(piece_type(G.board[sq])), name, targets,
             targets == 1 ? "" : "s");
}

static void move_cursor(int df, int dr)
{
    if (game_view_flipped()) {
        df = -df;
        dr = -dr;
    }
    int old = G.cursor;
    int f = sq_file(G.cursor) + df;
    int r = sq_rank(G.cursor) + dr;
    if (f < 0) f = 0;
    if (f > 7) f = 7;
    if (r < 0) r = 0;
    if (r > 7) r = 7;
    G.cursor = make_sq(f, r);
    if (G.cursor != old) {
        G.resign_arm = G.leave_arm = 0;
        sound_play(SND_SELECT, 0.24f, 0.82f + 0.05f * sq_file(G.cursor));
        set_cursor_status();
    }
}

/* ENTER on the cursor square, or a click on a square */
static void activate_square(int sq)
{
    G.cursor = sq;
    if (G.selected < 0) {
        if (piece_color(G.board[sq]) == G.side) {
            select_square(sq);
        } else {
            set_cursor_status();
            sound_play(SND_SELECT, 0.30f, 0.68f);
        }
        return;
    }
    if (sq == G.selected) {
        G.selected = -1;
        G.resign_arm = G.leave_arm = 0;
        sound_play(SND_SELECT, 0.42f, 0.70f);
        set_turn_status();
    } else if (!game_apply_human_target(G.selected, sq)) {
        if (piece_color(G.board[sq]) == G.side)
            select_square(sq);
    }
}

static void toggle_music(void)
{
    G.music_on = !G.music_on;
    if (!G.music_on) {
        sound_music_stop(0.4f);
        return;
    }
    if (G.state == GS_TITLE || G.state == GS_INTRO)
        sound_music_play(MUS_BATTLE, 0.38f, true);
    else if (G.state != GS_GAMEOVER)
        sound_music_play(MUS_THINKING, 0.42f, true);
}

static void resign_now(int resigner)
{
    cancel_ai();
    game_over(RESULT_RESIGN, 1 - resigner);
}

static int resigner_side(void)
{
    if (G.mode == MODE_HUMAN_HUMAN) return G.side;  /* whoever is to move */
    return G.human_white ? SIDE_WHITE : SIDE_BLACK; /* even mid-think */
}

static void resign_key(void)
{
    if (G.mode == MODE_AI_AI || G.kind == KIND_PUZZLE) return;
    if (G.resign_arm > 0) {
        resign_now(resigner_side());
        return;
    }
    G.leave_arm = 0;
    G.resign_arm = 2.5f;
    snprintf(G.status, sizeof G.status, "Press R again to resign");
}

static void leave_key(void)
{
    if (G.leave_arm > 0) {
        game_reset_to_title();
        return;
    }
    G.resign_arm = 0;
    G.leave_arm = 2.5f;
    snprintf(G.status, sizeof G.status, "Press N again to leave this game");
}

/* Only navigation auto-repeats.  A held R or N would otherwise count as the
 * second press that confirms a resignation or abandons the game, and a held
 * ENTER would select and deselect in a blur. */
bool game_key_repeats(int key)
{
    switch (key) {
    case KEY_UP: case KEY_DOWN: case KEY_LEFT: case KEY_RIGHT:
    case 'w': case 'W': case 'a': case 'A': case 's': case 'S':
    case 'd': case 'D': case 'x': case 'X':
        return true;
    default:
        return false;
    }
}

/* ---------- menus ---------- */

static int dir_of(int key)
{
    switch (key) {
    case KEY_UP: case 'w': case 'W': case 'k': return 1;
    case KEY_DOWN: case 's': case 'S': case 'j': return 2;
    case KEY_LEFT: case 'a': case 'A': return 3;
    case KEY_RIGHT: case 'd': case 'D': return 4;
    default: return 0;
    }
}

static bool is_confirm(int key) { return key == KEY_ENTER || key == ' '; }
static bool is_back(int key) { return key == KEY_ESC || key == KEY_BACKSPACE; }

static void menu_sound(float pitch) { sound_play(SND_SELECT, 0.35f, pitch); }

static bool setup_row_enabled(int row)
{
    if (row == MENU_SIDE) return G.mode == MODE_HUMAN_AI;
    if (row == MENU_DIFF) return G.mode != MODE_HUMAN_HUMAN;
    return true;
}

static void setup_adjust(int row, int dir)
{
    switch (row) {
    case MENU_MODE:
        G.mode = (G.mode + dir + MODE_COUNT) % MODE_COUNT;
        break;
    case MENU_SIDE:
        G.human_white = !G.human_white;
        G.profile.human_white = G.human_white;
        break;
    case MENU_DIFF:
        G.difficulty = (G.difficulty + dir + DIFF_COUNT) % DIFF_COUNT;
        break;
    case MENU_BOARD:
        G.board_theme = (G.board_theme + dir + BOARD_THEME_COUNT) % BOARD_THEME_COUNT;
        G.profile.board_theme = G.board_theme;
        render_set_theme(G.board_theme);
        break;
    case MENU_CLOCK:
        G.clock_kind = (G.clock_kind + dir + CLOCK_KINDS) % CLOCK_KINDS;
        break;
    case MENU_SPEED:
        G.fast_anim = !G.fast_anim;
        break;
    default:
        return;
    }
    profile_capture();
    sound_play(SND_SELECT, 0.45f, 1.08f);
}

static void setup_move_row(int dir)
{
    int *row = &G.page_row[PAGE_SETUP];
    do {
        *row = (*row + dir + MENU_COUNT) % MENU_COUNT;
    } while (!setup_row_enabled(*row));
    menu_sound(0.95f);
}

static void open_page(int page)
{
    G.page = page;
    G.idle_t = 0;
    if (page == PAGE_SETUP) {
        G.human_white = G.profile.human_white;
        G.board_theme = G.profile.board_theme;
        render_set_theme(G.board_theme);
        if (!setup_row_enabled(G.page_row[PAGE_SETUP])) G.page_row[PAGE_SETUP] = 0;
    }
    if (page == PAGE_CAMPAIGN) {
        int unlocked = (int)G.profile.campaign_unlocked;
        if (unlocked < 1) unlocked = 1;
        if (G.page_row[PAGE_CAMPAIGN] >= unlocked) G.page_row[PAGE_CAMPAIGN] = unlocked - 1;
        if (G.page_row[PAGE_CAMPAIGN] == 0) G.page_row[PAGE_CAMPAIGN] = unlocked - 1;
    }
    menu_sound(1.1f);
}

static void open_overlay(int ov)
{
    if (ov == OV_PAUSE && (G.state == GS_TITLE || G.state == GS_INTRO)) return;
    G.overlay = ov;
    G.overlay_row = 0;
    if (ov == OV_HELP) G.help_page = 0;
    menu_sound(1.15f);
}

static void close_overlay(void)
{
    bool in_game = G.state != GS_TITLE && G.state != GS_INTRO;
    if ((G.overlay == OV_SETTINGS || G.overlay == OV_HELP || G.overlay == OV_CONFIRM) &&
        in_game) {
        G.overlay = OV_PAUSE;
        G.overlay_row = 0;
    } else {
        G.overlay = OV_NONE;
    }
    menu_sound(0.85f);
}

static void main_activate(int row)
{
    switch (row) {
    case MAIN_QUICK: open_page(PAGE_SETUP); break;
    case MAIN_CAMPAIGN: open_page(PAGE_CAMPAIGN); break;
    case MAIN_PUZZLES: open_page(PAGE_PUZZLES); break;
    case MAIN_RECORDS: open_page(PAGE_RECORDS); break;
    case MAIN_SETTINGS: open_overlay(OV_SETTINGS); break;
    case MAIN_HELP: open_overlay(OV_HELP); break;
    case MAIN_QUIT: G.quit = true; break;
    default: break;
    }
}

static void campaign_activate(int stage)
{
    if (stage < 0 || stage >= CAMPAIGN_STAGES) return;
    if (stage >= (int)G.profile.campaign_unlocked) {
        game_toast("Defeat the previous general to unlock this battle");
        sound_play(SND_SELECT, 0.4f, 0.6f);
        return;
    }
    game_start_campaign(stage);
}

static void title_key(int key)
{
    int d = dir_of(key);
    int *row = &G.page_row[G.page];
    switch (G.page) {
    case PAGE_MAIN:
        if (d == 1 || d == 3) { *row = (*row + MAIN_COUNT - 1) % MAIN_COUNT; menu_sound(0.95f); }
        else if (d == 2 || d == 4) { *row = (*row + 1) % MAIN_COUNT; menu_sound(0.95f); }
        else if (is_confirm(key)) main_activate(*row);
        else if (key >= '1' && key <= '7') main_activate(key - '1');
        break;
    case PAGE_SETUP:
        if (d == 1) setup_move_row(-1);
        else if (d == 2) setup_move_row(1);
        else if (d == 3) setup_adjust(*row, -1);
        else if (d == 4) setup_adjust(*row, 1);
        else if (key == 'f' || key == 'F') setup_adjust(MENU_SPEED, 1);
        else if (is_confirm(key)) {
            if (*row == MENU_START) game_start(G.mode);
            else setup_adjust(*row, 1);
        } else if (is_back(key)) open_page(PAGE_MAIN);
        break;
    case PAGE_CAMPAIGN:
        if (d == 1 || d == 3) { *row = (*row + CAMPAIGN_STAGES - 1) % CAMPAIGN_STAGES; menu_sound(0.95f); }
        else if (d == 2 || d == 4) { *row = (*row + 1) % CAMPAIGN_STAGES; menu_sound(0.95f); }
        else if (is_confirm(key)) campaign_activate(*row);
        else if (is_back(key)) open_page(PAGE_MAIN);
        break;
    case PAGE_PUZZLES: {
        int n = puzzle_count(), cols = 6;
        if (n <= 0) { if (is_back(key) || is_confirm(key)) open_page(PAGE_MAIN); break; }
        if (d == 3) *row = (*row + n - 1) % n;
        else if (d == 4) *row = (*row + 1) % n;
        else if (d == 1) *row = *row - cols >= 0 ? *row - cols : *row;
        else if (d == 2) *row = *row + cols < n ? *row + cols : *row;
        else if (is_confirm(key)) { game_start_puzzle(*row); break; }
        else if (is_back(key)) { open_page(PAGE_MAIN); break; }
        if (d) menu_sound(0.95f);
        break;
    }
    case PAGE_RECORDS:
        if (is_back(key) || is_confirm(key)) open_page(PAGE_MAIN);
        break;
    default:
        G.page = PAGE_MAIN;
        break;
    }
}

static bool pause_row_enabled(int row)
{
    switch (row) {
    case PAUSE_HINT:
        return G.state == GS_PLAYING && game_is_human_turn() &&
               (G.profile.hints || G.kind == KIND_PUZZLE);
    case PAUSE_UNDO: return game_can_take_back() && G.kind != KIND_PUZZLE;
    case PAUSE_RESIGN:
        return G.mode != MODE_AI_AI && G.kind != KIND_PUZZLE &&
               G.state != GS_GAMEOVER;
    default: return true;
    }
}

static void pause_activate(int row)
{
    if (!pause_row_enabled(row)) {
        sound_play(SND_SELECT, 0.35f, 0.6f);
        return;
    }
    switch (row) {
    case PAUSE_RESUME: G.overlay = OV_NONE; menu_sound(0.9f); break;
    case PAUSE_HINT: G.overlay = OV_NONE; request_hint(); break;
    case PAUSE_UNDO: G.overlay = OV_NONE; take_back(); break;
    case PAUSE_SETTINGS: G.overlay = OV_SETTINGS; G.overlay_row = 0; menu_sound(1.1f); break;
    case PAUSE_HELP: G.overlay = OV_HELP; G.help_page = 0; menu_sound(1.1f); break;
    case PAUSE_RESIGN:
    case PAUSE_LEAVE:
        G.overlay = OV_CONFIRM;
        G.confirm_action = row;
        G.overlay_row = 1;   /* default to "no" */
        menu_sound(1.0f);
        break;
    case PAUSE_QUIT: G.quit = true; break;
    default: break;
    }
}

static void settings_adjust(int row, int dir)
{
    Profile *p = &G.profile;
    switch (row) {
    case SET_MUSIC_VOL:
        p->music_vol = p->music_vol + dir < 0 ? 0 : p->music_vol + dir > 10 ? 10 : p->music_vol + dir;
        break;
    case SET_SFX_VOL:
        p->sfx_vol = p->sfx_vol + dir < 0 ? 0 : p->sfx_vol + dir > 10 ? 10 : p->sfx_vol + dir;
        break;
    case SET_BATTLES: G.fast_anim = !G.fast_anim; p->fast_anim = G.fast_anim; break;
    case SET_LEGAL: p->show_legal = !p->show_legal; break;
    case SET_COORDS: p->show_coords = !p->show_coords; break;
    case SET_SHAKE: p->shake = !p->shake; break;
    case SET_PARTICLES: p->particles = !p->particles; break;
    case SET_HINTS: p->hints = !p->hints; break;
    default: return;
    }
    sound_set_volumes(p->music_vol, p->sfx_vol);
    G.profile_dirty = true;
    sound_play(SND_SELECT, 0.5f, 1.0f + 0.04f * (float)dir);
}

static void confirm_choose(bool yes)
{
    int action = G.confirm_action;
    G.overlay = OV_NONE;
    if (!yes) { G.overlay = OV_PAUSE; G.overlay_row = action; menu_sound(0.85f); return; }
    if (action == PAUSE_RESIGN) resign_now(resigner_side());
    else if (action == PAUSE_LEAVE) game_reset_to_title();
}

static void overlay_key(int key)
{
    int d = dir_of(key);
    switch (G.overlay) {
    case OV_PAUSE:
        if (d == 1) { G.overlay_row = (G.overlay_row + PAUSE_COUNT - 1) % PAUSE_COUNT; menu_sound(0.95f); }
        else if (d == 2) { G.overlay_row = (G.overlay_row + 1) % PAUSE_COUNT; menu_sound(0.95f); }
        else if (is_confirm(key)) pause_activate(G.overlay_row);
        else if (is_back(key) || key == 'p' || key == 'P') { G.overlay = OV_NONE; menu_sound(0.85f); }
        else if (key == 'h' || key == 'H') pause_activate(PAUSE_HINT);
        else if (key == 'u' || key == 'U') pause_activate(PAUSE_UNDO);
        break;
    case OV_SETTINGS:
        if (d == 1) { G.overlay_row = (G.overlay_row + SET_COUNT - 1) % SET_COUNT; menu_sound(0.95f); }
        else if (d == 2) { G.overlay_row = (G.overlay_row + 1) % SET_COUNT; menu_sound(0.95f); }
        else if (d == 3) settings_adjust(G.overlay_row, -1);
        else if (d == 4) settings_adjust(G.overlay_row, 1);
        else if (is_confirm(key)) {
            if (G.overlay_row == SET_BACK) close_overlay();
            else settings_adjust(G.overlay_row, 1);
        } else if (is_back(key)) close_overlay();
        break;
    case OV_HELP:
        if (d == 3 || d == 1) { if (G.help_page > 0) { G.help_page--; menu_sound(0.9f); } }
        else if (d == 4 || d == 2 || is_confirm(key)) {
            if (G.help_page < 3) { G.help_page++; menu_sound(1.0f); }
            else if (is_confirm(key)) close_overlay();
        } else if (is_back(key) || key == KEY_F1 || key == '?') close_overlay();
        break;
    case OV_CONFIRM:
        if (key == 'y' || key == 'Y') confirm_choose(true);
        else if (key == 'n' || key == 'N' || is_back(key)) confirm_choose(false);
        else if (d == 3 || d == 4 || d == 1 || d == 2) { G.overlay_row ^= 1; menu_sound(0.95f); }
        else if (is_confirm(key)) confirm_choose(G.overlay_row == 0);
        break;
    default:
        G.overlay = OV_NONE;
        break;
    }
}

/* ---------- keyboard ---------- */

void game_handle_key(int key)
{
    G.idle_t = 0;
    if (key == 'q' || key == 'Q') {
        G.quit = true;
        return;
    }
    if (G.kind == KIND_DEMO && G.state != GS_TITLE && G.state != GS_INTRO) {
        game_reset_to_title();   /* any key ends the demonstration */
        return;
    }
    if (G.overlay != OV_NONE) {
        overlay_key(key);
        return;
    }
    if (key != 'r' && key != 'R' && key != 'n' && key != 'N' &&
        (G.resign_arm > 0 || G.leave_arm > 0)) {
        G.resign_arm = G.leave_arm = 0;
        if (G.state == GS_PLAYING)
            set_turn_status();
    }
    if (key == 'm' || key == 'M') {
        toggle_music();
        return;
    }
    if (G.state == GS_INTRO) {
        game_reset_to_title();   /* any key skips the intro */
        return;
    }
    if (key == KEY_F1 || key == '?') {
        open_overlay(OV_HELP);
        return;
    }
    if (G.state == GS_TITLE) {
        title_key(key);
        return;
    }
    if (key == 'p' || key == 'P') {
        open_overlay(OV_PAUSE);
        return;
    }
    if (G.state == GS_GAMEOVER) {
        /* absorb the key mash that ended the game (e.g. a held R resign
         * chaining straight into a rematch) until the banner has landed */
        if (G.over_t < 0.6f) return;
        if (key == KEY_ENTER || key == ' ' || key == 'n' || key == 'N')
            game_reset_to_title();
        else if (key == 'r' || key == 'R') {
            if (G.kind == KIND_CAMPAIGN) game_start_campaign(G.campaign_stage);
            else if (G.kind == KIND_PUZZLE) game_start_puzzle(G.puzzle_index);
            else game_start(G.mode);   /* rematch */
        } else if ((key == 'c' || key == 'C') && G.kind == KIND_CAMPAIGN &&
                   G.winner_side == game_human_side() &&
                   G.campaign_stage + 1 < CAMPAIGN_STAGES)
            game_start_campaign(G.campaign_stage + 1);
        else if ((key == 'c' || key == 'C') && G.kind == KIND_PUZZLE &&
                 G.puzzle_index + 1 < puzzle_count())
            game_start_puzzle(G.puzzle_index + 1);
        else if (key == 'v' || key == 'V' || key == KEY_ESC)
            G.over_hidden = !G.over_hidden;   /* look at the final position */
        else if (key == 'u' || key == 'U' || key == KEY_BACKSPACE)
            take_back();
        return;
    }
    if (G.state == GS_ANIMATING) {
        if (key == 's' || key == 'S' || key == KEY_ENTER || key == ' ')
            skip_animation();
        else if (key == KEY_ESC)
            open_overlay(OV_PAUSE);
        else if (key == 'f' || key == 'F')
            G.fast_anim = !G.fast_anim;
        return;
    }
    if (G.state == GS_PROMOTING) {
        if (key == KEY_LEFT || key == 'a' || key == 'A' ||
            key == KEY_UP || key == 'w' || key == 'W') {
            G.promo_cursor = (G.promo_cursor + 3) % 4;
            sound_play(SND_SELECT, 0.4f, 1.0f);
        } else if (key == KEY_RIGHT || key == 'd' || key == 'D' ||
                   key == KEY_DOWN || key == 's' || key == 'S') {
            G.promo_cursor = (G.promo_cursor + 1) % 4;
            sound_play(SND_SELECT, 0.4f, 1.0f);
        } else if (key == KEY_ENTER || key == ' ') {
            confirm_promotion();
        } else if (key >= '1' && key <= '4') {
            G.promo_cursor = key - '1';
            confirm_promotion();
        } else if (key == KEY_ESC) {
            G.state = GS_PLAYING;
            G.selected = -1;
            set_turn_status();
        }
        return;
    }
    if (key == KEY_ESC) {
        if (G.selected >= 0) {
            G.selected = -1;
            G.resign_arm = G.leave_arm = 0;
            set_turn_status();
        } else {
            open_overlay(OV_PAUSE);
        }
        return;
    }
    if (key == 'f' || key == 'F') {
        G.fast_anim = !G.fast_anim;
        G.profile.fast_anim = G.fast_anim;
        G.profile_dirty = true;
        game_toast(G.fast_anim ? "Fast battles" : "Full battles");
        return;
    }
    if (key == 'n' || key == 'N') {
        leave_key();
        return;
    }
    if (key == 'r' || key == 'R') {
        resign_key();
        return;
    }
    if (key == 'h' || key == 'H') {
        request_hint();
        return;
    }
    if (key == 'u' || key == 'U' || key == KEY_BACKSPACE) {
        if (G.kind != KIND_PUZZLE) take_back();
        return;
    }
    if (!game_is_human_turn() || G.puzzle_revert_t > 0) return;

    if (key == KEY_LEFT || key == 'a' || key == 'A') move_cursor(-1, 0);
    else if (key == KEY_RIGHT || key == 'd' || key == 'D') move_cursor(1, 0);
    else if (key == KEY_UP || key == 'w' || key == 'W') move_cursor(0, 1);
    else if (key == KEY_DOWN || key == 's' || key == 'S' ||
             key == 'x' || key == 'X') move_cursor(0, -1);
    else if (key == KEY_ENTER || key == ' ')
        activate_square(G.cursor);
}

/* ---------- mouse ---------- */

static int drag_from = -1;

static void hit_activate(int hit)
{
    bool in_game = G.state != GS_TITLE && G.state != GS_INTRO;
    if (hit >= HIT_MAIN && hit < HIT_MAIN + MAIN_COUNT) {
        G.page_row[PAGE_MAIN] = hit - HIT_MAIN;
        main_activate(hit - HIT_MAIN);
    } else if (hit >= HIT_SETUP_LEFT && hit < HIT_SETUP_LEFT + MENU_COUNT) {
        int row = hit - HIT_SETUP_LEFT;
        if (setup_row_enabled(row)) { G.page_row[PAGE_SETUP] = row; setup_adjust(row, -1); }
    } else if (hit >= HIT_SETUP && hit < HIT_SETUP + MENU_COUNT) {
        int row = hit - HIT_SETUP;
        if (!setup_row_enabled(row)) return;
        G.page_row[PAGE_SETUP] = row;
        if (row == MENU_START) game_start(G.mode);
        else setup_adjust(row, 1);
    } else if (hit >= HIT_PAUSE && hit < HIT_PAUSE + PAUSE_COUNT) {
        G.overlay_row = hit - HIT_PAUSE;
        pause_activate(hit - HIT_PAUSE);
    } else if (hit >= HIT_SETTINGS_LEFT && hit < HIT_SETTINGS_LEFT + SET_COUNT) {
        G.overlay_row = hit - HIT_SETTINGS_LEFT;
        settings_adjust(G.overlay_row, -1);
    } else if (hit >= HIT_SETTINGS && hit < HIT_SETTINGS + SET_COUNT) {
        G.overlay_row = hit - HIT_SETTINGS;
        if (G.overlay_row == SET_BACK) close_overlay();
        else settings_adjust(G.overlay_row, 1);
    } else if (hit >= HIT_CAMPAIGN && hit < HIT_CAMPAIGN + CAMPAIGN_STAGES) {
        int stage = hit - HIT_CAMPAIGN;
        if (G.page_row[PAGE_CAMPAIGN] == stage) campaign_activate(stage);
        else { G.page_row[PAGE_CAMPAIGN] = stage; menu_sound(0.95f); }
    } else if (hit >= HIT_PUZZLE && hit < HIT_PUZZLE + PUZZLE_MAX) {
        G.page_row[PAGE_PUZZLES] = hit - HIT_PUZZLE;
        game_start_puzzle(hit - HIT_PUZZLE);
    } else if (hit >= HIT_PROMO && hit < HIT_PROMO + 4) {
        G.promo_cursor = hit - HIT_PROMO;
        confirm_promotion();
    } else {
        switch (hit) {
        case HIT_BACK:
            if (G.overlay != OV_NONE) close_overlay();
            else if (!in_game) open_page(PAGE_MAIN);
            break;
        case HIT_HELP_NEXT: overlay_key(KEY_RIGHT); break;
        case HIT_HELP_PREV: overlay_key(KEY_LEFT); break;
        case HIT_CONFIRM_YES: confirm_choose(true); break;
        case HIT_CONFIRM_NO: confirm_choose(false); break;
        case HIT_GAMEOVER_MENU: game_handle_key(KEY_ENTER); break;
        case HIT_GAMEOVER_AGAIN: game_handle_key('r'); break;
        case HIT_GAMEOVER_VIEW: game_handle_key('v'); break;
        case HIT_GAMEOVER_UNDO: game_handle_key('u'); break;
        case HIT_GAMEOVER_NEXT: game_handle_key('c'); break;
        case HIT_HUD_MENU: open_overlay(OV_PAUSE); break;
        case HIT_HUD_HINT: request_hint(); break;
        case HIT_HUD_UNDO: if (G.kind != KIND_PUZZLE) take_back(); break;
        default: break;
        }
    }
}

static void hover_hit(int hit)
{
    if (hit >= HIT_MAIN && hit < HIT_MAIN + MAIN_COUNT)
        G.page_row[PAGE_MAIN] = hit - HIT_MAIN;
    else if (hit >= HIT_SETUP && hit < HIT_SETUP + MENU_COUNT && setup_row_enabled(hit - HIT_SETUP))
        G.page_row[PAGE_SETUP] = hit - HIT_SETUP;
    else if (hit >= HIT_SETUP_LEFT && hit < HIT_SETUP_LEFT + MENU_COUNT &&
             setup_row_enabled(hit - HIT_SETUP_LEFT))
        G.page_row[PAGE_SETUP] = hit - HIT_SETUP_LEFT;
    else if (hit >= HIT_PAUSE && hit < HIT_PAUSE + PAUSE_COUNT)
        G.overlay_row = hit - HIT_PAUSE;
    else if (hit >= HIT_SETTINGS && hit < HIT_SETTINGS + SET_COUNT)
        G.overlay_row = hit - HIT_SETTINGS;
    else if (hit >= HIT_SETTINGS_LEFT && hit < HIT_SETTINGS_LEFT + SET_COUNT)
        G.overlay_row = hit - HIT_SETTINGS_LEFT;
    else if (hit >= HIT_PUZZLE && hit < HIT_PUZZLE + PUZZLE_MAX)
        G.page_row[PAGE_PUZZLES] = hit - HIT_PUZZLE;
    else if (hit >= HIT_PROMO && hit < HIT_PROMO + 4)
        G.promo_cursor = hit - HIT_PROMO;
    else if (hit == HIT_CONFIRM_YES) G.overlay_row = 0;
    else if (hit == HIT_CONFIRM_NO) G.overlay_row = 1;
}

void game_handle_mouse(int action, int x, int y)
{
    G.mouse_x = x;
    G.mouse_y = y;
    G.mouse_seen = true;
    G.idle_t = 0;
    if (G.kind == KIND_DEMO && G.state != GS_TITLE && G.state != GS_INTRO) {
        if (action == MOUSE_PRESS) game_reset_to_title();
        return;
    }
    int hit = render_hit_test(x, y);
    G.hover_hit = hit;
    bool board_live = G.overlay == OV_NONE && G.state == GS_PLAYING &&
                      game_is_human_turn() && G.hint_ply != -2;
    int sq = board_live ? render_pick_square(x, y) : -1;

    if (action == MOUSE_WHEEL_UP || action == MOUSE_WHEEL_DOWN) {
        int key = action == MOUSE_WHEEL_UP ? KEY_UP : KEY_DOWN;
        if (G.overlay != OV_NONE || G.state == GS_TITLE) game_handle_key(key);
        return;
    }
    if (action == MOUSE_MOVE) {
        if (hit) hover_hit(hit);
        G.hover_sq = sq;
        if (sq >= 0 && sq != G.cursor && !hit) G.cursor = sq;
        return;
    }
    if (action == MOUSE_RELEASE) {
        if (board_live && drag_from >= 0 && sq >= 0 && sq != drag_from &&
            G.selected == drag_from && is_legal_target(drag_from, sq))
            activate_square(sq);
        drag_from = -1;
        return;
    }
    /* press */
    if (hit) {
        hit_activate(hit);
        return;
    }
    if (G.overlay != OV_NONE) return;
    if (G.state == GS_INTRO) { game_reset_to_title(); return; }
    if (G.state == GS_ANIMATING) { skip_animation(); return; }
    if (G.state == GS_GAMEOVER && G.over_hidden) { G.over_hidden = false; return; }
    if (!board_live) return;
    if (sq < 0) {
        if (G.selected >= 0) {
            G.selected = -1;
            set_turn_status();
        }
        return;
    }
    bool was_selected = G.selected == sq;
    if (G.selected >= 0 && sq != G.selected && is_legal_target(G.selected, sq)) {
        activate_square(sq);
        drag_from = -1;
        return;
    }
    if (piece_color(G.board[sq]) == G.side) {
        if (was_selected) {
            drag_from = sq;   /* a second press may start a drag or deselect */
            activate_square(sq);
            if (G.selected < 0) drag_from = -1;
            return;
        }
        G.selected = -1;
        activate_square(sq);
        drag_from = sq;
        return;
    }
    activate_square(sq);
}

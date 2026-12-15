/* rules.c - deals, legality, moves and hints for every variant. */
#include "rules.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#define NONE 255u

/* ------------------------------------------------------------ names */

static const char *const NAMES[V_COUNT] = {
    "Klondike", "Klondike", "Spider", "Spider", "Spider",
    "FreeCell", "Pyramid", "TriPeaks"
};
static const char *const DETAILS[V_COUNT] = {
    "Draw one", "Draw three", "One suit", "Two suits", "Four suits",
    "Four cells", "Pairs of 13", "Up or down"
};
static const char *const BLURBS[V_COUNT] = {
    "Build four suits up from the ace. Turn one card at a time.",
    "The classic, harder: three cards turn at once.",
    "Two decks, ten columns. Gather runs from king to ace.",
    "Spider with hearts mixed in: runs must match suit to go home.",
    "The hardest Spider: four suits, only matching runs move.",
    "Every card is dealt face up. Four cells to juggle with.",
    "Clear the pyramid by pairing cards that add up to 13.",
    "Clear three peaks by playing one rank up or down."
};
static const char *const KEYS[V_COUNT] = {
    "klondike1", "klondike3", "spider1", "spider2", "spider4",
    "freecell", "pyramid", "tripeaks"
};

const char *variant_name(Variant v) { return (unsigned)v < V_COUNT ? NAMES[v] : "?"; }
const char *variant_detail(Variant v) { return (unsigned)v < V_COUNT ? DETAILS[v] : "?"; }
const char *variant_blurb(Variant v) { return (unsigned)v < V_COUNT ? BLURBS[v] : ""; }
const char *variant_key(Variant v) { return (unsigned)v < V_COUNT ? KEYS[v] : "?"; }

static bool is_klondike(const Game *g) { return g->variant <= V_KLONDIKE3; }
static bool is_spider(const Game *g) { return g->variant >= V_SPIDER1 && g->variant <= V_SPIDER4; }
static bool is_freecell(const Game *g) { return g->variant == V_FREECELL; }
static bool is_pyramid(const Game *g) { return g->variant == V_PYRAMID; }
static bool is_peaks(const Game *g) { return g->variant == V_TRIPEAKS; }

/* ------------------------------------------------------------ rng */

uint64_t rng_next(uint64_t *state)
{
    uint64_t z = (*state += 0x9E3779B97F4A7C15ull);
    z = (z ^ (z >> 30)) * 0xBF58476D1CE4E5B9ull;
    z = (z ^ (z >> 27)) * 0x94D049BB133111EBull;
    return z ^ (z >> 31);
}

/* ------------------------------------------------------------ queries */

int game_card_face(const Game *g, int id)
{
    return id >= 0 && id < g->ncards ? g->face[id] : 0;
}

static int rank_of(const Game *g, int id) { return face_rank(g->face[id]); }
static int suit_of(const Game *g, int id) { return face_suit(g->face[id]); }
static bool red_of(const Game *g, int id) { return face_red(g->face[id]); }

int game_top(const Game *g, int pile)
{
    if (pile < 0 || pile >= g->npiles) return -1;
    const Pile *p = &g->p[pile];
    return p->n ? p->c[p->n - 1] : -1;
}

bool game_face_up(const Game *g, int pile, int idx)
{
    const Pile *p = &g->p[pile];
    return idx >= p->down && idx < p->n;
}

bool game_slot_free(const Game *g, int pile)
{
    const Pile *p = &g->p[pile];
    if (p->kind != PK_SLOT) return true;
    for (int i = g->slot0; i < g->slot0 + g->nslot; i++) {
        const Pile *q = &g->p[i];
        if (q->n && q->row == p->row + 1 && (q->x + 1 == p->x || q->x == p->x + 1))
            return false;
    }
    return true;
}

int game_cards_home(const Game *g)
{
    int home = 0;
    if (is_pyramid(g) || is_peaks(g)) {
        for (int i = 0; i < g->nslot; i++) home += g->p[g->slot0 + i].n == 0;
        return home;
    }
    for (int i = 0; i < g->nfound; i++) home += g->p[g->found0 + i].n;
    return home;
}

bool game_won(const Game *g)
{
    if (is_pyramid(g) || is_peaks(g)) {
        for (int i = 0; i < g->nslot; i++)
            if (g->p[g->slot0 + i].n) return false;
        return true;
    }
    int home = 0;
    for (int i = 0; i < g->nfound; i++) home += g->p[g->found0 + i].n;
    return home == g->ncards;
}

/* ------------------------------------------------------------ deal */

static void add_pile(Game *g, PileKind kind)
{
    Pile *p = &g->p[g->npiles++];
    memset(p, 0, sizeof *p);
    p->kind = (uint8_t)kind;
}

static void push(Pile *p, uint8_t id) { p->c[p->n++] = id; }

static void setup_piles(Game *g)
{
    g->stock = g->waste = g->found0 = g->tab0 = g->cell0 = g->slot0 = NONE;
    g->nfound = g->ntab = g->ncell = g->nslot = 0;
    g->npiles = 0;
    switch (g->variant) {
    case V_KLONDIKE1: case V_KLONDIKE3:
        g->stock = g->npiles; add_pile(g, PK_STOCK);
        g->waste = g->npiles; add_pile(g, PK_WASTE);
        g->found0 = g->npiles; g->nfound = 4;
        for (int i = 0; i < 4; i++) add_pile(g, PK_FOUND);
        g->tab0 = g->npiles; g->ntab = 7;
        for (int i = 0; i < 7; i++) add_pile(g, PK_TABLEAU);
        break;
    case V_SPIDER1: case V_SPIDER2: case V_SPIDER4:
        g->stock = g->npiles; add_pile(g, PK_STOCK);
        g->found0 = g->npiles; g->nfound = 8;
        for (int i = 0; i < 8; i++) add_pile(g, PK_FOUND);
        g->tab0 = g->npiles; g->ntab = 10;
        for (int i = 0; i < 10; i++) add_pile(g, PK_TABLEAU);
        break;
    case V_FREECELL:
        g->cell0 = g->npiles; g->ncell = 4;
        for (int i = 0; i < 4; i++) add_pile(g, PK_CELL);
        g->found0 = g->npiles; g->nfound = 4;
        for (int i = 0; i < 4; i++) add_pile(g, PK_FOUND);
        g->tab0 = g->npiles; g->ntab = 8;
        for (int i = 0; i < 8; i++) add_pile(g, PK_TABLEAU);
        break;
    case V_PYRAMID:
        g->stock = g->npiles; add_pile(g, PK_STOCK);
        g->waste = g->npiles; add_pile(g, PK_WASTE);
        g->found0 = g->npiles; g->nfound = 1; add_pile(g, PK_FOUND);
        g->slot0 = g->npiles; g->nslot = 28;
        for (int r = 0; r < 7; r++)
            for (int i = 0; i <= r; i++) {
                add_pile(g, PK_SLOT);
                g->p[g->npiles - 1].row = (uint8_t)r;
                g->p[g->npiles - 1].x = (uint8_t)(6 - r + 2 * i);
            }
        break;
    case V_TRIPEAKS: {
        static const uint8_t r0[] = {3, 9, 15};
        static const uint8_t r1[] = {2, 4, 8, 10, 14, 16};
        g->stock = g->npiles; add_pile(g, PK_STOCK);
        g->waste = g->npiles; add_pile(g, PK_WASTE);
        g->slot0 = g->npiles; g->nslot = 28;
        for (int i = 0; i < 3; i++) { add_pile(g, PK_SLOT); g->p[g->npiles - 1].row = 0; g->p[g->npiles - 1].x = r0[i]; }
        for (int i = 0; i < 6; i++) { add_pile(g, PK_SLOT); g->p[g->npiles - 1].row = 1; g->p[g->npiles - 1].x = r1[i]; }
        for (int i = 0; i < 9; i++) { add_pile(g, PK_SLOT); g->p[g->npiles - 1].row = 2; g->p[g->npiles - 1].x = (uint8_t)(1 + 2 * i); }
        for (int i = 0; i < 10; i++) { add_pile(g, PK_SLOT); g->p[g->npiles - 1].row = 3; g->p[g->npiles - 1].x = (uint8_t)(2 * i); }
        break;
    }
    default:
        break;
    }
}

void game_deal(Game *g, Variant v, uint32_t seed)
{
    uint8_t order[MAX_CARDS];
    uint64_t rs = 0x5EEDC0DEull ^ ((uint64_t)seed << 17) ^ (uint64_t)v * 0x1000193ull;

    memset(g, 0, sizeof *g);
    g->variant = (uint8_t)((unsigned)v < V_COUNT ? v : V_KLONDIKE1);
    g->seed = seed;
    g->ncards = is_spider(g) ? 104 : 52;
    for (int id = 0; id < g->ncards; id++) {
        int rank = id % 13, set = id / 13;
        int suit;
        switch (g->variant) {
        case V_SPIDER1: suit = 0; break;
        case V_SPIDER2: suit = set % 2; break;   /* spades and hearts */
        default: suit = set % 4; break;
        }
        g->face[id] = (uint8_t)(suit * 13 + rank);
        order[id] = (uint8_t)id;
    }
    for (int i = g->ncards - 1; i > 0; i--) {
        int j = (int)(rng_next(&rs) % (uint64_t)(i + 1));
        uint8_t t = order[i]; order[i] = order[j]; order[j] = t;
    }
    setup_piles(g);

    int k = 0;
    switch (g->variant) {
    case V_KLONDIKE1: case V_KLONDIKE3:
        for (int col = 0; col < 7; col++) {
            Pile *p = &g->p[g->tab0 + col];
            for (int r = 0; r <= col; r++) push(p, order[k++]);
            p->down = (uint8_t)col;
        }
        break;
    case V_SPIDER1: case V_SPIDER2: case V_SPIDER4:
        for (int col = 0; col < 10; col++) {
            Pile *p = &g->p[g->tab0 + col];
            int n = col < 4 ? 6 : 5;
            for (int r = 0; r < n; r++) push(p, order[k++]);
            p->down = (uint8_t)(n - 1);
        }
        g->score = 500;
        break;
    case V_FREECELL:
        for (int i = 0; i < 52; i++) push(&g->p[g->tab0 + i % 8], order[k++]);
        break;
    case V_PYRAMID:
        for (int i = 0; i < 28; i++) push(&g->p[g->slot0 + i], order[k++]);
        break;
    case V_TRIPEAKS:
        for (int i = 0; i < 28; i++) {
            Pile *p = &g->p[g->slot0 + i];
            push(p, order[k++]);
            p->down = p->row < 3 ? 1 : 0;
        }
        break;
    default:
        break;
    }
    if (g->stock != NONE) {
        Pile *s = &g->p[g->stock];
        while (k < g->ncards) push(s, order[k++]);
        s->down = s->n;
    }
    if (is_peaks(g)) {           /* the first card starts the waste */
        Pile *s = &g->p[g->stock], *w = &g->p[g->waste];
        push(w, s->c[--s->n]);
        s->down = s->n;
        w->down = 0;
    }
}

/* ------------------------------------------------------------ legality */

static bool run_ok(const Game *g, const Pile *p, int idx)
{
    for (int i = idx; i + 1 < p->n; i++) {
        int a = p->c[i], b = p->c[i + 1];
        if (rank_of(g, a) != rank_of(g, b) + 1) return false;
        if (is_spider(g)) {
            if (suit_of(g, a) != suit_of(g, b)) return false;
        } else if (red_of(g, a) == red_of(g, b)) {
            return false;
        }
    }
    return true;
}

int game_move_capacity(const Game *g, int dst)
{
    if (!is_freecell(g)) return PILE_CAP;
    int cells = 0, empty = 0;
    for (int i = 0; i < g->ncell; i++) cells += g->p[g->cell0 + i].n == 0;
    for (int i = 0; i < g->ntab; i++) {
        int t = g->tab0 + i;
        if (t != dst && g->p[t].n == 0) empty++;
    }
    int cap = cells + 1;
    for (int i = 0; i < empty && cap < 64; i++) cap *= 2;
    return cap;
}

bool game_can_lift(const Game *g, int pile, int idx)
{
    if (pile < 0 || pile >= g->npiles) return false;
    const Pile *p = &g->p[pile];
    if (idx < 0 || idx >= p->n || idx < p->down) return false;
    switch (p->kind) {
    case PK_STOCK:
        return false;
    case PK_WASTE:
    case PK_CELL:
        return idx == p->n - 1;
    case PK_FOUND:
        return (is_klondike(g) || is_freecell(g)) && idx == p->n - 1;
    case PK_TABLEAU:
        if (!run_ok(g, p, idx)) return false;
        if (is_freecell(g) && p->n - idx > game_move_capacity(g, -1)) {
            /* the most any destination could take: an empty column halves it */
            return false;
        }
        return true;
    case PK_SLOT:
        if (is_peaks(g) || is_pyramid(g)) return idx == 0 && game_slot_free(g, pile);
        return false;
    default:
        return false;
    }
}

static int found_for(const Game *g, int id)
{
    int rank = rank_of(g, id), suit = suit_of(g, id);
    int empty = -1;
    for (int i = 0; i < g->nfound; i++) {
        int f = g->found0 + i;
        const Pile *p = &g->p[f];
        if (p->n == 0) {
            if (empty < 0) empty = f;
            continue;
        }
        int top = p->c[p->n - 1];
        if (suit_of(g, top) == suit && rank_of(g, top) == rank - 1) return f;
    }
    return rank == 1 ? empty : -1;
}

static bool full_run(const Game *g, const Pile *p, int idx)
{
    return p->n - idx == 13 && idx >= p->down && rank_of(g, p->c[idx]) == 13 && run_ok(g, p, idx);
}

bool game_can_move(const Game *g, int src, int idx, int dst)
{
    if (src == dst || dst < 0 || dst >= g->npiles) return false;
    if (!game_can_lift(g, src, idx)) return false;
    const Pile *s = &g->p[src], *d = &g->p[dst];
    int count = s->n - idx;
    int id = s->c[idx];
    int rank = rank_of(g, id);

    if (is_pyramid(g)) {
        if (d->kind == PK_FOUND) return rank == 13;
        if (rank == 13) return false;
        if (d->n == 0) return false;
        int other;
        if (d->kind == PK_SLOT) {
            if (!game_slot_free(g, dst)) return false;
            other = d->c[0];
        } else if (d->kind == PK_WASTE) {
            other = d->c[d->n - 1];
        } else {
            return false;
        }
        return rank + rank_of(g, other) == 13;
    }
    if (is_peaks(g)) {
        if (d->kind != PK_WASTE || s->kind != PK_SLOT || d->n == 0) return false;
        int diff = rank - rank_of(g, d->c[d->n - 1]);
        return diff == 1 || diff == -1 || diff == 12 || diff == -12;
    }
    switch (d->kind) {
    case PK_FOUND:
        if (is_spider(g)) return d->n == 0 && full_run(g, s, idx);
        if (count != 1 || s->kind == PK_FOUND) return false;
        if (d->n == 0) return rank == 1;
        {
            int top = d->c[d->n - 1];
            return suit_of(g, top) == suit_of(g, id) && rank_of(g, top) == rank - 1;
        }
    case PK_CELL:
        return is_freecell(g) && count == 1 && d->n == 0;
    case PK_TABLEAU:
        if (is_freecell(g) && count > game_move_capacity(g, dst)) return false;
        if (d->n == 0) return is_klondike(g) ? rank == 13 : true;
        {
            int top = d->c[d->n - 1];
            if (d->n <= d->down) return false;
            if (rank_of(g, top) != rank + 1) return false;
            return is_spider(g) ? true : red_of(g, top) != red_of(g, id);
        }
    default:
        return false;
    }
}

bool game_can_stock(const Game *g)
{
    if (g->stock == NONE) return false;
    const Pile *s = &g->p[g->stock];
    if (is_klondike(g)) return s->n > 0 || g->p[g->waste].n > 0;
    if (is_spider(g)) {
        if (s->n == 0) return false;
        for (int i = 0; i < g->ntab; i++)
            if (g->p[g->tab0 + i].n == 0) return false;
        return true;
    }
    if (is_pyramid(g)) return s->n > 0 || (g->p[g->waste].n > 0 && g->passes < 2);
    if (is_peaks(g)) return s->n > 0;
    return false;
}

/* ------------------------------------------------------------ change */

static void add_score(Game *g, int delta)
{
    g->score += delta;
    if (g->score < 0) g->score = 0;
}

static void flip_exposed(Game *g, int pile)
{
    Pile *p = &g->p[pile];
    if (p->kind == PK_TABLEAU && p->n > 0 && p->down >= p->n) {
        p->down = (uint8_t)(p->n - 1);
        if (is_klondike(g)) add_score(g, 5);
    }
    if (p->down > p->n) p->down = p->n;
}

static void flip_free_slots(Game *g)
{
    for (int i = 0; i < g->nslot; i++) {
        int s = g->slot0 + i;
        Pile *p = &g->p[s];
        if (p->n && p->down && game_slot_free(g, s)) p->down = 0;
    }
}

static void do_stock(Game *g)
{
    Pile *s = &g->p[g->stock];
    if (is_spider(g)) {
        for (int i = 0; i < g->ntab && s->n; i++) {
            Pile *t = &g->p[g->tab0 + i];
            push(t, s->c[--s->n]);
        }
        s->down = s->n;
        add_score(g, -1);
        return;
    }
    Pile *w = &g->p[g->waste];
    if (s->n > 0) {
        int k = g->variant == V_KLONDIKE3 ? 3 : 1;
        int dealt = 0;
        while (dealt < k && s->n) { push(w, s->c[--s->n]); dealt++; }
        s->down = s->n;
        w->down = 0;
        g->fan = (uint8_t)dealt;
        if (is_peaks(g)) g->chain = 0;
        return;
    }
    while (w->n) push(s, w->c[--w->n]);
    s->down = s->n;
    w->down = 0;
    g->fan = 0;
    g->passes++;
    if (g->variant == V_KLONDIKE1) add_score(g, -100);
    else if (g->variant == V_KLONDIKE3 && g->passes > 3) add_score(g, -20);
}

bool game_apply(Game *g, Move m)
{
    if (m.kind == MV_STOCK) {
        if (!game_can_stock(g)) return false;
        do_stock(g);
        g->moves++;
        return true;
    }
    if (m.kind != MV_MOVE || !game_can_move(g, m.src, m.idx, m.dst)) return false;
    Pile *s = &g->p[m.src], *d = &g->p[m.dst];
    int src_kind = s->kind, dst_kind = d->kind;

    if (is_pyramid(g)) {
        Pile *f = &g->p[g->found0];
        if (dst_kind == PK_FOUND) {
            push(f, s->c[--s->n]);
            add_score(g, 5);
        } else {
            uint8_t a = s->c[m.idx];
            uint8_t b = d->c[d->n - 1];
            s->n = (uint8_t)m.idx;
            d->n--;
            push(f, b);
            push(f, a);
            add_score(g, 10);
        }
        if (s->down > s->n) s->down = s->n;
        if (d->down > d->n) d->down = d->n;
        if (game_won(g)) add_score(g, 250);
        g->moves++;
        return true;
    }

    int count = s->n - m.idx;
    for (int i = 0; i < count; i++) push(d, s->c[m.idx + i]);
    s->n = (uint8_t)m.idx;
    if (dst_kind == PK_FOUND && d->down > 0) d->down = 0;
    flip_exposed(g, m.src);

    if (src_kind == PK_WASTE) {
        g->fan = g->fan > 1 ? (uint8_t)(g->fan - 1) : (uint8_t)(s->n ? 1 : 0);
    }
    if (is_klondike(g)) {
        if (dst_kind == PK_FOUND) add_score(g, 10);
        else if (src_kind == PK_WASTE) add_score(g, 5);
        else if (src_kind == PK_FOUND) add_score(g, -15);
    } else if (is_spider(g)) {
        if (dst_kind == PK_FOUND) add_score(g, 100);
        else add_score(g, -1);
    } else if (is_freecell(g)) {
        if (dst_kind == PK_FOUND) add_score(g, 10);
    } else if (is_peaks(g)) {
        g->chain++;
        add_score(g, 10 * g->chain);
        flip_free_slots(g);
        /* clearing a peak top */
        for (int i = 0; i < 3; i++)
            if (m.src == g->slot0 + i) add_score(g, game_won(g) ? 500 : 150);
    }
    if (!(is_spider(g) && dst_kind == PK_FOUND)) g->moves++;
    return true;
}

static bool safe_home(const Game *g, int id)
{
    int rank = rank_of(g, id);
    if (rank <= 2) return true;
    int best[4] = {0, 0, 0, 0};
    for (int i = 0; i < g->nfound; i++) {
        const Pile *p = &g->p[g->found0 + i];
        if (p->n) {
            int top = p->c[p->n - 1];
            int s = suit_of(g, top);
            if (rank_of(g, top) > best[s]) best[s] = rank_of(g, top);
        }
    }
    bool red = red_of(g, id);
    for (int s = 0; s < 4; s++) {
        bool sred = s == 1 || s == 2;
        if (sred != red && best[s] < rank - 1) return false;
    }
    return true;
}

bool game_can_finish(const Game *g)
{
    if (!is_klondike(g) || game_won(g)) return false;
    if (g->p[g->stock].n || g->p[g->waste].n) return false;
    for (int i = 0; i < g->ntab; i++)
        if (g->p[g->tab0 + i].down) return false;
    return true;
}

bool game_next_auto(const Game *g, bool auto_play, Move *m)
{
    if (is_spider(g)) {
        for (int i = 0; i < g->ntab; i++) {
            int t = g->tab0 + i;
            const Pile *p = &g->p[t];
            if (p->n >= 13 && full_run(g, p, p->n - 13)) {
                for (int f = 0; f < g->nfound; f++) {
                    if (g->p[g->found0 + f].n == 0) {
                        *m = (Move){MV_MOVE, (uint8_t)t, (uint8_t)(p->n - 13),
                                    (uint8_t)(g->found0 + f)};
                        return true;
                    }
                }
            }
        }
        return false;
    }
    if (!is_klondike(g) && !is_freecell(g)) return false;
    bool finish = game_can_finish(g);
    if (!auto_play && !finish) return false;
    /* lowest rank first, so a finish sweeps up evenly */
    int best_rank = 99;
    Move best = {0};
    int srcs[16], ns = 0;
    if (g->waste != NONE) srcs[ns++] = g->waste;
    for (int i = 0; i < g->ncell; i++) srcs[ns++] = g->cell0 + i;
    for (int i = 0; i < g->ntab; i++) srcs[ns++] = g->tab0 + i;
    for (int i = 0; i < ns; i++) {
        int top = game_top(g, srcs[i]);
        if (top < 0) continue;
        const Pile *p = &g->p[srcs[i]];
        if (p->n <= p->down) continue;
        int f = found_for(g, top);
        if (f < 0) continue;
        if (!finish && !safe_home(g, top)) continue;
        if (rank_of(g, top) < best_rank) {
            best_rank = rank_of(g, top);
            best = (Move){MV_MOVE, (uint8_t)srcs[i], (uint8_t)(p->n - 1), (uint8_t)f};
        }
    }
    if (best_rank == 99) return false;
    *m = best;
    return true;
}

/* ------------------------------------------------------------ search */

int game_list_moves(const Game *g, Move *out, int cap)
{
    int n = 0;
#define ADD(k, s, i, d) do { if (n < cap) out[n++] = (Move){(k), (uint8_t)(s), (uint8_t)(i), (uint8_t)(d)}; } while (0)
    for (int s = 0; s < g->npiles; s++) {
        const Pile *p = &g->p[s];
        for (int i = p->down; i < p->n; i++) {
            if (!game_can_lift(g, s, i)) continue;
            for (int d = 0; d < g->npiles; d++)
                if (game_can_move(g, s, i, d)) ADD(MV_MOVE, s, i, d);
        }
    }
    if (game_can_stock(g)) ADD(MV_STOCK, 0, 0, 0);
#undef ADD
    return n;
}

typedef struct Scored { Move m; int score; } Scored;

static int first_empty_tab(const Game *g)
{
    for (int i = 0; i < g->ntab; i++)
        if (g->p[g->tab0 + i].n == 0) return g->tab0 + i;
    return -1;
}

static int first_empty_cell(const Game *g)
{
    for (int i = 0; i < g->ncell; i++)
        if (g->p[g->cell0 + i].n == 0) return g->cell0 + i;
    return -1;
}

/* How useful a legal move is; <= 0 means pointless. */
static int score_move(const Game *g, Move m)
{
    if (m.kind == MV_STOCK) return 1;
    const Pile *s = &g->p[m.src], *d = &g->p[m.dst];
    int id = s->c[m.idx];
    int rank = rank_of(g, id);
    bool reveals = s->kind == PK_TABLEAU && m.idx > 0 && m.idx == s->down;
    bool empties = s->kind == PK_TABLEAU && m.idx == 0;

    /* one representative for "any empty column / cell / foundation" */
    if (d->kind == PK_TABLEAU && d->n == 0 && m.dst != first_empty_tab(g)) return 0;
    if (d->kind == PK_CELL && m.dst != first_empty_cell(g)) return 0;
    if (d->kind == PK_FOUND && d->n == 0 && !is_spider(g)) {
        for (int i = 0; i < g->nfound; i++) {
            int f = g->found0 + i;
            if (g->p[f].n == 0) { if (f != m.dst) return 0; break; }
        }
    }

    if (is_pyramid(g)) {
        int sc = 40;
        if (d->kind == PK_FOUND) return 60;
        if (s->kind == PK_SLOT) sc += 10 - s->row;
        if (d->kind == PK_SLOT) sc += 10 - d->row;
        return sc;
    }
    if (is_peaks(g)) {
        int sc = 40 + (3 - s->row) * 4;
        /* prefer a card whose neighbour keeps the chain going */
        for (int i = 0; i < g->nslot; i++) {
            int o = g->slot0 + i;
            if (o == m.src || !g->p[o].n || g->p[o].down || !game_slot_free(g, o)) continue;
            int dr = rank_of(g, g->p[o].c[0]) - rank;
            if (dr == 1 || dr == -1 || dr == 12 || dr == -12) { sc += 6; break; }
        }
        return sc;
    }
    if (d->kind == PK_FOUND) {
        int sc = is_spider(g) ? 100 : 60;
        if (reveals) sc += 30;
        if (s->kind == PK_FOUND) return 0;
        return sc - rank / 4;
    }
    if (s->kind == PK_FOUND) return 0;      /* taking back down: never a hint */

    if (is_klondike(g)) {
        if (s->kind == PK_WASTE) return d->n == 0 ? 25 : 30;
        if (reveals) return 50 + s->down * 2;
        if (empties) {
            if (rank == 13 && d->n == 0) return 0;
            return d->n ? 22 : 0;
        }
        if (m.idx > s->down) {
            /* splitting a run only helps if the card beneath can go home */
            int under = s->c[m.idx - 1];
            return found_for(g, under) >= 0 ? 28 : 0;
        }
        return 0;
    }
    if (is_freecell(g)) {
        if (s->kind == PK_CELL && d->kind == PK_CELL) return 0;
        if (s->kind == PK_CELL) return d->n == 0 ? 20 : 42;
        if (d->kind == PK_CELL) return 4 + (s->n > 1 ? 2 : 0);
        if (empties && d->n == 0) return 0;
        if (d->n == 0) return 12 + (s->n - m.idx);
        if (m.idx > 0) {
            /* Switching between two black fives, for instance, can expose
             * the particular five we need to send home. Keep the option. */
            int under = s->c[m.idx - 1];
            if (rank_of(g, under) == rank + 1 && red_of(g, under) != red_of(g, id))
                return found_for(g, under) >= 0 ? 28 : 2;
        }
        return 30 + (s->n - m.idx) + (empties ? 8 : 0);
    }
    /* spider */
    int count = s->n - m.idx;
    if (d->n == 0) {
        if (empties || (reveals == false && m.idx == s->down && s->down == 0)) return 0;
        if (m.idx > s->down) {
            int under = s->c[m.idx - 1];
            if (rank_of(g, under) == rank + 1 && suit_of(g, under) == suit_of(g, id)) return 0;
        }
        return reveals ? 30 : 6;
    }
    int top = d->c[d->n - 1];
    bool suited = suit_of(g, top) == suit_of(g, id);
    if (m.idx > s->down) {
        int under = s->c[m.idx - 1];
        if (rank_of(g, under) == rank + 1) {
            if (suit_of(g, under) == suit_of(g, id)) return 0;
            if (!suited) return 0;
        }
    }
    int sc = (suited ? 45 : 20) + count;
    if (reveals) sc += 30;
    if (empties) sc += 15;
    return sc;
}

/* ----------------------------------------------------- FreeCell search */

/* Keep a fixed frontier off the stack. Search limits are independent of
 * the clock. A failed search says nothing about whether the deal is lost. */
enum { FC_NODES = 12288, FC_SLOTS = 32768, FC_PILES = 16, FC_CARDS = 52 };
/* Each card starts at most one suffix, with up to eight column targets.
 * Each of the twelve exposed cards has at most one cell and one home. */
_Static_assert(MAX_MOVES >= FC_CARDS * 8 + 12 * 2, "FreeCell move buffer");
_Static_assert(FC_SLOTS > FC_NODES, "FreeCell hash table needs an empty slot");

typedef struct FcNode {
    uint8_t n[FC_PILES], cards[FC_CARDS];
    Move via;
    int parent, depth, priority;
} FcNode;
typedef struct FcSearch {
    FcNode node[FC_NODES];
    int heap[FC_NODES], open, used;
    bool retry;
    uint64_t seen[FC_SLOTS];
} FcSearch;

static void fc_pack(FcNode *v, const Game *g)
{
    int pos = 0;
    for (int i = 0; i < FC_PILES; i++) {
        v->n[i] = g->p[i].n;
        memcpy(v->cards + pos, g->p[i].c, v->n[i]);
        pos += v->n[i];
    }
}

static void fc_restore(Game *g, const FcNode *v)
{
    int pos = 0;
    for (int i = 0; i < FC_PILES; i++) {
        g->p[i].n = v->n[i];
        memcpy(g->p[i].c, v->cards + pos, v->n[i]);
        pos += v->n[i];
    }
}

/* A card rests on another card or on the base of a particular pile
 * kind. This makes swaps between empty cells or columns equivalent
 * without losing the actual pile numbers needed for the user's moves. */
static bool fc_new(FcSearch *s, const Game *g)
{
    uint8_t below[FC_CARDS];
    for (int i = 0; i < FC_PILES; i++) {
        const Pile *p = &g->p[i];
        for (int j = 0; j < p->n; j++)
            below[p->c[j]] = j ? p->c[j - 1] : (uint8_t)(FC_CARDS + p->kind);
    }
    uint64_t h = 1469598103934665603ull;
    for (int i = 0; i < FC_CARDS; i++) h = (h ^ below[i]) * 1099511628211ull;
    if (!h) h = 1;
    size_t k = h % FC_SLOTS;
    while (s->seen[k]) {
        if (s->seen[k] == h) return false;
        k = (k + 1) % FC_SLOTS;
    }
    s->seen[k] = h;
    return true;
}

/* Prefer cleared columns, usable runs and exposed low cards. Cards
 * covering the next foundation rank are the most expensive blockers. */
static int fc_priority(const Game *g)
{
    int home[4] = {0}, score = 0;
    for (int i = 0; i < g->nfound; i++) {
        int id = game_top(g, g->found0 + i);
        if (id >= 0) {
            home[suit_of(g, id)] = rank_of(g, id);
            score += 12 * rank_of(g, id);
        }
    }
    for (int i = 0; i < g->ncell; i++)
        if (!g->p[g->cell0 + i].n) score += 5;
    for (int i = 0; i < g->ntab; i++) {
        const Pile *p = &g->p[g->tab0 + i];
        if (!p->n) score += 14;
        for (int j = 0; j < p->n; j++) {
            int id = p->c[j], rank = rank_of(g, id);
            int away = rank - home[suit_of(g, id)];
            if (away <= 3) score -= (4 - away) * (p->n - j - 1);
            if (j > 0 && rank_of(g, p->c[j - 1]) == rank + 1 &&
                red_of(g, p->c[j - 1]) != red_of(g, id)) score += 4;
        }
    }
    return score;
}

static void fc_enqueue(FcSearch *s, const Game *g, int parent, Move via)
{
    int id = s->used++;
    FcNode *v = &s->node[id];
    fc_pack(v, g);
    v->parent = parent;
    v->via = via;
    v->depth = parent < 0 ? 0 : s->node[parent].depth + 1;
    v->priority = fc_priority(g) - (s->retry ? v->depth / 3 : 3 * v->depth);
    int k = s->open++;
    while (k && s->node[s->heap[(k - 1) / 2]].priority < v->priority) {
        s->heap[k] = s->heap[(k - 1) / 2];
        k = (k - 1) / 2;
    }
    s->heap[k] = id;
}

static int fc_pop(FcSearch *s)
{
    int id = s->heap[0], last = s->heap[--s->open];
    int k = 0;
    while (2 * k + 1 < s->open) {
        int child = 2 * k + 1;
        if (child + 1 < s->open &&
            s->node[s->heap[child + 1]].priority > s->node[s->heap[child]].priority)
            child++;
        if (s->node[last].priority >= s->node[s->heap[child]].priority) break;
        s->heap[k] = s->heap[child];
        k = child;
    }
    s->heap[k] = last;
    return id;
}

static bool fc_play(Game *g, Move move, FreeCellPlan *plan)
{
    if (plan) {
        if (plan->count == FREECELL_PLAN_CAP) return false;
        plan->positions[plan->count] = game_hash(g);
        plan->moves[plan->count++] = move;
    }
    return game_apply(g, move);
}

static bool fc_sweep(Game *g, FreeCellPlan *plan)
{
    Move m;
    while (game_next_auto(g, true, &m))
        if (!fc_play(g, m, plan)) return false;
    return true;
}

/* Replay from the caller's exact layout. The same plan works with
 * auto-play disabled or enabled and after undoing a move. */
static bool fc_replay(const Game *root, const FcSearch *s, int leaf, FreeCellPlan *plan)
{
    Move path[FREECELL_PLAN_CAP];
    int n = 0;
    for (int i = leaf; i > 0; i = s->node[i].parent) path[n++] = s->node[i].via;
    Game g = *root;
    if (!fc_sweep(&g, plan)) return false;
    while (n)
        if (!fc_play(&g, path[--n], plan) || !fc_sweep(&g, plan)) return false;
    return game_won(&g);
}

/* Walk only liftable suffixes and try a single representative of each
 * empty destination kind. Every candidate still uses the game's rules. */
static int fc_moves(const Game *g, Move *out)
{
    int n = 0, empty_cell = -1, empty_col = -1;
    for (int i = 0; i < FC_PILES; i++) {
        const Pile *p = &g->p[i];
        if (p->n) continue;
        if (p->kind == PK_CELL && empty_cell < 0) empty_cell = i;
        if (p->kind == PK_TABLEAU && empty_col < 0) empty_col = i;
    }
    for (int s = 0; s < FC_PILES; s++) {
        const Pile *p = &g->p[s];
        if (!p->n || p->kind == PK_FOUND) continue;
        int first = p->n - 1;
        while (first > 0 && game_can_lift(g, s, first - 1)) first--;
        for (int k = first; k < p->n; k++) {
            int id = p->c[k];
            Move m = {MV_MOVE, (uint8_t)s, (uint8_t)k, 0};
            if (k == p->n - 1) {
                if (empty_cell >= 0 && p->kind != PK_CELL) {
                    m.dst = (uint8_t)empty_cell;
                    out[n++] = m;
                }
                int home = found_for(g, id);
                if (home >= 0) {
                    m.dst = (uint8_t)home;
                    out[n++] = m;
                }
            }
            for (int d = g->tab0; d < g->npiles; d++) {
                if (d == s) continue;
                int top = game_top(g, d);
                if (top < 0) {
                    if (d != empty_col || (p->kind == PK_TABLEAU && !k)) continue;
                } else if (rank_of(g, top) != rank_of(g, id) + 1 ||
                           red_of(g, top) == red_of(g, id)) continue;
                m.dst = (uint8_t)d;
                out[n++] = m;
            }
        }
    }
    return n;
}

static bool fc_run(FcSearch *s, const Game *root, FreeCellPlan *plan)
{
    Game g = *root;
    if (!fc_sweep(&g, NULL)) return false;
    fc_new(s, &g);
    fc_enqueue(s, &g, -1, (Move){0});
    if (game_won(&g)) return fc_replay(root, s, 0, plan);
    while (s->open && s->used < FC_NODES) {
        int id = fc_pop(s);
        if (s->node[id].depth >= FREECELL_PLAN_CAP - FC_CARDS) continue;
        fc_restore(&g, &s->node[id]);
        Move moves[MAX_MOVES];
        int n = fc_moves(&g, moves);
        for (int i = 0; i < n && s->used < FC_NODES; i++) {
            Move m = moves[i];
            Game next = g;
            if (!game_apply(&next, m) || !fc_sweep(&next, NULL) || !fc_new(s, &next))
                continue;
            fc_enqueue(s, &next, id, m);
            if (game_won(&next)) return fc_replay(root, s, s->used - 1, plan);
        }
    }
    return false;
}

bool freecell_solve(const Game *g, FreeCellPlan *plan)
{
    if (!plan) return false;
    plan->count = 0;
    plan->missed = 0;
    if (!g || !is_freecell(g) || g->npiles != FC_PILES || g->ncards != FC_CARDS ||
        g->ncell != 4 || g->cell0 != 0 || g->nfound != 4 || g->found0 != 4 ||
        g->ntab != 8 || g->tab0 != 8 || g->stock != NONE || g->waste != NONE)
        return false;
    for (int i = 0; i < FC_CARDS; i++)
        if (g->face[i] != i) return false;
    for (int i = 0; i < FC_PILES; i++) {
        const Pile *p = &g->p[i];
        if (p->down || p->kind != (i < 4 ? PK_CELL : i < 8 ? PK_FOUND : PK_TABLEAU))
            return false;
        if (p->kind == PK_FOUND && p->n &&
            (p->c[0] >= FC_CARDS || face_rank(p->c[0]) != 1))
            return false;
    }
    char why[128];
    if (!game_check(g, why, sizeof why) || game_won(g)) return false;
    FcSearch *s = calloc(1, sizeof *s);
    if (!s) return false;
    bool solved = fc_run(s, g, plan);
    /* Try short paths first. If that frontier fills, allow longer
     * detours to free buried cards under the same space limit. */
    if (!solved && s->used == FC_NODES) {
        s->used = s->open = plan->count = 0;
        s->retry = true;
        memset(s->seen, 0, sizeof s->seen);
        solved = fc_run(s, g, plan);
    }
    free(s);
    if (!solved) plan->count = 0;
    return solved;
}

static bool fc_hint(const Game *g, FreeCellPlan *plan, Move *m)
{
    uint64_t hash = game_hash(g);
    if (hash == plan->missed) return false;
    for (int i = 0; i < plan->count; i++) {
        if (plan->positions[i] != hash) continue;
        Move next = plan->moves[i];
        if (next.kind == MV_MOVE && game_can_move(g, next.src, next.idx, next.dst)) {
            *m = next;
            return true;
        }
        break;
    }
    if (!freecell_solve(g, plan)) {
        plan->missed = hash;
        return false;
    }
    *m = plan->moves[0];
    return true;
}

/* ------------------------------------------------------------ hints */

static int ranked_hints(const Game *g, Move *out, int cap)
{
    Move all[MAX_MOVES];
    Scored sc[MAX_MOVES];
    int n = game_list_moves(g, all, MAX_MOVES), k = 0;
    for (int i = 0; i < n; i++) {
        int s = score_move(g, all[i]);
        if (s > 0) sc[k++] = (Scored){all[i], s};
    }
    /* stable insertion sort, best first */
    for (int i = 1; i < k; i++) {
        Scored t = sc[i];
        int j = i;
        while (j > 0 && sc[j - 1].score < t.score) { sc[j] = sc[j - 1]; j--; }
        sc[j] = t;
    }
    int m = k < cap ? k : cap;
    for (int i = 0; i < m; i++) out[i] = sc[i].m;
    return m;
}

int game_hints_with_plan(const Game *g, Move *out, int cap, FreeCellPlan *plan)
{
    if (cap <= 0) return 0;
    Move first;
    if (!is_freecell(g) || !plan || !fc_hint(g, plan, &first))
        return ranked_hints(g, out, cap);
    if (cap == 1) {
        out[0] = first;
        return 1;
    }
    /* Bring the verified move to the front, retaining distinct alternatives
     * even if the winning line needs a move the heuristic would skip. */
    int n = ranked_hints(g, out, cap);
    int i = 0;
    while (i < n && (out[i].src != first.src || out[i].idx != first.idx ||
                     out[i].dst != first.dst)) i++;
    if (i == n && n < cap) n++;
    if (i == cap) i--;
    memmove(out + 1, out, (size_t)i * sizeof *out);
    out[0] = first;
    return n;
}

int game_hints(const Game *g, Move *out, int cap)
{
    FreeCellPlan temp = {0};
    return game_hints_with_plan(g, out, cap, &temp);
}

bool game_stuck(const Game *g)
{
    Move mv[MAX_MOVES];
    if (game_won(g)) return false;
    /* A low-ranked move or an exhausted search cannot prove a dead end.
     * Check legality directly for games without a stock cycle. */
    if (is_freecell(g) || is_spider(g)) return game_list_moves(g, mv, 1) == 0;
    Game t = *g;
    int limit = 2 + (g->stock != NONE ? g->p[g->stock].n : 0) +
                (g->waste != NONE ? g->p[g->waste].n : 0);
    for (int i = 0; i <= limit; i++) {
        int n = ranked_hints(&t, mv, MAX_MOVES);
        for (int j = 0; j < n; j++)
            if (mv[j].kind == MV_MOVE) return false;
        if (!game_can_stock(&t)) return true;
        game_apply(&t, (Move){MV_STOCK, 0, 0, 0});
    }
    return true;
}

uint64_t game_hash(const Game *g)
{
    uint64_t h = 1469598103934665603ull;
    for (int i = 0; i < g->npiles; i++) {
        const Pile *p = &g->p[i];
        h = (h ^ (uint64_t)(p->n | (p->down << 8) | (i << 16))) * 1099511628211ull;
        for (int j = 0; j < p->n; j++) h = (h ^ p->c[j]) * 1099511628211ull;
    }
    h = (h ^ g->passes) * 1099511628211ull;
    return h ? h : 1;
}

bool game_check(const Game *g, char *why, size_t why_size)
{
    int seen[MAX_CARDS] = {0};
    for (int i = 0; i < g->npiles; i++) {
        const Pile *p = &g->p[i];
        if (p->n > PILE_CAP || p->down > p->n) {
            snprintf(why, why_size, "pile %d bounds n=%d down=%d", i, p->n, p->down);
            return false;
        }
        if ((p->kind == PK_SLOT || p->kind == PK_CELL) && p->n > 1) {
            snprintf(why, why_size, "pile %d holds %d cards", i, p->n);
            return false;
        }
        for (int j = 0; j < p->n; j++) {
            if (p->c[j] >= g->ncards) {
                snprintf(why, why_size, "pile %d bad id %d", i, p->c[j]);
                return false;
            }
            seen[p->c[j]]++;
        }
        if (p->kind == PK_FOUND && !is_pyramid(g)) {
            for (int j = 1; j < p->n; j++) {
                int step = is_spider(g) ? -1 : 1;
                if (rank_of(g, p->c[j]) != rank_of(g, p->c[j - 1]) + step ||
                    suit_of(g, p->c[j]) != suit_of(g, p->c[j - 1])) {
                    snprintf(why, why_size, "foundation %d out of order", i);
                    return false;
                }
            }
        }
    }
    for (int id = 0; id < g->ncards; id++) {
        if (seen[id] != 1) {
            snprintf(why, why_size, "card %d seen %d times", id, seen[id]);
            return false;
        }
    }
    return true;
}

/* ------------------------------------------------------------ autoplayer */

void autoplayer_reset(Autoplayer *ap)
{
    memset(ap, 0, sizeof *ap);
}

static bool seen_insert(Autoplayer *ap, uint64_t h, bool insert)
{
    size_t n = sizeof ap->seen / sizeof ap->seen[0];
    size_t i = (size_t)(h % n);
    for (size_t probe = 0; probe < n; probe++, i = (i + 1) % n) {
        if (ap->seen[i] == h) return true;
        if (ap->seen[i] == 0) {
            if (insert) ap->seen[i] = h;
            return false;
        }
    }
    return true;                     /* full: treat as seen, the game ends */
}

bool autoplayer_choose(Autoplayer *ap, const Game *g, Move *m)
{
    Move hints[MAX_MOVES];
    int n = game_hints_with_plan(g, hints, MAX_MOVES, &ap->freecell);
    seen_insert(ap, game_hash(g), true);
    for (int i = 0; i < n; i++) {
        Game t = *g;
        if (!game_apply(&t, hints[i])) continue;
        Move a;
        int guard = 0;
        while (game_next_auto(&t, true, &a) && guard++ < 200) game_apply(&t, a);
        if (seen_insert(ap, game_hash(&t), false)) continue;
        *m = hints[i];
        return true;
    }
    return false;
}

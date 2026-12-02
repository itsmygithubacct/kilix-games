/* app.c - game flow, input, animation and effects. Drawing is in draw.c. */
#include "app.h"
#include "gfx.h"

#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>

#define NONE 255u

static const char *const TABLE_NAMES[TABLE_COUNT] = {"emerald", "midnight", "burgundy", "walnut", "slate"};
static const char *const TABLE_LABELS[TABLE_COUNT] = {"Emerald Felt", "Midnight Felt", "Burgundy Baize",
                                                      "Walnut", "Slate"};

const char *app_table_name(int t) { return TABLE_LABELS[(unsigned)t % TABLE_COUNT]; }

static float frand(App *a) { return (float)(rng_next(&a->fx_rng) >> 40) / (float)(1u << 24); }

static float speed_k(const App *a)
{
    static const float K[ANIM_COUNT] = {1.45f, 1.0f, 0.62f, 0.0f};
    return K[a->set.anim % ANIM_COUNT];
}

static void toast(App *a, const char *msg)
{
    snprintf(a->toast, sizeof a->toast, "%s", msg);
    a->toast_t = 2.6f;
    a->dirty = true;
}

/* ------------------------------------------------------------ assets */

static void load_table(App *a, int t)
{
    if (a->table_loaded[t]) return;
    char rel[64];
    snprintf(rel, sizeof rel, "tables/%s.png", TABLE_NAMES[t]);
    a->table_loaded[t] = true;           /* tried; a missing file draws a gradient */
    (void)img_load_png(&a->table_src[t], asset_path(rel));
}

static void build_backgrounds(App *a)
{
    int W = a->L.W, H = a->L.H;
    if (W <= 0 || H <= 0) return;
    int key = (a->set.table + 1) * 100000000 + W * 10000 + H;
    if (key != a->bg_key) {
        sr_canvas_free(&a->bg);
        load_table(a, a->set.table);
        const sr_canvas *src = &a->table_src[a->set.table];
        if (src->px) {
            img_cover(&a->bg, src, W, H);
        } else if (sr_canvas_init(&a->bg, W, H)) {
            static const uint32_t C[TABLE_COUNT][2] = {
                {0x1F6B45, 0x0B2A1C}, {0x16485A, 0x071A24}, {0x6A1A2A, 0x260810},
                {0x4A2E1C, 0x1A0F08}, {0x3A4656, 0x161C24}};
            draw_vertical_gradient(&a->bg, 0, 0, W, H, C[a->set.table][0], C[a->set.table][1], 1.0f);
        }
        a->bg_key = key;
    }
    int tkey = W * 10000 + H;
    if (tkey != a->title_key) {
        sr_canvas_free(&a->title_bg);
        if (!a->title_src.px) (void)img_load_png(&a->title_src, asset_path("title/title.png"));
        if (a->title_src.px) img_cover(&a->title_bg, &a->title_src, W, H);
        a->title_key = tkey;
    }
}

void app_layout(App *a)
{
    if (a->L.W <= 0) return;
    int W = a->L.W, H = a->L.H;
    layout_compute(&a->L, &a->g, W, H);
    if (a->cs_w != a->L.cw || a->cs.four_color != (a->set.four_color != 0) || !a->cs.built) {
        cards_build(&a->cs, a->L.cw, a->L.ch, a->set.back, a->set.four_color);
        a->cs_w = a->L.cw;
    }
    a->cs.back = a->set.back;
    build_backgrounds(a);
    a->snap_next = true;
    a->dirty = true;
    a->layout_gen++;
}

void app_resize(App *a, int w, int h)
{
    a->L.W = w;
    a->L.H = h;
    app_layout(a);
}

/* ------------------------------------------------------------ effects */

static void add_particle(App *a, float x, float y, float vx, float vy, float life, float size,
                         uint32_t color, int kind, int suit)
{
    if (a->nparts >= MAX_PARTICLES) return;
    Particle *p = &a->parts[a->nparts++];
    *p = (Particle){x, y, vx, vy, life, life, size, (frand(a) - 0.5f) * 8, color,
                    (uint8_t)kind, (uint8_t)suit};
}

static void burst(App *a, float x, float y, int n, uint32_t color, float speed)
{
    if (a->set.anim == ANIM_INSTANT) n /= 3;
    for (int i = 0; i < n; i++) {
        float ang = frand(a) * 6.2831853f, sp = speed * (0.3f + frand(a));
        add_particle(a, x, y, cosf(ang) * sp, sinf(ang) * sp - speed * 0.3f, 0.5f + frand(a) * 0.5f,
                     a->L.cw * (0.025f + frand(a) * 0.03f), color, 0, 0);
    }
}

static void popup(App *a, float x, float y, int value, const char *text)
{
    for (int i = 0; i < MAX_POPUPS; i++) {
        Popup *p = &a->popups[i];
        if (p->t > 0) continue;
        p->x = x;
        p->y = y;
        p->t = 1.0f;
        p->value = value;
        snprintf(p->text, sizeof p->text, "%s", text ? text : "");
        return;
    }
}

/* ------------------------------------------------------------ vis */

static void card_target(const App *a, int pile, int idx, float *x, float *y)
{
    layout_card_pos(&a->L, &a->g, pile, idx, x, y);
    if (pile == a->held_pile && idx >= a->held_idx && a->held_pile >= 0) {
        *y -= a->L.ch * 0.10f;
        *x += a->L.cw * 0.04f;
    }
}

bool app_animating(const App *a)
{
    for (int i = 0; i < a->g.ncards; i++) {
        const Vis *v = &a->vis[i];
        if (v->moving || v->flipping) return true;
    }
    return false;
}

static void start_tween(App *a, Vis *v, float tx, float ty, float delay)
{
    float k = speed_k(a);
    float dx = tx - v->x, dy = ty - v->y;
    float dist = sqrtf(dx * dx + dy * dy);
    float span = a->L.W > 0 ? (float)a->L.W : 1000.0f;
    v->fx = v->x;
    v->fy = v->y;
    v->tx = tx;
    v->ty = ty;
    v->t = 0;
    v->delay = delay * (k > 0 ? k : 0);
    v->dur = (0.13f + 0.23f * fminf(1.0f, dist / (span * 0.55f))) * k;
    v->moving = true;
    v->seq = ++a->vis_seq;
    if (v->dur <= 0.0001f && v->delay <= 0) {
        v->x = tx;
        v->y = ty;
        v->moving = false;
    }
}

static bool in_drag(const App *a, int pile, int idx)
{
    return a->dragging && pile == a->press_pile && idx >= a->press_idx;
}

static void update_vis(App *a, float dt)
{
    Game *g = &a->g;
    layout_fans(&a->L, g);
    float flip_dur = 0.2f * speed_k(a);
    for (int pile = 0; pile < g->npiles; pile++) {
        const Pile *p = &g->p[pile];
        for (int i = 0; i < p->n; i++) {
            int id = p->c[i];
            Vis *v = &a->vis[id];
            bool up = i >= p->down;
            float tx, ty;
            card_target(a, pile, i, &tx, &ty);
            if (!v->placed || a->snap_next) {
                v->x = v->tx = tx;
                v->y = v->ty = ty;
                v->moving = false;
                v->flipping = false;
                v->shown_up = up;
                v->placed = true;
                a->deal_delay[id] = 0;
                continue;
            }
            if (in_drag(a, pile, i)) {
                float lift = 0;
                float fu = a->L.fan[pile] == FAN_DOWN ? a->L.fu[pile] : a->L.ch * 0.25f;
                v->x = a->mx - a->grab_dx;
                v->y = a->my - a->grab_dy + (i - a->press_idx) * fu + lift;
                v->moving = false;
                v->seq = a->vis_seq + 1000 + (uint32_t)i;
                continue;
            }
            if (fabsf(tx - v->tx) > 0.5f || fabsf(ty - v->ty) > 0.5f ||
                (!v->moving && (fabsf(v->x - tx) > 0.5f || fabsf(v->y - ty) > 0.5f))) {
                start_tween(a, v, tx, ty, a->deal_delay[id]);
                a->deal_delay[id] = 0;
            }
            if (v->moving) {
                float before = v->t;
                v->t += dt;
                if (before < v->delay && v->t >= v->delay && v->delay > 0)
                    sound_play(SND_TICK, 0.6f, 0.95f + frand(a) * 0.1f);
                float q = v->dur > 0 ? (v->t - v->delay) / v->dur : 1.0f;
                if (q < 0) q = 0;
                if (q >= 1) {
                    v->x = v->tx;
                    v->y = v->ty;
                    v->moving = false;
                } else {
                    float e = 1 - (1 - q) * (1 - q) * (1 - q);
                    v->x = v->fx + (v->tx - v->fx) * e;
                    v->y = v->fy + (v->ty - v->fy) * e;
                }
            }
            bool can_turn = !v->moving || v->t >= v->delay;
            if (!v->flipping && v->shown_up != up && can_turn) {
                if (flip_dur <= 0) {
                    v->shown_up = up;
                } else {
                    v->flipping = true;
                    v->flip = 0;
                }
            }
            if (v->flipping) {
                v->flip += flip_dur > 0 ? dt / flip_dur : 1.0f;
                if (v->flip >= 1) {
                    v->flipping = false;
                    v->shown_up = up;
                }
            }
            if (v->wiggle > 0) v->wiggle = fmaxf(0, v->wiggle - dt);
        }
    }
    a->snap_next = false;
}

void app_settle(App *a)
{
    a->snap_next = true;
    update_vis(a, 0);
    for (int i = 0; i < MAX_CARDS; i++) a->deal_delay[i] = 0;
}

/* ------------------------------------------------------------ game control */

static void abandon_current(App *a)
{
    if (a->game_live && a->counted && !a->won_recorded && !a->demo) {
        VStats *s = &a->stats[a->g.variant];
        s->streak = 0;
        s->total_time += (uint32_t)a->elapsed;
    }
}

uint32_t app_random_seed(App *a)
{
    if (a->use_fixed_seed) {
        a->use_fixed_seed = false;
        return a->fixed_seed;
    }
    uint64_t s = ((uint64_t)a->seed_counter++ << 20) ^ a->fx_rng;
    return (uint32_t)(rng_next(&s) % 900000u) + 100000u;
}

void app_new_game(App *a, Variant v, uint32_t seed)
{
    if (!a->demo) abandon_current(a);
    game_deal(&a->g, v, seed);
    a->undo_n = 0;
    a->game_live = true;
    a->counted = false;
    a->won_recorded = false;
    a->elapsed = 0;
    a->timer_on = false;
    a->held_pile = a->press_pile = -1;
    a->dragging = false;
    a->hint.kind = MV_NONE;
    a->hint_t = 0;
    a->finishing = false;
    a->stuck_warned = false;
    a->win_t = 0;
    a->fly_count = a->fly_next = 0;
    a->overlay = OV_NONE;
    a->screen = SCR_GAME;
    a->screen_t = 0;
    a->focus_pile = a->g.tab0 != NONE ? a->g.tab0 : (a->g.slot0 != NONE ? a->g.slot0 : 0);
    a->focus_idx = -1;
    if (!a->demo) a->set.last_variant = (uint8_t)v;
    app_layout(a);

    /* every card starts in a deck below the table and is dealt out in turn */
    float sx = a->L.W > 0 ? a->L.W / 2.0f - a->L.cw / 2.0f : 0;
    float sy = (float)a->L.H + a->L.ch * 0.2f;
    if (a->g.stock != NONE) {
        sx = a->L.px[a->g.stock];
        sy = a->L.py[a->g.stock];
    }
    int order = 0;
    Game *g = &a->g;
    for (int id = 0; id < MAX_CARDS; id++) {
        Vis *v = &a->vis[id];
        memset(v, 0, sizeof *v);
        v->x = v->tx = sx;
        v->y = v->ty = sy;
        v->placed = true;
    }
    int maxlen = 0;
    for (int p = 0; p < g->npiles; p++) if (g->p[p].n > maxlen) maxlen = g->p[p].n;
    for (int i = 0; i < maxlen; i++)
        for (int p = 0; p < g->npiles; p++) {
            if (p == g->stock || i >= g->p[p].n) continue;
            a->deal_delay[g->p[p].c[i]] = 0.05f + order++ * 0.028f;
        }
    a->snap_next = false;
    sound_play(SND_SHUFFLE, 0.9f, 1.0f);
    a->save_pending = true;
    a->dirty = true;
}

static void push_undo(App *a)
{
    if (a->undo_n == UNDO_MAX) {
        memmove(a->undo, a->undo + 1, sizeof(Game) * (UNDO_MAX - 1));
        a->undo_n--;
    }
    a->undo[a->undo_n++] = a->g;
}

static void stagger_changes(App *a, const Game *before)
{
    /* cards that changed pile in a stock action go one after another */
    int k = 0;
    const Game *g = &a->g;
    for (int p = 0; p < g->npiles; p++) {
        const Pile *now = &g->p[p];
        for (int i = 0; i < now->n; i++) {
            int id = now->c[i];
            bool same = i < before->p[p].n && before->p[p].c[i] == id;
            if (!same && (now->kind != PK_STOCK || before->p[p].n < now->n))
                a->deal_delay[id] = k++ * (g->variant >= V_SPIDER1 && g->variant <= V_SPIDER4 ? 0.06f : 0.05f);
        }
    }
}

static void move_effects(App *a, const Game *before, Move m)
{
    const Game *g = &a->g;
    if (m.kind == MV_STOCK) {
        sound_play(SND_FLIP, 0.8f, 1.0f);
        stagger_changes(a, before);
        return;
    }
    const Pile *d = &g->p[m.dst];
    int delta = g->score - before->score;
    float x, y;
    if (g->variant == V_PYRAMID && d->kind != PK_FOUND) {
        layout_card_pos(&a->L, before, m.dst, 0, &x, &y);
    } else if (d->n) {
        layout_card_pos(&a->L, g, m.dst, d->n - 1, &x, &y);
    } else {
        x = a->L.px[m.dst];
        y = a->L.py[m.dst];
    }
    bool home = d->kind == PK_FOUND || (g->variant == V_PYRAMID) ||
                (g->variant == V_TRIPEAKS && d->kind == PK_WASTE);
    if (home) {
        int top = game_top(g, m.dst);
        int rank = top >= 0 ? face_rank(g->face[top]) : 1;
        int suit = top >= 0 ? face_suit(g->face[top]) : 0;
        float pitch = g->variant == V_TRIPEAKS ? 0.9f + 0.05f * (g->chain > 12 ? 12 : g->chain)
                                               : 0.88f + 0.035f * (rank - 1);
        sound_play(SND_HOME, 0.9f, pitch);
        burst(a, x + a->L.cw / 2.0f, y + a->L.ch / 2.0f, 18, suit_color(suit, a->set.four_color) == 0x1B2035 ? 0xF2D27A : 0xFF9A7A,
              a->L.cw * 2.6f);
        if (g->variant >= V_SPIDER1 && g->variant <= V_SPIDER4 && d->kind == PK_FOUND) {
            burst(a, x + a->L.cw / 2.0f, y + a->L.ch / 2.0f, 60, 0xFFE9A8, a->L.cw * 4.5f);
            a->shake = 0.18f;
        }
    } else {
        sound_play(SND_PLACE, 0.85f, 0.96f + frand(a) * 0.08f);
    }
    if (delta != 0) popup(a, x + a->L.cw / 2.0f, y, delta, NULL);
    /* a turned-over card in the source column gets a soft flip sound */
    const Pile *s = &g->p[m.src];
    if (s->kind == PK_TABLEAU && s->n && before->p[m.src].down > s->down)
        sound_play(SND_FLIP, 0.6f, 1.05f);
}

bool app_player_move(App *a, Move m)
{
    Game before = a->g;
    if (!game_apply(&a->g, m)) return false;
    a->g = before;
    push_undo(a);
    game_apply(&a->g, m);
    if (!a->counted && !a->demo) {
        a->counted = true;
        a->stats[a->g.variant].played++;
    }
    a->timer_on = true;
    a->hint.kind = MV_NONE;
    a->held_pile = -1;
    a->stuck_warned = false;
    a->save_pending = true;
    a->dirty = true;
    move_effects(a, &before, m);
    return true;
}

bool app_undo(App *a)
{
    if (a->undo_n == 0 || a->demo || a->won_recorded) {
        sound_play(SND_INVALID, 0.5f, 1.0f);
        return false;
    }
    a->g = a->undo[--a->undo_n];
    a->held_pile = -1;
    a->hint.kind = MV_NONE;
    a->finishing = false;
    a->stuck_warned = false;
    a->save_pending = true;
    sound_play(SND_UNDO, 0.8f, 1.0f);
    a->dirty = true;
    return true;
}

void app_show_hint(App *a)
{
    Move hints[MAX_MOVES];
    int n = game_hints(&a->g, hints, MAX_MOVES);
    if (n == 0) {
        toast(a, game_can_stock(&a->g) ? "Nothing to play: try the stock." : "No moves left. Undo, or deal again.");
        sound_play(SND_STUCK, 0.6f, 1.0f);
        return;
    }
    if (a->hint_t <= 0) a->hint_index = 0;
    a->hint = hints[a->hint_index % n];
    a->hint_index++;
    a->hint_t = 2.4f;
    sound_play(SND_HINT, 0.7f, 1.0f);
    if (a->hint.kind == MV_STOCK) toast(a, "Turn the stock.");
    a->dirty = true;
}

static void invalid_feedback(App *a, int pile, int idx)
{
    if (pile >= 0 && idx >= 0 && idx < a->g.p[pile].n)
        for (int i = idx; i < a->g.p[pile].n; i++) a->vis[a->g.p[pile].c[i]].wiggle = 0.3f;
    sound_play(SND_INVALID, 0.6f, 1.0f);
    a->dirty = true;
}

/* Best place for src[idx..] when the player just clicks it. */
static int smart_dest(const App *a, int src, int idx)
{
    const Game *g = &a->g;
    const Pile *s = &g->p[src];
    int count = s->n - idx;
    if (g->variant == V_TRIPEAKS) return game_can_move(g, src, idx, g->waste) ? g->waste : -1;
    if (g->variant == V_PYRAMID) return game_can_move(g, src, idx, g->found0) ? g->found0 : -1;
    if (count == 1)
        for (int i = 0; i < g->nfound; i++)
            if (game_can_move(g, src, idx, g->found0 + i)) return g->found0 + i;
    if (g->variant >= V_SPIDER1 && g->variant <= V_SPIDER4)
        for (int i = 0; i < g->nfound; i++)
            if (game_can_move(g, src, idx, g->found0 + i)) return g->found0 + i;
    int empty = -1, any = -1;
    int id = s->c[idx];
    for (int k = 1; k <= g->ntab; k++) {
        /* scan rightwards from the source so repeated clicks feel local */
        int t = g->tab0 + ((src >= g->tab0 && src < g->tab0 + g->ntab ? src - g->tab0 : -1) + k + g->ntab) % g->ntab;
        if (!game_can_move(g, src, idx, t)) continue;
        if (g->p[t].n == 0) {
            if (empty < 0) empty = t;
            continue;
        }
        int top = g->p[t].c[g->p[t].n - 1];
        if (face_suit(g->face[top]) == face_suit(g->face[id])) return t;   /* spider: matching suit */
        if (any < 0) any = t;
    }
    if (any >= 0) return any;
    bool whole_column = s->kind == PK_TABLEAU && idx == 0;
    if (empty >= 0 && !whole_column) return empty;
    if (count == 1)
        for (int i = 0; i < g->ncell; i++)
            if (game_can_move(g, src, idx, g->cell0 + i)) return g->cell0 + i;
    return empty;
}

static bool try_smart(App *a, int pile, int idx)
{
    int d = smart_dest(a, pile, idx);
    if (d >= 0 && app_player_move(a, (Move){MV_MOVE, (uint8_t)pile, (uint8_t)idx, (uint8_t)d}))
        return true;
    invalid_feedback(a, pile, idx);
    return false;
}

/* ------------------------------------------------------------ stats / win */

static void record_win(App *a)
{
    a->won_recorded = true;
    a->timer_on = false;
    a->new_best_time = a->new_best_score = a->new_best_moves = false;
    if (a->demo) return;
    VStats *s = &a->stats[a->g.variant];
    uint32_t secs = (uint32_t)(a->elapsed + 0.5);
    if (!a->counted) { s->played++; a->counted = true; }
    s->won++;
    s->streak++;
    if (s->streak > s->best_streak) s->best_streak = s->streak;
    if (s->best_time == 0 || secs < s->best_time) { s->best_time = secs; a->new_best_time = s->won > 1; }
    if (s->best_moves == 0 || a->g.moves < s->best_moves) { s->best_moves = a->g.moves; a->new_best_moves = s->won > 1; }
    if (a->g.score > s->best_score) { s->best_score = a->g.score; a->new_best_score = s->won > 1; }
    s->total_time += secs;
    a->save_pending = true;
    a->save_t = 0;
}

static void start_fountain(App *a)
{
    const Game *g = &a->g;
    a->fly_count = 0;
    /* launch order: the tops of the piles first, round-robin */
    int depth[MAX_PILES] = {0};
    bool more = true;
    while (more && a->fly_count < g->ncards) {
        more = false;
        for (int p = 0; p < g->npiles; p++) {
            const Pile *pl = &g->p[p];
            if (depth[p] < pl->n) {
                a->fly_order[a->fly_count++] = pl->c[pl->n - 1 - depth[p]];
                depth[p]++;
                more = true;
            }
        }
    }
    a->fly_next = 0;
    a->fly_timer = 0;
    for (int i = 0; i < MAX_CARDS; i++) a->fly[i].live = false;
    a->win_t = 0.001f;
    sound_play(SND_WIN, 1.0f, 1.0f);
}

static void update_fountain(App *a, float dt)
{
    float cw = (float)a->L.cw, ch = (float)a->L.ch;
    a->fly_timer -= dt;
    while (a->fly_timer <= 0 && a->fly_next < a->fly_count) {
        int id = a->fly_order[a->fly_next++];
        Flyer *f = &a->fly[id];
        f->x = a->vis[id].x;
        f->y = a->vis[id].y;
        float dir = frand(a) < 0.5f ? -1.0f : 1.0f;
        if (f->x < a->L.W * 0.25f) dir = 1;
        if (f->x > a->L.W * 0.75f) dir = -1;
        f->vx = dir * cw * (2.5f + frand(a) * 4.0f);
        f->vy = -ch * (2.0f + frand(a) * 3.5f);
        f->spin = 0;
        f->spin_v = (frand(a) - 0.5f) * 9.0f;
        f->face = a->g.face[id];
        f->live = true;
        a->fly_timer += a->set.anim == ANIM_INSTANT ? 0.01f : 0.075f;
    }
    float floor_y = a->L.H - ch;
    for (int i = 0; i < MAX_CARDS; i++) {
        Flyer *f = &a->fly[i];
        if (!f->live) continue;
        f->vy += ch * 9.0f * dt;
        f->x += f->vx * dt;
        f->y += f->vy * dt;
        f->spin += f->spin_v * dt;
        if (f->y > floor_y) {
            f->y = floor_y;
            f->vy = -f->vy * 0.74f;
            if (fabsf(f->vy) > ch * 1.2f) {
                for (int k = 0; k < 4; k++)
                    add_particle(a, f->x + cw / 2, f->y + ch, (frand(a) - 0.5f) * cw * 3, -frand(a) * ch * 2,
                                 0.6f, cw * 0.04f, 0xFFE9A8, 0, 0);
            }
        }
        if (frand(a) < dt * 14)
            add_particle(a, f->x + cw * frand(a), f->y + ch * frand(a), 0, -cw * 0.3f, 0.7f, cw * 0.05f,
                         (f->face / 13 == 1 || f->face / 13 == 2) ? 0xFF8A8A : 0xBFD6FF, 1, f->face / 13);
        if (f->x < -cw * 1.5f || f->x > a->L.W + cw * 0.5f) f->live = false;
    }
}

/* ------------------------------------------------------------ demo */

static void start_demo(App *a)
{
    static const Variant DEMO[] = {V_KLONDIKE1, V_SPIDER1, V_TRIPEAKS, V_FREECELL, V_PYRAMID};
    a->stash_g = a->g;
    a->stash_live = a->game_live;
    a->stash_counted = a->counted;
    a->stash_elapsed = a->elapsed;
    a->demo = true;
    autoplayer_reset(a->ap);
    a->demo_t = 1.2f;
    Variant v = DEMO[a->seed_counter % (sizeof DEMO / sizeof DEMO[0])];
    app_new_game(a, v, app_random_seed(a));
}

static void end_demo(App *a)
{
    if (!a->demo) return;
    a->demo = false;
    a->g = a->stash_g;
    a->game_live = a->stash_live;
    a->counted = a->stash_counted;
    a->elapsed = a->stash_elapsed;
    a->undo_n = 0;
    a->win_t = 0;
    a->won_recorded = false;
    a->overlay = OV_NONE;
    a->screen = SCR_TITLE;
    a->screen_t = 0;
    a->idle_t = 0;
    a->nparts = 0;
    app_layout(a);
}

static void update_demo(App *a, float dt)
{
    if (a->win_t > 0) {
        if (a->win_t > 6.0f) end_demo(a);
        return;
    }
    a->demo_t -= dt;
    if (a->demo_t > 0 || app_animating(a)) return;
    Move m;
    if (game_next_auto(&a->g, true, &m)) return;   /* autos run in update_auto */
    if (!autoplayer_choose(a->ap, &a->g, &m) || a->g.moves > 900) {
        end_demo(a);
        return;
    }
    /* show the move as a hint flash first, then play it */
    app_player_move(a, m);
    a->demo_t = 0.55f;
}

/* ------------------------------------------------------------ update */

static void update_auto(App *a, float dt)
{
    if (a->auto_cool > 0) { a->auto_cool -= dt; return; }
    if (a->dragging || a->held_pile >= 0) return;
    Move m;
    bool wait_for_rest = app_animating(a) && !a->finishing;
    if (wait_for_rest) return;
    bool autoplay = a->set.auto_play || a->finishing || a->demo;
    if (!game_next_auto(&a->g, autoplay, &m)) {
        if (game_can_finish(&a->g) && (a->set.auto_play || a->demo)) a->finishing = true;
        else a->finishing = a->finishing && !game_won(&a->g) && game_can_finish(&a->g);
        return;
    }
    Game before = a->g;
    game_apply(&a->g, m);
    move_effects(a, &before, m);
    a->save_pending = true;
    a->auto_cool = (a->finishing ? 0.085f : 0.12f) * (speed_k(a) > 0 ? speed_k(a) : 0.05f);
}

static void update_effects(App *a, float dt)
{
    int k = 0;
    for (int i = 0; i < a->nparts; i++) {
        Particle *p = &a->parts[i];
        p->life -= dt;
        if (p->life <= 0) continue;
        p->vy += (p->kind == 1 ? a->L.ch * 0.6f : a->L.ch * 2.2f) * dt;
        p->vx *= 1 - dt * 1.5f;
        p->x += p->vx * dt;
        p->y += p->vy * dt;
        p->spin += dt * 3;
        a->parts[k++] = *p;
    }
    a->nparts = k;
    for (int i = 0; i < MAX_POPUPS; i++)
        if (a->popups[i].t > 0) a->popups[i].t -= dt * 0.9f;
    if (a->toast_t > 0) a->toast_t -= dt;
    if (a->hint_t > 0) a->hint_t -= dt;
    if (a->shake > 0) a->shake = fmaxf(0, a->shake - dt);
}

void app_update(App *a, float dt)
{
    a->time += dt;
    a->screen_t += dt;
    if (a->overlay) a->overlay_t += dt;
    sound_update(dt);
    if (a->screen == SCR_TITLE && !a->demo) {
        a->idle_t += dt;
        if (a->idle_t > 28.0f && !a->headless) start_demo(a);
    }
    if (a->screen == SCR_GAME && a->game_live) {
        update_vis(a, dt);
        if (a->timer_on && a->overlay == OV_NONE && !a->won_recorded) a->elapsed += dt;
        if (a->win_t <= 0) update_auto(a, dt);
        if (a->demo) update_demo(a, dt);
        if (a->game_live && game_won(&a->g) && !a->won_recorded && !app_animating(a)) {
            record_win(a);
            start_fountain(a);
        }
        if (a->win_t > 0) {
            a->win_t += dt;
            update_fountain(a, dt);
            if (a->win_t > 2.6f && a->overlay == OV_NONE && !a->demo) {
                a->overlay = OV_WIN;
                a->overlay_t = 0;
                a->menu_index = -1;
            }
        }
        if (!a->won_recorded && !a->stuck_warned && !a->demo && a->counted && !app_animating(a) &&
            a->auto_cool <= 0 && a->undo_n > 0) {
            Move m;
            if (!game_next_auto(&a->g, a->set.auto_play, &m) && game_stuck(&a->g)) {
                a->stuck_warned = true;
                toast(a, "No moves left. Undo, or deal again.");
                sound_play(SND_STUCK, 0.7f, 1.0f);
            } else {
                a->stuck_warned = true;     /* checked this position */
            }
        }
    }
    update_effects(a, dt);
    if (a->save_pending) {
        a->save_t += dt;
        if (a->save_t > 1.5f) app_save_now(a);
    }
}

bool app_wants_frame(const App *a)
{
    if (a->dirty || a->nparts || a->toast_t > 0 || a->hint_t > 0 || a->shake > 0 || a->win_t > 0) return true;
    if (a->screen == SCR_TITLE || a->screen == SCR_PICK || a->overlay) return true;  /* gentle idle motion */
    if (a->screen == SCR_GAME) {
        if (app_animating(a) || a->dragging || a->demo || a->finishing) return true;
        for (int i = 0; i < MAX_POPUPS; i++) if (a->popups[i].t > 0) return true;
        for (int i = 0; i < a->g.ncards; i++) if (a->vis[i].wiggle > 0) return true;
        if (a->set.show_timer && a->timer_on) return true;
    }
    return false;
}

void app_save_now(App *a)
{
    a->save_pending = false;
    a->save_t = 0;
    (void)save_write(a);
}

/* ------------------------------------------------------------ menus */

static void go_screen(App *a, Screen s)
{
    a->screen = s;
    a->screen_t = 0;
    a->menu_index = -1;
    a->hover = -1;
    a->overlay = OV_NONE;
    a->dirty = true;
    if (s == SCR_GAME) app_layout(a);
}

static void change_setting(App *a, int row, int dir)
{
    Settings *s = &a->set;
    switch (row) {
    case 0: {
        int v = s->volume + dir;
        s->volume = (uint8_t)(v < 0 ? 0 : v > 10 ? 10 : v);
        sound_set_volume(s->volume);
        break;
    }
    case 1: s->back = (uint8_t)((s->back + BACK_COUNT + dir) % BACK_COUNT); a->cs.back = s->back; break;
    case 2: s->table = (uint8_t)((s->table + TABLE_COUNT + dir) % TABLE_COUNT); build_backgrounds(a); break;
    case 3: s->anim = (uint8_t)((s->anim + ANIM_COUNT + dir) % ANIM_COUNT); break;
    case 4: s->auto_play = !s->auto_play; break;
    case 5:
        s->four_color = !s->four_color;
        a->cs_w = 0;
        app_layout(a);
        break;
    case 6: s->show_timer = !s->show_timer; break;
    default: return;
    }
    sound_play(SND_CLICK, 0.8f, 1.0f + dir * 0.05f);
    a->save_pending = true;
    a->dirty = true;
}

static void do_action(App *a, int action, int arg)
{
    if (action != ACT_NONE) sound_play(SND_CLICK, 0.8f, 1.0f);
    switch (action) {
    case ACT_CONTINUE:
        if (a->game_live) { go_screen(a, SCR_GAME); app_settle(a); }
        break;
    case ACT_NEW_GAME:
        app_new_game(a, (Variant)a->set.last_variant, app_random_seed(a));
        break;
    case ACT_NEW_DEAL:
        app_new_game(a, (Variant)a->g.variant, app_random_seed(a));
        break;
    case ACT_RESTART:
        app_new_game(a, (Variant)a->g.variant, a->g.seed);
        toast(a, "Same deal, from the start.");
        break;
    case ACT_PICK:
        a->pick_index = a->set.last_variant;
        go_screen(a, SCR_PICK);
        break;
    case ACT_STATS: a->return_screen = a->screen; go_screen(a, SCR_STATS); break;
    case ACT_SETTINGS:
        a->return_screen = a->overlay == OV_PAUSE ? SCR_GAME : a->screen;
        a->settings_index = 0;
        go_screen(a, SCR_SETTINGS);
        break;
    case ACT_HELP:
        a->return_screen = a->overlay == OV_PAUSE ? SCR_GAME : a->screen;
        a->help_page = a->return_screen == SCR_GAME && a->game_live ? a->g.variant : V_COUNT;
        go_screen(a, SCR_HELP);
        break;
    case ACT_QUIT: a->quit = true; break;
    case ACT_UNDO: app_undo(a); break;
    case ACT_HINT: app_show_hint(a); break;
    case ACT_MENU: a->overlay = OV_PAUSE; a->overlay_t = 0; a->menu_index = -1; break;
    case ACT_RESUME: a->overlay = OV_NONE; break;
    case ACT_TITLE:
        a->overlay = OV_NONE;
        app_save_now(a);
        go_screen(a, SCR_TITLE);
        a->idle_t = 0;
        break;
    case ACT_FINISH: a->finishing = true; break;
    case ACT_PLAY_VARIANT: app_new_game(a, (Variant)arg, app_random_seed(a)); break;
    case ACT_BACK:
        if (a->screen == SCR_SETTINGS || a->screen == SCR_HELP || a->screen == SCR_STATS) {
            Screen r = a->return_screen;
            if (r == SCR_GAME && a->game_live) {
                go_screen(a, SCR_GAME);
                app_settle(a);
                a->overlay = OV_PAUSE;
                a->overlay_t = 1;
            } else {
                go_screen(a, r == SCR_GAME || r == a->screen ? SCR_TITLE : r);
            }
        } else {
            go_screen(a, SCR_TITLE);
        }
        app_save_now(a);
        break;
    case ACT_SETTING_PREV: a->settings_index = arg; change_setting(a, arg, -1); break;
    case ACT_SETTING_NEXT: a->settings_index = arg; change_setting(a, arg, +1); break;
    case ACT_SETTING_ROW: a->settings_index = arg; change_setting(a, arg, +1); break;
    case ACT_PAGE_PREV:
        if (a->screen == SCR_HELP) a->help_page = (a->help_page + V_COUNT) % (V_COUNT + 1);
        break;
    case ACT_PAGE_NEXT:
        if (a->screen == SCR_HELP) a->help_page = (a->help_page + 1) % (V_COUNT + 1);
        break;
    case ACT_RESET_STATS:
        a->overlay = OV_CONFIRM;
        a->overlay_t = 0;
        a->confirm_action = ACT_RESET_STATS;
        a->menu_index = -1;
        break;
    case ACT_CONFIRM_YES:
        if (a->confirm_action == ACT_RESET_STATS) {
            memset(a->stats, 0, sizeof a->stats);
            toast(a, "Statistics cleared.");
            a->save_pending = true;
        }
        a->overlay = OV_NONE;
        break;
    case ACT_CONFIRM_NO: a->overlay = OV_NONE; break;
    default: break;
    }
    a->dirty = true;
}

static int button_at(App *a, float x, float y)
{
    for (int i = a->nbuttons - 1; i >= 0; i--) {
        Button *b = &a->buttons[i];
        if (b->enabled && x >= b->x && y >= b->y && x < b->x + b->w && y < b->y + b->h) return i;
    }
    return -1;
}

static void menu_step(App *a, int dir)
{
    int n = a->nbuttons;
    if (n == 0) return;
    int i = a->menu_index;
    for (int k = 0; k < n; k++) {
        i = i < 0 ? (dir > 0 ? 0 : n - 1) : (i + dir + n) % n;
        if (a->buttons[i].enabled && a->buttons[i].focusable) {
            a->menu_index = i;
            sound_play(SND_TICK, 0.5f, 1.3f);
            return;
        }
    }
}

/* ------------------------------------------------------------ keyboard focus */

typedef struct Target { int pile, idx; Rect r; } Target;

static int focus_targets(const App *a, Target *out, int cap)
{
    const Game *g = &a->g;
    int n = 0;
    for (int p = 0; p < g->npiles && n < cap; p++) {
        const Pile *pl = &g->p[p];
        if (pl->kind == PK_SLOT) {
            if (pl->n && game_slot_free(g, p)) {
                float x, y;
                layout_card_pos(&a->L, g, p, 0, &x, &y);
                out[n++] = (Target){p, 0, {x, y, (float)a->L.cw, (float)a->L.ch}};
            }
            continue;
        }
        if (pl->kind == PK_TABLEAU && pl->n > pl->down) {
            for (int i = pl->down; i < pl->n && n < cap; i++) {
                float x, y;
                layout_card_pos(&a->L, g, p, i, &x, &y);
                float h = i == pl->n - 1 ? (float)a->L.ch : a->L.fu[p];
                out[n++] = (Target){p, i, {x, y, (float)a->L.cw, h < 4 ? 4 : h}};
            }
            continue;
        }
        if (g->variant == V_PYRAMID && pl->kind == PK_FOUND && pl->n) {
            /* the discard is not a place to go to with the keys */
        }
        float x = a->L.px[p], y = a->L.py[p];
        if (pl->n) layout_card_pos(&a->L, g, p, pl->n - 1, &x, &y);
        out[n++] = (Target){p, pl->n ? pl->n - 1 : -1, {x, y, (float)a->L.cw, (float)a->L.ch}};
    }
    return n;
}

static void fix_focus(App *a)
{
    Target t[160];
    int n = focus_targets(a, t, 160);
    for (int i = 0; i < n; i++)
        if (t[i].pile == a->focus_pile && t[i].idx == a->focus_idx) return;
    /* same pile, nearest index */
    int best = -1;
    for (int i = 0; i < n; i++)
        if (t[i].pile == a->focus_pile) best = i;      /* last = top card */
    if (best < 0) best = 0;
    if (n) {
        a->focus_pile = t[best].pile;
        a->focus_idx = t[best].idx;
    }
}

static void focus_move(App *a, int dx, int dy)
{
    Target t[160];
    int n = focus_targets(a, t, 160);
    fix_focus(a);
    Rect cur = {0, 0, 0, 0};
    for (int i = 0; i < n; i++)
        if (t[i].pile == a->focus_pile && t[i].idx == a->focus_idx) cur = t[i].r;
    float cx = cur.x + cur.w / 2, cy = cur.y + fminf(cur.h, a->L.ch * 0.3f) / 2;
    int best = -1;
    float best_s = 1e30f;
    for (int i = 0; i < n; i++) {
        if (t[i].pile == a->focus_pile && t[i].idx == a->focus_idx) continue;
        float x = t[i].r.x + t[i].r.w / 2, y = t[i].r.y + fminf(t[i].r.h, a->L.ch * 0.3f) / 2;
        float along = dx ? (x - cx) * dx : (y - cy) * dy;
        float across = dx ? fabsf(y - cy) : fabsf(x - cx);
        if (along < 2) continue;
        if (dx && across > a->L.ch * 1.2f && along < a->L.cw * 0.5f) continue;
        float s = along + across * (dx ? 2.5f : 3.0f);
        if (s < best_s) { best_s = s; best = i; }
    }
    if (best >= 0) {
        a->focus_pile = t[best].pile;
        a->focus_idx = t[best].idx;
        sound_play(SND_TICK, 0.35f, 1.4f);
    }
    a->dirty = true;
}

static void focus_activate(App *a)
{
    Game *g = &a->g;
    fix_focus(a);
    int p = a->focus_pile, i = a->focus_idx;
    if (p < 0 || p >= g->npiles) return;
    if (a->held_pile >= 0) {
        int hp = a->held_pile, hi = a->held_idx;
        a->held_pile = -1;
        if (hp == p) {                       /* again on itself: send it somewhere sensible */
            try_smart(a, hp, hi);
            return;
        }
        if (!app_player_move(a, (Move){MV_MOVE, (uint8_t)hp, (uint8_t)hi, (uint8_t)p}))
            invalid_feedback(a, hp, hi);
        return;
    }
    if (g->p[p].kind == PK_STOCK) {
        if (!app_player_move(a, (Move){MV_STOCK, 0, 0, 0})) invalid_feedback(a, -1, -1);
        return;
    }
    if (i < 0) return;
    if (g->p[p].kind == PK_WASTE) i = g->p[p].n - 1;
    if (!game_can_lift(g, p, i)) { invalid_feedback(a, p, i); return; }
    if (g->variant == V_TRIPEAKS) { try_smart(a, p, i); return; }
    if (g->variant == V_PYRAMID && face_rank(g->face[g->p[p].c[i]]) == 13) { try_smart(a, p, i); return; }
    a->held_pile = p;
    a->held_idx = i;
    sound_play(SND_PICK, 0.7f, 1.0f);
}

/* ------------------------------------------------------------ input */

static void game_key(App *a, uint32_t key, uint32_t mods)
{
    Game *g = &a->g;
    if (a->win_t > 0 && a->overlay == OV_NONE) {        /* skip the fountain */
        a->overlay = OV_WIN;
        a->overlay_t = 0;
        return;
    }
    a->keyboard_mode = true;
    switch (key) {
    case K_LEFT: focus_move(a, -1, 0); return;
    case K_RIGHT: focus_move(a, 1, 0); return;
    case K_UP: focus_move(a, 0, -1); return;
    case K_DOWN: focus_move(a, 0, 1); return;
    case ' ': case K_ENTER: focus_activate(a); return;
    case K_TAB: {
        /* jump straight to the stock / next pile group */
        if (g->stock != NONE) { a->focus_pile = g->stock; a->focus_idx = g->p[g->stock].n - 1; }
        a->dirty = true;
        return;
    }
    case K_ESC:
        if (a->held_pile >= 0) { a->held_pile = -1; return; }
        do_action(a, ACT_MENU, 0);
        return;
    case K_BACKSPACE: case 'u': app_undo(a); return;
    case K_F1: case '?': do_action(a, ACT_HELP, 0); return;
    default: break;
    }
    if ((mods & KM_CTRL) && (key == 'z' || key == 'Z')) { app_undo(a); return; }
    switch (key) {
    case 'h': app_show_hint(a); return;
    case 'n': do_action(a, ACT_NEW_DEAL, 0); return;
    case 'r': do_action(a, ACT_RESTART, 0); return;
    case 'd': case 's':
        if (!app_player_move(a, (Move){MV_STOCK, 0, 0, 0})) invalid_feedback(a, -1, -1);
        return;
    case 'a':
        a->finishing = true;            /* play everything home that can go */
        {
            Move m;
            if (!game_next_auto(g, true, &m)) { a->finishing = false; sound_play(SND_INVALID, 0.5f, 1.0f); }
            else {
                Game before = a->g;
                push_undo(a);
                game_apply(g, m);
                move_effects(a, &before, m);
                if (!game_can_finish(g)) {
                    /* one sweep of safe cards, then stop */
                    while (game_next_auto(g, true, &m)) {
                        before = a->g;
                        game_apply(g, m);
                        move_effects(a, &before, m);
                    }
                    a->finishing = false;
                }
            }
        }
        return;
    case 'f': fix_focus(a); if (a->focus_idx >= 0) try_smart(a, a->focus_pile, a->focus_idx); return;
    case 'p': do_action(a, ACT_MENU, 0); return;
    case 'q': do_action(a, ACT_TITLE, 0); return;
    case 'm': {
        a->set.volume = a->set.volume ? 0 : 7;
        sound_set_volume(a->set.volume);
        toast(a, a->set.volume ? "Sound on." : "Sound off.");
        return;
    }
    default: break;
    }
    if (key >= '1' && key <= '9' && g->ntab) {
        int col = (int)(key - '1');
        if (col < g->ntab) {
            int t = g->tab0 + col;
            if (a->held_pile >= 0) {
                a->focus_pile = t;
                a->focus_idx = g->p[t].n - 1;
                focus_activate(a);
            } else {
                a->focus_pile = t;
                a->focus_idx = g->p[t].n ? g->p[t].n - 1 : -1;
                fix_focus(a);
            }
        }
        a->dirty = true;
    }
    if (key == '0' && g->ntab >= 10) app_key(a, '9' + 1, 0);
}

void app_key(App *a, uint32_t key, uint32_t mods)
{
    a->idle_t = 0;
    a->dirty = true;
    if (a->demo) {
        end_demo(a);
        return;
    }
    if (key == '0' + 10) {                 /* tenth column */
        Game *g = &a->g;
        if (g->ntab >= 10) {
            int t = g->tab0 + 9;
            a->focus_pile = t;
            a->focus_idx = g->p[t].n ? g->p[t].n - 1 : -1;
            if (a->held_pile >= 0) focus_activate(a); else fix_focus(a);
        }
        return;
    }
    ui_build(a);
    if (a->overlay != OV_NONE || a->screen != SCR_GAME) {
        if (key == 'q' && a->screen == SCR_TITLE && a->overlay == OV_NONE) { a->quit = true; return; }
        if (a->screen == SCR_SETTINGS && a->overlay == OV_NONE) {
            if (key == K_UP) { a->settings_index = (a->settings_index + 6) % 7; sound_play(SND_TICK, 0.5f, 1.3f); return; }
            if (key == K_DOWN) { a->settings_index = (a->settings_index + 1) % 7; sound_play(SND_TICK, 0.5f, 1.3f); return; }
            if (key == K_LEFT) { change_setting(a, a->settings_index, -1); return; }
            if (key == K_RIGHT || key == K_ENTER || key == ' ') { change_setting(a, a->settings_index, 1); return; }
            if (key == K_ESC || key == K_BACKSPACE) { do_action(a, ACT_BACK, 0); return; }
            return;
        }
        if (a->screen == SCR_PICK && a->overlay == OV_NONE) {
            int i = a->pick_index;
            if (key == K_LEFT) i = (i + V_COUNT - 1) % V_COUNT;
            else if (key == K_RIGHT) i = (i + 1) % V_COUNT;
            else if (key == K_UP || key == K_DOWN) i = (i + 4) % V_COUNT;
            else if (key == K_ENTER || key == ' ') { do_action(a, ACT_PLAY_VARIANT, i); return; }
            else if (key == K_ESC || key == K_BACKSPACE) { do_action(a, ACT_BACK, 0); return; }
            else if (key >= '1' && key <= '8') { do_action(a, ACT_PLAY_VARIANT, (int)(key - '1')); return; }
            if (i != a->pick_index) { a->pick_index = i; sound_play(SND_TICK, 0.5f, 1.3f); }
            return;
        }
        if (a->screen == SCR_HELP && a->overlay == OV_NONE) {
            if (key == K_LEFT) { do_action(a, ACT_PAGE_PREV, 0); return; }
            if (key == K_RIGHT) { do_action(a, ACT_PAGE_NEXT, 0); return; }
            if (key == K_ESC || key == K_BACKSPACE || key == K_ENTER || key == ' ' || key == '?') {
                do_action(a, ACT_BACK, 0);
                return;
            }
            return;
        }
        if (key == K_UP || key == K_LEFT || (key == K_TAB && (mods & KM_SHIFT))) { menu_step(a, -1); return; }
        if (key == K_DOWN || key == K_RIGHT || key == K_TAB) { menu_step(a, 1); return; }
        if (key == K_ENTER || key == ' ') {
            if (a->menu_index < 0) menu_step(a, 1);
            if (a->menu_index >= 0 && a->menu_index < a->nbuttons) {
                Button *b = &a->buttons[a->menu_index];
                do_action(a, b->action, b->arg);
            }
            return;
        }
        if (key == K_ESC || key == K_BACKSPACE) {
            if (a->overlay == OV_PAUSE) do_action(a, ACT_RESUME, 0);
            else if (a->overlay == OV_CONFIRM) do_action(a, ACT_CONFIRM_NO, 0);
            else if (a->overlay == OV_WIN) do_action(a, ACT_TITLE, 0);
            else if (a->screen != SCR_TITLE) do_action(a, ACT_BACK, 0);
            return;
        }
        if (a->overlay == OV_WIN && key == 'n') { do_action(a, ACT_NEW_DEAL, 0); return; }
        if (a->overlay == OV_PAUSE && (key == 'p' || key == 'u')) {
            do_action(a, ACT_RESUME, 0);
            if (key == 'u') app_undo(a);
            return;
        }
        if (a->screen == SCR_TITLE && a->overlay == OV_NONE) {
            if (key == 'n') { do_action(a, ACT_NEW_GAME, 0); return; }
            if (key == 'c') { do_action(a, ACT_CONTINUE, 0); return; }
            if (key == 's') { do_action(a, ACT_STATS, 0); return; }
            if (key == 'o') { do_action(a, ACT_SETTINGS, 0); return; }
            if (key == '?' || key == K_F1) { do_action(a, ACT_HELP, 0); return; }
        }
        if (a->screen == SCR_STATS && key == 'r' && a->overlay == OV_NONE) { do_action(a, ACT_RESET_STATS, 0); return; }
        return;
    }
    game_key(a, key, mods);
}

void app_mouse_move(App *a, float x, float y)
{
    a->mx = x;
    a->my = y;
    a->mouse_in = true;
    a->idle_t = 0;
    if (a->demo) return;
    int prev = a->hover;
    ui_build(a);
    a->hover = button_at(a, x, y);
    if (a->hover >= 0 && a->buttons[a->hover].focusable) a->menu_index = a->hover;
    if (a->hover != prev) a->dirty = true;
    if (a->screen != SCR_GAME || a->overlay) return;
    if (a->press_pile >= 0 && !a->dragging) {
        float dx = x - a->press_x, dy = y - a->press_y;
        if (dx * dx + dy * dy > 36) {
            a->dragging = true;
            a->keyboard_mode = false;
            a->held_pile = -1;
            sound_play(SND_PICK, 0.7f, 1.0f);
        }
    }
    if (a->dragging) {
        const Game *g = &a->g;
        Rect r = {x - a->grab_dx, y - a->grab_dy, (float)a->L.cw, (float)a->L.ch};
        float best = 0;
        a->drop_pile = -1;
        for (int p = 0; p < g->npiles; p++) {
            if (!game_can_move(g, a->press_pile, a->press_idx, p)) continue;
            float o = layout_drop_overlap(&a->L, g, p, r);
            if (o > best) { best = o; a->drop_pile = p; }
        }
        a->dirty = true;
    }
}

void app_mouse_down(App *a, float x, float y, int button)
{
    a->mx = x;
    a->my = y;
    a->idle_t = 0;
    if (a->demo) { end_demo(a); return; }
    ui_build(a);
    int b = button_at(a, x, y);
    if (b >= 0 && button == 0) {
        do_action(a, a->buttons[b].action, a->buttons[b].arg);
        return;
    }
    if (a->screen != SCR_GAME) return;
    if (a->overlay != OV_NONE) return;
    if (a->win_t > 0) { a->overlay = OV_WIN; a->overlay_t = 0; return; }
    a->keyboard_mode = false;
    Game *g = &a->g;
    int idx, pile = layout_hit(&a->L, g, x, y, &idx);
    if (pile < 0) { a->held_pile = -1; return; }
    if (g->p[pile].kind == PK_STOCK) {
        if (button == 0 && !app_player_move(a, (Move){MV_STOCK, 0, 0, 0})) invalid_feedback(a, -1, -1);
        return;
    }
    if (idx < 0) {
        /* an empty spot: drop a keyboard-held card there */
        if (a->held_pile >= 0) {
            int hp = a->held_pile, hi = a->held_idx;
            a->held_pile = -1;
            if (!app_player_move(a, (Move){MV_MOVE, (uint8_t)hp, (uint8_t)hi, (uint8_t)pile}))
                invalid_feedback(a, hp, hi);
        }
        return;
    }
    if (g->p[pile].kind == PK_WASTE) idx = g->p[pile].n - 1;
    if (button == 2) {                       /* right click: send it somewhere */
        if (game_can_lift(g, pile, idx)) try_smart(a, pile, idx);
        return;
    }
    if (!game_can_lift(g, pile, idx)) {
        /* pyramid: a selected card can pair with this one only if it is free */
        if (a->held_pile >= 0) {
            int hp = a->held_pile, hi = a->held_idx;
            a->held_pile = -1;
            if (!app_player_move(a, (Move){MV_MOVE, (uint8_t)hp, (uint8_t)hi, (uint8_t)pile}))
                invalid_feedback(a, hp, hi);
        }
        return;
    }
    a->press_pile = pile;
    a->press_idx = idx;
    a->press_x = x;
    a->press_y = y;
    a->grab_dx = x - a->vis[g->p[pile].c[idx]].x;
    a->grab_dy = y - a->vis[g->p[pile].c[idx]].y;
    a->drop_pile = -1;
}

void app_mouse_up(App *a, float x, float y, int button)
{
    (void)button;
    a->mx = x;
    a->my = y;
    if (a->press_pile < 0) return;
    Game *g = &a->g;
    int pile = a->press_pile, idx = a->press_idx;
    a->press_pile = -1;
    if (a->dragging) {
        a->dragging = false;
        int d = a->drop_pile;
        a->drop_pile = -1;
        if (d >= 0 && app_player_move(a, (Move){MV_MOVE, (uint8_t)pile, (uint8_t)idx, (uint8_t)d})) return;
        sound_play(SND_PLACE, 0.4f, 0.8f);       /* cards drift back */
        a->dirty = true;
        return;
    }
    /* a click */
    if (a->held_pile >= 0 && a->held_pile != pile) {
        int hp = a->held_pile, hi = a->held_idx;
        a->held_pile = -1;
        if (app_player_move(a, (Move){MV_MOVE, (uint8_t)hp, (uint8_t)hi, (uint8_t)pile})) return;
        invalid_feedback(a, hp, hi);
        return;
    }
    if (g->variant == V_PYRAMID) {
        int id = g->p[pile].c[idx];
        if (face_rank(g->face[id]) == 13) { try_smart(a, pile, idx); return; }
        if (a->held_pile == pile) { a->held_pile = -1; return; }
        a->held_pile = pile;                     /* select; the next click pairs */
        a->held_idx = idx;
        sound_play(SND_PICK, 0.6f, 1.1f);
        return;
    }
    a->held_pile = -1;
    try_smart(a, pile, idx);
}

void app_mouse_wheel(App *a, int dy)
{
    if (a->screen == SCR_SETTINGS) change_setting(a, a->settings_index, dy > 0 ? 1 : -1);
    else if (a->screen == SCR_HELP) do_action(a, dy > 0 ? ACT_PAGE_PREV : ACT_PAGE_NEXT, 0);
}

void app_mouse_leave(App *a)
{
    a->mouse_in = false;
    a->hover = -1;
    if (a->dragging) app_mouse_up(a, a->mx, a->my, 0);
    a->dirty = true;
}

/* ------------------------------------------------------------ lifecycle */

void app_init(App *a, bool headless)
{
    memset(a, 0, sizeof *a);
    a->headless = headless;
    a->undo = calloc(UNDO_MAX, sizeof(Game));
    a->ap = calloc(1, sizeof(Autoplayer));
    a->press_pile = a->held_pile = a->drop_pile = -1;
    a->hover = a->menu_index = -1;
    a->fx_rng = headless ? 0x1234567ull : (uint64_t)time(NULL) * 0x9E3779B97F4A7C15ull;
    a->seed_counter = headless ? 1 : (uint32_t)time(NULL);
    save_defaults(a);
    (void)save_load(a);
    a->game_live = a->has_saved_game;
    a->timer_on = a->game_live && a->counted;
    sound_set_volume(a->set.volume);
    a->screen = SCR_TITLE;
    a->dirty = true;
}

void app_shutdown(App *a)
{
    sr_canvas_free(&a->layer);
    a->layer_key = 0;
    gfx_cache_free();
    sr_canvas_free(&a->bg_dim);
    for (int v = 0; v < V_COUNT; v++) {
        sr_canvas_free(&a->mini[v]);
        a->mini_key[v] = 0;
    }
    if (a->demo) end_demo(a);
    app_save_now(a);
    cards_free(&a->cs);
    cards_free(&a->title_cs);
    sr_canvas_free(&a->bg);
    sr_canvas_free(&a->title_bg);
    sr_canvas_free(&a->title_src);
    for (int i = 0; i < TABLE_COUNT; i++) sr_canvas_free(&a->table_src[i]);
    free(a->undo);
    free(a->ap);
    a->undo = NULL;
    a->ap = NULL;
}

void app_render(App *a, sr_canvas *fb)
{
    if (fb->w != a->L.W || fb->h != a->L.H) {
        app_resize(a, fb->w, fb->h);
        update_vis(a, 0);              /* never show a frame of the old layout */
    }
    ui_build(a);
    draw_app(a, fb);
    a->dirty = false;
    a->frames++;
}

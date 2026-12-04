/* Reachability planner.
 *
 * Starting from every place Kilix can stand, a fixed menu of "macros"
 * (run left/right/still, jump held for so long, then steer, optionally jet
 * again) is simulated with the real physics.  Landing spots become new
 * states.  The result proves which pickups and whether the exit can be
 * reached, and the same graph, scored by distance to the exit, steers the
 * attract-mode demo player.
 *
 * Approximations: enemies are ignored, laser gates are assumed off, cracked
 * blocks are assumed shot, and every lift is treated as a ledge spread over
 * its whole path (you can always wait for it).
 */
#include "kilix_jpak.h"

#include <math.h>
#include <stdlib.h>
#include <string.h>
#include <stdio.h>
#include <time.h>

#define QX 8                         /* state x quantum, pixels */
#define MAX_STATES 6000
#define MAX_EDGES 160000
#define SIM_FRAMES 240
#define DECISION_COST 12            /* frames a decision is worth in plan distances */

typedef struct { int8_t dir, dir2; uint8_t j, j2, tap; } Macro;   /* tap: bot-only shuffle */

static Macro MACROS[128];
static int macro_count;

typedef struct { float x, y; bool water; } State;
typedef struct { int from, to; uint8_t macro, frames; } Edge;

typedef struct {
    int level_index;
    bool built;                      /* graph complete and scored */
    bool started;
    int head, next_macro;            /* BFS progress */
    Level L;                         /* lifts baked in as ledges */
    TileState ts;
    State states[MAX_STATES];
    int state_count;
    int *index;                      /* key -> state + 1 */
    Edge *edges;
    int edge_count;
    int dist[MAX_STATES];
    uint8_t touched[MAX_LH][MAX_LW];
} Plan;

static Plan *plans[LEVEL_COUNT];
static Plan *plan;                   /* the one the demo bot is using */

static void build_macros(void)
{
    if (macro_count) return;
    static const uint8_t J[] = {0, 7, 16, 30, 55, 95};
    static const uint8_t J2[] = {0, 40};
    for (int d = -1; d <= 1; d++)
        for (size_t a = 0; a < sizeof J; a++)
            for (int d2i = 0; d2i < 3; d2i++)
                for (size_t b = 0; b < sizeof J2; b++) {
                    int d2 = d2i == 0 ? d : d2i == 1 ? 0 : -d;
                    if (d == 0) d2 = d2i - 1;
                    if (d == 0 && J[a] == 0) continue;
                    if (J[a] == 0 && J2[b]) continue;
                    if (d != 0 && d2i == 2 && J[a] < 26) continue;
                    if (macro_count >= (int)(sizeof MACROS / sizeof MACROS[0])) return;
                    MACROS[macro_count++] = (Macro){(int8_t)d, (int8_t)d2, J[a], J2[b], 0};
                }
}

static int state_key(const Level *L, float x, float y, bool water)
{
    int qx = (int)floorf(x / QX);
    int row = (int)floorf((y + PH * .5f) / TILE);
    if (qx < 0) qx = 0;
    if (qx >= L->w * TILE / QX) qx = L->w * TILE / QX - 1;
    if (row < 0) row = 0;
    if (row >= L->h) row = L->h - 1;
    return ((water ? 1 : 0) * L->h + row) * (L->w * TILE / QX) + qx;
}

static void macro_input(const Macro *m, int f, bool water, Input *in, bool *prev_jump)
{
    memset(in, 0, sizeof *in);
    if (m->tap) {
        in->left = f < m->tap && m->dir < 0;
        in->right = f < m->tap && m->dir > 0;
        *prev_jump = false;
        return;
    }
    int d = f < m->j || m->j == 0 ? m->dir : m->dir2;
    if (m->j == 0) d = m->dir;
    in->left = d < 0;
    in->right = d > 0;
    bool jump;
    if (water) {
        jump = f < m->j + m->j2 && (f % 10) < 2;
    } else {
        jump = f < m->j;
        if (m->j2 && f >= m->j + 4 && f < m->j + 4 + m->j2) jump = true;
    }
    in->jump = jump;
    in->jump_pressed = jump && !*prev_jump;
    *prev_jump = jump;
}

static void touch(Plan *p, const Player *pl)
{
    int x0 = (int)floorf(pl->x / TILE), x1 = (int)floorf((pl->x + PW - .01f) / TILE);
    int y0 = (int)floorf(pl->y / TILE), y1 = (int)floorf((pl->y + PH - .01f) / TILE);
    for (int y = y0; y <= y1; y++)
        for (int x = x0; x <= x1; x++)
            if (x >= 0 && y >= 0 && x < p->L.w && y < p->L.h) p->touched[y][x] = 1;
}

/* Returns 1 on a safe landing (out = new state), 0 otherwise. */
static int simulate(Plan *p, const State *s, const Macro *m, State *out, int *frames)
{
    Player pl;
    phys_player_reset(&pl, s->x, s->y);
    pl.grounded = !s->water;
    bool prev_jump = false;
    int quiet = 0;
    for (int f = 0; f < SIM_FRAMES; f++) {
        Input in;
        macro_input(m, f, pl.in_water, &in, &prev_jump);
        PhysEvents ev;
        phys_player_step(&p->L, &p->ts, NULL, 0, &pl, &in, TICK_DT, &ev);
        if (pl.y > (float)(p->L.h * TILE) + 8) return 0;
        if (phys_hazard(&p->L, NULL, pl.x + 1, pl.y + 1, PW - 2, PH - 2)) return 0;
        if (phys_rect_touches(&p->L, pl.x + 2, pl.y + 6, PW - 4, PH - 6, T_LIQUID)) return 0;
        touch(p, &pl);
        int inputs_end = m->j + 4 + m->j2;
        /* a plain walk lasts long enough to reach the next state cell */
        int min_frames = m->j ? 2 : 9;
        if (f > min_frames && pl.grounded && f >= m->j) {
            out->x = pl.x; out->y = pl.y; out->water = false;
            *frames = f + 1;
            return 1;
        }
        if (pl.in_water && f > inputs_end) {
            if (fabsf(pl.vy) < 40 && ++quiet > 20) {
                out->x = pl.x; out->y = pl.y; out->water = true;
                *frames = f + 1;
                return 1;
            }
        }
    }
    return 0;
}

static void bake_lifts(Level *L)
{
    for (int i = 0; i < L->ent_count; i++) {
        const EntSpawn *s = &L->ents[i];
        if (s->kind != E_PLAT_H && s->kind != E_PLAT_V) continue;
        int span = s->arg > 0 ? s->arg : 3;
        if (s->kind == E_PLAT_H) {
            int left = s->x, right = s->x + span - 1;
            for (int n = 1; n <= 8; n++) {
                int cx = s->x - n;
                if (cx < 0 || phys_solid_at(L, NULL, cx, s->y)) break;
                left = cx;
            }
            for (int n = 1; n <= 8; n++) {
                int cx = s->x + span - 1 + n;
                if (cx >= L->w || phys_solid_at(L, NULL, cx, s->y)) break;
                right = cx;
            }
            for (int x = left; x <= right; x++)
                if (L->t[s->y][x] == T_EMPTY || L->t[s->y][x] == T_BACK) L->t[s->y][x] = T_PLATFORM;
        } else {
            int top = s->y, bottom = s->y;
            for (int n = 1; n <= 8; n++) {
                bool blocked = false;
                for (int k = 0; k < span; k++)
                    if (s->y - n - 1 < 0 || phys_solid_at(L, NULL, s->x + k, s->y - n - 1)) blocked = true;
                if (blocked) break;
                top = s->y - n;
            }
            for (int n = 1; n <= 9; n++) {
                bool blocked = false;
                for (int k = 0; k < span; k++)
                    if (s->y + n >= L->h || phys_solid_at(L, NULL, s->x + k, s->y + n) ||
                        phys_tile(L, s->x + k, s->y + n) == T_LIQUID) blocked = true;
                if (blocked) break;
                bottom = s->y + n;
            }
            for (int y = top; y <= bottom; y += 2)
                for (int k = 0; k < span; k++)
                    if (L->t[y][s->x + k] == T_EMPTY || L->t[y][s->x + k] == T_BACK)
                        L->t[y][s->x + k] = T_PLATFORM;
        }
    }
}

static int add_state(Plan *p, float x, float y, bool water)
{
    int key = state_key(&p->L, x, y, water);
    if (p->index[key]) return p->index[key] - 1;
    if (p->state_count >= MAX_STATES) return -1;
    int id = p->state_count++;
    p->states[id] = (State){x, y, water};
    p->index[key] = id + 1;
    return id;
}

static bool plan_begin(Plan *p, const Level *src)
{
    build_macros();
    p->L = *src;
    bake_lifts(&p->L);
    memset(&p->ts, 0, sizeof p->ts);
    for (int y = 0; y < p->L.h; y++)
        for (int x = 0; x < p->L.w; x++)
            if (p->L.t[y][x] == T_CRACKED) p->ts.state[y][x] = 2;
    size_t keys = (size_t)2 * (size_t)p->L.h * (size_t)(p->L.w * TILE / QX);
    free(p->index);
    p->index = calloc(keys, sizeof *p->index);
    if (!p->edges) p->edges = malloc(sizeof *p->edges * MAX_EDGES);
    if (!p->index || !p->edges) return false;
    p->state_count = 0;
    p->edge_count = 0;
    p->head = 0;
    p->next_macro = 0;
    p->built = false;
    p->started = true;
    p->level_index = src->index;
    memset(p->touched, 0, sizeof p->touched);
    float sx = (float)(src->spawn_x * TILE + (TILE - PW) / 2);
    float sy = (float)((src->spawn_y + 1) * TILE - PH);
    add_state(p, sx, sy, false);
    return true;
}

/* Scores every state by its number of macros from the exit. */
static void plan_finish(Plan *p)
{
    for (int i = 0; i < p->state_count; i++) p->dist[i] = 1 << 28;
    int ex = p->L.exit_x, ey = p->L.exit_y;
    for (int i = 0; i < p->state_count; i++) {
        const State *s = &p->states[i];
        int tx = (int)floorf((s->x + PW / 2) / TILE), ty = (int)floorf((s->y + PH / 2) / TILE);
        if (abs(tx - ex) <= 1 && (ty == ey || ty == ey - 1)) p->dist[i] = 0;
    }
    /* Dijkstra on the reversed graph.  A macro costs its frames plus a
     * fixed price for the decision, so a short step toward the exit is
     * progress too (the bot can stop between two laser gates). */
    int n = p->state_count;
    int *head = malloc(sizeof *head * (size_t)n);
    int *next = malloc(sizeof *next * (size_t)(p->edge_count ? p->edge_count : 1));
    typedef struct { int key, node; } HeapItem;
    HeapItem *heap = malloc(sizeof *heap * (size_t)(p->edge_count + n + 1));
    if (head && next && heap) {
        for (int i = 0; i < n; i++) head[i] = -1;
        for (int e = 0; e < p->edge_count; e++) {
            next[e] = head[p->edges[e].to];
            head[p->edges[e].to] = e;
        }
        /* a binary min-heap; stale items are skipped when popped */
        int size = 0;
        for (int i = 0; i < n; i++) if (p->dist[i] == 0) heap[size++] = (HeapItem){0, i};
        while (size > 0) {
            HeapItem top = heap[0];
            heap[0] = heap[--size];
            for (int k = 0;;) {
                int l = 2 * k + 1, r = l + 1, m = k;
                if (l < size && heap[l].key < heap[m].key) m = l;
                if (r < size && heap[r].key < heap[m].key) m = r;
                if (m == k) break;
                HeapItem t = heap[k]; heap[k] = heap[m]; heap[m] = t;
                k = m;
            }
            if (top.key > p->dist[top.node]) continue;
            for (int e = head[top.node]; e >= 0; e = next[e]) {
                const Edge *ed = &p->edges[e];
                int cand = top.key + ed->frames + DECISION_COST;
                if (cand >= p->dist[ed->from] || size >= p->edge_count + n) continue;
                p->dist[ed->from] = cand;
                int k = size++;
                heap[k] = (HeapItem){cand, ed->from};
                while (k > 0 && heap[(k - 1) / 2].key > heap[k].key) {
                    HeapItem t = heap[k]; heap[k] = heap[(k - 1) / 2]; heap[(k - 1) / 2] = t;
                    k = (k - 1) / 2;
                }
            }
        }
    }
    free(head);
    free(next);
    free(heap);
    free(p->index);
    p->index = NULL;
    p->built = true;
}

static double now_ms(void)
{
    struct timespec t;
    clock_gettime(CLOCK_MONOTONIC, &t);
    return t.tv_sec * 1000.0 + t.tv_nsec / 1e6;
}

/* Simulates macros for up to `budget_ms` of wall time (<= 0: to the end).
 * Returns true once the plan is complete. */
static bool plan_step(Plan *p, double budget_ms)
{
    if (p->built) return true;
    double deadline = budget_ms > 0 ? now_ms() + budget_ms : 0;
    int since_check = 0;
    while (p->head < p->state_count) {
        State s = p->states[p->head];
        while (p->next_macro < macro_count) {
            if (deadline > 0 && ++since_check >= 4) {
                since_check = 0;
                if (now_ms() > deadline) return false;
            }
            int m = p->next_macro++;
            State out;
            int frames = 0;
            if (!simulate(p, &s, &MACROS[m], &out, &frames)) continue;
            int to = add_state(p, out.x, out.y, out.water);
            if (to < 0 || to == p->head) continue;
            if (p->edge_count < MAX_EDGES)
                p->edges[p->edge_count++] = (Edge){p->head, to, (uint8_t)m,
                                                   (uint8_t)(frames > 255 ? 255 : frames)};
        }
        p->head++;
        p->next_macro = 0;
    }
    plan_finish(p);
    return true;
}

/* The cached plan for a level, started if need be. */
static Plan *plan_for(int index, const Level *level)
{
    if (index < 0 || index >= LEVEL_COUNT) return NULL;
    Plan *p = plans[index];
    if (!p) {
        p = calloc(1, sizeof *p);
        if (!p) return NULL;
        plans[index] = p;
    }
    if (!p->started) {
        static Level parsed;
        char err[96];
        if (!level) {
            if (!level_parse(index, &parsed, err, sizeof err)) return NULL;
            level = &parsed;
        }
        if (!plan_begin(p, level)) return NULL;
    }
    return p;
}

void bot_prepare(int level_index, double budget_ms)
{
    Plan *p = plan_for(level_index, NULL);
    if (p) plan_step(p, budget_ms);
}

static bool touched_any(const Plan *p, int x, int y, int w, int h)
{
    for (int ty = y; ty < y + h; ty++)
        for (int tx = x; tx < x + w; tx++)
            if (tx >= 0 && ty >= 0 && tx < p->L.w && ty < p->L.h && p->touched[ty][tx]) return true;
    return false;
}

void validate_reach(const Level *L, Reach *out)
{
    memset(out, 0, sizeof *out);
    Plan *p = calloc(1, sizeof *p);
    if (!p) return;
    if (!plan_begin(p, L)) { free(p->index); free(p->edges); free(p); return; }
    plan_step(p, 0);
    out->states = p->state_count;
    out->exit_reachable = touched_any(p, L->exit_x, L->exit_y, 1, 1);
    for (int i = 0; i < L->ent_count; i++) {
        const EntSpawn *s = &L->ents[i];
        bool hit = touched_any(p, s->x, s->y, 1, 1);
        if ((s->kind == E_RELIC || s->kind == E_BOLT) && !hit && out->missing_count < 16) {
            out->missing_x[out->missing_count] = s->x;
            out->missing_y[out->missing_count++] = s->y;
        }
        if (s->kind == E_RELIC) { out->relics_total++; if (hit) out->relics_reachable++; }
        else if (s->kind == E_BOLT) { out->bolts_total++; if (hit) out->bolts_reachable++; }
        else if (s->kind == E_CHECKPOINT) {
            out->checkpoints_total++;
            if (touched_any(p, s->x, s->y - 1, 1, 2)) out->checkpoints_reachable++;
        }
    }
    free(p->index);
    free(p->edges);
    free(p);
}

/* ------------------------------------------------------------ demo bot */

static struct {
    bool active_macro;
    Macro m;
    int frame;
    bool prev_jump;
    float stuck_timer, last_x;
    int fallback_dir;
    int last_state, repeats;
    int settle;                      /* ticks spent settling on the ground */
    int wait;                        /* ticks spent waiting for a lift or a laser */
    int recent[8], recent_at;        /* states stood on lately (+1; 0 = none) */
    int quiet, drift;                /* swimming: calm ticks, ticks drifted */
    int target;                      /* state the running macro should reach */
} bot;

void bot_reset(void)
{
    memset(&bot, 0, sizeof bot);
    bot.fallback_dir = 1;
    bot.last_state = -1;
    plan = NULL;
}

void bot_shutdown(void)
{
    for (int i = 0; i < LEVEL_COUNT; i++) {
        if (!plans[i]) continue;
        free(plans[i]->index);
        free(plans[i]->edges);
        free(plans[i]);
        plans[i] = NULL;
    }
    plan = NULL;
}

static int nearest_state(float x, float y, bool water)
{
    int best = -1;
    float bd = 1e9f;
    for (int i = 0; i < plan->state_count; i++) {
        const State *s = &plan->states[i];
        if (s->water != water) continue;
        float dx = s->x - x, dy = s->y - y;
        float d = dx * dx + dy * dy * 4;
        if (d < bd) { bd = d; best = i; }
    }
    return bd < 24 * 24 ? best : -1;
}

/* The best macro from a state; `skip` > 0 passes over that many of the
 * best choices, so a bot that keeps landing in one place tries another. */
static int choose_macro(int state, int skip)
{
    int best = -1, best_dist = 1 << 28;
    if (skip > 0) {
        int seen = 0, fallback = -1;
        for (int round = 0; round < 2 && best < 0; round++)
            for (int e = 0; e < plan->edge_count; e++) {
                const Edge *ed = &plan->edges[e];
                if (ed->from != state || plan->dist[ed->to] >= plan->dist[state] + 1) continue;
                if (fallback < 0) fallback = ed->macro;
                if (seen++ == skip) { best = ed->macro; break; }
            }
        return best >= 0 ? best : fallback;
    }
    for (int e = 0; e < plan->edge_count; e++) {
        const Edge *ed = &plan->edges[e];
        if (ed->from != state) continue;
        int d = plan->dist[ed->to];
        /* prefer shorter jumps when equally good */
        if (d < best_dist || (d == best_dist && best >= 0 &&
                              MACROS[ed->macro].j + MACROS[ed->macro].j2 <
                              MACROS[best].j + MACROS[best].j2)) {
            best_dist = d;
            best = ed->macro;
        }
    }
    return best;
}

/* ------------------------------------------------------- timed look-ahead
 *
 * The plan is built on a still world.  Before committing to a macro the bot
 * replays it from where Kilix really is, against the lifts and laser gates
 * as they will move (both are pure functions of time), and only takes it if
 * it lands safely somewhere closer to the exit.  Otherwise it waits.  This
 * absorbs the plan's 8-pixel quantisation (springs amplify it) and makes
 * the timing the plan ignores explicit. */

#define WAIT_POLL 3                  /* ticks between look-aheads while waiting */
#define WAIT_GIVE_UP (60 * 9)        /* longest wait before acting blindly */
#define SIDEWAYS_SLACK 60            /* plan-distance a blocked bot may give up */
#define COMFORT_TICKS 9              /* a timed move must work this long */

static bool level_moves(void);

typedef struct { bool ok, exit; float x, y; bool water; int frames; } Outcome;

/* Everything that moves on its own, as the look-ahead sees it. */
typedef struct {
    Player pl;
    Entity lifts[64];
    int owner[64];
    int n;
    float clock;                     /* laser clock */
} World;

static void world_take(World *w)
{
    w->n = 0;
    /* movers keep the order ents_step gives them, so `riding` stays valid */
    for (int i = 0; i < G.ent_count && w->n < 64; i++) {
        const Entity *e = &G.ents[i];
        if (!e->active || (e->kind != E_PLAT_H && e->kind != E_PLAT_V)) continue;
        w->owner[w->n] = i;
        w->lifts[w->n++] = *e;
    }
    w->pl = G.player;
    w->clock = G.ts.laser_clock;
}

/* One tick, in the game's order: terrain clock, lifts, then Kilix.
 * Returns false if he dies. */
static bool world_step(World *w, const Input *in)
{
    Mover mv[64];
    w->clock += TICK_DT;
    G.ts.laser_clock = w->clock;
    for (int k = 0; k < w->n; k++) {
        Entity *e = &w->lifts[k];
        float ox = e->x, oy = e->y;
        ents_lift_step(e, TICK_DT);
        mv[k] = (Mover){e->x, e->y, e->w, e->h, (e->x - ox) / TICK_DT, (e->y - oy) / TICK_DT, w->owner[k]};
    }
    PhysEvents ev;
    Player *pl = &w->pl;
    phys_player_step(&G.level, &G.ts, mv, w->n, pl, in, TICK_DT, &ev);
    return !(phys_rect_touches(&G.level, pl->x + 2, pl->y + 6, PW - 4, PH - 6, T_LIQUID) ||
             phys_hazard(&G.level, &G.ts, pl->x + 1, pl->y + 1, PW - 2, PH - 2) ||
             pl->y > (float)(G.level.h * TILE) + 8);
}

static bool at_exit(const Player *pl)
{
    float ex = (float)(G.level.exit_x * TILE) - 4, ey = (float)(G.level.exit_y * TILE) - 16;
    return G.exit_open && pl->x < ex + 24 && pl->x + PW > ex && pl->y < ey + 32 && pl->y + PH > ey;
}

/* After a macro the bot lets go of the keys: follow Kilix until he stops
 * (momentum can carry him off a narrow ledge, a belt or spring can move
 * him) and report where he really ends up. */
static bool world_settle(World *w, Outcome *o)
{
    Input none;
    memset(&none, 0, sizeof none);
    int still = 0, quiet = 0;
    for (int f = 0; f < 150; f++) {
        const Player *pl = &w->pl;
        /* swimming: drift until quiet, as the planner's water states do */
        if (pl->in_water && !pl->grounded) {
            quiet = fabsf(pl->vy) < 40 ? quiet + 1 : 0;
            if (quiet > 20) break;
        }
        if (!world_step(w, &none)) return false;
        if (at_exit(pl)) { o->exit = true; break; }
        /* riding a lift counts as settled: the bot decides on board */
        if (pl->grounded && (fabsf(pl->vx) < 4 || pl->riding >= 0)) {
            if (++still >= 4 || pl->riding >= 0) break;
        } else {
            still = 0;
        }
    }
    o->x = w->pl.x; o->y = w->pl.y;
    o->water = w->pl.in_water && !w->pl.grounded;
    return o->exit || w->pl.grounded || w->pl.in_water;
}

/* Plays macro `m` in `w` exactly as bot_think will (same inputs, same
 * end condition), then lets Kilix settle. */
static Outcome world_run(World *w, const Macro *m)
{
    Outcome o = {0};
    const float clock_saved = G.ts.laser_clock;
    bool prev_jump = false;
    int min_frames = m->j ? 2 : 9;
    for (int f = 0; f <= SIM_FRAMES; f++) {
        bool grounded_before = w->pl.grounded, water_before = w->pl.in_water;
        Input in;
        macro_input(m, f, water_before, &in, &prev_jump);
        if (!world_step(w, &in)) break;
        if (at_exit(&w->pl)) {
            o.ok = o.exit = true;
            o.x = w->pl.x; o.y = w->pl.y;
            o.frames = f + 1;
            break;
        }
        bool done = m->tap ? f + 1 >= m->tap :
                    (f + 1 > min_frames && grounded_before && f + 1 >= m->j) ||
                    f + 1 > SIM_FRAMES ||
                    (water_before && f + 1 > m->j + m->j2 + 30);
        if (done) {
            o.frames = f + 1;
            o.ok = world_settle(w, &o);
            break;
        }
    }
    G.ts.laser_clock = clock_saved;
    return o;
}

static Outcome lookahead(const Macro *m)
{
    static World w;
    world_take(&w);
    return world_run(&w, m);
}

/* The plan distance of an outcome (-1 at the exit, huge if it failed). */
static int outcome_score(const Outcome *o, int *landing)
{
    if (!o->ok) return 1 << 29;
    if (o->exit) { *landing = -1; return -1; }
    int ls = nearest_state(o->x, o->y, o->water);
    if (ls < 0) return 1 << 29;
    *landing = ls;
    return plan->dist[ls];
}

/* Scores a macro tried for real: the plan distance of where it lands. */
static int timed_score(const Macro *m, int *frames, int *landing)
{
    Outcome o = lookahead(m);
    *frames = o.frames;
    return outcome_score(&o, landing);
}

/* Stuck on a spot the plan rounded to its neighbour (springs make a pixel
 * matter): try shuffling a few pixels first, then each of the plan's
 * macros from there.  Returns a tap macro, or a zero tap if none helps. */
static Macro nudge(int s)
{
    static const uint8_t TAPS[] = {1, 2, 3, 5, 8};
    static World w0, w1, w2;
    world_take(&w0);
    for (size_t t = 0; t < sizeof TAPS; t++)
        for (int dir = -1; dir <= 1; dir += 2) {
            Macro tap = {(int8_t)dir, (int8_t)dir, 0, 0, TAPS[t]};
            w1 = w0;
            Outcome o1 = world_run(&w1, &tap);
            int l1 = -1;
            if (!o1.ok || outcome_score(&o1, &l1) > plan->dist[s] ||
                fabsf(o1.x - w0.pl.x) < .25f) continue;
            if (o1.exit) return tap;
            for (int e = 0; e < plan->edge_count; e++) {
                const Edge *ed = &plan->edges[e];
                if (ed->from != s && ed->from != l1) continue;
                w2 = w1;
                Outcome o2 = world_run(&w2, &MACROS[ed->macro]);
                int l2 = -1;
                if (outcome_score(&o2, &l2) < plan->dist[s]) return tap;
            }
        }
    return (Macro){0, 0, 0, 0, 0};
}

/* ------------------------------------------------- timing measurement
 *
 * For the rules test: every time the bot commits to a macro on a stage with
 * lifts or laser gates, count for how many consecutive ticks from now the
 * same macro would still have worked.  The smallest such window over a run
 * is the tightest timing the route asks of a player. */

#define WINDOW_CAP 30
static bool measuring;
static int min_window = WINDOW_CAP;
static float min_window_x, min_window_y;

#define HISTORY 90
static World history[HISTORY];
static int history_at, history_len;

/* True once the demo bot's plan for the current stage is complete. */
bool bot_ready(void)
{
    return plan && plan->built && plan->level_index == G.level.index;
}

void bot_measure(bool on)
{
    measuring = on;
    history_len = 0;
    min_window = WINDOW_CAP;
    min_window_x = min_window_y = 0;
}

int bot_min_window(float *x, float *y)
{
    if (x) *x = min_window_x;
    if (y) *y = min_window_y;
    return min_window;
}

/* The lifts and the laser clock of the last ticks, so a move can also be
 * replayed as if Kilix had arrived a little earlier. */
static void history_push(void)
{
    world_take(&history[history_at]);
    history_at = (history_at + 1) % HISTORY;
    if (history_len < HISTORY) history_len++;
}

/* Does macro `m`, started `k` ticks from now (k < 0: in the past, from the
 * same spot), still reach plan distance `target_d`? */
static bool works_at(const Macro *m, int k, int target_d)
{
    static World w;
    world_take(&w);
    if (k < 0) {
        const World *h = &history[(history_at + HISTORY - 1 + k) % HISTORY];
        Player pl = w.pl;
        w = *h;
        w.pl = pl;
    }
    Input none;
    memset(&none, 0, sizeof none);
    const float clock_saved = G.ts.laser_clock;
    bool alive = true;
    for (int i = 0; i < k && alive; i++) alive = world_step(&w, &none);
    Outcome o = {0};
    if (alive) o = world_run(&w, m);
    G.ts.laser_clock = clock_saved;
    int landing = -1;
    return alive && outcome_score(&o, &landing) <= target_d;
}

/* The start window around now: ticks earlier and later the same move
 * would still have worked, contiguous with now. */
static void measure_window(const Macro *m, int target_d)
{
    int width = 0;
    for (int k = 0; k < WINDOW_CAP && works_at(m, k, target_d); k++) width++;
    for (int k = -1; k >= -(history_len - 1) && width < WINDOW_CAP && works_at(m, k, target_d); k--)
        width++;
    if (width < min_window) {
        min_window = width;
        min_window_x = G.player.x;
        min_window_y = G.player.y;
    }
}

/* Is standing still here safe for the next few polls (a laser gate may
 * be about to fire on this spot)? */
static bool still_safe(void)
{
    static World w;
    Input none;
    memset(&none, 0, sizeof none);
    const float clock_saved = G.ts.laser_clock;
    world_take(&w);
    bool alive = true;
    for (int i = 0; i < WAIT_POLL * 3 + 6 && alive; i++) alive = world_step(&w, &none);
    G.ts.laser_clock = clock_saved;
    return alive;
}

static bool recently(int state)
{
    for (int i = 0; i < 8; i++) if (bot.recent[i] == state + 1) return true;
    return false;
}

/* The best macro that works right now from state `s`, or -1 to wait.  With
 * `wide` every macro is tried, not only the plan's edges out of `s`; with
 * `sideways` a move to a new spot a little farther away is accepted too
 * (a cracked block the plan counts on may come into the line of fire). */
static int choose_timed(int s, bool wide, bool sideways, int *target)
{
    typedef struct { int m, d, frames, landing; } Cand;
    static Cand cand[128];
    static uint8_t tried[128];
    int count = 0, limit = plan->dist[s] + (sideways ? SIDEWAYS_SLACK : 0);
    memset(tried, 0, sizeof tried);
    for (int pass = 0; pass < 2; pass++) {
        if (pass == 1 && (!wide || count > 0)) break;
        for (int e = 0; e < (pass ? macro_count : plan->edge_count); e++) {
            int m;
            if (pass == 0) {
                const Edge *ed = &plan->edges[e];
                if (ed->from != s) continue;
                m = ed->macro;
            } else {
                m = e;
            }
            if (tried[m]) continue;
            tried[m] = 1;
            int frames = 0, landing = -1;
            int d = timed_score(&MACROS[m], &frames, &landing);
            if (d >= limit) continue;
            if (sideways && d >= plan->dist[s] && (landing == s || recently(landing))) continue;
            cand[count++] = (Cand){m, d, frames, landing};
        }
    }
    /* best first: closest to the exit, then quickest */
    for (int i = 1; i < count; i++)
        for (int j = i; j > 0 && (cand[j].d < cand[j - 1].d ||
                                  (cand[j].d == cand[j - 1].d && cand[j].frames < cand[j - 1].frames)); j--) {
            Cand t = cand[j]; cand[j] = cand[j - 1]; cand[j - 1] = t;
        }
    /* where lifts and gates move, prefer a move that would also work a
     * few ticks later: a person needs some slack, and so does the demo */
    bool timed = level_moves();
    for (int i = 0; i < count; i++) {
        if (timed) {
            bool comfy = true;
            for (int k = 1; k < COMFORT_TICKS && comfy; k++) comfy = works_at(&MACROS[cand[i].m], k, cand[i].d);
            if (!comfy) continue;
        }
        *target = cand[i].landing;
        return cand[i].m;
    }
    return -1;
}

/* Aims at the nearest enemy in a clear line of fire (the blaster aims in
 * any direction, like the mouse does). */
static void aim_shots(Input *in)
{
    const Player *p = &G.player;
    float px = p->x + PW / 2, py = p->y + 6;
    float best = 150.0f * 150.0f;
    for (int i = 0; i < G.ent_count; i++) {
        const Entity *e = &G.ents[i];
        if (!e->active || e->kind < E_CRAWLER || e->kind > E_SENTINEL) continue;
        float ex = e->x + e->w / 2, ey = e->y + e->h / 2;
        float dx = ex - px, dy = ey - py, d2 = dx * dx + dy * dy;
        if (d2 >= best) continue;
        float len = sqrtf(d2);
        bool clear = true;
        for (float k = 4; k < len && clear; k += 4)
            if (phys_solid_at(&G.level, &G.ts, (int)floorf((px + dx / len * k) / TILE),
                              (int)floorf((py + dy / len * k) / TILE))) clear = false;
        if (!clear) continue;
        best = d2;
        in->aim_valid = true;
        in->aim_x = ex;
        in->aim_y = ey;
        in->shoot = true;
    }
    if (G.level.kind == LK_BOSS && G.boss.active && !G.boss.defeated) {
        float dx = G.boss.x + G.boss.w / 2 - px;
        if (dx * (float)p->facing > 0) in->shoot = true;
    }
}

/* Does anything on this stage move on a timer (lifts, laser gates)? */
static bool level_moves(void)
{
    static int cached_index = -1;
    static bool cached;
    if (cached_index == G.level.index) return cached;
    cached = false;
    for (int i = 0; i < G.ent_count && !cached; i++)
        if (G.ents[i].kind == E_PLAT_H || G.ents[i].kind == E_PLAT_V) cached = true;
    for (int y = 0; y < G.level.h && !cached; y++)
        for (int x = 0; x < G.level.w; x++)
            if (G.level.t[y][x] == T_LASER) { cached = true; break; }
    cached_index = G.level.index;
    return cached;
}

/* While blocked: the plan assumes cracked blocks are shot, so find one in
 * clear line of fire and aim at it.  Returns true if it fired. */
static bool shoot_cracked(Input *in, bool shoot_prev)
{
    const Player *p = &G.player;
    float cx = p->x + PW * .5f, cy = p->y + 6;
    int ptx = (int)floorf(cx / TILE), pty = (int)floorf(cy / TILE);
    float best = 1e9f, bx = 0, by = 0;
    for (int ty = pty - 10; ty <= pty + 10; ty++)
        for (int tx = ptx - 12; tx <= ptx + 12; tx++) {
            if (tx < 0 || ty < 0 || tx >= G.level.w || ty >= G.level.h) continue;
            if (G.level.t[ty][tx] != T_CRACKED || G.ts.state[ty][tx] == 2) continue;
            float gx = (float)(tx * TILE + 8), gy = (float)(ty * TILE + 8);
            float dx = gx - cx, dy = gy - cy, len = sqrtf(dx * dx + dy * dy);
            if (len >= best || len < 1) continue;
            /* walk the ray: the first solid cell must be this block */
            bool clear = false;
            for (float k = 2; k <= len + 8; k += 3) {
                int rx = (int)floorf((cx + dx / len * k) / TILE);
                int ry = (int)floorf((cy + dy / len * k) / TILE);
                if (phys_solid_at(&G.level, &G.ts, rx, ry)) { clear = rx == tx && ry == ty; break; }
            }
            if (clear) { best = len; bx = gx; by = gy; }
        }
    if (best > 1e8f) return false;
    in->aim_valid = true;
    in->aim_x = bx;
    in->aim_y = by;
    in->shoot = true;
    in->shoot_pressed = !shoot_prev;
    return true;
}

/* Guardian fights: keep a working distance, aim every bolt at the
 * guardian, and hop over anything that comes close. */
static void boss_fight(Input *in, bool shoot_prev)
{
    const Player *p = &G.player;
    const Boss *b = &G.boss;
    float px = p->x + PW / 2, py = p->y + PH / 2;
    float bx = b->x + b->w / 2, by = b->y + b->h / 2;
    float left = 3.0f * TILE, right = (float)(G.level.w - 3) * TILE;
    float want = bx + (px < bx ? -110.0f : 110.0f);
    if (want < left || want > right) want = bx + (px < bx ? 110.0f : -110.0f);
    /* a stunned Thornback is open: close in and land on it */
    if (b->type == BOSS_THORNBACK && b->vulnerable) want = bx;
    want = want < left ? left : want > right ? right : want;
    if (want > px + 8) in->right = true;
    else if (want < px - 8) in->left = true;
    bool danger = fabsf(bx - px) < b->w * .5f + 40 && fabsf(by - py) < b->h * .5f + 40;
    for (int i = 0; i < MAX_SHOTS && !danger; i++) {
        const Shot *s = &G.shots[i];
        if (!s->active || !s->hostile) continue;
        float dx = s->x - px, dy = s->y - py;
        if (dx * dx + dy * dy < 48 * 48 && dx * s->vx < 0) danger = true;
    }
    for (int i = 0; i < G.ent_count && !danger; i++) {
        const Entity *e = &G.ents[i];
        if (!e->active || e->kind < E_DEBRIS) continue;
        float dx = e->x + e->w / 2 - px, dy = e->y + e->h / 2 - py;
        if (dx * dx + dy * dy < 44 * 44) danger = true;
    }
    /* lobbed seeds: step out from under wherever one will come down */
    for (int i = 0; i < MAX_SHOTS; i++) {
        const Shot *sh = &G.shots[i];
        if (!sh->active || !sh->hostile || sh->kind != 3) continue;
        float x = sh->x, y = sh->y, vy = sh->vy;
        for (float t = 0; t < 1.2f; t += TICK_DT) {
            vy += 300 * TICK_DT;
            x += sh->vx * TICK_DT;
            y += vy * TICK_DT;
            if (vy > 0 && y >= p->y) {
                if (fabsf(x - px) < 22) {
                    bool go_right = x < px;
                    if (px > right - 24) go_right = false;
                    if (px < left + 24) go_right = true;
                    in->right = go_right;
                    in->left = !go_right;
                }
                break;
            }
        }
    }
    /* a rolling guardian (Thornback) sweeps the floor: jet up as it comes
     * and fly back over it, so it passes underneath quickly */
    bool rolling = b->type == BOSS_THORNBACK && boss_is_attacking() &&
                   (float)b->dir * (px - bx) > 0 && fabsf(px - bx) < b->w * .5f + 150;
    if (b->type == BOSS_THORNBACK && boss_is_telling() && b->sweep > .5f &&
        fabsf(px - bx) < b->w * .5f + 120) {
        /* it is about to roll: make room first */
        bool go_right = px > bx;
        if (px > right - 24) go_right = false;
        if (px < left + 24) go_right = true;
        in->right = go_right;
        in->left = !go_right;
    }
    bool submerged = p->in_water && p->y > b->y + b->h - 4;
    if (rolling && submerged) {
        /* down in the pool it rolls right over him: stay under */
        in->left = in->right = false;
        in->jump = false;
        bot.frame = 0;
    } else if (rolling) {
        in->left = b->dir > 0;
        in->right = b->dir < 0;
        in->jump = true;
        bot.frame = 0;
    } else if (b->type == BOSS_THORNBACK && b->vulnerable && fabsf(px - bx) < b->w * .5f + 50) {
        in->jump = py > b->y - 20;        /* climb above it, then drop on it */
        bot.frame = 0;
    } else if (p->in_water && fabsf(want - px) > 24 &&
               !(b->type == BOSS_THORNBACK && boss_is_telling())) {
        /* swim out of a pool toward where it wants to be */
        bot.frame++;
        in->jump = bot.frame % 10 < 3;
    } else if (danger && !(submerged && b->type == BOSS_THORNBACK)) {
        bot.frame++;
        in->jump = bot.frame % 40 < 22;
    } else {
        bot.frame = 0;
    }
    in->jump_pressed = in->jump && !bot.prev_jump;
    bot.prev_jump = in->jump;
    in->aim_valid = true;
    in->aim_x = bx;
    in->aim_y = by;
    in->shoot = !boss_is_intro() && !boss_is_faded();
    in->shoot_pressed = in->shoot && !shoot_prev;
}

void bot_think(Input *in)
{
    const Player *p = &G.player;
    bool shoot_prev = in->shoot;
    memset(in, 0, sizeof *in);
    if (!plan || plan->level_index != G.level.index) plan = plan_for(G.level.index, &G.level);
    /* headless runs plan in one go so they stay deterministic; the live
     * demo spreads the work over frames and walks on instinct meanwhile */
    if (plan && !plan->built) plan_step(plan, G.headless ? 0 : 4.0);
    if (G.dead) return;
    if (measuring && plan && plan->built) history_push();
    if (G.level.kind == LK_BOSS && G.boss.active && !G.boss.defeated) {
        bot.active_macro = false;
        boss_fight(in, shoot_prev);
        return;
    }
    if (!plan) return;
    if (!bot.active_macro && p->grounded && !p->in_water) {
        /* the plan assumes a still start and a full tank: settle first,
         * unless the floor is giving way */
        int under = phys_tile(&G.level, (int)floorf((p->x + PW / 2) / TILE),
                              (int)floorf((p->y + PH + 1) / TILE));
        bool hurry = under == T_CRUMBLE || under == T_CONV_L || under == T_CONV_R;
        if (!hurry && bot.settle < 30 &&
            (p->fuel < p->max_fuel - .02f || fabsf(p->vx) > 4)) {
            bot.settle++;
            aim_shots(in);
            in->shoot_pressed = in->shoot && !shoot_prev;
            return;
        }
    }
    /* tossed about with nothing to do (a spring keeps bouncing him):
     * steer with whatever macro lands best from here */
    if (!bot.active_macro && !p->grounded && !p->in_water && plan->built &&
        p->air_time > .4f && (bot.frame++ % 10) == 0) {
        int best = -1, best_d = 1 << 28, best_frames = 1 << 28, target = -1;
        for (int m = 0; m < macro_count; m++) {
            int frames = 0, landing = -1;
            int d = timed_score(&MACROS[m], &frames, &landing);
            if (d < best_d || (d == best_d && frames < best_frames)) {
                best = m; best_d = d; best_frames = frames; target = landing;
            }
        }
        if (best >= 0 && best_d < (1 << 28)) {
            bot.m = MACROS[best];
            bot.frame = 0;
            bot.active_macro = true;
            bot.prev_jump = false;
            bot.target = target;
        }
    }
    /* after a stroke, drift until calm (the look-ahead assumes the same) */
    if (!bot.active_macro && p->in_water && !p->grounded) {
        bot.quiet = fabsf(p->vy) < 40 ? bot.quiet + 1 : 0;
        if (bot.quiet <= 20 && bot.drift++ < 150) {
            aim_shots(in);
            in->shoot_pressed = in->shoot && !shoot_prev;
            return;
        }
    } else {
        bot.quiet = bot.drift = 0;
    }
    if (!bot.active_macro && (p->grounded || p->in_water)) {
        bot.settle = 0;
        int s = plan->built ? nearest_state(p->x, p->y, p->in_water && !p->grounded) : -1;
        int m = -1;
        if (s >= 0 && plan->dist[s] < (1 << 28) && bot.wait < WAIT_GIVE_UP) {
            /* poll while waiting; look wider once a lift or gate cycle passed */
            /* with no lift or laser gate on the stage nothing will change by
             * waiting: widen the search at once */
            int patience = level_moves() ? 60 * 3 : 12;
            bool wide = bot.wait >= patience && bot.wait % 30 == patience % 30;
            bool sideways = wide && bot.wait >= patience + 60;
            if (bot.wait % WAIT_POLL == 0 || wide)
                m = choose_timed(s, wide, sideways, &bot.target);
            /* never wait where a gate is about to fire: step anywhere safe */
            if (m < 0 && bot.wait % WAIT_POLL == 0 && !still_safe()) {
                int best = -1, best_d = 1 << 28, best_frames = 1 << 28;
                for (int k = 0; k < macro_count; k++) {
                    int frames = 0, landing = -1;
                    int d = timed_score(&MACROS[k], &frames, &landing);
                    if (d < best_d || (d == best_d && frames < best_frames)) {
                        best = k; best_d = d; best_frames = frames; bot.target = landing;
                    }
                }
                if (best_d < (1 << 28)) m = best;
            }
            if (m < 0 && sideways) {
                Macro t = nudge(s);
                if (t.tap) {
                    if (getenv("KILIX_JPAK_BOT_TRACE"))
                        fprintf(stderr, "bot: lv=%d at (%.2f,%.0f) s=%d nudge %d x%d\n",
                                G.level.index, p->x, p->y, s, t.dir, t.tap);
                    bot.m = t;
                    bot.frame = 0;
                    bot.active_macro = true;
                    bot.prev_jump = false;
                    bot.wait = 0;
                    macro_input(&bot.m, bot.frame++, p->in_water, in, &bot.prev_jump);
                    if (bot.frame >= t.tap) bot.active_macro = false;
                    return;
                }
            }
            if (m < 0) {
                bot.wait++;
                if (shoot_cracked(in, shoot_prev)) return;
                aim_shots(in);
                in->shoot_pressed = in->shoot && !shoot_prev;
                return;
            }
            if (getenv("KILIX_JPAK_BOT_TRACE"))
                fprintf(stderr, "bot: lv=%d at (%.0f,%.0f) s=%d d=%d waited=%d macro=%d[%d,%d,%d,%d] -> s=%d d=%d\n",
                        G.level.index, p->x, p->y, s, plan->dist[s], bot.wait, m, MACROS[m].dir,
                        MACROS[m].dir2, MACROS[m].j, MACROS[m].j2, bot.target,
                        bot.target >= 0 ? plan->dist[bot.target] : -1);
            if (measuring && level_moves())
                measure_window(&MACROS[m], bot.target >= 0 ? plan->dist[bot.target] : -1);
            bot.wait = 0;
            bot.repeats = 0;
            bot.last_state = s;
            bot.recent[bot.recent_at] = s + 1;
            bot.recent_at = (bot.recent_at + 1) % 8;
        } else {
            if (getenv("KILIX_JPAK_BOT_TRACE"))
                fprintf(stderr, "bot: lv=%d at (%.0f,%.0f) s=%d blind (wait=%d)\n",
                        G.level.index, p->x, p->y, s, bot.wait);
            if (s >= 0 && s == bot.last_state) bot.repeats++;
            else bot.repeats = 0;
            bot.last_state = s;
            m = s >= 0 ? choose_macro(s, bot.repeats >= 2 ? bot.repeats - 1 : 0) : -1;
            bot.wait = 0;
        }
        if (m >= 0 && plan->dist[s] < (1 << 28)) {
            bot.m = MACROS[m];
            bot.frame = 0;
            bot.active_macro = true;
            bot.prev_jump = false;
        } else {
            /* off the map of known states: walk toward the exit */
            int dir = G.level.exit_x * TILE > p->x ? 1 : -1;
            bot.m = (Macro){(int8_t)dir, (int8_t)dir, 30, 0, 0};
            bot.frame = 0;
            bot.active_macro = true;
        }
    }
    if (bot.active_macro) {
        macro_input(&bot.m, bot.frame, p->in_water, in, &bot.prev_jump);
        bot.frame++;
        int min_frames = bot.m.j ? 2 : 9;
        if (bot.m.tap) {
            if (bot.frame >= bot.m.tap) bot.active_macro = false;
        } else if ((bot.frame > min_frames && p->grounded && bot.frame >= bot.m.j) || bot.frame > SIM_FRAMES) {
            bot.active_macro = false;
        }
        if (p->in_water && bot.frame > bot.m.j + bot.m.j2 + 30) bot.active_macro = false;
    }
    /* each shot kicks Kilix back: hold fire in the air so a jump lands
     * where the look-ahead said it would */
    bool airborne = bot.active_macro && (bot.m.j > 0 || !p->grounded);
    if (!airborne) aim_shots(in);
    in->shoot_pressed = in->shoot && !shoot_prev;
}

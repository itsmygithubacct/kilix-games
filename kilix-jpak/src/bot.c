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

#define QX 8                         /* state x quantum, pixels */
#define MAX_STATES 6000
#define MAX_EDGES 160000
#define SIM_FRAMES 240

typedef struct { int8_t dir, dir2; uint8_t j, j2; } Macro;

static Macro MACROS[128];
static int macro_count;

typedef struct { float x, y; bool water; } State;
typedef struct { int from, to; uint8_t macro; } Edge;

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
                    MACROS[macro_count++] = (Macro){(int8_t)d, (int8_t)d2, J[a], J2[b]};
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
static int simulate(Plan *p, const State *s, const Macro *m, State *out)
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
            return 1;
        }
        if (pl.in_water && f > inputs_end) {
            if (fabsf(pl.vy) < 40 && ++quiet > 20) {
                out->x = pl.x; out->y = pl.y; out->water = true;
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
    bool changed = true;
    for (int pass = 0; changed && pass < 400; pass++) {
        changed = false;
        for (int e = 0; e < p->edge_count; e++) {
            const Edge *ed = &p->edges[e];
            int cand = p->dist[ed->to] + 1;
            if (cand < p->dist[ed->from]) { p->dist[ed->from] = cand; changed = true; }
        }
    }
    free(p->index);
    p->index = NULL;
    p->built = true;
}

/* Runs up to `budget` macro simulations (budget <= 0: to the end).
 * Returns true once the plan is complete. */
static bool plan_step(Plan *p, int budget)
{
    if (p->built) return true;
    while (p->head < p->state_count) {
        State s = p->states[p->head];
        while (p->next_macro < macro_count) {
            if (budget > 0 && budget-- == 0) return false;
            int m = p->next_macro++;
            State out;
            if (!simulate(p, &s, &MACROS[m], &out)) continue;
            int to = add_state(p, out.x, out.y, out.water);
            if (to < 0 || to == p->head) continue;
            if (p->edge_count < MAX_EDGES)
                p->edges[p->edge_count++] = (Edge){p->head, to, (uint8_t)m};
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

void bot_prepare(int level_index, int budget)
{
    Plan *p = plan_for(level_index, NULL);
    if (p) plan_step(p, budget);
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
} bot;

void bot_reset(void)
{
    memset(&bot, 0, sizeof bot);
    bot.fallback_dir = 1;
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

static int choose_macro(int state)
{
    int best = -1, best_dist = 1 << 28;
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

static void aim_shots(Input *in)
{
    const Player *p = &G.player;
    float px = p->x + PW / 2, py = p->y + PH / 2;
    for (int i = 0; i < G.ent_count; i++) {
        const Entity *e = &G.ents[i];
        if (!e->active || e->kind < E_CRAWLER || e->kind > E_SENTINEL) continue;
        float dx = e->x + e->w / 2 - px, dy = e->y + e->h / 2 - py;
        if (fabsf(dy) < 14 && dx * (float)p->facing > 0 && fabsf(dx) < 140) {
            in->shoot = true;
            return;
        }
    }
    if (G.level.kind == LK_BOSS && G.boss.active && !G.boss.defeated) {
        float dx = G.boss.x + G.boss.w / 2 - px;
        if (dx * (float)p->facing > 0) in->shoot = true;
    }
}

void bot_think(Input *in)
{
    const Player *p = &G.player;
    bool shoot_prev = in->shoot;
    memset(in, 0, sizeof *in);
    if (!plan || plan->level_index != G.level.index) plan = plan_for(G.level.index, &G.level);
    /* headless runs plan in one go so they stay deterministic; the live
     * demo spreads the work over frames and walks on instinct meanwhile */
    if (plan && !plan->built) plan_step(plan, G.headless ? 0 : 90);
    if (!plan || G.dead) return;
    if (!bot.active_macro && (p->grounded || p->in_water)) {
        int s = plan->built ? nearest_state(p->x, p->y, p->in_water && !p->grounded) : -1;
        int m = s >= 0 ? choose_macro(s) : -1;
        if (m >= 0 && plan->dist[s] < (1 << 28)) {
            bot.m = MACROS[m];
            bot.frame = 0;
            bot.active_macro = true;
            bot.prev_jump = false;
        } else {
            /* off the map of known states: walk toward the exit */
            int dir = G.level.exit_x * TILE > p->x ? 1 : -1;
            bot.m = (Macro){(int8_t)dir, (int8_t)dir, 30, 0};
            bot.frame = 0;
            bot.active_macro = true;
        }
    }
    if (bot.active_macro) {
        macro_input(&bot.m, bot.frame, p->in_water, in, &bot.prev_jump);
        bot.frame++;
        int min_frames = bot.m.j ? 2 : 9;
        if ((bot.frame > min_frames && p->grounded && bot.frame >= bot.m.j) || bot.frame > SIM_FRAMES)
            bot.active_macro = false;
        if (p->in_water && bot.frame > bot.m.j + bot.m.j2 + 30) bot.active_macro = false;
    }
    aim_shots(in);
    in->shoot_pressed = in->shoot && !shoot_prev;
}

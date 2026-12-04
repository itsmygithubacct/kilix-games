/* Pickups, lifts, enemies and shots. */
#include "kilix_jpak.h"

#include <math.h>
#include <string.h>

static const char *const NAMES[E_KIND_COUNT] = {
    [E_NONE] = "none", [E_BOLT] = "bolt", [E_RELIC] = "relic",
    [E_HEART] = "heart", [E_CHECKPOINT] = "beacon", [E_EXIT] = "exit gate",
    [E_ONEUP] = "extra life", [E_HINT] = "hint", [E_PLAT_H] = "lift",
    [E_PLAT_V] = "elevator", [E_CRAWLER] = "crawler", [E_HOPPER] = "hopper",
    [E_TURRET] = "turret", [E_BAT] = "glow bat", [E_SPORE] = "spore pod",
    [E_BEETLE] = "shell beetle", [E_SENTINEL] = "sentinel orb",
    [E_DRIPPER] = "drip crystal", [E_BOSS] = "boss", [E_DEBRIS] = "debris",
    [E_SHOCKWAVE] = "shockwave", [E_ORB] = "orb",
};

const char *ent_name(int kind)
{
    return kind >= 0 && kind < E_KIND_COUNT && NAMES[kind] ? NAMES[kind] : "?";
}

static bool box_overlap(float ax, float ay, float aw, float ah,
                        float bx, float by, float bw, float bh)
{
    return ax < bx + bw && bx < ax + aw && ay < by + bh && by < ay + ah;
}

static bool solid(int tx, int ty)
{
    return phys_solid_at(&G.level, &G.ts, tx, ty);
}

static bool ground_at(float x, float y)
{
    int tx = (int)floorf(x / TILE), ty = (int)floorf(y / TILE);
    return solid(tx, ty) || phys_tile(&G.level, tx, ty) == T_PLATFORM;
}

bool ents_stompable(const Entity *e)
{
    switch (e->kind) {
    case E_CRAWLER: case E_HOPPER: case E_BAT: case E_BEETLE: case E_TURRET:
        return !(e->kind == E_TURRET && e->dir < 0);   /* ceiling turrets: no */
    default:
        return false;
    }
}

static bool is_enemy(int kind)
{
    return kind >= E_CRAWLER && kind <= E_DRIPPER;
}

void ents_spawn_all(void)
{
    memset(G.ents, 0, sizeof G.ents);
    G.ent_count = 0;
    int relic = 0;
    const Level *L = &G.level;
    for (int i = 0; i < L->ent_count && G.ent_count < MAX_ENTITIES; i++) {
        const EntSpawn *s = &L->ents[i];
        Entity *e = &G.ents[G.ent_count++];
        memset(e, 0, sizeof *e);
        e->active = true;
        e->kind = s->kind;
        e->spawn_index = i;
        e->arg = s->arg;
        float tx = (float)(s->x * TILE), ty = (float)(s->y * TILE);
        e->dir = -1;
        switch (s->kind) {
        case E_BOLT: e->w = 8; e->h = 8; e->x = tx + 4; e->y = ty + 4; break;
        case E_RELIC:
            e->w = 12; e->h = 12; e->x = tx + 2; e->y = ty + 2;
            e->arg = relic++;
            break;
        case E_HEART: case E_ONEUP: e->w = 10; e->h = 10; e->x = tx + 3; e->y = ty + 4; break;
        case E_CHECKPOINT: e->w = 12; e->h = 32; e->x = tx + 2; e->y = ty - 16; break;
        case E_EXIT: e->w = 24; e->h = 32; e->x = tx - 4; e->y = ty - 16; break;
        case E_HINT: e->w = 16; e->h = 16; e->x = tx; e->y = ty; break;
        case E_PLAT_H: {
            int span = s->arg > 0 ? s->arg : 3;
            e->w = (float)(span * TILE); e->h = 8;
            e->x = tx; e->y = ty + 4;
            int left = 0, right = 0;
            for (int n = 1; n <= 8; n++) {
                int cx = s->x - n;
                if (cx < 0 || phys_solid_at(L, NULL, cx, s->y)) break;
                left = n;
            }
            for (int n = 1; n <= 8; n++) {
                int cx = s->x + span - 1 + n;
                if (cx >= L->w || phys_solid_at(L, NULL, cx, s->y)) break;
                right = n;
            }
            e->home_x = tx - (float)(left * TILE);
            e->home_y = tx + (float)(right * TILE);
            e->dir = 1;
            e->vx = 46;
            break;
        }
        case E_PLAT_V: {
            int span = s->arg > 0 ? s->arg : 3;
            e->w = (float)(span * TILE); e->h = 8;
            e->x = tx; e->y = ty + 4;
            int up = 0, down = 0;
            for (int n = 1; n <= 9; n++) {
                bool blocked = false;
                for (int k = 0; k < span; k++)
                    if (s->y - n < 0 || phys_solid_at(L, NULL, s->x + k, s->y - n)) blocked = true;
                if (blocked) break;
                up = n;
            }
            for (int n = 1; n <= 9; n++) {
                bool blocked = false;
                for (int k = 0; k < span; k++)
                    if (s->y + n >= L->h || phys_solid_at(L, NULL, s->x + k, s->y + n) ||
                        phys_tile(L, s->x + k, s->y + n) == T_LIQUID) blocked = true;
                if (blocked) break;
                down = n;
            }
            if (up > 0) up--;     /* leave headroom under ceilings */
            e->home_x = ty + 4 - (float)(up * TILE);
            e->home_y = ty + 4 + (float)(down * TILE);
            e->dir = -1;
            e->vy = -40;
            break;
        }
        case E_CRAWLER: e->w = 14; e->h = 11; e->x = tx + 1; e->y = ty + 5; e->hp = 1; e->vx = -32; break;
        case E_HOPPER: e->w = 13; e->h = 13; e->x = tx + 1; e->y = ty + 3; e->hp = 2; e->t = 1.0f; break;
        case E_TURRET:
            e->w = 14; e->h = 11; e->x = tx + 1; e->hp = 3;
            if (s->y > 0 && phys_solid_at(L, NULL, s->x, s->y - 1) &&
                !phys_solid_at(L, NULL, s->x, s->y + 1)) {
                e->dir = -1; e->y = ty;           /* hangs from the ceiling */
            } else {
                e->dir = 1; e->y = ty + 5;
            }
            e->t = 1.0f + (float)(i % 3) * .4f;
            break;
        case E_BAT: e->w = 14; e->h = 10; e->x = tx + 1; e->y = ty + 2; e->hp = 1; break;
        case E_SPORE: e->w = 14; e->h = 14; e->x = tx + 1; e->y = ty + 1; e->hp = 2; e->t = (float)i; break;
        case E_BEETLE: e->w = 18; e->h = 12; e->x = tx - 1; e->y = ty + 4; e->hp = 3; e->vx = -24; break;
        case E_SENTINEL: e->w = 14; e->h = 14; e->x = tx + 1; e->y = ty + 1; e->hp = 3; e->t = 1.5f; break;
        case E_DRIPPER: e->w = 10; e->h = 14; e->x = tx + 3; e->y = ty; e->hp = 99; break;
        case E_BOSS:
            e->active = false;
            boss_init(L->boss, tx, ty);
            break;
        default: break;
        }
        e->home_x = (e->kind == E_PLAT_H || e->kind == E_PLAT_V) ? e->home_x : e->x;
        if (e->kind != E_PLAT_V && e->kind != E_PLAT_H) e->home_y = e->y;
        if (e->kind == E_RELIC && (G.profile.level[G.level_index].relics & (1u << e->arg)))
            e->state = 1;   /* found on an earlier run: drawn as a ghost */
    }
}

static void explode(Entity *e)
{
    float cx = e->x + e->w / 2, cy = e->y + e->h / 2;
    game_spawn_particles(cx, cy, 16, PART_DEBRIS, 0x94a3b8, 150, .9f);
    game_spawn_particles(cx, cy, 10, PART_SPARK, 0xfbbf24, 170, .4f);
    game_spawn_particles(cx, cy, 6, PART_SMOKE, 0x57534e, 30, .8f);
    sound_play(SFX_EXPLODE, .6f, .9f + fxrand() * .2f);
    game_shake(2.5f);
}

static int enemy_points(int kind)
{
    switch (kind) {
    case E_CRAWLER: return 100;
    case E_BAT: return 150;
    case E_HOPPER: return 200;
    case E_SPORE: return 200;
    case E_TURRET: return 250;
    case E_BEETLE: return 300;
    case E_SENTINEL: return 300;
    default: return 100;
    }
}

Entity *ent_alloc(int kind)
{
    for (int i = 0; i < G.ent_count; i++)
        if (!G.ents[i].active && G.ents[i].kind >= E_DEBRIS) {
            memset(&G.ents[i], 0, sizeof G.ents[i]);
            G.ents[i].kind = (uint8_t)kind;
            G.ents[i].active = true;
            return &G.ents[i];
        }
    if (G.ent_count >= MAX_ENTITIES) return NULL;
    Entity *e = &G.ents[G.ent_count++];
    memset(e, 0, sizeof *e);
    e->kind = (uint8_t)kind;
    e->active = true;
    e->spawn_index = -1;
    return e;
}

void ents_damage(Entity *e, int amount, float from_x)
{
    if (!e->active || !is_enemy(e->kind) || e->kind == E_DRIPPER) return;
    e->hp -= amount;
    e->flash = .12f;
    e->vx += (e->x + e->w / 2 > from_x ? 1 : -1) * 30.0f;
    if (e->hp > 0) {
        sound_play(SFX_ENEMY_HIT, .5f, 1.0f + fxrand() * .1f);
        return;
    }
    e->active = false;
    G.kills_level++;
    explode(e);
    game_add_score(enemy_points(e->kind), e->x, e->y - 4);
}

void shot_fire(float x, float y, float vx, float vy, bool hostile, int kind)
{
    for (int i = 0; i < MAX_SHOTS; i++) {
        Shot *s = &G.shots[i];
        if (s->active) continue;
        s->active = true;
        s->hostile = hostile;
        s->x = x; s->y = y; s->vx = vx; s->vy = vy;
        s->kind = kind;
        s->life = hostile ? 4.0f : .5f;
        return;
    }
}

static void break_cracked(int tx, int ty)
{
    if (tx < 0 || ty < 0 || tx >= G.level.w || ty >= G.level.h) return;
    if (G.level.t[ty][tx] != T_CRACKED || G.ts.state[ty][tx] == 2) return;
    G.ts.state[ty][tx] = 2;
    G.ts.timer[ty][tx] = 1e9f;
    float cx = (float)(tx * TILE + 8), cy = (float)(ty * TILE + 8);
    game_spawn_particles(cx, cy, 14, PART_DEBRIS, 0xa8a29e, 130, .8f);
    sound_play(SFX_BREAK, .6f, 1.0f);
    game_shake(1.5f);
    game_add_score(20, cx, cy);
}

void shots_step(float dt)
{
    Player *p = &G.player;
    for (int i = 0; i < MAX_SHOTS; i++) {
        Shot *s = &G.shots[i];
        if (!s->active) continue;
        s->life -= dt;
        if (s->kind == 3) s->vy += 300 * dt;   /* lobbed seeds */
        s->x += s->vx * dt;
        s->y += s->vy * dt;
        if (s->life <= 0) { s->active = false; continue; }
        int tx = (int)floorf(s->x / TILE), ty = (int)floorf(s->y / TILE);
        if (phys_solid_at(&G.level, &G.ts, tx, ty)) {
            if (!s->hostile) {
                break_cracked(tx, ty);
                game_spawn_particles(s->x - s->vx * dt, s->y - s->vy * dt, 4, PART_SPARK,
                                     0x67e8f9, 60, .2f);
            } else {
                game_spawn_particles(s->x, s->y, 3, PART_SPARK, 0xfca5a5, 40, .2f);
            }
            s->active = false;
            continue;
        }
        if (s->hostile) {
            if (!G.dead && box_overlap(s->x - 2, s->y - 2, 4, 4, p->x + 1, p->y + 1, PW - 2, PH - 2)) {
                s->active = false;
                game_hurt("shot");
            }
            continue;
        }
        /* player bolt vs enemies */
        for (int j = 0; j < G.ent_count; j++) {
            Entity *e = &G.ents[j];
            if (!e->active || !is_enemy(e->kind)) continue;
            if (!box_overlap(s->x - 2, s->y - 2, 4, 4, e->x, e->y, e->w, e->h)) continue;
            s->active = false;
            if (e->kind == E_DRIPPER) {
                game_spawn_particles(s->x, s->y, 3, PART_SPARK, 0xe9d5ff, 40, .2f);
                break;
            }
            /* shell beetles shrug off bolts from the front */
            if (e->kind == E_BEETLE && ((s->vx < 0) == (e->vx > 0) || fabsf(s->vx) < 1) &&
                fabsf(s->vx) > 1) {
                game_spawn_particles(s->x, s->y, 5, PART_SPARK, 0xfde68a, 80, .25f);
                sound_play(SFX_ZAP, .4f, 1.6f);
                e->flash = .05f;
                break;
            }
            ents_damage(e, 1, s->x);
            break;
        }
        if (s->active && G.level.kind == LK_BOSS && !G.boss.defeated &&
            boss_shot_hits(s->x, s->y, s->vx, s->vy))
            s->active = false;
    }
}

static bool player_overlaps(const Entity *e, float pad)
{
    const Player *p = &G.player;
    return !G.dead && box_overlap(p->x + pad, p->y + pad, PW - pad * 2, PH - pad * 2,
                                  e->x, e->y, e->w, e->h);
}

static void walker_step(Entity *e, float speed, float dt)
{
    if (e->stun > 0) { e->stun -= dt; return; }
    float dir = e->vx < 0 ? -1.0f : 1.0f;
    e->vx = dir * speed;
    float nx = e->x + e->vx * dt;
    float front = dir > 0 ? nx + e->w : nx;
    int ftx = (int)floorf(front / TILE);
    int fty = (int)floorf((e->y + e->h - 2) / TILE);
    bool wall = solid(ftx, fty);
    bool ledge = !ground_at(front, e->y + e->h + 2);
    bool hazard = phys_tile(&G.level, ftx, (int)floorf((e->y + e->h + 2) / TILE)) == T_SPIKE_UP ||
                  phys_tile(&G.level, ftx, fty) == T_SPIKE_UP;
    if (wall || ledge || hazard) { e->vx = -e->vx; return; }
    e->x = nx;
}

static void gravity_body(Entity *e, float dt)
{
    e->vy += 1100 * dt;
    if (e->vy > 420) e->vy = 420;
    e->x += e->vx * dt;
    if (phys_rect_hits_solid(&G.level, &G.ts, e->x, e->y, e->w, e->h)) {
        e->x -= e->vx * dt;
        e->vx = -e->vx * .5f;
    }
    e->y += e->vy * dt;
    e->grounded = false;
    if (phys_rect_hits_solid(&G.level, &G.ts, e->x, e->y, e->w, e->h) ||
        (e->vy > 0 && ground_at(e->x + e->w / 2, e->y + e->h) &&
         phys_tile(&G.level, (int)floorf((e->x + e->w / 2) / TILE),
                   (int)floorf((e->y + e->h) / TILE)) == T_PLATFORM &&
         fmodf(e->y + e->h, TILE) < 6)) {
        if (e->vy > 0) {
            e->y = floorf((e->y + e->h) / TILE) * TILE - e->h;
            e->grounded = true;
            e->vx *= .5f;
        } else {
            e->y = floorf(e->y / TILE + 1) * TILE;
        }
        e->vy = 0;
    }
}

static bool line_of_sight(float x0, float y0, float x1, float y1)
{
    float dx = x1 - x0, dy = y1 - y0;
    float len = sqrtf(dx * dx + dy * dy);
    int steps = (int)(len / 8) + 1;
    for (int i = 1; i < steps; i++) {
        float t = (float)i / (float)steps;
        if (solid((int)floorf((x0 + dx * t) / TILE), (int)floorf((y0 + dy * t) / TILE)))
            return false;
    }
    return true;
}

static void enemy_step(Entity *e, float dt)
{
    Player *p = &G.player;
    float px = p->x + PW / 2, py = p->y + PH / 2;
    float ex = e->x + e->w / 2, ey = e->y + e->h / 2;
    float dx = px - ex, dy = py - ey;
    float dist = sqrtf(dx * dx + dy * dy);
    /* far-away machines idle so nothing ambushes from off screen */
    bool awake = fabsf(dx) < G.view_w * .62f + 32 && fabsf(dy) < G.view_h * .7f + 32;
    if (e->flash > 0) e->flash -= dt;
    e->t2 += dt;
    switch (e->kind) {
    case E_CRAWLER:
        if (awake) walker_step(e, 34, dt);
        break;
    case E_BEETLE:
        if (awake) walker_step(e, 24, dt);
        break;
    case E_HOPPER:
        if (!awake) break;
        if (e->grounded || e->vy == 0) {
            e->t -= dt;
            e->state = e->t < .3f ? 1 : 0;     /* crouch tell */
            if (e->t <= 0 && dist < 170) {
                e->vy = -330 - frand() * 60;
                e->vx = (dx > 0 ? 1 : -1) * (50 + frand() * 30);
                e->t = 1.1f + frand() * .6f;
                e->grounded = false;
            }
        }
        gravity_body(e, dt);
        if (e->y > G.level.h * TILE + 40) e->active = false;
        break;
    case E_TURRET:
        if (!awake) break;
        e->t -= dt;
        e->state = e->t < .45f ? 1 : 0;
        if (e->t <= 0) {
            e->t = 1.9f + frand() * .5f;
            if (dist < 210 && line_of_sight(ex, ey, px, py)) {
                float sp = G.settings.difficulty == DIFF_EASY ? 95.0f
                         : G.settings.difficulty == DIFF_HARD ? 150.0f : 120.0f;
                shot_fire(ex, ey + (e->dir > 0 ? -2 : 2), dx / dist * sp, dy / dist * sp, true, 1);
                sound_play(SFX_ZAP, .35f, 1.2f);
            }
        }
        break;
    case E_BAT:
        if (e->state == 0) {
            if (dist < 115 && awake && py > ey - 8) { e->state = 1; e->t = 0; }
        } else if (e->state == 1) {
            e->t += dt;
            float tx = px + sinf(e->t * 4) * 14, ty = py - 4;
            e->vx += ((tx - ex) * 3.2f - e->vx) * clampf(dt * 2.5f, 0, 1);
            e->vy += ((ty - ey) * 3.2f - e->vy) * clampf(dt * 2.5f, 0, 1);
            e->vx = clampf(e->vx, -95, 95); e->vy = clampf(e->vy, -95, 95);
            e->x += e->vx * dt; e->y += e->vy * dt;
            if (e->t > 2.6f) e->state = 2;
        } else {
            float hx = e->home_x - e->x, hy = e->home_y - e->y;
            float hd = sqrtf(hx * hx + hy * hy);
            if (hd < 2) { e->x = e->home_x; e->y = e->home_y; e->state = 0; e->vx = e->vy = 0; }
            else { e->x += hx / hd * 70 * dt; e->y += hy / hd * 70 * dt; }
        }
        break;
    case E_SPORE:
        e->t += dt;
        e->x = e->home_x + sinf(e->t * .9f) * 10;
        e->y = e->home_y + sinf(e->t * 1.7f) * 22;
        break;
    case E_SENTINEL:
        if (!awake) break;
        if (dist < 160) {
            e->vx += (dx / (dist + 1) * 42 - e->vx) * clampf(dt * 1.5f, 0, 1);
            e->vy += (dy / (dist + 1) * 42 - e->vy) * clampf(dt * 1.5f, 0, 1);
        } else {
            e->vx *= 1 - clampf(dt * 2, 0, 1);
            e->vy *= 1 - clampf(dt * 2, 0, 1);
        }
        e->x += e->vx * dt;
        if (phys_rect_hits_solid(&G.level, &G.ts, e->x, e->y, e->w, e->h)) { e->x -= e->vx * dt; e->vx = 0; }
        e->y += e->vy * dt;
        if (phys_rect_hits_solid(&G.level, &G.ts, e->x, e->y, e->w, e->h)) { e->y -= e->vy * dt; e->vy = 0; }
        e->t -= dt;
        e->state = e->t < .5f ? 1 : 0;
        if (e->t <= 0) {
            e->t = 2.6f + frand() * .6f;
            if (dist < 180 && line_of_sight(ex, ey, px, py)) {
                shot_fire(ex, ey, dx / dist * 105, dy / dist * 105, true, 2);
                sound_play(SFX_ZAP, .35f, .9f);
            }
        }
        break;
    case E_DRIPPER:
        if (e->state == 0) {
            if (awake && fabsf(dx) < 22 && dy > 0 && dy < 200 &&
                line_of_sight(ex, ey + 8, ex, py)) { e->state = 1; e->t = .35f; }
        } else if (e->state == 1) {
            e->t -= dt;
            if (e->t <= 0) { e->state = 2; e->vy = 0; }
        } else if (e->state == 2) {
            e->vy += 900 * dt;
            e->y += e->vy * dt;
            if (solid((int)floorf(ex / TILE), (int)floorf((e->y + e->h) / TILE)) ||
                e->y > G.level.h * TILE) {
                game_spawn_particles(ex, e->y + e->h, 10, PART_DEBRIS, 0xc4b5fd, 110, .6f);
                sound_play(SFX_BREAK, .35f, 1.5f);
                e->state = 3; e->t = 2.8f;
                e->y = -1000;
            }
        } else {
            e->t -= dt;
            if (e->t <= 0) { e->state = 0; e->x = e->home_x; e->y = e->home_y; }
        }
        break;
    default:
        break;
    }

    /* contact with Kilix */
    if (!player_overlaps(e, 1)) return;
    if (e->kind == E_DRIPPER && e->state < 2) return;
    bool falling = p->vy > 40 && p->y + PH - p->vy * TICK_DT <= e->y + 6;
    if (ents_stompable(e) && falling) {
        p->vy = G.in.jump ? -360 : -250;
        p->jet_ready = false;
        p->jump_cut_ready = G.in.jump;
        sound_play(SFX_STOMP, .6f, 1.0f);
        game_spawn_particles(p->x + PW / 2, p->y + PH, 8, PART_SPARK, 0xfef08a, 90, .3f);
        if (e->kind == E_BEETLE || e->kind == E_TURRET || e->kind == E_HOPPER)
            ents_damage(e, e->kind == E_HOPPER ? 2 : 1, p->x);
        else
            ents_damage(e, 9, p->x);
        if (e->active) e->stun = .6f;
        game_add_score(50, p->x, p->y);
        return;
    }
    game_hurt(ent_name(e->kind));
}

static void collect(Entity *e)
{
    float cx = e->x + e->w / 2, cy = e->y + e->h / 2;
    switch (e->kind) {
    case E_BOLT:
        e->active = false;
        G.bolts_level++;
        G.bolts++;
        G.score += 10;
        sound_play(SFX_BOLT, .35f, 1.0f + (float)(G.bolts % 5) * .04f);
        game_spawn_particles(cx, cy, 4, PART_GLOW, 0xfde047, 40, .3f);
        if (G.bolts >= 100) {
            G.bolts -= 100;
            G.lives++;
            sound_play(SFX_LIFE, .7f, 1.0f);
            game_popup(cx, cy - 8, "1UP", 0x86efac);
        }
        break;
    case E_RELIC:
        e->active = false;
        G.relics_level++;
        G.relic_mask |= (uint8_t)(1u << e->arg);
        game_add_score(e->state ? 100 : 500, cx, cy - 8);
        sound_play(SFX_RELIC, .8f, 1.0f);
        game_spawn_particles(cx, cy, 24, PART_GLOW, 0xfde047, 90, .9f);
        game_shake(1.0f);
        G.flash = .15f; G.flash_color = 0xfef9c3;
        break;
    case E_HEART:
        if (G.hearts >= G.max_hearts) return;
        e->active = false;
        G.hearts++;
        sound_play(SFX_PICKUP, .6f, 1.0f);
        game_popup(cx, cy - 6, "+1", 0xfda4af);
        game_spawn_particles(cx, cy, 10, PART_GLOW, 0xfb7185, 50, .5f);
        break;
    case E_ONEUP:
        e->active = false;
        G.lives++;
        sound_play(SFX_LIFE, .7f, 1.0f);
        game_popup(cx, cy - 6, "1UP", 0x86efac);
        break;
    case E_CHECKPOINT:
        if (e->state) return;
        e->state = 1;
        G.checkpoint_x = e->x + (e->w - PW) / 2;
        G.checkpoint_y = e->y + e->h - PH;
        G.checkpoint_ent = (int)(e - G.ents);
        sound_play(SFX_CHECKPOINT, .7f, 1.0f);
        game_spawn_particles(cx, e->y + 4, 18, PART_GLOW, 0x67e8f9, 80, .7f);
        game_popup(cx, e->y - 6, "CHECKPOINT", 0x67e8f9);
        if (G.hearts < G.max_hearts) G.hearts++;
        break;
    default:
        break;
    }
}

/* Lifts ping-pong at a fixed speed: a pure function of time, so the demo
 * bot can predict them. */
void ents_lift_step(Entity *e, float dt)
{
    if (e->kind == E_PLAT_H) {
        e->x += e->vx * dt;
        if (e->x < e->home_x) { e->x = e->home_x; e->vx = fabsf(e->vx); }
        if (e->x > e->home_y) { e->x = e->home_y; e->vx = -fabsf(e->vx); }
    } else {
        e->y += e->vy * dt;
        if (e->y < e->home_x) { e->y = e->home_x; e->vy = fabsf(e->vy); }
        if (e->y > e->home_y) { e->y = e->home_y; e->vy = -fabsf(e->vy); }
    }
}

void ents_step(float dt)
{
    /* lifts first; the player then collides with their new positions */
    G.mover_count = 0;
    for (int i = 0; i < G.ent_count; i++) {
        Entity *e = &G.ents[i];
        if (!e->active || (e->kind != E_PLAT_H && e->kind != E_PLAT_V)) continue;
        float ox = e->x, oy = e->y;
        ents_lift_step(e, dt);
        if (G.mover_count < 64) {
            Mover *m = &G.movers[G.mover_count++];
            m->x = e->x; m->y = e->y; m->w = e->w; m->h = e->h;
            m->vx = (e->x - ox) / dt; m->vy = (e->y - oy) / dt;
            m->owner = i;
        }
    }
    for (int i = 0; i < G.ent_count; i++) {
        Entity *e = &G.ents[i];
        if (!e->active) continue;
        if (is_enemy(e->kind)) { if (!G.dead) enemy_step(e, dt); else e->t2 += dt; continue; }
        switch (e->kind) {
        case E_BOLT: case E_RELIC: case E_HEART: case E_ONEUP: case E_CHECKPOINT:
            if (player_overlaps(e, -1)) collect(e);
            break;
        default:
            break;
        }
    }
}

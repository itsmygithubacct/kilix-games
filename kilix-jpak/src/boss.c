/* The four guardians.  Each fight is a loop of telegraphed patterns; below
 * half health a second phase speeds them up and adds a twist. */
#include "kilix_jpak.h"

#include <math.h>
#include <stdio.h>
#include <string.h>

#define PI 3.14159265f

enum {
    BS_INTRO, BS_IDLE, BS_MOVE, BS_TELL, BS_ATTACK, BS_RECOVER, BS_STUN,
    BS_FADE_OUT, BS_FADE_IN, BS_DYING, BS_DONE
};

static const char *const NAMES[BOSS_COUNT] = {
    "CRUSHER CRANE", "PRISM WARDEN", "THORNBACK", "THE HOARDER"
};
static const char *const TITLES[BOSS_COUNT] = {
    "FOREMAN OF THE RUST DOCKS", "EYE OF THE GLOW MINES",
    "WARDEN OF THE GARDENS", "KEEPER OF THE STAR CORE"
};
static const int BASE_HP[BOSS_COUNT] = {22, 26, 28, 38};

const char *boss_name(int type)
{
    return type >= 0 && type < BOSS_COUNT ? NAMES[type] : "?";
}

const char *boss_title(int type)
{
    return type >= 0 && type < BOSS_COUNT ? TITLES[type] : "";
}

static float arena_left(void) { return 2.0f * TILE; }
static float arena_right(void) { return (float)(G.level.w - 2) * TILE; }

static float floor_below(float x, float y)
{
    int tx = (int)floorf(x / TILE);
    for (int ty = (int)floorf(y / TILE); ty < G.level.h; ty++)
        if (phys_solid_at(&G.level, &G.ts, tx, ty)) return (float)(ty * TILE);
    return (float)(G.level.h * TILE);
}

static bool overlap(float ax, float ay, float aw, float ah,
                    float bx, float by, float bw, float bh)
{
    return ax < bx + bw && bx < ax + aw && ay < by + bh && by < ay + ah;
}

void boss_init(int type, float x, float y)
{
    Boss *b = &G.boss;
    memset(b, 0, sizeof *b);
    b->active = true;
    b->type = type;
    float k = G.settings.difficulty == DIFF_EASY ? .75f
            : G.settings.difficulty == DIFF_HARD ? 1.25f : 1.0f;
    b->max_hp = b->hp = (int)(BASE_HP[type] * k + .5f);
    b->phase = 1;
    b->dir = -1;
    b->state = BS_INTRO;
    b->timer = 2.2f;
    switch (type) {
    case BOSS_CRANE: b->w = 56; b->h = 44; break;
    case BOSS_WARDEN: b->w = 40; b->h = 40; break;
    case BOSS_THORNBACK: b->w = 60; b->h = 34; break;
    case BOSS_HOARDER: b->w = 64; b->h = 60; break;
    default: b->w = 40; b->h = 40; break;
    }
    b->x = x + TILE * .5f - b->w * .5f;
    if (type == BOSS_CRANE || type == BOSS_THORNBACK)
        b->y = floor_below(x + 8, y) - b->h;
    else
        b->y = y;
    b->aim_x = b->x; b->aim_y = b->y;
}

static void boss_sound_roar(void)
{
    sound_play(SFX_BOSS_ROAR, .8f, 1.0f);
    game_shake(4);
}

static float player_cx(void) { return G.player.x + PW * .5f; }
static float player_cy(void) { return G.player.y + PH * .5f; }

static void spawn_debris(float x, float y)
{
    Entity *e = ent_alloc(E_DEBRIS);
    if (!e) return;
    e->w = 12; e->h = 12;
    e->x = x - 6; e->y = y;
    e->t = .7f;      /* falls after a short warning */
    e->state = 0;
}

static void spawn_wave(float x, float floor_y, float vx)
{
    Entity *e = ent_alloc(E_SHOCKWAVE);
    if (!e) return;
    e->w = 12; e->h = 12;
    e->x = x - 6; e->y = floor_y - 12;
    e->vx = vx;
    e->t = 3.0f;
}

static void spawn_orb(float x, float y)
{
    Entity *e = ent_alloc(E_ORB);
    if (!e) return;
    e->w = 12; e->h = 12;
    e->x = x - 6; e->y = y - 6;
    e->hp = 1;
    e->t = 7.0f;
}

static void radial(float cx, float cy, int count, float speed, float offset, int kind)
{
    for (int i = 0; i < count; i++) {
        float a = offset + (float)i / (float)count * 2 * PI;
        shot_fire(cx, cy, cosf(a) * speed, sinf(a) * speed, true, kind);
    }
}

static void aimed(float cx, float cy, float speed, float spread, int count, int kind)
{
    float a = atan2f(player_cy() - cy, player_cx() - cx);
    for (int i = 0; i < count; i++) {
        float o = count > 1 ? ((float)i / (float)(count - 1) - .5f) * spread : 0;
        shot_fire(cx, cy, cosf(a + o) * speed, sinf(a + o) * speed, true, kind);
    }
}

/* ---- contact: stomping on the top of grounded bosses bounces Kilix ---- */
static void body_contact(bool stompable)
{
    Boss *b = &G.boss;
    Player *p = &G.player;
    if (G.dead || b->state == BS_DYING || b->state == BS_DONE) return;
    if (b->state == BS_FADE_OUT || b->state == BS_FADE_IN) return;
    if (!overlap(p->x + 1, p->y + 1, PW - 2, PH - 2, b->x + 3, b->y + 3, b->w - 6, b->h - 4))
        return;
    bool from_above = p->vy > 30 && p->y + PH - p->vy * TICK_DT <= b->y + 10;
    if (stompable && from_above) {
        p->vy = -380;
        p->jet_ready = false;
        sound_play(SFX_STOMP, .7f, .8f);
        boss_damage(2, p->x + PW / 2, b->y);
        return;
    }
    game_hurt("boss");
}

/* ---------------------------------------------------------------- crane */

static void crane_step(Boss *b, float dt)
{
    float speed_k = b->phase == 2 ? 1.3f : 1.0f;
    float floor_y = b->y + b->h;
    switch (b->state) {
    case BS_IDLE:
        b->timer -= dt;
        if (b->timer <= 0) {
            b->pattern = (b->pattern + 1) % 3;
            if (b->pattern == 0) { b->state = BS_MOVE; b->timer = 1.8f; }
            else if (b->pattern == 1) { b->state = BS_TELL; b->timer = .8f / speed_k; b->sweep = 0; }
            else { b->state = BS_TELL; b->timer = .9f / speed_k; b->sweep = 1;
                   b->aim_x = player_cx(); }
        }
        break;
    case BS_MOVE: {
        float tx = player_cx() - b->w / 2;
        b->dir = tx < b->x ? -1 : 1;
        b->vx = (float)b->dir * 55 * speed_k;
        b->x += b->vx * dt;
        b->timer -= dt;
        if (b->timer <= 0) { b->state = BS_IDLE; b->timer = .5f; }
        break;
    }
    case BS_TELL:
        b->timer -= dt;
        if (b->sweep == 0) {
            b->dir = player_cx() < b->x + b->w / 2 ? -1 : 1;
            if (fxrand() < .5f)
                game_spawn_particles(b->x + (b->dir > 0 ? 4 : b->w - 4), floor_y - 4, 1,
                                     PART_SMOKE, 0x57534e, 30, .6f);
        } else {
            /* the claw drifts over the target */
            b->aim_x += (player_cx() - b->aim_x) * clampf(dt * 3, 0, 1);
            b->arm_angle = clampf(b->arm_angle + dt * 2.5f, 0, 1);
        }
        if (b->timer <= 0) {
            b->state = BS_ATTACK;
            b->timer = b->sweep == 0 ? 3.0f : .25f;
            if (b->sweep == 0) boss_sound_roar();
        }
        break;
    case BS_ATTACK:
        if (b->sweep == 0) {
            b->vx = (float)b->dir * 250 * speed_k;
            b->x += b->vx * dt;
            if (fxrand() < .6f)
                game_spawn_particles(b->x + b->w / 2, floor_y - 2, 1, PART_DUST, 0xa8a29e, 50, .4f);
            b->timer -= dt;
            if (b->x < arena_left() || b->x + b->w > arena_right() || b->timer <= 0) {
                b->x = clampf(b->x, arena_left(), arena_right() - b->w);
                game_shake(6);
                sound_play(SFX_EXPLODE, .8f, .6f);
                int n = b->phase == 2 ? 4 : 3;
                for (int i = 0; i < n; i++)
                    spawn_debris(arena_left() + 24 + frand() * (arena_right() - arena_left() - 48),
                                 2.0f * TILE + 2);
                b->state = BS_STUN;
                b->timer = 1.4f;
            }
        } else {
            b->timer -= dt;
            if (b->timer <= 0) {
                game_shake(5);
                sound_play(SFX_EXPLODE, .7f, .7f);
                float fy = floor_below(b->aim_x, b->y);
                game_spawn_particles(b->aim_x, fy, 14, PART_DUST, 0xa8a29e, 120, .6f);
                spawn_wave(b->aim_x, fy, -150 * speed_k);
                spawn_wave(b->aim_x, fy, 150 * speed_k);
                if (b->phase == 2) { b->pattern = 2; b->sweep = 2; b->timer = .6f;
                                     b->state = BS_RECOVER; break; }
                b->state = BS_RECOVER;
                b->timer = .9f;
            }
        }
        break;
    case BS_RECOVER:
        b->timer -= dt;
        if (b->sweep == 2 && b->timer <= .3f) {
            float fy = floor_below(b->aim_x, b->y);
            spawn_wave(b->aim_x, fy, -110);
            spawn_wave(b->aim_x, fy, 110);
            b->sweep = 1;
        }
        b->arm_angle = clampf(b->arm_angle - dt * 2, 0, 1);
        if (b->timer <= 0) { b->state = BS_IDLE; b->timer = .6f / speed_k; }
        break;
    case BS_STUN:
        b->timer -= dt;
        b->vulnerable = true;
        if (b->timer <= 0) { b->state = BS_IDLE; b->timer = .4f; b->vulnerable = false; }
        break;
    default:
        break;
    }
    body_contact(true);
    /* the hanging claw also hurts while it slams */
    if (b->state == BS_ATTACK && b->sweep != 0 && !G.dead) {
        float fy = floor_below(b->aim_x, b->y);
        if (overlap(G.player.x, G.player.y, PW, PH, b->aim_x - 10, fy - 20, 20, 20))
            game_hurt("claw");
    }
}

/* ---------------------------------------------------------------- warden */

static void warden_anchor(Boss *b, int anchor, float *x, float *y)
{
    float l = arena_left() + 40, r = arena_right() - 40 - b->w;
    float top = 3.0f * TILE, mid = 7.0f * TILE;
    switch (anchor & 3) {
    case 0: *x = (l + r) / 2; *y = top; break;
    case 1: *x = l; *y = mid; break;
    case 2: *x = r; *y = mid; break;
    default: *x = (l + r) / 2; *y = mid + 16; break;
    }
}

static void warden_step(Boss *b, float dt)
{
    float k = b->phase == 2 ? 1.35f : 1.0f;
    float cx = b->x + b->w / 2, cy = b->y + b->h / 2;
    b->arm_angle += dt * (b->phase == 2 ? 2.4f : 1.5f);   /* shield orbit */
    switch (b->state) {
    case BS_IDLE: {
        float ax, ay;
        warden_anchor(b, b->anchor, &ax, &ay);
        b->x += (ax + sinf(b->t * 1.3f) * 18 - b->x) * clampf(dt * 2, 0, 1);
        b->y += (ay + sinf(b->t * 2.1f) * 8 - b->y) * clampf(dt * 2, 0, 1);
        b->timer -= dt;
        if (b->timer <= 0) {
            b->pattern = (b->pattern + 1) % 4;
            if (b->pattern == 1 || b->pattern == 3) {
                aimed(cx, cy, 120 * k, .5f, 3, 2);
                sound_play(SFX_ZAP, .5f, 1.4f);
                b->timer = 1.1f / k;
            } else if (b->pattern == 2) {
                b->state = BS_TELL; b->timer = .7f;
            } else {
                b->state = BS_FADE_OUT; b->timer = .45f;
            }
        }
        break;
    }
    case BS_TELL:
        b->timer -= dt;
        if (fxrand() < .5f) game_spawn_particles(cx, cy, 1, PART_GLOW, 0xe879f9, 60, .3f);
        if (b->timer <= 0) {
            int n = b->phase == 2 ? 14 : 10;
            radial(cx, cy, n, 95 * k, b->t, 2);
            if (b->phase == 2) radial(cx, cy, n, 70 * k, b->t + PI / n, 2);
            sound_play(SFX_BOSS_HIT, .6f, 1.5f);
            b->state = BS_IDLE; b->timer = 1.0f / k;
        }
        break;
    case BS_FADE_OUT:
        b->timer -= dt;
        if (b->timer <= 0) {
            int next = b->anchor;
            while (next == b->anchor) next = (int)(frand() * 4) & 3;
            b->anchor = next;
            warden_anchor(b, b->anchor, &b->x, &b->y);
            b->state = BS_FADE_IN; b->timer = .45f;
            sound_play(SFX_ZAP, .4f, .7f);
        }
        break;
    case BS_FADE_IN:
        b->timer -= dt;
        if (b->timer <= 0) { b->state = BS_IDLE; b->timer = .5f; }
        break;
    default:
        break;
    }
    body_contact(false);
}

/* shields orbit the warden and soak up bolts */
static int warden_shields(const Boss *b) { return b->phase == 2 ? 4 : 3; }

static void warden_shield_pos(const Boss *b, int i, float *x, float *y)
{
    float a = b->arm_angle + (float)i * 2 * PI / (float)warden_shields(b);
    *x = b->x + b->w / 2 + cosf(a) * 34;
    *y = b->y + b->h / 2 + sinf(a) * 30;
}

/* ---------------------------------------------------------------- thornback */

static void thornback_step(Boss *b, float dt)
{
    float k = b->phase == 2 ? 1.3f : 1.0f;
    float floor_y = b->y + b->h;
    b->vulnerable = false;
    switch (b->state) {
    case BS_IDLE:
        b->timer -= dt;
        if (b->timer <= 0) {
            b->pattern = (b->pattern + 1) % 3;
            if (b->pattern == 0) { b->state = BS_MOVE; b->timer = 2.4f; }
            else if (b->pattern == 1) { b->state = BS_TELL; b->timer = .7f; b->sweep = 1; }
            else { b->state = BS_TELL; b->timer = .5f; b->sweep = 0; }
        }
        break;
    case BS_MOVE:
        b->dir = player_cx() < b->x + b->w / 2 ? -1 : 1;
        b->x += (float)b->dir * 38 * k * dt;
        b->timer -= dt;
        if (b->timer <= 0) { b->state = BS_IDLE; b->timer = .4f; }
        break;
    case BS_TELL:
        b->timer -= dt;
        if (b->timer <= 0) {
            if (b->sweep == 1) {
                b->state = BS_ATTACK; b->timer = 3.5f; b->anchor = 0;
                b->dir = player_cx() < b->x + b->w / 2 ? -1 : 1;
                boss_sound_roar();
            } else {
                /* seed volley */
                int n = b->phase == 2 ? 5 : 3;
                for (int i = 0; i < n; i++) {
                    float vx = ((float)i - (n - 1) * .5f) * 55 + (player_cx() - (b->x + b->w / 2)) * .45f;
                    shot_fire(b->x + b->w / 2, b->y + 4, clampf(vx, -170, 170),
                              -300 - frand() * 60, true, 3);
                }
                sound_play(SFX_JUMP, .6f, .5f);
                b->state = BS_IDLE; b->timer = 1.1f / k;
            }
        }
        break;
    case BS_ATTACK:     /* rolling */
        b->x += (float)b->dir * 230 * k * dt;
        b->t2 += dt;
        if (fxrand() < .5f)
            game_spawn_particles(b->x + b->w / 2, floor_y - 2, 1, PART_DUST, 0x86efac, 60, .4f);
        if (b->x < arena_left() || b->x + b->w > arena_right()) {
            b->x = clampf(b->x, arena_left(), arena_right() - b->w);
            b->dir = -b->dir;
            b->anchor++;
            game_shake(4);
            sound_play(SFX_EXPLODE, .6f, .7f);
            if (b->phase == 2)
                for (int i = 0; i < 3; i++)
                    spawn_debris(arena_left() + 24 + frand() * (arena_right() - arena_left() - 48),
                                 2.0f * TILE + 2);
        }
        b->timer -= dt;
        if (b->anchor >= 2 || b->timer <= 0) { b->state = BS_STUN; b->timer = 1.6f; }
        break;
    case BS_STUN:
        b->vulnerable = true;
        b->timer -= dt;
        if (b->timer <= 0) { b->state = BS_IDLE; b->timer = .5f; }
        break;
    default:
        break;
    }
    body_contact(b->state != BS_ATTACK);
}

/* ---------------------------------------------------------------- hoarder */

static void hoarder_step(Boss *b, float dt)
{
    float k = b->phase == 2 ? 1.3f : 1.0f;
    float cx = b->x + b->w / 2, cy = b->y + b->h / 2;
    float home_x = (arena_left() + arena_right()) / 2 - b->w / 2;
    b->x = home_x + sinf(b->t * .45f) * (arena_right() - arena_left()) * .28f;
    b->y = 3.0f * TILE + sinf(b->t * 1.1f) * 6;
    cx = b->x + b->w / 2; cy = b->y + b->h / 2;
    switch (b->state) {
    case BS_IDLE:
        b->timer -= dt;
        b->arm_angle = clampf(b->arm_angle - dt * 3, 0, 1);
        if (b->timer <= 0) {
            b->pattern = (b->pattern + 1) % (b->phase == 2 ? 4 : 3);
            if (b->pattern == 0) {
                b->state = BS_TELL; b->timer = .8f; b->sweep = 0;
                b->aim_x = player_cx(); b->aim_y = player_cy();
            } else if (b->pattern == 1) {
                b->state = BS_TELL; b->timer = 1.0f; b->sweep = 1;
                b->aim_x = player_cx() < cx ? 1.0f : 0.0f;   /* sweep direction */
            } else if (b->pattern == 2) {
                int n = b->phase == 2 ? 3 : 2;
                for (int i = 0; i < n; i++) spawn_orb(cx + (i - n / 2) * 20.0f, cy + 20);
                sound_play(SFX_BOSS_ROAR, .5f, 1.4f);
                b->timer = 1.6f / k;
            } else {
                b->state = BS_TELL; b->timer = .6f; b->sweep = 2;
            }
        }
        break;
    case BS_TELL:
        b->timer -= dt;
        if (b->sweep == 0) {
            b->aim_x += (player_cx() - b->aim_x) * clampf(dt * 4, 0, 1);
            b->aim_y += (player_cy() - b->aim_y) * clampf(dt * 4, 0, 1);
        }
        if (b->timer <= 0) {
            b->state = BS_ATTACK;
            if (b->sweep == 0) { b->timer = .9f; b->arm_angle = 0; sound_play(SFX_JUMP, .6f, .4f); }
            else if (b->sweep == 1) { b->timer = 1.9f / k; sound_play(SFX_ZAP, .7f, .5f); }
            else { b->timer = 1.6f; b->anchor = 0; }
        }
        break;
    case BS_ATTACK:
        b->timer -= dt;
        if (b->sweep == 0) {
            /* the claw lunges along the aim line and returns */
            float t = 1.0f - b->timer / .9f;
            b->arm_angle = t < .35f ? t / .35f : t < .6f ? 1.0f : 1.0f - (t - .6f) / .4f;
            float dx = b->aim_x - cx, dy = b->aim_y - cy;
            float len = sqrtf(dx * dx + dy * dy) + 1;
            float reach = fminf(len + 30, 210) * b->arm_angle;
            float hx = cx + dx / len * reach, hy = cy + dy / len * reach;
            if (!G.dead && overlap(G.player.x, G.player.y, PW, PH, hx - 8, hy - 8, 16, 16))
                game_hurt("claw");
        } else if (b->sweep == 1) {
            float t = 1.0f - b->timer / (1.9f / k);
            float a0 = b->aim_x > .5f ? PI * .15f : PI * .85f;
            float a1 = b->aim_x > .5f ? PI * .85f : PI * .15f;
            float a = a0 + (a1 - a0) * t;
            b->arm_angle = a;
            float len = 175;
            /* distance from Kilix to the beam segment */
            float bx = cosf(a), by = sinf(a);
            float px = player_cx() - cx, py = player_cy() - cy;
            float proj = px * bx + py * by;
            if (proj > 0 && proj < len && !G.dead) {
                float d = fabsf(px * by - py * bx);
                if (d < 6) game_hurt("beam");
            }
        } else {
            /* plasma rain with floor markers */
            if (b->timer < 1.5f - b->anchor * .18f && b->anchor < 8) {
                b->anchor++;
                spawn_debris(arena_left() + 16 + frand() * (arena_right() - arena_left() - 32),
                             2.0f * TILE + 2);
            }
        }
        if (b->timer <= 0) { b->state = BS_IDLE; b->timer = .9f / k; b->arm_angle = 0; }
        break;
    default:
        break;
    }
    body_contact(false);
}

/* ---------------------------------------------------------------- shared */

static void minion_step(float dt)
{
    for (int i = 0; i < G.ent_count; i++) {
        Entity *e = &G.ents[i];
        if (!e->active) continue;
        if (e->kind == E_DEBRIS) {
            if (e->state == 0) {
                e->t -= dt;
                if (e->t <= 0) e->state = 1;
            } else {
                e->vy += 900 * dt;
                e->y += e->vy * dt;
                int tx = (int)floorf((e->x + 6) / TILE), ty = (int)floorf((e->y + e->h) / TILE);
                if (phys_solid_at(&G.level, &G.ts, tx, ty) || e->y > G.level.h * TILE) {
                    game_spawn_particles(e->x + 6, e->y + e->h, 8, PART_DEBRIS,
                                         G.level.world == 3 ? 0xfda4af : 0xa8a29e, 90, .5f);
                    sound_play(SFX_BREAK, .4f, .8f);
                    e->active = false;
                    continue;
                }
            }
        } else if (e->kind == E_SHOCKWAVE) {
            e->x += e->vx * dt;
            e->t -= dt;
            if (fxrand() < .5f)
                game_spawn_particles(e->x + 6, e->y + 10, 1, PART_DUST, 0xfbbf24, 40, .3f);
            if (e->t <= 0 || e->x < arena_left() - 8 || e->x > arena_right()) { e->active = false; continue; }
        } else if (e->kind == E_ORB) {
            float dx = G.player.x - e->x, dy = G.player.y - e->y;
            float d = sqrtf(dx * dx + dy * dy) + 1;
            e->vx += (dx / d * 60 - e->vx) * clampf(dt * 1.2f, 0, 1);
            e->vy += (dy / d * 60 - e->vy) * clampf(dt * 1.2f, 0, 1);
            e->x += e->vx * dt; e->y += e->vy * dt;
            e->t -= dt;
            if (e->t <= 0) {
                game_spawn_particles(e->x + 6, e->y + 6, 8, PART_SPARK, 0xf87171, 60, .3f);
                e->active = false;
                continue;
            }
            /* player bolts pop orbs */
            for (int s = 0; s < MAX_SHOTS; s++) {
                Shot *sh = &G.shots[s];
                if (!sh->active || sh->hostile) continue;
                if (overlap(sh->x - 2, sh->y - 2, 4, 4, e->x, e->y, e->w, e->h)) {
                    sh->active = false;
                    e->active = false;
                    game_spawn_particles(e->x + 6, e->y + 6, 10, PART_SPARK, 0xfca5a5, 90, .4f);
                    sound_play(SFX_EXPLODE, .4f, 1.3f);
                    game_add_score(50, e->x, e->y);
                    break;
                }
            }
            if (!e->active) continue;
        } else {
            continue;
        }
        if (!G.dead && overlap(G.player.x + 1, G.player.y + 1, PW - 2, PH - 2,
                               e->x + 1, e->y + 1, e->w - 2, e->h - 2)) {
            if (e->kind == E_DEBRIS && e->state == 0) continue;
            game_hurt(ent_name(e->kind));
            if (e->kind == E_ORB) e->active = false;
        }
    }
}

static void begin_dying(Boss *b)
{
    b->state = BS_DYING;
    b->dying = 2.6f;
    b->vulnerable = false;
    boss_sound_roar();
    for (int i = 0; i < MAX_SHOTS; i++) if (G.shots[i].hostile) G.shots[i].active = false;
    for (int i = 0; i < G.ent_count; i++)
        if (G.ents[i].kind >= E_DEBRIS) G.ents[i].active = false;
}

void boss_damage(int amount, float hit_x, float hit_y)
{
    Boss *b = &G.boss;
    if (b->state == BS_INTRO || b->state == BS_DYING || b->state == BS_DONE) return;
    if (b->vulnerable) amount *= 2;
    b->hp -= amount;
    b->flash = .1f;
    game_spawn_particles(hit_x, hit_y, 5, PART_SPARK, 0xfde68a, 90, .3f);
    sound_play(SFX_BOSS_HIT, .55f, .9f + fxrand() * .2f);
    G.score += 10 * amount;
    if (b->phase == 1 && b->hp * 2 <= b->max_hp) {
        b->phase = 2;
        boss_sound_roar();
        G.flash = .2f; G.flash_color = 0xffffff;
    }
    if (b->hp <= 0) { b->hp = 0; begin_dying(b); }
}

bool boss_hits_rect(float x, float y, float w, float h)
{
    const Boss *b = &G.boss;
    if (!b->active || b->state == BS_DYING || b->state == BS_DONE) return false;
    return overlap(x, y, w, h, b->x + 3, b->y + 3, b->w - 6, b->h - 4);
}

bool boss_shot_hits(float x, float y, float vx, float vy)
{
    Boss *b = &G.boss;
    if (!b->active || b->state == BS_DYING || b->state == BS_DONE) return false;
    if (b->type == BOSS_WARDEN) {
        if (b->state == BS_FADE_OUT || b->state == BS_FADE_IN) return false;
        for (int i = 0; i < warden_shields(b); i++) {
            float sx, sy;
            warden_shield_pos(b, i, &sx, &sy);
            if (fabsf(x - sx) < 7 && fabsf(y - sy) < 7) {
                game_spawn_particles(x, y, 5, PART_SPARK, 0xe9d5ff, 70, .25f);
                sound_play(SFX_ZAP, .35f, 1.8f);
                return true;
            }
        }
    }
    if (!overlap(x - 2, y - 2, 4, 4, b->x, b->y, b->w, b->h)) return false;
    if (b->state == BS_INTRO) return true;
    if (b->type == BOSS_THORNBACK && !b->vulnerable) {
        /* the shell turns bolts from the front and while rolling */
        bool from_front = (b->dir < 0 && vx > 0) || (b->dir > 0 && vx < 0);
        if (b->state == BS_ATTACK || (from_front && vy < 150)) {
            game_spawn_particles(x, y, 5, PART_SPARK, 0xfde68a, 80, .25f);
            sound_play(SFX_ZAP, .4f, 1.6f);
            return true;
        }
    }
    boss_damage(1, x, y);
    return true;
}

void boss_step(float dt)
{
    Boss *b = &G.boss;
    if (!b->active) return;
    b->t += dt;
    if (b->flash > 0) b->flash -= dt;
    if (b->state == BS_DONE) return;
    if (b->state == BS_INTRO) {
        b->timer -= dt;
        b->intro = 1.0f - clampf(b->timer / 2.2f, 0, 1);
        if (b->timer <= 0) {
            b->state = BS_IDLE;
            b->timer = 1.0f;
            boss_sound_roar();
        }
        return;
    }
    if (b->state == BS_DYING) {
        b->dying -= dt;
        if (fxrand() < .35f) {
            float ex = b->x + fxrand() * b->w, ey = b->y + fxrand() * b->h;
            game_spawn_particles(ex, ey, 10, PART_SPARK, 0xfbbf24, 140, .5f);
            game_spawn_particles(ex, ey, 4, PART_SMOKE, 0x57534e, 30, .9f);
            sound_play(SFX_EXPLODE, .5f, .7f + fxrand() * .5f);
            game_shake(3);
        }
        if (b->dying <= 0) {
            b->state = BS_DONE;
            b->defeated = true;
            game_spawn_particles(b->x + b->w / 2, b->y + b->h / 2, 60, PART_DEBRIS, 0xa8a29e, 220, 1.2f);
            game_spawn_particles(b->x + b->w / 2, b->y + b->h / 2, 40, PART_GLOW, 0xfde047, 160, 1.0f);
            game_shake(9);
            G.flash = .4f; G.flash_color = 0xffffff;
            game_add_score(5000, b->x + b->w / 2, b->y);
            G.exit_open = true;
            sound_play(SFX_EXIT, .9f, .8f);
            snprintf(G.banner, sizeof G.banner, "GATE OPEN");
            G.banner_timer = 2.5f;
        }
        return;
    }
    switch (b->type) {
    case BOSS_CRANE: crane_step(b, dt); break;
    case BOSS_WARDEN: warden_step(b, dt); break;
    case BOSS_THORNBACK: thornback_step(b, dt); break;
    case BOSS_HOARDER: hoarder_step(b, dt); break;
    default: break;
    }
    minion_step(dt);
}

/* where the warden's shields are, for the renderer */
int boss_shields(float *xs, float *ys, int cap)
{
    const Boss *b = &G.boss;
    if (!b->active || b->type != BOSS_WARDEN || b->state == BS_DYING || b->state == BS_DONE)
        return 0;
    int n = warden_shields(b);
    if (n > cap) n = cap;
    for (int i = 0; i < n; i++) warden_shield_pos(b, i, &xs[i], &ys[i]);
    return n;
}

bool boss_is_intro(void) { return G.boss.state == BS_INTRO; }
bool boss_is_telling(void) { return G.boss.state == BS_TELL; }
bool boss_is_attacking(void) { return G.boss.state == BS_ATTACK; }
bool boss_is_faded(void)
{
    return G.boss.state == BS_FADE_OUT || G.boss.state == BS_FADE_IN;
}
bool boss_is_dying(void) { return G.boss.state == BS_DYING; }

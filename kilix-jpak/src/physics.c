/* Terrain queries and Kilix's movement.  Pure functions of the level, the
 * mutable terrain state, the movers and the input: the level validator runs
 * exactly this code to prove every stage can be finished. */
#include "kilix_jpak.h"

#include <math.h>
#include <string.h>

/* Tuning, in world pixels and seconds. */
#define GRAVITY        1300.0f
#define MAX_FALL        400.0f
#define RUN_MAX         122.0f
#define GROUND_ACCEL   1500.0f
#define GROUND_TURN    2600.0f
#define GROUND_FRICTION 1900.0f
#define AIR_ACCEL      1050.0f
#define AIR_DRAG        420.0f
#define JUMP_SPEED      352.0f
#define JUMP_CUT          .42f
#define COYOTE_TIME       .10f
#define BUFFER_TIME       .12f
#define JET_ACCEL      2450.0f
#define JET_MAX_RISE    205.0f
#define JET_CATCH      2600.0f   /* extra braking when the jet fires mid-fall */
#define JET_DRAIN         .78f   /* tank fractions per second */
#define JET_REFILL       3.2f
#define WATER_GRAVITY_K   .30f
#define WATER_MAX_FALL   75.0f
#define WATER_RUN_K       .66f
#define WATER_STROKE    175.0f
#define WATER_EXIT_BOOST 310.0f
#define FAN_ACCEL      2700.0f
#define FAN_MAX_RISE    235.0f
#define FAN_REACH          7     /* tiles above the fan */
#define SPRING_SPEED    565.0f
#define CONVEYOR_SPEED   58.0f

static int floor_div(float v)
{
    return (int)floorf(v / (float)TILE);
}

int phys_tile(const Level *L, int tx, int ty)
{
    if (tx < 0 || tx >= L->w) return T_SOLID;      /* side walls */
    if (ty < 0) return T_EMPTY;                    /* open sky above */
    if (ty >= L->h) return T_EMPTY;                /* pits fall away */
    return L->t[ty][tx];
}

bool phys_solid_at(const Level *L, const TileState *ts, int tx, int ty)
{
    int t = phys_tile(L, tx, ty);
    switch (t) {
    case T_SOLID: case T_CONV_L: case T_CONV_R: case T_SPRING:
    case T_FAN: case T_LASER:
        return true;
    case T_CRACKED: case T_CRUMBLE:
        if (tx < 0 || tx >= L->w || ty < 0 || ty >= L->h) return true;
        return !ts || ts->state[ty][tx] != 2;
    default:
        return false;
    }
}

bool phys_rect_hits_solid(const Level *L, const TileState *ts,
                          float x, float y, float w, float h)
{
    int x0 = floor_div(x), x1 = floor_div(x + w - .01f);
    int y0 = floor_div(y), y1 = floor_div(y + h - .01f);
    for (int ty = y0; ty <= y1; ty++)
        for (int tx = x0; tx <= x1; tx++)
            if (phys_solid_at(L, ts, tx, ty)) return true;
    return false;
}

bool phys_rect_touches(const Level *L, float x, float y, float w, float h,
                       int tile)
{
    int x0 = floor_div(x), x1 = floor_div(x + w - .01f);
    int y0 = floor_div(y), y1 = floor_div(y + h - .01f);
    for (int ty = y0; ty <= y1; ty++)
        for (int tx = x0; tx <= x1; tx++)
            if (phys_tile(L, tx, ty) == tile) return true;
    return false;
}

static bool overlap(float ax, float ay, float aw, float ah,
                    float bx, float by, float bw, float bh)
{
    return ax < bx + bw && bx < ax + aw && ay < by + bh && by < ay + ah;
}

/* Each laser column has its own phase so neighbouring gates alternate. */
bool phys_laser_at(const Level *L, const TileState *ts, int tx, int ty)
{
    (void)ty;
    if (!ts) return false;
    float period = 2.6f;
    float phase = fmodf(ts->laser_clock + (float)(tx % 3) * .87f, period);
    (void)L;
    return phase < 1.15f;
}

/* Lethal or harmful contact.  Hit boxes are smaller than the tiles so that
 * brushing an edge is forgiven. */
bool phys_hazard(const Level *L, const TileState *ts,
                 float x, float y, float w, float h)
{
    int x0 = floor_div(x), x1 = floor_div(x + w - .01f);
    int y0 = floor_div(y), y1 = floor_div(y + h - .01f);
    for (int ty = y0; ty <= y1; ty++) {
        for (int tx = x0; tx <= x1; tx++) {
            int t = phys_tile(L, tx, ty);
            float bx = (float)(tx * TILE), by = (float)(ty * TILE);
            switch (t) {
            case T_SPIKE_UP:
                if (overlap(x, y, w, h, bx + 2, by + 9, 12, 7)) return true;
                break;
            case T_SPIKE_DOWN:
                if (overlap(x, y, w, h, bx + 2, by, 12, 7)) return true;
                break;
            case T_THORN:
                if (overlap(x, y, w, h, bx + 3, by + 3, 10, 10)) return true;
                break;
            case T_LIQUID:
                if (overlap(x, y, w, h, bx, by + 5, 16, 11)) return true;
                break;
            default:
                break;
            }
        }
    }
    /* laser beams hang below their emitters until something solid */
    if (ts) {
        for (int tx = x0; tx <= x1; tx++) {
            if (tx < 0 || tx >= L->w) continue;
            for (int ty = y0; ty >= 0 && ty >= y0 - 20; ty--) {
                int t = phys_tile(L, tx, ty);
                if (t == T_LASER) {
                    if (phys_laser_at(L, ts, tx, ty)) {
                        float bx = (float)(tx * TILE) + 5;
                        if (overlap(x, y, w, h, bx, (float)((ty + 1) * TILE), 6,
                                    (float)((y1 - ty) * TILE)))
                            return true;
                    }
                    break;
                }
                if (ty < y0 && phys_solid_at(L, ts, tx, ty)) break;
            }
        }
    }
    return false;
}

void phys_tiles_reset(const Level *L, TileState *ts)
{
    (void)L;
    memset(ts, 0, sizeof *ts);
    ts->lasers_on = true;
}

void phys_tiles_step(const Level *L, TileState *ts, float dt)
{
    ts->laser_clock += dt;
    for (int y = 0; y < L->h; y++) {
        for (int x = 0; x < L->w; x++) {
            if (L->t[y][x] != T_CRUMBLE || ts->state[y][x] == 0) continue;
            ts->timer[y][x] -= dt;
            if (ts->timer[y][x] > 0) continue;
            if (ts->state[y][x] == 1) {
                ts->state[y][x] = 2;
                ts->timer[y][x] = 3.5f;
            } else {
                ts->state[y][x] = 0;
                ts->timer[y][x] = 0;
            }
        }
    }
}

void phys_player_reset(Player *p, float x, float y)
{
    memset(p, 0, sizeof *p);
    p->x = x; p->y = y;
    p->facing = 1;
    p->max_fuel = 1.0f;
    p->fuel = 1.0f;
    p->riding = -1;
    p->grounded = true;
    p->jet_ready = false;
}

static bool solid_for_platform(const Level *L, int tx, int ty)
{
    return phys_tile(L, tx, ty) == T_PLATFORM;
}

static bool in_water_at(const Level *L, float x, float y)
{
    return phys_tile(L, floor_div(x), floor_div(y)) == T_WATER;
}

static bool fan_column(const Level *L, const TileState *ts, float x, float y,
                       float w, float h)
{
    int x0 = floor_div(x + 1), x1 = floor_div(x + w - 1.01f);
    int y0 = floor_div(y), y1 = floor_div(y + h - .01f);
    for (int tx = x0; tx <= x1; tx++) {
        for (int ty = y1 + 1; ty <= y1 + FAN_REACH && ty < L->h; ty++) {
            int t = phys_tile(L, tx, ty);
            if (t == T_FAN) {
                (void)y0;
                return true;
            }
            if (phys_solid_at(L, ts, tx, ty)) break;
        }
        /* inside the column itself */
        for (int ty = y0; ty <= y1; ty++)
            if (phys_tile(L, tx, ty + 1) == T_FAN) return true;
    }
    return false;
}

static float approach(float value, float target, float step)
{
    if (value < target) return value + step > target ? target : value + step;
    return value - step < target ? target : value - step;
}

void phys_player_step(const Level *L, const TileState *ts,
                      const Mover *movers, int mover_count,
                      Player *p, const Input *in, float dt, PhysEvents *ev)
{
    memset(ev, 0, sizeof *ev);
    bool was_grounded = p->grounded;
    bool was_water = p->in_water;
    bool was_jetting = p->jetting;
    float pre_vy = p->vy;

    p->in_water = in_water_at(L, p->x + PW * .5f, p->y + PH * .5f);
    p->in_fan = fan_column(L, ts, p->x, p->y, PW, PH);
    if (p->in_water && !was_water && pre_vy > 120.0f) ev->splashed = true;

    /* ---- horizontal intent ---- */
    int dir = (in->right ? 1 : 0) - (in->left ? 1 : 0);
    if (dir) p->facing = dir;
    float top = RUN_MAX * (p->in_water ? WATER_RUN_K : 1.0f);
    float target = (float)dir * top;
    if (p->grounded) {
        float rate = dir == 0 ? GROUND_FRICTION
                   : (p->vx * (float)dir < 0 ? GROUND_TURN : GROUND_ACCEL);
        p->vx = approach(p->vx, target, rate * dt);
    } else {
        float rate = dir == 0 ? AIR_DRAG
                   : (p->vx * (float)dir < 0 ? AIR_ACCEL * 1.6f : AIR_ACCEL);
        p->vx = approach(p->vx, target, rate * dt);
    }

    /* ---- jump, coyote time, buffer ---- */
    if (p->grounded) p->coyote = COYOTE_TIME;
    else p->coyote -= dt;
    if (in->jump_pressed) p->jump_buffer = BUFFER_TIME;
    else p->jump_buffer -= dt;

    if (p->in_water) {
        if (in->jump_pressed) {
            /* a stroke; leaving the surface gets a proper hop */
            bool surface = !in_water_at(L, p->x + PW * .5f, p->y - 6);
            p->vy = surface ? -WATER_EXIT_BOOST : -WATER_STROKE;
            p->jump_buffer = 0;
            ev->jumped = true;
        }
        p->fuel = approach(p->fuel, p->max_fuel, JET_REFILL * dt);
        p->jet_ready = false;
        p->jump_cut_ready = false;
    } else if (p->jump_buffer > 0 && p->coyote > 0) {
        p->vy = -JUMP_SPEED;
        if (p->riding >= 0 && p->riding < mover_count && movers[p->riding].vy < 0)
            p->vy += movers[p->riding].vy;
        p->grounded = false;
        p->coyote = 0;
        p->jump_buffer = 0;
        p->jump_cut_ready = true;
        p->jet_ready = false;
        p->riding = -1;
        ev->jumped = true;
    } else if (!p->grounded) {
        if (in->jump_pressed) p->jet_ready = true;
        /* holding through the apex hands the climb to the jetpack */
        if (in->jump && p->vy > -70.0f) p->jet_ready = true;
    }

    if (!in->jump && p->jump_cut_ready && !p->jetting) {
        if (p->vy < -110.0f) p->vy *= JUMP_CUT;
        p->jump_cut_ready = false;
    }
    if (p->vy >= 0) p->jump_cut_ready = false;

    /* ---- jetpack ---- */
    bool jet = !p->grounded && !p->in_water && in->jump && p->jet_ready &&
               p->fuel > 0.0f;
    if (jet) {
        p->jet_ramp = approach(p->jet_ramp, 1.0f, dt / .07f);
        float accel = JET_ACCEL * (.55f + .45f * p->jet_ramp);
        if (p->vy > 0) p->vy -= JET_CATCH * dt;
        p->vy -= accel * dt;
        if (p->vy < -JET_MAX_RISE) p->vy = approach(p->vy, -JET_MAX_RISE, 1800 * dt);
        p->fuel -= JET_DRAIN * dt;
        if (p->fuel < 0) p->fuel = 0;
        p->jump_cut_ready = false;
    } else {
        p->jet_ramp = approach(p->jet_ramp, 0.0f, dt / .05f);
    }
    if (jet && !was_jetting) ev->jet_started = true;
    if (!jet && was_jetting) ev->jet_stopped = true;
    p->jetting = jet;

    /* ---- gravity, water, fans ---- */
    float g = GRAVITY * (p->in_water ? WATER_GRAVITY_K : 1.0f);
    /* a gentler apex makes jumps easier to steer */
    if (!p->grounded && fabsf(p->vy) < 45.0f && in->jump) g *= .6f;
    p->vy += g * dt;
    float max_fall = p->in_water ? WATER_MAX_FALL : MAX_FALL;
    if (p->in_water && p->vy < -WATER_EXIT_BOOST) p->vy = -WATER_EXIT_BOOST;
    if (p->in_fan) {
        p->vy -= FAN_ACCEL * dt;
        if (p->vy < -FAN_MAX_RISE) p->vy = -FAN_MAX_RISE;
    }
    if (p->vy > max_fall) p->vy = approach(p->vy, max_fall, 2400 * dt);

    if (p->grounded && !p->jetting) {
        p->fuel = approach(p->fuel, p->max_fuel, JET_REFILL * dt);
        p->jet_ready = false;
    }

    /* ---- carried by conveyors and movers ---- */
    float carry_x = p->grounded ? p->ground_vx : 0.0f;
    float carry_y = 0;
    if (p->riding >= 0 && p->riding < mover_count && p->grounded) {
        carry_x = movers[p->riding].vx;
        carry_y = movers[p->riding].vy;
    }

    /* ---- move X ---- */
    float dx = (p->vx + carry_x) * dt;
    p->x += dx;
    if (phys_rect_hits_solid(L, ts, p->x, p->y, PW, PH)) {
        if (dx > 0) {
            int tx = floor_div(p->x + PW - .01f);
            p->x = (float)(tx * TILE) - PW;
        } else if (dx < 0) {
            int tx = floor_div(p->x);
            p->x = (float)((tx + 1) * TILE);
        }
        /* a corner of a block, not a wall: nudge up past it */
        if (phys_rect_hits_solid(L, ts, p->x, p->y, PW, PH))
            p->x -= dx;
        p->vx = 0;
    }

    /* ---- move Y ---- */
    float prev_bottom = p->y + PH;
    float dy = (p->vy + carry_y) * dt;
    if (carry_y > 0 && p->grounded) dy += 1.0f; /* stay glued to a descending lift */
    p->y += dy;
    bool landed = false;
    float land_speed = pre_vy;
    if (dy > 0) {
        int ty = floor_div(p->y + PH - .01f);
        int x0 = floor_div(p->x), x1 = floor_div(p->x + PW - .01f);
        bool hit = false;
        for (int tx = x0; tx <= x1 && !hit; tx++) {
            if (phys_solid_at(L, ts, tx, ty)) hit = true;
            else if (solid_for_platform(L, tx, ty) && !in->down &&
                     prev_bottom <= (float)(ty * TILE) + .5f)
                hit = true;
        }
        if (hit) {
            p->y = (float)(ty * TILE) - PH;
            landed = true;
        }
        /* movers are one-way from above */
        int ride = -1;
        for (int i = 0; i < mover_count; i++) {
            const Mover *m = &movers[i];
            if (p->x + PW <= m->x || p->x >= m->x + m->w) continue;
            float mt = m->y;
            float prev_mt = m->y - m->vy * dt;
            if (prev_bottom <= prev_mt + 1.5f && p->y + PH >= mt) {
                if (!landed || mt - PH < p->y) {
                    p->y = mt - PH;
                    landed = true;
                    ride = i;
                }
            }
        }
        if (landed) {
            if (!was_grounded) { ev->landed = true; ev->land_speed = land_speed; }
            p->vy = 0;
            p->grounded = true;
            p->riding = ride;
        } else {
            p->grounded = false;
            p->riding = -1;
        }
    } else if (dy < 0) {
        if (phys_rect_hits_solid(L, ts, p->x, p->y, PW, PH)) {
            int ty = floor_div(p->y);
            p->y = (float)((ty + 1) * TILE);
            if (p->vy < 0) ev->bonked = true;
            p->vy = 0;
            p->jump_cut_ready = false;
        }
        p->grounded = false;
        p->riding = -1;
    } else {
        /* still: confirm there is ground beneath */
        bool ground = phys_rect_hits_solid(L, ts, p->x, p->y + PH, PW, 1);
        int ty = floor_div(p->y + PH + .5f);
        int x0 = floor_div(p->x), x1 = floor_div(p->x + PW - .01f);
        for (int tx = x0; tx <= x1 && !ground; tx++)
            if (solid_for_platform(L, tx, ty) && !in->down &&
                fabsf(p->y + PH - (float)(ty * TILE)) < .6f)
                ground = true;
        if (p->riding >= 0) ground = true;
        p->grounded = ground;
        if (!ground) p->riding = -1;
    }

    /* ---- what we stand on ---- */
    p->ground_vx = 0;
    if (p->grounded && p->riding < 0) {
        int ty = floor_div(p->y + PH + .5f);
        int x0 = floor_div(p->x + 1), x1 = floor_div(p->x + PW - 1.01f);
        for (int tx = x0; tx <= x1; tx++) {
            int t = phys_tile(L, tx, ty);
            if (t == T_CONV_L) p->ground_vx = -CONVEYOR_SPEED;
            else if (t == T_CONV_R) p->ground_vx = CONVEYOR_SPEED;
            else if (t == T_SPRING && phys_tile(L, floor_div(p->x + PW * .5f), ty) == T_SPRING) {
                p->vy = -SPRING_SPEED;
                p->grounded = false;
                p->jet_ready = false;
                p->jump_cut_ready = false;
                ev->sprung = true;
                ev->landed = false;
                break;
            }
        }
    }

    /* fell out of the world: the game handles it */
    if (p->grounded) p->air_time = 0;
    else p->air_time += dt;
}

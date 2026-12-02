/* fx.c - particle pool and shake. Contract: src/fx.h. */
#include "fx.h"

#include "draw.h"
#include "rules.h"

#include <math.h>
#include <string.h>

static float frand(Fx *fx)
{
    return (float)(rules_random(&fx->seed) & 0xffffu) / 65535.0f;
}

void fx_init(Fx *fx, uint32_t seed)
{
    memset(fx, 0, sizeof *fx);
    fx->seed = seed;
}

void fx_clear(Fx *fx)
{
    uint32_t seed = fx->seed;
    fx_init(fx, seed);
}

static Particle *spawn(Fx *fx)
{
    Particle *p = &fx->p[fx->next];
    fx->next = (fx->next + 1) % FX_PARTICLES;
    memset(p, 0, sizeof *p);
    p->alive = true;
    return p;
}

void fx_sparks(Fx *fx, float x, float y, int count, uint32_t color,
               float speed)
{
    for (int i = 0; i < count; i++) {
        Particle *p = spawn(fx);
        float angle = frand(fx) * 6.2831853f;
        float v = speed * (0.35f + 0.65f * frand(fx));
        p->x = x;
        p->y = y;
        p->vx = cosf(angle) * v;
        p->vy = sinf(angle) * v - speed * 0.25f;
        p->gravity = 260.0f;
        p->max_life = p->life = 0.35f + 0.45f * frand(fx);
        p->color = frand(fx) < 0.3f ? draw_mix(color, 0xffffff, 150u) : color;
        p->size = (uint8_t)(frand(fx) < 0.25f ? 2 : 1);
    }
}

void fx_motes(Fx *fx, float x, float y, int count, uint32_t color)
{
    for (int i = 0; i < count; i++) {
        Particle *p = spawn(fx);
        p->x = x + (frand(fx) - 0.5f) * 40.0f;
        p->y = y + (frand(fx) - 0.5f) * 20.0f;
        p->vx = (frand(fx) - 0.5f) * 30.0f;
        p->vy = -20.0f - 50.0f * frand(fx);
        p->gravity = -8.0f;
        p->max_life = p->life = 1.0f + 1.2f * frand(fx);
        p->color = color;
        p->size = 2;
    }
}

void fx_shake(Fx *fx, float amplitude)
{
    if (amplitude > fx->shake) fx->shake = amplitude;
    fx->shake_time = 0.0f;
}

void fx_update(Fx *fx, double dt)
{
    float step = (float)dt;
    for (int i = 0; i < FX_PARTICLES; i++) {
        Particle *p = &fx->p[i];
        if (!p->alive) continue;
        p->life -= step;
        if (p->life <= 0.0f) {
            p->alive = false;
            continue;
        }
        p->vy += p->gravity * step;
        p->vx *= 1.0f - 1.5f * step;
        p->x += p->vx * step;
        p->y += p->vy * step;
    }
    fx->shake_time += step;
    fx->shake -= step * 9.0f;
    if (fx->shake < 0.0f) fx->shake = 0.0f;
}

void fx_draw(const Fx *fx, Canvas *c)
{
    for (int i = 0; i < FX_PARTICLES; i++) {
        const Particle *p = &fx->p[i];
        unsigned strength;
        int x;
        int y;
        if (!p->alive) continue;
        strength = (unsigned)(255.0f * p->life / p->max_life);
        x = (int)lroundf(p->x);
        y = (int)lroundf(p->y);
        draw_glow(c, x, y, 3 + p->size * 2, p->color, strength / 2u);
        draw_blend_rect(c, x, y, p->size, p->size,
                        draw_mix(p->color, 0xffffff, 100u), strength);
    }
}

void fx_offset(const Fx *fx, int *dx, int *dy)
{
    float a = fx->shake;
    *dx = (int)lroundf(a * sinf(fx->shake_time * 71.0f));
    *dy = (int)lroundf(a * 0.7f * cosf(fx->shake_time * 53.0f));
}

int fx_alive(const Fx *fx)
{
    int count = 0;
    for (int i = 0; i < FX_PARTICLES; i++)
        if (fx->p[i].alive) count++;
    return count;
}

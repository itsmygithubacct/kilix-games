/* fx.h - sparks, motes and screen shake. Pure presentation: nothing here
 * affects puzzle state, and reduced motion turns it all off. */
#ifndef KILIX_LIGHTS_FX_H
#define KILIX_LIGHTS_FX_H

#include "canvas.h"

enum { FX_PARTICLES = 384 };

typedef struct Particle {
    float x, y, vx, vy;
    float life, max_life;
    float gravity;
    uint32_t color;
    uint8_t size;
    bool alive;
} Particle;

typedef struct Fx {
    Particle p[FX_PARTICLES];
    int next;
    float shake;          /* remaining shake amplitude in canvas pixels */
    float shake_time;
    uint32_t seed;
} Fx;

void fx_init(Fx *fx, uint32_t seed);
void fx_clear(Fx *fx);
/* Burst of `count` sparks from (x,y). */
void fx_sparks(Fx *fx, float x, float y, int count, uint32_t color,
               float speed);
/* Slow rising motes (celebration). */
void fx_motes(Fx *fx, float x, float y, int count, uint32_t color);
void fx_shake(Fx *fx, float amplitude);
void fx_update(Fx *fx, double dt);
void fx_draw(const Fx *fx, Canvas *c);
/* Current shake offset (whole pixels). */
void fx_offset(const Fx *fx, int *dx, int *dy);
int fx_alive(const Fx *fx);

#endif

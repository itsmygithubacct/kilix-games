/* art.h - generated rooms and the alpha-masked switch sprite. */
#ifndef KILIX_LIGHTS_ART_H
#define KILIX_LIGHTS_ART_H

#include "canvas.h"

typedef enum Backdrop {
    BACKDROP_TITLE = 0,
    BACKDROP_WORKSHOP,
    BACKDROP_GREENHOUSE,
    BACKDROP_OBSERVATORY,
    BACKDROP_THEATRE,
    BACKDROP_POWER,
    BACKDROP_COUNT
} Backdrop;

bool art_init(const char *argv0, bool verbose);
void art_shutdown(void);
bool art_ready(void);

/* True only when every room is present (the workshop and switch are
 * required to start at all; the others fall back to gradients). */
bool art_validate(const char *argv0, bool verbose);
void art_draw_backdrop(Canvas *canvas, Backdrop which);
void art_draw_room(Canvas *canvas);
/* light: 0 = off, 0.5 = dim, 1 = fully lit (eased values in between). */
void art_draw_switch(Canvas *canvas, int x, int y, int size,
                     float light, bool hover, bool focused, bool pressed);
bool art_switch_hit(int x, int y, int size, int px, int py);

#endif

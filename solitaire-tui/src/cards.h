/* cards.h - card art: faces, backs and shadows built for one card size. */
#ifndef KS_CARDS_H
#define KS_CARDS_H

#include "soft_raster.h"

#include <stdbool.h>

enum { BACK_COUNT = 5, TABLE_COUNT = 5 };

extern const char *const BACK_NAMES[BACK_COUNT];     /* file stems */
extern const char *const BACK_LABELS[BACK_COUNT];    /* shown in settings */

typedef struct CardSet {
    int w, h;
    float radius;
    int back;
    bool four_color;
    sr_canvas face[52];
    sr_canvas backs[BACK_COUNT];
    sr_canvas shadow;          /* soft shadow mask, shadow_pad larger all round */
    sr_canvas shadow_rim;      /* the same with the middle cut out (the card hides it) */
    int shadow_pad;
    bool built;
} CardSet;

/* Load court portraits and back art (once). Missing art falls back to drawn
 * designs; returns how many art files were found. */
int  cards_load_art(void);
void cards_free_art(void);
int  cards_art_expected(void);

bool cards_build(CardSet *cs, int w, int h, int back, bool four_color);
void cards_free(CardSet *cs);

uint32_t suit_color(int suit, bool four_color);

/* face < 0 draws the back. sx in (0,1] squeezes horizontally (flip). */
void card_draw(sr_canvas *c, const CardSet *cs, int face, float x, float y, float sx,
               float alpha);
void card_draw_shadow(sr_canvas *c, const CardSet *cs, float x, float y, float lift,
                      float alpha);
/* The shadow of a card drawn full width and opaque over it: only the rim. */
void card_draw_shadow_rim(sr_canvas *c, const CardSet *cs, float x, float y, float lift, float alpha);
/* A tiny card without art (picker thumbnails, title fan at small sizes). */
void card_draw_mini(sr_canvas *c, int face, float x, float y, float w, float h,
                    bool four_color);

#endif

/* layout.h - where every pile and card sits for a screen size. */
#ifndef KS_LAYOUT_H
#define KS_LAYOUT_H

#include "rules.h"

#include <stdbool.h>

typedef enum FanKind {
    FAN_STACK = 0,      /* all cards at the origin */
    FAN_DOWN,           /* tableau column */
    FAN_WASTE,          /* deal-three waste: the top cards fan right */
    FAN_SPIDER_STOCK    /* one small step per remaining deal */
} FanKind;

typedef struct Layout {
    int W, H;
    int cw, ch;               /* card size */
    int hud_h, margin;
    float px[MAX_PILES], py[MAX_PILES];
    uint8_t fan[MAX_PILES];
    float fd[MAX_PILES], fu[MAX_PILES];   /* per-column face-down / face-up step */
    float bottom;             /* lowest y a column may reach */
    float waste_step;
} Layout;

typedef struct Rect { float x, y, w, h; } Rect;

void layout_compute(Layout *L, const Game *g, int W, int H);
/* Refresh per-column fan steps so long columns fit (call each frame). */
void layout_fans(Layout *L, const Game *g);
void layout_card_pos(const Layout *L, const Game *g, int pile, int idx, float *x, float *y);
Rect layout_pile_rect(const Layout *L, const Game *g, int pile);   /* empty-pile spot */
/* Draw order of a resting card (larger is on top). */
int  layout_z(const Game *g, int pile, int idx);
/* Topmost card under the point: returns pile (and *idx), or a pile whose
 * empty spot is under it (*idx = -1), or -1. */
int  layout_hit(const Layout *L, const Game *g, float x, float y, int *idx);
/* Area (in pixels) the drop zone of pile shares with rect r. */
float layout_drop_overlap(const Layout *L, const Game *g, int pile, Rect r);

static inline bool rect_has(Rect r, float x, float y)
{
    return x >= r.x && y >= r.y && x < r.x + r.w && y < r.y + r.h;
}

#endif

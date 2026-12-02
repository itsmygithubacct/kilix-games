/* layout.c - responsive table layout for every variant. */
#include "layout.h"

#include <math.h>
#include <string.h>

#define NONE 255u

static float minf(float a, float b) { return a < b ? a : b; }
static float maxf(float a, float b) { return a > b ? a : b; }

void layout_compute(Layout *L, const Game *g, int W, int H)
{
    memset(L, 0, sizeof *L);
    L->W = W;
    L->H = H;
    L->hud_h = (int)maxf(26, minf(54, H * 0.058f));
    L->margin = (int)maxf(6, minf(28, W * 0.014f));
    float m = (float)L->margin;
    float top = L->hud_h + m * 0.9f;
    float avail_w = W - 2 * m, avail_h = H - top - m;
    float cw = 0, gap = 0;
    int ncol = 7;
    float rows_h = 4.3f, gap_k = 0.16f;

    switch (g->variant) {
    case V_SPIDER1: case V_SPIDER2: case V_SPIDER4: ncol = 10; gap_k = 0.12f; rows_h = 4.9f; break;
    case V_FREECELL: ncol = 8; gap_k = 0.14f; rows_h = 4.4f; break;
    case V_PYRAMID: ncol = 11; gap_k = 0.10f; rows_h = 4.15f; break;
    case V_TRIPEAKS: ncol = 10; gap_k = 0.06f; rows_h = 3.95f; break;
    default: break;
    }
    cw = avail_w / (ncol + (ncol - 1) * gap_k);
    cw = minf(cw, avail_h / rows_h / 1.4f);
    cw = maxf(cw, 24);
    L->cw = (int)cw;
    L->ch = (int)lroundf(L->cw * 1.4f);
    cw = (float)L->cw;
    float ch = (float)L->ch;
    gap = cw * gap_k;
    float grid_w = ncol * cw + (ncol - 1) * gap;
    float x0 = (W - grid_w) / 2;
    L->bottom = H - m;
    L->waste_step = cw * 0.24f;
#define COLX(i) (x0 + (i) * (cw + gap))
    for (int i = 0; i < g->npiles; i++) L->fan[i] = FAN_STACK;

    switch (g->variant) {
    case V_KLONDIKE1: case V_KLONDIKE3:
        L->px[g->stock] = COLX(0); L->py[g->stock] = top;
        L->px[g->waste] = COLX(1); L->py[g->waste] = top;
        L->fan[g->waste] = g->variant == V_KLONDIKE3 ? FAN_WASTE : FAN_STACK;
        for (int i = 0; i < 4; i++) { L->px[g->found0 + i] = COLX(3 + i); L->py[g->found0 + i] = top; }
        for (int i = 0; i < 7; i++) {
            L->px[g->tab0 + i] = COLX(i);
            L->py[g->tab0 + i] = top + ch * 1.24f;
            L->fan[g->tab0 + i] = FAN_DOWN;
        }
        break;
    case V_SPIDER1: case V_SPIDER2: case V_SPIDER4:
        L->px[g->stock] = COLX(0); L->py[g->stock] = top;
        L->fan[g->stock] = FAN_SPIDER_STOCK;
        for (int i = 0; i < 8; i++) { L->px[g->found0 + i] = COLX(2 + i); L->py[g->found0 + i] = top; }
        for (int i = 0; i < 10; i++) {
            L->px[g->tab0 + i] = COLX(i);
            L->py[g->tab0 + i] = top + ch * 1.2f;
            L->fan[g->tab0 + i] = FAN_DOWN;
        }
        break;
    case V_FREECELL:
        for (int i = 0; i < 4; i++) { L->px[g->cell0 + i] = COLX(i) - gap * 0.3f; L->py[g->cell0 + i] = top; }
        for (int i = 0; i < 4; i++) { L->px[g->found0 + i] = COLX(4 + i) + gap * 0.3f; L->py[g->found0 + i] = top; }
        for (int i = 0; i < 8; i++) {
            L->px[g->tab0 + i] = COLX(i);
            L->py[g->tab0 + i] = top + ch * 1.24f;
            L->fan[g->tab0 + i] = FAN_DOWN;
        }
        break;
    case V_PYRAMID: {
        float step = ch * 0.5f;
        float total_h = ch + 6 * step;
        float y0 = top + maxf(0, (avail_h - total_h) / 2);
        float half = (cw + gap) / 2;
        float px0 = (W - (7 * cw + 6 * gap)) / 2;
        for (int i = 0; i < g->nslot; i++) {
            const Pile *p = &g->p[g->slot0 + i];
            L->px[g->slot0 + i] = px0 + p->x * half;
            L->py[g->slot0 + i] = y0 + p->row * step;
        }
        /* stock and waste down the left, the discard on the right */
        L->px[g->stock] = COLX(0); L->py[g->stock] = y0;
        L->px[g->waste] = COLX(0); L->py[g->waste] = y0 + ch * 1.3f;
        L->px[g->found0] = COLX(10); L->py[g->found0] = y0;
        break;
    }
    case V_TRIPEAKS: {
        float step = ch * 0.5f;
        float total_h = ch + 3 * step + ch * 0.4f + ch;
        float y0 = top + maxf(0, (avail_h - total_h) / 2);
        float half = (cw + gap) / 2;
        for (int i = 0; i < g->nslot; i++) {
            const Pile *p = &g->p[g->slot0 + i];
            L->px[g->slot0 + i] = x0 + p->x * half;
            L->py[g->slot0 + i] = y0 + p->row * step;
        }
        float by = y0 + ch + 3 * step + ch * 0.4f;
        L->px[g->stock] = W / 2.0f - cw * 1.9f; L->py[g->stock] = by;
        L->px[g->waste] = W / 2.0f + cw * 0.4f; L->py[g->waste] = by;
        break;
    }
    default:
        break;
    }
#undef COLX
    layout_fans(L, g);
}

void layout_fans(Layout *L, const Game *g)
{
    float ch = (float)L->ch;
    for (int i = 0; i < g->npiles; i++) {
        if (L->fan[i] != FAN_DOWN) continue;
        const Pile *p = &g->p[i];
        float fd = ch * 0.11f, fu = ch * 0.27f;
        int up = p->n - p->down;
        float need = p->down * fd + (up > 1 ? up - 1 : 0) * fu;
        float avail = L->bottom - L->py[i] - ch;
        if (need > avail && need > 0) {
            float k = maxf(avail, 0) / need;
            /* face-down cards squeeze first; a face-up card keeps its index readable */
            fd = maxf(fd * k, ch * 0.035f);
            float rest = avail - p->down * fd;
            fu = up > 1 ? maxf(ch * 0.19f, minf(ch * 0.27f, rest / (up - 1))) : fu;
            if (up > 1 && p->down * fd + (up - 1) * fu > avail) {
                /* still too long: the cards may run to the screen edge */
                float edge = L->H - 2.0f - L->py[i] - ch;
                fu = maxf(ch * 0.10f, minf(fu, (edge - p->down * fd) / (up - 1)));
            }
        }
        L->fd[i] = fd;
        L->fu[i] = fu;
    }
}

void layout_card_pos(const Layout *L, const Game *g, int pile, int idx, float *x, float *y)
{
    const Pile *p = &g->p[pile];
    float bx = L->px[pile], by = L->py[pile];
    switch (L->fan[pile]) {
    case FAN_DOWN: {
        int downs = idx < p->down ? idx : p->down;
        int ups = idx - downs;
        *x = bx;
        *y = by + downs * L->fd[pile] + ups * L->fu[pile];
        return;
    }
    case FAN_WASTE: {
        int shown = g->fan ? g->fan : 1;
        if (shown > 3) shown = 3;
        if (shown > p->n) shown = p->n;
        int first = p->n - shown;
        *x = bx + (idx >= first ? (idx - first) * L->waste_step : 0);
        *y = by;
        return;
    }
    case FAN_SPIDER_STOCK:
        *x = bx + (idx / 10) * L->cw * 0.16f;
        *y = by;
        return;
    default: {
        /* a stack shows a hint of depth */
        int depth = p->kind == PK_STOCK ? idx / 8 : 0;
        if (depth > 3) depth = 3;
        *x = bx - depth * 0.8f;
        *y = by - depth * 0.8f;
        return;
    }
    }
}

Rect layout_pile_rect(const Layout *L, const Game *g, int pile)
{
    (void)g;
    return (Rect){L->px[pile], L->py[pile], (float)L->cw, (float)L->ch};
}

int layout_z(const Game *g, int pile, int idx)
{
    const Pile *p = &g->p[pile];
    if (p->kind == PK_SLOT) return 10000 + p->row * 100 + p->x;
    return pile * 256 + idx;
}

int layout_hit(const Layout *L, const Game *g, float x, float y, int *idx)
{
    int best = -1, best_idx = -1, best_z = -1;
    for (int pile = 0; pile < g->npiles; pile++) {
        const Pile *p = &g->p[pile];
        for (int i = p->n - 1; i >= 0; i--) {
            float cx, cy;
            layout_card_pos(L, g, pile, i, &cx, &cy);
            Rect r = {cx, cy, (float)L->cw, (float)L->ch};
            if (!rect_has(r, x, y)) continue;
            int z = layout_z(g, pile, i);
            if (z > best_z) { best_z = z; best = pile; best_idx = i; }
            break;
        }
        if (p->n == 0 && p->kind != PK_SLOT && rect_has(layout_pile_rect(L, g, pile), x, y) && best_z < 0) {
            best = pile;
            best_idx = -1;
        }
    }
    *idx = best_idx;
    return best;
}

float layout_drop_overlap(const Layout *L, const Game *g, int pile, Rect r)
{
    const Pile *p = &g->p[pile];
    Rect z = layout_pile_rect(L, g, pile);
    if (p->n) {
        float x, y;
        layout_card_pos(L, g, pile, p->n - 1, &x, &y);
        if (L->fan[pile] == FAN_DOWN) {
            z.h = y + L->ch - z.y + L->ch * 0.4f;   /* the whole column, a little past it */
        } else {
            z.x = x;
            z.y = y;
        }
    } else if (L->fan[pile] == FAN_DOWN) {
        z.h += L->ch * 0.4f;
    }
    float ox = minf(r.x + r.w, z.x + z.w) - maxf(r.x, z.x);
    float oy = minf(r.y + r.h, z.y + z.h) - maxf(r.y, z.y);
    return ox > 0 && oy > 0 ? ox * oy : 0;
}

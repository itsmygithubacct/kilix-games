/* Where everything goes for a canvas size, and what a pointer is over.
 * draw.c and app.c both use these, so what is drawn is what is clicked. */
#include "gfx.h"

#include <math.h>

bool rect_has(Rect r, float x, float y)
{
    return x >= r.x && x < r.x + r.w && y >= r.y && y < r.y + r.h;
}

static Rect rect(float x, float y, float w, float h)
{
    Rect r = { x, y, w, h };
    return r;
}

void layout_compute(Layout *l, int w, int h, int variant)
{
    if (w < 1) w = 960;
    if (h < 1) h = 600;
    l->w = w;
    l->h = h;
    float s = fminf((float)w / 960.0f, (float)h / 600.0f);
    l->scale = clampf_(s, 0.5f, 2.4f);
    s = l->scale;
    float fw = (float)w, fh = (float)h;
    float top_h = 54.0f * s, bottom_h = 34.0f * s, m = 16.0f * s;
    l->top = rect(0, 0, fw, top_h);
    l->bottom = rect(0, fh - bottom_h, fw, bottom_h);

    int cols = 3, rows = 3;
    if (variant == VAR_SQUARES) cols = rows = 4;
    else if (variant == VAR_GRAVITY) cols = 7, rows = 6;
    else if (variant == VAR_FIVE || variant == VAR_ULTIMATE) cols = rows = 9;
    float aspect = (float)cols / (float)rows;

    l->narrow = fw / fh < 1.22f;
    float avail_x, avail_y, avail_w, avail_h;
    if (!l->narrow) {
        float pw = fminf(230.0f * s, fw * 0.22f);
        l->panel[0] = rect(m, top_h + m, pw, fh - top_h - bottom_h - 2 * m);
        l->panel[1] = rect(fw - m - pw, top_h + m, pw, fh - top_h - bottom_h - 2 * m);
        avail_x = m * 2 + pw;
        avail_w = fw - 2 * avail_x;
        avail_y = top_h + m;
        avail_h = fh - top_h - bottom_h - 2 * m;
    } else {
        float ph = 92.0f * s;
        float pw = (fw - 3 * m) / 2;
        l->panel[0] = rect(m, top_h + 4 * s, pw, ph);
        l->panel[1] = rect(2 * m + pw, top_h + 4 * s, pw, ph);
        avail_x = m;
        avail_w = fw - 2 * m;
        avail_y = top_h + ph + m;
        avail_h = fh - avail_y - bottom_h - m;
    }
    /* the slab around the grid takes a margin of its own */
    float pad = 22.0f * s;
    avail_w -= 2 * pad;
    avail_h -= 2 * pad;
    float bw = avail_w, bh = bw / aspect;
    if (bh > avail_h) {
        bh = avail_h;
        bw = bh * aspect;
    }
    if (bw < 10) bw = 10;
    if (bh < 10) bh = 10;
    l->board = rect(floorf(avail_x + pad + (avail_w - bw) / 2),
                    floorf(avail_y + pad + (avail_h - bh) / 2), floorf(bw), floorf(bh));
}

Rect cell_rect(const Layout *l, const Pos *p, int cell)
{
    Rect b = l->board;
    if (p->variant == VAR_ULTIMATE) {
        float gap = b.w * 0.035f;
        float sb = (b.w - 2 * gap) / 3.0f, cs = sb / 3.0f;
        int board = ult_board_of(cell), local = ult_local_of(cell);
        return rect(b.x + (float)(board % 3) * (sb + gap) + (float)(local % 3) * cs,
                    b.y + (float)(board / 3) * (sb + gap) + (float)(local / 3) * cs, cs, cs);
    }
    float cw = b.w / (float)p->w, ch = b.h / (float)p->h;
    return rect(b.x + (float)(cell % p->w) * cw, b.y + (float)(cell / p->w) * ch, cw, ch);
}

int layout_hit_cell(const App *a, float x, float y)
{
    const Pos *p = &a->pos;
    const Rect b = a->lay.board;
    if (p->variant == VAR_GRAVITY) {
        /* anywhere in a column, or just above the board, drops there */
        if (x < b.x || x >= b.x + b.w || y < b.y - b.h * 0.2f || y >= b.y + b.h) return -1;
        int col = (int)((x - b.x) / (b.w / (float)p->w));
        if (col < 0 || col >= p->w) return -1;
        int c = pos_drop_cell(p, col);
        return c >= 0 ? c : -1;
    }
    if (!rect_has(b, x, y)) return -1;
    for (int c = 0; c < p->w * p->h; c++)
        if (rect_has(cell_rect(&a->lay, p, c), x, y)) return c;
    return -1;
}

/* Vertical list of items, centred on cx, starting at y0. */
static void stack(UiItem *items, int n, float cx, float y0, float w, float ih, float gap)
{
    for (int i = 0; i < n; i++) {
        items[i].r = rect(cx - w / 2, y0 + (float)i * (ih + gap), w, ih);
    }
}

void layout_items(const App *a, UiItem *items, int n)
{
    const Layout *l = &a->lay;
    float s = l->scale, fw = (float)l->w, fh = (float)l->h;
    float ih = 44.0f * s, gap = 8.0f * s;
    if (n <= 0) return;
    float block = (float)n * (ih + gap) - gap;

    if (a->overlay == OV_PAUSE || a->overlay == OV_CONFIRM) {
        float y0 = fh * 0.5f - block / 2 + 30.0f * s;
        stack(items, n, fw / 2, y0, 300.0f * s, ih, gap);
        return;
    }
    if (a->overlay == OV_RESULT) {
        float y0 = fh * 0.5f + 20.0f * s;
        if (y0 + block > fh - 20 * s) y0 = fh - 20 * s - block;
        stack(items, n, fw / 2, y0, 300.0f * s, ih, gap);
        return;
    }
    switch (a->screen) {
    case SCR_TITLE: {
        float y0 = fh * 0.46f;
        if (y0 + block > fh - 44 * s) y0 = fh - 44 * s - block;
        stack(items, n, fw / 2, y0, 340.0f * s, ih, gap);
        break;
    }
    case SCR_SETUP: {
        ih = 50.0f * s;
        gap = 10.0f * s;
        float w = fminf(500.0f * s, fw * 0.52f);
        stack(items, n, fw * 0.05f + w / 2, 96.0f * s, w, ih, gap);
        break;
    }
    case SCR_SETTINGS: {
        float w = fminf(600.0f * s, fw * 0.86f);
        stack(items, n, fw / 2, 100.0f * s, w, ih, gap);
        break;
    }
    case SCR_STATS:
    case SCR_HELP: {
        float w = 230.0f * s, total = (float)n * w + (float)(n - 1) * 16.0f * s;
        for (int i = 0; i < n; i++)
            items[i].r = rect(fw / 2 - total / 2 + (float)i * (w + 16.0f * s),
                              fh - 66.0f * s, w, ih);
        break;
    }
    default:
        break;
    }
}

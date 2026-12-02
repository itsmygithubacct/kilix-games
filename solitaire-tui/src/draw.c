/* draw.c - UI layout and every pixel the game draws. */
#include "app.h"
#include "gfx.h"

#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#define NONE 255u

static const uint32_t GOLD = 0xE8C77A, IVORY = 0xF6F1E4, INK = 0x1A1410;
static const uint32_t PANEL = 0x0C141B, HINT = 0x8FE6FF, DROP = 0xB6F28A;

static float clampf(float v, float lo, float hi) { return v < lo ? lo : v > hi ? hi : v; }

static int base_px(const App *a) { return (int)clampf(a->L.H / 38.0f, 11, 30); }

static Button *add_button(App *a, float x, float y, float w, float h, int action, int arg,
                          const char *label, int style, bool focusable)
{
    if (a->nbuttons >= MAX_BUTTONS) return NULL;
    Button *b = &a->buttons[a->nbuttons++];
    memset(b, 0, sizeof *b);
    b->x = x; b->y = y; b->w = w; b->h = h;
    b->action = action;
    b->arg = arg;
    b->enabled = true;
    b->focusable = focusable;
    b->style = (uint8_t)style;
    snprintf(b->label, sizeof b->label, "%s", label ? label : "");
    return b;
}

static void menu_column(App *a, const int *actions, const char *const *labels, int n,
                        float cx, float y0, float y1, float w)
{
    float h = clampf((y1 - y0) / (n * 1.24f), 22, 54);
    float total = n * h * 1.24f - h * 0.24f;
    float y = y0 + ((y1 - y0) - total) / 2;
    for (int i = 0; i < n; i++, y += h * 1.24f)
        add_button(a, cx - w / 2, y, w, h, actions[i], 0, labels[i], BS_MENU, true);
}

static void panel_rect(const App *a, float fw, float fh, float *x, float *y, float *w, float *h)
{
    *w = clampf(a->L.W * fw, 240, 1100);
    *h = clampf(a->L.H * fh, 180, 900);
    if (*w > a->L.W - 16) *w = a->L.W - 16.0f;
    if (*h > a->L.H - 16) *h = a->L.H - 16.0f;
    *x = (a->L.W - *w) / 2;
    *y = (a->L.H - *h) / 2;
}

void ui_build(App *a)
{
    float W = (float)a->L.W, H = (float)a->L.H;
    a->nbuttons = 0;
    if (W <= 0) return;
    int bp = base_px(a);

    if (a->overlay == OV_PAUSE) {
        static const int act[] = {ACT_RESUME, ACT_RESTART, ACT_NEW_DEAL, ACT_PICK, ACT_SETTINGS, ACT_HELP, ACT_TITLE};
        static const char *const lab[] = {"Resume", "Restart this deal", "New deal", "Choose game",
                                          "Settings", "How to play", "Title screen"};
        float x, y, w, h;
        panel_rect(a, 0.34f, 0.78f, &x, &y, &w, &h);
        menu_column(a, act, lab, 7, W / 2, y + h * 0.16f, y + h - h * 0.04f, w * 0.78f);
        return;
    }
    if (a->overlay == OV_WIN) {
        static const int act[] = {ACT_NEW_DEAL, ACT_PICK, ACT_TITLE};
        static const char *const lab[] = {"Deal again", "Choose game", "Title screen"};
        float x, y, w, h;
        panel_rect(a, 0.42f, 0.66f, &x, &y, &w, &h);
        menu_column(a, act, lab, 3, W / 2, y + h * 0.60f, y + h - h * 0.04f, w * 0.6f);
        return;
    }
    if (a->overlay == OV_CONFIRM) {
        float x, y, w, h;
        panel_rect(a, 0.36f, 0.3f, &x, &y, &w, &h);
        float bh = clampf(h * 0.22f, 24, 50), bw = w * 0.32f;
        add_button(a, W / 2 - bw - 8, y + h - bh * 1.5f, bw, bh, ACT_CONFIRM_YES, 0, "Clear them", BS_MENU, true);
        add_button(a, W / 2 + 8, y + h - bh * 1.5f, bw, bh, ACT_CONFIRM_NO, 0, "Keep", BS_MENU, true);
        return;
    }
    switch (a->screen) {
    case SCR_TITLE: {
        int act[7];
        const char *lab[7];
        static char newlab[48];
        int n = 0;
        if (a->game_live) { act[n] = ACT_CONTINUE; lab[n++] = "Continue"; }
        snprintf(newlab, sizeof newlab, "New %s", variant_name((Variant)a->set.last_variant));
        act[n] = ACT_NEW_GAME; lab[n++] = newlab;
        act[n] = ACT_PICK; lab[n++] = "Choose game";
        act[n] = ACT_STATS; lab[n++] = "Statistics";
        act[n] = ACT_SETTINGS; lab[n++] = "Settings";
        act[n] = ACT_HELP; lab[n++] = "How to play";
        act[n] = ACT_QUIT; lab[n++] = "Quit";
        float w = clampf(W * 0.26f, 200, 380);
        menu_column(a, act, lab, n, W / 2, H * 0.43f, H * 0.93f, w);
        break;
    }
    case SCR_PICK: {
        float gw = W * 0.9f, gh = H * 0.6f;
        float tw = gw / 4, th = gh / 2;
        float x0 = (W - gw) / 2, y0 = H * 0.16f;
        for (int v = 0; v < V_COUNT; v++)
            add_button(a, x0 + (v % 4) * tw + 6, y0 + (v / 4) * th + 6, tw - 12, th - 12, ACT_PLAY_VARIANT, v,
                       variant_name((Variant)v), BS_TILE, false);
        float bh = clampf(H * 0.055f, 24, 46);
        add_button(a, x0 + 6, H - bh * 1.5f, clampf(W * 0.14f, 110, 200), bh, ACT_BACK, 0, "Back", BS_SMALL, false);
        break;
    }
    case SCR_GAME: {
        if (a->demo) break;
        float hh = (float)a->L.hud_h;
        float bh = hh * 0.66f, y = (hh - bh) / 2;
        static const int act[] = {ACT_MENU, ACT_NEW_DEAL, ACT_HINT, ACT_UNDO};
        static const char *const lab[] = {"Menu", "New", "Hint", "Undo"};
        float x = W - a->L.margin;
        int px = (int)(bh * 0.5f);
        for (int i = 0; i < 4; i++) {
            float w = text_width(FONT_UI, px, lab[i]) + bh * 0.9f;
            x -= w;
            Button *b = add_button(a, x, y, w, bh, act[i], 0, lab[i], BS_HUD, false);
            if (b && act[i] == ACT_UNDO) b->enabled = a->undo_n > 0 && !a->won_recorded;
            x -= bh * 0.25f;
        }
        if (game_can_finish(&a->g) && !a->finishing && !a->won_recorded) {
            float w = text_width(FONT_UI, px, "Finish") + bh * 0.9f;
            x -= w + bh * 0.3f;
            add_button(a, x, y, w, bh, ACT_FINISH, 0, "Finish", BS_HUD, false);
        }
        break;
    }
    case SCR_SETTINGS: {
        float x, y, w, h;
        panel_rect(a, 0.8f, 0.82f, &x, &y, &w, &h);
        float rx = x + w * 0.05f, rw = w * 0.52f;
        float rh = clampf(h * 0.085f, 24, 58), ry = y + h * 0.17f;
        for (int r = 0; r < 7; r++, ry += rh * 1.12f) {
            add_button(a, rx, ry, rw, rh, ACT_SETTING_ROW, r, "", BS_ROW, false);
            float ab = rh * 0.8f;
            add_button(a, rx + rw * 0.52f, ry + (rh - ab) / 2, ab, ab, ACT_SETTING_PREV, r, "<", BS_ARROW, false);
            add_button(a, rx + rw - ab - rh * 0.1f, ry + (rh - ab) / 2, ab, ab, ACT_SETTING_NEXT, r, ">", BS_ARROW, false);
        }
        float bh = clampf(h * 0.075f, 24, 46);
        add_button(a, rx, y + h - bh * 1.45f, clampf(w * 0.18f, 100, 200), bh, ACT_BACK, 0, "Done", BS_SMALL, false);
        (void)bp;
        break;
    }
    case SCR_STATS: {
        float x, y, w, h;
        panel_rect(a, 0.9f, 0.82f, &x, &y, &w, &h);
        float bh = clampf(h * 0.075f, 24, 46);
        add_button(a, x + w * 0.04f, y + h - bh * 1.45f, clampf(w * 0.16f, 100, 200), bh, ACT_BACK, 0, "Back", BS_SMALL, false);
        float rw = clampf(w * 0.24f, 150, 280);
        add_button(a, x + w - w * 0.04f - rw, y + h - bh * 1.45f, rw, bh, ACT_RESET_STATS, 0, "Reset statistics",
                   BS_SMALL, false);
        break;
    }
    case SCR_HELP: {
        float x, y, w, h;
        panel_rect(a, 0.78f, 0.86f, &x, &y, &w, &h);
        float ab = clampf(h * 0.08f, 24, 48);
        add_button(a, x + w * 0.04f, y + h * 0.045f, ab, ab, ACT_PAGE_PREV, 0, "<", BS_ARROW, false);
        add_button(a, x + w - w * 0.04f - ab, y + h * 0.045f, ab, ab, ACT_PAGE_NEXT, 0, ">", BS_ARROW, false);
        float bh = clampf(h * 0.07f, 24, 46);
        add_button(a, x + (w - clampf(w * 0.18f, 100, 200)) / 2, y + h - bh * 1.4f, clampf(w * 0.18f, 100, 200), bh,
                   ACT_BACK, 0, "Got it", BS_SMALL, false);
        break;
    }
    default:
        break;
    }
}

/* ------------------------------------------------------------ buttons */

static void draw_chevron(sr_canvas *c, float cx, float cy, float s, int dir, uint32_t col, float alpha)
{
    sr_line(c, cx + dir * -s * 0.25f, cy - s * 0.45f, cx + dir * s * 0.25f, cy, s * 0.16f, col, alpha, 0, 0);
    sr_line(c, cx + dir * s * 0.25f, cy, cx + dir * -s * 0.25f, cy + s * 0.45f, s * 0.16f, col, alpha, 0, 0);
}

static void draw_buttons(App *a, sr_canvas *fb)
{
    for (int i = 0; i < a->nbuttons; i++) {
        const Button *b = &a->buttons[i];
        bool hot = b->enabled && (i == a->hover || (b->focusable && i == a->menu_index));
        float alpha = b->enabled ? 1.0f : 0.4f;
        switch (b->style) {
        case BS_MENU: case BS_SMALL: {
            float r = b->h * 0.28f;
            if (hot) {
                draw_glow(fb, b->x, b->y, b->w, b->h, r, GOLD, 0.35f, 2.0f);
                gfx_fill_round_rect(fb, b->x, b->y, b->w, b->h, r, GOLD, 0.95f);
                gfx_fill_round_rect(fb, b->x + 2, b->y + 2, b->w - 4, b->h * 0.45f, r, 0xFFFFFF, 0.18f);
            } else {
                gfx_fill_round_rect(fb, b->x, b->y + 2, b->w, b->h, r, 0x000000, 0.25f);
                gfx_fill_round_rect(fb, b->x, b->y, b->w, b->h, r, PANEL, 0.78f);
                gfx_stroke_round_rect(fb, b->x + 0.5f, b->y + 0.5f, b->w - 1, b->h - 1, r, 1.2f, GOLD, 0.45f);
            }
            int px = text_fit(FONT_UI, b->label, (int)(b->w * 0.86f), (int)(b->h * 0.46f), 8);
            text_draw_center(fb, FONT_UI, px, b->x + b->w / 2,
                             b->y + (b->h - text_line_height(FONT_UI, px)) / 2 + px * 0.06f, b->label,
                             hot ? INK : IVORY, alpha);
            break;
        }
        case BS_HUD: {
            float r = b->h * 0.5f;
            bool finish = b->action == ACT_FINISH;
            if (hot || finish) {
                float pulse = finish && !hot ? 0.65f + 0.35f * sinf((float)a->time * 4) : 1.0f;
                gfx_fill_round_rect(fb, b->x, b->y, b->w, b->h, r, GOLD, 0.92f * pulse);
            } else {
                gfx_fill_round_rect(fb, b->x, b->y, b->w, b->h, r, 0x000000, 0.32f);
                gfx_stroke_round_rect(fb, b->x + 0.5f, b->y + 0.5f, b->w - 1, b->h - 1, r, 1.0f, IVORY, 0.22f * alpha);
            }
            int px = (int)(b->h * 0.5f);
            text_draw_center(fb, FONT_UI, px, b->x + b->w / 2, b->y + (b->h - text_line_height(FONT_UI, px)) / 2 + px * 0.06f,
                             b->label, hot || finish ? INK : IVORY, alpha);
            break;
        }
        case BS_ARROW: {
            float r = b->w / 2;
            sr_fill_circle(fb, b->x + r, b->y + r, r, hot ? GOLD : PANEL, hot ? 0.95f : 0.7f);
            sr_ring(fb, b->x + r, b->y + r, r - 0.5f, 1.2f, GOLD, 0.5f);
            draw_chevron(fb, b->x + r, b->y + r, r * 0.9f, b->label[0] == '<' ? -1 : 1, hot ? INK : IVORY, 1.0f);
            break;
        }
        default:
            break;
        }
    }
}

/* ------------------------------------------------------------ table */

static void draw_background(App *a, sr_canvas *fb, float dim)
{
    bool have = a->bg.px && a->bg.w == fb->w && a->bg.h == fb->h;
    if (have && dim > 0) {
        /* menus sit on a dimmed table: dim it once, not every frame */
        sr_canvas *d = &a->bg_dim;
        if (d->w != fb->w || d->h != fb->h || a->bg_dim_val != dim || a->bg_dim_gen != a->layout_gen) {
            if (d->w != fb->w || d->h != fb->h) {
                sr_canvas_free(d);
                sr_canvas_init(d, fb->w, fb->h);
            }
            if (d->px) {
                memcpy(d->px, a->bg.px, (size_t)fb->w * fb->h * 4);
                sr_fill_rect(d, 0, 0, (float)fb->w, (float)fb->h, 0x000000, dim);
                a->bg_dim_val = dim;
                a->bg_dim_gen = a->layout_gen;
            }
        }
        if (d->px) {
            memcpy(fb->px, d->px, (size_t)fb->w * fb->h * 4);
            return;
        }
    }
    if (have) sr_blit(fb, &a->bg, 0, 0);
    else sr_clear(fb, 0x123524);
    if (dim > 0) sr_fill_rect(fb, 0, 0, (float)fb->w, (float)fb->h, 0x000000, dim);
}

static void draw_recycle(sr_canvas *c, float cx, float cy, float r, float alpha)
{
    float xs[64], ys[64];
    int n = 0;
    for (float t = 0.6f; t < 5.6f && n < 64; t += 0.12f, n++) {
        xs[n] = cx + cosf(t) * r;
        ys[n] = cy + sinf(t) * r;
    }
    sr_polyline(c, xs, ys, (size_t)n, r * 0.18f, IVORY, alpha, 0, 0, 0, SR_CAP_ROUND);
    float ex = xs[n - 1], ey = ys[n - 1];
    float tx[3] = {ex + r * 0.35f, ex - r * 0.25f, ex + r * 0.05f};
    float ty[3] = {ey - r * 0.35f, ey - r * 0.1f, ey + r * 0.38f};
    sr_fill_polygon_aa(c, tx, ty, 3, IVORY, alpha);
}

static void draw_spot(App *a, sr_canvas *fb, int pile)
{
    const Game *g = &a->g;
    const Pile *p = &g->p[pile];
    if (p->kind == PK_SLOT) return;
    if (p->kind == PK_STOCK && g->variant >= V_SPIDER1 && g->variant <= V_SPIDER4 && p->n == 0) return;
    float x = a->L.px[pile], y = a->L.py[pile], w = (float)a->L.cw, h = (float)a->L.ch;
    float r = a->cs.radius;
    gfx_fill_round_rect(fb, x, y, w, h, r, 0x000000, 0.18f);
    gfx_stroke_round_rect(fb, x + 1, y + 1, w - 2, h - 2, r, clampf(w / 70, 1.2f, 2.5f), IVORY, 0.26f);
    if (p->n) return;
    int px = (int)(w * 0.42f);
    if (p->kind == PK_FOUND) {
        const char *t = g->variant == V_PYRAMID ? "" : (g->variant >= V_SPIDER1 && g->variant <= V_SPIDER4 ? "K" : "A");
        text_draw_center(fb, FONT_SERIF, px, x + w / 2, y + h / 2 - px * 0.62f, t, IVORY, 0.22f);
    } else if (p->kind == PK_STOCK) {
        if (game_can_stock(g)) draw_recycle(fb, x + w / 2, y + h / 2, w * 0.24f, 0.45f);
        else {
            sr_line(fb, x + w * 0.38f, y + h * 0.44f, x + w * 0.62f, y + h * 0.56f, w * 0.04f, IVORY, 0.18f, 0, 0);
            sr_line(fb, x + w * 0.62f, y + h * 0.44f, x + w * 0.38f, y + h * 0.56f, w * 0.04f, IVORY, 0.18f, 0, 0);
        }
    } else if (p->kind == PK_TABLEAU && g->variant <= V_KLONDIKE3) {
        text_draw_center(fb, FONT_SERIF, px, x + w / 2, y + h / 2 - px * 0.62f, "K", IVORY, 0.14f);
    } else if (p->kind == PK_CELL) {
        gfx_stroke_round_rect(fb, x + w * 0.12f, y + w * 0.12f, w * 0.76f, h - w * 0.24f, r * 0.7f, 1.0f, IVORY, 0.12f);
    }
}

typedef struct DrawItem { int id, pile, idx, key; } DrawItem;

static int cmp_items(const void *pa, const void *pb)
{
    const DrawItem *x = pa, *y = pb;
    return x->key - y->key;
}

static bool in_air(const App *a, int id)
{
    const Vis *v = &a->vis[id];
    return v->moving || fabsf(v->x - v->tx) > 0.5f || fabsf(v->y - v->ty) > 0.5f;
}

static void draw_one(App *a, sr_canvas *fb, int id, float ox, float oy, bool air)
{
    const Vis *v = &a->vis[id];
    if (a->win_t > 0 && a->fly[id].live) return;
    if (a->win_t > 0 && a->fly_next > 0) {
        /* cards still waiting to launch stay put; launched ones are drawn as flyers */
        for (int i = 0; i < a->fly_next; i++) if (a->fly_order[i] == id) return;
    }
    float x = v->x + ox, y = v->y + oy;
    if (v->wiggle > 0) x += sinf(v->wiggle * 60) * a->L.cw * 0.05f * (v->wiggle / 0.3f);
    bool up = v->shown_up;
    float sx = 1;
    if (v->flipping) {
        sx = fabsf(cosf(v->flip * 3.14159265f));
        if (v->flip >= 0.5f) up = !up;
        if (sx < 0.02f) return;
    }
    float lift = air ? 1.0f : 0.0f;
    if (sx >= 0.999f) card_draw_shadow_rim(fb, &a->cs, x, y, lift, air ? 0.9f : 0.55f);
    else card_draw_shadow(fb, &a->cs, x, y, lift, air ? 0.9f : 0.55f);
    card_draw(fb, &a->cs, up ? a->g.face[id] : -1, x, y, sx, 1.0f);
}

static Rect run_rect(const App *a, int pile, int idx)
{
    const Pile *p = &a->g.p[pile];
    float x = a->L.px[pile], y = a->L.py[pile];
    if (idx < 0 || p->n == 0) return (Rect){x, y, (float)a->L.cw, (float)a->L.ch};
    if (idx >= p->n) idx = p->n - 1;
    int id0 = p->c[idx], id1 = p->c[p->n - 1];
    const Vis *v0 = &a->vis[id0], *v1 = &a->vis[id1];
    float x0 = fminf(v0->x, v1->x), y0 = fminf(v0->y, v1->y);
    float x1 = fmaxf(v0->x, v1->x) + a->L.cw, y1 = fmaxf(v0->y, v1->y) + a->L.ch;
    if (p->kind == PK_SLOT || p->kind == PK_WASTE || p->kind == PK_FOUND || p->kind == PK_CELL) {
        x0 = v1->x; y0 = v1->y; x1 = x0 + a->L.cw; y1 = y0 + a->L.ch;
    }
    return (Rect){x0, y0, x1 - x0, y1 - y0};
}

static void glow_rect(App *a, sr_canvas *fb, Rect r, uint32_t col, float alpha)
{
    float k = clampf(a->L.cw / 40.0f, 1.5f, 3.5f);
    draw_glow(fb, r.x - k, r.y - k, r.w + 2 * k, r.h + 2 * k, a->cs.radius + k, col, alpha, k);
}

typedef struct CardLists {
    DrawItem rest[MAX_CARDS], air[MAX_CARDS];
    int nr, na;
    float ox, oy;
} CardLists;

static void collect_cards(App *a, CardLists *L)
{
    const Game *g = &a->g;
    L->nr = L->na = 0;
    L->ox = L->oy = 0;
    if (a->shake > 0) {
        L->ox = sinf((float)a->time * 90) * a->shake * a->L.cw * 0.08f;
        L->oy = cosf((float)a->time * 77) * a->shake * a->L.cw * 0.06f;
    }
    for (int pile = 0; pile < g->npiles; pile++) {
        const Pile *p = &g->p[pile];
        uint8_t fan = a->L.fan[pile];
        for (int i = 0; i < p->n; i++) {
            int id = p->c[i];
            bool moving = in_air(a, id) || (a->dragging && pile == a->press_pile && i >= a->press_idx);
            if (moving) {
                L->air[L->na++] = (DrawItem){id, pile, i, (int)a->vis[id].seq};
                continue;
            }
            if (fan == FAN_STACK && i < p->n - 2) continue;
            if (fan == FAN_WASTE && i < p->n - 4) continue;
            if (fan == FAN_SPIDER_STOCK && i % 10 != 9 && i != p->n - 1) continue;
            L->rest[L->nr++] = (DrawItem){id, pile, i, layout_z(g, pile, i)};
        }
    }
    qsort(L->rest, (size_t)L->nr, sizeof L->rest[0], cmp_items);
    qsort(L->air, (size_t)L->na, sizeof L->air[0], cmp_items);
}

static void draw_resting(App *a, sr_canvas *fb, const CardLists *L)
{
    const Game *g = &a->g;
    for (int i = 0; i < L->nr; i++) {
        draw_one(a, fb, L->rest[i].id, L->ox, L->oy, false);
        /* in a pyramid/peaks, a covered card is dimmed */
        const Pile *p = &g->p[L->rest[i].pile];
        if (p->kind == PK_SLOT && !game_slot_free(g, L->rest[i].pile) && a->vis[L->rest[i].id].shown_up)
            gfx_fill_round_rect(fb, a->vis[L->rest[i].id].x + L->ox, a->vis[L->rest[i].id].y + L->oy,
                                (float)a->L.cw, (float)a->L.ch, a->cs.radius, 0x000000, 0.18f);
    }
}

/* A fingerprint of everything draw_resting and the table under it show, so
 * frames where only moving cards, glows or particles change reuse the layer. */
static uint64_t resting_key(const App *a, const CardLists *L)
{
    uint64_t h = 1469598103934665603ull;
#define MIX(v) (h = (h ^ (uint64_t)(uint32_t)(v)) * 1099511628211ull)
    MIX(a->layout_gen);
    MIX(a->L.W);
    MIX(a->L.H);
    MIX(a->set.back);
    MIX(a->set.table);
    MIX(a->g.stock == NONE ? -1 : a->g.p[a->g.stock].n);
    for (int i = 0; i < L->nr; i++) {
        const Vis *v = &a->vis[L->rest[i].id];
        uint32_t fx, fy;
        float x = v->x, y = v->y;
        memcpy(&fx, &x, 4);
        memcpy(&fy, &y, 4);
        MIX(L->rest[i].id);
        MIX(fx);
        MIX(fy);
        MIX(v->shown_up | (v->flipping << 1) | (game_slot_free(&a->g, L->rest[i].pile) << 2));
        MIX(v->flipping ? (uint32_t)(v->flip * 4096) : 0);
        MIX(v->wiggle > 0 ? (uint32_t)(v->wiggle * 4096) : 0);
    }
#undef MIX
    return h ? h : 1;
}

static void draw_cards(App *a, sr_canvas *fb, const CardLists *cl)
{
    const Game *g = &a->g;
    float ox = cl->ox, oy = cl->oy;
    int na = cl->na;
    const DrawItem *air = cl->air;
    /* highlights under the moving layer */
    float pulse = 0.55f + 0.45f * sinf((float)a->time * 6.0f);
    if (a->hint_t > 0 && a->hint.kind != MV_NONE) {
        float fade = clampf(a->hint_t / 0.4f, 0, 1);
        if (a->hint.kind == MV_STOCK) {
            glow_rect(a, fb, (Rect){a->L.px[g->stock], a->L.py[g->stock], (float)a->L.cw, (float)a->L.ch}, HINT,
                      pulse * fade);
        } else {
            glow_rect(a, fb, run_rect(a, a->hint.src, a->hint.idx), HINT, pulse * fade);
            int d = a->hint.dst;
            Rect r = g->p[d].n ? run_rect(a, d, g->p[d].n - 1)
                               : (Rect){a->L.px[d], a->L.py[d], (float)a->L.cw, (float)a->L.ch};
            glow_rect(a, fb, r, HINT, pulse * fade * 0.8f);
        }
    }
    if (a->dragging && a->drop_pile >= 0) {
        int d = a->drop_pile;
        Rect r = g->p[d].n ? run_rect(a, d, g->p[d].n - 1)
                           : (Rect){a->L.px[d], a->L.py[d], (float)a->L.cw, (float)a->L.ch};
        glow_rect(a, fb, r, DROP, 0.85f);
    }
    if (a->keyboard_mode && !a->demo && a->overlay == OV_NONE) {
        int p = a->focus_pile;
        if (p >= 0 && p < g->npiles) {
            Rect r = g->p[p].n && a->focus_idx >= 0 ? run_rect(a, p, a->focus_idx)
                                                    : (Rect){a->L.px[p], a->L.py[p], (float)a->L.cw, (float)a->L.ch};
            glow_rect(a, fb, r, GOLD, 0.6f + 0.3f * pulse);
        }
    }
    for (int i = 0; i < na; i++) draw_one(a, fb, air[i].id, ox, oy, true);
    if (a->held_pile >= 0 && a->held_pile < g->npiles && a->held_idx < g->p[a->held_pile].n)
        glow_rect(a, fb, run_rect(a, a->held_pile, a->held_idx), GOLD, 0.95f);
    /* the win fountain */
    if (a->win_t > 0) {
        for (int id = 0; id < MAX_CARDS; id++) {
            const Flyer *f = &a->fly[id];
            if (!f->live) continue;
            float sx = fabsf(cosf(f->spin));
            card_draw_shadow(fb, &a->cs, f->x, f->y, 1.0f, 0.5f);
            card_draw(fb, &a->cs, f->face, f->x, f->y, sx < 0.08f ? 0.08f : sx, 1.0f);
        }
    }
}

static void draw_particles(App *a, sr_canvas *fb)
{
    for (int i = 0; i < a->nparts; i++) {
        const Particle *p = &a->parts[i];
        float t = p->life / p->max;
        if (p->kind == 1) {
            draw_suit(fb, p->suit, p->x, p->y, p->size * 3.0f * (0.6f + 0.4f * fabsf(cosf(p->spin))), p->color, t);
        } else {
            sr_fill_circle(fb, p->x, p->y, p->size * 2.2f, p->color, t * 0.25f);
            sr_fill_circle(fb, p->x, p->y, p->size, 0xFFFFFF, t * 0.9f);
        }
    }
    int px = (int)clampf(a->L.cw * 0.28f, 12, 40);
    for (int i = 0; i < MAX_POPUPS; i++) {
        const Popup *p = &a->popups[i];
        if (p->t <= 0) continue;
        char text[32];
        if (p->text[0]) snprintf(text, sizeof text, "%s", p->text);
        else snprintf(text, sizeof text, "%+d", p->value);
        float rise = (1 - p->t) * a->L.ch * 0.6f;
        text_draw_center_shadow(fb, FONT_UI, px, p->x, p->y - rise - px, text, p->value >= 0 ? GOLD : 0xFF9A8A,
                                clampf(p->t * 1.6f, 0, 1));
    }
}

static void fmt_time(char *buf, size_t n, uint32_t secs)
{
    if (secs >= 3600) snprintf(buf, n, "%u:%02u:%02u", secs / 3600, secs / 60 % 60, secs % 60);
    else snprintf(buf, n, "%u:%02u", secs / 60, secs % 60);
}

static void draw_hud(App *a, sr_canvas *fb)
{
    float W = (float)a->L.W, hh = (float)a->L.hud_h;
    draw_vertical_gradient(fb, 0, 0, (int)W, (int)hh, 0x05080B, 0x0B1218, 0.62f);
    sr_fill_rect(fb, 0, hh - 1, W, 1, GOLD, 0.25f);
    const Game *g = &a->g;
    int big = (int)(hh * 0.5f), small = (int)(hh * 0.34f);
    float m = (float)a->L.margin;
    text_draw_shadow(fb, FONT_SERIF, big, m, (hh - text_line_height(FONT_SERIF, big)) / 2,
                     variant_name((Variant)g->variant), IVORY, 1.0f);
    float nx = m + text_width(FONT_SERIF, big, variant_name((Variant)g->variant)) + hh * 0.3f;
    char sub[64];
    snprintf(sub, sizeof sub, "%s  #%u", variant_detail((Variant)g->variant), g->seed);
    if (W > 700) text_draw(fb, FONT_UI, small, nx, (hh - text_line_height(FONT_UI, small)) / 2 + small * 0.1f, sub, GOLD, 0.8f);

    if (a->demo) {
        float p = 0.6f + 0.4f * sinf((float)a->time * 3);
        text_draw_center_shadow(fb, FONT_UI, big, W / 2, (hh - text_line_height(FONT_UI, big)) / 2,
                                "Demo  -  press any key", GOLD, p);
        return;
    }
    char t[32], line[96];
    fmt_time(t, sizeof t, (uint32_t)a->elapsed);
    int home = game_cards_home(g), total = (g->variant == V_PYRAMID || g->variant == V_TRIPEAKS) ? 28 : g->ncards;
    if (a->set.show_timer)
        snprintf(line, sizeof line, "Score %d    Moves %u    %s    %d/%d", g->score, g->moves, t, home, total);
    else
        snprintf(line, sizeof line, "Score %d    Moves %u    %d/%d", g->score, g->moves, home, total);
    float left_end = nx + (W > 700 ? text_width(FONT_UI, small, sub) : 0) + hh * 0.4f;
    float right_start = W;
    for (int i = 0; i < a->nbuttons; i++)
        if (a->buttons[i].style == BS_HUD && a->buttons[i].x < right_start) right_start = a->buttons[i].x;
    int px = text_fit(FONT_UI, line, (int)(right_start - left_end - hh * 0.4f), (int)(hh * 0.42f), 9);
    float cx = (left_end + right_start) / 2;
    if (px >= 9) text_draw_center(fb, FONT_UI, px, cx, (hh - text_line_height(FONT_UI, px)) / 2 + px * 0.08f, line,
                                  IVORY, 0.92f);
}

static void draw_toast(App *a, sr_canvas *fb)
{
    if (a->toast_t <= 0 || !a->toast[0]) return;
    int px = (int)clampf(a->L.H / 34.0f, 12, 30);
    float w = text_width(FONT_UI, px, a->toast) + px * 2.0f, h = px * 2.0f;
    float x = (a->L.W - w) / 2, y = a->L.H - h - a->L.margin * 1.5f;
    float alpha = clampf(a->toast_t / 0.4f, 0, 1);
    gfx_fill_round_rect(fb, x, y + 3, w, h, h / 2, 0x000000, 0.3f * alpha);
    gfx_fill_round_rect(fb, x, y, w, h, h / 2, PANEL, 0.9f * alpha);
    gfx_stroke_round_rect(fb, x + 0.5f, y + 0.5f, w - 1, h - 1, h / 2, 1.2f, GOLD, 0.6f * alpha);
    text_draw_center(fb, FONT_UI, px, a->L.W / 2.0f, y + (h - text_line_height(FONT_UI, px)) / 2 + px * 0.08f,
                     a->toast, IVORY, alpha);
}

static void draw_table(App *a, sr_canvas *fb)
{
    draw_background(a, fb, 0);
    for (int p = 0; p < a->g.npiles; p++) draw_spot(a, fb, p);
    /* stock count under klondike/pyramid/peaks stock */
    const Game *g = &a->g;
    if (g->stock != NONE && !(g->variant >= V_SPIDER1 && g->variant <= V_SPIDER4)) {
        char n[16];
        snprintf(n, sizeof n, "%d", g->p[g->stock].n);
        int px = (int)clampf(a->L.cw * 0.17f, 9, 22);
        if (g->p[g->stock].n)
            text_draw_center_shadow(fb, FONT_UI, px, a->L.px[g->stock] + a->L.cw / 2.0f,
                                    a->L.py[g->stock] + a->L.ch + px * 0.25f, n, IVORY, 0.7f);
    } else if (g->stock != NONE && g->p[g->stock].n) {
        char n[24];
        snprintf(n, sizeof n, "%d deals", g->p[g->stock].n / 10);
        int px = (int)clampf(a->L.cw * 0.16f, 9, 22);
        text_draw_shadow(fb, FONT_UI, px, a->L.px[g->stock], a->L.py[g->stock] + a->L.ch + px * 0.25f, n, IVORY, 0.7f);
    }
}

static void draw_game(App *a, sr_canvas *fb)
{
    static CardLists cl;
    collect_cards(a, &cl);
    /* the table and the cards at rest come from the cached layer when they
     * have not changed; shaking and the win fountain always draw directly */
    bool cacheable = a->shake <= 0 && a->win_t <= 0;
    uint64_t key = cacheable ? resting_key(a, &cl) : 0;
    if (cacheable && key == a->layer_key && a->layer.w == fb->w && a->layer.h == fb->h) {
        memcpy(fb->px, a->layer.px, (size_t)fb->w * fb->h * 4);
    } else {
        draw_table(a, fb);
        draw_resting(a, fb, &cl);
        a->layer_key = 0;
        if (cacheable) {
            if (a->layer.w != fb->w || a->layer.h != fb->h) {
                sr_canvas_free(&a->layer);
                sr_canvas_init(&a->layer, fb->w, fb->h);
            }
            if (a->layer.px) {
                memcpy(a->layer.px, fb->px, (size_t)fb->w * fb->h * 4);
                a->layer_key = key;
            }
        }
    }
    draw_cards(a, fb, &cl);
    draw_particles(a, fb);
    draw_hud(a, fb);
}

/* ------------------------------------------------------------ title */

static void ensure_title_cards(App *a)
{
    int cw = (int)clampf(a->L.H * 0.16f, 40, 220);
    cards_build(&a->title_cs, cw, (int)lroundf(cw * 1.4f), a->set.back, a->set.four_color);
    a->title_cs.back = a->set.back;
}

static void draw_logo(App *a, sr_canvas *fb, float cy, float scale)
{
    float W = (float)a->L.W, H = (float)a->L.H;
    int big = (int)clampf(H * 0.13f * scale, 28, 190);
    int small = (int)clampf(H * 0.03f * scale, 10, 40);
    const char *kilix = "K  I  L  I  X";
    text_draw_center_shadow(fb, FONT_UI, small, W / 2, cy - big * 0.55f - small * 1.2f, kilix, GOLD, 1.0f);
    float ty = cy - big * 0.62f;
    /* a warm glow behind the word */
    for (int i = 0; i < 6; i++)
        sr_fill_ellipse(fb, W / 2, cy, big * (1.6f + 0.3f * i), big * (0.45f + 0.08f * i), 0x000000, 0.06f);
    text_draw_center_shadow(fb, FONT_SERIF, big, W / 2, ty, "Solitaire", IVORY, 1.0f);
    float ly = ty + text_line_height(FONT_SERIF, big) * 0.98f;
    float half = text_width(FONT_SERIF, big, "Solitaire") * 0.5f;
    float s = small * 1.1f;
    sr_line(fb, W / 2 - half, ly, W / 2 - s * 3.2f, ly, 1.6f, GOLD, 0.8f, 0, 0);
    sr_line(fb, W / 2 + s * 3.2f, ly, W / 2 + half, ly, 1.6f, GOLD, 0.8f, 0, 0);
    for (int i = 0; i < 4; i++)
        draw_suit(fb, i, W / 2 + (i - 1.5f) * s * 1.6f, ly, s, i == 1 || i == 2 ? 0xE0525A : IVORY, 0.95f);
}

static void draw_title(App *a, sr_canvas *fb)
{
    float W = (float)a->L.W, H = (float)a->L.H;
    if (a->title_bg.px && a->title_bg.w == fb->w && a->title_bg.h == fb->h) sr_blit(fb, &a->title_bg, 0, 0);
    else draw_background(a, fb, 0.1f);
    ensure_title_cards(a);
    float t = (float)a->time;
    /* showcase fans either side of the menu */
    if (W > H * 1.25f) {
        const CardSet *cs = &a->title_cs;
        static const int left[] = {12 + 13, 11 + 0, 10 + 26, 12 + 39};   /* K hearts, Q spades, J diamonds, K clubs */
        static const int right[] = {0, 13, 26, 39};                     /* the four aces */
        float step = cs->w * 0.42f;
        for (int side = 0; side < 2; side++) {
            const int *faces = side ? right : left;
            float base_x = side ? W * 0.82f : W * 0.18f;
            float x0 = base_x - (cs->w + 3 * step) / 2;
            for (int i = 0; i < 4; i++) {
                float bob = sinf(t * 1.3f + i * 0.7f + side * 1.9f) * H * 0.012f;
                float x = x0 + i * step, y = H * 0.56f + fabsf(i - 1.5f) * cs->h * 0.08f + bob;
                card_draw_shadow(fb, cs, x, y, 0.6f, 0.8f);
                card_draw(fb, cs, faces[i], x, y, 1.0f, 1.0f);
            }
        }
    }
    float intro = clampf(a->screen_t / 0.6f, 0, 1);
    draw_logo(a, fb, H * 0.25f, 1.0f);
    draw_buttons(a, fb);
    int px = (int)clampf(H / 60.0f, 9, 16);
    char foot[96];
    snprintf(foot, sizeof foot, "Arrows and Enter, or the mouse     v%s", KILIX_SOLITAIRE_VERSION);
    text_draw_center(fb, FONT_UI, px, W / 2, H - px * 2.0f, foot, IVORY, 0.55f * intro);
}

/* ------------------------------------------------------------ picker */

static void mini_layout(App *a, sr_canvas *fb, Variant v, float x, float y, float w, float h)
{
    bool four = a->set.four_color;
    (void)h;
    float cw, chh;
    switch (v) {
    case V_KLONDIKE1: case V_KLONDIKE3: {
        cw = w / 8.2f; chh = cw * 1.4f;
        for (int i = 0; i < 7; i++) {
            float cx = x + (w - 7 * cw * 1.15f) / 2 + i * cw * 1.15f;
            if (i == 0) card_draw_mini(fb, -1, cx, y, cw, chh, four);
            if (i == 1) card_draw_mini(fb, v == V_KLONDIKE3 ? 20 : 33, cx, y, cw, chh, four);
            if (i >= 3) card_draw_mini(fb, (i - 3) * 13, cx, y, cw, chh, four);
            for (int k = 0; k <= i; k++)
                card_draw_mini(fb, k == i ? (i * 7 + 5) % 52 : -1, cx, y + chh * 1.2f + k * chh * 0.16f, cw, chh, four);
        }
        break;
    }
    case V_SPIDER1: case V_SPIDER2: case V_SPIDER4: {
        cw = w / 11.5f; chh = cw * 1.4f;
        for (int i = 0; i < 10; i++) {
            float cx = x + (w - 10 * cw * 1.1f) / 2 + i * cw * 1.1f;
            int n = i < 4 ? 6 : 5;
            for (int k = 0; k < n; k++) {
                int suit = v == V_SPIDER1 ? 0 : v == V_SPIDER2 ? (i % 2) * 13 : (i % 4) * 13;
                card_draw_mini(fb, k == n - 1 ? suit + (12 - i) : -1, cx, y + chh * 0.2f + k * chh * 0.18f, cw, chh, four);
            }
        }
        break;
    }
    case V_FREECELL: {
        cw = w / 9.4f; chh = cw * 1.4f;
        for (int i = 0; i < 8; i++) {
            float cx = x + (w - 8 * cw * 1.15f) / 2 + i * cw * 1.15f;
            gfx_stroke_round_rect(fb, cx, y, cw, chh, cw * 0.1f, 1.0f, IVORY, 0.35f);
            if (i == 5) card_draw_mini(fb, 13, cx, y, cw, chh, four);
            for (int k = 0; k < (i < 4 ? 5 : 4); k++)
                card_draw_mini(fb, (i * 11 + k * 7) % 52, cx, y + chh * 1.2f + k * chh * 0.2f, cw, chh, four);
        }
        break;
    }
    case V_PYRAMID: {
        cw = w / 8.5f; chh = cw * 1.4f;
        for (int r = 0; r < 7; r++)
            for (int i = 0; i <= r; i++)
                card_draw_mini(fb, (r * 9 + i * 5) % 52, x + w / 2 - cw / 2 + (i - r / 2.0f) * cw * 1.05f,
                               y + r * chh * 0.32f, cw, chh, four);
        break;
    }
    default: {
        cw = w / 11.0f; chh = cw * 1.4f;
        static const float rx[4][10] = {{3, 9, 15}, {2, 4, 8, 10, 14, 16}, {1, 3, 5, 7, 9, 11, 13, 15, 17},
                                        {0, 2, 4, 6, 8, 10, 12, 14, 16, 18}};
        static const int rn[4] = {3, 6, 9, 10};
        for (int r = 0; r < 4; r++)
            for (int i = 0; i < rn[r]; i++)
                card_draw_mini(fb, r == 3 ? (i * 5 + 3) % 52 : -1, x + (w - 10 * cw * 1.04f) / 2 + rx[r][i] * cw * 0.52f,
                               y + chh * 0.25f + r * chh * 0.45f, cw, chh, four);
        break;
    }
    }
}

static void draw_screen_title(App *a, sr_canvas *fb, const char *title, float y)
{
    int px = (int)clampf(a->L.H * 0.065f, 20, 72);
    text_draw_center_shadow(fb, FONT_SERIF, px, a->L.W / 2.0f, y, title, IVORY, 1.0f);
    float ly = y + text_line_height(FONT_SERIF, px) * 0.98f;
    float half = text_width(FONT_SERIF, px, title) * 0.6f;
    sr_line(fb, a->L.W / 2.0f - half, ly, a->L.W / 2.0f + half, ly, 1.4f, GOLD, 0.7f, 0, 0);
}

static void draw_picker(App *a, sr_canvas *fb)
{
    draw_background(a, fb, 0.35f);
    draw_screen_title(a, fb, "Choose a game", a->L.H * 0.035f);
    float t = (float)a->time;
    for (int i = 0; i < a->nbuttons; i++) {
        const Button *b = &a->buttons[i];
        if (b->style != BS_TILE) continue;
        int v = b->arg;
        bool sel = v == a->pick_index || i == a->hover;
        float lift = sel ? a->L.H * 0.006f * (1 + sinf(t * 3)) : 0;
        float y = b->y - lift;
        if (sel) draw_glow(fb, b->x, y, b->w, b->h, b->h * 0.06f, GOLD, 0.5f, 2.5f);
        draw_panel(fb, b->x, y, b->w, b->h, b->h * 0.06f, sel ? 0x182630 : PANEL, 0.86f, GOLD, sel ? 0.9f : 0.35f);
        {
            /* the preview is drawn once into a sprite and reused */
            int mw = (int)(b->w * 0.88f) + 8, mh = (int)(b->h * 0.55f) + 8;
            uint32_t key = (uint32_t)mw * 40503u ^ (uint32_t)mh * 9176u ^ (a->set.four_color ? 1u : 2u);
            sr_canvas *m = &a->mini[v];
            if (a->mini_key[v] != key || !m->px) {
                sr_canvas_free(m);
                if (sr_canvas_init(m, mw, mh)) {
                    memset(m->px, 0, (size_t)mw * mh * 4);
                    mini_layout(a, m, (Variant)v, 4, 4, b->w * 0.88f, b->h * 0.5f);
                    a->mini_key[v] = key;
                }
            }
            if (m->px) gfx_blit_alpha(fb, m, (int)lroundf(b->x + b->w * 0.06f) - 4, (int)lroundf(y + b->h * 0.07f) - 4, 1.0f);
        }
        int np = text_fit(FONT_SERIF, variant_name((Variant)v), (int)(b->w * 0.9f), (int)(b->h * 0.12f), 9);
        float ty = y + b->h * 0.62f;
        text_draw_center_shadow(fb, FONT_SERIF, np, b->x + b->w / 2, ty, variant_name((Variant)v), IVORY, 1.0f);
        ty += text_line_height(FONT_SERIF, np) * 0.95f;
        int dp = (int)(np * 0.62f);
        text_draw_center(fb, FONT_UI, dp, b->x + b->w / 2, ty, variant_detail((Variant)v), GOLD, 0.9f);
        ty += text_line_height(FONT_UI, dp) * 1.05f;
        const VStats *s = &a->stats[v];
        char line[64];
        if (s->played) snprintf(line, sizeof line, "Won %u of %u", s->won, s->played);
        else snprintf(line, sizeof line, "Not played yet");
        text_draw_center(fb, FONT_UI, (int)(dp * 0.9f), b->x + b->w / 2, ty, line, IVORY, 0.6f);
    }
    int px = (int)clampf(a->L.H / 34.0f, 11, 26);
    float by = a->L.H * 0.79f;
    text_wrap(NULL, FONT_UI, px, 0, 0, a->L.W, "", IVORY, 1, false);
    const char *blurb = variant_blurb((Variant)a->pick_index);
    text_draw_center_shadow(fb, FONT_UI, text_fit(FONT_UI, blurb, (int)(a->L.W * 0.9f), px, 9), a->L.W / 2.0f, by, blurb,
                            IVORY, 0.95f);
    int hp = (int)(px * 0.75f);
    text_draw_center(fb, FONT_UI, hp, a->L.W / 2.0f, by + px * 1.6f, "Arrows to choose, Enter to deal, Esc to go back",
                     GOLD, 0.7f);
    draw_buttons(a, fb);
}

/* ------------------------------------------------------------ settings */

static void draw_settings(App *a, sr_canvas *fb)
{
    draw_background(a, fb, 0.3f);
    float x, y, w, h;
    panel_rect(a, 0.8f, 0.82f, &x, &y, &w, &h);
    draw_panel(fb, x, y, w, h, 16, PANEL, 0.88f, GOLD, 0.5f);
    draw_screen_title(a, fb, "Settings", y + h * 0.03f);
    static const char *const LABELS[7] = {"Volume", "Card back", "Table", "Animation", "Auto-play to foundations",
                                          "Four-colour suits", "Show timer"};
    static const char *const ANIM[ANIM_COUNT] = {"Relaxed", "Normal", "Brisk", "Instant"};
    for (int i = 0; i < a->nbuttons; i++) {
        const Button *b = &a->buttons[i];
        if (b->style != BS_ROW) continue;
        int r = b->arg;
        bool sel = r == a->settings_index;
        if (sel) {
            gfx_fill_round_rect(fb, b->x - 6, b->y, b->w + 12, b->h, b->h * 0.3f, GOLD, 0.16f);
            gfx_stroke_round_rect(fb, b->x - 6, b->y, b->w + 12, b->h, b->h * 0.3f, 1.2f, GOLD, 0.6f);
        }
        int px = text_fit(FONT_UI, LABELS[r], (int)(b->w * 0.5f), (int)(b->h * 0.42f), 8);
        text_draw(fb, FONT_UI, px, b->x + b->h * 0.2f, b->y + (b->h - text_line_height(FONT_UI, px)) / 2, LABELS[r],
                  IVORY, sel ? 1.0f : 0.8f);
        char val[48];
        const Settings *s = &a->set;
        switch (r) {
        case 0: snprintf(val, sizeof val, "%d", s->volume); break;
        case 1: snprintf(val, sizeof val, "%s", BACK_LABELS[s->back]); break;
        case 2: snprintf(val, sizeof val, "%s", app_table_name(s->table)); break;
        case 3: snprintf(val, sizeof val, "%s", ANIM[s->anim % ANIM_COUNT]); break;
        case 4: snprintf(val, sizeof val, "%s", s->auto_play ? "On" : "Off"); break;
        case 5: snprintf(val, sizeof val, "%s", s->four_color ? "On" : "Off"); break;
        default: snprintf(val, sizeof val, "%s", s->show_timer ? "On" : "Off"); break;
        }
        float vx0 = b->x + b->w * 0.52f + b->h * 0.8f, vx1 = b->x + b->w - b->h * 0.9f;
        if (r == 0) {
            float bw = (vx1 - vx0 - 10) / 10;
            for (int k = 0; k < 10; k++)
                gfx_fill_round_rect(fb, vx0 + 5 + k * bw + 1, b->y + b->h * (0.62f - 0.035f * k), bw - 3,
                                   b->h * (0.12f + 0.035f * k) + 2, 2, k < s->volume ? GOLD : IVORY, k < s->volume ? 0.95f : 0.18f);
        } else {
            int vp = text_fit(FONT_UI, val, (int)(vx1 - vx0 - 8), (int)(b->h * 0.42f), 8);
            text_draw_center(fb, FONT_UI, vp, (vx0 + vx1) / 2, b->y + (b->h - text_line_height(FONT_UI, vp)) / 2, val,
                             sel ? GOLD : IVORY, 1.0f);
        }
    }
    /* live preview: a little table with the chosen back and suits */
    float pw = w * 0.34f, ph = h * 0.62f, px0 = x + w * 0.62f, py0 = y + h * 0.17f;
    if (a->bg.px) {
        sr_canvas t;
        if (sr_canvas_init(&t, (int)pw, (int)ph)) {
            int sw = (int)(a->bg.w * 0.5f), sh = (int)(sw * ph / pw);
            if (sh > a->bg.h) { sh = a->bg.h; sw = (int)(sh * pw / ph); }
            img_resample_rect(&t, &a->bg, (a->bg.w - sw) / 2, (a->bg.h - sh) / 2, sw, sh);
            sr_blit(fb, &t, (int)px0, (int)py0);
            sr_canvas_free(&t);
        }
    }
    gfx_stroke_round_rect(fb, px0, py0, pw, ph, 10, 1.5f, GOLD, 0.6f);
    ensure_title_cards(a);
    const CardSet *cs = &a->title_cs;
    float scale = fminf(pw * 0.36f / cs->w, ph * 0.62f / cs->h);
    if (scale > 0) {
        float cw = cs->w * scale, chh = cs->h * scale;
        float cx = px0 + pw / 2, cy = py0 + ph / 2;
        int faces[3] = {-1, 13 + 9, 26 + 11};
        for (int i = 0; i < 3; i++) {
            const sr_canvas *img = faces[i] < 0 ? &cs->backs[a->set.back] : &cs->face[faces[i]];
            float fx = cx - cw * 1.25f + i * cw * 0.62f, fy = cy - chh / 2 + (i - 1) * chh * 0.06f;
            gfx_fill_round_rect(fb, fx + 3, fy + 5, cw, chh, cs->radius * scale, 0x000000, 0.35f);
            sr_blit_scaled(fb, img, (int)fx, (int)fy, (int)cw, (int)chh, 1.0f);
        }
    }
    draw_buttons(a, fb);
    int hp = (int)clampf(a->L.H / 46.0f, 9, 18);
    text_draw(fb, FONT_UI, hp, px0, py0 + ph + hp, "Up/Down choose, Left/Right change", GOLD, 0.7f);
}

/* ------------------------------------------------------------ stats */

static void draw_stats(App *a, sr_canvas *fb)
{
    draw_background(a, fb, 0.3f);
    float x, y, w, h;
    panel_rect(a, 0.9f, 0.82f, &x, &y, &w, &h);
    draw_panel(fb, x, y, w, h, 16, PANEL, 0.88f, GOLD, 0.5f);
    draw_screen_title(a, fb, "Statistics", y + h * 0.03f);
    static const char *const COLS[] = {"Played", "Won", "Win %", "Streak", "Best streak", "Best time", "Fewest moves",
                                       "Best score"};
    float tx = x + w * 0.04f, tw = w * 0.92f;
    float c0 = tw * 0.26f, cwid = (tw - c0) / 8;
    float ty = y + h * 0.19f, rh = (h * 0.62f) / (V_COUNT + 1);
    int hp = text_fit(FONT_UI, "Fewest moves", (int)(cwid * 0.95f), (int)(rh * 0.42f), 8);
    for (int c = 0; c < 8; c++)
        text_draw_center(fb, FONT_UI, hp, tx + c0 + c * cwid + cwid / 2, ty + (rh - text_line_height(FONT_UI, hp)) / 2,
                         COLS[c], GOLD, 0.9f);
    sr_fill_rect(fb, tx, ty + rh - 2, tw, 1, GOLD, 0.4f);
    int bp = text_fit(FONT_UI, "Klondike  Draw three", (int)(c0 * 0.95f), (int)(rh * 0.44f), 8);
    for (int v = 0; v < V_COUNT; v++) {
        float ry = ty + (v + 1) * rh;
        if (v % 2 == 0) sr_fill_rect(fb, tx, ry, tw, rh, 0xFFFFFF, 0.035f);
        const VStats *s = &a->stats[v];
        char name[64];
        snprintf(name, sizeof name, "%s  %s", variant_name((Variant)v), variant_detail((Variant)v));
        float yy = ry + (rh - text_line_height(FONT_UI, bp)) / 2;
        text_draw(fb, FONT_UI, bp, tx + 8, yy, name, IVORY, 0.95f);
        char cell[8][24];
        snprintf(cell[0], 24, "%u", s->played);
        snprintf(cell[1], 24, "%u", s->won);
        if (s->played) snprintf(cell[2], 24, "%u%%", (unsigned)(100.0 * s->won / s->played + 0.5));
        else snprintf(cell[2], 24, "-");
        snprintf(cell[3], 24, "%u", s->streak);
        snprintf(cell[4], 24, "%u", s->best_streak);
        if (s->best_time) fmt_time(cell[5], 24, s->best_time); else snprintf(cell[5], 24, "-");
        if (s->best_moves) snprintf(cell[6], 24, "%u", s->best_moves); else snprintf(cell[6], 24, "-");
        if (s->won) snprintf(cell[7], 24, "%d", s->best_score); else snprintf(cell[7], 24, "-");
        for (int c = 0; c < 8; c++)
            text_draw_center(fb, FONT_UI, bp, tx + c0 + c * cwid + cwid / 2, yy, cell[c], IVORY, s->played ? 0.95f : 0.45f);
    }
    draw_buttons(a, fb);
}

/* ------------------------------------------------------------ help */

static const char *const RULES[V_COUNT] = {
    "Goal: move all 52 cards to the four foundations, each built up in one suit from Ace to King.\n\n"
    "Columns build down in alternating colours, red on black. Any face-up run moves as one, and only a King "
    "(or a run headed by one) may fill an empty column. A face-down card turns up when it is uncovered.\n\n"
    "Click the stock to turn one card onto the waste; when it runs out, click again to turn the waste over. "
    "Passes are unlimited.\n\n"
    "Score: +10 to a foundation, +5 from the waste to a column, +5 for turning a card, -15 for taking a card "
    "back down, -100 for each new pass through the stock.",
    "Goal: move all 52 cards to the four foundations, each built up in one suit from Ace to King.\n\n"
    "Columns build down in alternating colours. Any face-up run moves as one; only a King fills an empty column.\n\n"
    "The stock turns three cards at a time and only the top one of them can be played, so the order of the deck "
    "shifts on every pass. Passes are unlimited; from the fourth on, each costs 20 points.\n\n"
    "Score: +10 to a foundation, +5 from the waste to a column, +5 for turning a card.",
    "Goal: gather eight runs from King down to Ace. A finished run leaves the table by itself.\n\n"
    "Any card may go on a card one rank higher, and any card or run may fill an empty column. With one suit, "
    "every run you build can move together.\n\n"
    "The stock deals one card onto every column; every column must hold a card first. There are five deals.\n\n"
    "Score starts at 500: -1 for each move, +100 for each finished run.",
    "Goal: gather eight runs from King down to Ace, each in one suit.\n\n"
    "Any card may go on a card one rank higher, but only a run of matching suit moves as one, and only a "
    "matching run can leave the table. Building in suit when you can is the whole art.\n\n"
    "The stock deals one card onto every column, once every column holds a card. There are five deals.\n\n"
    "Score starts at 500: -1 for each move, +100 for each finished run.",
    "Goal: gather eight runs from King down to Ace, each in one suit, with all four suits in play.\n\n"
    "Any card may go on a card one rank higher, but only a run of matching suit moves as one. Expect to need "
    "your empty columns and plenty of undo.\n\n"
    "The stock deals one card onto every column, once every column holds a card. There are five deals.\n\n"
    "Score starts at 500: -1 for each move, +100 for each finished run.",
    "Goal: move every card to the foundations, built up in one suit from Ace to King.\n\n"
    "All 52 cards are dealt face up into eight columns. Columns build down in alternating colours, and each of "
    "the four free cells holds any one card.\n\n"
    "Cards move one at a time, but the game carries a whole run for you when there is room: one more than the "
    "free cells, doubled for each empty column.\n\n"
    "Nearly every deal can be won. Plan before you fill the cells.",
    "Goal: clear all 28 cards of the pyramid.\n\n"
    "Remove two uncovered cards whose values add up to 13: an Ace counts 1, a Jack 11, a Queen 12. A King "
    "counts 13 on its own: click it to discard it. A card is uncovered when no card lies over it from the row "
    "below.\n\n"
    "Turn the stock one card at a time; the waste card can pair with a pyramid card. You may go through the "
    "stock three times in all.\n\n"
    "Click a card, then its partner, or drag one onto the other.",
    "Goal: clear the three peaks.\n\n"
    "Play any uncovered card that is one rank above or below the waste card, in any suit; Kings and Aces wrap "
    "round. The card you play becomes the new waste card, so one turn can run a long chain.\n\n"
    "When nothing fits, turn a new card from the stock. There is only one pass.\n\n"
    "Score: each card in a chain scores 10 more than the one before; a peak top scores a bonus."};

static const char *const CONTROLS =
    "Mouse\n"
    "Drag cards to move them, or click a card to send it to the best place: home to a foundation if it can "
    "go, otherwise onto a column. Right-click does the same. Click the stock to deal.\n\n"
    "Keyboard\n"
    "Arrows move the cursor. Space or Enter picks up, and again puts down; on the stock it deals. "
    "1-9 and 0 jump to a column.\n"
    "U or Backspace: undo.   H: hint (again for the next).   D: deal from the stock.\n"
    "A: play every card that can go home.   F: send the card under the cursor.\n"
    "N: new deal.   R: restart this deal.   M: sound on or off.   Esc: menu.   ?: this help.\n\n"
    "Your games are saved as you play; Continue on the title screen picks up where you left off.";

static void draw_help(App *a, sr_canvas *fb)
{
    draw_background(a, fb, 0.3f);
    float x, y, w, h;
    panel_rect(a, 0.78f, 0.86f, &x, &y, &w, &h);
    draw_panel(fb, x, y, w, h, 16, PANEL, 0.9f, GOLD, 0.5f);
    int page = a->help_page % (V_COUNT + 1);
    char title[64];
    if (page == V_COUNT) snprintf(title, sizeof title, "Controls");
    else snprintf(title, sizeof title, "%s: %s", variant_name((Variant)page), variant_detail((Variant)page));
    draw_screen_title(a, fb, title, y + h * 0.03f);
    const char *body = page == V_COUNT ? CONTROLS : RULES[page];
    float bx = x + w * 0.07f, bw = w * 0.86f, by = y + h * 0.17f, bh = h * 0.66f;
    int px = (int)clampf(a->L.H / 36.0f, 10, 26);
    while (px > 9 && text_wrap(NULL, FONT_UI, px, bx, by, (int)bw, body, IVORY, 1, false) > bh) px--;
    text_wrap(fb, FONT_UI, px, bx, by, (int)bw, body, IVORY, 0.95f, true);
    /* page dots */
    float dy = y + h * 0.86f;
    for (int i = 0; i <= V_COUNT; i++) {
        float dx = a->L.W / 2.0f + (i - V_COUNT / 2.0f) * 16;
        sr_fill_circle(fb, dx, dy, i == page ? 4.5f : 3.0f, i == page ? GOLD : IVORY, i == page ? 1.0f : 0.35f);
    }
    draw_buttons(a, fb);
}

/* ------------------------------------------------------------ overlays */

static void draw_overlay(App *a, sr_canvas *fb)
{
    float fade = clampf(a->overlay_t / 0.25f, 0, 1);
    float x, y, w, h;
    if (a->overlay == OV_PAUSE) {
        sr_fill_rect(fb, 0, 0, (float)fb->w, (float)fb->h, 0x000000, 0.45f * fade);
        panel_rect(a, 0.34f, 0.78f, &x, &y, &w, &h);
        draw_panel(fb, x, y, w, h, 16, PANEL, 0.975f, GOLD, 0.55f);
        int px = (int)clampf(h * 0.075f, 18, 56);
        text_draw_center_shadow(fb, FONT_SERIF, px, a->L.W / 2.0f, y + h * 0.035f, "Paused", IVORY, 1.0f);
        char sub[64];
        snprintf(sub, sizeof sub, "%s %s  #%u", variant_name((Variant)a->g.variant), variant_detail((Variant)a->g.variant),
                 a->g.seed);
        int sp = (int)(px * 0.38f);
        text_draw_center(fb, FONT_UI, sp, a->L.W / 2.0f, y + h * 0.035f + px * 1.25f, sub, GOLD, 0.85f);
    } else if (a->overlay == OV_WIN) {
        sr_fill_rect(fb, 0, 0, (float)fb->w, (float)fb->h, 0x000000, 0.3f * fade);
        panel_rect(a, 0.42f, 0.66f, &x, &y, &w, &h);
        float rise = (1 - fade) * 30;
        y += rise;
        draw_glow(fb, x, y, w, h, 16, GOLD, 0.45f * fade, 3);
        draw_panel(fb, x, y, w, h, 16, PANEL, 0.975f * fade, GOLD, 0.7f * fade);
        int px = (int)clampf(h * 0.13f, 22, 90);
        text_draw_center_shadow(fb, FONT_SERIF, px, a->L.W / 2.0f, y + h * 0.04f, "Solved!", GOLD, fade);
        const VStats *s = &a->stats[a->g.variant];
        char t[32], l1[96], l2[96], l3[96];
        fmt_time(t, sizeof t, (uint32_t)a->elapsed);
        snprintf(l1, sizeof l1, "Time %s%s     Moves %u%s", t, a->new_best_time ? " (best!)" : "", a->g.moves,
                 a->new_best_moves ? " (best!)" : "");
        snprintf(l2, sizeof l2, "Score %d%s", a->g.score, a->new_best_score ? "  - a new best" : "");
        snprintf(l3, sizeof l3, "Won %u of %u     Streak %u", s->won, s->played, s->streak);
        int lp = text_fit(FONT_UI, l1, (int)(w * 0.9f), (int)clampf(h * 0.055f, 11, 30), 8);
        float ly = y + h * 0.04f + px * 1.3f;
        text_draw_center(fb, FONT_UI, lp, a->L.W / 2.0f, ly, l1, IVORY, fade);
        text_draw_center(fb, FONT_UI, lp, a->L.W / 2.0f, ly + lp * 1.5f, l2, IVORY, fade);
        text_draw_center(fb, FONT_UI, lp, a->L.W / 2.0f, ly + lp * 3.0f, l3, GOLD, 0.9f * fade);
    } else if (a->overlay == OV_CONFIRM) {
        sr_fill_rect(fb, 0, 0, (float)fb->w, (float)fb->h, 0x000000, 0.5f * fade);
        panel_rect(a, 0.36f, 0.3f, &x, &y, &w, &h);
        draw_panel(fb, x, y, w, h, 14, PANEL, 0.975f, GOLD, 0.6f);
        int px = text_fit(FONT_UI, "Clear every statistic?", (int)(w * 0.86f), (int)clampf(h * 0.14f, 12, 34), 8);
        text_draw_center(fb, FONT_UI, px, a->L.W / 2.0f, y + h * 0.18f, "Clear every statistic?", IVORY, 1.0f);
    }
    draw_buttons(a, fb);
}

void draw_app(App *a, sr_canvas *fb)
{
    switch (a->screen) {
    case SCR_TITLE: draw_title(a, fb); break;
    case SCR_PICK: draw_picker(a, fb); break;
    case SCR_SETTINGS: draw_settings(a, fb); break;
    case SCR_STATS: draw_stats(a, fb); break;
    case SCR_HELP: draw_help(a, fb); break;
    default:
        draw_game(a, fb);
        if (a->overlay == OV_NONE) draw_buttons(a, fb);
        break;
    }
    if (a->overlay != OV_NONE) draw_overlay(a, fb);
    draw_toast(a, fb);
}

/* cards.c - draws every card face and back for the current card size. */
#include "cards.h"
#include "gfx.h"

#include <math.h>
#include <stdio.h>
#include <string.h>

const char *const BACK_NAMES[BACK_COUNT] = {"lattice", "rose", "clockwork", "moth", "tide"};
const char *const BACK_LABELS[BACK_COUNT] = {"Midnight Lattice", "Rose Damask", "Clockwork",
                                             "Night Moths", "Tide"};

static sr_canvas court_art[12];     /* index (rank - 11) * 4 + suit */
static sr_canvas back_art[BACK_COUNT];
static bool art_loaded;

static const char RANK_CH[] = "jqk";
static const char SUIT_CH[] = "shdc";

static const uint32_t STOCK_IVORY = 0xF6F1E4;
static const uint32_t EDGE = 0xA89C82;

int cards_art_expected(void) { return 12 + BACK_COUNT; }

int cards_load_art(void)
{
    int found = 0;
    if (art_loaded) cards_free_art();
    for (int r = 0; r < 3; r++)
        for (int s = 0; s < 4; s++) {
            char rel[64];
            snprintf(rel, sizeof rel, "courts/%c%c.png", RANK_CH[r], SUIT_CH[s]);
            found += img_load_png(&court_art[r * 4 + s], asset_path(rel));
        }
    for (int b = 0; b < BACK_COUNT; b++) {
        char rel[64];
        snprintf(rel, sizeof rel, "backs/%s.png", BACK_NAMES[b]);
        found += img_load_png(&back_art[b], asset_path(rel));
    }
    art_loaded = true;
    return found;
}

void cards_free_art(void)
{
    for (int i = 0; i < 12; i++) sr_canvas_free(&court_art[i]);
    for (int i = 0; i < BACK_COUNT; i++) sr_canvas_free(&back_art[i]);
    art_loaded = false;
}

uint32_t suit_color(int suit, bool four_color)
{
    switch (suit & 3) {
    case 0: return 0x1B2035;
    case 1: return 0xC0232E;
    case 2: return four_color ? 0x1F5FB0 : 0xC0232E;
    default: return four_color ? 0x23753A : 0x1B2035;
    }
}

/* Multiply every pixel of c by the coverage of a rounded rect (corner mask). */
static void mask_round(sr_canvas *c, float inset, float r)
{
    sr_canvas m;
    if (!sr_canvas_init(&m, c->w, c->h)) return;
    sr_fill_round_rect(&m, inset, inset, c->w - 2 * inset, c->h - 2 * inset, r, 0xFFFFFF, 1.0f);
    for (int i = 0; i < c->w * c->h; i++) {
        uint32_t k = m.px[i] >> 24, p = c->px[i];
        if (k == 255) continue;
        uint32_t a = (p >> 24) * k / 255, rr = ((p >> 16) & 255) * k / 255,
                 g = ((p >> 8) & 255) * k / 255, b = (p & 255) * k / 255;
        c->px[i] = (a << 24) | (rr << 16) | (g << 8) | b;
    }
    sr_canvas_free(&m);
}

static void card_base(sr_canvas *c, float r)
{
    float w = (float)c->w, h = (float)c->h;
    sr_fill_round_rect(c, 0, 0, w, h, r, EDGE, 1.0f);
    sr_fill_round_rect(c, 1, 1, w - 2, h - 2, r - 1, STOCK_IVORY, 1.0f);
    /* soft warm falloff toward the bottom, like lamplight on card stock */
    for (int i = 0; i < 6; i++)
        sr_fill_round_rect(c, 1, h * (0.55f + 0.075f * i), w - 2, h * (0.45f - 0.075f * i) - 1,
                           r - 1, 0xE6DCC4, 0.05f);
    sr_fill_round_rect(c, 2, 2, w - 4, h * 0.12f, r - 2, 0xFFFFFF, 0.25f);
}

/* pip positions: col 0..1, row 0..1 */
typedef struct Pip { float c, r; } Pip;
static const Pip P2[] = {{.5f, 0}, {.5f, 1}};
static const Pip P3[] = {{.5f, 0}, {.5f, .5f}, {.5f, 1}};
static const Pip P4[] = {{0, 0}, {1, 0}, {0, 1}, {1, 1}};
static const Pip P5[] = {{0, 0}, {1, 0}, {.5f, .5f}, {0, 1}, {1, 1}};
static const Pip P6[] = {{0, 0}, {1, 0}, {0, .5f}, {1, .5f}, {0, 1}, {1, 1}};
static const Pip P7[] = {{0, 0}, {1, 0}, {.5f, .25f}, {0, .5f}, {1, .5f}, {0, 1}, {1, 1}};
static const Pip P8[] = {{0, 0}, {1, 0}, {.5f, .25f}, {0, .5f}, {1, .5f}, {.5f, .75f}, {0, 1}, {1, 1}};
static const Pip P9[] = {{0, 0}, {1, 0}, {0, 1 / 3.f}, {1, 1 / 3.f}, {.5f, .5f},
                         {0, 2 / 3.f}, {1, 2 / 3.f}, {0, 1}, {1, 1}};
static const Pip P10[] = {{0, 0}, {1, 0}, {.5f, 1 / 6.f}, {0, 1 / 3.f}, {1, 1 / 3.f},
                          {0, 2 / 3.f}, {1, 2 / 3.f}, {.5f, 5 / 6.f}, {0, 1}, {1, 1}};
static const Pip *const PIPS[11] = {NULL, NULL, P2, P3, P4, P5, P6, P7, P8, P9, P10};
static const int PIP_N[11] = {0, 0, 2, 3, 4, 5, 6, 7, 8, 9, 10};

static void draw_index(sr_canvas *c, int rank, int suit, uint32_t col)
{
    static const char *const R[] = {"", "A", "2", "3", "4", "5", "6", "7", "8", "9", "10", "J", "Q", "K"};
    float w = (float)c->w;
    int px = (int)(w * 0.28f + 0.5f);
    if (px < 6) px = 6;
    float x = w * 0.075f, y = w * 0.03f;
    if (rank == 10) {
        /* two narrow digits, tucked together */
        int px10 = (int)(px * 0.92f);
        int w1 = text_width(FONT_SERIF, px10, "1");
        text_draw(c, FONT_SERIF, px10, x - w * 0.015f, y + (px - px10) * 0.6f, "1", col, 1.0f);
        text_draw(c, FONT_SERIF, px10, x - w * 0.015f + w1 * 0.80f, y + (px - px10) * 0.6f, "0", col, 1.0f);
    } else {
        text_draw(c, FONT_SERIF, px, x, y, R[rank], col, 1.0f);
    }
    float ss = w * 0.235f;
    float cap = text_ascent(FONT_SERIF, px) * 0.72f;
    draw_suit(c, suit, w - w * 0.075f - ss * 0.5f, y + px * 0.12f + cap * 0.62f, ss, col, 1.0f);
}

static void draw_court(sr_canvas *c, int rank, int suit, uint32_t col)
{
    float w = (float)c->w, h = (float)c->h;
    float bx0 = w * 0.09f, bx1 = w * 0.91f, by0 = h * 0.265f, by1 = h * 0.955f;
    const sr_canvas *art = &court_art[(rank - 11) * 4 + suit];
    if (art->px) {
        float bh = by1 - by0, bw = bh * art->w / art->h;
        if (bw > bx1 - bx0) { bw = bx1 - bx0; bh = bw * art->h / art->w; }
        int iw = (int)(bw + 0.5f), ih = (int)(bh + 0.5f);
        sr_canvas t;
        if (iw > 2 && ih > 2 && sr_canvas_init(&t, iw, ih)) {
            img_resample(&t, art);
            int ax = (int)((w - iw) / 2), ay = (int)(by0 + (by1 - by0 - ih) / 2);
            sr_blit_alpha(c, &t, ax, ay, 1.0f);
            float lw = w / 110.0f < 1 ? 1 : w / 110.0f;
            sr_stroke_round_rect(c, ax + 0.5f, ay + 0.5f, iw - 1.0f, ih - 1.0f, w * 0.03f, lw, col, 0.55f);
            sr_stroke_round_rect(c, ax - lw * 2.5f, ay - lw * 2.5f, iw + lw * 5, ih + lw * 5, w * 0.045f,
                                 lw * 0.7f, 0xB08A3E, 0.7f);
            sr_canvas_free(&t);
            return;
        }
    }
    /* drawn fallback: a framed monogram */
    static const char *const L[] = {"J", "Q", "K"};
    sr_fill_round_rect(c, bx0, by0, bx1 - bx0, by1 - by0, w * 0.04f, col, 0.08f);
    sr_stroke_round_rect(c, bx0, by0, bx1 - bx0, by1 - by0, w * 0.04f, 1.5f, col, 0.6f);
    int px = (int)(w * 0.55f);
    text_draw_center(c, FONT_SERIF, px, w / 2, by0 + (by1 - by0) * 0.18f, L[rank - 11], col, 0.9f);
    draw_suit(c, suit, w / 2, by1 - (by1 - by0) * 0.2f, w * 0.22f, col, 0.9f);
}

static void build_face(sr_canvas *c, int face, float r, bool four)
{
    int rank = face % 13 + 1, suit = face / 13;
    uint32_t col = suit_color(suit, four);
    float w = (float)c->w, h = (float)c->h;
    card_base(c, r);
    draw_index(c, rank, suit, col);
    if (rank >= 11) {
        draw_court(c, rank, suit, col);
        return;
    }
    if (rank == 1) {
        float s = w * (suit == 0 ? 0.52f : 0.44f);
        float cx = w / 2, cy = h * 0.62f;
        sr_ring(c, cx, cy, s * 0.86f, w / 80.0f + 0.6f, 0xB08A3E, 0.75f);
        sr_ring(c, cx, cy, s * 0.80f, w / 160.0f + 0.4f, col, 0.35f);
        draw_suit(c, suit, cx, cy, s, col, 1.0f);
        return;
    }
    float x0 = w * 0.27f, x1 = w * 0.73f, y0 = h * 0.355f, y1 = h * 0.90f;
    float ps = w * (rank >= 9 ? 0.165f : 0.19f);
    for (int i = 0; i < PIP_N[rank]; i++) {
        const Pip *p = &PIPS[rank][i];
        float cx = x0 + (x1 - x0) * p->c, cy = y0 + (y1 - y0) * p->r;
        draw_suit(c, suit, cx, cy, ps, col, 1.0f);
    }
}

static void build_back(sr_canvas *c, int back, float r)
{
    float w = (float)c->w, h = (float)c->h;
    card_base(c, r);
    float in = w * 0.05f;
    int iw = (int)(w - 2 * in + 0.5f), ih = (int)(h - 2 * in + 0.5f);
    sr_canvas t;
    if (iw < 2 || ih < 2 || !sr_canvas_init(&t, iw, ih)) return;
    if (back_art[back].px) {
        sr_canvas s;
        if (img_cover(&s, &back_art[back], iw, ih)) {
            sr_blit(&t, &s, 0, 0);
            sr_canvas_free(&s);
        }
    } else {
        static const uint32_t BASE[BACK_COUNT] = {0x18244A, 0x7A1424, 0x1E3B2C, 0x241B4A, 0x0F4F5A};
        sr_clear(&t, BASE[back]);
        float step = w * 0.12f;
        for (float d = -h; d < w + h; d += step) {
            sr_line(&t, d, 0, d + h, h, 1.2f, 0xD9C38A, 0.35f, 0, 0);
            sr_line(&t, d + h, 0, d, h, 1.2f, 0xD9C38A, 0.35f, 0, 0);
        }
        sr_stroke_round_rect(&t, w * 0.05f, w * 0.05f, iw - w * 0.1f, ih - w * 0.1f, r * 0.6f, 1.5f,
                             0xD9C38A, 0.8f);
    }
    mask_round(&t, 0, r * 0.65f);
    sr_blit_alpha(c, &t, (int)(in + 0.5f), (int)(in + 0.5f), 1.0f);
    sr_stroke_round_rect(c, in, in, (float)iw, (float)ih, r * 0.65f, 1.0f, 0x000000, 0.25f);
    sr_canvas_free(&t);
}

void cards_free(CardSet *cs)
{
    for (int i = 0; i < 52; i++) sr_canvas_free(&cs->face[i]);
    for (int i = 0; i < BACK_COUNT; i++) sr_canvas_free(&cs->backs[i]);
    sr_canvas_free(&cs->shadow);
    memset(cs, 0, sizeof *cs);
}

bool cards_build(CardSet *cs, int w, int h, int back, bool four_color)
{
    if (cs->built && cs->w == w && cs->h == h && cs->four_color == four_color) {
        cs->back = back;
        return true;
    }
    cards_free(cs);
    if (w < 8 || h < 10) return false;
    cs->w = w;
    cs->h = h;
    cs->radius = w * 0.075f < 2 ? 2 : w * 0.075f;
    cs->back = back;
    cs->four_color = four_color;
    for (int f = 0; f < 52; f++) {
        if (!sr_canvas_init(&cs->face[f], w, h)) { cards_free(cs); return false; }
        build_face(&cs->face[f], f, cs->radius, four_color);
    }
    for (int b = 0; b < BACK_COUNT; b++) {
        if (!sr_canvas_init(&cs->backs[b], w, h)) { cards_free(cs); return false; }
        build_back(&cs->backs[b], b, cs->radius);
    }
    cs->shadow_pad = (int)(w * 0.12f) + 2;
    int p = cs->shadow_pad;
    if (!sr_canvas_init(&cs->shadow, w + 2 * p, h + 2 * p)) { cards_free(cs); return false; }
    for (int i = p; i >= 1; i--) {
        float e = (float)i;
        sr_fill_round_rect(&cs->shadow, p - e, p - e, w + 2 * e, h + 2 * e, cs->radius + e,
                           0x000000, 0.9f / p);
    }
    sr_fill_round_rect(&cs->shadow, (float)p, (float)p, (float)w, (float)h, cs->radius, 0x000000, 0.3f);
    cs->built = true;
    return true;
}

void card_draw(sr_canvas *c, const CardSet *cs, int face, float x, float y, float sx, float alpha)
{
    if (!cs->built || !c) return;
    const sr_canvas *img = face < 0 ? &cs->backs[cs->back % BACK_COUNT] : &cs->face[face % 52];
    if (sx >= 0.999f) {
        int dx = (int)lroundf(x), dy = (int)lroundf(y);
        /* Between the rounded corners the card stock is fully opaque. */
        int edge = (int)ceilf(cs->radius) + 1;
        int rows = img->h - 2 * edge;
        bool clipped = c->clip_x0 || c->clip_y0 || c->clip_x1 != c->w || c->clip_y1 != c->h;
        if (alpha < 1.0f || rows <= 0 || clipped) {
            sr_blit_alpha_region(c, img, dx, dy, 0, 0, img->w, img->h, alpha);
            return;
        }
        sr_canvas middle;
        sr_canvas_wrap(&middle, img->px + (size_t)edge * img->w, img->w, rows);
        sr_blit_alpha_region(c, img, dx, dy, 0, 0, img->w, edge, alpha);
        sr_blit(c, &middle, dx, dy + edge);
        int bottom = edge + rows;
        sr_blit_alpha_region(c, img, dx, dy + bottom, 0, bottom, img->w, edge, alpha);
        return;
    }
    int w = (int)lroundf(cs->w * sx);
    if (w < 1) return;
    sr_blit_scaled(c, img, (int)lroundf(x + (cs->w - w) * 0.5f), (int)lroundf(y), w, cs->h, alpha);
}

void card_draw_shadow(sr_canvas *c, const CardSet *cs, float x, float y, float lift, float alpha)
{
    if (!cs->built) return;
    float off = cs->w * (0.015f + 0.06f * lift);
    float a = alpha * (0.55f - 0.15f * lift);
    const sr_canvas *s = &cs->shadow;
    sr_blit_alpha_region(c, s, (int)lroundf(x - cs->shadow_pad + off * 0.6f),
                         (int)lroundf(y - cs->shadow_pad + off), 0, 0, s->w, s->h, a);
}

void card_draw_shadow_rim(sr_canvas *c, const CardSet *cs, float x, float y, float lift, float alpha)
{
    if (!cs->built) return;
    float off = cs->w * (0.015f + 0.06f * lift);
    float a = alpha * (0.55f - 0.15f * lift);
    int dx = (int)lroundf(x - cs->shadow_pad + off * 0.6f);
    int dy = (int)lroundf(y - cs->shadow_pad + off);
    /* The shadow moves with lift. Anchor the cutout to the rounded
     * card position so the shadow still reaches both bottom corners. */
    const sr_canvas *s = &cs->shadow;
    int inset = (int)ceilf(cs->radius) + 1;
    int left = (int)lroundf(x) - dx + inset, top = (int)lroundf(y) - dy + inset;
    int right = left + cs->w - 2 * inset, bottom = top + cs->h - 2 * inset;
    if (left < 0 || top < 0 || right > s->w || bottom > s->h || right <= left || bottom <= top) {
        sr_blit_alpha_region(c, s, dx, dy, 0, 0, s->w, s->h, a);
        return;
    }
    sr_blit_alpha_region(c, s, dx, dy, 0, 0, s->w, top, a);
    sr_blit_alpha_region(c, s, dx, dy + bottom, 0, bottom, s->w, s->h - bottom, a);
    sr_blit_alpha_region(c, s, dx, dy + top, 0, top, left, bottom - top, a);
    sr_blit_alpha_region(c, s, dx + right, dy + top, right, top, s->w - right, bottom - top, a);
}

void card_draw_mini(sr_canvas *c, int face, float x, float y, float w, float h, bool four_color)
{
    float r = w * 0.1f;
    sr_fill_round_rect(c, x + 1, y + 2, w, h, r, 0x000000, 0.3f);
    sr_fill_round_rect(c, x, y, w, h, r, EDGE, 1.0f);
    sr_fill_round_rect(c, x + 1, y + 1, w - 2, h - 2, r - 1, STOCK_IVORY, 1.0f);
    if (face < 0) {
        sr_fill_round_rect(c, x + w * 0.1f, y + w * 0.1f, w * 0.8f, h - w * 0.2f, r * 0.6f, 0x1D2D5A, 1.0f);
        sr_stroke_round_rect(c, x + w * 0.18f, y + w * 0.18f, w * 0.64f, h - w * 0.36f, r * 0.4f, 1.0f,
                             0xD9C38A, 0.7f);
        return;
    }
    int suit = face / 13;
    draw_suit(c, suit, x + w / 2, y + h * 0.55f, w * 0.5f, suit_color(suit, four_color), 1.0f);
}

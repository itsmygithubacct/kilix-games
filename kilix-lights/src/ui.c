/* ui.c - widget drawing. Contract: src/ui.h. */
#include "ui.h"

#include "draw.h"
#include "font.h"

#include <math.h>
#include <string.h>

void ui_text(Canvas *c, int x, int y, const char *text, uint32_t color)
{
    draw_text(c, x + 1, y + 1, text, 0x060c0e);
    draw_text(c, x, y, text, color);
}

void ui_text_center(Canvas *c, int cx, int y, const char *text,
                    uint32_t color)
{
    ui_text(c, cx - draw_text_width(text) / 2, y, text, color);
}

void ui_text_right(Canvas *c, int right, int y, const char *text,
                   uint32_t color)
{
    ui_text(c, right - draw_text_width(text), y, text, color);
}

int ui_text_width(const char *text, int scale)
{
    return draw_text_width(text) * (scale < 1 ? 1 : scale);
}

void ui_text_big(Canvas *c, int cx, int y, const char *text, uint32_t color,
                 int scale)
{
    int x = cx - ui_text_width(text, scale) / 2;
    font_draw_scaled(c, x + scale, y + scale, text, 0x060c0e, scale);
    font_draw_scaled(c, x, y, text, color, scale);
}

void ui_panel(Canvas *c, GameRect r, unsigned opacity, uint32_t frame)
{
    /* Soft drop shadow, translucent enamel, then a double brass rule. */
    draw_blend_rect(c, r.x + 4, r.y + 5, r.w, r.h, 0x000000, 90u);
    draw_blend_rect(c, r.x, r.y, r.w, r.h, UI_ENAMEL, opacity);
    draw_blend_rect(c, r.x + 2, r.y + 2, r.w - 4, 1, 0xffffff, 22u);
    draw_frame(c, r.x, r.y, r.w, r.h, 2, frame);
    draw_blend_rect(c, r.x + 4, r.y + 4, r.w - 8, 1, frame, 70u);
    draw_blend_rect(c, r.x + 4, r.y + r.h - 5, r.w - 8, 1, frame, 70u);
    /* Corner rivets. */
    draw_disc(c, r.x + 6, r.y + 6, 1, draw_mix(frame, 0xffffff, 90u));
    draw_disc(c, r.x + r.w - 7, r.y + 6, 1, draw_mix(frame, 0xffffff, 90u));
    draw_disc(c, r.x + 6, r.y + r.h - 7, 1, draw_mix(frame, 0xffffff, 90u));
    draw_disc(c, r.x + r.w - 7, r.y + r.h - 7, 1,
              draw_mix(frame, 0xffffff, 90u));
}

void ui_button(Canvas *c, GameRect r, const char *label, unsigned state,
               uint32_t accent)
{
    bool hover = (state & BUTTON_HOVER) != 0u;
    bool focus = (state & BUTTON_FOCUS) != 0u;
    bool pressed = (state & BUTTON_PRESSED) != 0u;
    bool active = (state & BUTTON_ACTIVE) != 0u;
    bool disabled = (state & BUTTON_DISABLED) != 0u;
    uint32_t edge = disabled ? 0x5b5040 :
                    (focus || hover ? draw_mix(accent, 0xffffff, 70u) :
                     (active ? accent : 0x8f7138));
    uint32_t fill = disabled ? 0x172326 :
                    (pressed ? 0x0b1a1d :
                     (active ? draw_mix(accent, 0x1a1208, 150u) :
                      (hover || focus ? 0x1f4a4e : 0x17353a)));
    uint32_t ink = disabled ? 0x6f7772 :
                   (active || focus || hover ? 0xfff3d6 : UI_INK);
    int dy = pressed ? 1 : 0;

    if (focus || hover)
        draw_glow(c, r.x + r.w / 2, r.y + r.h / 2, r.w / 2 + 10, accent,
                  focus ? 70u : 45u);
    draw_round_rect(c, r.x, r.y + dy, r.w, r.h, 5, edge);
    draw_round_rect(c, r.x + 2, r.y + 2 + dy, r.w - 4, r.h - 4, 4, fill);
    if (!pressed && !disabled)
        draw_blend_rect(c, r.x + 4, r.y + 3, r.w - 8, 1, 0xffffff, 30u);
    if (focus) {
        /* A small pilot lamp marks keyboard focus. */
        draw_glow(c, r.x + 9, r.y + r.h / 2 + dy, 7, accent, 200u);
        draw_disc(c, r.x + 9, r.y + r.h / 2 + dy, 2,
                  draw_mix(accent, 0xffffff, 120u));
    }
    ui_text_center(c, r.x + r.w / 2, r.y + (r.h - FONT_CAP_H) / 2 + dy,
                   label, ink);
}

void ui_star(Canvas *c, int cx, int cy, int radius, bool filled,
             uint32_t color)
{
    int xy[20];
    int inner = radius * 2 / 5;
    for (int i = 0; i < 10; i++) {
        double angle = -M_PI / 2.0 + (double)i * M_PI / 5.0;
        int rr = (i % 2 == 0) ? radius : inner;
        xy[2 * i] = cx + (int)lround(cos(angle) * rr);
        xy[2 * i + 1] = cy + (int)lround(sin(angle) * rr);
    }
    if (filled) {
        draw_glow(c, cx, cy, radius * 2, color, 60u);
        draw_polygon(c, xy, 10, draw_mix(color, 0x5a3a10, 70u));
        for (int i = 0; i < 20; i++)
            xy[i] = (i % 2 == 0) ? cx + (xy[i] - cx) * 4 / 5
                                 : cy + (xy[i] - cy) * 4 / 5 - 1;
        draw_polygon(c, xy, 10, color);
    } else {
        draw_polygon(c, xy, 10, 0x3a3a34);
        for (int i = 0; i < 20; i++)
            xy[i] = (i % 2 == 0) ? cx + (xy[i] - cx) * 3 / 5
                                 : cy + (xy[i] - cy) * 3 / 5;
        draw_polygon(c, xy, 10, 0x1a2224);
    }
}

void ui_lock(Canvas *c, int cx, int cy, uint32_t color)
{
    draw_ring_hard(c, cx, cy - 4, 5, 3, color);
    draw_rect(c, cx - 7, cy - 3, 15, 11, 0x0b1214);
    draw_round_rect(c, cx - 6, cy - 3, 13, 10, 2, color);
    draw_rect(c, cx, cy, 1, 4, 0x0b1214);
}

void ui_arrow(Canvas *c, int cx, int cy, int dir, uint32_t color)
{
    int xy[6];
    if (dir < 0) {
        int pts[6] = {cx - 4, cy, cx + 3, cy - 6, cx + 3, cy + 6};
        memcpy(xy, pts, sizeof xy);
    } else {
        int pts[6] = {cx + 4, cy, cx - 3, cy - 6, cx - 3, cy + 6};
        memcpy(xy, pts, sizeof xy);
    }
    draw_polygon(c, xy, 3, color);
}

void ui_meter(Canvas *c, int x, int y, int value, int max, uint32_t color)
{
    for (int i = 0; i < max; i++) {
        bool on = i < value;
        int h = 6 + i;
        draw_rect(c, x + i * 7, y + 16 - h, 5, h, on ? color : 0x2a3436);
        if (on) draw_blend_rect(c, x + i * 7, y + 16 - h, 5, 1, 0xffffff, 90u);
    }
}

int ui_keycap(Canvas *c, int x, int y, const char *label)
{
    int w = draw_text_width(label) + 10;
    draw_round_rect(c, x, y, w, 20, 4, 0x8f7138);
    draw_round_rect(c, x + 1, y + 1, w - 2, 17, 3, 0x2b3a3c);
    draw_text(c, x + 5, y + 3, label, 0xfff0cf);
    return w;
}

int ui_marquee_width(const char *text, int pitch)
{
    return (int)strlen(text) * 8 * pitch - pitch;
}

void ui_marquee(Canvas *c, int cx, int y, const char *text, int pitch,
                uint32_t lit, double t, float power)
{
    int x0 = cx - ui_marquee_width(text, pitch) / 2;
    int index = 0;
    if (power < 0.0f) power = 0.0f;
    for (const unsigned char *p = (const unsigned char *)text; *p; p++) {
        const uint8_t *rows = font_glyph_rows(*p);
        for (int gy = 0; gy < 7; gy++)
            for (int gx = 0; gx < 7; gx++) {
                int bx = x0 + gx * pitch + pitch / 2;
                int by = y + gy * pitch + pitch / 2;
                double wave;
                float level;
                if ((rows[gy] & (1u << (6 - gx))) == 0) continue;
                index++;
                /* A slow chase sweeps the sign; a few bulbs shimmer. */
                wave = 0.5 + 0.5 * sin(t * 2.4 - (double)(bx - x0) * 0.035);
                level = power * (float)(0.72 + 0.28 * wave);
                if ((index * 37) % 23 == 0)
                    level *= (float)(0.8 + 0.2 * sin(t * 13.0 + index));
                draw_glow(c, bx, by, pitch + 2, lit,
                          (unsigned)(level * 120.0f));
                draw_disc(c, bx, by, imaxi(1, pitch / 2 - 1),
                          draw_mix(0x3a2c1c, draw_mix(lit, 0xffffff, 110u),
                                   (unsigned)(level * 255.0f)));
            }
        x0 += 8 * pitch;
    }
}

void ui_wiring_icon(Canvas *c, int x, int y, int cell, int wiring,
                    uint32_t accent)
{
    static const char pattern[WIRE_COUNT][9] = {
        {0, 1, 0, 1, 1, 1, 0, 1, 0},
        {1, 0, 1, 0, 1, 0, 1, 0, 1},
        {1, 1, 1, 1, 1, 1, 1, 1, 1},
    };
    int w = iclampi(wiring, 0, WIRE_COUNT - 1);
    for (int i = 0; i < 9; i++) {
        int px = x + (i % 3) * (cell + 2);
        int py = y + (i / 3) * (cell + 2);
        bool on = pattern[w][i] != 0;
        draw_rect(c, px, py, cell, cell, on ? accent : 0x223033);
        if (i == 4) draw_frame(c, px, py, cell, cell, 1, 0xffffff);
    }
}

void ui_mini_board(Canvas *c, GameRect area, const PuzzleRules *rules,
                   const Board *board, uint32_t lit)
{
    for (int i = 0; i < rules->w * rules->h; i++) {
        GameRect r = board_cell_rect(rules, area, i);
        uint8_t v;
        if (!rules_has_cell(rules, i)) continue;
        v = board != NULL ? board->v[i] : 0u;
        if (v == 0u) {
            draw_rect(c, r.x, r.y, r.w, r.h, 0x203235);
        } else {
            uint32_t color = v == rules->states - 1 ? lit :
                             draw_mix(lit, 0x203235, 120u);
            draw_glow(c, r.x + r.w / 2, r.y + r.h / 2, r.w + 2, lit,
                      v == rules->states - 1 ? 60u : 25u);
            draw_rect(c, r.x, r.y, r.w, r.h, color);
        }
    }
}

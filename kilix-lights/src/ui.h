/* ui.h - the game's widget look: enamel panels, brass buttons, stars,
 * marquee-bulb lettering, wiring diagrams and miniature boards. */
#ifndef KILIX_LIGHTS_UI_H
#define KILIX_LIGHTS_UI_H

#include "canvas.h"
#include "game.h"

enum {
    UI_INK = 0xf1e6cf,        /* body text */
    UI_MUTED = 0xa9b6b2,      /* secondary text */
    UI_BRASS = 0xc99a4b,      /* frames */
    UI_BRASS_HI = 0xffd77d,   /* highlighted frames, headings */
    UI_ENAMEL = 0x10282c,     /* panel fill */
    UI_GOOD = 0x9ee5bd,
    UI_WARN = 0xff9b7a
};

typedef enum ButtonState {
    BUTTON_NORMAL = 0,
    BUTTON_HOVER = 1,
    BUTTON_FOCUS = 2,
    BUTTON_PRESSED = 4,
    BUTTON_ACTIVE = 8,
    BUTTON_DISABLED = 16
} ButtonState;

void ui_text(Canvas *c, int x, int y, const char *text, uint32_t color);
void ui_text_center(Canvas *c, int cx, int y, const char *text,
                    uint32_t color);
void ui_text_right(Canvas *c, int right, int y, const char *text,
                   uint32_t color);
void ui_text_big(Canvas *c, int cx, int y, const char *text, uint32_t color,
                 int scale);
int ui_text_width(const char *text, int scale);

void ui_panel(Canvas *c, GameRect r, unsigned opacity, uint32_t frame);
void ui_button(Canvas *c, GameRect r, const char *label, unsigned state,
               uint32_t accent);
void ui_star(Canvas *c, int cx, int cy, int radius, bool filled,
             uint32_t color);
void ui_lock(Canvas *c, int cx, int cy, uint32_t color);
void ui_arrow(Canvas *c, int cx, int cy, int dir, uint32_t color);
void ui_meter(Canvas *c, int x, int y, int value, int max, uint32_t color);
/* Key cap with a label; returns its width. */
int ui_keycap(Canvas *c, int x, int y, const char *label);

/* Title lettering made of light bulbs: one bulb per glyph pixel at `pitch`
 * spacing. `power` 0..1 fades the whole sign; t animates a chase. */
void ui_marquee(Canvas *c, int cx, int y, const char *text, int pitch,
                uint32_t lit, double t, float power);
int ui_marquee_width(const char *text, int pitch);

/* A 3x3 diagram of what one press reaches, for wiring `wiring`. */
void ui_wiring_icon(Canvas *c, int x, int y, int cell, int wiring,
                    uint32_t accent);
/* A tiny lit/unlit rendition of a board. */
void ui_mini_board(Canvas *c, GameRect area, const PuzzleRules *rules,
                   const Board *board, uint32_t lit);

#endif

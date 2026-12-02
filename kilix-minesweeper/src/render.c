#include "survey.h"
#include "art.h"
#include <math.h>
#include <string.h>
#include <stdio.h>

enum {
    INK = 0x103739,
    DARK = 0x082e31,
    SEA = 0x27716f,
    FOAM = 0xf8edd3,
    PAPER = 0xe9ddbf,
    BRASS = 0xe9b964,
    CORAL = 0xff9065,
    MUTED = 0xa1c8ba,
    LINE = 0x477372
};
static cairo_surface_t *scene, *icons;
typedef struct {
    const unsigned char *p;
    size_t left;
} Bytes;
static cairo_status_t read_png(void *arg, unsigned char *out, unsigned n) {
    Bytes *b = arg;
    if (n > b->left)
        return CAIRO_STATUS_READ_ERROR;
    memcpy(out, b->p, n);
    b->p += n;
    b->left -= n;
    return CAIRO_STATUS_SUCCESS;
}
void art_init(void) {
    Bytes a = {coast, sizeof coast}, b = {symbols, sizeof symbols};
    scene = cairo_image_surface_create_from_png_stream(read_png, &a);
    icons = cairo_image_surface_create_from_png_stream(read_png, &b);
}
void art_close(void) {
    cairo_surface_destroy(scene);
    cairo_surface_destroy(icons);
}
static void color(cairo_t *c, int rgb) {
    cairo_set_source_rgb(c, (rgb >> 16) / 255., ((rgb >> 8) & 255) / 255., (rgb & 255) / 255.);
}
static void box(cairo_t *c, double x, double y, double w, double h, int rgb) {
    color(c, rgb);
    cairo_rectangle(c, x, y, w, h);
    cairo_fill(c);
}
static void line(cairo_t *c, double x, double y, double x2, double y2, int rgb, double weight) {
    color(c, rgb);
    cairo_set_line_width(c, weight);
    cairo_move_to(c, x, y);
    cairo_line_to(c, x2, y2);
    cairo_stroke(c);
}
enum Face { SANS, MONO, DISPLAY };
static void type(cairo_t *c, double x, double baseline, double size, int rgb, enum Face face,
                 const char *text) {
    cairo_select_font_face(c,
                           face == DISPLAY ? "serif"
                           : face == MONO  ? "monospace"
                                           : "sans",
                           CAIRO_FONT_SLANT_NORMAL,
                           face == SANS ? CAIRO_FONT_WEIGHT_NORMAL : CAIRO_FONT_WEIGHT_BOLD);
    cairo_set_font_size(c, size);
    color(c, rgb);
    cairo_move_to(c, x, baseline);
    cairo_show_text(c, text);
}
static void picture(cairo_t *c, cairo_surface_t *img, double sx, double sy, double sw,
                    double sh, double x, double y, double w, double h) {
    cairo_save(c);
    cairo_rectangle(c, x, y, w, h);
    cairo_clip(c);
    cairo_translate(c, x, y);
    cairo_scale(c, w / sw, h / sh);
    cairo_set_source_surface(c, img, -sx, -sy);
    cairo_paint(c);
    cairo_restore(c);
}
static void icon(cairo_t *c, int idx, double x, double y, double s) {
    picture(c, icons, (idx % 2) * 96, (idx / 2) * 96, 96, 96, x, y, s, s);
}
static void clock_text(int ms, char out[32]) {
    snprintf(out, 32, "%02d:%02d", ms / 60000, ms / 1000 % 60);
}
static void menu_row(cairo_t *c, const App *a, int i, int y, const char *label,
                     const char *value) {
    bool selected = a->selection == i;
    if (selected) {
        box(c, 32, y, 358, 33, FOAM);
        box(c, 32, y, 4, 33, CORAL);
    } else
        line(c, 38, y + 34, 389, y + 34, LINE, 0.6);
    type(c, 46, y + 23, 16, selected ? INK : FOAM, SANS, label);
    bool arrows = value && (a->screen == SETTINGS || a->screen == CUSTOM);
    if (arrows) {
        type(c, 183, y + 22, 16, selected ? SEA : BRASS, MONO, "‹");
        type(c, 367, y + 22, 16, selected ? SEA : BRASS, MONO, "›");
    }
    type(c, value ? (arrows ? 211 : 200) : 362, y + 22, value ? 14 : 17, selected ? SEA : BRASS,
         MONO, value ? value : "›");
}
static void menu(cairo_t *c, App *a) {
    Journal *j = &a->j;
    picture(c, scene, 0, 0, 960, 640, 0, 0, 900, 500);
    box(c, 0, 0, 416, 500, INK);
    box(c, 412, 0, 4, 500, BRASS);
    line(c, 36, 56, 388, 56, LINE, 1);
    type(c, 36, 40, 14, BRASS, MONO, "TIDEGLASS  /  COASTAL SURVEY");
    if (a->screen == TITLE) {
        type(c, 32, 122, 48, FOAM, DISPLAY, "Minesweeper");
        type(c, 36, 157, 18, MUTED, SANS, "Sound the shallows. Mark the mines.");
        int i = 0;
        if (j->board.w && j->board.phase <= ACTIVE) {
            menu_row(c, a, i, 220, "Resume survey", NULL);
            i++;
        }
        const char *items[] = {"New survey", "Daily passage", "Survey settings", "Field guide",
                               "Quit"};
        for (int k = 0; k < 5; k++, i++)
            menu_row(c, a, i, 220 + 36 * i, items[k], k == 0 ? survey_name(j->preset) : NULL);
    } else {
        const char *heading = a->screen == CUSTOM  ? "Custom waters"
                              : a->screen == PAUSE ? "At anchor"
                              : a->screen == GUIDE ? "Field guide"
                                                   : "Survey settings";
        type(c, 34, 126, 40, FOAM, DISPLAY, heading);
        if (a->screen == GUIDE) {
            const char *guide[] = {"Sound a tile to chart safe water.",
                                   "Numbers count mines in all eight",
                                   "neighboring tiles. Clear every safe tile.",
                                   "",
                                   "Arrows / HJKL     Move",
                                   "Space / left click     Sound a tile",
                                   "F / right click     Flag, ? mark, clear",
                                   "Open a number with matching flags",
                                   "to sound its remaining neighbors.",
                                   "P     Pause       Q     Save and quit"};
            for (int i = 0; i < 10; i++)
                type(c, 36, 169 + i * 25, 16, i < 3 ? FOAM : MUTED, SANS, guide[i]);
            type(c, 36, 462, 14, BRASS, MONO, "ENTER / CLICK   Return");
        } else if (a->screen == SETTINGS) {
            const char *names[] = {"Difficulty", "No guess", "Volume", "Transport *", "Back"};
            char volume[16];
            snprintf(volume, sizeof volume, "%d%%", j->volume * 25);
            const char *values[] = {survey_name(j->preset), j->logic ? "Verified" : "Off",
                                    volume, j->transport ? "Inline" : "Auto", NULL};
            for (int i = 0; i < 5; i++)
                menu_row(c, a, i, 164 + 36 * i, names[i], values[i]);
            type(c, 36, 390, 14, MUTED, SANS, "* Transport applies on next launch.");
        } else if (a->screen == CUSTOM) {
            const char *labels[] = {"Width", "Height", "Mines", "Launch survey"};
            int vals[] = {j->cw, j->ch, j->cm};
            for (int i = 0; i < 4; i++) {
                char v[16];
                snprintf(v, sizeof v, "%d", i < 3 ? vals[i] : 0);
                menu_row(c, a, i, 164 + 36 * i, labels[i], i < 3 ? v : NULL);
            }
        } else {
            const char *items[] = {"Resume survey", "Field guide", "Return to title"};
            for (int i = 0; i < 3; i++)
                menu_row(c, a, i, 164 + 36 * i, items[i], NULL);
        }
    }
    if (a->screen != GUIDE)
        type(c, 36, 479, 13, MUTED, MONO,
             (a->screen == SETTINGS || a->screen == CUSTOM) ? "← → Adjust     Enter Select"
                                                            : "↑ ↓ Browse     Enter Select");
    box(c, 448, 425, 224, 45, DARK);
    type(c, 461, 443, 11, BRASS, MONO, "FIELD PLATE   /   01");
    type(c, 461, 462, 16, FOAM, DISPLAY, "The sounding station");
}
static void board_view(cairo_t *c, App *a) {
    Journal *j = &a->j;
    bool demo = a->screen == DEMO;
    Board *b = demo ? &a->demo : &j->board;
    Grid g = grid_for(b);
    char buf[128];
    box(c, 0, 0, 900, 500, PAPER);
    box(c, 0, 0, 282, 500, INK);
    picture(c, scene, 340, 30, 620, 420, 0, 0, 282, 160);
    box(c, 0, 157, 282, 4, BRASS);
    type(c, 22, 191, 12, BRASS, MONO, demo ? "FIELD DEMONSTRATION" : "TIDEGLASS  /  FIELD LOG");
    type(c, 20, 230, 30, FOAM, DISPLAY, demo ? "Sheltered inlet" : survey_name(j->mode));
    if (j->mode == DAILY && !demo)
        snprintf(buf, sizeof buf, "UTC   %04d-%02d-%02d", j->date / 10000, j->date / 100 % 100,
                 j->date % 100);
    else
        snprintf(buf, sizeof buf, "%02d × %02d   /   %s", b->w, b->h,
                 demo || j->run_logic ? "NO GUESS" : "CLASSIC");
    type(c, 22, 254, 13, MUTED, MONO, buf);
    line(c, 22, 276, 259, 276, LINE, 1);
    type(c, 22, 303, 12, BRASS, MONO, "ELAPSED");
    type(c, 164, 303, 12, BRASS, MONO, "UNMARKED");
    clock_text(demo ? (int)(a->idle * 1000) : j->ms, buf);
    type(c, 20, 343, 32, FOAM, MONO, buf);
    snprintf(buf, sizeof buf, "%02d", b->phase == CLEARED ? 0 : b->mines - flags(b));
    type(c, 164, 343, 32, FOAM, MONO, buf);
    type(c, 22, 385, 12, MUTED, MONO, "PERSONAL BEST");
    if (!demo && best(j))
        clock_text(best(j), buf);
    else
        strcpy(buf, "--:--");
    type(c, 161, 386, 17, FOAM, MONO, buf);
    line(c, 22, 406, 259, 406, LINE, 1);
    if (!demo && b->phase >= CLEARED) {
        icon(c, b->phase == CLEARED ? 2 : 3, 21, 421, 43);
        type(c, 75, 448, 19, FOAM, DISPLAY,
             b->phase == CLEARED ? "Chart complete" : "Survey closed");
    } else
        type(c, 22, 453, 14, FOAM, MONO, demo ? "ANY KEY   Return" : "[ P ]   Pause survey");
    type(c, 22, 476, 12, MUTED, MONO, "KILIX MINESWEEPER");
    type(c, 317, 33, 15, INK, MONO, "SOUNDING CHART");
    snprintf(buf, sizeof buf, "%03d / %03d SAFE", b->opened, b->w * b->h - b->mines);
    type(c, 727, 33, 13, SEA, MONO, buf);
    line(c, 316, 45, 878, 45, INK, 1);
    box(c, g.x - 3, g.y - 3, g.size * b->w + 6, g.size * b->h + 6, INK);
    static const int nums[] = {INK,      0x145f70, 0x366730, 0xa43c28, 0x483c7d,
                               0x823962, 0x155f57, 0x573324, INK};
    for (int i = 0; i < b->w * b->h; i++) {
        int col = i % b->w, row = i / b->w;
        double x = g.x + col * g.size, y = g.y + row * g.size, s = g.size - 1;
        int cover = b->cover[i], clue = b->clues[i];
        double age = a->time - a->burst;
        double delay = .018 * hypot(col - a->origin % b->w, row - a->origin / b->w);
        bool turning = !demo && a->fresh_tiles[i] && age >= 0 && age < delay + .13;
        if (cover == OPEN && !turning) {
            box(c, x, y, s, s, (row + col) % 2 ? 0xf7eed8 : 0xefe4ca);
            if (clue) {
                snprintf(buf, sizeof buf, "%d", clue);
                type(c, x + s * .28, y + s * .76, s * .68, nums[clue], MONO, buf);
            }
        } else {
            box(c, x, y, s, s, SEA);
            int id = cover == FLAG ? 1 : 0;
            if ((b->phase == SUNK || b->phase == CLEARED) && clue == 9)
                id = b->phase == CLEARED ? 1 : 3;
            icon(c, id, x + 1, y + 1, s - 1);
            if (cover == MAYBE && id == 0) {
                box(c, x + 1, y + 1, s - 1, s - 1, DARK);
                type(c, x + s * .30, y + s * .78, s * .7, BRASS, MONO, "?");
            }
            if (b->phase == SUNK && cover == FLAG && clue != 9)
                line(c, x + 2, y + s - 2, x + s - 2, y + 2, CORAL, 3);
        }
        if (turning && age > delay) {
            double extent = (age - delay) / .13 * s;
            box(c, x, y, s, extent, FOAM);
            line(c, x, y + extent, x + s, y + extent, BRASS, 1);
        }
        if (!demo && (i == j->cursor || i == b->hit)) {
            color(c, i == b->hit ? 0xdd4b35 : 0xed9f37);
            cairo_set_line_width(c, 2.5);
            cairo_rectangle(c, x + 1.5, y + 1.5, s - 2, s - 2);
            cairo_stroke(c);
        }
    }
    double age = a->time - a->burst;
    if (!demo && age >= 0 && age < .52) {
        double x = g.x + (a->origin % b->w + .5) * g.size,
               y = g.y + (a->origin / b->w + .5) * g.size;
        cairo_save(c);
        cairo_rectangle(c, g.x, g.y, b->w * g.size, b->h * g.size);
        cairo_clip(c);
        cairo_set_source_rgba(c, 1, .59, .21, .75 * (1 - age / .52));
        cairo_set_line_width(c, 2);
        cairo_arc(c, x, y, g.size * (.2 + 2.4 * age), 0, 6.284);
        cairo_stroke(c);
        if (b->phase >= CLEARED) {
            for (int i = 0; i < 12; i++) {
                double angle = i * .523599, r = g.size * (.25 + age * 1.8);
                box(c, x + cos(angle) * r, y + sin(angle) * r + age * age * 24, 3, 3,
                    b->phase == SUNK ? CORAL : BRASS);
            }
        }
        cairo_restore(c);
    }
    line(c, 316, 440, 878, 440, INK, 1);
    const char *note = demo ? "Attract survey   •   Press any key to take the helm"
                       : b->phase == CLEARED ? "All safe water charted."
                       : b->phase == SUNK    ? "Mine struck"
                       : a->notice[0]        ? a->notice
                       : b->phase == READY   ? "Choose your first sounding"
                                             : "Space  Sound / chord     F  Mark     ?  Guide";
    type(c, 317, 472, strlen(note) > 35 ? 15 : 19, INK, b->phase >= CLEARED ? DISPLAY : SANS,
         note);
    if (!demo && b->phase >= CLEARED)
        type(c, 566, 471, 14, SEA, MONO, "Enter  Replay    Esc  Title");
}
void draw(App *a, cairo_t *c, int width, int height) {
    box(c, 0, 0, width, height, DARK);
    double scale = fmin(width / 900., height / 500.);
    cairo_save(c);
    cairo_translate(c, (width - 900 * scale) / 2, (height - 500 * scale) / 2);
    cairo_scale(c, scale, scale);
    cairo_rectangle(c, 0, 0, 900, 500);
    cairo_clip(c);
    if (a->screen == PLAY || a->screen == DEMO)
        board_view(c, a);
    else
        menu(c, a);
    double age = a->time - a->transition;
    if (age >= 0 && age < .16) {
        cairo_set_source_rgba(c, .04, .18, .19, .38 * (1 - age / .16));
        cairo_paint(c);
    }
    cairo_restore(c);
}

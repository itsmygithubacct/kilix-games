#include "survey.h"
#include "kitty_keyboard.h"
#include <stdio.h>
#include <string.h>
#include <time.h>
#include <math.h>
static const int presets[][3] = {{9, 9, 10}, {16, 12, 32}, {30, 16, 99}};
const char *survey_name(int mode) {
    static const char *names[] = {"Sheltered inlet", "Outer sound", "Open strait",
                                  "Custom waters", "Daily passage"};
    return names[mode];
}
int today(void) {
    time_t t = time(NULL);
    struct tm v;
    if (!gmtime_r(&t, &v))
        return 20000101;
    return (v.tm_year + 1900) * 10000 + (v.tm_mon + 1) * 100 + v.tm_mday;
}
void defaults(App *a) {
    *a = (App){.j = {.version = 1, .logic = 1, .volume = 2, .cw = 12, .ch = 10, .cm = 18},
               .burst = -10,
               .transition = -10,
               .entropy = 1};
}
static void page(App *a, enum Screen s) {
    a->transition = a->time;
    a->screen = s;
    a->selection = 0;
    a->idle = 0;
    a->notice[0] = 0;
}
void start(App *a, int mode, uint32_t seed, int day) {
    Journal *j = &a->j;
    int w = j->cw, h = j->ch, m = j->cm;
    if (mode != PERSONAL) {
        const int *p = presets[mode == DAILY ? SOUND : mode];
        w = p[0];
        h = p[1];
        m = p[2];
    }
    blank(&j->board, w, h, m, mode == DAILY ? (uint32_t)day : seed);
    j->mode = mode;
    j->run_logic = mode == DAILY ? 1 : j->logic;
    j->date = mode == DAILY ? day : 0;
    j->ms = 0;
    j->cursor = (h / 2) * w + w / 2;
    a->burst = -10;
    a->dirty = true;
    page(a, PLAY);
    if (mode == DAILY)
        open_cell(a);
}
static int slot(const Journal *j) {
    const Board *b = &j->board;
    for (int i = 0; i < 32; i++) {
        const Record *r = &j->records[i];
        if (!r->ms || (r->w == b->w && r->h == b->h && r->mines == b->mines &&
                       r->logic == j->run_logic && r->date == j->date))
            return i;
    }
    return -1;
}
int best(const Journal *j) {
    int i = slot(j);
    return i < 0 ? 0 : j->records[i].ms;
}
void open_cell(App *a) {
    Journal *j = &a->j;
    Board *b = &j->board;
    int before = b->opened;
    uint8_t previous[CAP];
    memcpy(previous, b->cover, sizeof previous);
    if (b->phase == READY) {
        if (b->cover[j->cursor] == FLAG)
            return;
        if (!generate(b, j->cursor, j->run_logic)) {
            snprintf(a->notice, sizeof a->notice, "Try another sounding.");
            b->seed++;
            a->dirty = true;
            return;
        }
    } else if (b->phase == ACTIVE)
        reveal(b, j->cursor);
    else
        return;
    if (before == b->opened && b->phase != SUNK)
        return;
    for (int i = 0; i < b->w * b->h; i++)
        a->fresh_tiles[i] = previous[i] != OPEN && b->cover[i] == OPEN;
    a->notice[0] = 0;
    a->burst = a->time;
    a->origin = j->cursor;
    a->dirty = true;
    a->cue = b->phase == SUNK ? 3 : b->phase == CLEARED ? 4 : 1;
    if (b->phase == CLEARED) {
        int i = slot(j), ms = j->ms ? j->ms : 1;
        if (i < 0) { /* Retain recent survey records when the log fills. */
            memmove(j->records, j->records + 1, 31 * sizeof(Record));
            i = 31;
            j->records[i] = (Record){0};
        }
        if (!j->records[i].ms || ms < j->records[i].ms)
            j->records[i] = (Record){b->w, b->h, b->mines, j->run_logic, j->date, ms};
    }
}
static int rows(const App *a) {
    switch (a->screen) {
    case TITLE:
        return 5 + (a->j.board.w && a->j.board.phase <= ACTIVE);
    case SETTINGS:
        return 5;
    case CUSTOM:
        return 4;
    case PAUSE:
        return 3;
    default:
        return 0;
    }
}
static void adjust(App *a, int delta) {
    Journal *j = &a->j;
    if (a->screen == SETTINGS) {
        if (a->selection == 0)
            j->preset = (j->preset + delta + 4) % 4;
        if (a->selection == 1)
            j->logic ^= 1;
        if (a->selection == 2)
            j->volume = (j->volume + delta + 5) % 5;
        if (a->selection == 3)
            j->transport ^= 1;
    } else if (a->screen == CUSTOM) {
        int *v = a->selection == 0 ? &j->cw : a->selection == 1 ? &j->ch : &j->cm;
        int min = a->selection == 2 ? 1 : 6, max = a->selection == 0   ? MAX_W
                                                   : a->selection == 1 ? MAX_H
                                                                       : j->cw * j->ch / 4;
        *v = (int)fmax(min, fmin(max, *v + delta));
        if (j->cm > j->cw * j->ch / 4)
            j->cm = j->cw * j->ch / 4;
    }
    a->cue = 2;
    a->dirty = true;
}
static void fresh(App *a, int mode) {
    a->entropy = a->entropy * 1664525u + 1013904223u;
    start(a, mode, a->entropy, today());
}
static void activate(App *a) {
    int s = a->selection;
    if (a->screen == TITLE) {
        if (rows(a) == 6) {
            if (!s) {
                page(a, PLAY);
                return;
            }
            s--;
        }
        if (s == 0) {
            if (a->j.preset == PERSONAL)
                page(a, CUSTOM);
            else
                fresh(a, a->j.preset);
        } else if (s == 1)
            fresh(a, DAILY);
        else if (s == 2)
            page(a, SETTINGS);
        else if (s == 3) {
            a->back = TITLE;
            page(a, GUIDE);
        } else
            a->quit = true;
    } else if (a->screen == CUSTOM && s == 3)
        fresh(a, PERSONAL);
    else if (a->screen == SETTINGS && s == 4)
        page(a, TITLE);
    else if (a->screen == CUSTOM || a->screen == SETTINGS)
        adjust(a, 1);
    else if (a->screen == PAUSE) {
        if (s == 0)
            page(a, PLAY);
        else if (s == 1) {
            a->back = PAUSE;
            page(a, GUIDE);
        } else
            page(a, TITLE);
    }
}
void key(App *a, uint32_t k) {
    Journal *j = &a->j;
    Board *b = &j->board;
    bool enter = k == KITTYKB_KEY_ENTER || k == '\r' || k == '\n' || k == ' ';
    bool esc = k == KITTYKB_KEY_ESCAPE || k == 27;
    a->idle = 0;
    if (k == 'q' || k == 3) {
        a->quit = true;
        return;
    }
    if (a->screen == DEMO) {
        page(a, TITLE);
        return;
    }
    if (a->screen == GUIDE) {
        if (enter || esc || k == '?')
            page(a, a->back);
        return;
    }
    if (a->screen == PLAY) {
        if (b->phase >= CLEARED) {
            if (enter)
                fresh(a, j->mode);
            else if (esc)
                page(a, TITLE);
            return;
        }
        if (esc || k == 'p')
            page(a, PAUSE);
        else if (k == '?') {
            a->back = PLAY;
            page(a, GUIDE);
        } else if (enter || k == 'c')
            open_cell(a);
        else if (k == 'f') {
            mark(b, j->cursor);
            a->cue = 2;
            a->dirty = true;
        } else {
            int x = j->cursor % b->w, y = j->cursor / b->w;
            if ((k == KITTYKB_KEY_LEFT || k == 'h') && x > 0)
                x--;
            if ((k == KITTYKB_KEY_RIGHT || k == 'l') && x < b->w - 1)
                x++;
            if ((k == KITTYKB_KEY_UP || k == 'k') && y > 0)
                y--;
            if ((k == KITTYKB_KEY_DOWN || k == 'j') && y < b->h - 1)
                y++;
            j->cursor = y * b->w + x;
        }
        return;
    }
    if (esc) {
        page(a, a->screen == PAUSE ? PLAY : TITLE);
        return;
    }
    if (k == 'p' && a->screen == PAUSE) {
        page(a, PLAY);
        return;
    }
    int n = rows(a);
    if (k == KITTYKB_KEY_UP || k == 'k')
        a->selection = (a->selection + n - 1) % n;
    if (k == KITTYKB_KEY_DOWN || k == 'j')
        a->selection = (a->selection + 1) % n;
    if ((a->screen == CUSTOM || a->screen == SETTINGS) && a->selection < n - 1) {
        if (k == KITTYKB_KEY_LEFT || k == 'h')
            adjust(a, -1);
        if (k == KITTYKB_KEY_RIGHT || k == 'l')
            adjust(a, 1);
    }
    if (enter)
        activate(a);
}
Grid grid_for(const Board *b) {
    double size = floor(fmin(562.0 / b->w, 360.0 / b->h));
    return (Grid){316 + (562 - size * b->w) / 2, 66 + (360 - size * b->h) / 2, size};
}
void mouse(App *a, double x, double y, int button) {
    a->idle = 0;
    if (a->screen == PLAY) {
        Board *b = &a->j.board;
        if (b->phase >= CLEARED) {
            if (button == 1 && y >= 437 && y <= 482 && x >= 566)
                key(a, x < 701 ? ' ' : 27);
            return;
        }
        if (x < 282 && y >= 420 && button == 1) {
            page(a, PAUSE);
            return;
        }
        Grid g = grid_for(b);
        int cx = (int)floor((x - g.x) / g.size), cy = (int)floor((y - g.y) / g.size);
        if (cx < 0 || cx >= b->w || cy < 0 || cy >= b->h)
            return;
        a->j.cursor = cy * b->w + cx;
        if (button == 1 || button == 2)
            open_cell(a);
        if (button == 3)
            key(a, 'f');
    } else if (a->screen == GUIDE || a->screen == DEMO) {
        if (button == 1)
            key(a, ' ');
    } else {
        int first = a->screen == TITLE ? 220 : 164;
        int i = (int)floor((y - first) / 36);
        if (x < 32 || x > 390 || i < 0 || i >= rows(a))
            return;
        a->selection = i;
        if (button == 1) {
            if ((a->screen == CUSTOM || a->screen == SETTINGS) && i < rows(a) - 1 && x >= 175 &&
                x < 208)
                adjust(a, -1);
            else
                activate(a);
        }
    }
}
void tick(App *a, double dt) {
    double previous = a->time;
    a->time += dt;
    a->idle += dt;
    if (a->screen == PLAY && a->j.board.phase == ACTIVE)
        a->j.ms =
            (int)fmin(86400000, a->j.ms + (floor(a->time * 1000) - floor(previous * 1000)));
    if (a->screen == TITLE && a->idle >= 24) {
        page(a, DEMO);
        blank(&a->demo, 9, 9, 10, 42);
        generate(&a->demo, 40, true);
    }
    if (a->screen == DEMO && (int)a->idle != (int)(a->idle - dt)) {
        if (a->demo.phase == ACTIVE)
            deduce(&a->demo);
        if (a->idle > 7)
            page(a, TITLE);
    }
}

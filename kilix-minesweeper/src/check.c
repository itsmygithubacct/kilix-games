#include "survey.h"
#include "pad.h"
#include <errno.h>
#include <stdio.h>
#include <string.h>
#include <sys/stat.h>

#define CHECK(expr)                                                                            \
    do {                                                                                       \
        if (!(expr)) {                                                                         \
            fprintf(stderr, "Check failed at line %d: %s\n", __LINE__, #expr);                 \
            return 1;                                                                          \
        }                                                                                      \
    } while (0)
int selftest(void) {
    App pad_app;
    defaults(&pad_app);
    kittyin_action_map bindings;
    pad_bind(&bindings);
    kittyin_gamepad_event pad = {.kind = KITTYIN_GAMEPAD_CONNECTED};
    pad_event(&pad_app, &bindings, &pad);
    pad.kind = KITTYIN_GAMEPAD_BUTTON;
    pad.value = 1;
    CHECK(pad_event(&pad_app, &bindings, &pad) && pad_app.screen == PLAY);
    int cursor = pad_app.j.cursor;
    pad.kind = KITTYIN_GAMEPAD_AXIS;
    pad.value = -30000;
    CHECK(pad_event(&pad_app, &bindings, &pad) && pad_app.j.cursor == cursor - 1);
    CHECK(pad_repeat(&pad_app, &bindings, 400) && pad_app.j.cursor == cursor - 2);
    pad.kind = KITTYIN_GAMEPAD_BUTTON;
    pad.control = 2;
    pad.value = 1;
    CHECK(pad_event(&pad_app, &bindings, &pad) &&
          pad_app.j.board.cover[pad_app.j.cursor] == FLAG);
    int certified = 0;
    for (int preset = 0; preset < 3; preset++)
        for (unsigned seed = 1; seed <= 24; seed++) {
            App a;
            defaults(&a);
            start(&a, preset, seed, 0);
            Board *b = &a.j.board;
            int first = (int)(seed * 53) % (b->w * b->h);
            Board copy = *b;
            CHECK(generate(b, first, true));
            CHECK(generate(&copy, first, true));
            CHECK(!memcmp(b, &copy, sizeof copy));
            CHECK(b->clues[first] == 0);
            int mines = 0;
            for (int i = 0; i < b->w * b->h; i++) {
                if (b->clues[i] == 9) {
                    mines++;
                    continue;
                }
                int count = 0;
                for (int y = i / b->w - 1; y <= i / b->w + 1; y++)
                    for (int x = i % b->w - 1; x <= i % b->w + 1; x++)
                        if (y >= 0 && y < b->h && x >= 0 && x < b->w)
                            count += b->clues[y * b->w + x] == 9;
                CHECK(b->clues[i] == count);
            }
            CHECK(mines == b->mines);
            while (b->phase == ACTIVE && deduce(b)) {
            }
            CHECK(b->phase == CLEARED);
            certified++;
        }
    for (unsigned seed = 1; seed <= 12; seed++) {
        Board dense;
        blank(&dense, MAX_W, MAX_H, CAP / 4, seed);
        CHECK(generate(&dense, (int)(seed * 53) % CAP, true));
        while (dense.phase == ACTIVE && deduce(&dense)) {
        }
        CHECK(dense.phase == CLEARED);
        certified++;
    }
    App a;
    defaults(&a);
    start(&a, DAILY, 1, 20260101);
    Board daily = a.j.board;
    start(&a, DAILY, 98, 20260101);
    CHECK(!memcmp(&daily, &a.j.board, sizeof daily));
    start(&a, INLET, 15, 0);
    key(&a, 'f');
    CHECK(a.j.board.cover[a.j.cursor] == FLAG);
    key(&a, ' ');
    CHECK(a.j.board.phase == READY);
    key(&a, 'f');
    CHECK(a.j.board.cover[a.j.cursor] == MAYBE);
    key(&a, 'f');
    CHECK(a.j.board.cover[a.j.cursor] == WATER);
    key(&a, ' ');
    CHECK(a.j.board.phase == ACTIVE);
    tick(&a, 2);
    key(&a, 'p');
    tick(&a, 2);
    CHECK(a.j.ms == 2000);
    key(&a, 'p');
    tick(&a, 1);
    CHECK(a.j.ms == 3000);
    int mine = -1;
    for (int i = 0; i < 81; i++)
        if (a.j.board.clues[i] == 9)
            mine = i;
    a.j.cursor = mine;
    open_cell(&a);
    CHECK(a.j.board.phase == SUNK);
    Board chord;
    blank(&chord, 6, 6, 1, 1);
    chord.phase = ACTIVE;
    chord.clues[0] = 9;
    chord.clues[1] = chord.clues[6] = chord.clues[7] = 1;
    reveal(&chord, 7);
    reveal(&chord, 7);
    CHECK(chord.opened == 1);
    Board wrong = chord;
    mark(&wrong, 6);
    reveal(&wrong, 7);
    CHECK(wrong.phase == SUNK);
    mark(&chord, 0);
    a.j.board = chord;
    a.j.cursor = 7;
    open_cell(&a);
    CHECK(a.j.board.phase == CLEARED && best(&a.j) == 3000);
    a.j.board = chord;
    a.j.ms = 4000;
    open_cell(&a);
    CHECK(best(&a.j) == 3000);
    a.j.board = chord;
    a.j.ms = 900;
    open_cell(&a);
    CHECK(best(&a.j) == 900);
    CHECK(!valid_size(31, 8, 2) && !valid_size(6, 6, 10) && valid_size(30, 20, 150));
    defaults(&a);
    tick(&a, 25);
    CHECK(a.screen == DEMO);
    key(&a, ' ');
    CHECK(a.screen == TITLE);
    /* cues: deterministic, bounded, silent at both ends; volume steps */
    static int16_t one[CUE_MAX], two[CUE_MAX];
    for (int cue = 1; cue <= CUE_COUNT; cue++) {
        int n = cue_render(cue, one, CUE_MAX);
        CHECK(n > CUE_RATE / 10 && n <= CUE_MAX && cue_render(cue, two, CUE_MAX) == n);
        CHECK(!memcmp(one, two, (size_t)n * sizeof *one));
        int peak = 0;
        for (int i = 0; i < n; i++)
            peak = one[i] < -peak ? -one[i] : one[i] > peak ? one[i] : peak;
        CHECK(peak > 1000 && peak < 29205); /* audible, under -1 dBFS */
        CHECK(one[0] == 0 && one[n - 1] > -16 && one[n - 1] < 16);
    }
    CHECK(!cue_render(0, one, CUE_MAX) && !cue_render(CUE_COUNT + 1, one, CUE_MAX));
    CHECK(volume_gain(0) == 0 && volume_gain(2) == 1 && volume_gain(4) == 2);
    printf("Selftest passed: %d certified layouts, daily, marks, flood, chords, loss, timer, "
           "records, bounds, controller, demo and cues.\n",
           certified);
    return 0;
}
static bool screenshot(App *a, const char *dir, const char *name, int w, int h) {
    char path[4096];
    if (snprintf(path, sizeof path, "%s/%s.png", dir, name) >= (int)sizeof path)
        return false;
    cairo_surface_t *s = cairo_image_surface_create(CAIRO_FORMAT_ARGB32, w, h);
    cairo_t *c = cairo_create(s);
    draw(a, c, w, h);
    cairo_destroy(c);
    bool ok = cairo_surface_write_to_png(s, path) == CAIRO_STATUS_SUCCESS;
    cairo_surface_destroy(s);
    return ok;
}
int render_test(const char *dir) {
    if (mkdir(dir, 0755) && errno != EEXIST)
        return 1;
    App a;
    defaults(&a);
    art_init();
    bool ok = screenshot(&a, dir, "title", 900, 500);
    start(&a, INLET, 91, 0);
    open_cell(&a);
    int tagged = 0;
    for (int i = 0; i < 81; i++)
        if (a.j.board.clues[i] == 9 && tagged < 3) {
            mark(&a.j.board, i);
            tagged++;
        }
    for (int i = 0; i < 81; i++)
        if (a.j.board.cover[i] == WATER) {
            mark(&a.j.board, i);
            mark(&a.j.board, i);
            break;
        }
    tick(&a, 37);
    ok &= screenshot(&a, dir, "inlet", 900, 500);
    start(&a, STRAIT, 33, 0);
    open_cell(&a);
    tick(&a, 14);
    ok &= screenshot(&a, dir, "strait", 720, 432);
    int hit = 0;
    while (a.j.board.clues[hit] != 9)
        hit++;
    a.j.cursor = hit;
    open_cell(&a);
    tick(&a, .32);
    ok &= screenshot(&a, dir, "strike", 900, 500);
    start(&a, INLET, 91, 0);
    open_cell(&a);
    for (int i = 0; i < 81 && a.j.board.phase == ACTIVE; i++) {
        if (a.j.board.clues[i] != 9 && a.j.board.cover[i] != OPEN) {
            tick(&a, 2.4);
            a.j.cursor = i;
            open_cell(&a);
        }
    }
    tick(&a, 1);
    ok &= screenshot(&a, dir, "complete", 900, 500);
    art_close();
    return ok ? 0 : 1;
}

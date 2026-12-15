#include "survey.h"
#include "pad.h"
#include "kilix_state.h"
#include "kitty_terminal_session.h"
#include <errno.h>
#include <math.h>
#include <poll.h>
#include <signal.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>
#include <unistd.h>

static volatile sig_atomic_t stopping;
static void stop(int sig) {
    (void)sig;
    stopping = 1;
}
static double monotonic(void) {
    struct timespec t;
    clock_gettime(CLOCK_MONOTONIC, &t);
    return t.tv_sec + t.tv_nsec * 1e-9;
}
static bool valid_journal(const Journal *j) {
    if (j->version != 1 || j->preset < 0 || j->preset > PERSONAL || (unsigned)j->logic > 1 ||
        (unsigned)j->transport > 1 || (unsigned)j->volume > 4 ||
        !valid_size(j->cw, j->ch, j->cm) || (unsigned)j->mode > DAILY ||
        (unsigned)j->run_logic > 1 || (unsigned)j->ms > 86400000)
        return false;
    for (int i = 0; i < 32; i++)
        if ((unsigned)j->records[i].ms > 86400000)
            return false;
    const Board *b = &j->board;
    if (!b->w)
        return true;
    if (!valid_size(b->w, b->h, b->mines) || (unsigned)b->phase > SUNK ||
        (unsigned)j->cursor >= (unsigned)(b->w * b->h))
        return false;
    int opened = 0, mines = 0;
    for (int i = 0; i < b->w * b->h; i++) {
        if (b->cover[i] > OPEN || b->clues[i] > 9 || (b->cover[i] == OPEN && b->clues[i] == 9))
            return false;
        opened += b->cover[i] == OPEN;
        mines += b->clues[i] == 9;
    }
    return opened == b->opened && mines == (b->phase == READY ? 0 : b->mines);
}
static void event(App *a, kittyts_session *term, const kittyin_event *ev, int w, int h) {
    if (ev->kind == KITTYIN_EVENT_KEY) {
        const kittykb_event *k = &ev->data.key;
        if (k->action == KITTYKB_ACTION_RELEASE)
            return;
        uint32_t code = k->text_length == 1 ? k->text[0] : k->key;
        if (kittyts_is_interrupt(k)) return;
        if (k->action == KITTYKB_ACTION_REPEAT &&
            (code == 'f' || code == ' ' || code == KITTYKB_KEY_ENTER ||
             code == KITTYKB_KEY_ESCAPE || code == 27))
            return;
        key(a, code);
    } else if (ev->kind == KITTYIN_EVENT_MOUSE) {
        const kittyin_mouse_event *m = &ev->data.mouse;
        if (m->action != KITTYIN_MOUSE_PRESS && m->action != KITTYIN_MOUSE_MOVE)
            return;
        double x = m->x, y = m->y;
        if (!m->pixel_coordinates) {
            x = (x + .5) * kittyts_cell_width(term);
            y = (y + .5) * kittyts_cell_height(term);
        }
        double scale = fmin(w / 900., h / 500.);
        x = (x - kittyts_origin_x(term) - (w - 900 * scale) / 2) / scale;
        y = (y - kittyts_origin_y(term) - (h - 500 * scale) / 2) / scale;
        if (x >= 0 && x < 900 && y >= 0 && y < 500)
            mouse(a, x, y, m->action == KITTYIN_MOUSE_PRESS ? m->button : 0);
    } else if (ev->kind == KITTYIN_EVENT_FOCUS && !ev->data.focus.focused &&
               a->screen == PLAY && a->j.board.phase <= ACTIVE)
        key(a, 'p');
}
static bool frame(App *a, kittyts_session *term, int w, int h) {
    cairo_surface_t *s = cairo_image_surface_create(CAIRO_FORMAT_ARGB32, w, h);
    cairo_t *c = cairo_create(s);
    draw(a, c, w, h);
    cairo_destroy(c);
    cairo_surface_flush(s);
    uint8_t *buf = cairo_image_surface_get_data(s);
    if (!buf) {
        cairo_surface_destroy(s);
        return false;
    }
    for (int y = 0; y < h; y++)
        for (int x = 0; x < w; x++) {
            uint8_t *p = buf + 4 * (y * w + x);
            uint32_t rgb;
            memcpy(&rgb, p, 4);
            p[0] = rgb >> 16;
            p[1] = rgb >> 8;
            p[2] = rgb;
            p[3] = 255;
        }
    bool ok = kittyts_present(term, buf, w, h) && !kittyts_failed(term);
    cairo_surface_destroy(s);
    return ok;
}
static int run(uint32_t entropy) {
    App a;
    defaults(&a);
    a.entropy = entropy;
    kilixstate_store store = {0};
    kilixstate_options opt;
    kilixstate_options_init(&opt);
    opt.app_id = "kilix-minesweeper";
    opt.filename = "journal-v1";
    bool storing = kilixstate_store_init(&store, &opt) == KILIXSTATE_OK;
    if (storing) {
        Journal j;
        size_t n;
        if (kilixstate_load(&store, &j, sizeof j, &n) == KILIXSTATE_OK && n == sizeof j &&
            valid_journal(&j))
            a.j = j;
    }
    kittyts_session term;
    kittyts_options options;
    kittyts_session_init(&term);
    kittyts_options_init(&options);
    options.framebuffer.min_width = 64;
    options.framebuffer.min_height = 48;
    options.framebuffer.max_width = 1440;
    options.framebuffer.max_height = 900;
    if (a.j.transport)
        options.framebuffer.transport = KITTYFB_TRANSPORT_INLINE;
    options.mouse_tracking = KITTYIN_MOUSE_TRACKING_MOTION;
    options.focus_events = true;
    signal(SIGINT, stop);
    signal(SIGTERM, stop);
    signal(SIGHUP, stop);
    /* A terminal that is still opening its tab can answer the graphics
     * probe late: wait longer, then probe once more, so a late reply
     * still counts instead of ending the game before it starts. */
    options.framebuffer.probe_timeout_ms = 3000;
    if (kittyts_start(&term, 0, 1, &options) != 0 &&
        (errno != ENOTSUP || kittyts_start(&term, 0, 1, &options) != 0)) {
        perror("Kilix Minesweeper needs a Kitty graphics terminal");
        kilixstate_store_close(&store);
        return 1;
    }
    kittyin_gamepads pads;
    kittyin_action_map bindings;
    kittyin_gamepads_init(&pads);
    pad_bind(&bindings);
    art_init();
    audio_init();
    bool redraw = true, ok = true, save_error = !storing;
    double last = monotonic(), last_save = 0;
    while (!stopping && !a.quit && ok) {
        int w = kittyts_width(&term), h = kittyts_height(&term);
        redraw |= kittyts_check_resize(&term, &w, &h);
        w = kittyts_width(&term);
        h = kittyts_height(&term);
        double now = monotonic();
        enum Screen old = a.screen;
        int seconds = a.j.ms / 1000, demo_second = (int)a.idle;
        double dt = now - last, previous = a.time;
        tick(&a, dt);
        last = now;
        redraw |= old != a.screen || seconds != a.j.ms / 1000 ||
                  (a.screen == DEMO && demo_second != (int)a.idle) ||
                  previous - a.burst < .85 || previous - a.transition < .23;
        if (kittyts_read_input(&term) < 0) {
            ok = false;
            break;
        }
        kittyin_event ev;
        while (kittyts_next_event(&term, &ev)) {
            event(&a, &term, &ev, w, h);
            redraw = true;
        }
        kittyin_gamepads_poll(&pads, (int64_t)(now * 1000));
        kittyin_gamepad_event pad;
        while (kittyin_gamepads_next(&pads, &pad))
            redraw |= pad_event(&a, &bindings, &pad);
        redraw |= pad_repeat(&a, &bindings, (uint32_t)fmin(dt * 1000, 1000));
        if (a.cue) {
            audio_play(a.cue, a.j.volume);
            a.cue = 0;
        }
        if (redraw && !a.quit) {
            ok = frame(&a, &term, w, h);
            redraw = false;
        }
        if (storing && (a.dirty || (a.screen == PLAY && now - last_save >= 5))) {
            save_error = kilixstate_save(&store, &a.j, sizeof a.j) != KILIXSTATE_OK;
            last_save = now;
            a.dirty = false;
        }
        struct pollfd fd = {0, POLLIN, 0};
        poll(&fd, 1, 40);
        if (fd.revents & (POLLHUP | POLLERR | POLLNVAL))
            break;
    }
    kittyin_gamepads_close(&pads);
    kittyts_stop(&term);
    audio_close();
    art_close();
    if (storing)
        save_error = kilixstate_save(&store, &a.j, sizeof a.j) != KILIXSTATE_OK;
    kilixstate_store_close(&store);
    if (!ok)
        fprintf(stderr, "Kilix Minesweeper: the terminal stopped accepting "
                        "frames or input, so the game closed.\n");
    if (save_error)
        fprintf(stderr, "Could not save survey journal.\n");
    return ok && !save_error ? 0 : 1;
}
int main(int argc, char **argv) {
    if (argc == 1)
        return run((uint32_t)time(NULL) ^ (uint32_t)getpid());
    if (argc == 3 && !strcmp(argv[1], "--seed")) {
        char *end;
        errno = 0;
        unsigned long seed = strtoul(argv[2], &end, 10);
        if (argv[2][0] >= '0' && argv[2][0] <= '9' && !*end && !errno && seed <= UINT32_MAX)
            return run((uint32_t)seed);
    }
    if (argc == 2 && !strcmp(argv[1], "--selftest"))
        return selftest();
    if (argc == 3 && !strcmp(argv[1], "--render-test"))
        return render_test(argv[2]);
    if (argc == 3 && !strcmp(argv[1], "--sound-render"))
        return sound_render(argv[2]);
    if (argc == 2 && !strcmp(argv[1], "--version")) {
        puts("Kilix Minesweeper 1.0");
        return 0;
    }
    bool help = argc == 2 && !strcmp(argv[1], "--help");
    fprintf(help ? stdout : stderr, "Usage: kilix-minesweeper [--seed N | --selftest | "
                                    "--render-test DIR | --sound-render DIR | --version | --help]\n");
    return help ? 0 : 2;
}

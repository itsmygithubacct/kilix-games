/* tictactoe-gfx entry point: the Kitty-graphics host, the computer-move
 * worker thread, input decoding, damage-tracked presentation and the CLI.
 * The headless checks live in tests.c. */
#include "gfx.h"
#include "kilix_game_kit.h"
#include "kitty_input_posix.h"

#include <errno.h>
#include <pthread.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <strings.h>
#include <time.h>
#include <unistd.h>

bool neural_ready(void);   /* src/engine.c */

/* ---------- the computer-move worker ---------- */

typedef struct {
    pthread_t thread;
    pthread_mutex_t lock;
    Pos pos;
    int level;
    uint32_t seed;
    volatile int cancel;
    int result;
    bool running, done;
} Worker;

static Worker worker = { .lock = PTHREAD_MUTEX_INITIALIZER };

static void *worker_main(void *arg)
{
    (void)arg;
    int cell = ai_choose(&worker.pos, worker.level, worker.seed, &worker.cancel);
    pthread_mutex_lock(&worker.lock);
    worker.result = cell;
    worker.done = true;
    pthread_mutex_unlock(&worker.lock);
    return NULL;
}

static void worker_join(void)
{
    if (!worker.running) return;
    worker.cancel = 1;
    pthread_join(worker.thread, NULL);
    worker.running = false;
    worker.done = false;
}

static void ai_request_thread(App *a, const Pos *p, int level, uint32_t seed)
{
    worker_join();
    worker.pos = *p;
    worker.level = level;
    worker.seed = seed;
    worker.cancel = 0;
    worker.done = false;
    if (pthread_create(&worker.thread, NULL, worker_main, NULL) != 0) {
        /* no thread: think on this one instead */
        app_ai_done(a, ai_choose(p, level, seed, NULL));
        return;
    }
    worker.running = true;
}

static void ai_cancel_thread(App *a)
{
    (void)a;
    worker_join();
}

static void worker_poll(App *a)
{
    if (!worker.running) return;
    pthread_mutex_lock(&worker.lock);
    bool done = worker.done;
    int cell = worker.result;
    pthread_mutex_unlock(&worker.lock);
    if (!done) return;
    pthread_join(worker.thread, NULL);
    worker.running = false;
    worker.done = false;
    app_ai_done(a, cell);
}

/* ---------- sound hook ---------- */

static void play_sound(App *a, int cue, float gain, float pitch, float pan)
{
    (void)a;
    audio_play(cue, gain, pitch, pan);
}

/* ---------- interactive host ---------- */

typedef struct {
    App app;
    Art art;
    sr_canvas canvas;
    uint32_t *prev;          /* last presented frame, for damage */
    uint8_t *rgba;
    int w, h;
    bool dirty;              /* something changed since the last frame */
    bool have_prev;
    double since_frame;
    double save_timer;
    kittyin_gamepads pads;
    PadDirections pad;
    double pad_repeat;
    bool pads_ok;
    Settings applied;        /* volumes last pushed to the mixer */
    int last_screen;
} Host;

static bool host_alloc(Host *H, int w, int h)
{
    if (H->canvas.px && H->w == w && H->h == h) return true;
    sr_canvas_free(&H->canvas);
    free(H->prev);
    free(H->rgba);
    H->prev = NULL;
    H->rgba = NULL;
    if (!sr_canvas_init(&H->canvas, w, h)) return false;
    H->prev = calloc((size_t)w * (size_t)h, sizeof *H->prev);
    H->rgba = malloc((size_t)w * (size_t)h * 4);
    if (!H->prev || !H->rgba) return false;
    H->w = w;
    H->h = h;
    H->have_prev = false;
    H->dirty = true;
    app_resize(&H->app, w, h);
    return true;
}

static void emit(Host *H, int type, int x, int y, int value)
{
    AppInput in = { type, x, y, value };
    app_input(&H->app, &in);
    H->dirty = true;
}

static void on_key(Host *H, const kittykb_event *k)
{
    bool press = k->action == KITTYKB_ACTION_PRESS;
    bool repeat = k->action == KITTYKB_ACTION_REPEAT;
    if (!press && !repeat) return;
    if (kittyts_is_interrupt(k)) return;
    uint32_t key = k->key;
    if (key >= 'A' && key <= 'Z') key = key - 'A' + 'a';
    switch (key) {
    case KITTYKB_KEY_UP: case KITTYKB_KEY_KP_UP: case 'w': emit(H, IN_UP, 0, 0, 0); return;
    case KITTYKB_KEY_DOWN: case KITTYKB_KEY_KP_DOWN: case 's': emit(H, IN_DOWN, 0, 0, 0); return;
    case KITTYKB_KEY_LEFT: case KITTYKB_KEY_KP_LEFT: case 'a': emit(H, IN_LEFT, 0, 0, 0); return;
    case KITTYKB_KEY_RIGHT: case KITTYKB_KEY_KP_RIGHT: case 'd': emit(H, IN_RIGHT, 0, 0, 0); return;
    default: break;
    }
    if (!press) return;   /* only movement repeats */
    switch (key) {
    case KITTYKB_KEY_ENTER: case KITTYKB_KEY_KP_ENTER: case ' ': emit(H, IN_OK, 0, 0, 0); return;
    case KITTYKB_KEY_ESCAPE: emit(H, IN_BACK, 0, 0, 0); return;
    case 'p': emit(H, IN_PAUSE, 0, 0, 0); return;
    case 'u': case KITTYKB_KEY_BACKSPACE: emit(H, IN_UNDO, 0, 0, 0); return;
    case 'h': case '?': emit(H, IN_HINT, 0, 0, 0); return;
    case 'v': case KITTYKB_KEY_TAB: emit(H, IN_VIEW, 0, 0, 0); return;
    case ']': emit(H, IN_NEXT, 0, 0, 0); return;
    case '[': emit(H, IN_PREV, 0, 0, 0); return;
    default: break;
    }
    if (key >= '1' && key <= '9') emit(H, IN_DIGIT, 0, 0, (int)(key - '0'));
    else if (key >= KITTYKB_KEY_KP_1 && key <= KITTYKB_KEY_KP_9)
        emit(H, IN_DIGIT, 0, 0, (int)(key - KITTYKB_KEY_KP_1) + 1);
}

static void on_mouse(Host *H, kilix_game_host *host, const kittyin_mouse_event *m)
{
    kittyts_session *t = kilix_game_host_terminal(host);
    int x = m->x, y = m->y;
    if (!m->pixel_coordinates) {
        x = x * kittyts_cell_width(t) + kittyts_cell_width(t) / 2;
        y = y * kittyts_cell_height(t) + kittyts_cell_height(t) / 2;
    }
    x -= kittyts_origin_x(t);
    y -= kittyts_origin_y(t);
    switch (m->action) {
    case KITTYIN_MOUSE_MOVE: emit(H, IN_MOUSE_MOVE, x, y, 0); break;
    case KITTYIN_MOUSE_PRESS:
        if (m->button == 1) {
            emit(H, IN_MOUSE_MOVE, x, y, 0);
            emit(H, IN_MOUSE_DOWN, x, y, 0);
        } else if (m->button == 3) {
            emit(H, IN_BACK, x, y, 0);
        }
        break;
    case KITTYIN_MOUSE_WHEEL:
        if (m->wheel_y) emit(H, IN_WHEEL, x, y, m->wheel_y);
        break;
    default: break;
    }
}

static void cb_event(kilix_game_host *host, void *user, const kittyin_event *e)
{
    Host *H = user;
    if (e->kind == KITTYIN_EVENT_KEY) on_key(H, &e->data.key);
    else if (e->kind == KITTYIN_EVENT_MOUSE) on_mouse(H, host, &e->data.mouse);
    if (H->app.quit) kilix_game_host_request_stop(host);
}

int gfx_pad_direction(PadDirections *pad, const kittyin_gamepad_event *e)
{
    if (e->kind == KITTYIN_GAMEPAD_DISCONNECTED) {
        for (int axis = 0; axis < 2; axis++)
            if (pad->owner[axis] == e->gamepad) pad->held[axis] = IN_NONE;
        return IN_NONE;
    }
    if (e->initial || e->kind != KITTYIN_GAMEPAD_AXIS) return IN_NONE;
    int axis;
    if (e->control == 0 || e->control == 6) axis = 0;
    else if (e->control == 1 || e->control == 7) axis = 1;
    else return IN_NONE;

    int key = IN_NONE;
    if (e->value < -16000) key = axis ? IN_UP : IN_LEFT;
    if (e->value > 16000) key = axis ? IN_DOWN : IN_RIGHT;
    if (!key && e->gamepad != pad->owner[axis]) return IN_NONE;
    pad->owner[axis] = e->gamepad;
    if (pad->held[axis] == key) return IN_NONE;
    pad->held[axis] = key;
    return key;
}

static void poll_pads(Host *H, double dt)
{
    if (!H->pads_ok) return;
    kittyin_gamepads_poll(&H->pads, kilix_game_monotonic_ns() / 1000000);
    kittyin_gamepad_event e;
    while (kittyin_gamepads_next(&H->pads, &e)) {
        if (e.kind == KITTYIN_GAMEPAD_BUTTON && e.value && !e.initial) {
            static const int map[8] = { IN_OK, IN_BACK, IN_UNDO, IN_HINT, IN_PREV, IN_NEXT, IN_VIEW, IN_PAUSE };
            if (e.control < 8) emit(H, map[e.control], 0, 0, 0);
        } else {
            int key = gfx_pad_direction(&H->pad, &e);
            if (key) {
                emit(H, key, 0, 0, 0);
                H->pad_repeat = 0.40;
            }
        }
    }
    if (H->pad.held[0] || H->pad.held[1]) {
        H->pad_repeat -= dt;
        if (H->pad_repeat <= 0) {
            H->pad_repeat = 0.13;
            for (int axis = 0; axis < 2; axis++)
                if (H->pad.held[axis]) emit(H, H->pad.held[axis], 0, 0, 0);
        }
    }
}

static void save_all(Host *H)
{
    if (H->app.settings_dirty) save_settings(&H->app.set);
    if (H->app.stats_dirty) save_stats(&H->app.stats);
    H->app.settings_dirty = H->app.stats_dirty = false;
}

static bool cb_start(kilix_game_host *host, void *user)
{
    Host *H = user;
    kittyts_session *t = kilix_game_host_terminal(host);
    if (!host_alloc(H, kittyts_width(t), kittyts_height(t))) return false;
    kittyin_gamepads_init(&H->pads);
    H->pads_ok = true;
    audio_apply_volumes(&H->app.set);
    H->applied = H->app.set;
    audio_music(true);
    H->last_screen = -1;
    return true;
}

static bool cb_step(kilix_game_host *host, void *user, double dt)
{
    Host *H = user;
    poll_pads(H, dt);
    worker_poll(&H->app);
    app_update(&H->app, dt);
    audio_update((float)dt);
    if (memcmp(&H->applied, &H->app.set, sizeof H->applied) != 0) {
        audio_apply_volumes(&H->app.set);
        if (H->app.set.music > 0 && H->app.set.master > 0) audio_music(true);
        H->applied = H->app.set;
    }
    if (H->app.screen != H->last_screen) {
        H->last_screen = H->app.screen;
        H->dirty = true;
    }
    /* write settings/stats a moment after they settle */
    if (H->app.settings_dirty || H->app.stats_dirty) {
        H->save_timer += dt;
        if (H->save_timer > 1.0) {
            save_all(H);
            H->save_timer = 0;
        }
    }
    if (H->app.quit) kilix_game_host_request_stop(host);
    return true;
}

/* Rectangles of 32x32 tiles that differ from the last frame. */
#define TILE 32

size_t gfx_damage(const uint32_t *cur, const uint32_t *old, int w, int h,
                  kittyfb_rect *rects, bool *full)
{
    size_t n = 0;
    *full = !old;
    if (*full) return 0;
    size_t changed_tiles = 0, tiles = 0;
    for (int ty = 0; ty < h; ty += TILE) {
        int run_start = -1;
        int th = ty + TILE < h ? TILE : h - ty;
        /* Visit one empty tile after the last column to flush a run
         * even when the right edge cuts through a tile. */
        for (int tx = 0; tx < w + TILE; tx += TILE) {
            bool diff = false;
            if (tx < w) {
                tiles++;
                int tw = tx + TILE < w ? TILE : w - tx;
                for (int y = ty; y < ty + th && !diff; y++)
                    diff = memcmp(cur + y * w + tx, old + y * w + tx, (size_t)tw * 4) != 0;
                if (diff) changed_tiles++;
            }
            if (diff && run_start < 0) run_start = tx;
            if (!diff && run_start >= 0) {
                /* Too many separate frame edits can keep the terminal in
                 * a synchronized update across a resize. Let the threaded
                 * presenter send one complete frame in that case. */
                if (n == GFX_DAMAGE_MAX_RECTS) {
                    *full = true;
                    return 0;
                }
                rects[n++] = (kittyfb_rect){run_start, ty, tx < w ? tx : w, ty + th};
                run_start = -1;
            }
        }
    }
    if (changed_tiles * 2 > tiles) *full = true;
    return n;
}

static bool cb_render(kilix_game_host *host, void *user, double alpha)
{
    (void)alpha;
    Host *H = user;
    kittyts_session *t = kilix_game_host_terminal(host);
    int w, h;
    if (kittyts_check_resize(t, &w, &h)) {
        if (!host_alloc(H, w, h)) return false;
    }
    static int64_t last_ns;
    int64_t now = kilix_game_monotonic_ns();
    double since = (double)(now - last_ns) / 1e9;
    bool animating = app_animating(&H->app);
    bool ambient = H->app.set.particles != FX_OFF;
    double interval = animating ? 1.0 / 50.0 : ambient ? 1.0 / 24.0 : 1.0;
    if (!H->dirty && since < interval) return true;
    if (H->dirty && since < 1.0 / 60.0) return true;
    last_ns = now;
    H->dirty = false;
    draw_frame(&H->canvas, &H->app, &H->art);
    kittyfb_rect rects[GFX_DAMAGE_MAX_RECTS];
    bool full;
    size_t n = gfx_damage(H->canvas.px, H->have_prev ? H->prev : NULL,
                          H->w, H->h, rects, &full);
    if (!full && n == 0) return true;
    if (!sr_pack_rgba(&H->canvas, H->rgba, (size_t)H->w * (size_t)H->h * 4)) return false;
    if (full) kittyts_present(t, H->rgba, H->w, H->h);
    else kittyts_present_damage(t, H->rgba, H->w, H->h, rects, n);
    memcpy(H->prev, H->canvas.px, (size_t)H->w * (size_t)H->h * 4);
    H->have_prev = true;
    return true;
}

static void cb_stop(kilix_game_host *host, void *user)
{
    (void)host;
    Host *H = user;
    worker_join();
    H->app.ai.busy = false;
    H->app.settings_dirty = H->app.stats_dirty = true;
    save_all(H);
    save_match(&H->app);
    if (H->pads_ok) kittyin_gamepads_close(&H->pads);
}

/* ---------- options ---------- */

static int parse_named(const char *v, const char *const *names, int n)
{
    if (!v) return -1;
    for (int i = 0; i < n; i++)
        if (!strcasecmp(v, names[i])) return i;
    return -1;
}

static void usage(void)
{
    puts("tictactoe-gfx " GFX_VERSION " - tic-tac-toe and four relatives, drawn with Kitty graphics\n"
         "\nusage: tictactoe-gfx [--game G] [--mode M] [--opponent O] [--opponent2 O] [--you Y]\n"
         "  --game      classic | ultimate | squares | gravity | five\n"
         "  --mode      cpu | hotseat | watch\n"
         "  --opponent  sprout | wren | fennel | basalt | vesper  (watch: the left side)\n"
         "  --opponent2 the right side in watch mode\n"
         "  --you       x | o | alternate\n"
         "  Any of these starts that match straight away; the setup is remembered.\n"
         "\nchecks:\n"
         "  --rules-test          rules of every variant, menus, saves\n"
         "  --ai-test             opponent strength, wins and blocks; VESPER never loses CLASSIC\n"
         "  --selftest [SEED]     deterministic headless matches; prints a digest\n"
         "  --render-test DIR     every screen as PPM images in DIR\n"
         "  --asset-check         art and sound bank are installed and complete\n"
         "  --version, --help\n"
         "\nNeeds a terminal with the Kitty graphics protocol (Kilix, Kitty, ...).\n"
         "Data: $XDG_DATA_HOME/tictactoe-gfx/  Assets: $TICTACTOE_GFX_ASSETS overrides.");
}

int tests_rules(void);
int tests_ai(void);
int tests_selftest(uint32_t seed);
int tests_render(const char *dir, const char *asset_root);
int tests_bench(const char *asset_root, int w, int h);
bool audio_check_bank(const char *root, char *err, size_t err_len);

static void asset_root(char *out, size_t n)
{
    if (!kilix_game_data_root_from_executable("TICTACTOE_GFX_ASSETS", "assets",
                                              "../share/tictactoe-gfx/assets", out, n))
        snprintf(out, n, "assets");
}

static int asset_check(void)
{
    char root[1024], err[512];
    asset_root(root, sizeof root);
    Art art;
    bool ok = art_load(&art, root, err, sizeof err);
    printf("art: %d loaded, %d missing%s%s\n", art.loaded, art.missing, ok ? "" : " - ", ok ? "" : err);
    art_free(&art);
    bool snd = audio_check_bank(root, err, sizeof err);
    printf("sound: %s%s%s\n", snd ? "complete" : "INCOMPLETE", snd ? "" : " - ", snd ? "" : err);
    printf("assets: %s\n", root);
    return ok && snd ? 0 : 1;
}

int main(int argc, char **argv)
{
    static const char *const games[] = { "classic", "ultimate", "squares", "gravity", "five" };
    static const char *const modes[] = { "cpu", "hotseat", "watch" };
    static const char *const opps[] = { "sprout", "wren", "fennel", "basalt", "vesper" };
    static const char *const yous[] = { "x", "o", "alternate" };
    rules_init();
    if (argc >= 2) {
        const char *a1 = argv[1];
        if (!strcmp(a1, "--help") || !strcmp(a1, "-h")) { usage(); return 0; }
        if (!strcmp(a1, "--version")) { puts("tictactoe-gfx " GFX_VERSION); return 0; }
        if (!strcmp(a1, "--rules-test")) return tests_rules();
        if (!strcmp(a1, "--ai-test")) return tests_ai();
        if (!strcmp(a1, "--selftest")) {
            char *end = NULL;
            unsigned long seed = argc > 2 ? strtoul(argv[2], &end, 10) : 1337ul;
            if (argc > 3 || (argc > 2 && (!end || *end))) {
                fprintf(stderr, "tictactoe-gfx: --selftest takes one number\n");
                return 2;
            }
            return tests_selftest((uint32_t)seed);
        }
        if (!strcmp(a1, "--render-test")) {
            if (argc != 3) {
                fprintf(stderr, "tictactoe-gfx: --render-test needs a directory\n");
                return 2;
            }
            char root[1024];
            asset_root(root, sizeof root);
            return tests_render(argv[2], root);
        }
        if (!strcmp(a1, "--asset-check")) return asset_check();
        if (!strcmp(a1, "--bench")) {
            char root[1024];
            asset_root(root, sizeof root);
            return tests_bench(root, 1280, 800);
        }
    }

    int cli[5] = { -1, -1, -1, -1, -1 };
    for (int i = 1; i < argc; i += 2) {
        const char *v = i + 1 < argc ? argv[i + 1] : NULL;
        int slot = -1, parsed = -1;
        if (!strcmp(argv[i], "--game")) slot = 0, parsed = parse_named(v, games, VAR_COUNT);
        else if (!strcmp(argv[i], "--mode")) slot = 1, parsed = parse_named(v, modes, MODE_COUNT);
        else if (!strcmp(argv[i], "--opponent")) slot = 2, parsed = parse_named(v, opps, OPP_COUNT);
        else if (!strcmp(argv[i], "--opponent2")) slot = 3, parsed = parse_named(v, opps, OPP_COUNT);
        else if (!strcmp(argv[i], "--you")) slot = 4, parsed = parse_named(v, yous, YOU_COUNT);
        if (slot < 0 || parsed < 0) {
            fprintf(stderr, "tictactoe-gfx: bad option '%s %s' (see --help)\n", argv[i], v ? v : "");
            return 2;
        }
        cli[slot] = parsed;
    }

    if (!isatty(STDIN_FILENO) || !isatty(STDOUT_FILENO)) {
        fprintf(stderr, "tictactoe-gfx: needs an interactive terminal with Kitty graphics (see --help)\n");
        return 1;
    }

    static Host H;
    memset(&H, 0, sizeof H);
    char root[1024], err[512];
    asset_root(root, sizeof root);
    if (!art_load(&H.art, root, err, sizeof err))
        fprintf(stderr, "tictactoe-gfx: %d art file(s) missing (%s); drawing stand-ins.\n"
                        "  Point TICTACTOE_GFX_ASSETS at an install's assets directory.\n",
                H.art.missing, err);
    if (!audio_start(root, err, sizeof err) || !audio_bank_complete())
        if (err[0]) fprintf(stderr, "tictactoe-gfx: sound: %s\n", err);
    (void)neural_ready();

    App *a = &H.app;
    app_init(a, (uint32_t)time(NULL) ^ (uint32_t)getpid() * 2654435761u, false);
    a->ai_request = ai_request_thread;
    a->ai_cancel = ai_cancel_thread;
    a->sound = play_sound;
    Settings saved = a->set;
    if (load_settings(&saved)) a->set = saved;
    (void)load_stats(&a->stats);
    (void)load_match(a);
    bool direct = false;
    if (cli[0] >= 0) a->set.variant = cli[0], direct = true;
    if (cli[1] >= 0) a->set.mode = cli[1], direct = true;
    if (cli[2] >= 0) a->set.opponent = cli[2], direct = true;
    if (cli[3] >= 0) a->set.opponent2 = cli[3], direct = true;
    if (cli[4] >= 0) a->set.you = cli[4], direct = true;
    if (direct) app_start_match(a);

    kilix_game_host_options o;
    kilix_game_host_options_init(&o);
    kittyts_options_init(&o.terminal);
    /* A 640 by 400 window loses partial cells and the prompt row. */
    o.terminal.framebuffer.min_width = 600;
    o.terminal.framebuffer.min_height = 360;
    o.terminal.framebuffer.max_width = 1600;
    o.terminal.framebuffer.max_height = 1000;
    o.terminal.mouse_tracking = KITTYIN_MOUSE_TRACKING_MOTION;
    o.terminal.pixel_mouse = true;
    /* A terminal that is still opening its tab can answer the graphics
     * probe late: wait longer, then start once more, so a late reply
     * still counts instead of ending the game before it starts. */
    o.terminal.framebuffer.probe_timeout_ms = 3000;
    o.install_signals = true;
    o.clock.step_ns = KILIX_GAME_NANOSECONDS_PER_SECOND / 60;
    o.idle_sleep_ns = 4000000;
    kilix_game_host_callbacks cb = { cb_start, cb_event, cb_step, cb_render, cb_stop };
    kilix_game_host host;
    int rc = kilix_game_host_run(&host, &o, &cb, &H);
    if (rc != EXIT_SUCCESS && host.terminal_errno == ENOTSUP &&
        host.suspension_count == 0)
        rc = kilix_game_host_run(&host, &o, &cb, &H);
    audio_stop();
    if (host.terminal_errno) {
        fprintf(stderr, "tictactoe-gfx: cannot start the terminal: %s\n"
                        "  This edition needs the Kitty graphics protocol (Kilix, Kitty).\n"
                        "  The text edition, tictactoe-tui, runs in any terminal.\n",
                host.terminal_errno == ENOTSUP ? "no Kitty graphics support" : strerror(host.terminal_errno));
        rc = 1;
    }
    art_free(&H.art);
    sr_canvas_free(&H.canvas);
    free(H.prev);
    free(H.rgba);
    return rc;
}

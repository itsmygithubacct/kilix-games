/* Entry point: terminal setup, the fixed-timestep loop, and the headless
 * modes (tests and render fixtures). */
#define _XOPEN_SOURCE 700              /* nftw(), for scratch-storage cleanup */
#include "kitty_brokeout.h"
#include <ftw.h>
#include <sys/stat.h>
#include <errno.h>
#include <limits.h>
#include <math.h>
#include <signal.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>
#include <unistd.h>

#define VERSION "1.0.0"

static void on_signal(int sig)
{
    (void)sig;
    term_emergency_restore();
    _exit(1);
}

static bool event_matches_letter(const kittykb_event *event, char lower)
{
    char upper = (char)(lower - 'a' + 'A');
    return kittykb_event_matches_key(event, (uint32_t)(unsigned char)lower) ||
           kittykb_event_matches_key(event, (uint32_t)(unsigned char)upper);
}

static int game_key_from_event(const kittykb_event *event)
{
    static const char letters[] = "acdhmnpqrsw";
    for (size_t i = 0; i < sizeof letters - 1; i++)
        if (event_matches_letter(event, letters[i])) return letters[i];

    switch (event->key) {
    case KITTYKB_KEY_ENTER: return KEY_ENTER;
    case KITTYKB_KEY_BACKSPACE: return KEY_BACKSPACE;
    case KITTYKB_KEY_TAB: return KEY_TAB;
    case KITTYKB_KEY_ESCAPE: return KEY_ESC;
    case KITTYKB_KEY_UP: return KEY_UP;
    case KITTYKB_KEY_DOWN: return KEY_DOWN;
    case KITTYKB_KEY_RIGHT: return KEY_RIGHT;
    case KITTYKB_KEY_LEFT: return KEY_LEFT;
    default:
        return event->key <= (uint32_t)INT_MAX ? (int)event->key : -1;
    }
}

static bool repeatable_key(int key)
{
    return key == KEY_LEFT || key == KEY_RIGHT || key == 'a' || key == 'd' ||
           (G.state != GS_PLAYING && (key == KEY_UP || key == KEY_DOWN));
}

static bool interrupt_event(const kittykb_event *event)
{
    return event->key == 3u ||
           (event_matches_letter(event, 'c') &&
            (event->modifiers & KITTYKB_MOD_CTRL) != 0u);
}

static double now_ms(void)
{
    struct timespec ts;
    clock_gettime(CLOCK_MONOTONIC, &ts);
    return ts.tv_sec * 1000.0 + ts.tv_nsec / 1e6;
}

static void sleep_ms(double ms)
{
    if (ms <= 0) return;
    struct timespec ts = { (time_t)(ms / 1000), (long)(fmod(ms, 1000.0) * 1e6) };
    nanosleep(&ts, NULL);
}

/* ---------- headless render fixtures ---------- */

static const char *render_dir = ".";

static void dump_ppm(const char *name)
{
    char path[1024];
    snprintf(path, sizeof path, "%s/%s", render_dir, name);
    FILE *f = fopen(path, "wb");
    if (!f) return;
    fprintf(f, "P6\n%d %d\n255\n", G.W, G.H);
    const uint8_t *p = render_fb();
    for (int i = 0; i < G.W * G.H; i++)
        fwrite(p + i * 4, 1, 3, f);
    fclose(f);
    printf("wrote %s\n", path);
}

/* mean RGB of the bottom quarter of the frame (paddle, hints; no bricks
   drop in there), for checks that a transition really darkens it */
static double frame_mean(void)
{
    const uint8_t *p = render_fb();
    double sum = 0.0;
    int y0 = G.H * 3 / 4;
    for (int i = y0 * G.W; i < G.W * G.H; i++) sum += p[i * 4] + p[i * 4 + 1] + p[i * 4 + 2];
    return sum / (3.0 * G.W * (G.H - y0));
}

static void play_ticks(int n)
{
    for (int i = 0; i < n; i++) {
        player_tick();
        game_tick();
    }
}

static void render_setup(int w, int h, unsigned seed)
{
    game_init(w, h, seed);
    G.headless = true;
    G.renderTest = true;
    render_init(G.W, G.H);
}

/* Every screen the game draws, at the default size, plus a small and a large
   terminal; `make sentinel` counts the fixtures. */
static int render_test(unsigned seed)
{
    render_setup(1000, 640, seed);

    for (int i = 0; i < 30; i++) game_tick();
    render_frame();
    dump_ppm("render_title.ppm");

    G.settings.mode = MODE_CAMPAIGN;
    game_start_run();
    for (int i = 0; i < 66; i++) game_tick();         /* bricks settle */
    G.launchAngle = 0.48f;
    render_frame();
    dump_ppm("render_ready.ppm");

    G.player = G.controller = PLAYER_NEURAL;
    play_ticks(240);
    game_apply_powerup(PU_LASER);
    game_apply_powerup(PU_WIDE);
    game_apply_powerup(PU_FIRE);
    play_ticks(20);
    render_frame();
    dump_ppm("render_playing.ppm");
    G.state = GS_PAUSED;
    G.pausedFrom = GS_PLAYING;
    G.pauseRow = PAUSE_SETTINGS;
    render_frame();
    dump_ppm("render_paused.ppm");
    G.state = GS_PLAYING;
    G.player = G.controller = PLAYER_YOU;

    game_force_level_clear();
    for (int i = 0; i < 150; i++) game_tick();
    render_frame();
    dump_ppm("render_clear.ppm");

    game_force_gameover();
    for (int i = 0; i < 60; i++) game_tick();
    render_frame();
    dump_ppm("render_gameover.ppm");

    /* menus */
    game_reset_to_title();
    G.state = GS_SETTINGS;
    G.returnState = GS_TITLE;
    G.setRow = SET_DIFFICULTY;
    render_frame();
    dump_ppm("render_settings.ppm");
    G.state = GS_HELP;
    for (int p = 0; p < HELP_PAGES; p++) {
        char name[48];
        G.helpPage = p;
        render_frame();
        snprintf(name, sizeof name, "render_help%d.ppm", p + 1);
        dump_ppm(name);
    }
    G.state = GS_RECORDS;
    G.recordsMode = MODE_ENDLESS;
    /* sample tables: days count from 1970-01-01, here mid-2026 */
    records_insert(&G.records, MODE_ENDLESS, 48210, 9, DIFF_NORMAL, 20612);
    records_insert(&G.records, MODE_ENDLESS, 31775, 6, DIFF_HARD, 20598);
    records_insert(&G.records, MODE_ENDLESS, 22410, 5, DIFF_NORMAL, 20570);
    records_insert(&G.records, MODE_ENDLESS, 12040, 3, DIFF_EASY, 20541);
    records_insert(&G.records, MODE_CAMPAIGN, 96300, 14, DIFF_NORMAL, 20610);
    G.records.games = 42;
    G.records.bricks = 6120;
    G.records.levels = 87;
    G.records.capsules = 311;
    G.records.bestCombo = 23;
    G.records.seconds = 3 * 3600 + 41 * 60;
    G.records.campaignReached = 14;
    render_frame();
    dump_ppm("render_records.ppm");

    /* one level from each zone, a rush wave and the victory screen */
    for (int z = 0; z < CAMPAIGN_ZONES; z++) {
        static const int shown[CAMPAIGN_ZONES] = { 4, 13, 24 };
        char name[48];
        G.settings.mode = MODE_CAMPAIGN;
        G.records.campaignReached = CAMPAIGN_LEVELS;
        G.startZone = z;
        game_start_run();
        G.level = shown[z] - 1;
        game_force_level_clear();
        game_advance_level();
        for (int i = 0; i < 40; i++) game_tick();
        snprintf(name, sizeof name, "render_zone%d.ppm", z + 1);
        render_frame();
        dump_ppm(name);
    }
    G.settings.mode = MODE_RUSH;
    G.player = PLAYER_AUTOPILOT;
    game_start_run();
    play_ticks(300);
    G.rushTime = 14.0f;
    render_frame();
    dump_ppm("render_rush.ppm");
    /* the real way in: clear the last level */
    G.settings.mode = MODE_CAMPAIGN;
    G.player = PLAYER_YOU;
    G.startZone = CAMPAIGN_ZONES - 1;
    game_start_run();
    G.level = CAMPAIGN_LEVELS;
    G.score = 186420;
    game_force_level_clear();
    game_advance_level();
    for (int i = 0; i < 40; i++) game_tick();
    render_frame();
    dump_ppm("render_victory.ppm");
    render_shutdown();
    game_shutdown();

    /* compact and large terminals, and a live resize */
    render_setup(800, 500, seed);
    render_frame();
    dump_ppm("render_small_title.ppm");
    G.settings.mode = MODE_ENDLESS;
    G.player = PLAYER_NEURAL;
    game_start_run();
    play_ticks(400);
    render_frame();
    dump_ppm("render_small_playing.ppm");
    game_resize(1600, 1000);
    render_resize(1600, 1000);
    play_ticks(30);
    render_frame();
    dump_ppm("render_resized.ppm");
    render_shutdown();
    game_shutdown();

    render_setup(1600, 1000, seed);
    render_frame();
    dump_ppm("render_large_title.ppm");
    render_shutdown();
    game_shutdown();

    /* plain backdrops, as AUTO draws them when frames travel inline */
    render_setup(1000, 640, seed);
    G.inlineFrames = true;
    G.settings.mode = MODE_CAMPAIGN;
    G.records.campaignReached = 9;
    G.startZone = 1;
    game_start_run();
    G.player = G.controller = PLAYER_NEURAL;
    play_ticks(200);
    render_frame();
    dump_ppm("render_plain.ppm");
    render_shutdown();
    game_shutdown();

    /* transitions, caught mid-way: the fade through black into a level and
       the pause panel easing up into place */
    render_setup(1000, 640, seed);
    render_show_transitions(true);
    render_frame();                                   /* the title, settled */
    G.settings.mode = MODE_CAMPAIGN;
    game_start_run();
    render_frame();                                   /* the fade starts */
    for (int i = 0; i < 9; i++) game_tick();          /* 0.15 s of 0.45 s */
    render_frame();
    dump_ppm("render_fade.ppm");
    double faded = frame_mean();
    for (int i = 0; i < 60; i++) game_tick();         /* fade over, bricks in */
    render_frame();
    if (!(faded < frame_mean() * 0.8)) {
        fprintf(stderr, "render-test: the fade frame is not darker (%.1f vs %.1f)\n",
                faded, frame_mean());
        render_show_transitions(false);
        render_shutdown();
        game_shutdown();
        return 1;
    }
    G.pausedFrom = G.state;
    G.state = GS_PAUSED;
    G.pauseRow = PAUSE_RESUME;
    render_frame();                                   /* the panel starts */
    for (int i = 0; i < 4; i++) game_tick();          /* 0.07 s of 0.22 s */
    render_frame();
    dump_ppm("render_pause_ease.ppm");
    render_show_transitions(false);
    render_shutdown();
    game_shutdown();
    return 0;
}

/* ---------- selftest ---------- */

static int selftest(unsigned seed, int ticks)
{
    if (ticks <= 0) ticks = 7200;
    game_init(1000, 640, seed);
    G.headless = true;

    int clears = 0;
    int lastLevel = G.level;
    for (int i = 0; i < ticks; i++) {
        game_autopilot_tick();
        game_tick();

        for (int b = 0; b < MAX_BALLS; b++) {
            Ball *ball = &G.balls[b];
            if (!ball->active) continue;
            if (isnan(ball->x) || isnan(ball->y) || isnan(ball->vx) || isnan(ball->vy)) {
                printf("FAIL: NaN ball at tick %d\n", i);
                game_shutdown();
                return 1;
            }
        }
        if (G.level != lastLevel) {
            clears++;
            lastLevel = G.level;
        }
        if (G.score < 0 || G.lives < 0 || G.numBricks < 0 || G.numBricks > MAX_BRICKS) {
            printf("FAIL: invalid state at tick %d score=%d lives=%d bricks=%d\n",
                   i, G.score, G.lives, G.numBricks);
            game_shutdown();
            return 1;
        }
    }

    game_start_run();
    int before = game_remaining_breakable_bricks();
    game_force_level_clear();
    if (before <= 0 || G.state != GS_LEVEL_CLEAR || game_remaining_breakable_bricks() != 0) {
        printf("FAIL: force clear failed before=%d state=%d remaining=%d\n",
               before, G.state, game_remaining_breakable_bricks());
        game_shutdown();
        return 1;
    }

    game_force_gameover();
    if (G.state != GS_GAMEOVER || G.lives != 0) {
        printf("FAIL: force gameover failed state=%d lives=%d\n", G.state, G.lives);
        game_shutdown();
        return 1;
    }

    printf("PASS: seed=%u ticks=%d score=%d level=%d clears=%d state=%d\n",
           seed, ticks, G.score, G.level, clears, G.state);
    game_shutdown();
    return 0;
}

static int sound_test(void)
{
    bool ok = sound_init();
    if (!ok)
        printf("sound-test: no supported audio sink found; game will run silent\n");
    else
        printf("sound-test: playing the sound bank\n");
    static const struct { int id; int ms; } seq[] = {
        { SND_MENU, 140 }, { SND_LAUNCH, 160 }, { SND_PADDLE, 140 }, { SND_BRICK, 140 },
        { SND_METAL, 160 }, { SND_EXPLODE, 700 }, { SND_POWERUP, 350 }, { SND_LASER, 200 },
        { SND_BAD, 450 }, { SND_LIFE, 650 }, { SND_CLEAR, 900 }
    };
    for (size_t i = 0; i < sizeof seq / sizeof seq[0]; i++) {
        sound_play(seq[i].id, 0.6f, 1.0f);
        sleep_ms(seq[i].ms);
    }
    sound_shutdown();
    return 0;
}

/* ---------- the interactive loop ---------- */

static int run_interactive(void)
{
    int w, h;
    if (!term_init(&w, &h)) {
        fprintf(stderr, "kitty-brokeout: needs an interactive kitty-protocol terminal\n");
        fprintf(stderr, "or run --selftest / --render-test.\n");
        return 1;
    }
    /* Restore the terminal on every signal whose default action ends the
       process, not only Ctrl+C and SIGTERM. */
    static const int fatal[] = { SIGINT, SIGQUIT, SIGTERM, SIGHUP, SIGSEGV, SIGBUS,
                                 SIGFPE, SIGABRT };
    for (size_t i = 0; i < sizeof fatal / sizeof fatal[0]; i++) signal(fatal[i], on_signal);
    atexit(term_shutdown);

    game_init(w, h, (uint32_t)time(NULL));
    G.inlineFrames = term_inline_frames();     /* after game_init, which clears G */
    render_init(w, h);
    sound_init();
    sound_set_enabled(G.soundEnabled);
    sound_set_volume((float)G.settings.volume / 10.0f);

    const double frameMs = 1000.0 / 30.0;
    double next = now_ms();
    bool mouseDown = false;
    /* KITTY_BROKEOUT_TRACE=FILE: one line of state per frame, for the pty
       smoke test (tests/pty_smoke.py) and for debugging. */
    FILE *trace = NULL;
    const char *tracePath = getenv("KITTY_BROKEOUT_TRACE");
    if (tracePath && *tracePath) trace = fopen(tracePath, "w");
    long frame = 0;

    while (!G.quit) {
        if (term_read_input() < 0) {
            G.quit = true;
            break;
        }
        int nw, nh;
        if (term_check_resize(&nw, &nh) && nw > 0 && nh > 0) {
            game_resize(nw, nh);
            render_resize(nw, nh);
        }

        int padX = 0, padY = 0;
        unsigned padPressed = 0u, padHeld = 0u;
        term_poll_gamepads(&padX, &padY, &padPressed, &padHeld);
        bool padLeft = padX < -PAD_MOVE_THRESHOLD, padRight = padX > PAD_MOVE_THRESHOLD;
        bool heldInput = term_has_release_events() || padLeft || padRight;
        bool left = term_key_down('a') || term_key_down(KITTYKB_KEY_LEFT) || padLeft;
        bool right = term_key_down('d') || term_key_down(KITTYKB_KEY_RIGHT) || padRight;
        game_set_held_controls(heldInput, left, right);

        TermEvent ev;
        while (term_next_event(&ev)) {
            if (ev.kind == 2) {
                if (ev.action == 4) game_mouse_wheel(ev.wheel);
                else if (ev.action == 1 && ev.button == 1) {
                    mouseDown = true;
                    game_mouse_click(ev.mx, ev.my);
                } else if (ev.action == 2 && (ev.button == 1 || ev.button == 0)) {
                    mouseDown = false;
                    game_mouse_move(ev.mx, ev.my);
                } else if (ev.action == 1 && ev.button == 3 &&
                           (G.state == GS_PLAYING || G.state == GS_BALL_LOST)) {
                    game_handle_key('p');
                } else {
                    game_mouse_move(ev.mx, ev.my);
                }
                continue;
            }
            const kittykb_event *event = &ev.key;
            if (event->action == KITTYKB_ACTION_RELEASE) continue;
            if (interrupt_event(event)) {
                G.quit = true;
                continue;
            }
            int key = game_key_from_event(event);
            if (key < 0 || (event->action == KITTYKB_ACTION_REPEAT && !repeatable_key(key)))
                continue;
            game_handle_key(key);
        }
        if (padPressed) game_handle_pad(padPressed);
        game_fire_held = term_key_down(' ') || term_key_down(KITTYKB_KEY_UP) ||
                         term_key_down('w') || mouseDown || (padHeld & (PAD_A | PAD_X));
        if (G.quit) break;

        /* Two simulation ticks per 30 Hz frame (one in the slow-motion beat
           after a clear); a computer player decides on every tick, exactly as
           it was trained. */
        int ticks = G.slowMo > 0.0f ? 1 : 2;
        for (int tick = 0; tick < ticks; tick++) {
            if (!player_tick() && G.controller == PLAYER_YOU)
                game_set_held_controls(heldInput, left, right);
            game_tick();
        }

        render_frame();
        term_present(render_fb(), G.W, G.H);
        if (trace) {
            float pc = G.paddle.x + G.paddle.w * 0.5f;
            fprintf(trace, "frame=%ld state=%d w=%d h=%d mode=%d level=%d score=%d lives=%d "
                    "menu=%d set=%d volume=%d paddle=%.1f playx=%.1f playw=%.1f attached=%d "
                    "balls=%d demo=%d muted=%d inline=%d\n",
                    frame, G.state, G.W, G.H, G.mode, G.level, G.score, G.lives, G.menuRow,
                    G.setRow, G.settings.volume, pc, G.playX, G.playW,
                    G.balls[0].active && G.balls[0].attached, game_active_ball_count(),
                    G.demo, G.settings.muted, G.inlineFrames);
            fflush(trace);
        }
        frame++;

        next += frameMs;
        double wait = next - now_ms();
        if (wait < -100) next = now_ms();
        sleep_ms(wait);
    }

    if (trace) fclose(trace);
    game_abandon_run();
    profile_save();
    sound_shutdown();
    render_shutdown();
    game_shutdown();
    return 0;
}

/* Every non-interactive mode runs against scratch storage. game_init() opens
   the profile and the high-score store (and may migrate a legacy file in
   place) before any caller could mark the game headless, so the isolation has
   to happen before the first game_init(): point XDG data and state at a fresh
   directory. */
static char scratch_dir[PATH_MAX];   /* under $TMPDIR (default /tmp) */

static int remove_entry(const char *path, const struct stat *st, int type, struct FTW *ftw)
{
    (void)st; (void)type; (void)ftw;
    return remove(path);
}

static void remove_scratch(void)
{
    (void)nftw(scratch_dir, remove_entry, 16, FTW_DEPTH | FTW_PHYS);
}

static bool isolate_storage(void)
{
    const char *base = getenv("TMPDIR");
    if (!base || !*base) base = "/tmp";
    int len = snprintf(scratch_dir, sizeof scratch_dir, "%s/kitty-brokeout-test-XXXXXX", base);
    if (len < 0 || (size_t)len >= sizeof scratch_dir) {
        fprintf(stderr, "kitty-brokeout: TMPDIR is too long\n");
        return false;
    }
    if (!mkdtemp(scratch_dir)) {
        perror("kitty-brokeout: cannot create scratch storage");
        return false;
    }
    (void)atexit(remove_scratch);
    return setenv("XDG_DATA_HOME", scratch_dir, 1) == 0 &&
           setenv("XDG_STATE_HOME", scratch_dir, 1) == 0;
}

static bool headless_mode(const char *arg)
{
    static const char *const modes[] = {
        "--selftest", "--input-test", "--render-test", "--sound-test", "--player-test",
        "--menu-test", "--rules-test"
    };
    for (size_t i = 0; i < sizeof modes / sizeof modes[0]; i++)
        if (!strcmp(arg, modes[i])) return true;
    return false;
}

static bool parse_uint_arg(const char *text, unsigned *value)
{
    char *end = NULL;
    errno = 0;
    unsigned long parsed = strtoul(text, &end, 10);
    if (!text[0] || text[0] == '-' || errno == ERANGE || *end || parsed > UINT_MAX)
        return false;
    *value = (unsigned)parsed;
    return true;
}

static bool parse_ticks_arg(const char *text, int *value)
{
    char *end = NULL;
    errno = 0;
    long parsed = strtol(text, &end, 10);
    if (!text[0] || errno == ERANGE || *end || parsed < 1 || parsed > 10000000)
        return false;
    *value = (int)parsed;
    return true;
}

static void usage(FILE *out)
{
    fprintf(out,
            "usage: kitty-brokeout [option]\n"
            "  (no option)                play in a kitty-graphics terminal\n"
            "  --help                     this text\n"
            "  --version                  print the version\n"
            "  --selftest [SEED [TICKS]]  autopilot soak test\n"
            "  --render-test [SEED [DIR]] write PPM screenshots of every screen into DIR\n"
            "  --rules-test               rules, levels, capsules, records and resize checks\n"
            "  --input-test | --menu-test | --player-test | --sound-test\n"
            "environment: KITTY_BROKEOUT_ASSETS (asset directory),\n"
            "             KITTY_BROKEOUT_SKIP_PROBE (skip the graphics probe),\n"
            "             KITTY_BROKEOUT_TRACE (write a state line per frame to a file)\n");
}

int main(int argc, char **argv)
{
    if (argc > 1 && headless_mode(argv[1]) && !isolate_storage()) return 1;
    if (argc > 1 && !strcmp(argv[1], "--selftest")) {
        unsigned seed = 1337;
        int ticks = 7200;
        if (argc > 4 || (argc > 2 && !parse_uint_arg(argv[2], &seed)) ||
            (argc > 3 && !parse_ticks_arg(argv[3], &ticks))) {
            fprintf(stderr, "kitty-brokeout: invalid --selftest arguments\n");
            return 2;
        }
        return selftest(seed, ticks);
    }
    if (argc == 2 && !strcmp(argv[1], "--input-test")) return tests_input();
    if (argc > 1 && !strcmp(argv[1], "--render-test")) {
        unsigned seed = 1337;
        if (argc > 4 || (argc > 2 && !parse_uint_arg(argv[2], &seed))) {
            fprintf(stderr, "kitty-brokeout: invalid --render-test arguments\n");
            return 2;
        }
        if (argc > 3) render_dir = argv[3];   /* default: the current directory */
        return render_test(seed);
    }
    if (argc == 2 && !strcmp(argv[1], "--sound-test")) return sound_test();
    if (argc > 1 && !strcmp(argv[1], "--player-test")) return tests_player();
    if (argc > 1 && !strcmp(argv[1], "--menu-test")) return tests_menu();
    if (argc == 2 && !strcmp(argv[1], "--rules-test")) return tests_rules();
    if (argc == 2 && !strcmp(argv[1], "--version")) {
        printf("kitty-brokeout " VERSION "\n");
        return 0;
    }
    if (argc == 2 && (!strcmp(argv[1], "--help") || !strcmp(argv[1], "-h"))) {
        usage(stdout);
        return 0;
    }
    if (argc > 1) {
        fprintf(stderr, "kitty-brokeout: unknown option '%s'\n", argv[1]);
        usage(stderr);
        return 2;
    }
    return run_interactive();
}

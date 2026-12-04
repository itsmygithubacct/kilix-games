/* Entry point: the fixed-step terminal loop, input routing and the CLI. */
#include "kilix_jpak.h"

#include <errno.h>
#include <limits.h>
#include <math.h>
#include <signal.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>
#include <unistd.h>

/* tests.c */
int tests_rules(void);
int tests_input(void);
int tests_selftest(uint32_t seed, int ticks);
int tests_render(uint32_t seed);
int tests_sound(void);
int tests_dump_campaign(void);
int tests_dump_level(int one_based);
int tests_bot_report(uint32_t seed);

static double now_ms(void)
{
    struct timespec now;
    clock_gettime(CLOCK_MONOTONIC, &now);
    return now.tv_sec * 1000.0 + now.tv_nsec / 1e6;
}

static void sleep_ms(double milliseconds)
{
    if (milliseconds <= 0) return;
    struct timespec delay;
    delay.tv_sec = (time_t)(milliseconds / 1000.0);
    delay.tv_nsec = (long)((milliseconds - delay.tv_sec * 1000.0) * 1e6);
    while (nanosleep(&delay, &delay) != 0 && errno == EINTR) { }
}

static void on_signal(int signal_number)
{
    (void)signal_number;
    term_emergency_restore();
    _exit(1);
}

static void install_signals(void)
{
    static const int signals[] = {SIGINT, SIGTERM, SIGHUP, SIGSEGV, SIGBUS,
                                  SIGFPE, SIGABRT};
    for (size_t i = 0; i < sizeof signals / sizeof signals[0]; i++)
        signal(signals[i], on_signal);
}

static bool event_letter(const kittykb_event *event, char lower)
{
    char upper = (char)(lower - 'a' + 'A');
    return kittykb_event_matches_key(event, (uint32_t)(unsigned char)lower) ||
           kittykb_event_matches_key(event, (uint32_t)(unsigned char)upper);
}

static int game_key(const kittykb_event *event)
{
    static const char letters[] = "adhjkmpqrswxz";
    for (size_t i = 0; i < sizeof letters - 1; i++)
        if (event_letter(event, letters[i])) return letters[i];
    switch (event->key) {
    case KITTYKB_KEY_ENTER: return KEY_ENTER;
    case KITTYKB_KEY_BACKSPACE: return KEY_BACKSPACE;
    case KITTYKB_KEY_TAB: return KEY_TAB;
    case KITTYKB_KEY_ESCAPE: return KEY_ESC;
    case KITTYKB_KEY_UP: return KEY_UP;
    case KITTYKB_KEY_DOWN: return KEY_DOWN;
    case KITTYKB_KEY_RIGHT: return KEY_RIGHT;
    case KITTYKB_KEY_LEFT: return KEY_LEFT;
    default: return event->key <= (uint32_t)INT_MAX ? (int)event->key : -1;
    }
}

static bool continuous_key(int key)
{
    return key == KEY_LEFT || key == KEY_RIGHT || key == KEY_UP || key == KEY_DOWN ||
           key == 'a' || key == 'd' || key == 'w' || key == 's' ||
           key == ' ' || key == 'z' || key == 'k' || key == 'x' || key == 'j';
}

static bool interrupt_event(const kittykb_event *event)
{
    return event->key == 3u ||
           (event_letter(event, 'c') && (event->modifiers & KITTYKB_MOD_CTRL));
}

static bool down2(uint32_t a, uint32_t b) { return term_key_down(a) || term_key_down(b); }

static void route_pad(unsigned pressed, unsigned held)
{
    bool playing = G.state == GS_PLAY;
    if (playing) {
        if (pressed & PAD_START) game_handle_key('p');
    } else {
        if (pressed & PAD_UP) game_handle_key(KEY_UP);
        if (pressed & PAD_DOWN) game_handle_key(KEY_DOWN);
        if (pressed & PAD_LEFT) game_handle_key(KEY_LEFT);
        if (pressed & PAD_RIGHT) game_handle_key(KEY_RIGHT);
        if (pressed & (PAD_A | PAD_START)) game_handle_key(KEY_ENTER);
        if (pressed & PAD_B) game_handle_key(KEY_ESC);
    }
    game_set_pad((held & PAD_LEFT) != 0, (held & PAD_RIGHT) != 0, (held & PAD_UP) != 0,
                 (held & PAD_DOWN) != 0, playing && (held & PAD_A) != 0,
                 playing && (held & (PAD_X | PAD_B | PAD_Y)) != 0);
}

static int play(int forced_level)
{
    int width = 0, height = 0;
    if (!term_init(&width, &height)) {
        fprintf(stderr, "kilix-jpak needs an interactive Kitty-protocol terminal\n");
        fprintf(stderr, "use --selftest or --render-test for headless operation\n");
        return 1;
    }
    install_signals();
    atexit(term_shutdown);
    game_init(width, height, (uint32_t)time(NULL));
    if (!render_init(width, height)) { term_shutdown(); return 1; }
    (void)sound_init();
    game_apply_settings();
    sound_music(0);
    /* KILIX_JPAK_TRACE names a file that receives one line of state per
     * frame; the pseudo-terminal smoke test reads it. */
    FILE *trace = NULL;
    const char *trace_path = getenv("KILIX_JPAK_TRACE");
    if (trace_path && *trace_path) trace = fopen(trace_path, "w");
    unsigned long frame_number = 0;
    if (forced_level >= 0) {
        G.practice = true;
        game_start_level(forced_level);
    }
    int fps = 60;
    const char *env = getenv("KILIX_JPAK_FPS");
    if (env && *env) { int v = atoi(env); if (v >= 15 && v <= 120) fps = v; }
    const double tick_ms = 1000.0 / 60.0;
    const double frame_ms = 1000.0 / fps;
    const double maximum_elapsed_ms = 250.0;
    const int maximum_catchup_ticks = 8;
    double previous_time = now_ms();
    double next_frame = previous_time;
    double tick_accumulator = 0.0;
    while (!G.quit) {
        double current_time = now_ms();
        double elapsed = current_time - previous_time;
        previous_time = current_time;
        if (elapsed < 0.0) elapsed = 0.0;
        if (elapsed > maximum_elapsed_ms) elapsed = maximum_elapsed_ms;
        tick_accumulator += elapsed;

        if (term_read_input() < 0) { G.quit = true; break; }
        bool held = term_has_release_events();
        TermEvent ev;
        while (term_next_event(&ev)) {
            if (ev.kind == 2) {
                float lx, ly;
                render_screen_to_logical(ev.mx, ev.my, &lx, &ly);
                game_handle_mouse(lx, ly, ev.button, ev.action, ev.wheel);
                continue;
            }
            const kittykb_event *k = &ev.key;
            if (k->action != KITTYKB_ACTION_PRESS && k->action != KITTYKB_ACTION_REPEAT) continue;
            if (interrupt_event(k)) { G.quit = true; continue; }
            int key = game_key(k);
            if (key < 0) continue;
            if (k->action == KITTYKB_ACTION_REPEAT && G.state == GS_PLAY) continue;
            if (held && G.state == GS_PLAY && continuous_key(key)) continue;
            game_handle_key(key);
        }
        if (G.quit) break;
        game_set_held(held,
            down2('a', 'A') || term_key_down(KITTYKB_KEY_LEFT),
            down2('d', 'D') || term_key_down(KITTYKB_KEY_RIGHT),
            down2('w', 'W') || term_key_down(KITTYKB_KEY_UP),
            down2('s', 'S') || term_key_down(KITTYKB_KEY_DOWN),
            term_key_down(' ') || down2('z', 'Z') || down2('k', 'K'),
            down2('x', 'X') || down2('j', 'J'));
        unsigned pad_pressed = 0, pad_held = 0;
        term_poll_gamepads(&pad_pressed, &pad_held);
        route_pad(pad_pressed, pad_held);

        int new_width, new_height;
        if (term_check_resize(&new_width, &new_height) &&
            (new_width != G.W || new_height != G.H)) {
            if (!render_resize(new_width, new_height)) { G.quit = true; break; }
        }
        int catchup_ticks = 0;
        while (tick_accumulator >= tick_ms && catchup_ticks < maximum_catchup_ticks) {
            game_tick();
            tick_accumulator -= tick_ms;
            catchup_ticks++;
        }
        if (tick_accumulator >= tick_ms) tick_accumulator = fmod(tick_accumulator, tick_ms);
        if (G.quit) break;
        render_frame();
        if (trace) {
            fprintf(trace, "state=%d menu=%d volume=%d demo=%d level=%d w=%d h=%d "
                    "px=%.1f py=%.1f hearts=%d score=%d frame=%lu\n",
                    (int)G.state, G.menu, G.settings.volume, G.demo ? 1 : 0, G.level_index,
                    G.W, G.H, G.player.x, G.player.y, G.hearts, G.score, ++frame_number);
            fflush(trace);
        }
        term_present(render_fb(), G.W, G.H);
        next_frame += frame_ms;
        double wait = next_frame - now_ms();
        if (wait < -100) next_frame = now_ms();
        else sleep_ms(wait);
    }
    if (trace) fclose(trace);
    game_shutdown();
    sound_shutdown();
    render_shutdown();
    term_shutdown();
    return 0;
}

static int usage(void)
{
    printf("kilix-jpak %s\n"
           "usage: kilix-jpak [--level N] [--selftest [seed] [ticks]]\n"
           "                  [--rules-test] [--input-test]\n"
           "                  [--render-test [seed]] [--sound-test]\n"
           "                  [--dump-campaign] [--dump-level N] [--bot-report [seed]]\n"
           "                  [--version] [--help]\n\n"
           "Run without arguments in a Kitty-protocol terminal to play.\n"
           "--level N practises stage N (1..%d) without touching progress.\n",
           KJ_VERSION, LEVEL_COUNT);
    return 0;
}

static bool parse_u32_argument(const char *text, uint32_t *out)
{
    if (!text || !*text || !out) return false;
    for (const char *p = text; *p; p++)
        if (*p < '0' || *p > '9') return false;
    errno = 0;
    char *end = NULL;
    unsigned long value = strtoul(text, &end, 10);
    if (errno == ERANGE || end == text || *end != '\0' || value > UINT32_MAX)
        return false;
    *out = (uint32_t)value;
    return true;
}

static bool parse_int_argument(const char *text, int minimum, int maximum, int *out)
{
    uint32_t value;
    if (!out || minimum < 0 || maximum < minimum ||
        !parse_u32_argument(text, &value) || value > (uint32_t)maximum ||
        value < (uint32_t)minimum) return false;
    *out = (int)value;
    return true;
}

static int option_arity_error(const char *option, const char *expectation)
{
    fprintf(stderr, "%s %s\n", option, expectation);
    return 2;
}

int main(int argc, char **argv)
{
    if (argc > 1 && !strcmp(argv[1], "--selftest")) {
        if (argc > 4)
            return option_arity_error("--selftest", "accepts only [seed] [ticks]");
        uint32_t seed = 1337u;
        int ticks = 12000;
        if (argc > 2 && !parse_u32_argument(argv[2], &seed)) {
            fprintf(stderr, "selftest seed must be an unsigned 32-bit integer\n");
            return 2;
        }
        if (argc > 3 && !parse_int_argument(argv[3], 1, INT_MAX, &ticks)) {
            fprintf(stderr, "selftest ticks must be an integer in 1..%d\n", INT_MAX);
            return 2;
        }
        return tests_selftest(seed, ticks);
    }
    if (argc > 1 && !strcmp(argv[1], "--rules-test")) {
        if (argc != 2) return option_arity_error("--rules-test", "takes no arguments");
        return tests_rules();
    }
    if (argc > 1 && !strcmp(argv[1], "--input-test")) {
        if (argc != 2) return option_arity_error("--input-test", "takes no arguments");
        return tests_input();
    }
    if (argc > 1 && !strcmp(argv[1], "--render-test")) {
        if (argc > 3) return option_arity_error("--render-test", "accepts only [seed]");
        uint32_t seed = 42u;
        if (argc > 2 && !parse_u32_argument(argv[2], &seed)) {
            fprintf(stderr, "render-test seed must be an unsigned 32-bit integer\n");
            return 2;
        }
        return tests_render(seed);
    }
    if (argc > 1 && !strcmp(argv[1], "--bot-report")) {
        if (argc > 3) return option_arity_error("--bot-report", "accepts only [seed]");
        uint32_t seed = 1u;
        if (argc > 2 && !parse_u32_argument(argv[2], &seed)) {
            fprintf(stderr, "bot-report seed must be an unsigned 32-bit integer\n");
            return 2;
        }
        return tests_bot_report(seed);
    }
    if (argc > 1 && !strcmp(argv[1], "--sound-test")) {
        if (argc != 2) return option_arity_error("--sound-test", "takes no arguments");
        return tests_sound();
    }
    if (argc > 1 && !strcmp(argv[1], "--dump-campaign")) {
        if (argc != 2) return option_arity_error("--dump-campaign", "takes no arguments");
        return tests_dump_campaign();
    }
    if (argc > 1 && !strcmp(argv[1], "--dump-level")) {
        if (argc != 3) return option_arity_error("--dump-level", "needs exactly one level number");
        int level;
        if (!parse_int_argument(argv[2], 1, LEVEL_COUNT, &level)) {
            fprintf(stderr, "dump level must be an integer in 1..%d\n", LEVEL_COUNT);
            return 2;
        }
        return tests_dump_level(level);
    }
    if (argc > 1 && !strcmp(argv[1], "--version")) {
        if (argc != 2) return option_arity_error("--version", "takes no arguments");
        printf("kilix-jpak %s\n", KJ_VERSION);
        return 0;
    }
    if (argc > 1 && (!strcmp(argv[1], "--help") || !strcmp(argv[1], "-h"))) {
        if (argc != 2) return option_arity_error(argv[1], "takes no arguments");
        return usage();
    }
    if (argc > 1 && !strcmp(argv[1], "--level")) {
        if (argc != 3) return option_arity_error("--level", "needs exactly one level number");
        int level;
        if (!parse_int_argument(argv[2], 1, LEVEL_COUNT, &level)) {
            fprintf(stderr, "level must be an integer in 1..%d\n", LEVEL_COUNT);
            return 2;
        }
        return play(level - 1);
    }
    if (argc > 1) { fprintf(stderr, "unknown option: %s\n", argv[1]); usage(); return 2; }
    return play(-1);
}

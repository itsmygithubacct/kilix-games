/* Entry point, headless checks, asset discovery, and fixed-step loop. */
#include "kilix_pong.h"
#include "kilix_state.h"

#include <errno.h>
#include <math.h>
#include <signal.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <strings.h>
#include <sys/stat.h>
#include <time.h>
#include <unistd.h>
#include <arpa/inet.h>
#include <netinet/in.h>
#include <sys/socket.h>

#define VERSION "0.2.0"

static char asset_root[512] = "assets";

void asset_paths_init(void)
{
    const char *override = getenv("KILIX_PONG_ASSETS");
    if (override && *override) {
        (void)snprintf(asset_root, sizeof asset_root, "%s", override);
        return;
    }

    char executable[400];
    ssize_t length = readlink("/proc/self/exe", executable, sizeof executable - 1);
    if (length <= 0) return;
    executable[length] = '\0';
    char *slash = strrchr(executable, '/');
    if (!slash) return;
    *slash = '\0';

    char candidate[512];
    (void)snprintf(candidate, sizeof candidate, "%s/assets", executable);
    if (access(candidate, R_OK) == 0) {
        (void)snprintf(asset_root, sizeof asset_root, "%s", candidate);
        return;
    }
    (void)snprintf(candidate, sizeof candidate,
                   "%s/../share/kilix-pong/assets", executable);
    if (access(candidate, R_OK) == 0)
        (void)snprintf(asset_root, sizeof asset_root, "%s", candidate);
}

const char *asset_path(const char *relative_path)
{
    static char paths[8][768];
    static unsigned index;
    index = (index + 1U) % 8U;
    (void)snprintf(paths[index], sizeof paths[index], "%s/%s", asset_root,
                   relative_path ? relative_path : "");
    return paths[index];
}

static double monotonic_milliseconds(void)
{
    struct timespec now;
    (void)clock_gettime(CLOCK_MONOTONIC, &now);
    return now.tv_sec * 1000.0 + now.tv_nsec / 1000000.0;
}

static void sleep_milliseconds(double milliseconds)
{
    if (milliseconds <= 0.0) return;
    struct timespec duration = {
        .tv_sec = (time_t)(milliseconds / 1000.0),
        .tv_nsec = (long)(fmod(milliseconds, 1000.0) * 1000000.0)
    };
    while (nanosleep(&duration, &duration) != 0 && errno == EINTR) {}
}

static void emergency_signal(int signal_number)
{
    term_emergency_restore();
    _exit(128 + signal_number);
}

static void install_signal_handlers(void)
{
    (void)signal(SIGINT, emergency_signal);
    (void)signal(SIGQUIT, emergency_signal);
    (void)signal(SIGTERM, emergency_signal);
    (void)signal(SIGHUP, emergency_signal);
    (void)signal(SIGSEGV, emergency_signal);
    (void)signal(SIGBUS, emergency_signal);
    (void)signal(SIGFPE, emergency_signal);
    (void)signal(SIGABRT, emergency_signal);
}

static bool ctrl_c_event(const KeyEvent *event)
{
    return event && event->action != KEY_ACTION_RELEASE &&
           (event->mods & KEY_MOD_CTRL) &&
           (event->key == 'c' || event->key == 'C');
}

/* ---------- remembered setup ----------
 *
 * The main-menu choice (both controllers, level, sound and the match options)
 * is kept in a kilix-state record under $XDG_DATA_HOME/kilix-pong/, written
 * only by the interactive game -- never by tests. Payload v3: version, left,
 * right, level, sound, speed-up, serve, points, paddle, D3 model, one byte
 * each. v1 (the first five) and v2 (without the D3 model) records still load
 * their fields; anything else is ignored. A custom --d3-model tag is not
 * remembered; d3:2b is saved in its place.
 */
#define SETTINGS_VERSION 3u
#define SETTINGS_V1_SIZE 5u
#define SETTINGS_V2_SIZE (SETTINGS_V1_SIZE + OPT_COUNT)
#define SETTINGS_SIZE    (SETTINGS_V2_SIZE + 1u)

/* An interactive session without saved options starts with a speed-up you
   can feel; headless modes keep game_init's CLASSIC physics. */
#define INTERACTIVE_SPEEDUP SPEEDUP_FAST

static bool settings_open(kilixstate_store *store)
{
    kilixstate_options options;
    kilixstate_options_init(&options);
    options.app_id = "kilix-pong";
    options.filename = "settings.state";
    options.max_payload = 64u;
    return kilixstate_store_init(store, &options) == KILIXSTATE_OK;
}

static void settings_load(void)
{
    kilixstate_store store;
    if (!settings_open(&store)) return;
    uint8_t payload[SETTINGS_SIZE];
    size_t size = 0;
    if (kilixstate_load(&store, payload, sizeof payload, &size) == KILIXSTATE_OK &&
        ((payload[0] == 1u && size == SETTINGS_V1_SIZE) ||
         (payload[0] == 2u && size == SETTINGS_V2_SIZE) ||
         (payload[0] == SETTINGS_VERSION && size == SETTINGS_SIZE)) &&
        payload[1] < CTRL_COUNT && payload[2] < CTRL_COUNT &&
        payload[3] < LEVEL_COUNT && payload[4] <= 1u) {
        game_configure(payload[1], payload[2], payload[3]);
        G.sound_on = payload[4] != 0u;
        if (payload[0] >= 2u)
            for (int option = 0; option < OPT_COUNT; option++)
                game_set_option(option, payload[SETTINGS_V1_SIZE + option]);
        if (payload[0] >= 3u && payload[SETTINGS_V2_SIZE] < D3_MODEL_COUNT)
            G.d3_model = payload[SETTINGS_V2_SIZE];
    }
    kilixstate_store_close(&store);
}

static void settings_save(void)
{
    kilixstate_store store;
    if (!settings_open(&store)) return;
    uint8_t payload[SETTINGS_SIZE] = {
        SETTINGS_VERSION, (uint8_t)G.setup[SIDE_LEFT], (uint8_t)G.setup[SIDE_RIGHT],
        (uint8_t)G.level, G.sound_on ? 1u : 0u
    };
    for (int option = 0; option < OPT_COUNT; option++)
        payload[SETTINGS_V1_SIZE + option] = (uint8_t)G.option[option];
    payload[SETTINGS_V2_SIZE] = G.d3_model < D3_MODEL_COUNT ? (uint8_t)G.d3_model : 0u;
    kilixstate_result result = kilixstate_save(&store, payload, sizeof payload);
    if (result != KILIXSTATE_OK)
        fprintf(stderr, "kilix-pong: settings not saved: %s\n",
                kilixstate_result_name(result));
    kilixstate_store_close(&store);
}

static int parse_controller(const char *text)
{
    if (!text) return -1;
    if (!strcmp(text, "human")) return CTRL_HUMAN;
    if (!strcmp(text, "cpu")) return CTRL_CPU;
    if (!strcmp(text, "neural")) return CTRL_NEURAL;
    if (!strcmp(text, "d3")) return CTRL_D3;
    if (!strcmp(text, "needle2")) return CTRL_NEEDLE2;
    if (!strcmp(text, "needle3")) return CTRL_NEEDLE3;
    if (!strcmp(text, "lfm2")) return CTRL_LFM2;
    if (!strcmp(text, "qwen")) return CTRL_QWEN;
    return -1;
}

static int parse_level(const char *text)
{
    if (!text) return -1;
    if (!strcmp(text, "easy")) return LEVEL_EASY;
    if (!strcmp(text, "normal")) return LEVEL_NORMAL;
    if (!strcmp(text, "hard")) return LEVEL_HARD;
    return -1;
}

/* An option value by its menu name, case-insensitively ("fast", "21"). */
static int parse_option(int option, const char *text)
{
    if (!text) return -1;
    for (int value = 0; value < game_option_count(option); value++)
        if (!strcasecmp(text, game_option_name(option, value))) return value;
    return -1;
}

/* Command-line overrides for an interactive session; -1 keeps the saved or
   default value. Slots: left, right, level, then OPT_* from slot 3. */
#define CLI_SLOTS (3 + OPT_COUNT)
static int cli_setup[CLI_SLOTS] = { -1, -1, -1, -1, -1, -1, -1 };
static int cli_d3_model = -1;   /* --d3-model, as a d3_model_parse index */

/* --d3-model, --d3-url and --model-helper, shared by interactive setup and
   --match. Returns
   1 when consumed, 0 when not a D3 flag, -1 on a bad value. An explicit URL
   may name any host; only the default is pinned to loopback. */
static int d3_flag(const char *flag, const char *value)
{
    if (!strcmp(flag, "--d3-model")) {
        int model = d3_model_parse(value);
        if (model < 0) {
            fprintf(stderr, "kilix-pong: bad D3 model '%s'\n", value ? value : "");
            return -1;
        }
        cli_d3_model = model;
        return 1;
    }
    if (!strcmp(flag, "--model-helper")) {
        if (!value || !*value) {
            fprintf(stderr, "kilix-pong: --model-helper needs a path\n");
            return -1;
        }
        model_set_helper(value);
        return 1;
    }
    if (!strcmp(flag, "--d3-url")) {
        char error[96];
        if (!value || !d3_set_url(value, true, error, sizeof error)) {
            fprintf(stderr, "kilix-pong: %s\n", value ? error : "--d3-url needs a URL");
            return -1;
        }
        return 1;
    }
    return 0;
}

/* --result-file: one JSON object describing the match, written atomically
   (a temporary file in the same directory, then rename) when a match ends
   and again on quit if no match finished. Sides are "left"/"right". */
static const char *cli_result_file = NULL;

static void result_controller(char *out, size_t cap, int controller)
{
    const char *name = game_controller_name(controller);
    size_t n = 0;
    for (; name[n] && n + 1 < cap; n++)
        out[n] = (char)(name[n] >= 'A' && name[n] <= 'Z' ? name[n] - 'A' + 'a' : name[n]);
    out[n] = 0;
}

static bool result_write(const char *path, bool finished)
{
    char temporary[4096], left[16], right[16], model[96];
    if (!path || !*path) return false;
    int n = snprintf(temporary, sizeof temporary, "%s.tmp.%ld", path, (long)getpid());
    if (n < 0 || (size_t)n >= sizeof temporary) return false;
    result_controller(left, sizeof left, G.paddles[SIDE_LEFT].controller);
    result_controller(right, sizeof right, G.paddles[SIDE_RIGHT].controller);
    bool d3 = G.paddles[SIDE_LEFT].controller == CTRL_D3 ||
              G.paddles[SIDE_RIGHT].controller == CTRL_D3;
    /* Model tags are short identifiers; anything JSON-unsafe is dropped. */
    const char *tag = d3_model_name(G.d3_model);
    size_t k = 0;
    for (size_t i = 0; tag && tag[i] && k + 1 < sizeof model; i++)
        if (tag[i] > 32 && tag[i] < 127 && tag[i] != '"' && tag[i] != '\\') model[k++] = tag[i];
    model[k] = 0;
    const char *winner = finished && G.winner == SIDE_LEFT ? "\"left\"" :
                         finished && G.winner == SIDE_RIGHT ? "\"right\"" : "null";
    FILE *file = fopen(temporary, "w");
    if (!file) return false;
    fprintf(file, "{\"left\":%d,\"right\":%d,\"winner\":%s,\"left_controller\":\"%s\","
            "\"right_controller\":\"%s\",\"d3_model\":",
            G.paddles[SIDE_LEFT].score, G.paddles[SIDE_RIGHT].score, winner, left, right);
    if (d3) fprintf(file, "\"%s\"}\n", model);
    else fputs("null}\n", file);
    bool ok = fflush(file) == 0 && fsync(fileno(file)) == 0;
    ok = fclose(file) == 0 && ok;
    if (!ok || rename(temporary, path) != 0) {
        (void)unlink(temporary);
        return false;
    }
    return true;
}

static int run_interactive(void)
{
    int width;
    int height;
    if (!term_init(&width, &height)) {
        fprintf(stderr,
                "kilix-pong: needs an interactive Kitty-graphics terminal\n"
                "with at least a 320x180-pixel cell grid; use --help for tests\n");
        return 1;
    }
    install_signal_handlers();
    (void)atexit(term_shutdown);

    game_init(width, height, (uint32_t)time(NULL));
    game_set_option(OPT_SPEEDUP, INTERACTIVE_SPEEDUP);
    settings_load();
    game_configure(cli_setup[0] >= 0 ? cli_setup[0] : G.setup[SIDE_LEFT],
                   cli_setup[1] >= 0 ? cli_setup[1] : G.setup[SIDE_RIGHT],
                   cli_setup[2] >= 0 ? cli_setup[2] : G.level);
    for (int option = 0; option < OPT_COUNT; option++)
        if (cli_setup[3 + option] >= 0) game_set_option(option, cli_setup[3 + option]);
    if (cli_d3_model >= 0) G.d3_model = cli_d3_model;
    render_init(width, height);
    if (!render_fb()) {
        fprintf(stderr, "kilix-pong: unable to allocate the framebuffer\n");
        term_shutdown();
        return 1;
    }
    bool audio_ready = sound_init();
    sound_set_enabled(G.sound_on);
    if (!sound_bank_loaded())
        fprintf(stderr, "kilix-pong: production sound bank unavailable; continuing silently\n");
    else if (!audio_ready)
        fprintf(stderr, "kilix-pong: no supported audio sink; continuing silently\n");

    const double frame_period = 1000.0 / 30.0;
    double next_frame = monotonic_milliseconds();
    bool result_finished = false;
    int result_state = G.state;
    while (!G.quit) {
        KeyEvent event;
        while (term_poll_event(&event)) {
            if (ctrl_c_event(&event)) G.quit = true;
            else game_handle_event(&event);
        }

        int resized_width;
        int resized_height;
        if (term_check_resize(&resized_width, &resized_height) &&
            (resized_width != G.W || resized_height != G.H)) {
            G.W = resized_width;
            G.H = resized_height;
            render_resize(resized_width, resized_height);
            if (!render_fb()) G.quit = true;
        }

        game_tick();
        game_tick();
        if (cli_result_file && G.state == GS_GAMEOVER && result_state != GS_GAMEOVER)
            result_finished = result_write(cli_result_file, true) || result_finished;
        result_state = G.state;
        render_frame();
        term_present(render_fb(), G.W, G.H);

        next_frame += frame_period;
        double remaining = next_frame - monotonic_milliseconds();
        if (remaining < -100.0) next_frame = monotonic_milliseconds();
        else sleep_milliseconds(remaining);
    }

    if (cli_result_file && !result_finished) (void)result_write(cli_result_file, false);
    settings_save();
    d3_shutdown();
    sound_shutdown();
    render_shutdown();
    term_shutdown();
    return 0;
}

static int selftest(unsigned seed, int ticks)
{
    if (ticks <= 0) ticks = 12000;
    game_init(960, 540, seed);
    G.headless = true;
    game_start();

    int highest_total_score = 0;
    int highest_rally = 0;
    for (int tick = 0; tick < ticks; tick++) {
        game_autopilot();
        game_tick();
        char error[192];
        if (!game_validate(error, sizeof error)) {
            fprintf(stderr, "FAIL seed=%u tick=%d: %s\n", seed, tick, error);
            return 1;
        }
        int total_score = G.paddles[SIDE_LEFT].score +
                          G.paddles[SIDE_RIGHT].score;
        if (total_score > highest_total_score) highest_total_score = total_score;
        if (G.rally > highest_rally) highest_rally = G.rally;
    }

    if (highest_total_score <= 0 || highest_rally <= 0) {
        fprintf(stderr,
                "FAIL seed=%u: simulation did not exercise rally and scoring "
                "(score=%d rally=%d)\n",
                seed, highest_total_score, highest_rally);
        return 1;
    }
    uint64_t digest = game_state_digest();
    printf("PASS seed=%u ticks=%d score=%d:%d max-score=%d max-rally=%d "
           "digest=%016llx\n",
           seed, ticks, G.paddles[SIDE_LEFT].score,
           G.paddles[SIDE_RIGHT].score, highest_total_score, highest_rally,
           (unsigned long long)digest);
    return 0;
}

/* Headless tournament: `games` matches to 11 from seeds seed..seed+games-1.
 * Human sides are played by the autopilot. A match that has not finished
 * after max_ticks counts as unfinished. */
typedef struct {
    int wins[SIDE_COUNT], unfinished;
    long points[SIDE_COUNT];
    long long ticks;
} MatchTally;

/* A D3 side answers in wall-clock time, so a match with one runs paced:
   d3_pace simulated seconds per real second (1 = real time). Without a D3
   side matches run flat out, as they always have. match_points overrides the
   CLASSIC eleven when >= 0 (an OPT_POINTS index). */
static double d3_pace = 1.0;
static int    match_points = -1;
static double max_tick_ms;

static bool play_matches(int left, int right, int level, unsigned seed, int games,
                         long max_ticks, MatchTally *tally)
{
    memset(tally, 0, sizeof *tally);
    bool paced = CTRL_IS_MODEL(left) || CTRL_IS_MODEL(right);
    for (int game = 0; game < games; game++) {
        game_init(960, 540, seed + (unsigned)game);
        G.headless = true;
        game_configure(left, right, level);
        if (cli_d3_model >= 0) G.d3_model = cli_d3_model;
        if (match_points >= 0) game_set_option(OPT_POINTS, match_points);
        game_start();
        long tick = 0;
        double start = monotonic_milliseconds();
        while (G.state != GS_GAMEOVER && tick < max_ticks) {
            game_autopilot();
            double before = monotonic_milliseconds();
            game_tick();
            double spent = monotonic_milliseconds() - before;
            if (spent > max_tick_ms) max_tick_ms = spent;
            tick++;
            if (paced) {
                double due = start + (double)tick * 1000.0 * TICK_DT / d3_pace;
                double wait = due - monotonic_milliseconds();
                if (wait > 0.0) sleep_milliseconds(wait);
            }
            char error[192];
            if (!game_validate(error, sizeof error)) {
                fprintf(stderr, "FAIL seed=%u tick=%ld: %s\n",
                        seed + (unsigned)game, tick, error);
                return false;
            }
        }
        tally->ticks += tick;
        for (int side = 0; side < SIDE_COUNT; side++)
            tally->points[side] += G.paddles[side].score;
        if (G.state == GS_GAMEOVER) tally->wins[G.winner]++;
        else tally->unfinished++;
    }
    return true;
}

static int match_command(int argc, char **argv)
{
    if (argc < 7) {
        fprintf(stderr, "usage: kilix-pong --match LEFT RIGHT LEVEL SEED GAMES [flags]\n"
                        "  LEFT/RIGHT: human|cpu|neural|d3|needle2|needle3|lfm2|qwen\n"
                        "             (human = autopilot)\n"
                        "  LEVEL: easy|normal|hard\n"
                        "  flags: --d3-model M --d3-url U --model-helper P --d3-pace F\n"
                        "         --points N\n");
        return 2;
    }
    for (int index = 7; index < argc; index += 2) {
        const char *value = index + 1 < argc ? argv[index + 1] : NULL;
        int consumed = d3_flag(argv[index], value);
        if (consumed < 0) return 2;
        if (consumed) continue;
        if (!strcmp(argv[index], "--d3-pace") && value && atof(value) > 0.0 &&
            atof(value) <= 64.0) {
            d3_pace = atof(value);
        } else if (!strcmp(argv[index], "--points") && value &&
                   parse_option(OPT_POINTS, value) >= 0) {
            match_points = parse_option(OPT_POINTS, value);
        } else {
            fprintf(stderr, "kilix-pong: bad --match flag '%s %s'\n", argv[index],
                    value ? value : "");
            return 2;
        }
    }
    int left = parse_controller(argv[2]), right = parse_controller(argv[3]);
    int level = parse_level(argv[4]);
    int games = atoi(argv[6]);
    if (left < 0 || right < 0 || level < 0 || games <= 0) {
        fprintf(stderr, "kilix-pong: bad --match arguments\n");
        return 2;
    }
    unsigned seed = (unsigned)strtoul(argv[5], NULL, 10);
    MatchTally tally;
    if (!play_matches(left, right, level, seed, games, 60L * 60 * 20, &tally)) {
        d3_shutdown();
        return 1;
    }
    printf("{\"left\":\"%s\",\"right\":\"%s\",\"level\":\"%s\",\"seed\":%u,"
           "\"games\":%d,\"left_wins\":%d,\"right_wins\":%d,\"unfinished\":%d,"
           "\"left_points\":%ld,\"right_points\":%ld,\"ticks\":%lld,"
           "\"neural\":\"%s\"",
           argv[2], argv[3], argv[4], seed, games, tally.wins[SIDE_LEFT],
           tally.wins[SIDE_RIGHT], tally.unfinished, tally.points[SIDE_LEFT],
           tally.points[SIDE_RIGHT], tally.ticks, game_neural_status());
    if (CTRL_IS_MODEL(left) || CTRL_IS_MODEL(right)) {
        static const char *const status_names[] = { "connecting", "online", "offline" };
        if (left == CTRL_D3 || right == CTRL_D3)
            printf(",\"d3_model\":\"%s\"", d3_model_name(G.d3_model));
        printf(",\"d3_pace\":%g,\"max_tick_ms\":%.3f", d3_pace, max_tick_ms);
        for (int side = 0; side < SIDE_COUNT; side++) {
            int controller = side == SIDE_LEFT ? left : right;
            if (!CTRL_IS_MODEL(controller)) continue;
            D3Stats st;
            d3_stats(side, &st);
            /* last_error is built from fixed strings, strerror() and helper
               text filtered to printable ASCII without quotes. "d3_<side>"
               for D3, "model_<side>" for the helper models. */
            printf(",\"%s_%s\":{\"status\":\"%s\",\"requests\":%u,\"answers\":%u,"
                   "\"failures\":%u,\"mean_latency_ms\":%.1f,\"max_latency_ms\":%.1f,"
                   "\"last_error\":\"%s\"}",
                   controller == CTRL_D3 ? "d3" : "model",
                   side == SIDE_LEFT ? "left" : "right", status_names[st.status],
                   st.requests, st.answers, st.failures, st.mean_latency_ms,
                   st.max_latency_ms, st.last_error);
        }
    }
    printf("}\n");
    d3_shutdown();
    return 0;
}

/* Headless tournaments that pin the CPU levels and the neural player:
 * the scripted autopilot takes a strictly smaller share of the points at
 * each harder level but still scores at HARD (every level is beatable), and
 * the neural player beats HARD from either side. */
static int ai_test(void)
{
    int failures = 0;
    MatchTally tally;
    double share[LEVEL_COUNT];
    for (int level = 0; level < LEVEL_COUNT; level++) {
        if (!play_matches(CTRL_HUMAN, CTRL_CPU, level, 20, 10, 60L * 60 * 20, &tally))
            return 1;
        long total = tally.points[SIDE_LEFT] + tally.points[SIDE_RIGHT];
        share[level] = total ? (double)tally.points[SIDE_LEFT] / (double)total : 0.0;
        printf("ai-test: autopilot vs CPU %-6s wins %2d/10  points %3ld-%3ld\n",
               game_level_name(level), tally.wins[SIDE_LEFT],
               tally.points[SIDE_LEFT], tally.points[SIDE_RIGHT]);
    }
    if (!(share[LEVEL_EASY] > share[LEVEL_NORMAL] && share[LEVEL_NORMAL] > share[LEVEL_HARD])) {
        fprintf(stderr, "FAIL: CPU levels are not ordered by difficulty\n");
        failures++;
    }
    if (share[LEVEL_HARD] < 0.2) {
        fprintf(stderr, "FAIL: HARD is not beatable by the scripted player\n");
        failures++;
    }

    if (!game_neural_ready()) {
        fprintf(stderr, "FAIL: neural policy: %s\n", game_neural_status());
        return 1;
    }
    for (int side = 0; side < SIDE_COUNT; side++) {
        bool left = side == SIDE_LEFT;
        if (!play_matches(left ? CTRL_NEURAL : CTRL_CPU, left ? CTRL_CPU : CTRL_NEURAL,
                          LEVEL_HARD, 40, 6, 60L * 60 * 20, &tally))
            return 1;
        printf("ai-test: neural (%s) vs CPU HARD wins %d/6  points %ld-%ld\n",
               left ? "left" : "right", tally.wins[side],
               tally.points[side], tally.points[1 - side]);
        if (tally.wins[side] < 5) {
            fprintf(stderr, "FAIL: neural player on the %s did not beat HARD\n",
                    left ? "left" : "right");
            failures++;
        }
    }
    if (failures) {
        fprintf(stderr, "ai-test: %d failure%s\n", failures, failures == 1 ? "" : "s");
        return 1;
    }
    printf("ai-test: levels ordered and beatable; neural %s\n", game_neural_status());
    return 0;
}

static void prepare_ball(float x, float y, float vx, float vy)
{
    G.state = GS_PLAYING;
    G.ball.active = true;
    G.ball.x = x;
    G.ball.y = y;
    G.ball.vx = vx;
    G.ball.vy = vy;
    G.ball.speed = hypotf(vx, vy);
    G.rally = 0;
}

static int rules_test(void)
{
    int failures = 0;
#define EXPECT(condition, label) do { \
    if (condition) printf("PASS: %s\n", label); \
    else { fprintf(stderr, "FAIL: %s\n", label); failures++; } \
} while (0)

    game_init(960, 540, 1234);
    G.headless = true;
    game_start();
    prepare_ball(160, BALL_RADIUS + .1f, 130, -180);
    game_tick();
    EXPECT(G.ball.vy > 0 && G.ball.y >= BALL_RADIUS,
           "top wall reflects and separates the ball");

    game_init(960, 540, 1234);
    G.headless = true;
    game_start();
    Paddle *left = &G.paddles[SIDE_LEFT];
    prepare_ball(left->x + left->w + BALL_RADIUS + 2.2f,
                 left->y + left->h * .5f, -BALL_SPEED_MAX, 0);
    game_tick();
    EXPECT(G.ball.vx > 0 && G.rally == 1,
           "maximum-speed ball cannot tunnel through a paddle face");
    int rally_after_hit = G.rally;
    game_tick();
    EXPECT(G.ball.vx > 0 && G.rally == rally_after_hit,
           "post-contact separation prevents a double paddle hit");
    EXPECT(G.ball.speed <= BALL_SPEED_MAX + .01f,
           "paddle acceleration respects the hard speed cap");
    EXPECT(fabsf(G.ball.vx) >= G.ball.speed * BALL_MIN_VX - .05f,
           "paddle english preserves a minimum horizontal component");

    game_init(960, 540, 1234);
    G.headless = true;
    game_start();
    left = &G.paddles[SIDE_LEFT];
    prepare_ball(left->x + left->w + BALL_RADIUS + .4f,
                 left->y + .25f, -BALL_SPEED_MAX, 0);
    game_tick();
    EXPECT(G.ball.vx > 0 && G.rally == 1,
           "an inbound ball at the paddle corner is deflected");

    game_init(960, 540, 1234);
    G.headless = true;
    game_start();
    left = &G.paddles[SIDE_LEFT];
    prepare_ball(left->x - BALL_RADIUS - .25f,
                 left->y + left->h * .5f, -BALL_SPEED_MIN, 0);
    game_tick();
    EXPECT(G.ball.vx < 0 && G.rally == 0,
           "a ball fully behind the paddle cannot hit its back face");

    game_init(960, 540, 1234);
    G.headless = true;
    game_start();
    int right_before = G.paddles[SIDE_RIGHT].score;
    prepare_ball(-BALL_RADIUS - 1, 90, -BALL_SPEED_MIN, 0);
    game_tick();
    EXPECT(G.paddles[SIDE_RIGHT].score == right_before + 1,
           "a left-side miss awards exactly one right-side point");
    EXPECT(G.serve_to == SIDE_LEFT,
           "the side that conceded is selected as the next receiver");
    for (int tick = 0; tick < 120 && G.state == GS_POINT; tick++) game_tick();
    EXPECT(G.state == GS_SERVE && G.serve_to == SIDE_LEFT && G.ball.vx < 0,
           "the post-point serve travels toward its named receiver");

    game_init(960, 540, 1234);
    G.headless = true;
    game_start();
    G.paddles[SIDE_RIGHT].score = WIN_SCORE - 1;
    prepare_ball(-BALL_RADIUS - 1, 90, -BALL_SPEED_MIN, 0);
    game_tick();
    EXPECT(G.state == GS_GAMEOVER && G.winner == SIDE_RIGHT &&
           G.paddles[SIDE_RIGHT].score == WIN_SCORE,
           "first side to eleven ends the match with the correct winner");

    game_init(960, 540, 4321);
    G.headless = true;
    game_start();
    for (int tick = 0; tick < 900; tick++) {
        game_autopilot();
        game_tick();
    }
    Paddle *right = &G.paddles[SIDE_RIGHT];
    EXPECT(right->y >= 0 && right->y + right->h <= LOGICAL_H + .01f,
           "AI paddle remains inside the logical playfield");
    char error[192];
    EXPECT(game_validate(error, sizeof error),
           "game_validate accepts the exercised deterministic state");

    /* ---- main menu ---- */
    game_init(960, 540, 99);
    G.headless = true;
    EXPECT(G.menu_row == MENU_PLAY, "the main menu opens on PLAY");
    KeyEvent key = { KEY_DOWN, 0, KEY_ACTION_PRESS };
    game_handle_event(&key);                              /* row -> LEFT */
    game_handle_event(&key);                              /* row -> RIGHT */
    key.key = KEY_RIGHT;
    game_handle_event(&key);                              /* CPU -> NEURAL */
    key.key = 's';
    game_handle_event(&key);                              /* row -> LEVEL (W/S work too) */
    key.key = KEY_LEFT;
    game_handle_event(&key);                              /* NORMAL -> EASY */
    game_handle_event(&key);                              /* EASY -> HARD (wraps) */
    EXPECT(G.menu_row == MENU_LEVEL && G.setup[SIDE_RIGHT] == CTRL_NEURAL &&
           G.level == LEVEL_HARD && G.setup[SIDE_LEFT] == CTRL_HUMAN,
           "main menu rows and values respond to arrows and W/S");
    key.key = KEY_DOWN;
    game_handle_event(&key);                              /* row -> D3 MODEL */
    key.key = KEY_RIGHT;
    game_handle_event(&key);                              /* d3:2b -> d3:4b */
    EXPECT(G.d3_model == 1, "the D3 MODEL row cycles the models");
    {
        /* The model players follow D3 in the paddle cycle, then it wraps. */
        int saved_row = G.menu_row, saved_right = G.setup[SIDE_RIGHT];
        G.menu_row = MENU_RIGHT;
        G.setup[SIDE_RIGHT] = CTRL_D3;
        int seen[5];
        key.key = KEY_RIGHT;
        for (int i = 0; i < 5; i++) { game_handle_event(&key); seen[i] = G.setup[SIDE_RIGHT]; }
        EXPECT(seen[0] == CTRL_NEEDLE2 && seen[1] == CTRL_NEEDLE3 && seen[2] == CTRL_LFM2 &&
               seen[3] == CTRL_QWEN && seen[4] == CTRL_HUMAN,
               "the paddle rows cycle D3, NEEDLE2, NEEDLE3, LFM2, QWEN, HUMAN");
        EXPECT(parse_controller("needle2") == CTRL_NEEDLE2 &&
               parse_controller("needle3") == CTRL_NEEDLE3 &&
               parse_controller("lfm2") == CTRL_LFM2 && parse_controller("qwen") == CTRL_QWEN &&
               parse_controller("needle") < 0,
               "--left/--right accept needle2, needle3, lfm2 and qwen");
        G.menu_row = saved_row;
        G.setup[SIDE_RIGHT] = saved_right;
    }
    key.key = KEY_DOWN;
    game_handle_event(&key);                              /* row -> SPEED-UP */
    key.key = KEY_RIGHT;
    game_handle_event(&key);                              /* CLASSIC -> FAST */
    key.key = KEY_ENTER;
    game_handle_event(&key);                              /* Enter steps: FAST -> WILD */
    EXPECT(G.state == GS_TITLE && G.option[OPT_SPEEDUP] == SPEEDUP_WILD,
           "Enter on a value row changes it instead of starting");
    key.key = 'q';
    game_handle_event(&key);
    EXPECT(!G.quit, "Q no longer quits");
    key.key = KEY_ESC;
    game_handle_event(&key);
    EXPECT(!G.quit && G.menu_row == MENU_QUIT, "Esc on the main menu selects QUIT without quitting");
    key.key = KEY_DOWN;
    game_handle_event(&key);                              /* wraps QUIT -> PLAY */
    key.key = KEY_ENTER;
    game_handle_event(&key);
    EXPECT(G.state == GS_SERVE &&
           G.paddles[SIDE_RIGHT].controller == CTRL_NEURAL &&
           G.paddles[SIDE_LEFT].controller == CTRL_HUMAN,
           "PLAY starts a match with the menu's controllers");
    key.key = KEY_DOWN;
    game_handle_event(&key);
    EXPECT(G.menu_row == MENU_PLAY, "arrow keys leave the menu alone once playing");
    key.key = 'q';
    game_handle_event(&key);
    EXPECT(!G.quit && G.state == GS_SERVE, "Q does nothing mid-match");

    /* ---- pause menu ---- */
    key.key = KEY_ESC;
    game_handle_event(&key);
    EXPECT(G.state == GS_PAUSED && G.pause_row == PAUSE_RESUME, "Esc opens the pause menu");
    key.key = KEY_UP;
    game_handle_event(&key);                              /* wraps RESUME -> QUIT */
    EXPECT(G.pause_row == PAUSE_QUIT && !G.act_held[ACT_P2_UP],
           "pause menu navigation does not move a paddle");
    key.key = KEY_UP;
    game_handle_event(&key);                              /* -> MAIN MENU */
    key.key = KEY_ENTER;
    game_handle_event(&key);
    EXPECT(G.state == GS_TITLE && !G.quit, "pause menu MAIN MENU returns to the main menu");
    key.key = KEY_ENTER;
    game_handle_event(&key);                              /* PLAY */
    key.key = 'p';
    game_handle_event(&key);
    key.key = KEY_UP;
    game_handle_event(&key);                              /* -> QUIT */
    key.key = KEY_ENTER;
    game_handle_event(&key);
    EXPECT(G.quit, "pause menu QUIT exits the game");

    /* ---- game-over menu and match options ---- */
    game_init(960, 540, 1234);
    G.headless = true;
    game_set_option(OPT_POINTS, POINTS_5);
    game_start();
    G.paddles[SIDE_RIGHT].score = 4;
    prepare_ball(-BALL_RADIUS - 1, 90, -BALL_SPEED_MIN, 0);
    game_tick();
    EXPECT(G.state == GS_GAMEOVER && G.winner == SIDE_RIGHT && G.over_row == OVER_REMATCH,
           "POINTS TO WIN 5 ends the match at five");
    key = (KeyEvent){ KEY_DOWN, 0, KEY_ACTION_PRESS };
    game_handle_event(&key);
    game_handle_event(&key);                              /* -> QUIT */
    key.key = KEY_ENTER;
    game_handle_event(&key);
    EXPECT(G.quit, "game-over menu QUIT exits the game");

    game_init(960, 540, 1234);
    G.headless = true;
    game_set_option(OPT_SPEEDUP, SPEEDUP_WILD);
    game_set_option(OPT_SERVE, SERVE_SLOW);
    game_set_option(OPT_PADDLE, PADDLE_LARGE);
    game_start();
    EXPECT(G.ball.speed == game_serve_speed() && G.paddles[SIDE_LEFT].h == game_paddle_height() &&
           game_paddle_height() > PADDLE_H,
           "serve speed and paddle size options take effect at the start");
    left = &G.paddles[SIDE_LEFT];
    prepare_ball(left->x + left->w + BALL_RADIUS + 1.0f, left->y + left->h * .5f, -200, 0);
    game_tick();
    EXPECT(G.rally == 1 && fabsf(G.ball.speed - (200.0f + game_speed_gain())) < .01f &&
           game_speed_gain() > BALL_SPEED_GAIN,
           "WILD speed-up adds its gain on every paddle hit");
    prepare_ball(left->x + left->w + BALL_RADIUS + 1.0f, left->y + left->h * .5f,
                 -(BALL_SPEED_MAX - 5.0f), 0);
    game_tick();
    EXPECT(G.ball.speed <= BALL_SPEED_MAX, "speed-up still respects the hard speed cap");
    game_set_option(OPT_SPEEDUP, 99);
    EXPECT(G.option[OPT_SPEEDUP] == SPEEDUP_CLASSIC, "game_set_option clamps to CLASSIC");

    game_init(960, 540, 99);
    game_configure(99, -4, 12);
    EXPECT(G.setup[SIDE_LEFT] == CTRL_HUMAN && G.setup[SIDE_RIGHT] == CTRL_CPU &&
           G.level == LEVEL_NORMAL,
           "game_configure clamps out-of-range setup to the defaults");

    /* ---- a lone human on the right may use W/S ---- */
    game_init(960, 540, 5);
    G.headless = true;
    game_configure(CTRL_CPU, CTRL_HUMAN, LEVEL_EASY);
    game_start();
    float before = G.paddles[SIDE_RIGHT].y;
    KeyEvent w = { 'w', 0, KEY_ACTION_PRESS };
    game_handle_event(&w);
    for (int tick = 0; tick < 5; tick++) game_tick();
    EXPECT(G.paddles[SIDE_RIGHT].y < before,
           "a lone right-side human is driven by W/S");

    /* ---- CPU reaction delay ---- */
    game_init(960, 540, 1234);
    G.headless = true;
    game_configure(CTRL_HUMAN, CTRL_CPU, LEVEL_EASY);
    game_start();
    prepare_ball(100, 20, 300, 0);            /* inbound to the CPU, far off-centre */
    float cpu_y = G.paddles[SIDE_RIGHT].y;
    for (int tick = 0; tick < 10; tick++) game_tick();
    EXPECT(G.paddles[SIDE_RIGHT].y == cpu_y && G.paddles[SIDE_RIGHT].cpu.phase == CPU_REACTING,
           "EASY CPU holds still through its reaction delay");
    for (int tick = 0; tick < 25; tick++) game_tick();   /* reaction <= 22 ticks; arrival ~41 */
    EXPECT(G.ball.vx > 0.0f && G.paddles[SIDE_RIGHT].y < cpu_y &&
           G.paddles[SIDE_RIGHT].cpu.phase == CPU_TRACKING,
           "the CPU tracks toward the ball after reacting");

    /* ---- the whole simulation is in G: a copy replays exactly ---- */
    game_init(960, 540, 777);
    G.headless = true;
    game_configure(CTRL_CPU, CTRL_CPU, LEVEL_HARD);
    game_start();
    for (int tick = 0; tick < 3000; tick++) game_tick();
    GameState saved = G;
    for (int tick = 0; tick < 3000; tick++) game_tick();
    uint64_t first = game_state_digest();
    G = saved;
    for (int tick = 0; tick < 3000; tick++) game_tick();
    EXPECT(game_state_digest() == first,
           "restoring a copied GameState replays CPU play bit-identically");

    /* ---- neural features are mirrored per side ---- */
    game_init(960, 540, 42);
    G.headless = true;
    game_start();
    prepare_ball(100, 60, -250, 80);
    G.paddles[SIDE_LEFT].y = 30;
    G.paddles[SIDE_RIGHT].y = 110;
    G.paddles[SIDE_RIGHT].vy = -40;
    float left_view[POLICY_FEATURES], right_view[POLICY_FEATURES];
    game_policy_features(SIDE_LEFT, left_view);
    G.ball.x = LOGICAL_W - G.ball.x;
    G.ball.vx = -G.ball.vx;
    G.paddles[SIDE_LEFT].y = 110;
    G.paddles[SIDE_LEFT].vy = -40;
    G.paddles[SIDE_RIGHT].y = 30;
    G.paddles[SIDE_RIGHT].vy = 0;
    game_policy_features(SIDE_RIGHT, right_view);
    bool mirrored = true;
    for (int index = 0; index < POLICY_FEATURES; index++)
        if (fabsf(left_view[index] - right_view[index]) > 1e-5f) mirrored = false;
    EXPECT(mirrored && left_view[7] > 0.0f,
           "a mirrored table gives the right side the left side's features");
    EXPECT(game_neural_ready(), "the compiled-in neural policy loads");

    /* ---- --result-file ---- */
    {
        char dir[] = "/tmp/kilix-pong-result-XXXXXX", path[256], text[512] = "";
        EXPECT(mkdtemp(dir) != NULL, "result test directory");
        snprintf(path, sizeof path, "%s/result.json", dir);
        game_init(960, 540, 1234);
        G.headless = true;
        game_configure(CTRL_HUMAN, CTRL_D3, G.level);
        G.d3_model = d3_model_parse("d3:2b");
        game_start();
        G.paddles[SIDE_LEFT].score = 3;
        G.paddles[SIDE_RIGHT].score = game_win_score() - 1;
        prepare_ball(-BALL_RADIUS - 1, 90, -BALL_SPEED_MIN, 0);
        game_tick();
        EXPECT(G.state == GS_GAMEOVER && result_write(path, true), "result file written at game over");
        FILE *file = fopen(path, "r");
        if (file) { size_t got = fread(text, 1, sizeof text - 1, file); text[got] = 0; fclose(file); }
        char want[256];
        snprintf(want, sizeof want, "{\"left\":3,\"right\":%d,\"winner\":\"right\",\"left_controller\":\"human\","
                 "\"right_controller\":\"d3\",\"d3_model\":\"d3:2b\"}\n", game_win_score());
        EXPECT(!strcmp(text, want), "result file names the score, winner, controllers and model");
        game_configure(CTRL_HUMAN, CTRL_CPU, G.level);
        game_start();
        G.paddles[SIDE_LEFT].score = 2;
        EXPECT(result_write(path, false), "result file rewritten on quit");
        file = fopen(path, "r");
        text[0] = 0;
        if (file) { size_t got = fread(text, 1, sizeof text - 1, file); text[got] = 0; fclose(file); }
        EXPECT(!strcmp(text, "{\"left\":2,\"right\":0,\"winner\":null,\"left_controller\":\"human\","
                       "\"right_controller\":\"cpu\",\"d3_model\":null}\n"),
               "an unfinished match has no winner and no D3 model");
        EXPECT(!result_write("/nonexistent-dir/result.json", true), "an unwritable result path fails");
        (void)unlink(path);
        (void)rmdir(dir);
    }
#undef EXPECT

    if (failures) {
        fprintf(stderr, "rules-test: %d failure%s\n", failures,
                failures == 1 ? "" : "s");
        return 1;
    }
    puts("rules-test: all targeted rules passed");
    return 0;
}

static bool ensure_directory(char *path)
{
    if (mkdir(path, 0755) == 0 || errno == EEXIST) return true;
    return false;
}

static bool ensure_directories(char *path)
{
    if (!path || !*path) return false;
    for (char *cursor = path + 1; *cursor; cursor++) {
        if (*cursor != '/') continue;
        *cursor = '\0';
        if (!ensure_directory(path)) return false;
        *cursor = '/';
    }
    return ensure_directory(path);
}

static bool snapshot(const char *directory, const char *filename)
{
    char path[1024];
    if (snprintf(path, sizeof path, "%s/%s", directory, filename) >=
        (int)sizeof path)
        return false;
    render_frame();
    if (!render_dump_ppm(path)) {
        fprintf(stderr, "render-test: cannot write %s: %s\n", path,
                strerror(errno));
        return false;
    }
    return true;
}

static int render_test(unsigned seed, const char *output_directory)
{
    if (!output_directory || !*output_directory) {
        fprintf(stderr,
                "render-test: provide an output directory as the final argument "
                "or KILIX_PONG_RENDER_DIR\n");
        return 2;
    }
    char directory[768];
    (void)snprintf(directory, sizeof directory, "%s", output_directory);
    size_t length = strlen(directory);
    while (length > 1 && directory[length - 1] == '/') directory[--length] = '\0';
    char directory_copy[sizeof directory];
    (void)snprintf(directory_copy, sizeof directory_copy, "%s", directory);
    if (!ensure_directories(directory_copy)) {
        fprintf(stderr, "render-test: cannot create %s: %s\n", directory,
                strerror(errno));
        return 1;
    }

    game_init(960, 540, seed);
    G.headless = true;
    render_init(G.W, G.H);
    if (!render_fb()) return 1;

    bool okay = snapshot(directory, "render_title.ppm");
    game_configure(CTRL_NEURAL, CTRL_D3, LEVEL_HARD);
    G.d3_model = 1;
    G.menu_row = MENU_D3MODEL;
    okay = okay && snapshot(directory, "render_title_menu.ppm");
    game_configure(CTRL_HUMAN, CTRL_CPU, LEVEL_NORMAL);
    G.menu_row = MENU_LEFT;
    game_start();
    okay = okay && snapshot(directory, "render_serve.ppm");

    G.state = GS_PLAYING;
    G.paddles[SIDE_LEFT].controller = CTRL_NEURAL;   /* scoreboard labels */
    G.paddles[SIDE_RIGHT].controller = CTRL_D3;      /* never asked: no network */
    G.ball.active = true;
    G.ball.x = 188;
    G.ball.y = 73;
    G.ball.vx = 210;
    G.ball.vy = -84;
    G.ball.speed = hypotf(G.ball.vx, G.ball.vy);
    G.paddles[SIDE_LEFT].score = 4;
    G.paddles[SIDE_RIGHT].score = 6;
    G.rally = 8;
    for (int index = 0; index < BALL_TRAIL_LEN; index++) {
        G.ball.trail_x[index] = G.ball.x - index * 3.2f;
        G.ball.trail_y[index] = G.ball.y + index * 1.2f;
    }
    G.ball.trail_head = 0;
    for (int index = 0; index < 18; index++) {
        G.particles[index] = (Particle){
            .x = 166 + (index % 6) * 3.2f,
            .y = 84 + (index / 6) * 3.0f,
            .vx = 0, .vy = 0, .life = .5f + index * .01f, .max_life = .8f,
            .color = index & 1 ? 0xf472b6ffU : 0x22d3eeffU, .active = true
        };
    }
    okay = okay && snapshot(directory, "render_playing.ppm");

    G.state = GS_POINT;
    G.flash = .55f;
    okay = okay && snapshot(directory, "render_point.ppm");
    G.state = GS_PAUSED;
    G.flash = 0;
    okay = okay && snapshot(directory, "render_paused.ppm");
    G.state = GS_GAMEOVER;
    G.winner = SIDE_RIGHT;
    G.paddles[SIDE_RIGHT].score = WIN_SCORE;
    okay = okay && snapshot(directory, "render_gameover.ppm");

    render_shutdown();
    if (!okay) return 1;
    printf("render-test: wrote 7 deterministic 960x540 PPMs to %s\n", directory);
    return 0;
}

static int asset_check(void)
{
    bool sink_ready = sound_init();
    bool bank_ready = sound_bank_loaded();
    const char *sink = sound_sink_name();
    printf("asset-check: bank=%s sink=%s sample=%s\n",
           bank_ready ? "loaded" : "missing",
           sink_ready && sink ? sink : "none",
           asset_path("sfx/paddle.wav"));
    sound_shutdown();
    return bank_ready ? 0 : 1;
}

static int sound_test(void)
{
    bool sink_ready = sound_init();
    bool bank_ready = sound_bank_loaded();
    const char *sink = sound_sink_name();
    if (!bank_ready) {
        fprintf(stderr, "sound-test: production WAV bank missing or invalid\n");
        sound_shutdown();
        return 1;
    }
    if (!sink_ready || !sink) {
        puts("sound-test: WAV bank loaded; no pacat, pw-play, aplay, or play sink opened");
        sound_shutdown();
        return 0;
    }

    printf("sound-test: bank loaded; playing 7 cues x 3 variants through %s\n",
           sink);
    static const int delays[SFX_COUNT] = {140, 120, 420, 220, 420, 150, 850};
    for (int cue = 0; cue < SFX_COUNT; cue++) {
        for (int variant = 0; variant < SFX_VARIANTS; variant++) {
            sound_play(cue, .75f, 1.0f);
            sleep_milliseconds(delays[cue]);
        }
    }
    sound_shutdown();
    return 0;
}

/* ---------- D3 checks (no model needed) ---------- */

/* A loopback listener that accepts nothing and answers nothing: the model
   that never replies. Returns its port, or -1. */
static int silent_listener(int *fd_out)
{
    int fd = socket(AF_INET, SOCK_STREAM, 0);
    if (fd < 0) return -1;
    struct sockaddr_in addr;
    memset(&addr, 0, sizeof addr);
    addr.sin_family = AF_INET;
    addr.sin_addr.s_addr = htonl(INADDR_LOOPBACK);
    socklen_t len = sizeof addr;
    if (bind(fd, (struct sockaddr *)&addr, sizeof addr) < 0 || listen(fd, 4) < 0 ||
        getsockname(fd, (struct sockaddr *)&addr, &len) < 0) {
        close(fd);
        return -1;
    }
    *fd_out = fd;
    return ntohs(addr.sin_port);
}

/* Plays `ticks` ticks with D3 on the right; returns the slowest tick (ms). */
static double d3_drive(int ticks)
{
    double worst = 0.0;
    for (int tick = 0; tick < ticks; tick++) {
        game_autopilot();
        double before = monotonic_milliseconds();
        game_tick();
        double spent = monotonic_milliseconds() - before;
        if (spent > worst) worst = spent;
        sleep_milliseconds(1000.0 * TICK_DT);
    }
    return worst;
}

#define EXPECT(condition, label) do { \
    if (condition) printf("PASS: %s\n", label); \
    else { fprintf(stderr, "FAIL: %s\n", label); failures++; } \
} while (0)

static int d3_test(void)
{
    int failures = 0;
    D3Answer a;
    memset(&a, 0, sizeof a);
    a.seq = 77;

    /* ---- parsing ---- */
    const char *good =
        "HTTP/1.1 200 OK\r\nContent-Type: application/json\r\n\r\n"
        "{\"model\":\"d3:2b\",\"answers\":{\"arrive\":{\"type\":\"choice\",\"choice\":\"lower\","
        "\"probabilities\":{\"top\":0.1,\"upper\":0.1,\"middle\":0.2,\"lower\":0.5,\"bottom\":0.1},"
        "\"confidence\":0.3},\"aim\":{\"type\":\"choice\",\"choice\":\"up\",\"probabilities\":"
        "{\"up\":0.6,\"straight\":0.3,\"down\":0.1}}},\"usage\":{\"input_tokens\":1}}";
    EXPECT(d3_parse_response(good, &a) && fabsf(a.arrive[3] - 0.5f) < 1e-4f &&
           fabsf(a.aim[0] - 0.6f) < 1e-4f && a.seq == 77,
           "d3: a well-formed answer parses, keys in order, seq kept");
    const char *loose = "{\"answers\":{\"aim\":{\"probabilities\":{\"down\":2e-1,\"up\":0.4,"
        "\"straight\":0.4}},\"arrive\":{\"probabilities\":{ \"bottom\" : 0.45 , \"top\":0.45,"
        "\"upper\":0.0,\"middle\":0.0,\"lower\":0.0, \"extra\":0.0}}}}";
    EXPECT(d3_parse_response(loose, &a) && fabsf(a.arrive[0] - 0.5f) < 1e-4f &&
           fabsf(a.aim[2] - 0.2f) < 1e-4f,
           "d3: question order, spacing and unknown keys are tolerated; sums renormalize");
    static const char *const garbage[] = {
        "",
        "HTTP/1.1 500 Internal Server Error\r\n\r\n{\"error\":\"model not found\"}",
        "HTTP/1.1 200 OK\r\n\r\nnot json at all",
        "{\"answers\":{\"arrive\":{\"probabilities\":{\"top\":0.2,\"upper\":0.2,\"middle\":0.2,"
        "\"lower\":0.4}},\"aim\":{\"probabilities\":{\"up\":0.3,\"straight\":0.4,\"down\":0.3}}}}",
        "{\"answers\":{\"arrive\":{\"probabilities\":{\"top\":0.2,\"upper\":0.2,\"middle\":0.2,"
        "\"lower\":0.2,\"bottom\":0.2}}}}",
        "{\"answers\":{\"arrive\":{\"probabilities\":{\"top\":nan,\"upper\":0.2,\"middle\":0.2,"
        "\"lower\":0.2,\"bottom\":0.2}},\"aim\":{\"probabilities\":{\"up\":0.3,\"straight\":0.4,\"down\":0.3}}}}",
        "{\"answers\":{\"arrive\":{\"probabilities\":{\"top\":-0.2,\"upper\":0.6,\"middle\":0.2,"
        "\"lower\":0.2,\"bottom\":0.2}},\"aim\":{\"probabilities\":{\"up\":0.3,\"straight\":0.4,\"down\":0.3}}}}",
        "{\"answers\":{\"arrive\":{\"probabilities\":{\"top\":0.9,\"upper\":0.9,\"middle\":0.9,"
        "\"lower\":0.9,\"bottom\":0.9}},\"aim\":{\"probabilities\":{\"up\":0.3,\"straight\":0.4,\"down\":0.3}}}}",
        "{\"answers\":{\"arrive\":{\"probabilities\":{\"top\":0.2,\"top\":0.2,\"middle\":0.2,"
        "\"lower\":0.2,\"bottom\":0.2}},\"aim\":{\"probabilities\":{\"up\":0.3,\"straight\":0.4,\"down\":0.3}}}}",
        "{\"answers\":{\"arrive\":{\"probabilities\":{\"top\":0.2,\"upper\":0.2,\"middle\":0.2,"
        "\"lower\":0.2,\"bottom\":0.2}},\"aim\":{\"probabilities\":{\"up\":\"high\",\"straight\":0.4,\"down\":0.3}}}}",
        "{\"answers\":{\"arrive\":{\"probabilities\":{\"top\":0.2,\"upper\":0.2,\"middle\":0.2,"
        "\"lower\":0.2,\"bottom\":0.2}},\"aim\":{\"probabilities\":{\"up\":0.3,\"straight\":0.4,\"down\":0.3",
    };
    int rejected = 0;
    for (size_t i = 0; i < sizeof garbage / sizeof garbage[0]; i++)
        if (!d3_parse_response(garbage[i], &a)) rejected++;
        else fprintf(stderr, "d3: accepted garbage #%zu\n", i);
    EXPECT(rejected == (int)(sizeof garbage / sizeof garbage[0]),
           "d3: error status, non-JSON, missing/duplicate/NaN/negative/non-numeric "
           "keys, absurd sums and truncation are all rejected");

    /* ---- request body and URLs ---- */
    char body[2048];
    size_t len = d3_build_body("d3:2b", "say \"hi\"\\\n", body, sizeof body);
    EXPECT(len > 0 && strstr(body, "say \\\"hi\\\"\\\\\\n") && strstr(body, "\"arrive\"") &&
           strstr(body, "\"aim\"") && strstr(body, "\"model\":\"d3:2b\""),
           "d3: the request body escapes the state text and asks both questions");
    EXPECT(d3_build_body("d3:2b", "x", body, 64) == 0, "d3: an oversized body is refused");
    char error[96];
    EXPECT(d3_set_url("http://127.0.0.1:11434", false, error, sizeof error) &&
           d3_set_url("http://localhost:11434/", false, error, sizeof error) &&
           d3_set_url("http://[::1]:11434", false, error, sizeof error),
           "d3: loopback URLs are accepted by default");
    EXPECT(!d3_set_url("http://192.168.1.10:11434", false, error, sizeof error) &&
           d3_set_url("http://192.168.1.10:11434", true, error, sizeof error),
           "d3: a remote host needs an explicit --d3-url");
    EXPECT(!d3_set_url("https://127.0.0.1", true, error, sizeof error) &&
           !d3_set_url("http://127.0.0.1:99999", true, error, sizeof error) &&
           !d3_set_url("http://127.0.0.1:11434/v1/x", true, error, sizeof error) &&
           !d3_set_url("http://", true, error, sizeof error),
           "d3: https, bad ports, paths and empty hosts are refused");
    EXPECT(d3_model_parse("d3:27b") == 3 && d3_model_parse("d3:custom") == D3_MODEL_CUSTOM &&
           d3_model_parse("bad\"tag") < 0 && d3_model_parse("") < 0,
           "d3: model tags parse; quotes and empty tags are refused");

    /* ---- the game never waits: a server that never answers ---- */
    int listener = -1;
    int port = silent_listener(&listener);
    char url[64];
    snprintf(url, sizeof url, "http://127.0.0.1:%d", port);
    EXPECT(port > 0 && d3_set_url(url, false, error, sizeof error), "d3: silent listener ready");
    game_init(960, 540, 5);
    G.headless = true;
    game_configure(CTRL_HUMAN, CTRL_D3, LEVEL_NORMAL);
    game_start();
    G.serve_to = SIDE_RIGHT;                         /* first shot comes to D3 */
    G.ball.vx = fabsf(G.ball.vx);
    double worst = d3_drive(120);                    /* two seconds, real time */
    D3Stats st;
    d3_stats(SIDE_RIGHT, &st);
    EXPECT(worst < 20.0 && st.requests >= 1 && st.answers == 0 && st.status == D3_CONNECTING,
           "d3: ticks stay fast while the model is silent (no frame waits on it)");
    printf("      slowest tick %.3f ms over 120 ticks\n", worst);
    double before = monotonic_milliseconds();
    d3_shutdown();
    double stop_ms = monotonic_milliseconds() - before;
    EXPECT(stop_ms < 500.0, "d3: shutdown with a request in flight returns promptly");
    printf("      shutdown took %.1f ms\n", stop_ms);
    close(listener);
    if (failures) { fprintf(stderr, "d3-test: %d failure(s)\n", failures); return 1; }
    printf("d3-test: all checks passed\n");
    return 0;
}
/* Helper-model checks: the answer-line parser, the state text, and -- with
   tools/models/fake_helper.py -- that no frame waits on a helper that never
   answers, that a helper that cannot load sends its side offline, and that
   shutdown stops the helper process. */
static bool pid_alive(const char *pidfile)
{
    FILE *f = fopen(pidfile, "r");
    long pid = 0;
    if (!f) return false;
    bool read = fscanf(f, "%ld", &pid) == 1;
    fclose(f);
    return read && pid > 0 && kill((pid_t)pid, 0) == 0;
}

static int model_test(int argc, char **argv)
{
    int failures = 0;
    D3Answer a;
    memset(&a, 0, sizeof a);
    a.seq = 77;
    EXPECT(model_parse_line("ANS 513 72 down", 513, &a) && a.has_target &&
           fabsf(a.target - 0.72f) < 1e-6f && a.arrive[3] == 1.0f && a.aim[2] == 1.0f &&
           a.seq == 77, "model: a good answer line parses to a height, bin and aim");
    EXPECT(model_parse_line("ANS 1 100 up", 1, &a) && a.arrive[4] == 1.0f &&
           model_parse_line("ANS 1 0 straight", 1, &a) && a.arrive[0] == 1.0f,
           "model: 0 and 100 are the ends of the edge");
    static const char *const bad[] = {
        "ANS 512 72 down", "ANS 513 101 down", "ANS 513 -1 up", "ANS 513 +5 up",
        "ANS 513 072 up", "ANS 513 72 sideways", "ANS 513 72", "ANS 513 72 up x",
        "BAD 513 no tool call", "ANS 513 7.5 up", "", "ANS", "READY needle2",
        "ANS 513 72 UP"
    };
    int rejected = 0;
    for (size_t i = 0; i < sizeof bad / sizeof bad[0]; i++) {
        if (!model_parse_line(bad[i], 513, &a)) rejected++;
        else fprintf(stderr, "model: accepted '%s'\n", bad[i]);
    }
    EXPECT(rejected == (int)(sizeof bad / sizeof bad[0]),
           "model: wrong sequence, out of range, signs, leading zeros, bad aim, "
           "missing or extra fields and BAD lines are unusable");

    game_init(960, 540, 5);
    G.headless = true;
    game_configure(CTRL_HUMAN, CTRL_NEEDLE2, LEVEL_NORMAL);
    game_start();
    G.serve_to = SIDE_RIGHT;
    G.ball.vx = fabsf(G.ball.vx);
    char text[D3_STATE_TEXT_MAX];
    game_model_state_text(SIDE_RIGHT, text, sizeof text);
    EXPECT(strstr(text, "will arrive at your edge") && strstr(text, "The opponent paddle is") &&
           strlen(text) < 200, "model: the state text states the arrival point, briefly");
    EXPECT(!strcmp(game_controller_name(CTRL_NEEDLE2), "NEEDLE2") &&
           !strcmp(game_controller_name(CTRL_NEEDLE3), "NEEDLE3") &&
           !strcmp(game_controller_name(CTRL_LFM2), "LFM2") &&
           !strcmp(model_backend_name(CTRL_LFM2), "lfm2") &&
           !strcmp(game_controller_name(CTRL_QWEN), "QWEN") &&
           !strcmp(model_backend_name(CTRL_QWEN), "qwen"),
           "model: controller and backend names");

    /* The remembered setup keeps model players, in a scratch data home. */
    char home[] = "/tmp/kilix-pong-settings.XXXXXX";
    if (mkdtemp(home)) {
        const char *old = getenv("XDG_DATA_HOME");
        char *saved = old ? strdup(old) : NULL;
        setenv("XDG_DATA_HOME", home, 1);
        game_configure(CTRL_NEEDLE3, CTRL_LFM2, LEVEL_HARD);
        settings_save();
        game_configure(CTRL_HUMAN, CTRL_CPU, LEVEL_NORMAL);
        settings_load();
        EXPECT(G.setup[SIDE_LEFT] == CTRL_NEEDLE3 && G.setup[SIDE_RIGHT] == CTRL_LFM2 &&
               G.level == LEVEL_HARD, "model: the remembered setup keeps model players");
        if (saved) { setenv("XDG_DATA_HOME", saved, 1); free(saved); }
        else unsetenv("XDG_DATA_HOME");
        char command[96];
        snprintf(command, sizeof command, "rm -rf '%s'", home);
        if (system(command) != 0) fprintf(stderr, "model: could not remove %s\n", home);
    } else {
        EXPECT(false, "model: scratch data home");
    }

    const char *fake = argc > 2 ? argv[2] : "tools/models/fake_helper.py";
    if (access(fake, R_OK) != 0) {
        fprintf(stderr, "FAIL: model: fake helper %s not found\n", fake);
        return 1;
    }
    char prefix[64], pidfile[80];
    snprintf(prefix, sizeof prefix, "/tmp/kilix-pong-model-test.%ld", (long)getpid());
    snprintf(pidfile, sizeof pidfile, "%s.needle3", prefix);
    model_set_helper(fake);
    setenv("KILIX_PONG_FAKE_NEEDLE2", "fail", 1);   /* left: cannot load */
    setenv("KILIX_PONG_FAKE_NEEDLE3", "hang", 1);   /* right: never answers */
    setenv("KILIX_PONG_FAKE_PIDFILE", prefix, 1);
    game_init(960, 540, 5);
    G.headless = true;
    game_configure(CTRL_NEEDLE2, CTRL_NEEDLE3, LEVEL_NORMAL);
    game_start();
    G.serve_to = SIDE_RIGHT;
    G.ball.vx = fabsf(G.ball.vx);
    double worst = d3_drive(150);                    /* 2.5 s, real time */
    D3Stats left, right;
    d3_stats(SIDE_LEFT, &left);
    d3_stats(SIDE_RIGHT, &right);
    EXPECT(worst < 20.0 && right.requests >= 1 && right.answers == 0 &&
           right.status == D3_CONNECTING,
           "model: ticks stay fast while the helper is silent (no frame waits on it)");
    printf("      slowest tick %.3f ms over 150 ticks\n", worst);
    EXPECT(left.status == D3_OFFLINE && strstr(left.last_error, "not installed") &&
           !strcmp(game_d3_label(SIDE_LEFT), "NEEDLE2 OFFLINE"),
           "model: a helper that cannot load is NEEDLE2 OFFLINE with its reason");
    printf("      left: %s\n", left.last_error);
    bool alive = pid_alive(pidfile);
    double before = monotonic_milliseconds();
    d3_shutdown();
    double stop_ms = monotonic_milliseconds() - before;
    EXPECT(alive && !pid_alive(pidfile),
           "model: the helper process runs during play and is gone after shutdown");
    EXPECT(stop_ms < 700.0, "model: shutdown with a question in flight returns promptly");
    printf("      shutdown took %.1f ms\n", stop_ms);
    unlink(pidfile);
    snprintf(pidfile, sizeof pidfile, "%s.needle2", prefix);
    unlink(pidfile);
    if (failures) { fprintf(stderr, "model-test: %d failure(s)\n", failures); return 1; }
    printf("model-test: all checks passed\n");
    return 0;
}
#undef EXPECT

static void usage(void)
{
    puts("kilix-pong - luminous paddle-ball arcade for Kitty terminals\n"
         "\nusage: kilix-pong [option]\n"
         "  (no option)                         play interactively\n"
         "  --left C --right C --level L        play with this setup\n"
         "                                      C: human|cpu|neural|d3|needle2|needle3|lfm2|qwen\n"
         "                                      L: easy|normal|hard\n"
         "  --d3-model M --d3-url U             D3 model (d3:2b|d3:4b|d3:9b|d3:27b)\n"
         "                                      and server (default " D3_DEFAULT_URL ")\n"
         "  --model-helper PATH                 helper for needle2/needle3/lfm2/qwen\n"
         "  --result-file PATH                  write the match result as JSON when a\n"
         "                                      match ends (or on quit, winner null)\n"
         "  --speedup S --serve V --points N --paddle P   match options\n"
         "                                      S: off|classic|fast|wild\n"
         "                                      V: slow|classic|fast  N: 5|7|11|15|21\n"
         "                                      P: small|classic|large\n"
         "  --rules-test                        targeted gameplay regressions\n"
         "  --ai-test                           CPU-level and neural tournaments\n"
         "  --selftest [seed] [ticks]           deterministic simulation\n"
         "  --render-test [seed] [directory]    write seven PPM fixtures\n"
         "  --asset-check                       validate runtime WAV discovery\n"
         "  --match L R LEVEL SEED GAMES [F]    headless tournament, JSON summary;\n"
         "                                      F: --d3-model --d3-url --model-helper\n"
         "                                         --d3-pace --points\n"
         "  --d3-test                           D3 parser, URL and no-wait checks\n"
         "  --model-test                        helper-model parser and no-wait checks\n"
         "  --sound-test                        play every production cue variant\n"
         "  --version                           print version\n"
         "  --help                              show this help\n"
         "\nenvironment:\n"
         "  KILIX_PONG_ASSETS=/path             override asset root\n"
         "  KILIX_PONG_RENDER_DIR=/path         render-test output directory\n"
         "  KILIX_PONG_SKIP_PROBE=1             skip Kitty graphics query\n"
         "  KILIX_PONG_MODEL_HELPER=/path       helper script for the model players\n"
         "  KILIX_PONG_MODEL_ASSETS=/path       installed model files (default\n"
         "                                      ~/.local/gpu_terminal/kilix/data/desktop-apps/assets)\n"
         "  KILIX_PONG_PYTHON=python3           interpreter for the helper\n"
         "\ncontrols:\n"
         "  W/S player 1   Up/Down player 2   P/Esc pause menu   M sound\n"
         "  menus: Up/Down select, Left/Right change, Enter confirm;\n"
         "  quit from the main, pause or game-over menu (Ctrl+C also exits)");
}

int main(int argc, char **argv)
{
    asset_paths_init();
    if (argc == 1) return run_interactive();
    static const char *const option_flags[OPT_COUNT] = {
        "--speedup", "--serve", "--points", "--paddle"
    };
    bool setup_flag = !strcmp(argv[1], "--left") || !strcmp(argv[1], "--right") ||
                      !strcmp(argv[1], "--level") || !strcmp(argv[1], "--d3-model") ||
                      !strcmp(argv[1], "--d3-url") || !strcmp(argv[1], "--result-file") ||
                      !strcmp(argv[1], "--model-helper");
    for (int option = 0; option < OPT_COUNT; option++)
        if (!strcmp(argv[1], option_flags[option])) setup_flag = true;
    if (setup_flag) {
        for (int index = 1; index < argc; index += 2) {
            const char *value = index + 1 < argc ? argv[index + 1] : NULL;
            int parsed = -1, slot = -1;
            int consumed = d3_flag(argv[index], value);
            if (consumed < 0) return 2;
            if (consumed) continue;
            if (!strcmp(argv[index], "--result-file") && value && *value) {
                cli_result_file = value;
                continue;
            }
            if (!strcmp(argv[index], "--left")) slot = 0, parsed = parse_controller(value);
            else if (!strcmp(argv[index], "--right")) slot = 1, parsed = parse_controller(value);
            else if (!strcmp(argv[index], "--level")) slot = 2, parsed = parse_level(value);
            else
                for (int option = 0; option < OPT_COUNT; option++)
                    if (!strcmp(argv[index], option_flags[option]))
                        slot = 3 + option, parsed = parse_option(option, value);
            if (slot < 0 || parsed < 0) {
                fprintf(stderr, "kilix-pong: bad setup option '%s %s'\n",
                        argv[index], value ? value : "");
                usage();
                return 2;
            }
            cli_setup[slot] = parsed;
        }
        return run_interactive();
    }
    if (!strcmp(argv[1], "--help") || !strcmp(argv[1], "-h")) {
        usage();
        return 0;
    }
    if (!strcmp(argv[1], "--version")) {
        puts("kilix-pong " VERSION);
        return 0;
    }
    if (!strcmp(argv[1], "--rules-test")) return rules_test();
    if (!strcmp(argv[1], "--selftest")) {
        unsigned seed = argc > 2 ? (unsigned)strtoul(argv[2], NULL, 10) : 1337;
        int ticks = argc > 3 ? atoi(argv[3]) : 12000;
        return selftest(seed, ticks);
    }
    if (!strcmp(argv[1], "--render-test")) {
        unsigned seed = argc > 2 ? (unsigned)strtoul(argv[2], NULL, 10) : 1337;
        const char *directory = argc > 3 ? argv[3] :
                                getenv("KILIX_PONG_RENDER_DIR");
        return render_test(seed, directory);
    }
    if (!strcmp(argv[1], "--asset-check")) return asset_check();
    if (!strcmp(argv[1], "--match")) return match_command(argc, argv);
    if (!strcmp(argv[1], "--ai-test")) return ai_test();
    if (!strcmp(argv[1], "--sound-test")) return sound_test();
    if (!strcmp(argv[1], "--d3-test")) return d3_test();
    if (!strcmp(argv[1], "--model-test")) return model_test(argc, argv);
    fprintf(stderr, "kilix-pong: unknown option '%s'\n", argv[1]);
    usage();
    return 2;
}

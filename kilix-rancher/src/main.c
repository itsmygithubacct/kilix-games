#include "kilix.h"
#include "kilix_game_audio.h"     /* kilix_game_data_root_from_executable */
#include "kilix_game_runtime.h"

#include <errno.h>
#include <limits.h>
#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>
#include <time.h>
#include <unistd.h>

static char asset_root[768] = "assets";

#define SELFTEST_WEEKS_MAX 1000000

static bool parse_unsigned_argument(const char *text, unsigned *value)
{
    char *end = NULL;
    unsigned long parsed;

    if (!text || !text[0] || text[0] == '-') return false;
    errno = 0;
    parsed = strtoul(text, &end, 10);
    if (errno == ERANGE || !end || *end != '\0' || parsed > UINT_MAX)
        return false;
    *value = (unsigned)parsed;
    return true;
}

static bool parse_weeks_argument(const char *text, int *value)
{
    char *end = NULL;
    long parsed;

    if (!text || !text[0]) return false;
    errno = 0;
    parsed = strtol(text, &end, 10);
    if (errno == ERANGE || !end || *end != '\0' || parsed < 1 ||
        parsed > SELFTEST_WEEKS_MAX)
        return false;
    *value = (int)parsed;
    return true;
}


unsigned rng_next(void)
{
    unsigned value = G.rng;
    if (!value) value = 0xA341316Cu;
    value ^= value << 13;
    value ^= value >> 17;
    value ^= value << 5;
    G.rng = value;
    return value;
}

int rng_range(int low, int high)
{
    if (high <= low) return low;
    return low + (int)(rng_next() % (unsigned)(high - low + 1));
}

void asset_paths_init(void)
{
    (void)kilix_game_data_root_from_executable(
        "KILIX_RANCHER_ASSETS", "assets", "../share/kilix-rancher/assets",
        asset_root, sizeof asset_root);
}

const char *asset_path(const char *relative)
{
    static char buffers[6][1024];
    static int index;
    index = (index + 1) % 6;
    snprintf(buffers[index], sizeof buffers[index], "%s/%s",
             asset_root, relative);
    return buffers[index];
}

static bool ensure_directory(const char *path)
{
    if (mkdir(path, 0777) == 0) return true;
    if (errno != EEXIST) return false;
    struct stat status;
    return stat(path, &status) == 0 && S_ISDIR(status.st_mode);
}

static bool ensure_path(const char *path)
{
    char copy[768];
    if (strlen(path) >= sizeof copy) return false;
    snprintf(copy, sizeof copy, "%s", path);
    size_t length = strlen(copy);
    while (length > 1 && copy[length - 1] == '/') copy[--length] = '\0';
    for (char *cursor = copy + 1; *cursor; cursor++) {
        if (*cursor != '/') continue;
        *cursor = '\0';
        if (!ensure_directory(copy)) return false;
        *cursor = '/';
    }
    return ensure_directory(copy);
}

static double frame_cpu_seconds, frame_cpu_max, frame_cpu_min = 1e9;
static int frame_count;

static double cpu_now(void)
{
    struct timespec ts;
    clock_gettime(CLOCK_THREAD_CPUTIME_ID, &ts);
    return (double)ts.tv_sec + (double)ts.tv_nsec * 1e-9;
}

static bool dump_named(const char *directory, const char *name)
{
    char path[1024];
    snprintf(path, sizeof path, "%s/%s", directory, name);
    render_frame();                 /* warm caches, as in live play */
    double t0 = cpu_now();
    render_frame();
    double spent = cpu_now() - t0;
    frame_cpu_seconds += spent;
    if (spent > frame_cpu_max) frame_cpu_max = spent;
    if (spent < frame_cpu_min) frame_cpu_min = spent;
    frame_count++;
    if (!render_dump_ppm(path)) {
        fprintf(stderr, "render-test: could not write %s\n", path);
        return false;
    }
    return true;
}

/* Put a screen up as if it had been open a while (no entry wipe). */
static void show(Screen screen)
{
    G.screen = screen;
    G.screen_time = 1.0f;
    G.paused = false;
    G.toast[0] = '\0';
    G.toast_timer = 0.0f;
}

static void stage_event(EventKind kind, const char *title, const char *detail)
{
    memset(&G.event, 0, sizeof G.event);
    G.event.kind = kind;
    G.event.duration = 1.6f;
    G.event.timer = 1.6f;
    G.event.success = true;
    snprintf(G.event.title, sizeof G.event.title, "%s", title);
    snprintf(G.event.detail, sizeof G.event.detail, "%s", detail);
    show(SCREEN_EVENT);
}

static int stage_failures;

static void stage_battle(int opponent)
{
    G.screen = SCREEN_ARENA;
    game_start_battle(opponent);
    if (G.screen != SCREEN_BATTLE) {
        fprintf(stderr, "render-test: rival %d did not open a battle\n", opponent);
        stage_failures++;
    }
    G.screen_time = 1.0f;
    G.time += 1.0f;               /* fresh frame clock: no stale particles */
}

static int render_test(const char *directory, unsigned seed)
{
    if (!ensure_path(directory)) {
        fprintf(stderr, "render-test: could not create %s: %s\n",
                directory, strerror(errno));
        return 1;
    }
    game_init(seed, true);
    G.headless = true;
    /* Snapshots never touch real saves: point the data directory at the
     * output folder's (absent) subdirectory and suppress autosaves. */
    snprintf(G.data_dir, sizeof G.data_dir, "%s", directory);
    G.save_override = false;
    game_set_autosave_suppressed(true);
    memset(&G.hall, 0, sizeof G.hall);
    char error[256];
    if (!render_init(960, 540, error, sizeof error)) {
        fprintf(stderr, "render-test: %s\n", error);
        return 1;
    }
    int failures = 0;
    int shots = 0;
#define SHOT(name) do { failures += !dump_named(directory, name); shots++; } while (0)

    G.screen_time = 1.0f;
    SHOT("render_01_title.ppm");
    show(SCREEN_NAMING);
    snprintf(G.name_input, sizeof G.name_input, "Ember");
    G.name_len = 5;
    SHOT("render_02_naming.ppm");
    game_new_ranch("Ember");
    G.total_weeks = 14;
    G.kilix.age_weeks = 14;
    G.money = 1840;
    G.kilix.total_wins = 2;
    G.beaten = 1u;
    G.kilix.rank_wins = 1;
    G.drill_xp[2] = 8;
    G.drill_xp[4] = 3;
    show(SCREEN_RANCH);
    G.first_visit = false;
    SHOT("render_03_ranch.ppm");
    show(SCREEN_TRAINING);
    G.drill_cursor = 2;
    SHOT("render_04_training.ppm");
    show(SCREEN_CARE);
    G.care_cursor = 1;
    SHOT("render_05_care.ppm");
    show(SCREEN_ARENA);
    G.arena_cursor = 1;
    SHOT("render_06_arena.ppm");

    G.moves_known = 0x27u;
    stage_battle(1);
    SHOT("render_07_battle_ready.ppm");
    G.battle.phase = BATTLE_ACTIVE;
    G.battle.timer = 41.3f;
    G.battle.player_guts = 82;
    G.battle.enemy_guts = 44;
    G.battle.distance = 0.34f;
    G.battle.player_hp = G.battle.player_max_hp * 0.72f;
    G.battle.enemy_hp = G.battle.enemy_max_hp * 0.55f;
    G.battle.enemy_pending = 0;
    G.battle.enemy_windup_total = 0.6f;
    G.battle.enemy_windup = 0.25f;
    G.battle.selected_move = 1;
    snprintf(G.battle.callout, sizeof G.battle.callout, "Bramblit winds up Thorn Shove!");
    G.battle.callout_timer = 1.0f;
    SHOT("render_08_battle_windup.ppm");
    G.battle.enemy_windup = 0.0f;
    G.battle.enemy_pending = -1;
    G.battle.player_anim = 0.18f;
    G.battle.player_anim_move = 1;
    G.battle.hurt_enemy = 0.2f;
    G.battle.shake = 0.0f;
    battle_fx(FX_CRIT, 1, 48);
    render_frame();
    G.time += 0.12f;
    snprintf(G.battle.callout, sizeof G.battle.callout, "BLAZE! Ember Pounce for 48!");
    SHOT("render_09_battle_impact.ppm");

    stage_event(EVENT_TRAIN, "Lantern Lesson",
                "A brilliant run! Flame +9 and Focus +4. The two of you found a new "
                "rhythm. Drill mastery rose to level 3!");
    G.event.index = 2;
    G.event.great = true;
    G.event.primary = DRILLS[2].primary;
    G.event.secondary = DRILLS[2].secondary;
    G.event.gain_primary = 9;
    G.event.gain_secondary = 4;
    SHOT("render_10_training_result.ppm");
    show(SCREEN_JOURNAL);
    G.journal_page = 4;
    SHOT("render_11_journal.ppm");
    show(SCREEN_CHAMPION);
    SHOT("render_12_champion.ppm");

    struct { MinigameType type; int rounds; int drill; const char *file; } drills[] = {
        {MG_TIMING,   3, 1, "render_13_drill_timing.ppm"},
        {MG_REACTION, 3, 4, "render_14_drill_reaction.ppm"},
        {MG_MEMORY,   3, 5, "render_15_drill_memory.ppm"},
        {MG_MASH,     1, 2, "render_16_drill_mash.ppm"},
        {MG_HOLD,     1, 3, "render_17_drill_hold.ppm"},
        {MG_RHYTHM,   RHY_BEATS, 0, "render_18_drill_rhythm.ppm"},
    };
    for (size_t i = 0; i < sizeof drills / sizeof drills[0]; i++) {
        show(SCREEN_DRILL);
        memset(&G.minigame, 0, sizeof G.minigame);
        G.minigame.phase = 1;
        G.minigame.type = drills[i].type;
        G.minigame.drill = drills[i].drill;
        G.minigame.level = 3;
        G.minigame.rounds = drills[i].rounds;
        G.minigame.round = 1;
        G.minigame.clock = drills[i].type == MG_RHYTHM ? 1.55f : 0.3f;
        G.minigame.marker = 0.56f;
        G.minigame.target = 0.5f;
        G.minigame.half = 0.14f;
        G.minigame.cue_live = true;
        G.minigame.showing = drills[i].type == MG_MEMORY;
        G.minigame.seq_len = 4;
        G.minigame.seq[0] = 0; G.minigame.seq[1] = 2;
        G.minigame.seq[2] = 1; G.minigame.seq[3] = 3;
        G.minigame.seq_pos = 2;
        G.minigame.taps = 13;
        G.minigame.taps_target = 20;
        G.minigame.streak = 2;
        G.minigame.feedback = 0.4f;
        snprintf(G.minigame.banner, sizeof G.minigame.banner, "GREAT");
        SHOT(drills[i].file);
    }
    struct { MinigameType type; int drill; const char *file; } info[] = {
        {MG_TIMING,   1, "render_19_info_timing.ppm"},
        {MG_REACTION, 4, "render_20_info_reaction.ppm"},
        {MG_MEMORY,   5, "render_21_info_memory.ppm"},
        {MG_MASH,     2, "render_22_info_mash.ppm"},
        {MG_HOLD,     3, "render_23_info_hold.ppm"},
        {MG_RHYTHM,   0, "render_24_info_rhythm.ppm"},
    };
    for (size_t i = 0; i < sizeof info / sizeof info[0]; i++) {
        show(SCREEN_DRILL);
        memset(&G.minigame, 0, sizeof G.minigame);
        G.minigame.phase = 0;
        G.minigame.type = info[i].type;
        G.minigame.drill = info[i].drill;
        G.minigame.level = 2;
        G.minigame.clock = 0.3f;
        SHOT(info[i].file);
    }

    G.money = 1500;
    show(SCREEN_ACADEMY);
    G.academy_phase = 0;
    G.academy_cursor = 1;
    SHOT("render_25_academy.ppm");
    G.academy_phase = 1;
    G.academy_choice = 1;
    G.academy_clock = 0.9f;
    SHOT("render_26_academy_train.ppm");
    G.academy_phase = 0;
    show(SCREEN_DOJO);
    G.dojo_cursor = 2;
    G.moves_known = 0x3u;
    SHOT("render_27_dojo.ppm");
    stage_event(EVENT_RENT, "Rent Collected",
                "The ranch collector calls. Rent of 1000 G is paid up front for the "
                "coming month. Vault holds 0 G, coffers 840 G.");
    G.event.money_delta = -1000;
    SHOT("render_28_rent.ppm");
    stage_event(EVENT_EVICTION, "Eviction Notice",
                "Rent of 1000 G came due and the coffers ran dry. Ember and you must "
                "leave the ranch. Their story joins the Hall of Embers.");
    G.event.success = false;
    SHOT("render_29_eviction.ppm");
    show(SCREEN_BANK);
    G.money = 650;
    G.bank = 800;
    G.rent_paid_weeks = 16;
    G.bank_cursor = 1;
    SHOT("render_30_bank.ppm");

    /* New in 1.0: menus, overlays, cups, legacy and the seasons. */
    show(SCREEN_SETTINGS);
    G.return_screen = SCREEN_TITLE;
    G.settings_cursor = 0;
    SHOT("render_31_settings.ppm");
    show(SCREEN_HELP);
    SHOT("render_32_help.ppm");
    {
        static const char *names[] = { "Cinder", "Pyra", "Ember", "Soot", "Wick", "Flint" };
        for (int i = 0; i < 6; i++) {
            HallEntry e;
            memset(&e, 0, sizeof e);
            snprintf(e.name, sizeof e.name, "%s", names[i]);
            e.generation = 1 + i % 3;
            e.weeks = 150 + i * 13;
            e.rank = 5 - i;
            e.wins = 30 - i * 4;
            e.losses = 4 + i;
            e.cups = 3 - i / 2;
            e.score = 9000 - i * 1300;
            e.difficulty = i % 3;
            e.cause = i == 5;
            (void)hall_insert(&G.hall, &e);
        }
        G.last_hall_rank = 2;
        G.trophies[0] = 2;
        G.trophies[2] = 4;
    }
    show(SCREEN_HALL);
    SHOT("render_33_hall.ppm");
    show(SCREEN_RANCH);
    G.paused = true;
    G.pause_cursor = 1;
    SHOT("render_34_pause.ppm");
    G.paused = false;
    G.total_weeks = WEEKS_PER_SEASON - 1;
    G.kilix.age_weeks = G.total_weeks;
    show(SCREEN_ARENA);
    G.arena_cursor = OPPONENT_COUNT;
    SHOT("render_35_cup.ppm");
    G.happening = 3;
    life_present_happening();
    G.screen_time = 1.0f;
    SHOT("render_36_happening.ppm");
    G.heir_parent = G.kilix;
    stage_event(EVENT_RETIREMENT, "A Well-Earned Rest",
                "After 171 weeks of training, matches and naps, Ember is ready to rest "
                "by the hearth for good. A young kit with the same spark is waiting to "
                "carry on the legacy.");
    SHOT("render_37_retirement.ppm");
    G.legacy_naming = true;
    G.name_len = 0;
    G.name_input[0] = '\0';
    show(SCREEN_NAMING);
    G.time = 0.2f;
    SHOT("render_38_heir.ppm");
    G.legacy_naming = false;

    /* Open every league so the later battles can be staged. */
    G.kilix.rank = RANK_COUNT - 1;
    G.beaten = 0xFFFFFFFFu;
    stage_battle(1);
    G.battle.phase = BATTLE_FINISHED;
    G.battle.winner = 1;
    G.battle.enemy_hp = 0.0f;
    G.battle.intro_timer = 1.0f;
    G.battle.hits_landed = 9;
    G.battle.hits_taken = 4;
    G.battle.parries = 2;
    G.battle.crits = 1;
    SHOT("render_39_battle_victory.ppm");
    stage_battle(4);
    G.battle.phase = BATTLE_ACTIVE;
    G.battle.distance = 0.22f;
    G.battle.player_guard = GUARD_TIME - 0.05f;
    G.battle.guard_age = 0.05f;
    G.battle.enemy_anim = 0.2f;
    G.battle.enemy_stagger = 0.6f;
    battle_fx(FX_PARRY, 0, 0);
    render_frame();
    G.time += 0.1f;
    SHOT("render_40_battle_parry.ppm");
    stage_battle(7);
    G.battle.phase = BATTLE_COUNTDOWN;
    G.battle.countdown = 1.2f;
    SHOT("render_41_battle_countdown.ppm");

    G.total_weeks = 30;              /* Harvestglow */
    show(SCREEN_RANCH);
    SHOT("render_42_ranch_harvest.ppm");
    G.total_weeks = 40;              /* Frostfall */
    G.kilix.hunger = 80;
    show(SCREEN_RANCH);
    SHOT("render_43_ranch_frost.ppm");
    show(SCREEN_CREDITS);
    SHOT("render_44_credits.ppm");

    /* The same frames at the smallest and a large framebuffer. */
    render_resize(640, 360);
    G.total_weeks = 3;
    show(SCREEN_RANCH);
    SHOT("render_45_small_ranch.ppm");
    stage_battle(10);
    G.battle.phase = BATTLE_ACTIVE;
    G.battle.distance = 0.5f;
    SHOT("render_46_small_battle.ppm");
    render_resize(1440, 900);
    show(SCREEN_TITLE);
    SHOT("render_47_large_title.ppm");

    /* At the closest range, a double lunge would cover the player. */
    render_resize(960, 540);
    stage_battle(16);
    G.battle.phase = BATTLE_ACTIVE;
    G.battle.distance = 0.0f;
    G.battle.enemy_anim = 0.18f;
    SHOT("render_48_close_lunge.ppm");
    G.battle.enemy_anim = 0.0f;
    G.battle.phase = BATTLE_FINISHED;
    G.battle.winner = 1;
    G.battle.enemy_hp = 0.0f;
    G.battle.intro_timer = 0.0f;
    SHOT("render_49_rival_rest.ppm");
    stage_battle(13);
    G.battle.phase = BATTLE_ACTIVE;
    G.battle.distance = 0.0f;
    G.battle.player_anim = G.battle.enemy_anim = 0.18f;
    SHOT("render_50_crossing_attacks.ppm");
#undef SHOT

    render_shutdown();
    failures += stage_failures;
    if (failures) {
        fprintf(stderr, "render-test: %d snapshot(s) failed\n", failures);
        return 1;
    }
    printf("PASS: wrote %d visual snapshots to %s (frame CPU mean %.1f ms, "
           "min %.1f, max %.1f)\n", shots, directory,
           frame_count ? frame_cpu_seconds * 1000.0 / frame_count : 0.0,
           frame_count ? frame_cpu_min * 1000.0 : 0.0, frame_cpu_max * 1000.0);
    return 0;
}

static void print_help(void)
{
    printf("kilix-rancher " KILIX_RANCHER_VERSION
           " - an original fire-kitten raising game for graphics terminals\n\n"
           "Usage:\n"
           "  ./kilix-rancher                    Play in a Kitty-graphics terminal\n"
           "  ./kilix-rancher --selftest [seed] [weeks]\n"
           "  ./kilix-rancher --render-test [directory] [seed]\n"
           "  ./kilix-rancher --validate-assets\n"
           "  ./kilix-rancher --version\n"
           "  ./kilix-rancher --help\n\n"
           "Controls:\n"
           "  Arrows / WASD    Move the cursor (Left/Right step in a battle)\n"
           "  Enter / Space    Confirm; use the picked battle move\n"
           "  1-6              Call a battle move directly\n"
           "  G / X / Tab      Guard in battle (an early guard parries)\n"
           "  V                Auto-battle in a match; save on the ranch\n"
           "  Esc / P          Back, or the pause menu while playing\n"
           "  F1 / ?           Controls     J  Field guide     H  Hall of Embers\n"
           "  M                Sound on/off  Q  Quit (title and ranch)\n"
           "  Mouse            Hover picks a row, click confirms; click keycaps\n"
           "  Gamepad          D-pad/stick move, A confirm, B back, X guard,\n"
           "                   Y auto-battle, Start pause\n\n"
           "Environment:\n"
           "  KILIX_RANCHER_ASSETS=/path   Override the asset directory\n"
           "  KILIX_RANCHER_DATA=/path     Keep saves, hall and settings here\n"
           "                               (default: $XDG_DATA_HOME/kilix-rancher)\n"
           "  KILIX_RANCHER_SAVE=/path     Override the ranch save file only\n"
           "  KILIX_RANCHER_SKIP_PROBE=1   Skip the Kitty graphics probe\n");
}

/* ---- interactive session over the shared kilix-game-kit host ----------- */

typedef struct {
    unsigned seed;
    bool started;              /* app_start ran: the terminal came up */
    int64_t next_present_ns;   /* 30 fps presentation pacing */
    kittyin_gamepads pads;
    bool pads_open;
    int axis_state[2];         /* last stick/d-pad direction per axis */
    char error[256];           /* start-up failure detail, printed after run */
} AppState;

/* minigame.c asks this while counting mash-drill taps; only genuine presses
 * may count there while auto-repeat stays welcome everywhere else. */
static bool app_key_repeat;

bool input_key_repeated(void)
{
    return app_key_repeat;
}

static int game_key_from_event(const kittykb_event *event)
{
    switch (event->key) {
    case KITTYKB_KEY_ENTER: return KEY_ENTER;
    case KITTYKB_KEY_BACKSPACE: return KEY_BACKSPACE;
    case KITTYKB_KEY_TAB: return KEY_TAB;
    case KITTYKB_KEY_ESCAPE: return KEY_ESC;
    case KITTYKB_KEY_UP: return KEY_UP;
    case KITTYKB_KEY_DOWN: return KEY_DOWN;
    case KITTYKB_KEY_LEFT: return KEY_LEFT;
    case KITTYKB_KEY_RIGHT: return KEY_RIGHT;
    case KITTYKB_KEY_F1: return KEY_HELP;
    default: return event->key <= 0x7fU ? (int)event->key : -1;
    }
}

/* ---- KILIX_RANCHER_TRACE: a line log for terminal-level tests ------------
 * Screen changes with the hotspots drawn on them (in terminal pixels, as a
 * pixel mouse report would carry them) and every mouse press with the
 * hotspot it hit. tests/pty_mouse_check.py drives the game by these. */
static FILE *trace_file;
static int trace_screen = -1;
static int trace_hot_count = -1;

static const char *const SCREEN_TRACE_NAMES[SCREEN_COUNT] = {
    "title", "naming", "ranch", "training", "care", "arena", "battle",
    "event", "journal", "credits", "champion", "drill", "academy", "dojo",
    "bank", "settings", "help", "hall",
};

static void trace_open(void)
{
    const char *path = getenv("KILIX_RANCHER_TRACE");
    if (path && *path && (trace_file = fopen(path, "a")) != NULL)
        setvbuf(trace_file, NULL, _IOLBF, 0);
}

static void trace_frame(kittyts_session *terminal)
{
    if (!trace_file || ((int)G.screen == trace_screen &&
                        G.hot_count == trace_hot_count))
        return;
    trace_screen = (int)G.screen;
    trace_hot_count = G.hot_count;
    fprintf(trace_file, "screen %s paused=%d\n",
            SCREEN_TRACE_NAMES[clampi((int)G.screen, 0, SCREEN_COUNT - 1)],
            G.paused ? 1 : 0);
    for (int i = 0; i < G.hot_count; i++) {
        const Hotspot *h = &G.hot[i];
        int x0, y0, x1, y1;
        render_logical_to_output(h->x, h->y, &x0, &y0);
        render_logical_to_output(h->x + h->w, h->y + h->h, &x1, &y1);
        fprintf(trace_file, "hot 0x%05x %d %d %d %d\n", (unsigned)h->id,
                x0 + kittyts_origin_x(terminal), y0 + kittyts_origin_y(terminal),
                x1 - x0, y1 - y0);
    }
    fprintf(trace_file, "end\n");
}

static bool app_start(kilix_game_host *host, void *user)
{
    AppState *app = user;
    kittyts_session *terminal = kilix_game_host_terminal(host);

    app->started = true;
    game_init(app->seed, false);
    if (!render_init(kittyts_width(terminal), kittyts_height(terminal),
                     app->error, sizeof app->error))
        return false;
    (void)sound_init();
    sound_set_volume(G.sound_on ? G.settings.volume : 0);
    kittyin_gamepads_init(&app->pads);
    app->pads_open = true;
    return true;
}

static void app_mouse(kilix_game_host *host, const kittyin_mouse_event *mouse)
{
    kittyts_session *terminal = kilix_game_host_terminal(host);
    int lx, ly;
    if (!mouse->pixel_coordinates)
        return;
    int ox = mouse->x - kittyts_origin_x(terminal);
    int oy = mouse->y - kittyts_origin_y(terminal);
    if (!render_output_to_logical(ox, oy, &lx, &ly)) {
        G.mouse_x = G.mouse_y = -1;
        return;
    }
    G.mouse_x = lx;
    G.mouse_y = ly;
    int hot = render_hotspot_at(lx, ly);
    if (trace_file && mouse->action == KITTYIN_MOUSE_PRESS)
        fprintf(trace_file, "press button=%d hot=0x%05x screen=%s\n",
                mouse->button, (unsigned)hot,
                SCREEN_TRACE_NAMES[clampi((int)G.screen, 0, SCREEN_COUNT - 1)]);
    switch (mouse->action) {
    case KITTYIN_MOUSE_MOVE:
        game_pointer(hot, false);
        break;
    case KITTYIN_MOUSE_PRESS:
        if (mouse->button == 1)
            game_pointer(hot, true);
        else if (mouse->button == 3)
            game_handle_key(KEY_ESC);
        break;
    case KITTYIN_MOUSE_WHEEL:
        if (mouse->wheel_y)
            game_handle_key(mouse->wheel_y < 0 ? KEY_UP : KEY_DOWN);
        break;
    default:
        break;
    }
}

static void app_event(kilix_game_host *host, void *user,
                      const kittyin_event *event)
{
    (void)user;
    if (event->kind == KITTYIN_EVENT_MOUSE) {
        app_mouse(host, &event->data.mouse);
        return;
    }
    if (event->kind != KITTYIN_EVENT_KEY) return;
    const kittykb_event *key_event = &event->data.key;
    if (key_event->action == KITTYKB_ACTION_RELEASE) return;
    if ((key_event->modifiers & KITTYKB_MOD_CTRL) &&
        (key_event->key == 'c' || key_event->key == 'C')) {
        G.quit = true;
        kilix_game_host_request_stop(host);
        return;
    }
    int key = game_key_from_event(key_event);
    if (key < 0) return;
    app_key_repeat = key_event->action == KITTYKB_ACTION_REPEAT;
    game_handle_key(key);
}

/* Linux joystick layout as most pads report it: buttons 0-3 are the face
 * buttons, 6/7 back/start; axes 0/1 the left stick, 6/7 the d-pad. */
static void app_gamepad(AppState *app, const kittyin_gamepad_event *e)
{
    if (e->kind == KITTYIN_GAMEPAD_BUTTON) {
        if (!e->value || e->initial) return;
        app_key_repeat = false;
        switch (e->control) {
        case 0: game_handle_key(KEY_ENTER); break;
        case 1: game_handle_key(KEY_ESC); break;
        case 2: game_handle_key('g'); break;
        case 3: game_handle_key('v'); break;
        case 6: game_handle_key(KEY_HELP); break;
        case 7: case 9: game_handle_key(KEY_PAUSE); break;
        default: break;
        }
    } else if (e->kind == KITTYIN_GAMEPAD_AXIS) {
        int axis = e->control == 0 || e->control == 6 ? 0
                 : e->control == 1 || e->control == 7 ? 1 : -1;
        if (axis < 0) return;
        int dir = e->value > 16000 ? 1 : e->value < -16000 ? -1 : 0;
        if (dir == app->axis_state[axis]) return;
        app->axis_state[axis] = dir;
        if (!dir || e->initial) return;
        app_key_repeat = false;
        if (axis == 0) game_handle_key(dir < 0 ? KEY_LEFT : KEY_RIGHT);
        else game_handle_key(dir < 0 ? KEY_UP : KEY_DOWN);
    }
}

static bool app_step(kilix_game_host *host, void *user, double step_seconds)
{
    AppState *app = user;
    if (app->pads_open) {
        kittyin_gamepad_event pad;
        kittyin_gamepads_poll(&app->pads, kilix_game_monotonic_ns() / 1000000);
        while (kittyin_gamepads_next(&app->pads, &pad))
            app_gamepad(app, &pad);
    }
    game_tick((float)step_seconds);
    if (G.quit) kilix_game_host_request_stop(host);
    return true;
}

static bool app_render(kilix_game_host *host, void *user, double alpha)
{
    AppState *app = user;
    kittyts_session *terminal = kilix_game_host_terminal(host);
    int width, height;

    (void)alpha;
    if (kittyts_check_resize(terminal, &width, &height))
        render_resize(width, height);
    /* Input and simulation run at the host's full rate; the full-screen
     * repaint and the pixel upload are paced at 30 fps. */
    int64_t now = kilix_game_monotonic_ns();
    if (now < app->next_present_ns) return true;
    app->next_present_ns = now + KILIX_GAME_NANOSECONDS_PER_SECOND / 30;
    render_frame();
    (void)kittyts_present(terminal, render_fb(), G.W, G.H);
    trace_frame(terminal);
    return true;
}

static void app_stop(kilix_game_host *host, void *user)
{
    AppState *app = user;
    (void)host;
    if (app->pads_open) {
        kittyin_gamepads_close(&app->pads);
        app->pads_open = false;
    }
    if (G.demo_active)
        game_stop_demo();
    if (G.kilix.name[0] && G.save_exists && G.screen != SCREEN_BATTLE &&
        G.screen != SCREEN_DRILL && !G.paused)
        (void)game_save();
    sound_shutdown();
    render_shutdown();
}

int main(int argc, char **argv)
{
    asset_paths_init();
    unsigned seed = (unsigned)time(NULL);

    if (argc > 1 && !strcmp(argv[1], "--help")) {
        print_help();
        return 0;
    }
    if (argc > 1 && !strcmp(argv[1], "--version")) {
        printf("kilix-rancher %s\n", KILIX_RANCHER_VERSION);
        return 0;
    }
    if (argc > 1 && !strcmp(argv[1], "--validate-assets")) {
        char error[256];
        if (!render_validate_assets(error, sizeof error) ||
            !sound_validate_assets(error, sizeof error)) {
            fprintf(stderr, "FAIL: %s\n", error);
            return 1;
        }
        printf("PASS: all runtime image and sound assets are present and valid\n");
        return 0;
    }
    if (argc > 1 && !strcmp(argv[1], "--selftest")) {
        int weeks = 240;
        if (argc > 4 || (argc > 2 && !parse_unsigned_argument(argv[2], &seed)) ||
            (argc > 3 && !parse_weeks_argument(argv[3], &weeks))) {
            fprintf(stderr, "kilix-rancher: --selftest expects an unsigned seed "
                    "and 1..%d weeks\n", SELFTEST_WEEKS_MAX);
            return 2;
        }
        return game_selftest(seed, weeks);
    }
    if (argc > 1 && !strcmp(argv[1], "--render-test")) {
        const char *directory = argc > 2 ? argv[2] : ".render-test";
        if (argc > 4 || (argc > 3 && !parse_unsigned_argument(argv[3], &seed))) {
            fprintf(stderr, "kilix-rancher: --render-test expects a directory "
                    "and unsigned seed\n");
            return 2;
        }
        return render_test(directory, seed);
    }
    if (argc > 1) {
        fprintf(stderr, "kilix-rancher: unknown option %s\n", argv[1]);
        print_help();
        return 2;
    }

    /* The shared host owns raw mode, the graphics probe, fixed-step timing
     * (60 Hz simulation, 8-step cap with debt dropped, so slow frames never
     * replay as a fast-forward burst), orderly SIGINT/SIGTERM/SIGHUP stops,
     * Ctrl-Z terminal-safe suspension, and crash-signal terminal restore. */
    AppState app = {0};
    kilix_game_host host;
    kilix_game_host_options options;
    kilix_game_host_callbacks callbacks = {
        app_start, app_event, app_step, app_render, app_stop
    };

    app.seed = seed;
    trace_open();
    kilix_game_host_options_init(&options);
    /* A 640 by 360 window loses partial cells and the prompt row. */
    options.terminal.framebuffer.min_width = 600;
    options.terminal.framebuffer.min_height = 320;
    options.terminal.framebuffer.max_width = 1440;
    options.terminal.framebuffer.max_height = 900;
    /* A terminal that is still opening its tab can answer the graphics
     * probe late: wait longer, then start once more, so a late reply
     * still counts instead of ending the game before it starts. */
    options.terminal.framebuffer.probe_timeout_ms = 3000;
    options.terminal.mouse_tracking = KITTYIN_MOUSE_TRACKING_MOTION;
    options.terminal.pixel_mouse = true;
    if (getenv("KILIX_RANCHER_SKIP_PROBE"))
        options.terminal.framebuffer.probe_graphics = false;

    int result = kilix_game_host_run(&host, &options, &callbacks, &app);
    if (result != EXIT_SUCCESS && host.terminal_errno == ENOTSUP &&
        host.suspension_count == 0)
        result = kilix_game_host_run(&host, &options, &callbacks, &app);
    if (trace_file) {
        fprintf(trace_file, "exit %d\n", result);
        fclose(trace_file);
    }
    if (result != EXIT_SUCCESS) {
        if (app.error[0])
            fprintf(stderr, "kilix-rancher: %s\n", app.error);
        else if (!app.started)
            fprintf(stderr, "kilix-rancher: terminal setup failed: %s\n",
                    strerror(host.terminal_errno ? host.terminal_errno
                                                 : ENOTSUP));
        else
            fprintf(stderr, "kilix-rancher: the session ended unexpectedly\n");
    }
    return result;
}

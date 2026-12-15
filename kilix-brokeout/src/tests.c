/* Headless checks: --input-test, --menu-test, --player-test, --rules-test.
 * Every one runs against scratch storage (main.c isolates XDG dirs first)
 * and with G.headless set, so nothing is ever written to the player's
 * profile. */
#include "kitty_brokeout.h"
#include "kitty_input_posix.h"
#include <math.h>
#include <stdio.h>
#include <string.h>
#include <unistd.h>

static int failures;

#define EXPECT(condition, label) do { \
    if (!(condition)) { fprintf(stderr, "FAIL: %s\n", label); failures++; } \
    else printf("PASS: %s\n", label); \
} while (0)

static void fresh(int w, int h, unsigned seed)
{
    game_init(w, h, seed);
    G.headless = true;
}

static void ticks(int n)
{
    for (int i = 0; i < n; i++) game_tick();
}

/* ---------- input ---------- */

/* ---------- gamepad ---------- */

#ifdef __linux__
/* The Linux joystick record (linux/joystick.h's struct js_event), declared
   here because that header pulls in linux/input.h, whose KEY_* macros would
   replace the game's own KEY_* codes in this file. */
struct test_js_event { uint32_t time; int16_t value; uint8_t type, number; };
enum { JS_EVENT_BUTTON = 0x01, JS_EVENT_AXIS = 0x02, JS_EVENT_INIT = 0x80 };

static void js_write(int fd, unsigned type, unsigned number, int value)
{
    struct test_js_event e = { 0u, (int16_t)value, (uint8_t)type, (uint8_t)number };
    if (write(fd, &e, sizeof e) != (ssize_t)sizeof e) failures++;
}
#endif

/* Drains the queue through the game's mapping; returns new presses. */
static unsigned pad_drain(kittyin_gamepads *pads, PadMap *pad, unsigned *held, bool *disconnected)
{
    unsigned edge = 0u;
    kittyin_gamepad_event ev;
    kittyin_gamepads_poll(pads, 0);
    while (kittyin_gamepads_next(pads, &ev)) {
        if (ev.kind == KITTYIN_GAMEPAD_DISCONNECTED && disconnected) *disconnected = true;
        edge |= pad_map_event(pad, (int)ev.kind, ev.control, ev.value, ev.initial);
    }
    return edge | pad_map_poll(pad, held);
}

/* A synthetic Linux joystick (struct js_event records on a pipe) through
   kitty-input and the game's own mapping (term.c), then the mapped presses
   through game_handle_pad. No hardware needed. */
static void test_gamepad(void)
{
#ifdef __linux__
    int fds[2];
    if (pipe(fds) != 0) {
        EXPECT(false, "gamepad: pipe for a synthetic joystick");
        return;
    }
    kittyin_gamepads pads;
    kittyin_gamepads_init(&pads);
    /* never scan the real /dev/input from a test */
    kittyin_gamepads_set_directory(&pads, "/nonexistent-kitty-brokeout-test");
    PadMap pad = {0};
    unsigned held = 0u, edge;
    EXPECT(kittyin_gamepads_attach_fd(&pads, 0, fds[0], "test pad", 8, 12),
           "gamepad: a synthetic joystick attaches");

    /* state replayed at connection is not a press */
    js_write(fds[1], JS_EVENT_BUTTON | JS_EVENT_INIT, 0, 1);
    edge = pad_drain(&pads, &pad, &held, NULL);
    EXPECT(edge == 0u && held == 0u, "gamepad: initial button state is not a press");

    /* A virtual joystick can enumerate with both axes at their minimum.
     * A snapshot must neither wrap the title selection nor steer in play. */
    js_write(fds[1], JS_EVENT_AXIS | JS_EVENT_INIT, 0, -32767);
    js_write(fds[1], JS_EVENT_AXIS | JS_EVENT_INIT, 1, -32767);
    edge = pad_drain(&pads, &pad, &held, NULL);
    EXPECT(edge == 0u && held == 0u && pad.axisX == 0 && pad.axisY == 0,
           "gamepad: initial axes leave the menu and paddle alone");
    js_write(fds[1], JS_EVENT_AXIS | JS_EVENT_INIT, 6, 32767);
    js_write(fds[1], JS_EVENT_AXIS | JS_EVENT_INIT, 7, 32767);
    edge = pad_drain(&pads, &pad, &held, NULL);
    EXPECT(edge == 0u && held == 0u && pad.axisX == 0 && pad.axisY == 0,
           "gamepad: initial d-pad axes are idle");

    js_write(fds[1], JS_EVENT_BUTTON, 0, 1);
    edge = pad_drain(&pads, &pad, &held, NULL);
    EXPECT(edge == PAD_A && (held & PAD_A), "gamepad: button 0 presses A");
    js_write(fds[1], JS_EVENT_BUTTON, 0, 1);
    edge = pad_drain(&pads, &pad, &held, NULL);
    EXPECT(edge == 0u && (held & PAD_A), "gamepad: a held A presses only once");
    js_write(fds[1], JS_EVENT_BUTTON, 0, 0);
    js_write(fds[1], JS_EVENT_BUTTON, 1, 1);
    js_write(fds[1], JS_EVENT_BUTTON, 2, 1);
    edge = pad_drain(&pads, &pad, &held, NULL);
    EXPECT(edge == (PAD_B | PAD_X) && held == (PAD_B | PAD_X),
           "gamepad: buttons 1 and 2 are B and X; A released");
    js_write(fds[1], JS_EVENT_BUTTON, 1, 0);
    js_write(fds[1], JS_EVENT_BUTTON, 2, 0);
    js_write(fds[1], JS_EVENT_BUTTON, 7, 1);
    edge = pad_drain(&pads, &pad, &held, NULL);
    EXPECT(edge == PAD_START, "gamepad: button 7 is Start");
    js_write(fds[1], JS_EVENT_BUTTON, 7, 0);
    js_write(fds[1], JS_EVENT_BUTTON, 9, 1);
    edge = pad_drain(&pads, &pad, &held, NULL);
    EXPECT(edge == PAD_START, "gamepad: button 9 is Start on other layouts");
    js_write(fds[1], JS_EVENT_BUTTON, 9, 0);
    js_write(fds[1], JS_EVENT_BUTTON, 5, 1);
    edge = pad_drain(&pads, &pad, &held, NULL);
    EXPECT(edge == 0u && held == 0u, "gamepad: unmapped buttons do nothing");
    js_write(fds[1], JS_EVENT_BUTTON, 5, 0);

    /* left stick: a direction press on the edge, then held */
    js_write(fds[1], JS_EVENT_AXIS, 0, -32767);
    edge = pad_drain(&pads, &pad, &held, NULL);
    EXPECT(edge == PAD_LEFT && (held & PAD_LEFT) && pad.axisX < -PAD_MOVE_THRESHOLD,
           "gamepad: stick left presses LEFT and moves the paddle");
    edge = pad_drain(&pads, &pad, &held, NULL);
    EXPECT(edge == 0u && (held & PAD_LEFT), "gamepad: a held stick presses only once");
    js_write(fds[1], JS_EVENT_AXIS, 0, 8000);
    edge = pad_drain(&pads, &pad, &held, NULL);
    EXPECT(edge == 0u && held == 0u && pad.axisX < PAD_MOVE_THRESHOLD,
           "gamepad: a small stick tilt stays in the dead zone");
    js_write(fds[1], JS_EVENT_AXIS, 0, 0);
    js_write(fds[1], JS_EVENT_AXIS, 1, -32767);
    edge = pad_drain(&pads, &pad, &held, NULL);
    EXPECT(edge == PAD_UP, "gamepad: stick up presses UP");
    js_write(fds[1], JS_EVENT_AXIS, 1, 0);
    js_write(fds[1], JS_EVENT_AXIS, 7, 32767);
    edge = pad_drain(&pads, &pad, &held, NULL);
    EXPECT(edge == PAD_DOWN, "gamepad: d-pad axis 7 presses DOWN");
    js_write(fds[1], JS_EVENT_AXIS, 7, 0);
    js_write(fds[1], JS_EVENT_AXIS, 6, 32767);
    edge = pad_drain(&pads, &pad, &held, NULL);
    EXPECT(edge == PAD_RIGHT && pad.axisX > PAD_MOVE_THRESHOLD,
           "gamepad: d-pad axis 6 presses RIGHT and moves the paddle");

    /* unplugging releases everything */
    js_write(fds[1], JS_EVENT_BUTTON, 0, 1);
    (void)pad_drain(&pads, &pad, &held, NULL);
    close(fds[1]);
    bool gone = false;
    edge = pad_drain(&pads, &pad, &held, &gone);
    EXPECT(gone && held == 0u && pad.axisX == 0 && pad.axisY == 0,
           "gamepad: a disconnect releases held buttons and axes");
    kittyin_gamepads_close(&pads);

    /* the mapped presses drive menus and play */
    fresh(1000, 640, 1337);
    int row = G.menuRow;
    game_handle_pad(PAD_DOWN);
    EXPECT(G.state == GS_TITLE && G.menuRow != row, "gamepad: DOWN moves the title menu");
    game_handle_pad(PAD_UP);
    EXPECT(G.menuRow == row, "gamepad: UP moves it back");
    game_handle_pad(PAD_B);
    EXPECT(G.state == GS_TITLE, "gamepad: B on the title does not leave it");
    G.settings.mode = MODE_ENDLESS;
    game_start_run();
    ticks(2);
    EXPECT(G.balls[0].attached, "gamepad: the ball rests before A");
    game_handle_pad(PAD_A);
    EXPECT(!G.balls[0].attached, "gamepad: A launches the ball");
    game_handle_pad(PAD_B);
    EXPECT(G.state == GS_PLAYING, "gamepad: B in play does nothing");
    game_handle_pad(PAD_START);
    EXPECT(G.state == GS_PAUSED, "gamepad: Start pauses");
    game_shutdown();
#endif
}

int tests_input(void)
{
    failures = 0;
    fresh(1000, 640, 1337);
    G.settings.mode = MODE_ENDLESS;
    game_start_run();

    float before = G.paddle.x;
    game_set_held_controls(true, false, true);
    game_tick();
    EXPECT(G.paddle.x > before && G.paddle.moveAxis == 1.0f,
           "held right moves the paddle continuously");

    before = G.paddle.x;
    game_set_held_controls(true, true, true);
    game_tick();
    EXPECT(fabsf(G.paddle.x - before) < 0.001f && G.paddle.moveAxis == 0.0f,
           "simultaneous opposite directions cancel");

    game_set_held_controls(true, true, false);
    game_tick();
    EXPECT(G.paddle.x < before && G.paddle.moveAxis == -1.0f,
           "releasing right preserves held left");

    before = G.paddle.x;
    game_set_held_controls(true, false, false);
    game_tick();
    EXPECT(fabsf(G.paddle.x - before) < 0.001f && G.paddle.moveAxis == 0.0f,
           "release stops the paddle immediately");

    G.launchAngle = 0.0f;
    game_handle_key('a');
    EXPECT(G.launchAngle < 0.0f, "direction presses retain pre-launch aim adjustment");

    game_set_held_controls(false, false, false);
    before = G.paddle.x;
    game_handle_key('d');
    game_tick();
    EXPECT(G.paddle.x > before, "legacy press-only fallback retains paddle intent");
    ticks(10);
    before = G.paddle.x;
    game_tick();
    EXPECT(fabsf(G.paddle.x - before) < 0.001f && G.paddle.moveAxis == 0.0f,
           "legacy paddle intent expires without release events");

    /* the mouse */
    G.settings.mouse = true;
    float target = G.playX + G.playW * 0.8f;
    game_mouse_move(target, G.paddle.y);
    ticks(60);
    EXPECT(fabsf(G.paddle.x + G.paddle.w * 0.5f - target) < 2.0f,
           "the paddle follows the mouse pointer");
    game_handle_key(KEY_LEFT);
    before = G.paddle.x;
    game_set_held_controls(true, true, false);
    ticks(5);
    EXPECT(G.paddle.x < before, "a direction key takes the paddle back from the mouse");
    game_set_held_controls(true, false, false);
    G.settings.mouse = false;
    game_mouse_move(G.playX + 10.0f, G.paddle.y);
    before = G.paddle.x;
    ticks(10);
    EXPECT(fabsf(G.paddle.x - before) < 0.001f, "MOUSE CONTROL off leaves the paddle alone");
    G.settings.mouse = true;
    EXPECT(G.balls[0].attached, "the ball still rests before the click");
    game_mouse_click(G.playX + G.playW * 0.5f, G.playY + G.playH * 0.5f);
    EXPECT(!G.balls[0].attached, "a click launches the ball");
    float aim = G.launchAngle;
    game_mouse_wheel(1);
    EXPECT(G.launchAngle == aim, "the wheel only aims while a ball rests");

    game_shutdown();
    test_gamepad();
    return failures ? 1 : 0;
}

/* ---------- menus ---------- */

int tests_menu(void)
{
    failures = 0;
    fresh(1000, 640, 5);
    EXPECT(G.state == GS_TITLE && G.menuRow == MENU_START, "the game opens on the main menu");
    game_handle_key('q');
    EXPECT(!G.quit, "Q does not quit");
    game_handle_key(KEY_ESC);
    EXPECT(!G.quit && G.menuRow == MENU_QUIT, "Esc on the menu selects QUIT without quitting");
    game_handle_key(KEY_DOWN);
    EXPECT(G.menuRow == MENU_START, "the menu wraps from QUIT to PLAY");
    game_handle_key(KEY_DOWN);
    EXPECT(G.menuRow == MENU_MODE, "DOWN moves to MODE");
    game_handle_key(KEY_DOWN);
    EXPECT(G.menuRow == MENU_PLAYER, "START ZONE is skipped while only zone 1 is open");
    game_handle_key(KEY_RIGHT);
    EXPECT(G.player == PLAYER_NEURAL && G.state == GS_TITLE, "the PLAYER row changes the player");
    G.menuRow = MENU_MODE;
    G.settings.mode = MODE_CAMPAIGN;
    game_handle_key(KEY_RIGHT);
    EXPECT(G.settings.mode == MODE_ENDLESS, "the MODE row cycles the mode");
    G.menuRow = MENU_START;
    game_handle_key(KEY_ENTER);
    EXPECT(G.state == GS_PLAYING && G.controller == PLAYER_NEURAL && G.mode == MODE_ENDLESS,
           "PLAY starts the chosen mode with the chosen player");
    for (int t = 0; t < 60; t++) { player_tick(); game_tick(); }
    EXPECT(game_active_ball_count() == 1 && !G.balls[0].attached,
           "the neural player launches the ball itself");
    game_handle_key('n');
    EXPECT(G.controller == PLAYER_YOU, "N takes the paddle");
    game_handle_key('n');
    EXPECT(G.controller == PLAYER_NEURAL, "N hands it back");
    game_handle_key('p');
    EXPECT(G.state == GS_PAUSED && G.pauseRow == PAUSE_RESUME, "P opens the pause menu");
    float bx = G.balls[0].x;
    game_tick();
    EXPECT(G.balls[0].x == bx, "nothing moves while paused");
    game_handle_key(KEY_ESC);
    EXPECT(G.state == GS_PLAYING, "Esc resumes");
    game_handle_key(KEY_ESC);
    G.pauseRow = PAUSE_SETTINGS;
    game_handle_key(KEY_ENTER);
    EXPECT(G.state == GS_SETTINGS && G.returnState == GS_PAUSED, "SETTINGS opens from the pause menu");
    game_handle_key(KEY_ESC);
    EXPECT(G.state == GS_PAUSED, "and Esc returns to the pause menu");
    G.pauseRow = PAUSE_HELP;
    game_handle_key(KEY_ENTER);
    EXPECT(G.state == GS_HELP, "HOW TO PLAY opens from the pause menu");
    game_handle_key(KEY_RIGHT);
    EXPECT(G.helpPage == 1, "RIGHT turns the help page");
    game_handle_key(KEY_ESC);
    G.pauseRow = PAUSE_MENU;
    game_handle_key(KEY_ENTER);
    EXPECT(G.state == GS_TITLE, "the pause menu's MAIN MENU returns to the main menu");

    G.menuRow = MENU_SETTINGS;
    game_handle_key(KEY_ENTER);
    EXPECT(G.state == GS_SETTINGS && G.returnState == GS_TITLE, "SETTINGS opens from the main menu");
    int vol = G.settings.volume;
    game_handle_key(KEY_LEFT);
    EXPECT(G.settings.volume == vol - 1, "LEFT lowers the volume");
    game_handle_key(KEY_DOWN);
    game_handle_key(KEY_DOWN);
    game_handle_key(KEY_RIGHT);
    EXPECT(G.settings.difficulty == DIFF_HARD, "the DIFFICULTY row cycles");
    G.setRow = SET_BACK;
    game_handle_key(KEY_ENTER);
    EXPECT(G.state == GS_TITLE, "BACK leaves the settings");
    G.menuRow = MENU_RECORDS;
    game_handle_key(KEY_ENTER);
    EXPECT(G.state == GS_RECORDS, "RECORDS opens");
    int rm = G.recordsMode;
    game_handle_key(KEY_RIGHT);
    EXPECT(G.recordsMode == (rm + 1) % MODE_COUNT, "RIGHT switches the records table");
    game_handle_key(KEY_ESC);
    EXPECT(G.state == GS_TITLE, "Esc leaves the records");

    game_handle_key('m');
    EXPECT(G.settings.muted && !G.soundEnabled, "M mutes");
    game_handle_key('m');
    EXPECT(!G.settings.muted && G.soundEnabled, "M unmutes");

    G.menuRow = MENU_SETTINGS;
    game_mouse_wheel(0);
    EXPECT(G.menuRow == MENU_SETTINGS, "horizontal scrolling preserves menu selection");

    /* mouse over the menu: the renderer's hit rectangles */
    G.uiCount = 1;
    G.ui[0] = (UiRect){ 100, 100, 200, 30, MENU_RECORDS };
    game_mouse_move(150, 110);
    EXPECT(G.menuRow == MENU_RECORDS, "hovering a row selects it");
    game_mouse_click(150, 110);
    EXPECT(G.state == GS_RECORDS, "clicking a row chooses it");
    game_handle_key(KEY_ESC);
    G.uiCount = 0;

    G.menuRow = MENU_QUIT;
    game_handle_key(KEY_ENTER);
    EXPECT(G.quit, "the main menu's QUIT exits");

    fresh(1000, 640, 5);
    G.records.campaignReached = 12;
    G.settings.mode = MODE_CAMPAIGN;
    G.menuRow = MENU_MODE;
    game_handle_key(KEY_DOWN);
    EXPECT(G.menuRow == MENU_ZONE, "START ZONE shows once zone 2 is open");
    game_handle_key(KEY_RIGHT);
    EXPECT(G.startZone == 1, "and picks zone 2");
    game_handle_key(KEY_RIGHT);
    EXPECT(G.startZone == 0, "but not the locked zone 3");
    game_handle_key(KEY_LEFT);
    G.menuRow = MENU_START;
    game_handle_key(KEY_ENTER);
    EXPECT(G.level == 1 + LEVELS_PER_ZONE, "a campaign starts at the chosen zone");

    fresh(1000, 640, 5);
    game_start_run();
    game_force_gameover();
    EXPECT(G.state == GS_GAMEOVER, "a lost game shows the game-over menu");
    game_handle_key(KEY_UP);
    EXPECT(G.overRow == OVER_AGAIN, "the game-over menu ignores keys for a moment");
    ticks(40);
    G.overRow = OVER_AGAIN;
    game_handle_key(KEY_UP);                      /* wraps to QUIT */
    game_handle_key(KEY_ENTER);
    EXPECT(G.quit, "the game-over menu's QUIT exits");

    fresh(1000, 640, 5);
    game_start_run();
    game_force_level_clear();
    game_handle_key(KEY_ESC);
    EXPECT(G.state == GS_PAUSED, "Esc on the level-clear screen opens the pause menu");
    game_handle_key(KEY_ESC);
    EXPECT(G.state == GS_LEVEL_CLEAR, "and Resume returns to the level-clear screen");
    ticks(40);
    game_handle_key(KEY_ENTER);
    EXPECT(G.state == GS_PLAYING && G.level == 2, "Enter on the clear screen starts the next level");

    fresh(1000, 640, 5);
    G.player = PLAYER_NEURAL;
    G.settings.mode = MODE_ENDLESS;
    game_start_run();
    game_force_level_clear();
    G.controller = PLAYER_NEURAL;
    for (int t = 0; t < 200 && G.state == GS_LEVEL_CLEAR; t++) game_tick();
    EXPECT(G.state == GS_PLAYING && G.level == 2, "a computer player moves on after a clear by itself");

    /* Pausing its clear screen must not use up that wait. */
    fresh(1000, 640, 5);
    G.player = PLAYER_NEURAL;
    G.settings.mode = MODE_ENDLESS;
    game_start_run();
    game_force_level_clear();
    G.controller = PLAYER_NEURAL;
    ticks(60);                                    /* 1 s of the 2.2 s wait */
    game_handle_key('p');
    ticks(600);                                   /* 10 s paused */
    game_handle_key(KEY_ESC);
    game_tick();
    EXPECT(G.state == GS_LEVEL_CLEAR, "a long pause on a computer player's clear screen keeps its wait");
    int waited = 1;
    while (G.state == GS_LEVEL_CLEAR && waited < 400) { game_tick(); waited++; }
    EXPECT(G.state == GS_PLAYING && waited >= 60 && waited <= 80,
           "and the rest of the wait (about 1.2 s) runs after Resume");

    /* attract mode */
    fresh(1000, 640, 5);
    Settings before = G.settings;
    int player = G.player;
    game_start_demo();
    EXPECT(G.demo && G.controller != PLAYER_YOU && G.state == GS_PLAYING,
           "the attract demo plays with a computer player");
    for (int t = 0; t < 120; t++) { player_tick(); game_tick(); }
    game_handle_key('x');
    EXPECT(!G.demo && G.state == GS_TITLE, "any key ends the demo");
    EXPECT(G.player == player && G.settings.mode == before.mode &&
           G.settings.difficulty == before.difficulty && G.records.games == 0,
           "the demo changes no setting and records nothing");
    return failures ? 1 : 0;
}

/* ---------- the neural player ---------- */

static const int test_sizes[][2] = {
    { 1000, 640 }, { 1280, 720 }, { 1600, 900 }, { 1920, 1080 }, { 800, 500 }, { 2560, 1440 },
    { 3840, 2160 }, { 3440, 1440 }, { 1366, 768 }, { 2000, 600 }
};

/* One level played from its start, as tools/neural/brokeout_lab.c plays it:
   0 cleared, 1 ball lost, 2 time up. */
static int play_level(int player, unsigned seed, int k, int seconds)
{
    fresh(test_sizes[k % 10][0], test_sizes[k % 10][1], seed);
    G.player = player;
    game_start_level(1 + (k / 10) % 20);
    int lives = G.lives, outcome = 2;
    for (int t = 0; t < seconds * 60; t++) {
        player_tick();
        game_tick();
        if (G.state == GS_LEVEL_CLEAR) { outcome = 0; break; }
        if (G.lives < lives || G.state == GS_GAMEOVER) { outcome = 1; break; }
    }
    return outcome;
}

int tests_player(void)
{
    failures = 0;
    EXPECT(player_neural_ready(), "the compiled-in neural player loads");
    printf("player-test: %s\n", player_neural_status());
    /* Regression seeds 8000000.. (neither selection nor held-out). */
    enum { N = 400, SECONDS = 180 };
    int nc = 0, nl = 0, ac = 0, al = 0;
    for (int k = 0; k < N; k++) {
        int n = play_level(PLAYER_NEURAL, 8000000u + (unsigned)k, k, SECONDS);
        int a = play_level(PLAYER_AUTOPILOT, 8000000u + (unsigned)k, k, SECONDS);
        nc += n == 0; nl += n == 1;
        ac += a == 0; al += a == 1;
    }
    printf("player-test: %d levels, %d s each: neural cleared %d, lost a ball %d; "
           "autopilot cleared %d, lost a ball %d\n", N, SECONDS, nc, nl, ac, al);
    /* Games are deterministic; the margins catch a broken or foreign network. */
    EXPECT(nc >= ac + 30, "the neural player cleanly clears at least 30 more of 400 levels than the autopilot");
    EXPECT(nl <= al + 10, "without losing noticeably more balls");

    fresh(1280, 720, 99);
    G.player = PLAYER_NEURAL;
    game_start_level(1);
    for (int t = 0; t < 900; t++) { player_tick(); game_tick(); }
    float x1 = G.paddle.x;
    int s1 = G.score;
    fresh(1280, 720, 99);
    G.player = PLAYER_NEURAL;
    game_start_level(1);
    for (int t = 0; t < 900; t++) { player_tick(); game_tick(); }
    EXPECT(G.paddle.x == x1 && G.score == s1, "neural games replay exactly");

    /* it also plays the campaign's designed levels */
    int cleared = 0;
    for (int level = 1; level <= CAMPAIGN_LEVELS; level++) {
        fresh(1280, 720, 4000u + (unsigned)level);
        G.player = PLAYER_NEURAL;
        G.settings.mode = MODE_CAMPAIGN;
        game_start_run();
        G.level = level - 1;
        game_force_level_clear();
        game_advance_level();
        G.lives = 99;
        for (int t = 0; t < 240 * 60 && G.state != GS_LEVEL_CLEAR; t++) { player_tick(); game_tick(); }
        cleared += G.state == GS_LEVEL_CLEAR;
    }
    printf("player-test: the neural player cleared %d of %d campaign levels (4 min each)\n",
           cleared, CAMPAIGN_LEVELS);
    EXPECT(cleared >= 16, "the neural player clears at least 16 of the 24 campaign levels");
    return failures ? 1 : 0;
}

/* ---------- rules ---------- */

static bool bricks_overlap(const Brick *a, const Brick *b)
{
    return a->x < b->x + b->w - 0.5f && b->x < a->x + a->w - 0.5f &&
           a->y < b->y + b->h - 0.5f && b->y < a->y + a->h - 0.5f;
}

static void test_levels(void)
{
    static const int sizes[][2] = { { 800, 500 }, { 1000, 640 }, { 1600, 1000 }, { 640, 400 } };
    bool shapes = true, fits = true, breakable = true, apart = true, drifts = true;
    char why[160] = "";
    for (int level = 1; level <= CAMPAIGN_LEVELS; level++) {
        const LevelDef *d = levels_get(level);
        int rows = 0;
        while (rows < LEVEL_ROWS && d->rows[rows]) {
            if (strlen(d->rows[rows]) != LEVEL_COLS) {
                shapes = false;
                snprintf(why, sizeof why, "level %d row %d is not %d wide", level, rows, LEVEL_COLS);
            }
            rows++;
        }
        if (!d->drift || strlen(d->drift) != (size_t)rows) {
            shapes = false;
            snprintf(why, sizeof why, "level %d drift has %zu marks for %d rows", level,
                     d->drift ? strlen(d->drift) : 0u, rows);
        }
        for (size_t z = 0; z < sizeof sizes / sizeof sizes[0]; z++) {
            fresh(sizes[z][0], sizes[z][1], 1);
            G.settings.mode = MODE_CAMPAIGN;
            game_start_run();
            G.level = level;
            int n = levels_build(d);
            if (game_remaining_breakable_bricks() <= 0) breakable = false;
            for (int i = 0; i < n; i++) {
                const Brick *b = &G.bricks[i];
                float lo = b->homeX - b->driftAmp, hi = b->homeX + b->driftAmp + b->w;
                if (b->x < G.playX || b->x + b->w > G.playX + G.playW ||
                    b->y < G.playY || b->y + b->h > G.paddle.y - 60.0f * G.scale) {
                    fits = false;
                    snprintf(why, sizeof why, "level %d brick %d leaves the field at %dx%d", level,
                             i, sizes[z][0], sizes[z][1]);
                }
                if (lo < G.playX - 0.5f || hi > G.playX + G.playW + 0.5f) {
                    drifts = false;
                    snprintf(why, sizeof why, "level %d brick %d drifts out at %dx%d", level, i,
                             sizes[z][0], sizes[z][1]);
                }
                for (int j = i + 1; j < n; j++)
                    if (bricks_overlap(b, &G.bricks[j])) apart = false;
            }
        }
    }
    if (why[0]) fprintf(stderr, "levels: %s\n", why);
    EXPECT(shapes, "every campaign layout is 13 columns with a drift mark per row");
    EXPECT(breakable, "every campaign level has breakable bricks");
    EXPECT(fits, "every campaign level fits the playfield above the paddle at 640x400..1600x1000");
    EXPECT(apart, "no two bricks overlap");
    EXPECT(drifts, "drifting rows stay inside the playfield");

    /* drift actually moves bricks, and never through each other */
    fresh(1000, 640, 3);
    G.settings.mode = MODE_CAMPAIGN;
    game_start_run();
    G.level = 3;
    game_force_level_clear();
    game_advance_level();              /* level 4, DRIFTERS */
    float x0 = -1;
    int k = -1;
    for (int i = 0; i < G.numBricks; i++)
        if (G.bricks[i].driftAmp > 0) { k = i; x0 = G.bricks[i].x; break; }
    ticks(90);
    EXPECT(k >= 0 && fabsf(G.bricks[k].x - x0) > 5.0f, "drifting rows move during play");
}

static Ball *only_ball(void)
{
    memset(G.balls, 0, sizeof G.balls);
    Ball *b = &G.balls[0];
    b->active = true;
    b->radius = 5.2f * G.scale;
    return b;
}

static int first_brick_of(int type)
{
    for (int i = 0; i < G.numBricks; i++)
        if (G.bricks[i].alive && G.bricks[i].type == type) return i;
    return -1;
}

/* Puts a lone ball just under brick i, heading straight up at speed. */
static Ball *aim_at(int i)
{
    Ball *b = only_ball();
    const Brick *br = &G.bricks[i];
    b->x = br->x + br->w * 0.5f;
    b->y = br->y + br->h + b->radius + 6.0f;
    b->vx = 0.0f;
    b->vy = -game_ball_speed_target();
    for (int t = 0; t < 10; t++) { b->trailX[t] = b->x; b->trailY[t] = b->y; }
    return b;
}

static void campaign_level(int level, unsigned seed)
{
    fresh(1000, 640, seed);
    G.settings.mode = MODE_CAMPAIGN;
    game_start_run();
    G.level = level - 1;
    if (level > 1) {
        game_force_level_clear();
        game_advance_level();
    } else {
        G.level = 1;
    }
    G.introTimer = 0.0f;
}

static void test_capsules(void)
{
    campaign_level(1, 7);
    float w0 = G.paddle.w;
    game_apply_powerup(PU_WIDE);
    EXPECT(G.paddle.w > w0 * 1.3f, "WIDE widens the paddle");
    game_apply_powerup(PU_SHRINK);
    EXPECT(G.paddle.w < w0 * 0.8f && G.paddle.wideTimer == 0.0f, "SHRINK narrows it and cancels WIDE");
    for (int t = 0; t < 60 * 10; t++) game_tick();
    EXPECT(fabsf(G.paddle.w - w0) < 0.01f, "the paddle returns to its normal width");

    int lives = G.lives;
    game_apply_powerup(PU_LIFE);
    EXPECT(G.lives == lives + 1, "LIFE adds a life");
    G.lives = 9;
    game_apply_powerup(PU_LIFE);
    EXPECT(G.lives == 9, "lives stop at nine");

    float base = game_ball_speed_target();
    game_apply_powerup(PU_SLOW);
    EXPECT(game_ball_speed_target() < base * 0.85f, "SLOW lowers the ball speed");
    game_apply_powerup(PU_FAST);
    EXPECT(game_ball_speed_target() > base * 1.1f && G.slowTimer == 0.0f, "FAST raises it and ends SLOW");

    /* fire ploughs through an ordinary brick */
    campaign_level(1, 8);
    G.fireTimer = 5.0f;
    int i = first_brick_of(BRICK_NORMAL);
    for (int j = 0; j < G.numBricks; j++)          /* the last row: nothing beneath */
        if (G.bricks[j].alive && G.bricks[j].type == BRICK_NORMAL && G.bricks[j].y > G.bricks[i].y)
            i = j;
    G.bricks[i].hits = G.bricks[i].maxHits = 2;
    Ball *b = aim_at(i);
    for (int t = 0; t < 6; t++) game_tick();
    EXPECT(!G.bricks[i].alive && b->vy < 0.0f, "a fire ball breaks a brick in one hit and keeps going");

    /* metal: only fire breaks it */
    campaign_level(7, 9);                          /* IRON GATE */
    i = first_brick_of(BRICK_METAL);
    int alive = 0;
    b = aim_at(i);
    for (int t = 0; t < 6; t++) game_tick();
    alive = G.bricks[i].alive;
    EXPECT(alive && b->vy > 0.0f, "metal bounces an ordinary ball");
    G.fireTimer = 5.0f;
    b = aim_at(i);
    for (int t = 0; t < 6; t++) game_tick();
    EXPECT(!G.bricks[i].alive, "a fire ball breaks metal");

    /* lasers */
    campaign_level(1, 10);
    game_apply_powerup(PU_LASER);
    game_action_press();                           /* launches the resting ball */
    int bricksBefore = game_remaining_breakable_bricks();
    int shots = 0;
    for (int t = 0; t < 60 * 3; t++) {
        game_fire_held = true;
        game_tick();
        for (int s = 0; s < MAX_SHOTS; s++) shots += G.shots[s].active;
    }
    game_fire_held = false;
    EXPECT(shots > 0 && game_remaining_breakable_bricks() < bricksBefore, "LASER fires and breaks bricks");

    /* catch */
    campaign_level(1, 11);
    game_apply_powerup(PU_CATCH);
    b = only_ball();
    b->x = G.paddle.x + G.paddle.w * 0.7f;
    b->y = G.paddle.y - 20.0f;
    b->vx = 0;
    b->vy = game_ball_speed_target();
    for (int t = 0; t < 10; t++) game_tick();
    EXPECT(b->attached, "CATCH holds the ball on the paddle");
    float offset = b->x - (G.paddle.x + G.paddle.w * 0.5f);
    EXPECT(offset > 0.0f, "where it landed");
    for (int t = 0; t < 60 * 3; t++) game_tick();
    EXPECT(!b->attached, "and lets it go by itself");

    /* multi */
    campaign_level(1, 12);
    game_action_press();
    game_tick();
    game_apply_powerup(PU_MULTI);
    EXPECT(game_active_ball_count() == 3, "MULTI makes three balls");

    /* the shield saves a ball */
    campaign_level(1, 13);
    game_apply_powerup(PU_SHIELD);
    b = only_ball();
    b->x = G.playX + 20.0f;
    b->y = G.paddle.y + 4.0f;
    b->vx = 0;
    b->vy = game_ball_speed_target();
    for (int t = 0; t < 30; t++) game_tick();
    EXPECT(b->active && b->vy < 0.0f && G.lives == 3, "SHIELD bounces a ball the paddle missed");

    /* gold always drops a capsule */
    campaign_level(1, 14);
    i = first_brick_of(BRICK_GOLD);
    G.bricks[i].hits = 1;
    aim_at(i);
    for (int t = 0; t < 6; t++) game_tick();
    int drops = 0;
    for (int u = 0; u < MAX_POWERUPS; u++) drops += G.powerups[u].active;
    EXPECT(!G.bricks[i].alive && drops == 1, "a broken gold brick drops a capsule");
    EXPECT(game_capsule_is_bad(PU_SHRINK) && game_capsule_is_bad(PU_FAST) &&
           !game_capsule_is_bad(PU_LIFE), "SHRINK and FAST are the bad capsules");
}

static void test_difficulty_and_modes(void)
{
    int lives[DIFF_COUNT];
    float speed[DIFF_COUNT];
    for (int d = 0; d < DIFF_COUNT; d++) {
        fresh(1000, 640, 1);
        G.settings.difficulty = d;
        G.settings.mode = MODE_ENDLESS;
        game_start_run();
        lives[d] = G.lives;
        speed[d] = game_ball_speed_target();
    }
    EXPECT(lives[0] == 5 && lives[1] == 3 && lives[2] == 2, "EASY 5 lives, NORMAL 3, HARD 2");
    EXPECT(speed[0] < speed[1] && speed[1] < speed[2], "the ball is slower on EASY and faster on HARD");

    /* rush */
    fresh(1000, 640, 2);
    G.settings.mode = MODE_RUSH;
    game_start_run();
    EXPECT(G.mode == MODE_RUSH && fabsf(G.rushTime - RUSH_SECONDS) < 0.01f, "a rush starts with the full clock");
    ticks(60);
    EXPECT(G.rushTime < RUSH_SECONDS - 0.9f, "the rush clock runs");
    float t0 = G.rushTime;
    memset(G.balls, 0, sizeof G.balls);
    game_tick();
    EXPECT(G.state == GS_BALL_LOST && G.rushTime < t0 - RUSH_PENALTY + 0.1f && G.lives == 3,
           "a lost ball costs rush time, not a life");
    ticks(60);
    t0 = G.rushTime;
    game_force_level_clear();
    G.score -= 1234;
    G.rushTime = t0 + 20.0f;
    int level = G.level;
    ticks(120);
    EXPECT(G.state == GS_PLAYING && G.level == level + 1, "a cleared rush wave moves on by itself");
    G.rushTime = 0.5f;
    ticks(40);
    EXPECT(G.state == GS_GAMEOVER, "the rush ends when the clock runs out");
    EXPECT(G.records.top[MODE_RUSH][0].score == G.score || G.score == 0, "a finished rush is recorded");

    /* campaign progress and victory */
    fresh(1000, 640, 3);
    G.settings.mode = MODE_CAMPAIGN;
    game_start_run();
    EXPECT(G.level == 1 && G.numBricks > 0, "a campaign starts at level 1");
    G.state = GS_PLAYING;
    for (int i = 0; i < G.numBricks; i++)
        if (G.bricks[i].type != BRICK_METAL) G.bricks[i].alive = false;
    game_tick();
    EXPECT(G.state == GS_LEVEL_CLEAR && G.records.campaignReached == 2,
           "clearing a level opens the next one");
    EXPECT(G.tally.total > 0 && G.tally.perfect, "the clear screen tallies a perfect level");
    G.level = CAMPAIGN_LEVELS;
    G.stateTimer = 1.0f;
    game_handle_key(KEY_ENTER);
    EXPECT(G.state == GS_VICTORY && G.records.victories == 1, "clearing the last level wins the campaign");
    EXPECT(G.records.top[MODE_CAMPAIGN][0].score == G.score && G.records.games == 1,
           "and the run goes into the records");

    /* computer help keeps a run out of the records */
    fresh(1000, 640, 4);
    G.player = PLAYER_NEURAL;
    G.settings.mode = MODE_ENDLESS;
    game_start_run();
    G.score = 5000;
    memset(G.balls, 0, sizeof G.balls);
    G.lives = 1;
    game_tick();
    EXPECT(G.state == GS_GAMEOVER && G.records.top[MODE_ENDLESS][0].score == 0 && G.records.games == 0,
           "a run a computer played is not recorded");
    fresh(1000, 640, 4);
    G.player = PLAYER_NEURAL;
    G.settings.mode = MODE_ENDLESS;
    game_start_run();
    game_handle_key('n');                          /* you take over */
    G.score = 5000;
    memset(G.balls, 0, sizeof G.balls);
    G.lives = 1;
    game_tick();
    EXPECT(G.records.top[MODE_ENDLESS][0].score == 0, "nor one a computer started");
    fresh(1000, 640, 4);
    G.settings.mode = MODE_ENDLESS;
    game_start_run();
    G.score = 5000;
    memset(G.balls, 0, sizeof G.balls);
    G.lives = 1;
    game_tick();
    EXPECT(G.records.top[MODE_ENDLESS][0].score == 5000 && G.recordRank == 0 && G.newRecord,
           "your own finished run is recorded as a new best");
}

static void test_records(void)
{
    Records r;
    Settings s;
    profile_defaults(&s, &r);
    int ranks[12];
    static const int scores[12] = { 500, 900, 100, 700, 300, 1000, 50, 800, 200, 600, 400, 20 };
    for (int i = 0; i < 12; i++) ranks[i] = records_insert(&r, MODE_ENDLESS, scores[i], i + 1, 1, 100u + (unsigned)i);
    bool sorted = true;
    for (int i = 1; i < RECORDS_PER_MODE; i++)
        if (r.top[MODE_ENDLESS][i].score > r.top[MODE_ENDLESS][i - 1].score) sorted = false;
    EXPECT(sorted && r.top[MODE_ENDLESS][0].score == 1000 && r.top[MODE_ENDLESS][9].score == 100,
           "the table keeps the best ten in order");
    EXPECT(ranks[5] == 0 && ranks[11] == -1, "insert reports the rank, or -1 off the table");
    EXPECT(records_insert(&r, MODE_COUNT, 5, 1, 1, 1) == -1 && records_insert(&r, 0, 0, 1, 1, 1) == -1,
           "bad modes and empty scores are refused");

    s.volume = 3;
    s.muted = true;
    s.difficulty = DIFF_HARD;
    s.shake = false;
    s.fullParticles = false;
    s.mouse = false;
    s.backdrop = BACKDROP_PLAIN;
    s.player = PLAYER_AUTOPILOT;
    s.mode = MODE_RUSH;
    r.games = 12;
    r.bricks = 3456;
    r.bestCombo = 31;
    r.seconds = 7322;
    r.campaignReached = 17;
    records_insert(&r, MODE_CAMPAIGN, 77777, 17, DIFF_EASY, 20500);
    char buf[8192];
    size_t n = profile_encode(&s, &r, buf, sizeof buf);
    Settings s2;
    Records r2;
    bool ok = n > 0 && profile_decode(buf, n, &s2, &r2);
    EXPECT(ok && memcmp(&s, &s2, sizeof s) == 0, "settings survive a save and load");
    EXPECT(ok && memcmp(&r, &r2, sizeof r) == 0, "records and stats survive a save and load");
    EXPECT(!profile_decode("not a profile\nvolume 3\n", 23, &s2, &r2), "a foreign file is refused");
    const char *odd = "kilix-brokeout-profile 1\nvolume 99\ndifficulty -4\nfuture-key 7\n"
                      "record 9 100 1 1 1\nrecord 0 -5 1 1 1\nrecord 1 250 3 1 20000\n";
    ok = profile_decode(odd, strlen(odd), &s2, &r2);
    EXPECT(ok && s2.volume == 10 && s2.difficulty == 0 && r2.top[1][0].score == 250 &&
           r2.top[0][0].score == 0, "out-of-range values are clamped and unknown keys ignored");
    EXPECT(profile_encode(&s, &r, buf, 16) == 0, "encoding into too small a buffer fails cleanly");
}

static void test_resize(void)
{
    fresh(1000, 640, 21);
    G.settings.mode = MODE_CAMPAIGN;
    game_start_run();
    G.introTimer = 0.0f;
    game_action_press();
    ticks(90);
    int n = G.numBricks, alive = game_remaining_breakable_bricks();
    float rel = (G.bricks[5].x - G.playX) / G.playW;
    game_resize(1600, 1000);
    EXPECT(G.W == 1600 && G.H == 1000 && G.scale > 1.4f, "resize adopts the new size");
    EXPECT(G.numBricks == n && game_remaining_breakable_bricks() == alive, "resize keeps every brick");
    EXPECT(fabsf((G.bricks[5].x - G.playX) / G.playW - rel) < 0.01f, "bricks keep their place across the field");
    bool inside = true;
    for (int i = 0; i < MAX_BALLS; i++) {
        const Ball *b = &G.balls[i];
        if (b->active && (b->x < G.playX || b->x > G.playX + G.playW || b->y > G.playY + G.playH))
            inside = false;
    }
    EXPECT(inside && G.paddle.x >= G.playX && G.paddle.x + G.paddle.w <= G.playX + G.playW,
           "the ball and paddle stay in the field");
    game_resize(800, 500);
    ticks(600);
    EXPECT(G.state == GS_PLAYING || G.state == GS_BALL_LOST || G.state == GS_LEVEL_CLEAR ||
           G.state == GS_GAMEOVER, "play carries on after shrinking the window");
}

static void test_features(void)
{
    fresh(1000, 640, 31);
    G.settings.mode = MODE_ENDLESS;
    game_start_run();
    G.powerups[0] = (Powerup){ .active = true, .type = PU_FAST, .x = G.playX + 50, .y = G.playY + 200 };
    float f[POLICY_FEATURES];
    game_policy_features(f);
    bool ok = true;
    for (int i = 0; i < POLICY_FEATURES; i++)
        if (!isfinite(f[i]) || f[i] < -3.0f || f[i] > 3.0f) ok = false;
    EXPECT(ok && f[29] == 1.0f && f[32] >= 0.0f && f[32] <= 1.0f,
           "new capsule types stay inside the range the network was trained on");

    /* the same seed plays the same campaign */
    int score[2];
    for (int k = 0; k < 2; k++) {
        fresh(1000, 640, 55);
        G.player = PLAYER_AUTOPILOT;
        G.settings.mode = MODE_CAMPAIGN;
        game_start_run();
        for (int t = 0; t < 60 * 60; t++) { player_tick(); game_tick(); }
        score[k] = G.score;
    }
    EXPECT(score[0] == score[1] && score[0] > 0, "campaign games replay exactly from a seed");

    /* a particle setting never changes the game */
    for (int k = 0; k < 2; k++) {
        fresh(1000, 640, 56);
        G.renderTest = true;
        G.settings.fullParticles = k == 0;
        G.player = PLAYER_AUTOPILOT;
        G.settings.mode = MODE_ENDLESS;
        game_start_run();
        for (int t = 0; t < 60 * 60; t++) { player_tick(); game_tick(); }
        score[k] = G.score;
    }
    EXPECT(score[0] == score[1], "cosmetic effects use their own randomness");
}

int tests_rules(void)
{
    failures = 0;
    test_levels();
    test_capsules();
    test_difficulty_and_modes();
    test_records();
    test_resize();
    test_features();
    game_shutdown();
    printf("%s: rules-test\n", failures ? "FAIL" : "PASS");
    return failures ? 1 : 0;
}

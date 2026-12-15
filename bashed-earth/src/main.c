/* Entry point: terminal setup, 30 fps render loop with 2 logic ticks per
 * frame (physics runs at 60 Hz), and a headless selftest mode that plays
 * full AI-vs-AI matches to validate the game logic. */
#include "bashed_earth.h"
#include "kitty_terminal_session.h"
#include <errno.h>
#include <limits.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>
#include <signal.h>
#include <math.h>
#include <unistd.h>

static void on_signal(int sig)
{
    (void)sig;
    term_emergency_restore();
    _exit(1);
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

static void set_defaults(void)
{
    memset(&G, 0, sizeof G);
    profile_defaults(&G.settings, &G.records);
    G.damageMultiplier = 1.0f;
    G.wallBounce = true;
    G.soundOn = true;
    G.gravity = GRAVITY;
    G.pEnabled[0] = true;
    G.pEnabled[1] = true;
    G.pHuman[0] = true;
    G.pStrategy[0] = G.pStrategy[1] = G.pStrategy[2] = G.pStrategy[3] = -1;
    G.hover = -1;
}

/* ---------- selftest: headless AI-vs-AI matches ---------- */
extern const char *g_phase;

static void watchdog(int sig)
{
    (void)sig;
    printf("WATCHDOG: stuck in phase '%s' (state=%d frame=%d)\n",
           g_phase, G.gameState, G.frameCount);
    fflush(stdout);
    _exit(2);
}

static int selftest(unsigned seed, int matches)
{
    setvbuf(stdout, NULL, _IONBF, 0);
    signal(SIGALRM, watchdog);
    srand(seed);
    frand_seed(seed * 2654435761u + 1);
    set_defaults();
    G.headless = true;
    G.W = 1000;
    G.H = 640;
    G.pEnabled[1] = G.pEnabled[2] = G.pEnabled[3] = true;

    printf("bashed-earth selftest: seed=%u matches=%d field=%dx%d\n",
           seed, matches, G.W, G.H);

    game_reset_to_start();
    game_start_from_menu();   /* headless => all-AI, store auto-runs, launches */

    if (G.gameState != GS_PLAYING && G.gameState != GS_ANIMATING) {
        printf("FAIL: expected match to launch, state=%d\n", G.gameState);
        return 1;
    }

    int match = 0;
    long ticks = 0;
    const long MAX_TICKS = 60L * 60 * 30;   /* 30 minutes of game time per run */
    int shotsFired = 0, lastAmmoSum = -1;

    while (match < matches && ticks < MAX_TICKS) {
        alarm(5);          /* any single tick taking 5s = wedged */
        game_tick();
        ticks++;

        if (getenv("BE_DEBUG") && ticks % 600 == 0) {
            int nproj = 0, alive = 0;
            for (int i = 0; i < MAX_PROJECTILES; i++) nproj += G.projectiles[i].active;
            for (int i = 0; i < G.numPlayers; i++) alive += G.tanks[i].hp > 0;
            printf("  t=%ld state=%d player=%d alive=%d proj=%d hp=[%d %d %d %d] timers=%.0f/%.0f/%.0f\n",
                   ticks, G.gameState, G.currentPlayer, alive, nproj,
                   G.tanks[0].hp, G.tanks[1].hp, G.tanks[2].hp, G.tanks[3].hp,
                   G.pendingNextTurn, G.pendingAIStart, G.pendingAIFire);
        }

        /* count shots by watching total fireable ammo (cheap heuristic) */
        int ammoSum = 0;
        for (int i = 0; i < G.numPlayers; i++)
            for (int w = 0; w < WEAPON_COUNT; w++)
                if (w != W_NORMAL) ammoSum += G.ammo[i][w];
        if (lastAmmoSum >= 0 && ammoSum < lastAmmoSum) shotsFired += lastAmmoSum - ammoSum;
        lastAmmoSum = ammoSum;

        /* invariants */
        for (int i = 0; i < G.numPlayers; i++) {
            Tank *t = &G.tanks[i];
            if (isnan(t->x) || isnan(t->y)) {
                printf("FAIL: tank %d position is NaN at tick %ld\n", i, ticks);
                return 1;
            }
            if (t->hp < 0 || t->hp > MAX_HP) {
                printf("FAIL: tank %d hp out of range: %d\n", i, t->hp);
                return 1;
            }
        }

        if (G.gameState == GS_GAMEOVER) {
            match++;
            printf("  match %d done: winner=%s rounds=%d ticks=%ld terrain=%s\n",
                   match,
                   G.lastWinnerId >= 0 ? G.tanks[G.lastWinnerId].name : "(draw)",
                   G.roundCount + 1, ticks,
                   BIOMES[G.terrainType].name);
            if (match < matches) {
                game_next_round();
                lastAmmoSum = -1;
                if (G.gameState != GS_PLAYING && G.gameState != GS_ANIMATING) {
                    printf("FAIL: next round did not launch, state=%d\n", G.gameState);
                    return 1;
                }
            }
        }
    }

    if (match < matches) {
        printf("FAIL: only %d/%d matches finished in %ld ticks (state=%d, alive=",
               match, matches, ticks, G.gameState);
        for (int i = 0; i < G.numPlayers; i++) printf("%d ", G.tanks[i].hp);
        printf(")\n");
        return 1;
    }

    printf("PASS: %d matches, %ld ticks total, ~%d special shots consumed\n",
           matches, ticks, shotsFired);
    return 0;
}

/* ---------- neural test: the gunner loads, plays, and replays exactly ---------- */
/* One headless duel to the end: seat 0 plays strategy a, seat 1 strategy b.
 * Returns the winner's seat, -1 for a draw, -2 if it never finished. */
static int play_duel(unsigned seed, int a, int b, int *turns)
{
    srand(seed);
    frand_seed(seed * 2654435761u + 1);
    set_defaults();
    G.headless = true;
    G.W = 1000;
    G.H = 640;
    G.pStrategy[0] = a;
    G.pStrategy[1] = b;
    game_reset_to_start();
    game_start_from_menu();
    int shots = 0;
    for (long t = 0; t < 60L * 60 * 30 && G.gameState != GS_GAMEOVER; t++) {
        int before = G.gameState;
        game_tick();
        shots += before == GS_PLAYING && G.gameState == GS_ANIMATING;
    }
    if (turns) *turns = shots;
    return G.gameState == GS_GAMEOVER ? G.lastWinnerId : -2;
}

#define NEURAL_TEST_DUELS 10
#define NEURAL_TEST_EXPECTED 10   /* set when the policy was installed */

static int neural_test(void)
{
    int failures = 0;
#define EXPECT(condition, label) do { \
    if (!(condition)) { printf("FAIL: %s\n", label); failures++; } \
    else printf("PASS: %s\n", label); \
} while (0)
    setvbuf(stdout, NULL, _IONBF, 0);
    printf("neural gunner: %s\n", neural_status());
    EXPECT(neural_ready(), "the shipped policy loads with the game's shape");

    /* the skirmish setup offers Neural for Player 1 and for every opponent */
    set_defaults();
    G.headless = true;
    G.W = 1000;
    G.H = 640;
    game_reset_to_start();
    ui_open(SCR_SETUP);
    G.startCursor = 0;
    game_handle_key(KEY_LEFT);
    EXPECT(G.settings.seat[0] == SEAT_CPU + STRAT_NEURAL,
           "the Player 1 row reaches the neural gunner (and never Off)");
    G.startCursor = 1;                            /* Player 2, on CPU: Random */
    for (int i = 0; i < STRAT_COUNT; i++) game_handle_key(KEY_RIGHT);
    EXPECT(G.settings.seat[1] == SEAT_CPU + STRAT_NEURAL, "an opponent row reaches Neural");
    game_handle_key(KEY_RIGHT);
    EXPECT(G.settings.seat[1] == SEAT_OFF, "and wraps round to Off");
    G.settings.seat[1] = SEAT_RANDOM;
    ui_apply_setup();
    G.cpuLevel = DIFF_NORMAL;
    game_start_from_menu();
    EXPECT(G.tanks[0].isAI && G.tanks[0].strategy == STRAT_NEURAL,
           "a neural Player 1 takes its turns itself");
    EXPECT(G.tanks[1].strategy >= 0 && G.tanks[1].strategy < STRAT_CLASSIC_COUNT,
           "Random picks among the five classic personalities");

    /* every AI, neural or classic, aims at the weakest tank, lowest seat on ties */
    {
        GameState keep = G;
        G.numPlayers = 4;
        for (int i = 0; i < 4; i++) G.tanks[i].hp = 100;
        EXPECT(ai_pick_target(3) == 0, "tied health: the target is the lowest seat, not the nearest");
        G.tanks[2].hp = 40;
        EXPECT(ai_pick_target(3) == 2, "otherwise the weakest tank");
        G.tanks[0].hp = 0;
        G.tanks[2].hp = 100;
        EXPECT(ai_pick_target(3) == 1, "and never a dead one");
        G = keep;
    }

    /* precipitation is bounded per tick, whatever rate a state carries: with
     * the top row full no drop can land, so only the cap ends the loop */
    {
        GameState keep = G;
        size_t size = terrain_serialized_size();
        uint8_t *snap = malloc(size);
        terrain_serialize(snap);
        memset(snap + 9, M_DIRT, (size_t)G.W);                /* the top row */
        bool full = terrain_deserialize(snap, size);
        free(snap);
        for (int x = 0; x < G.W; x++) full &= terrain_is_ground((float)x, 0);
        G.precipMaterial = M_WATER;
        G.precipRate = 3.4e38f;
        G.precipBudget = 1;
        signal(SIGALRM, watchdog);
        alarm(5);
        terrain_tick_precipitation();
        alarm(0);
        EXPECT(G.W > 0 && full && G.precipBudget == 1,
               "an absurd precipitation rate over a full top row returns");
        G = keep;
    }

    /* one neural turn aims from the policy and fires after the usual pause */
    for (long t = 0; t < 600 && G.gameState == GS_PLAYING; t++) game_tick();
    EXPECT(G.gameState == GS_ANIMATING || G.gameState == GS_TURN_ENDING,
           "the neural gunner fires on its turn");
    const Tank *me = &G.tanks[0];
    EXPECT(me->angle >= 5 && me->angle <= 175 && me->power >= 10 && me->power <= me->maxPower,
           "its barrel stays inside the game's limits");

    int turns1 = 0, turns2 = 0;
    int w1 = play_duel(20260927u, STRAT_NEURAL, STRAT_BALANCED, &turns1);
    int w2 = play_duel(20260927u, STRAT_NEURAL, STRAT_BALANCED, &turns2);
    EXPECT(w1 != -2, "a duel against Balanced finishes");
    EXPECT(w1 == w2 && turns1 == turns2, "the same seed replays the same duel");

    /* Regression: fixed duels against every classic personality, the gunner
     * in each seat. The shipped policy won NEURAL_TEST_EXPECTED of these when
     * it was installed; a policy or rules change that costs more than two
     * of them fails here. */
    int won = 0;
    for (int k = 0; k < NEURAL_TEST_DUELS; k++) {
        int opponent = k % STRAT_CLASSIC_COUNT, seat = (k / STRAT_CLASSIC_COUNT) % 2;
        int winner = seat == 0 ? play_duel(8000000u + (unsigned)k, STRAT_NEURAL, opponent, NULL)
                               : play_duel(8000000u + (unsigned)k, opponent, STRAT_NEURAL, NULL);
        won += winner == seat;
    }
    char label[96];
    snprintf(label, sizeof label, "the gunner wins %d of %d fixed duels (at least %d)",
             won, NEURAL_TEST_DUELS, NEURAL_TEST_EXPECTED - 2);
    EXPECT(won >= NEURAL_TEST_EXPECTED - 2, label);
#undef EXPECT
    return failures ? 1 : 0;
}

/* ---------- menu test: exits only through menus; pause freezes play ---------- */
static void headless_field(void)
{
    G.headless = true;
    G.W = 1000;
    G.H = 640;
}

static int menu_test(void)
{
    int failures = 0;
#define EXPECT(condition, label) do { \
    if (!(condition)) { printf("FAIL: %s\n", label); failures++; } \
    else printf("PASS: %s\n", label); \
} while (0)
    setvbuf(stdout, NULL, _IONBF, 0);
    set_defaults();
    headless_field();
    game_reset_to_start();
    EXPECT(G.gameState == GS_START && G.screen == SCR_TITLE, "the game opens on the title screen");
    game_handle_key('q');
    game_handle_key('Q');
    EXPECT(!G.quit && G.gameState == GS_START, "Q does not quit");
    game_handle_key(KEY_ESC);
    EXPECT(!G.quit && G.menuCursor[SCR_TITLE] == TITLE_QUIT, "Esc on the title selects Quit without quitting");
    game_handle_key(KEY_LEFT);
    EXPECT(!G.quit && G.gameState == GS_START, "Left/Right on Quit changes nothing");
    game_handle_key(KEY_ENTER);
    EXPECT(G.quit, "Enter on Quit exits");

    /* every title entry opens its screen and Esc comes home */
    static const int OPENS[TITLE_ROWS] = { SCR_CAMPAIGN, SCR_SETUP, -1, SCR_HELP, SCR_RECORDS, SCR_SETTINGS, -1 };
    bool allOpen = true;
    for (int row = 0; row < TITLE_ROWS; row++) {
        if (OPENS[row] < 0) continue;
        set_defaults();
        headless_field();
        game_reset_to_start();
        G.menuCursor[SCR_TITLE] = row;
        game_handle_key(KEY_ENTER);
        bool opened = G.screen == OPENS[row];
        game_handle_key(KEY_ESC);
        if (G.screen != SCR_TITLE) game_handle_key(KEY_ESC);   /* setup: Esc selects Back first */
        allOpen &= opened && G.screen == SCR_TITLE && !G.quit;
    }
    EXPECT(allOpen, "each title entry opens its screen, and Esc returns to the title");

    /* the help pages turn and wrap */
    set_defaults();
    headless_field();
    game_reset_to_start();
    ui_open(SCR_HELP);
    for (int i = 0; i < HELP_PAGES; i++) game_handle_key(KEY_RIGHT);
    EXPECT(G.helpPage == 0, "the help pages turn with Right and wrap");
    game_handle_key(KEY_LEFT);
    EXPECT(G.helpPage == HELP_PAGES - 1, "and Left turns back");

    /* settings change and clamp */
    ui_open(SCR_SETTINGS);
    G.menuCursor[SCR_SETTINGS] = SETTING_VOLUME;
    for (int i = 0; i < 15; i++) game_handle_key(KEY_RIGHT);
    EXPECT(G.settings.volume == 10, "volume stops at 10");
    for (int i = 0; i < 15; i++) game_handle_key(KEY_LEFT);
    EXPECT(G.settings.volume == 0, "and at 0");
    G.menuCursor[SCR_SETTINGS] = SETTING_BACKDROP;
    game_handle_key(KEY_RIGHT);
    EXPECT(G.settings.backdrop == BACKDROP_ART, "the backdrop setting cycles");
    bool muted = G.settings.muted;
    game_handle_key('m');
    EXPECT(G.settings.muted != muted, "M mutes from any screen");

    /* the mouse drives menus: hover selects, a click chooses */
    set_defaults();
    headless_field();
    game_reset_to_start();
    Rect settingsRow = ui_row_rect(SCR_TITLE, TITLE_SETTINGS);
    ui_mouse(settingsRow.x + 4, settingsRow.y + 4, 0, MOUSE_MOVE, 0);
    EXPECT(G.menuCursor[SCR_TITLE] == TITLE_SETTINGS, "hovering a title row selects it");
    ui_mouse(settingsRow.x + 4, settingsRow.y + 4, MOUSE_LEFT, MOUSE_PRESS, 0);
    EXPECT(G.screen == SCR_SETTINGS, "clicking it opens Settings");
    Rect vol = ui_row_rect(SCR_SETTINGS, SETTING_VOLUME);
    int before = G.settings.volume;
    ui_mouse(vol.x + vol.w - 4, vol.y + 4, MOUSE_LEFT, MOUSE_PRESS, 0);
    EXPECT(G.settings.volume == before + 1, "clicking the right of a value raises it");
    ui_mouse(vol.x + 4, vol.y + 4, 0, MOUSE_WHEEL, 1);
    EXPECT(G.settings.volume == before, "the wheel lowers it");
    ui_mouse(vol.x + 4, vol.y + 4, 0, MOUSE_WHEEL, 0);
    EXPECT(G.settings.volume == before, "horizontal scrolling preserves the value");
    ui_mouse(10, 10, MOUSE_RIGHT, MOUSE_PRESS, 0);
    EXPECT(G.screen == SCR_TITLE, "a right click goes back");

    /* the gamepad drives menus */
    ui_pad(PAD_DOWN, PAD_DOWN, 0, 0);
    EXPECT(G.menuCursor[SCR_TITLE] == TITLE_SETTINGS + 1 || G.menuCursor[SCR_TITLE] == TITLE_QUIT,
           "the pad's d-pad moves the menu");

    /* a match between a human and one CPU: shop, pause in flight, resume, menus */
    set_defaults();
    headless_field();
    G.headless = false;                 /* a human Player 1 */
    G.settings.seat[1] = SEAT_CPU + STRAT_BALANCED;
    game_reset_to_start();
    ui_open(SCR_SETUP);
    G.startCursor = START_ROW;
    game_handle_key(KEY_ENTER);
    EXPECT(G.gameState == GS_STORE && G.mode == MODE_SKIRMISH, "START opens the shop for the human");
    int wallet = game_money_left(0);
    game_handle_key(KEY_RIGHT);
    EXPECT(game_money_left(0) == wallet - WEAPONS[ui_store_item(0)].cost, "Right buys the item under the cursor");
    game_handle_key(KEY_LEFT);
    EXPECT(game_money_left(0) == wallet, "Left sells it back");
    game_handle_key(KEY_TAB);
    game_handle_key(KEY_TAB);
    EXPECT(G.storeTab == TAB_UPGRADES && ui_store_item(0) == -1 - UPG_ARMOR, "Tab reaches the upgrades");
    game_handle_key(KEY_RIGHT);
    EXPECT(G.upgrades[0][UPG_ARMOR] == 1 && game_money_left(0) == wallet - UPGRADES[UPG_ARMOR].cost[0],
           "an upgrade is bought");
    game_handle_key(KEY_LEFT);
    EXPECT(G.upgrades[0][UPG_ARMOR] == 0 && game_money_left(0) == wallet, "and refunded while the shop is open");
    game_handle_key(KEY_ESC);
    EXPECT(G.gameState == GS_PAUSED && G.pauseFrom == GS_STORE, "Esc in the shop pauses");
    game_handle_key(KEY_ESC);
    EXPECT(G.gameState == GS_STORE, "Esc resumes the shop");
    game_handle_key(KEY_ENTER);         /* done shopping: the CPU shops and the match starts */
    G.headless = true;                  /* keep the rest of the test silent */
    EXPECT(G.gameState == GS_PLAYING && G.currentPlayer == 0 && !G.tanks[0].isAI,
           "the match starts on the human's turn");
    float angle = G.tanks[0].angle;
    game_handle_key(KEY_SHIFT_LEFT);
    EXPECT(G.tanks[0].angle == fminf(180, angle + 5), "Shift+Left turns the barrel five degrees");
    game_handle_key('w');
    EXPECT(G.showWeaponPicker, "W opens the weapon grid");
    game_handle_key(KEY_ESC);
    EXPECT(!G.showWeaponPicker && G.gameState == GS_PLAYING, "Esc closes it without pausing");
    G.ammo[0][W_FUEL] = 1;
    float x0 = G.tanks[0].x;
    game_handle_key('d');
    game_handle_key('a');
    game_handle_key('a');
    EXPECT(G.tanks[0].x != x0 || G.tanks[0].fuel > 0 || G.ammo[0][W_FUEL] == 0, "A / D drive on Fuel");
    game_handle_key(' ');
    for (int t = 0; t < 10; t++) game_tick();
    int live = -1;
    for (int i = 0; i < MAX_PROJECTILES; i++) if (G.projectiles[i].active) live = i;
    EXPECT(G.gameState == GS_ANIMATING && live >= 0, "Space fires");
    game_handle_key('p');
    float x = live >= 0 ? G.projectiles[live].x : 0, y = live >= 0 ? G.projectiles[live].y : 0;
    int frame = G.frameCount;
    for (int t = 0; t < 120; t++) game_tick();
    EXPECT(G.gameState == GS_PAUSED && G.frameCount == frame && live >= 0 &&
           G.projectiles[live].x == x && G.projectiles[live].y == y,
           "P pauses mid-flight and nothing moves while paused");
    game_handle_key(' ');
    game_handle_key('q');
    EXPECT(G.gameState == GS_PAUSED && !G.quit, "Space and Q do nothing in the pause menu");
    game_handle_key(KEY_F1);
    EXPECT(G.gameState == GS_PAUSED && G.screen == SCR_HELP, "F1 opens help over the pause menu");
    game_handle_key(KEY_ESC);
    EXPECT(G.gameState == GS_PAUSED && G.screen == SCR_NONE, "and Esc returns to the pause menu");
    G.pauseCursor = PAUSE_RESUME;
    game_handle_key(KEY_ENTER);
    EXPECT(G.gameState == GS_ANIMATING, "Enter on Resume returns to the flight");
    for (int t = 0; t < 5; t++) game_tick();
    EXPECT(live >= 0 && (G.projectiles[live].x != x || G.projectiles[live].y != y || !G.projectiles[live].active),
           "and the shell flies on");
    game_handle_key(KEY_ESC);
    for (int i = 0; i < PAUSE_MENU; i++) game_handle_key(KEY_DOWN);
    game_handle_key(KEY_ENTER);
    EXPECT(G.gameState == GS_START && G.screen == SCR_TITLE && !G.quit,
           "the pause menu's Main Menu returns to the title");

    /* game over with a human: a menu that waits; its Quit exits */
    set_defaults();
    headless_field();
    G.pStrategy[0] = STRAT_BALANCED;
    G.pStrategy[1] = STRAT_TACTICAL;
    game_reset_to_start();
    game_start_from_menu();
    G.tanks[0].isAI = false;                      /* pretend Player 1 is at the keyboard */
    for (long t = 0; t < 60L * 60 * 30 && G.gameState != GS_GAMEOVER; t++) {
        if (G.gameState == GS_PLAYING && G.currentPlayer == 0) game_fire();
        game_tick();
    }
    EXPECT(G.gameState == GS_GAMEOVER && G.autoplayTimer == 0 && G.gameoverCursor == GAMEOVER_NEXT,
           "a match with a human ends on a menu with no countdown");
    for (int t = 0; t < 600; t++) game_tick();
    game_handle_key(' ');
    EXPECT(G.gameState == GS_GAMEOVER, "it waits, and Space does not choose");
    game_handle_key(KEY_UP);
    EXPECT(G.gameoverCursor == GAMEOVER_QUIT, "Up wraps to Quit");
    game_handle_key(KEY_ENTER);
    EXPECT(G.quit, "the game-over menu's Quit exits");

    /* nobody human: the next match starts by itself after AUTOPLAY_MS */
    for (int round = 0; round < 2; round++) {
        set_defaults();
        headless_field();
        G.pStrategy[0] = STRAT_NEURAL;
        G.pStrategy[1] = STRAT_BALANCED;
        game_reset_to_start();
        game_start_from_menu();
        for (long t = 0; t < 60L * 60 * 30 && G.gameState != GS_GAMEOVER; t++) game_tick();
        int match = G.matchNumber;
        if (round == 0) {
            EXPECT(G.gameState == GS_GAMEOVER && G.autoplayTimer > 0,
                   "with nobody human the game-over menu counts down");
            int almost = (int)(AUTOPLAY_MS / TICK_MS) - 2;
            for (int t = 0; t < almost; t++) game_tick();
            EXPECT(G.gameState == GS_GAMEOVER, "the menu stays up during the countdown");
            for (int t = 0; t < 4; t++) game_tick();
            EXPECT(G.matchNumber == match + 1 &&
                   (G.gameState == GS_PLAYING || G.gameState == GS_ANIMATING),
                   "then the next match starts by itself");
        } else {
            game_handle_key(KEY_DOWN);
            for (int t = 0; t < (int)(AUTOPLAY_MS / TICK_MS) * 2; t++) game_tick();
            EXPECT(G.gameState == GS_GAMEOVER && G.autoplayTimer == 0 &&
                   G.gameoverCursor == GAMEOVER_MENU && G.matchNumber == match,
                   "any key stops the countdown and keeps the menu");
        }
    }

    /* a series ends after its length, and offers a new one */
    set_defaults();
    headless_field();
    G.pStrategy[0] = STRAT_AGGRESSIVE;
    G.pStrategy[1] = STRAT_BALANCED;
    G.seriesLength = 2;
    game_reset_to_start();
    game_start_from_menu();
    for (long t = 0; t < 60L * 60 * 60 && !(G.gameState == GS_GAMEOVER && G.matchNumber == 2); t++) game_tick();
    EXPECT(G.gameState == GS_GAMEOVER && G.seriesOver && G.autoplayTimer == 0,
           "a two-match series stops after its second match");
    game_handle_key(KEY_ENTER);
    EXPECT(G.matchNumber == 1 && G.gameState != GS_GAMEOVER, "Next starts a new series");

    /* the campaign: a briefing, a locked battle, the shop */
    set_defaults();
    headless_field();
    game_reset_to_start();
    G.menuCursor[SCR_TITLE] = TITLE_CAMPAIGN;
    game_handle_key(KEY_ENTER);
    EXPECT(G.screen == SCR_CAMPAIGN && G.menuCursor[SCR_CAMPAIGN] == 0, "Campaign opens on the first battle");
    G.menuCursor[SCR_CAMPAIGN] = 3;
    game_handle_key(KEY_ENTER);
    EXPECT(G.screen == SCR_CAMPAIGN, "a locked battle stays locked");
    G.menuCursor[SCR_CAMPAIGN] = 0;
    game_handle_key(KEY_ENTER);
    EXPECT(G.screen == SCR_BRIEFING && G.briefingBattle == 0, "an open battle shows its briefing");
    G.headless = false;
    game_handle_key(KEY_ENTER);
    EXPECT(G.gameState == GS_STORE && G.mode == MODE_CAMPAIGN && G.numPlayers == 2 &&
           G.wallets[0] == G.records.campWallet, "Deploy opens the shop with the war chest");

    /* the attract demo: a quiet title starts it, any key ends it */
    set_defaults();
    headless_field();
    game_reset_to_start();
    for (int i = 0; i < 40; i++) ui_tick(1000);
    EXPECT(G.mode == MODE_DEMO && G.gameState != GS_START, "a quiet title starts the demo");
    game_handle_key('x');
    EXPECT(G.gameState == GS_START && G.screen == SCR_TITLE && G.mode != MODE_DEMO,
           "any key returns from the demo to the title");

    kittykb_event key = {.key = 'c', .action = KITTYKB_ACTION_PRESS};
    EXPECT(!kittyts_is_interrupt(&key), "plain c is not an interrupt");
    key.modifiers = KITTYKB_MOD_CTRL;
    EXPECT(kittyts_is_interrupt(&key), "Ctrl+C is an interrupt");
    key.key = 0x0441u;
    EXPECT(!kittyts_is_interrupt(&key), "unmapped Cyrillic key");
    key.base_layout_key = 'c';
    EXPECT(kittyts_is_interrupt(&key), "Ctrl+C on a Cyrillic layout");
    key.action = KITTYKB_ACTION_RELEASE;
    EXPECT(!kittyts_is_interrupt(&key), "key release does not interrupt");
    key = (kittykb_event){.key = 3u, .action = KITTYKB_ACTION_PRESS};
    EXPECT(kittyts_is_interrupt(&key), "the raw ETX byte is an interrupt");
#undef EXPECT
    return failures ? 1 : 0;
}

/* Test modes keep their options file in a private directory, so no test can
 * change the player's saved setup. It is made under $TMPDIR (default /tmp), so
 * a caller can sandbox it and clean up even when a test is killed mid-run. */
static char config_scratch[PATH_MAX];

static void remove_config_scratch(void)
{
    char path[sizeof config_scratch + 32];
    snprintf(path, sizeof path, "%s/bashed-earth.conf", config_scratch);
    unlink(path);
    rmdir(config_scratch);
}

static void isolate_config(void)
{
    const char *base = getenv("TMPDIR");
    if (!base || !*base) base = "/tmp";
    int len = snprintf(config_scratch, sizeof config_scratch, "%s/bashed-earth-test-XXXXXX", base);
    if (len < 0 || (size_t)len >= sizeof config_scratch) {
        fprintf(stderr, "bashed-earth: TMPDIR is too long\n");
        exit(1);
    }
    if (!mkdtemp(config_scratch)) { perror("mkdtemp"); exit(1); }
    setenv("XDG_CONFIG_HOME", config_scratch, 1);
    setenv("XDG_DATA_HOME", config_scratch, 1);
    setenv("HOME", config_scratch, 1);
    atexit(remove_config_scratch);
}

/* ---------- render test: dump framebuffer screenshots as PPM ---------- */
static const char *render_dir = ".";
static int rendered;

static void dump_ppm(const char *name)
{
    char path[PATH_MAX];
    snprintf(path, sizeof path, "%s/render_%s.ppm", render_dir, name);
    FILE *f = fopen(path, "wb");
    if (!f) { printf("FAIL: cannot write %s\n", path); return; }
    int w = render_out_width(), h = render_out_height();
    fprintf(f, "P6\n%d %d\n255\n", w, h);
    const uint8_t *fb = render_fb();
    for (int i = 0; i < w * h; i++)
        fwrite(fb + i * 4, 1, 3, f);
    fclose(f);
    rendered++;
    printf("wrote %s\n", path);
}

static void shot(const char *name)
{
    render_frame();
    render_frame();            /* past the screen-change fade */
    for (int i = 0; i < 12; i++) render_frame();
    dump_ppm(name);
}

static void run_until_action(long limit)
{
    for (long tries = 0; tries < limit; tries++) {
        game_tick();
        bool blast = false;
        for (int i = 0; i < MAX_BLASTS; i++) blast |= G.blasts[i].active && G.blasts[i].age > 4;
        if (blast) return;
    }
}

static double frame_luma(void)
{
    int w = render_out_width(), h = render_out_height();
    const uint8_t *fb = render_fb();
    double sum = 0;
    for (int i = 0; i < w * h; i++)
        sum += 0.299 * fb[i * 4] + 0.587 * fb[i * 4 + 1] + 0.114 * fb[i * 4 + 2];
    return sum / ((double)w * h);
}

/* Regression: the field once dipped to black when a shot left the barrel,
 * when it landed and when the next tank took over. Play the human's shot
 * through to the next turn, drawing every frame as the game does, and
 * check no screen-change fade starts and no frame goes dark. */
static bool turn_change_stays_lit(void)
{
    for (int i = 0; i < 30; i++) render_frame();   /* past the resume fade */
    double base = frame_luma();
    int shooter = G.currentPlayer;
    G.currentWeapon = W_MISSILE;
    G.ammo[0][W_MISSILE] = 1;
    game_handle_key(' ');
    bool fired = G.gameState == GS_ANIMATING;
    bool turned = false;
    float worstFade = 0;
    double darkest = base;
    for (int frame = 0; frame < 30 * 60 && !turned; frame++) {
        game_tick();
        game_tick();
        render_frame();
        worstFade = fmaxf(worstFade, render_fade_level());
        double luma = frame_luma();
        if (luma < darkest) darkest = luma;
        turned = G.gameState == GS_PLAYING && G.currentPlayer != shooter;
    }
    bool ok = fired && turned && worstFade < 0.02f && darkest > base * 0.8;
    printf("%s: a turn change keeps the field lit (fired %d, next turn %d, fade %.2f, "
           "darkest frame %.0f%% of the aiming frame)\n", ok ? "PASS" : "FAIL", fired, turned,
           worstFade, base > 0 ? 100.0 * darkest / base : 0.0);
    return ok;
}

static int render_test(unsigned seed)
{
    int failed = 0;
    setvbuf(stdout, NULL, _IONBF, 0);
    srand(seed);
    frand_seed(seed * 2654435761u + 1);
    set_defaults();
    G.headless = true;
    G.W = 1000;
    G.H = 640;
    const char *size = getenv("BASHED_EARTH_RENDER_SIZE");
    int rw, rh;
    if (size && sscanf(size, "%dx%d", &rw, &rh) == 2 && rw >= 320 && rh >= 200 && rw <= 4096 && rh <= 4096) {
        G.W = rw;
        G.H = rh;
    }
    art_init();
    render_init(G.W, G.H);

    /* the front end */
    game_reset_to_start();
    shot("title");
    G.settings.backdrop = BACKDROP_PLAIN;      /* what inline transports get on Auto */
    shot("title_plain");
    G.settings.backdrop = BACKDROP_AUTO;
    ui_open(SCR_SETUP);
    G.settings.seat[1] = SEAT_CPU + STRAT_TACTICAL;
    G.settings.seat[2] = SEAT_HUMAN;
    G.startCursor = 2;
    shot("setup");
    ui_open(SCR_SETTINGS);
    shot("settings");
    for (int p = 0; p < HELP_PAGES; p++) {
        char name[32];
        G.helpPage = p;
        ui_open(SCR_HELP);
        snprintf(name, sizeof name, "help%d", p + 1);
        shot(name);
    }
    G.records.matches = 42; G.records.wins = 25; G.records.kills = 61; G.records.shots = 380;
    G.records.hits = 171; G.records.damage = 9120; G.records.bestHit = 96; G.records.seconds = 15730;
    G.records.campaignReached = 5;
    G.records.stars[0] = 3; G.records.stars[1] = 2; G.records.stars[2] = 3; G.records.stars[3] = 1;
    ui_open(SCR_RECORDS);
    shot("records");
    campaign_new();
    ui_open(SCR_CAMPAIGN);
    shot("campaign");
    G.briefingBattle = CAMPAIGN_BATTLES - 1;
    ui_open(SCR_BRIEFING);
    shot("briefing");

    /* the shop, as a human */
    set_defaults();
    G.W = render_width();
    G.H = render_height();
    G.pEnabled[1] = G.pEnabled[2] = true;
    G.terrainSetting = TERRAIN_CANYON + 1;
    game_reset_to_start();
    G.headless = false;
    game_start_from_menu();
    if (G.gameState == GS_STORE) {
        G.purchases[0][W_MISSILE] = 3;
        G.storeCursor = 2;
        shot("store");
        G.storeTab = TAB_UPGRADES;
        G.storeCursor = 0;
        game_buy_upgrade(0, UPG_ARMOR);
        shot("store_upgrades");
        G.storeTab = TAB_WEAPONS;
        game_store_confirm();
    }
    /* the human's turn: HUD and weapon grid */
    for (int i = 0; i < 600 && !game_human_turn(); i++) game_tick();
    G.ammo[0][W_CLUSTER] = 2;
    G.ammo[0][W_LANCE] = 1;
    G.ammo[0][W_SKYSTRIKE] = 1;
    G.currentWeapon = W_CLUSTER;
    G.tanks[0].angle = 60;
    G.tanks[0].power = 62;
    shot("hud");
    /* the YOUR TURN banner, settled: clear of the turn chip */
    game_set_banner("YOUR TURN", G.tanks[0].color, 1000);
    shot("hud_banner");
    game_set_banner("Player 2, YOUR TURN", G.tanks[0].color, 1150);   /* too long for the gap */
    shot("hud_banner_long");
    G.bannerTime = 0;
    G.showWeaponPicker = true;
    G.pickerCursor = 13;
    shot("picker");
    G.showWeaponPicker = false;
    game_handle_key('p');
    shot("paused");
    game_handle_key('p');
    if (!turn_change_stays_lit()) failed++;

    /* every world, mid-battle, with something going off */
    static const int WEAPON_SHOWCASE[BIOME_COUNT] = { W_NAPALM, W_CLUSTER, W_FROST, W_NUKE, W_LANCE, W_SKYSTRIKE };
    for (int b = 0; b < BIOME_COUNT; b++) {
      /* a match the CPUs finish before the showcase shot is played again
       * from another seed, so every world frame is mid-battle */
      for (int attempt = 0; attempt < 4; attempt++) {
        if (attempt) frand_seed(seed * 2654435761u + 101u * (unsigned)(b + 1) + (unsigned)attempt);
        set_defaults();
        G.W = render_width();
        G.H = render_height();
        G.headless = true;
        G.pEnabled[1] = G.pEnabled[2] = true;
        G.pStrategy[0] = STRAT_AGGRESSIVE;
        G.terrainSetting = b + 1;
        G.precipSetting = b == TERRAIN_VOLCANIC || b == TERRAIN_ICE ? SET_STRONG : SET_RANDOM;
        G.stormSetting = b == TERRAIN_CANYON ? 1 : 0;
        game_reset_to_start();
        game_start_from_menu();
        G.headless = false;                   /* effects on */
        for (int i = 0; i < 240; i++) game_tick();
        for (int i = 0; i < G.numPlayers; i++) G.ammo[i][WEAPON_SHOWCASE[b]] = 5;
        for (long t = 0; t < 4000 && !(G.gameState == GS_PLAYING && G.pendingAIFire > 0); t++) game_tick();
        if (G.gameState == GS_PLAYING) game_select_weapon(WEAPON_SHOWCASE[b]);
        run_until_action(3000);
        if (G.gameState != GS_GAMEOVER) break;
      }
        char name[40];
        snprintf(name, sizeof name, "world_%s", BIOMES[b].name);
        for (char *c = name; *c; c++) if (*c >= 'A' && *c <= 'Z') *c = (char)(*c - 'A' + 'a'); else if (*c == ' ') *c = '_';
        shot(name);
        if (b == TERRAIN_GRASS || b == TERRAIN_VOLCANIC) {
            G.settings.backdrop = BACKDROP_PLAIN;
            strncat(name, "_plain", sizeof name - strlen(name) - 1);
            shot(name);
            G.settings.backdrop = BACKDROP_AUTO;
        }
    }

    /* the end of a match */
    for (long i = 0; i < 200000 && G.gameState != GS_GAMEOVER; i++) game_tick();
    shot("gameover");

    /* a window that changed size mid-match: letterboxed */
    render_set_output(render_width() + 240, render_height() + 60);
    shot("letterbox");
    render_set_output(render_width(), render_height());
    render_shutdown();
    art_shutdown();
    if (failed) return 1;
    printf("PASS: %d frames rendered\n", rendered);
    return 0;
}

/* ---------- interactive ---------- */
static bool profile_save_ok(void)
{
    /* never stall a shot in flight on a file write */
    return G.gameState != GS_ANIMATING && G.gameState != GS_TURN_ENDING;
}

static int run(void)
{
    set_defaults();
    profile_load();
    art_init();

    char missing[512];
    int artMissing = art_missing(missing, sizeof missing);
    if (artMissing)
        fprintf(stderr, "bashed-earth: %d art file%s missing under %s (%s); drawing plain stand-ins\n",
                artMissing, artMissing == 1 ? "" : "s", art_root(), missing);

    /* handlers first, so a signal while the terminal is being set up
     * still puts it back */
    signal(SIGINT, on_signal);
    signal(SIGTERM, on_signal);
    signal(SIGHUP, on_signal);
    signal(SIGQUIT, on_signal);
    int w, h;
    if (!term_init(&w, &h)) {
        fprintf(stderr, "bashed-earth: needs an interactive terminal with the kitty\n");
        fprintf(stderr, "graphics protocol (kitty/kilix). Or try --selftest.\n");
        return 1;
    }
    atexit(term_shutdown);

    srand((unsigned)time(NULL));
    G.W = w;
    G.H = h;
    G.inlineFrames = term_inline_frames();
    render_init(w, h);
    sound_init();
    profile_apply_settings();
    game_on_match_over = ui_match_over;
    game_on_match_start = ui_match_start;
    game_reset_to_start();
    ui_open(SCR_TITLE);

    const double FRAME_MS = 1000.0 / 30;   /* 30 fps render, 60 Hz logic */
    double next = now_ms();
    /* BASHED_EARTH_TRACE=file: one line of state per frame, for the pty
     * smoke test to check the real game against */
    const char *tracePath = getenv("BASHED_EARTH_TRACE");
    FILE *trace = tracePath && tracePath[0] ? fopen(tracePath, "w") : NULL;
    long frameNo = 0;

    while (!G.quit) {
        int key;
        while ((key = term_poll_key()) != -1)
            game_handle_key(key);
        int ax, ay;
        unsigned pressed, held;
        term_poll_gamepads(&ax, &ay, &pressed, &held);
        ui_pad(pressed, held, ax, ay);

        /* a resize: menus take the new size at once; a match keeps its
         * field and is letterboxed into the window until it ends */
        int nw, nh;
        if (term_check_resize(&nw, &nh)) {
            if (G.gameState == GS_START) {
                G.W = nw;
                G.H = nh;
                render_init(nw, nh);
            } else {
                render_set_output(nw, nh);
            }
        }
        if (G.gameState == GS_START && (render_width() != render_out_width() ||
                                        render_height() != render_out_height())) {
            G.W = render_out_width();
            G.H = render_out_height();
            render_init(G.W, G.H);
        }

        ui_tick((float)FRAME_MS);
        game_tick();
        game_tick();
        if (G.profileDirty && profile_save_ok()) profile_save();

        render_frame();
        term_present(render_fb(), render_out_width(), render_out_height());
        if (trace) {
            const Tank *t = G.numPlayers > 0 ? &G.tanks[G.currentPlayer] : NULL;
            fprintf(trace, "frame=%ld state=%d screen=%d cursor=%d mode=%d demo=%d inline=%d w=%d h=%d "
                    "outw=%d volume=%d player=%d human=%d weapon=%d angle=%d power=%d x=%d\n",
                    frameNo, G.gameState, G.screen,
                    G.screen >= 0 && G.screen < SCR_COUNT ? G.menuCursor[G.screen] : -1,
                    G.mode, G.mode == MODE_DEMO, G.inlineFrames, render_width(), render_height(),
                    render_out_width(), G.settings.volume, G.currentPlayer,
                    t ? !t->isAI : 0, G.currentWeapon, t ? (int)lroundf(t->angle) : 0,
                    t ? (int)lroundf(t->power) : 0, t ? (int)lroundf(t->x) : 0);
            fflush(trace);
        }
        frameNo++;

        next += FRAME_MS;
        double wait = next - now_ms();
        if (wait < -100) next = now_ms();   /* fell behind badly; resync */
        sleep_ms(wait);
    }

    if (trace) fclose(trace);
    if (G.profileDirty) profile_save();
    sound_shutdown();
    render_shutdown();
    art_shutdown();
    return 0;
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

static bool parse_matches_arg(const char *text, int *value)
{
    char *end = NULL;
    errno = 0;
    long parsed = strtol(text, &end, 10);
    if (!text[0] || errno == ERANGE || *end || parsed < 1 || parsed > 1000)
        return false;
    *value = (int)parsed;
    return true;
}

int unit_test(void);
int campaign_test(void);

static void usage(void)
{
    printf("bashed-earth %s - turn-based artillery for kitty-graphics terminals\n\n"
           "usage: bashed-earth [option]\n"
           "  (no option)              play\n"
           "  --help                   this text\n"
           "  --version                print the version\n"
           "  --selftest [seed [n]]    play n headless CPU matches and check invariants\n"
           "  --render-test [seed [dir]]  write every screen as render_*.ppm\n"
           "  --menu-test              drive the menus headless\n"
           "  --neural-test            check the neural gunner\n"
           "  --unit-test              rules, economy, campaign and profile checks\n"
           "  --campaign-test          play all 12 campaign battles to the end (slow)\n\n"
           "Environment: BASHED_EARTH_ASSETS (asset folder), BASHED_EARTH_SKIP_PROBE,\n"
           "BASHED_EARTH_RENDER_SIZE=WxH (render test), BASHED_EARTH_TRACE=file (a line\n"
           "of state per frame). Progress is kept under\n"
           "$XDG_DATA_HOME/bashed-earth.\n", BASHED_EARTH_VERSION);
}

int main(int argc, char **argv)
{
    if (argc > 1 && strcmp(argv[1], "--version") && strcmp(argv[1], "--help") && !strncmp(argv[1], "--", 2))
        isolate_config();
    if (argc == 2 && !strcmp(argv[1], "--neural-test")) return neural_test();
    if (argc == 2 && !strcmp(argv[1], "--menu-test")) return menu_test();
    if (argc == 2 && !strcmp(argv[1], "--unit-test")) return unit_test();
    if (argc == 2 && !strcmp(argv[1], "--campaign-test")) return campaign_test();
    if (argc == 2 && !strcmp(argv[1], "--help")) { usage(); return 0; }
    if (argc > 1 && !strcmp(argv[1], "--selftest")) {
        unsigned seed = 1337;
        int matches = 3;
        if (argc > 4 || (argc > 2 && !parse_uint_arg(argv[2], &seed)) ||
            (argc > 3 && !parse_matches_arg(argv[3], &matches))) {
            fprintf(stderr, "bashed-earth: invalid --selftest arguments\n");
            return 2;
        }
        return selftest(seed, matches);
    }
    if (argc > 1 && !strcmp(argv[1], "--render-test")) {
        unsigned seed = 1337;
        if (argc > 4 || (argc > 2 && !parse_uint_arg(argv[2], &seed))) {
            fprintf(stderr, "bashed-earth: invalid --render-test arguments\n");
            return 2;
        }
        if (argc > 3) render_dir = argv[3];
        return render_test(seed);
    }
    if (argc == 2 && !strcmp(argv[1], "--version")) {
        printf("bashed-earth %s\n", BASHED_EARTH_VERSION);
        return 0;
    }
    if (argc > 1) {
        fprintf(stderr, "bashed-earth: unknown option '%s'\n", argv[1]);
        return 2;
    }
    return run();
}

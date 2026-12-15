/* Headless verification: rules and physics checks, level reachability,
 * input routing, a deterministic bot-driven selftest, the render corpus,
 * audio synthesis, and campaign dumps. */
#include "render_int.h"

#include <errno.h>
#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>
#include <time.h>

static int failures, checks;
static void timing_tests(void);

#define CHECK(cond, ...) do { \
    checks++; \
    if (!(cond)) { failures++; fprintf(stderr, "FAIL %s:%d: ", __FILE__, __LINE__); \
                   fprintf(stderr, __VA_ARGS__); fputc('\n', stderr); } \
} while (0)

static void headless(void)
{
    setenv("KILIX_JPAK_NO_PROFILE", "1", 1);
}

static void fresh(uint32_t seed)
{
    headless();
    game_init(640, 400, seed);
    G.headless = true;
    G.scripted = true;
}

static void start(int index)
{
    game_start_level(index);
    G.state = GS_PLAY;
    G.transition = 0;
    memset(&G.in, 0, sizeof G.in);
}

static void ticks(int n)
{
    for (int i = 0; i < n; i++) {
        game_tick();
        G.in.jump_pressed = false;
        G.in.shoot_pressed = false;
    }
}

/* A blank test level: a floor, open air, nothing else. */
static void blank_level(int w, int h)
{
    start(0);
    Level *L = &G.level;
    memset(L->t, 0, sizeof L->t);
    memset(L->secret_id, 0, sizeof L->secret_id);
    L->w = w; L->h = h;
    for (int x = 0; x < w; x++) { L->t[h - 1][x] = T_SOLID; L->t[h - 2][x] = T_SOLID; }
    L->ent_count = 0;
    L->kind = LK_STAGE;
    G.ent_count = 0;
    G.mover_count = 0;
    phys_tiles_reset(L, &G.ts);
    phys_player_reset(&G.player, 5 * TILE, (float)((h - 2) * TILE - PH));
    G.checkpoint_x = G.player.x; G.checkpoint_y = G.player.y;
    G.hearts = G.max_hearts = 3;
    G.exit_open = false;
    render_level_changed();
}

static float floor_y(void) { return (float)((G.level.h - 2) * TILE - PH); }

static float jump_apex(int hold_frames, bool second_press)
{
    float top = G.player.y;
    G.in.jump = true; G.in.jump_pressed = true;
    for (int f = 0; f < 120; f++) {
        if (f == hold_frames) G.in.jump = false;
        if (second_press && f == hold_frames + 3) { G.in.jump = true; G.in.jump_pressed = true; }
        if (second_press && f == hold_frames + 60) G.in.jump = false;
        ticks(1);
        if (G.player.y < top) top = G.player.y;
    }
    G.in.jump = false;
    ticks(60);
    return (floor_y() - top) / TILE;
}

static void physics_tests(void)
{
    fresh(5);
    blank_level(60, 30);
    float tap = jump_apex(3, false);
    float full = jump_apex(18, false);
    float jet = jump_apex(90, false);
    float second = jump_apex(10, true);
    CHECK(tap > .8f && tap < 2.0f, "tap jump height %.2f tiles", tap);
    CHECK(full > 2.4f && full < 3.6f, "full jump height %.2f tiles", full);
    CHECK(jet > 9.0f && jet < 20.0f, "held jump becomes jet flight: %.2f tiles", jet);
    CHECK(second > full, "second press fires the jetpack: %.2f vs %.2f", second, full);
    CHECK(G.player.grounded && fabsf(G.player.y - floor_y()) < .01f, "lands on the floor");
    CHECK(G.player.fuel > .99f, "fuel refills on the ground (%.2f)", G.player.fuel);

    /* run speed and friction */
    G.in.right = true; ticks(40);
    float vx = G.player.vx;
    CHECK(vx > 110 && vx < 130, "run speed %.1f", vx);
    G.in.right = false; ticks(12);
    CHECK(fabsf(G.player.vx) < 1, "stops quickly (%.1f)", G.player.vx);

    /* coyote time: jump a few frames after leaving a ledge */
    blank_level(60, 30);
    for (int x = 8; x < 60; x++) { G.level.t[28][x] = 0; G.level.t[29][x] = 0; }
    G.player.x = 7 * TILE + 2;
    G.in.right = true;
    int frames_after = 0;
    for (int f = 0; f < 60 && frames_after < 4; f++) {
        ticks(1);
        if (!G.player.grounded) frames_after++;
    }
    G.in.jump = true; G.in.jump_pressed = true; ticks(1);
    CHECK(G.player.vy < -300, "coyote jump works 4 frames after the edge (vy %.0f)", G.player.vy);
    G.in.jump = false; G.in.right = false;

    /* jump buffer: press just before landing */
    blank_level(60, 30);
    G.player.y = floor_y() - 40; G.player.vy = 200; G.player.grounded = false;
    for (int f = 0; f < 40; f++) {
        if (G.player.y > floor_y() - 14 && !G.in.jump) { G.in.jump = true; G.in.jump_pressed = true; }
        ticks(1);
        if (G.player.vy < -300) break;
    }
    CHECK(G.player.vy < -300, "buffered jump fires on landing (vy %.0f)", G.player.vy);
    G.in.jump = false; ticks(80);

    /* one-way ledge: land on it, drop through with down */
    blank_level(40, 30);
    for (int x = 3; x < 10; x++) G.level.t[25][x] = T_PLATFORM;
    G.player.x = 5 * TILE; G.player.y = 20 * TILE; G.player.vy = 0; G.player.grounded = false;
    ticks(60);
    CHECK(G.player.grounded && fabsf(G.player.y + PH - 25 * TILE) < .1f, "stands on a ledge (y %.1f)", G.player.y);
    G.in.down = true; ticks(30); G.in.down = false;
    CHECK(G.player.y + PH > 26 * TILE, "drops through with down (y %.1f)", G.player.y);

    /* spring */
    blank_level(40, 30);
    G.level.t[27][6] = T_SPRING;
    G.player.x = 6 * TILE + 3; G.player.y = 20 * TILE; G.player.grounded = false;
    float top = 1e9f;
    for (int f = 0; f < 120; f++) { ticks(1); if (G.player.y < top) top = G.player.y; }
    CHECK(top < 21 * TILE, "spring launches about 7 tiles high (top row %.1f)", top / TILE);

    /* water slows a fall, fans lift */
    blank_level(40, 30);
    for (int y = 15; y < 28; y++) for (int x = 2; x < 20; x++) G.level.t[y][x] = T_WATER;
    G.player.x = 8 * TILE; G.player.y = 16 * TILE; G.player.vy = 0; G.player.grounded = false;
    ticks(30);
    CHECK(G.player.in_water && G.player.vy < 90, "sinks slowly in water (vy %.0f)", G.player.vy);
    blank_level(40, 30);
    G.level.t[27][10] = T_FAN;
    G.player.x = 10 * TILE + 3; G.player.y = 25 * TILE - PH; G.player.grounded = false;
    ticks(40);
    CHECK(G.player.y < 22 * TILE, "fan updraft lifts (row %.1f)", G.player.y / TILE);

    /* conveyor carries */
    blank_level(40, 30);
    for (int x = 0; x < 40; x++) G.level.t[28][x] = T_CONV_R;
    float x0 = G.player.x;
    ticks(60);
    CHECK(G.player.x > x0 + 40, "belt carries Kilix (%.1f px)", G.player.x - x0);

    /* crumbling grate gives way and regrows */
    blank_level(40, 30);
    for (int x = 3; x < 8; x++) G.level.t[22][x] = T_CRUMBLE;
    G.player.x = 5 * TILE; G.player.y = 22 * TILE - PH; G.player.grounded = true;
    ticks(50);
    CHECK(G.player.y > 22 * TILE, "grate collapses under Kilix (row %.1f)", G.player.y / TILE);
    ticks(300);
    CHECK(G.ts.state[22][5] == 0, "grate regrows");

    /* blaster breaks cracked blocks */
    blank_level(40, 30);
    G.level.t[27][9] = T_CRACKED; G.level.t[26][9] = T_CRACKED;
    G.player.facing = 1;
    G.in.shoot = true; G.in.shoot_pressed = true; ticks(1); G.in.shoot = false;
    ticks(30);
    CHECK(G.ts.state[27][9] == 2 || G.ts.state[26][9] == 2, "a bolt breaks a cracked block");

    /* spikes hurt, molten pools return to the beacon */
    blank_level(40, 30);
    G.level.t[27][8] = T_SPIKE_UP;
    G.in.right = true; ticks(60); G.in.right = false;
    CHECK(G.hearts == 2, "spikes cost a heart (%d)", G.hearts);
    ticks(120);
    blank_level(40, 30);
    for (int x = 8; x < 14; x++) { G.level.t[28][x] = T_LIQUID; G.level.t[29][x] = T_SOLID; }
    float cx = G.checkpoint_x;
    G.in.right = true;
    for (int f = 0; f < 90 && G.hearts == 3; f++) ticks(1);
    G.in.right = false;
    CHECK(G.hearts == 2 && fabsf(G.player.x - cx) < 4, "molten pool: one heart, back to beacon (%d, %.0f)", G.hearts, G.player.x - cx);
}

static Entity *add_entity(int kind, float x, float y, float w, float h, int hp)
{
    Entity *e = &G.ents[G.ent_count++];
    memset(e, 0, sizeof *e);
    e->active = true; e->kind = (uint8_t)kind;
    e->x = x; e->y = y; e->w = w; e->h = h; e->hp = hp;
    e->home_x = x; e->home_y = y; e->vx = -30;
    return e;
}

static void entity_tests(void)
{
    fresh(9);
    blank_level(60, 30);
    /* bolts and the hundredth bolt */
    G.bolts = 99;
    int lives = G.lives;
    add_entity(E_BOLT, G.player.x + 30, G.player.y + 4, 8, 8, 0);
    G.in.right = true; ticks(30); G.in.right = false;
    CHECK(G.bolts_level == 1 && G.lives == lives + 1 && G.bolts == 0, "100 bolts make a life");
    /* relic */
    blank_level(60, 30);
    Entity *r = add_entity(E_RELIC, G.player.x + 20, G.player.y, 12, 12, 0);
    r->arg = 2;
    G.in.right = true; ticks(20); G.in.right = false;
    CHECK(G.relic_mask == 4 && G.relics_level == 1, "relic sets its bit (%d)", G.relic_mask);
    /* checkpoint */
    blank_level(60, 30);
    add_entity(E_CHECKPOINT, G.player.x + 40, G.player.y + PH - 32, 12, 32, 0);
    G.in.right = true; ticks(30); G.in.right = false;
    CHECK(G.checkpoint_x > 5 * TILE + 20, "beacon moves the checkpoint");
    /* stomping a crawler */
    blank_level(60, 30);
    Entity *c = add_entity(E_CRAWLER, G.player.x - 2, floor_y() + PH - 11, 14, 11, 1);
    c->vx = 0;
    G.player.y -= 50; G.player.vy = 100; G.player.grounded = false;
    int score = G.score;
    ticks(20);
    CHECK(!c->active && G.hearts == 3 && G.score > score, "stomp defeats a crawler without harm");
    /* shell beetle: front bolts glance off, back bolts hurt */
    blank_level(60, 30);
    Entity *b = add_entity(E_BEETLE, G.player.x + 60, floor_y() + PH - 12, 18, 12, 3);
    b->vx = -1;   /* facing Kilix */
    G.player.facing = 1;
    G.in.shoot = true; G.in.shoot_pressed = true; ticks(1); G.in.shoot = false; ticks(20);
    CHECK(b->hp == 3, "beetle shrugs off a bolt from the front (hp %d)", b->hp);
    b->vx = 1;    /* now facing away */
    b->x = G.player.x + 60;
    G.in.shoot = true; G.in.shoot_pressed = true; ticks(1); G.in.shoot = false; ticks(20);
    CHECK(b->hp < 3, "beetle takes a bolt in the back (hp %d)", b->hp);
    /* turret shoots, the shot hurts */
    blank_level(60, 30);
    add_entity(E_TURRET, G.player.x + 90, floor_y() + PH - 11, 14, 11, 3)->t = .1f;
    G.ents[G.ent_count - 1].vx = 0;
    ticks(200);
    CHECK(G.hearts < 3, "turret shots hurt (%d hearts)", G.hearts);
    /* i-frames: two hits in a row only cost one heart */
    blank_level(60, 30);
    game_hurt("t"); game_hurt("t");
    CHECK(G.hearts == 2, "invulnerability frames after a hit");
    /* death, lives and game over */
    blank_level(60, 30);
    G.lives = 0;
    game_kill_player("t");
    ticks(200);
    CHECK(G.state == GS_GAMEOVER, "last life leads to game over (state %d)", G.state);
    G.score = 1000;
    game_handle_key(KEY_ENTER);
    CHECK(G.state == GS_INTRO && G.score == 500 && G.lives > 0, "continue halves the score");
}

static void boss_tests(void)
{
    for (int bt = 0; bt < BOSS_COUNT; bt++) {
        fresh(11 + (uint32_t)bt);
        int idx = bt * LEVELS_PER_WORLD + 3;
        start(idx);
        CHECK(G.boss.active && G.boss.type == bt, "boss %d spawns", bt);
        CHECK(!G.exit_open, "boss %d: gate starts closed", bt);
        ticks(200);
        int hp = G.boss.hp;
        G.boss.vulnerable = false;
        boss_damage(1, G.boss.x, G.boss.y);
        CHECK(G.boss.hp == hp - 1, "boss %d takes damage", bt);
        while (G.boss.hp * 2 > G.boss.max_hp) boss_damage(1, G.boss.x, G.boss.y);
        CHECK(G.boss.phase == 2, "boss %d enters phase 2 at half health", bt);
        /* let it fight a while: no NaNs, stays in the arena */
        for (int f = 0; f < 900; f++) {
            ticks(1);
            if (G.dead) { G.dead = false; G.hearts = 3; G.hurt_timer = 0; }
            G.hearts = 3;
        }
        CHECK(isfinite(G.boss.x) && G.boss.x > 0 && G.boss.x + G.boss.w < G.level.w * TILE,
              "boss %d stays in its arena (x %.0f)", bt, G.boss.x);
        while (G.boss.hp > 0) boss_damage(1, G.boss.x, G.boss.y);
        ticks(240);
        CHECK(G.boss.defeated && G.exit_open, "boss %d: defeat opens the gate", bt);
    }
}

/* The planner-driven bot must finish an opening stage and win a guardian
 * fight on Normal: a regression net for the AI and for stage flow. */
static void bot_tests(void)
{
    static const struct { int level, limit; const char *what; } runs[] = {
        {0, 60 * 60, "the bot clears 1-1 within a minute"},
        {3, 60 * 60, "the bot defeats the Crusher Crane within a minute"},
        {10, 60 * 90, "the bot clears 3-1 (water and fans) within 90 seconds"},
        {6, 60 * 90, "the bot clears 2-2 (springs up a shaft) within 90 seconds"},
        {9, 60 * 90, "the bot clears the 2-S spring vault within 90 seconds"},
        {13, 60 * 60, "the bot defeats Thornback within a minute"},
    };
    for (size_t r = 0; r < sizeof runs / sizeof runs[0]; r++) {
        fresh(77);
        G.scripted = false;
        G.demo = true;
        G.lives = 9;
        bot_reset();
        game_start_level(runs[r].level);
        int t = 0;
        while (t < runs[r].limit && G.state != GS_RESULTS && G.state != GS_GAMEOVER) {
            game_tick();
            t++;
        }
        CHECK(G.state == GS_RESULTS, "%s (state %d after %d ticks)", runs[r].what, G.state, t);
    }
    /* the bot never fires at nothing: no shots without a target in line */
    fresh(78);
    blank_level(60, 30);
    G.demo = true;
    G.scripted = false;
    bot_reset();
    Input in;
    memset(&in, 0, sizeof in);
    bot_think(&in);
    CHECK(!in.shoot, "the bot holds fire with no enemy in sight");
}

static void progress_tests(void)
{
    fresh(3);
    CHECK(level_campaign_next(3) == 5, "boss 1 leads to world 2 (%d)", level_campaign_next(3));
    CHECK(level_campaign_next(4) == -1, "secret vaults are not on the campaign path");
    CHECK(level_campaign_next(18) == -1, "the last guardian ends the campaign");
    CHECK(game_level_unlocked(0) && !game_level_unlocked(1), "only 1-1 is open at first");
    CHECK(!game_level_unlocked(4), "secret vault 1 starts locked");
    for (int k = 0; k < 3; k++) G.profile.level[k].relics = 7;
    CHECK(game_level_unlocked(4), "nine relics open the secret vault");

    /* profile round trip and rejection */
    Settings s; Profile p;
    profile_defaults(&s, &p);
    s.volume = 3; s.difficulty = DIFF_HARD; s.music = false;
    p.high_score = 123456; p.unlocked = 7;
    p.level[2].cleared = true; p.level[2].relics = 5; p.level[2].best_time_ms = 65432;
    char buf[8192];
    size_t n = profile_encode(&s, &p, buf, sizeof buf);
    Settings s2; Profile p2;
    CHECK(n > 0 && profile_decode(buf, n, &s2, &p2), "profile encodes and decodes");
    CHECK(s2.volume == 3 && s2.difficulty == DIFF_HARD && !s2.music && p2.high_score == 123456 &&
          p2.unlocked == 7 && p2.level[2].relics == 5 && p2.level[2].best_time_ms == 65432,
          "profile round trip keeps every field");
    CHECK(!profile_decode("garbage\n", 8, &s2, &p2), "foreign data is rejected");
    const char *hostile = "kilix-jpak-profile 2\nvolume 99\nunlocked 500\nlevel 900 1 7 0 0 0\nlevel 1 1 255 3 -5 7\n";
    CHECK(profile_decode(hostile, strlen(hostile), &s2, &p2) && s2.volume == 10 &&
          p2.unlocked < LEVEL_COUNT && p2.level[1].relics <= 7 && p2.level[1].best_time_ms == 0,
          "out-of-range values are clamped");

    /* finishing a stage */
    fresh(4);
    start(0);
    G.level_time = 12.0f;
    game_force_clear();
    CHECK(G.state == GS_RESULTS && G.score >= 1000, "clearing a stage scores and shows results");
    G.state_timer = 1.0f;
    game_handle_key(KEY_ENTER);
    CHECK(G.state == GS_INTRO && G.level_index == 1, "results lead to the next stage (%d)", G.level_index);
}

static void level_tests(void)
{
    char err[160];
    static Level L;
    for (int i = 0; i < LEVEL_COUNT; i++) {
        bool ok = level_parse(i, &L, err, sizeof err);
        CHECK(ok, "level %d parses: %s", i + 1, ok ? "" : err);
        if (!ok) continue;
        for (int h = 0; h < L.hint_count; h++)
            CHECK(text_width(L.hints[h]) + 20 <= 300,
                  "level %d hint must fit the narrowest view: %s", i + 1, L.hints[h]);
        CHECK(L.w * TILE >= 640 || L.kind != LK_STAGE, "stage %d is wider than a screen", i + 1);
        if (L.kind == LK_STAGE) {
            CHECK(L.bolt_total >= 20, "stage %d has bolts (%d)", i + 1, L.bolt_total);
            CHECK(L.secret_total >= 1, "stage %d hides a secret area", i + 1);
            CHECK(L.enemy_total >= 4, "stage %d has enemies (%d)", i + 1, L.enemy_total);
            int cps = 0;
            for (int e = 0; e < L.ent_count; e++) if (L.ents[e].kind == E_CHECKPOINT) cps++;
            CHECK(cps >= 1, "stage %d has a checkpoint", i + 1);
        }
        Reach r;
        validate_reach(&L, &r);
        CHECK(r.exit_reachable, "level %d (%s): exit reachable (%d states)", i + 1, L.name, r.states);
        CHECK(r.relics_reachable == r.relics_total, "level %d (%s): relics reachable %d/%d",
              i + 1, L.name, r.relics_reachable, r.relics_total);
        CHECK(r.checkpoints_reachable == r.checkpoints_total, "level %d (%s): beacons reachable %d/%d",
              i + 1, L.name, r.checkpoints_reachable, r.checkpoints_total);
        CHECK(r.bolts_reachable * 10 >= r.bolts_total * 9, "level %d (%s): bolts reachable %d/%d",
              i + 1, L.name, r.bolts_reachable, r.bolts_total);
    }
}

int tests_rules(void)
{
    failures = checks = 0;
    level_tests();
    physics_tests();
    entity_tests();
    boss_tests();
    bot_tests();
    timing_tests();
    progress_tests();
    if (failures) { fprintf(stderr, "FAIL rules-test %d/%d checks failed\n", failures, checks); return 1; }
    printf("PASS rules-test checks=%d\n", checks);
    return 0;
}

/* ------------------------------------------------------------ input */

int tests_input(void)
{
    failures = checks = 0;
    fresh(21);
    G.scripted = false;
    CHECK(G.state == GS_TITLE, "starts on the title");
    game_handle_key(KEY_DOWN);
    CHECK(G.menu == 1, "down moves the menu");
    game_handle_key(KEY_UP); game_handle_key(KEY_UP);
    CHECK(G.menu == 5, "menu wraps (%d)", G.menu);
    G.menu = 2; game_handle_key(KEY_ENTER);
    CHECK(G.state == GS_SETTINGS, "settings open");
    int v = G.settings.volume;
    game_handle_key(KEY_LEFT);
    CHECK(G.settings.volume == v - 1, "left lowers the volume");
    for (int i = 0; i < 20; i++) game_handle_key(KEY_LEFT);
    CHECK(G.settings.volume == 0, "volume clamps at zero");
    game_handle_key(KEY_ESC);
    CHECK(G.state == GS_TITLE, "esc returns to the title");
    G.menu = 1; game_handle_key(KEY_ENTER);
    CHECK(G.state == GS_MAP, "world map opens");
    game_handle_key(KEY_RIGHT);
    game_handle_key(KEY_ENTER);
    CHECK(G.state == GS_MAP, "a locked stage cannot be entered");
    game_handle_key(KEY_LEFT);
    game_handle_key(KEY_ENTER);
    CHECK(G.state == GS_INTRO && G.level_index == 0, "1-1 starts from the map");
    game_handle_key(KEY_ENTER);
    CHECK(G.state == GS_PLAY, "enter skips the title card");
    /* latch fallback without release events */
    game_set_held(false, false, false, false, false, false, false);
    game_handle_key('d');
    float x0 = G.player.x;
    ticks(10);
    CHECK(G.player.x > x0 + 5, "a press-only key moves for the latch window");
    ticks(40);
    float x1 = G.player.x;
    ticks(20);
    CHECK(fabsf(G.player.x - x1) < 2, "the latch expires");
    /* held controls */
    game_set_held(true, true, false, false, false, false, false);
    x0 = G.player.x; ticks(20);
    CHECK(G.player.x < x0 - 10, "held left runs left");
    game_set_held(true, false, false, false, false, false, false);
    game_handle_key('p');
    CHECK(G.state == GS_PAUSE, "p pauses");
    int t = (int)G.ticks;
    float px = G.player.x;
    ticks(30);
    CHECK(G.player.x == px && (int)G.ticks == t + 30, "pause freezes play");
    game_handle_key(KEY_DOWN); game_handle_key(KEY_DOWN); game_handle_key(KEY_DOWN); game_handle_key(KEY_DOWN);
    game_handle_key(KEY_ENTER);
    CHECK(G.state == GS_MAP, "quit to map from pause");
    /* gamepad: jump is held through game_set_pad */
    game_handle_key(KEY_ENTER); game_handle_key(KEY_ENTER);
    CHECK(G.state == GS_PLAY, "back in play");
    ticks(30);
    game_set_pad(false, false, false, false, true, false);
    ticks(8);
    CHECK(G.player.vy < 0, "pad A jumps (vy %.0f)", G.player.vy);
    game_set_pad(false, false, false, false, false, false);
    /* A 640x400 window generally leaves fewer usable pixels after
     * measuring the terminal grid. Include the integer zoom threshold. */
    static const int cells[][2] = {{600, 375}, {630, 378}, {640, 400}, {960, 600}};
    for (size_t i = 0; i < sizeof cells / sizeof cells[0]; i++) {
        fresh(22);
        bool ready = render_init(cells[i][0], cells[i][1]);
        CHECK(ready, "menu render init");
        if (!ready) continue;
        for (int settings = 0; settings < 2; settings++) {
            G.state = settings ? GS_SETTINGS : GS_TITLE;
            G.state_timer = 2;
            render_frame();
            float bottom = 0;
            int rows = 0;
            for (int k = 0; k < G.hotspot_count; k++) {
                const Hotspot *h = &G.hotspots[k];
                if (h->id >= 100) continue; /* separate left and right buttons */
                CHECK(h->y >= bottom, "menu rows overlap at %dx%d",
                      G.view_w, G.view_h);
                bottom = h->y + h->h;
                rows++;
            }
            CHECK(rows == (settings ? 8 : 6) && bottom <= G.view_h - 18,
                  "menu runs into footer at %dx%d", G.view_w, G.view_h);
        }
        render_shutdown();
    }
    /* mouse on the title menu */
    fresh(22);
    G.scripted = false;
    if (render_init(640, 400)) {
        render_frame();
        int hit = -1;
        for (int i = 0; i < G.hotspot_count; i++) if (G.hotspots[i].id == 2) hit = i;
        CHECK(hit >= 0, "title publishes menu hotspots");
        if (hit >= 0) {
            const Hotspot *h = &G.hotspots[hit];
            game_handle_mouse(h->x + 4, h->y + 4, 0, 3, 0);
            CHECK(G.menu == 2, "hover selects");
            game_handle_mouse(h->x + 4, h->y + 4, 1, 1, 0);
            CHECK(G.state == GS_SETTINGS, "click activates");
        }
        render_shutdown();
    }
    if (failures) { fprintf(stderr, "FAIL input-test %d/%d\n", failures, checks); return 1; }
    printf("PASS input-test checks=%d\n", checks);
    return 0;
}

/* ------------------------------------------------------------ selftest */

static uint64_t state_hash(void)
{
    uint64_t h = 1469598103934665603ull;
#define MIX(v) do { uint32_t _v; float _f = (float)(v); memcpy(&_v, &_f, 4); h = (h ^ _v) * 1099511628211ull; } while (0)
    MIX(G.player.x); MIX(G.player.y); MIX(G.player.vx); MIX(G.player.vy);
    MIX(G.score); MIX(G.level_index); MIX(G.hearts); MIX(G.lives);
    for (int i = 0; i < G.ent_count; i++) { MIX(G.ents[i].x); MIX(G.ents[i].y); MIX(G.ents[i].active); }
#undef MIX
    return h;
}

static int run_bot(uint32_t seed, int total, int *cleared, int *deaths, uint64_t *hash)
{
    fresh(seed);
    G.scripted = false;
    G.demo = true;         /* the bot drives input */
    G.settings.difficulty = DIFF_EASY;
    G.lives = 99;
    int order[LEVEL_COUNT], n = 0;
    for (int i = 0; i < LEVEL_COUNT; i++) order[n++] = i;
    int at = (int)(seed % (uint32_t)n);
    bot_reset();
    game_start_level(order[at]);
    *cleared = 0; *deaths = 0;
    int level_ticks = 0;
    int bad = 0;
    bool dbg = getenv("KILIX_JPAK_BOT_TRACE") != NULL;
    for (int t = 0; t < total; t++) {
        game_tick();
        level_ticks++;
        if (dbg && t % 15 == 0)
            fprintf(stderr, "t=%d st=%d lv=%d x=%.1f y=%.1f vx=%.0f vy=%.0f g=%d w=%d jet=%d fuel=%.2f in=%d%d%d\n",
                    t, G.state, G.level_index, G.player.x, G.player.y, G.player.vx, G.player.vy,
                    G.player.grounded, G.player.in_water, G.player.jetting, G.player.fuel,
                    G.in.left, G.in.right, G.in.jump);
        const Player *p = &G.player;
        if (!isfinite(p->x) || !isfinite(p->y) || !isfinite(p->vx) || !isfinite(p->vy)) {
            fprintf(stderr, "FAIL selftest: non-finite player at tick %d\n", t);
            bad++; break;
        }
        if (G.state == GS_PLAY && !G.dead &&
            (p->x < -1 || p->x + PW > G.level.w * TILE + 1)) {
            fprintf(stderr, "FAIL selftest: player left the level sideways (%.1f) at tick %d\n", p->x, t);
            bad++; break;
        }
        if (G.hearts < 0 || G.hearts > G.max_hearts) {
            fprintf(stderr, "FAIL selftest: hearts %d out of range\n", G.hearts);
            bad++; break;
        }
        if (G.state == GS_PLAY && G.dead && G.dead_timer > 1.49f) (*deaths)++;
        bool next = false;
        if (G.state == GS_RESULTS) { (*cleared)++; next = true; }
        if (G.state == GS_GAMEOVER || G.state == GS_TITLE || level_ticks > 60 * 150) next = true;
        if (next) {
            at = (at + 1) % n;
            G.demo = true;
            G.lives = 99;
            bot_reset();
            game_start_level(order[at]);
            level_ticks = 0;
        }
    }
    *hash = state_hash();
    return bad;
}

int tests_selftest(uint32_t seed, int total)
{
    headless();
    char err[160];
    static Level L;
    for (int i = 0; i < LEVEL_COUNT; i++)
        if (!level_parse(i, &L, err, sizeof err)) { fprintf(stderr, "FAIL campaign: %s\n", err); return 1; }
    int cleared, deaths, cleared2, deaths2;
    uint64_t h1, h2;
    if (run_bot(seed, total, &cleared, &deaths, &h1)) return 1;
    if (run_bot(seed, total, &cleared2, &deaths2, &h2)) return 1;
    if (h1 != h2 || cleared != cleared2) {
        fprintf(stderr, "FAIL selftest: two runs with seed %u differ\n", seed);
        return 1;
    }
    printf("PASS selftest seed=%u ticks=%d cleared=%d tumbles=%d hash=%016llx\n",
           seed, total, cleared, deaths, (unsigned long long)h1);
    return 0;
}

/* One stage, bot alone, real lifts, lasers and enemies.  Returns true if
 * it reached the exit within `limit` ticks; reports time and mishaps. */
typedef struct { bool cleared; int ticks, tumbles, laser_hits, hurts, window; float wx, wy; double max_ms, total_ms; } BotRun;

/* Lifts or laser gates: something on the stage runs on a timer. */
static bool stage_has_timing(const Level *L)
{
    for (int i = 0; i < L->ent_count; i++)
        if (L->ents[i].kind == E_PLAT_H || L->ents[i].kind == E_PLAT_V) return true;
    for (int y = 0; y < L->h; y++)
        for (int x = 0; x < L->w; x++)
            if (L->t[y][x] == T_LASER) return true;
    return false;
}

static BotRun bot_stage_run(int index, uint32_t seed, int limit, bool enemies)
{
    BotRun r = {0};
    fresh(seed);
    G.scripted = false;
    G.demo = true;
    G.settings.difficulty = DIFF_EASY;
    G.lives = 99;
    bot_reset();
    bot_measure(true);
    game_start_level(index);
    if (!enemies)
        for (int i = 0; i < G.ent_count; i++)
            if (G.ents[i].kind >= E_CRAWLER && G.ents[i].kind <= E_DRIPPER) G.ents[i].active = false;
    int hearts = G.hearts;
    bool was_dead = false;
    for (int t = 0; t < limit; t++) {
        struct timespec c0, c1;
        bool ready = bot_ready();      /* planning is not decision time */
        clock_gettime(CLOCK_THREAD_CPUTIME_ID, &c0);
        game_tick();
        clock_gettime(CLOCK_THREAD_CPUTIME_ID, &c1);
        double ms = (double)(c1.tv_sec - c0.tv_sec) * 1e3 + (double)(c1.tv_nsec - c0.tv_nsec) / 1e6;
        if (ms > r.max_ms && ready) r.max_ms = ms;
        r.total_ms += ms;
        r.ticks = t + 1;
        if (getenv("KILIX_JPAK_BOT_TRACE"))
            fprintf(stderr, "t=%d st=%d x=%.1f y=%.1f vx=%.0f vy=%.0f g=%d in=%d%d%d ride=%d boss=%.0f/%d/hp%d fuel=%.2f\n", t, G.state,
                    G.player.x, G.player.y, G.player.vx, G.player.vy, G.player.grounded,
                    G.in.left, G.in.right, G.in.jump, G.player.riding, G.boss.x, G.boss.state, G.boss.hp, G.player.fuel);
        if (G.state == GS_RESULTS) { r.cleared = true; break; }
        if (G.state == GS_GAMEOVER || G.state == GS_TITLE || G.state == GS_VICTORY) break;
        const Player *p = &G.player;
        bool hurt_now = G.hearts < hearts || (G.dead && !was_dead);
        if (hurt_now) {
            r.hurts++;
            if (getenv("KILIX_JPAK_BOT_TRACE"))
                fprintf(stderr, "hurt t=%d at (%.0f,%.0f) vy=%.0f boss=(%.0f,%.0f) state=%d dir=%d\n", t, p->x, p->y,
                        p->vy, G.boss.x, G.boss.y, G.boss.state, G.boss.dir);
            if (phys_hazard(&G.level, &G.ts, p->x + 1, p->y + 1, PW - 2, PH - 2) &&
                !phys_hazard(&G.level, NULL, p->x + 1, p->y + 1, PW - 2, PH - 2))
                r.laser_hits++;
        }
        if (G.dead && !was_dead) r.tumbles++;
        hearts = G.hearts;
        was_dead = G.dead;
    }
    r.window = bot_min_window(&r.wx, &r.wy);
    bot_measure(false);
    return r;
}

/* Stages with lifts or laser gates: the planner assumes lifts wait and
 * gates are off, so play each with real timing (no enemies, to isolate
 * it).  The timing-aware bot must clear it without a laser burn or a fall,
 * and no move on its route may need a start window under 0.1 s. */
#define MIN_WINDOW_TICKS 6
static void timing_tests(void)
{
    static Level L;
    char err[160], code[8];
    int stages = 0;
    for (int i = 0; i < LEVEL_COUNT; i++) {
        if (!level_parse(i, &L, err, sizeof err) || !stage_has_timing(&L)) continue;
        stages++;
        BotRun r = bot_stage_run(i, 7u + (uint32_t)i, 60 * 150, false);
        level_code(i, code, sizeof code);
        CHECK(r.cleared, "timing: %s cleared with real lifts and gates (%.1f s)", code, r.ticks / 60.0);
        CHECK(r.laser_hits == 0 && r.tumbles == 0, "timing: %s laser burns %d, falls %d", code,
              r.laser_hits, r.tumbles);
        CHECK(r.window >= MIN_WINDOW_TICKS, "timing: %s tightest move has a %d-tick window at (%.0f,%.0f)",
              code, r.window, r.wx, r.wy);
    }
    CHECK(stages >= 5, "timing: %d stages with lifts or lasers", stages);
}

/* --bot-report: how the demo bot fares on every stage on its own. */
int tests_bot_report(uint32_t seed)
{
    headless();
    setvbuf(stdout, NULL, _IOLBF, 0);
    int cleared = 0;
    printf("%-4s %-18s %-7s %7s %7s %6s %6s %6s\n", "CODE", "NAME", "RESULT", "SECONDS",
           "TUMBLES", "HURTS", "LASER", "WINDOW");
    static Level L;
    char err[160];
    const char *only = getenv("KILIX_JPAK_BOT_STAGE");   /* 1-based, optional */
    for (int i = 0; i < LEVEL_COUNT; i++) {
        if (only && atoi(only) != i + 1) continue;
        BotRun r = bot_stage_run(i, seed + (uint32_t)i, 60 * 150, !getenv("KILIX_JPAK_BOT_NO_ENEMIES"));
        char code[8], window[16] = "-";
        const LevelDef *d = level_def(i);
        if (level_parse(i, &L, err, sizeof err) && stage_has_timing(&L))
            snprintf(window, sizeof window, "%d", r.window);
        printf("%-4s %-18s %-7s %7.1f %7d %6d %6d %6s\n", level_code(i, code, sizeof code),
               d ? d->name : "?", r.cleared ? "clear" : "stuck", r.ticks / 60.0, r.tumbles,
               r.hurts, r.laser_hits, window);
        if (getenv("KILIX_JPAK_BOT_CPU"))
            fprintf(stderr, "%s cpu: worst tick %.1f ms, mean %.3f ms\n", code, r.max_ms, r.total_ms / r.ticks);
        if (getenv("KILIX_JPAK_BOT_TRACE") && strcmp(window, "-"))
            fprintf(stderr, "%s tightest window %d ticks at (%.0f,%.0f)\n", code, r.window, r.wx, r.wy);
        if (r.cleared) cleared++;
    }
    printf("cleared %d/%d\n", cleared, LEVEL_COUNT);
    return 0;
}

/* ------------------------------------------------------------ render corpus */

static const char *render_dir;
static int render_count;

static uint64_t sim_hash(void)
{
    uint64_t h = state_hash();
    h ^= (uint64_t)G.state * 31u + (uint64_t)G.ticks;
    return h;
}

static bool scene(const char *name)
{
    uint64_t before = sim_hash();
    render_frame();
    if (sim_hash() != before) {
        fprintf(stderr, "FAIL render-test: drawing %s changed the simulation\n", name);
        return false;
    }
    char path[1024];
    snprintf(path, sizeof path, "%s/render_%s.ppm", render_dir, name);
    if (!render_dump_ppm(path)) {
        fprintf(stderr, "FAIL render-test: cannot write %s: %s\n", path, strerror(errno));
        return false;
    }
    printf("wrote %s\n", path);
    render_count++;
    return true;
}

static void play_to(int index, int frames, bool right)
{
    start(index);
    G.demo = true;
    G.scripted = false;
    bot_reset();
    G.hearts = G.max_hearts;
    for (int i = 0; i < frames; i++) {
        game_tick();
        if (G.state != GS_PLAY) { G.state = GS_PLAY; }
        if (G.dead) { G.dead = false; G.hearts = G.max_hearts; }
    }
    (void)right;
    G.demo = false;
    G.scripted = true;
    G.transition = 0;
    G.banner_timer = 0;
}

/* A missing image can otherwise pass the screenshot suite via the
 * procedural fallback. Check the decoded cache-sized art itself. */
static bool enemy_strip_valid(void)
{
    int w, h;
    const uint8_t *pixels = art_pixels(ART_ENEMIES, &w, &h);
    if (!pixels || w != 8 * 24 || h != 24) return false;
    for (int cell = 0; cell < 8; cell++) {
        int ink = 0, top = 24, bottom = 0;
        for (int y = 0; y < 24; y++) for (int x = 0; x < 24; x++) {
            uint8_t alpha = pixels[4 * (y * w + cell * 24 + x) + 3];
            if (!alpha) continue;
            if (alpha != 255 || !x || !y || x == 23 || y == 23) return false;
            if (y < top) top = y;
            bottom = y;
            ink++;
        }
        if (ink < 120 || ink > 400) return false;
        if ((cell < 3 || cell == 5) && bottom != 22) return false;
        if (cell == 7 && top != 1) return false;
    }
    return true;
}

int tests_render(uint32_t seed)
{
    headless();
    render_dir = getenv("KILIX_JPAK_RENDER_DIR");
    if (!render_dir || !*render_dir) render_dir = ".";
    mkdir(render_dir, 0700);
    render_count = 0;
    bool ok = true;
    int sizes[3][2] = {{960, 600}, {640, 400}, {1600, 1000}};
    fresh(seed);
    if (!render_init(sizes[0][0], sizes[0][1])) { fprintf(stderr, "FAIL render init\n"); return 1; }
    if (!enemy_strip_valid()) {
        fprintf(stderr, "FAIL enemy sprites must have eight anchored 24 px cells\n");
        render_shutdown();
        return 1;
    }
    G.profile.unlocked = 8;
    G.profile.level[0].cleared = G.profile.level[1].cleared = true;
    G.profile.level[0].relics = 7; G.profile.level[1].relics = 3;
    G.profile.high_score = 48210;
    G.state_timer = 2;
    G.scene_time = 3.2f;
    ok &= scene("title");
    game_goto(GS_MAP); G.map_world = 0; G.map_sel = 1; G.transition = 0; G.state_timer = 2;
    ok &= scene("map");
    G.state = GS_SETTINGS; G.prev_state = GS_TITLE; G.settings_sel = 3; G.state_timer = 2;
    ok &= scene("settings");
    G.state = GS_HELP; for (int p = 0; p < 3; p++) {
        G.help_page = p;
        char name[32]; snprintf(name, sizeof name, "help_%d", p + 1);
        ok &= scene(name);
    }
    G.state = GS_RECORDS; ok &= scene("records");

    /* worlds in play */
    static const struct { int level, frames; const char *name; } plays[] = {
        {0, 200, "play_w1"}, {1, 600, "play_w1b"}, {5, 400, "play_w2"}, {6, 500, "play_w2_shaft"},
        {10, 300, "play_w3"}, {11, 700, "play_w3b"}, {15, 300, "play_w4"}, {16, 600, "play_w4_climb"},
        {4, 300, "vault_w1"},
    };
    for (size_t i = 0; i < sizeof plays / sizeof plays[0]; i++) {
        play_to(plays[i].level, plays[i].frames, true);
        ok &= scene(plays[i].name);
    }
    /* bosses mid-fight */
    for (int b = 0; b < BOSS_COUNT; b++) {
        play_to(b * LEVELS_PER_WORLD + 3, 420 + b * 37, true);
        char name[32]; snprintf(name, sizeof name, "boss_%d", b + 1);
        ok &= scene(name);
    }
    /* cards and overlays */
    start(5); G.state = GS_INTRO; G.state_timer = .8f;
    ok &= scene("intro");
    start(13); G.state = GS_INTRO; G.state_timer = .8f;
    ok &= scene("intro_boss");
    play_to(0, 120, true);
    G.state = GS_PAUSE; G.pause_sel = 1; G.state_timer = 1;
    ok &= scene("paused");
    play_to(2, 200, true);
    G.bolts_level = 41; G.relic_mask = 5; G.relics_level = 2; G.secrets_level = 1;
    G.level_time = 83.4f; G.new_record = true;
    game_force_clear(); G.state_timer = 3; G.transition = 0;
    ok &= scene("results");
    play_to(7, 100, true);
    G.state = GS_GAMEOVER; G.state_timer = 2;
    ok &= scene("gameover");
    G.state = GS_VICTORY; G.state_timer = 4.5f;
    ok &= scene("victory");
    /* two strides of the run cycle must differ */
    blank_level(40, 30);
    G.player.grounded = true; G.player.vx = 120; G.player.anim = 0.2f;
    ok &= scene("walk_stride_a");
    G.player.anim = 2.4f;
    ok &= scene("walk_stride_b");
    /* other terminal sizes */
    for (int s = 1; s < 3; s++) {
        if (!render_resize(sizes[s][0], sizes[s][1])) { ok = false; break; }
        play_to(10, 250, true);
        char name[48]; snprintf(name, sizeof name, "size_%dx%d", sizes[s][0], sizes[s][1]);
        ok &= scene(name);
        G.state = GS_TITLE; G.state_timer = 2;
        snprintf(name, sizeof name, "title_%dx%d", sizes[s][0], sizes[s][1]);
        ok &= scene(name);
    }
    render_shutdown();
    if (!ok) return 1;
    printf("PASS render-test seed=%u images=%d\n", seed, render_count);
    return 0;
}

int tests_sound(void)
{
    char err[128];
    if (!sound_selftest(err, sizeof err)) { fprintf(stderr, "FAIL sound-test: %s\n", err); return 1; }
    printf("PASS sound-test effects=%d tracks=7\n", SFX_COUNT);
    return 0;
}

/* ------------------------------------------------------------ dumps */

int tests_dump_campaign(void)
{
    static Level L;
    setvbuf(stdout, NULL, _IOLBF, 0);
    char err[160];
    printf("%-4s %-18s %-14s %8s %5s %6s %7s %7s %5s\n", "CODE", "NAME", "WORLD", "SIZE",
           "BOLTS", "RELICS", "SECRETS", "ENEMIES", "EXIT");
    for (int i = 0; i < LEVEL_COUNT; i++) {
        if (!level_parse(i, &L, err, sizeof err)) { fprintf(stderr, "%s\n", err); return 1; }
        Reach r;
        clock_t c0 = clock();
        validate_reach(&L, &r);
        double cpu = (double)(clock() - c0) / CLOCKS_PER_SEC;
        char code[8], size[16];
        snprintf(size, sizeof size, "%dx%d", L.w, L.h);
        printf("%-4s %-18s %-14s %8s %5d %3d/%-2d %7d %7d %5s\n", level_code(i, code, sizeof code),
               L.name, world_name(L.world), size, L.bolt_total, r.relics_reachable, L.relic_total,
               L.secret_total, L.enemy_total, r.exit_reachable ? "yes" : "NO");
        if (getenv("KILIX_JPAK_PLAN_STATS")) {
            fprintf(stderr, "  states=%d cpu=%.2fs", r.states, cpu);
            for (int m = 0; m < r.missing_count; m++)
                fprintf(stderr, " miss(%d,%d)", r.missing_x[m], r.missing_y[m]);
            fputc('\n', stderr);
        }
    }
    return 0;
}

int tests_dump_level(int one_based)
{
    const LevelDef *d = level_def(one_based - 1);
    if (!d) return 2;
    char code[8];
    printf("%s %s - %s\n", level_code(one_based - 1, code, sizeof code), d->name, d->tagline);
    for (int y = 0; d->rows[y]; y++) puts(d->rows[y]);
    return 0;
}

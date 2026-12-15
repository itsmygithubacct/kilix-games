/* main.c - command line, the terminal host, and the headless test modes. */
#include "app.h"
#include "gfx.h"

#include "kilix_game_runtime.h"
#include "kitty_terminal_session.h"

#include <errno.h>
#include <limits.h>
#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>
#include <time.h>
#include <unistd.h>

#ifndef KILIX_SOLITAIRE_VERSION
#define KILIX_SOLITAIRE_VERSION "dev"
#endif

static App app;

/* ------------------------------------------------------------ helpers */

static bool parse_uint(const char *s, unsigned long max, unsigned long *out)
{
    char *end = NULL;
    if (!s || !*s || *s == '-') return false;
    errno = 0;
    unsigned long v = strtoul(s, &end, 10);
    if (errno || !end || *end || v > max) return false;
    *out = v;
    return true;
}

static bool load_common(char *err, size_t n)
{
    asset_root_init();
    if (!font_init(err, n)) return false;
    cards_load_art();
    return true;
}

static int fail_count;
#define CHECK(cond, ...) do { if (!(cond)) { fail_count++; fprintf(stderr, "FAIL %s:%d: ", __FILE__, __LINE__); \
    fprintf(stderr, __VA_ARGS__); fputc('\n', stderr); } } while (0)

/* ------------------------------------------------------------ rules test */

static int find_card(const Game *g, int face, int *pile, int *idx)
{
    for (int p = 0; p < g->npiles; p++)
        for (int i = 0; i < g->p[p].n; i++)
            if (g->face[g->p[p].c[i]] == face) { *pile = p; *idx = i; return g->p[p].c[i]; }
    return -1;
}

static void clear_piles(Game *g)
{
    for (int p = 0; p < g->npiles; p++) { g->p[p].n = 0; g->p[p].down = 0; }
}

static void put(Game *g, int pile, int id, bool up)
{
    Pile *p = &g->p[pile];
    p->c[p->n++] = (uint8_t)id;
    if (!up) p->down = p->n;
}

static bool same_move(Move a, Move b)
{
    return a.kind == b.kind && a.src == b.src && a.idx == b.idx && a.dst == b.dst;
}

static void freecell_tests(void)
{
    Game g;
    char why[128];
    Move hints[MAX_MOVES];
    FreeCellPlan plan = {0};
    const uint32_t seeds[] = {1337, 1356, 2024, 10034};
    for (size_t deal = 0; deal < sizeof seeds / sizeof seeds[0]; deal++) {
        game_deal(&g, V_FREECELL, seeds[deal]);
        Game before = g;
        CHECK(freecell_solve(&g, &plan), "FreeCell solve %u", g.seed);
        CHECK(!memcmp(&before, &g, sizeof g), "search leaves the game alone");
        CHECK(plan.count > 0 && plan.count <= FREECELL_PLAN_CAP, "plan length");
        for (int autoplay = 0; autoplay < 2; autoplay++) {
            g = before;
            for (int i = 0; i < plan.count; i++) {
                Move m;
                CHECK(!game_stuck(&g), "no false dead end at seed %u step %d", g.seed, i);
                CHECK(game_hints_with_plan(&g, hints, 1, NULL) == 1,
                      "fallback hint available at seed %u step %d", g.seed, i);
                CHECK(game_hash(&g) == plan.positions[i], "plan position %d", i);
                if (!game_next_auto(&g, autoplay, &m)) {
                    int n = game_hints_with_plan(&g, hints, i % 2 ? 1 : MAX_MOVES, &plan);
                    CHECK(n > 0 && n <= (i % 2 ? 1 : MAX_MOVES), "hint count %d", n);
                    if (!n) break;
                    m = hints[0];
                    for (int j = 1; j < n; j++)
                        CHECK(!same_move(m, hints[j]), "first hint repeated");
                }
                CHECK(same_move(m, plan.moves[i]), "plan step %d", i);
                CHECK(game_apply(&g, m), "legal FreeCell move %d", i);
                CHECK(game_check(&g, why, sizeof why), "FreeCell step %d: %s", i, why);
            }
            CHECK(game_won(&g), "FreeCell win %u, auto=%d", g.seed, autoplay);
        }
        CHECK(!freecell_solve(&g, &plan) && !plan.count, "won deal has no next move");
    }

    /* All cells full, no aces exposed and no two top ranks adjacent. */
    game_deal(&g, V_FREECELL, 42);
    clear_piles(&g);
    int buried = 0;
    for (int id = 0; id < 52; id++)
        if (face_rank(id) != 5 && face_rank(id) != 9 && face_rank(id) != 13)
            put(&g, g.tab0 + buried++ % 8, id, true);
    for (int suit = 0; suit < 4; suit++) {
        put(&g, g.tab0 + suit, suit * 13 + 4, true);
        put(&g, g.tab0 + suit + 4, suit * 13 + 8, true);
        put(&g, g.cell0 + suit, suit * 13 + 12, true);
    }
    CHECK(game_check(&g, why, sizeof why) && game_stuck(&g), "blocked FreeCell");
    CHECK(!freecell_solve(&g, &plan) && !plan.count, "blocked deal has no plan");
    CHECK(!game_hints_with_plan(&g, hints, MAX_MOVES, &plan) &&
          plan.missed == game_hash(&g), "remember a failed search on the same board");
    game_deal(&g, V_FREECELL, 1337);
    CHECK(!game_hints_with_plan(&g, hints, 0, &plan), "zero hint capacity");
    CHECK(game_hints_with_plan(&g, hints, 2, &plan) == 2 && plan.count &&
          !same_move(hints[0], hints[1]), "fresh deal after a failed search");
    g.p[g.tab0].c[0] = g.p[g.tab0].c[1];
    CHECK(!freecell_solve(&g, &plan) && !plan.count, "reject duplicate cards");
    game_deal(&g, V_SPIDER1, 42);
    CHECK(!freecell_solve(&g, &plan), "only search FreeCell");
}

static int rules_test(void)
{
    char why[128];
    /* every deal is a permutation, every variant */
    for (int v = 0; v < V_COUNT; v++)
        for (uint32_t s = 1; s <= 50; s++) {
            Game g;
            game_deal(&g, (Variant)v, s);
            CHECK(game_check(&g, why, sizeof why), "%s seed %u: %s", variant_key((Variant)v), s, why);
            Game h;
            game_deal(&h, (Variant)v, s);
            CHECK(memcmp(&g, &h, sizeof g) == 0, "deal not deterministic");
        }
    /* Klondike: shape of the deal */
    Game g;
    game_deal(&g, V_KLONDIKE1, 7);
    for (int i = 0; i < 7; i++) CHECK(g.p[g.tab0 + i].n == i + 1 && g.p[g.tab0 + i].down == i, "klondike column %d", i);
    CHECK(g.p[g.stock].n == 24, "klondike stock");
    /* Klondike: draw three turns three, recycle works */
    game_deal(&g, V_KLONDIKE3, 7);
    CHECK(game_apply(&g, (Move){MV_STOCK, 0, 0, 0}) && g.p[g.waste].n == 3 && g.fan == 3, "draw three");
    for (int i = 0; i < 7; i++) game_apply(&g, (Move){MV_STOCK, 0, 0, 0});
    CHECK(g.p[g.stock].n == 0 && g.p[g.waste].n == 24, "stock exhausted");
    CHECK(game_apply(&g, (Move){MV_STOCK, 0, 0, 0}) && g.p[g.stock].n == 24 && g.passes == 1, "recycle");
    /* Klondike legality: kings to empty columns, alternate colours, foundations */
    game_deal(&g, V_KLONDIKE1, 1);
    clear_piles(&g);
    put(&g, g.tab0, 12, true);           /* K spades */
    put(&g, g.tab0 + 1, 13 + 11, true);  /* Q hearts */
    put(&g, g.tab0 + 2, 11, true);       /* Q spades */
    put(&g, g.waste, 0, true);           /* A spades */
    CHECK(game_can_move(&g, g.tab0 + 1, 0, g.tab0), "red queen on black king");
    CHECK(!game_can_move(&g, g.tab0 + 2, 0, g.tab0), "black queen on black king refused");
    CHECK(!game_can_move(&g, g.tab0 + 2, 0, g.tab0 + 3), "only a king to an empty column");
    CHECK(game_can_move(&g, g.tab0, 0, g.tab0 + 3), "king to an empty column");
    CHECK(game_can_move(&g, g.waste, 0, g.found0 + 2), "ace to any empty foundation");
    /* Klondike: turning over the uncovered card scores */
    game_deal(&g, V_KLONDIKE1, 3);
    clear_piles(&g);
    put(&g, g.tab0, 5, false);
    put(&g, g.tab0, 0, true);            /* A spades over a face-down card */
    int before = g.score;
    CHECK(game_apply(&g, (Move){MV_MOVE, (uint8_t)g.tab0, 1, (uint8_t)g.found0}), "ace home");
    CHECK(g.p[g.tab0].down == 0 && g.score == before + 15, "flip and score (%d)", g.score);
    /* Klondike finish */
    game_deal(&g, V_KLONDIKE1, 3);
    clear_piles(&g);
    for (int s = 0; s < 4; s++) for (int r = 0; r < 13; r++) put(&g, g.tab0 + s, s * 13 + 12 - r, true);
    CHECK(game_can_finish(&g), "can finish");
    Move m;
    int guard = 0;
    while (game_next_auto(&g, false, &m) && guard++ < 100) game_apply(&g, m);
    CHECK(game_won(&g), "finish wins");
    /* Spider: suited run completes and goes home */
    game_deal(&g, V_SPIDER2, 5);
    clear_piles(&g);
    for (int r = 12; r >= 1; r--) put(&g, g.tab0, r, true);              /* K..2 spades (set 0) */
    put(&g, g.tab0 + 1, 0, true);                                       /* A spades */
    for (int i = 2; i < 10; i++) put(&g, g.tab0 + i, 26 + i, true);     /* filler */
    for (int id = 0; id < g.ncards; id++) {
        int p, ix;
        bool placed = false;
        for (p = 0; p < g.npiles && !placed; p++)
            for (ix = 0; ix < g.p[p].n; ix++) if (g.p[p].c[ix] == id) { placed = true; break; }
        if (!placed) put(&g, g.stock, id, false);
    }
    CHECK(game_check(&g, why, sizeof why), "spider setup: %s", why);
    CHECK(game_apply(&g, (Move){MV_MOVE, (uint8_t)(g.tab0 + 1), 0, (uint8_t)g.tab0}), "ace onto two");
    CHECK(game_next_auto(&g, false, &m) && m.dst == g.found0, "run completes");
    game_apply(&g, m);
    CHECK(g.p[g.found0].n == 13 && g.p[g.tab0].n == 0, "run home");
    CHECK(!game_can_stock(&g), "no deal with an empty column");
    /* Spider: mixed-suit runs do not lift */
    game_deal(&g, V_SPIDER2, 5);
    clear_piles(&g);
    put(&g, g.tab0, 4, true);            /* 5 spades */
    put(&g, g.tab0, 13 + 3, true);       /* 4 hearts */
    CHECK(!game_can_lift(&g, g.tab0, 0) && game_can_lift(&g, g.tab0, 1), "spider suited lift");
    /* FreeCell capacity */
    game_deal(&g, V_FREECELL, 9);
    CHECK(game_move_capacity(&g, -1) == 5, "4 cells -> 5 (%d)", game_move_capacity(&g, -1));
    clear_piles(&g);
    for (int i = 0; i < 52; i++) put(&g, g.tab0 + (i % 5), i, true);
    CHECK(game_move_capacity(&g, -1) == 40, "four cells and three empty columns");
    CHECK(game_move_capacity(&g, g.tab0 + 5) == 20, "destination cannot be a spare column");
    freecell_tests();
    game_deal(&g, V_FREECELL, 9);
    clear_piles(&g);
    put(&g, g.cell0, 0, true);
    put(&g, g.cell0 + 1, 1, true);
    put(&g, g.cell0 + 2, 2, true);
    for (int i = 3; i < 52; i++) put(&g, g.tab0 + (i % 7), i, true);    /* column 8 empty */
    CHECK(game_move_capacity(&g, -1) == 4, "1 cell + 1 empty column -> 4 (%d)", game_move_capacity(&g, -1));
    CHECK(game_move_capacity(&g, g.tab0 + 7) == 2, "into the empty column -> 2");
    /* Pyramid: pairs and kings */
    game_deal(&g, V_PYRAMID, 11);
    clear_piles(&g);
    put(&g, g.slot0 + 27, 4, true);      /* 5 spades, bottom row: free */
    put(&g, g.slot0 + 26, 13 + 7, true); /* 8 hearts, free */
    put(&g, g.slot0 + 25, 12, true);     /* K spades */
    put(&g, g.slot0 + 20, 26 + 2, true); /* row 5: covered by 26 and 27 */
    for (int id = 0; id < 52; id++) {
        int p, i;
        if (find_card(&g, g.face[id], &p, &i) < 0) put(&g, g.stock, id, false);
    }
    CHECK(game_check(&g, why, sizeof why), "pyramid setup %s", why);
    CHECK(!game_slot_free(&g, g.slot0 + 20), "covered");
    CHECK(game_can_move(&g, g.slot0 + 27, 0, g.slot0 + 26), "5 + 8 = 13");
    CHECK(game_can_move(&g, g.slot0 + 25, 0, g.found0), "king alone");
    CHECK(!game_can_move(&g, g.slot0 + 27, 0, g.slot0 + 25), "5 + K is not 13");
    game_apply(&g, (Move){MV_MOVE, (uint8_t)(g.slot0 + 27), 0, (uint8_t)(g.slot0 + 26)});
    CHECK(g.p[g.found0].n == 2 && game_slot_free(&g, g.slot0 + 20), "pair removed, card uncovered");
    /* TriPeaks: wrap-around and flips */
    game_deal(&g, V_TRIPEAKS, 13);
    CHECK(g.p[g.waste].n == 1 && g.p[g.stock].n == 23, "peaks deal");
    int free_up = 0;
    for (int i = 0; i < 28; i++) free_up += g.p[g.slot0 + i].down == 0;
    CHECK(free_up == 10, "ten cards face up (%d)", free_up);
    clear_piles(&g);
    put(&g, g.waste, 12, true);          /* K spades */
    put(&g, g.slot0 + 27, 13, true);     /* A hearts */
    CHECK(game_can_move(&g, g.slot0 + 27, 0, g.waste), "king to ace wraps");
    /* autoplayer + invariants across many deals */
    for (int v = 0; v < V_COUNT; v++) {
        Autoplayer *ap = calloc(1, sizeof *ap);
        for (uint32_t s = 100; s < 112; s++) {
            game_deal(&g, (Variant)v, s);
            autoplayer_reset(ap);
            for (int step = 0; step < 800 && !game_won(&g); step++) {
                while (game_next_auto(&g, true, &m)) game_apply(&g, m);
                if (!autoplayer_choose(ap, &g, &m)) break;
                CHECK(game_apply(&g, m), "autoplayer chose an illegal move");
                if (!game_check(&g, why, sizeof why)) {
                    CHECK(false, "%s seed %u step %d: %s", variant_key((Variant)v), s, step, why);
                    break;
                }
            }
        }
        free(ap);
    }
    if (fail_count) {
        fprintf(stderr, "rules-test: %d failure(s)\n", fail_count);
        return 1;
    }
    printf("PASS: rules for %d variants\n", V_COUNT);
    return 0;
}

/* ------------------------------------------------------------ selftest */

static int selftest(uint32_t seed, int games)
{
    uint64_t digest = 1469598103934665603ull;
    Autoplayer *ap = calloc(1, sizeof *ap);
    char why[128];
    printf("selftest seed %u, %d deals per variant\n", seed, games);
    for (int v = 0; v < V_COUNT; v++) {
        int wins = 0;
        long moves = 0;
        for (int i = 0; i < games; i++) {
            Game g;
            Move m;
            game_deal(&g, (Variant)v, seed + (uint32_t)i);
            autoplayer_reset(ap);
            int steps = 0;
            while (!game_won(&g) && steps < 1500) {
                while (game_next_auto(&g, true, &m)) game_apply(&g, m);
                if (game_won(&g) || !autoplayer_choose(ap, &g, &m)) break;
                if (!game_apply(&g, m) || !game_check(&g, why, sizeof why)) {
                    fprintf(stderr, "selftest: %s deal %u broke: %s\n", variant_key((Variant)v), seed + i, why);
                    free(ap);
                    return 1;
                }
                steps++;
            }
            wins += game_won(&g);
            moves += steps;
            digest = (digest ^ game_hash(&g)) * 1099511628211ull;
        }
        printf("  %-10s %-11s won %3d/%d  avg %ld moves\n", variant_name((Variant)v), variant_detail((Variant)v), wins,
               games, games ? moves / games : 0);
    }
    free(ap);
    printf("digest %016llx\n", (unsigned long long)digest);
    return 0;
}

/* ------------------------------------------------------------ ui test */

static void run_for(App *a, float seconds)
{
    for (float t = 0; t < seconds; t += 1 / 60.0f) app_update(a, 1 / 60.0f);
}

static bool first_move(const Game *g, Move *out)
{
    Move h[MAX_MOVES];
    int n = game_hints(g, h, MAX_MOVES);
    for (int i = 0; i < n; i++)
        if (h[i].kind == MV_MOVE && g->p[h[i].dst].kind != PK_FOUND) { *out = h[i]; return true; }
    return false;
}

/* Drawing a panel in adjacent damage regions must produce the same
 * pixels as repainting the whole panel, including the antialiased edge. */
static void round_rect_equivalence(void)
{
    sr_canvas a, b;
    sr_canvas_init(&a, 160, 120);
    sr_canvas_init(&b, 160, 120);
    uint64_t s = 99;
    for (int i = 0; i < 4000; i++) {
        uint32_t bg = (uint32_t)rng_next(&s) | 0xFF000000u;
        sr_clear(&a, bg);
        sr_clear(&b, bg);
        float x = (float)(rng_next(&s) % 2000) / 10.0f - 40, y = (float)(rng_next(&s) % 1600) / 10.0f - 40;
        float w = (float)(rng_next(&s) % 1800) / 10.0f + 0.3f, h = (float)(rng_next(&s) % 1400) / 10.0f + 0.3f;
        float r = (float)(rng_next(&s) % 400) / 10.0f, line = (float)(rng_next(&s) % 60) / 10.0f;
        float al = (float)(rng_next(&s) % 1000) / 999.0f;
        uint32_t rgb = (uint32_t)rng_next(&s) & 0xFFFFFF;
        if (i & 1)
            sr_stroke_round_rect(&a, x, y, w, h, r, line, rgb, al);
        else
            sr_fill_round_rect(&a, x, y, w, h, r, rgb, al);
        int split = 1 + i % (b.w - 1);
        for (int side = 0; side < 2; ++side) {
            sr_canvas_set_clip(&b, side ? split : 0, 0, side ? b.w - split : split, b.h);
            if (i & 1)
                sr_stroke_round_rect(&b, x, y, w, h, r, line, rgb, al);
            else
                sr_fill_round_rect(&b, x, y, w, h, r, rgb, al);
        }
        sr_canvas_reset_clip(&b);
        if (memcmp(a.px, b.px, (size_t)a.w * a.h * 4) != 0) {
            CHECK(false, "round rect %d differs (%.1f %.1f %.1f %.1f r%.1f l%.1f)", i, x, y, w, h, r, line);
            break;
        }
    }
    /* A pair of atlas regions must reassemble the full sprite. */
    sr_canvas spr;
    sr_canvas_init(&spr, 70, 50);
    for (int i = 0; i < 300; i++) {
        for (int k = 0; k < spr.w * spr.h; k++) {
            uint32_t v = (uint32_t)rng_next(&s);
            uint32_t al = (v >> 24) % 5 == 0 ? 0 : (v >> 24) % 5 == 1 ? 255 : v >> 24;
            uint32_t r = ((v >> 16) & 255) * al / 255, g = ((v >> 8) & 255) * al / 255, bl = (v & 255) * al / 255;
            spr.px[k] = al << 24 | r << 16 | g << 8 | bl;
        }
        uint32_t bg = (uint32_t)rng_next(&s);
        for (int k = 0; k < a.w * a.h; k++) a.px[k] = b.px[k] = bg ^ (uint32_t)(k * 2654435761u);
        int x = (int)(rng_next(&s) % 220) - 60, y = (int)(rng_next(&s) % 180) - 60;
        float al = (float)(rng_next(&s) % 1100) / 1000.0f;
        sr_blit_alpha(&a, &spr, x, y, al);
        int middle = 1 + i % (spr.w - 1);
        sr_blit_alpha_region(&b, &spr, x, y, 0, 0, middle, spr.h, al);
        sr_blit_alpha_region(&b, &spr, x + middle, y, middle, 0, spr.w - middle, spr.h, al);
        if (memcmp(a.px, b.px, (size_t)a.w * a.h * 4) != 0) {
            CHECK(false, "blit %d differs", i);
            break;
        }
    }
    sr_canvas_free(&spr);
    sr_canvas_free(&a);
    sr_canvas_free(&b);
}

/* settings, statistics and the game in progress survive a restart, and a
 * damaged save file is ignored rather than trusted */
static void play_some(App *a, int moves);

static void save_round_trip(void)
{
    char dir[] = "/tmp/kilix-solitaire-test-XXXXXX";
    if (!mkdtemp(dir)) { CHECK(false, "mkdtemp"); return; }
    setenv("KILIX_SOLITAIRE_DATA", dir, 1);
    App *a = &app;
    app_init(a, true);
    CHECK(!a->has_saved_game, "fresh start has no game");
    app_new_game(a, V_FREECELL, 4321);
    play_some(a, 5);
    a->set.back = 3;
    a->set.table = 2;
    a->stats[V_PYRAMID].played = 9;
    Game before = a->g;
    app_shutdown(a);
    app_init(a, true);
    CHECK(a->has_saved_game && memcmp(&a->g, &before, sizeof before) == 0, "game restored");
    CHECK(a->set.back == 3 && a->set.table == 2 && a->stats[V_PYRAMID].played == 9, "settings and stats restored");
    app_shutdown(a);
    char path[128];
    snprintf(path, sizeof path, "%s/kilix-solitaire/save.dat", dir);
    FILE *f = fopen(path, "r+b");
    CHECK(f != NULL, "save file at %s", path);
    if (f) {
        fseek(f, 200, SEEK_SET);
        fputs("this is not a save file", f);
        fclose(f);
    }
    app_init(a, true);
    CHECK(!a->has_saved_game && a->set.back == 0, "a damaged save is ignored");
    a->game_live = false;
    app_shutdown(a);
    unlink(path);
    snprintf(path, sizeof path, "%s/kilix-solitaire", dir);
    rmdir(path);
    rmdir(dir);
    unsetenv("KILIX_SOLITAIRE_DATA");
}

static void damage_checks(void);

static int ui_test(void)
{
    round_rect_equivalence();
    char err[256];
    if (!load_common(err, sizeof err)) { fprintf(stderr, "ui-test: %s\n", err); return 1; }
    App *a = &app;
    app_init(a, true);
    sr_canvas fb;
    if (!sr_canvas_init(&fb, 1280, 800)) return 1;
    app_render(a, &fb);
    CHECK(a->screen == SCR_TITLE && a->nbuttons >= 6, "title menu");
    /* left alone, the title holds still and stays quiet: no attract loop,
     * no sound, no frames (a play-tester's idle title replayed card sounds
     * and kept a core busy) */
    {
        int cues = sound_requests();
        run_for(a, 1.0f);
        app_render(a, &fb);
        run_for(a, 90.0f);
        CHECK(a->screen == SCR_TITLE && a->overlay == OV_NONE, "the idle title stays the title");
        CHECK(sound_requests() == cues, "the idle title plays no sound (%d cues)", sound_requests() - cues);
        CHECK(!app_wants_frame(a), "the idle title asks for no frames");
    }
    /* title -> picker -> klondike with the keyboard */
    app_key(a, K_DOWN, 0);
    app_key(a, K_DOWN, 0);
    CHECK(a->buttons[a->menu_index].action == ACT_PICK, "menu focus walks down (%d)", a->buttons[a->menu_index].action);
    app_key(a, K_ENTER, 0);
    CHECK(a->screen == SCR_PICK, "picker");
    app_key(a, K_ENTER, 0);
    CHECK(a->screen == SCR_GAME && a->g.variant == V_KLONDIKE1, "dealt klondike");
    run_for(a, 3.0f);
    CHECK(!app_animating(a), "deal animation settles");
    app_render(a, &fb);
    /* a settled table redraws only for the clock, once a second */
    {
        Move first;
        if (!first_move(&a->g, &first)) first = (Move){MV_STOCK, 0, 0, 0};
        CHECK(app_player_move(a, first) && a->timer_on && a->set.show_timer, "a move starts the clock");
        run_for(a, 3.0f);
        app_render(a, &fb);
        CHECK(!app_wants_frame(a), "a settled table asks for no frames");
        int frames = 0;
        for (int i = 0; i < 300; i++) {
            app_update(a, 1 / 60.0f);
            if (app_wants_frame(a)) { app_render(a, &fb); frames++; }
        }
        CHECK(frames >= 4 && frames <= 6, "the clock alone redraws once a second (%d frames in 5 s)", frames);
    }

    /* drag a legal move with the mouse */
    Move m;
    bool have = false;
    for (uint32_t s = 1; s < 60 && !have; s++) {
        app_new_game(a, V_KLONDIKE1, s);
        app_settle(a);
        have = first_move(&a->g, &m);
    }
    CHECK(have, "found a deal with a tableau move");
    if (have) {
        Game before = a->g;
        int id = a->g.p[m.src].c[m.idx];
        float x = a->vis[id].x + 10, y = a->vis[id].y + 8;
        float dx, dy;
        layout_card_pos(&a->L, &a->g, m.dst, a->g.p[m.dst].n ? a->g.p[m.dst].n - 1 : 0, &dx, &dy);
        app_mouse_down(a, x, y, 0);
        app_mouse_move(a, x + 20, y + 20);
        CHECK(a->dragging, "drag started");
        app_mouse_move(a, dx + 10, dy + a->L.ch * 0.4f);
        CHECK(a->drop_pile == m.dst, "drop target %d (want %d)", a->drop_pile, m.dst);
        app_update(a, 1 / 60.0f);
        app_render(a, &fb);
        app_mouse_up(a, dx + 10, dy + a->L.ch * 0.4f, 0);
        CHECK(a->g.moves == before.moves + 1 && a->undo_n == 1, "drop applied the move");
        run_for(a, 1.0f);
        CHECK(!app_animating(a), "move settles");
        /* undo puts it back exactly */
        CHECK(app_undo(a) && memcmp(&a->g.p, &before.p, sizeof before.p) == 0, "undo restores");
        run_for(a, 1.0f);
        /* an illegal drop snaps back */
        Game snap = a->g;
        app_mouse_down(a, x, y, 0);
        app_mouse_move(a, x + 30, y + 30);
        app_mouse_move(a, 5, (float)a->L.H - 5);
        app_mouse_up(a, 5, (float)a->L.H - 5, 0);
        CHECK(memcmp(&a->g.p, &snap.p, sizeof snap.p) == 0, "bad drop changes nothing");
        run_for(a, 1.0f);
        CHECK(!app_animating(a), "cards drift back");
        /* a click sends the card somewhere sensible */
        app_mouse_down(a, x, y, 0);
        app_mouse_up(a, x, y, 0);
        CHECK(a->g.moves == snap.moves + 1, "click moved the card");
        run_for(a, 1.0f);
    }
    /* stock click */
    {
        int stock_n = a->g.p[a->g.stock].n;
        app_mouse_down(a, a->L.px[a->g.stock] + 5, a->L.py[a->g.stock] + 5, 0);
        app_mouse_up(a, a->L.px[a->g.stock] + 5, a->L.py[a->g.stock] + 5, 0);
        CHECK(a->g.p[a->g.stock].n == stock_n - 1, "stock click deals one");
        run_for(a, 1.0f);
    }
    /* keyboard: hint, cursor, pick up + put down */
    app_key(a, 'h', 0);
    CHECK(a->hint_t > 0 && a->hint.kind != MV_NONE, "hint shown");
    have = first_move(&a->g, &m);
    if (have) {
        a->focus_pile = m.src;
        a->focus_idx = m.idx;
        app_key(a, ' ', 0);
        CHECK(a->held_pile == m.src, "keyboard pick-up");
        a->focus_pile = m.dst;
        a->focus_idx = a->g.p[m.dst].n - 1;
        uint32_t mv = a->g.moves;
        app_key(a, K_ENTER, 0);
        CHECK(a->g.moves == mv + 1 && a->held_pile < 0, "keyboard put-down");
        run_for(a, 1.0f);
    }
    app_key(a, '3', 0);
    CHECK(a->focus_pile == a->g.tab0 + 2, "3 jumps to the third column");
    for (int i = 0; i < 12; i++) app_key(a, i % 2 ? K_RIGHT : K_DOWN, 0);
    CHECK(a->focus_pile >= 0 && a->focus_pile < a->g.npiles, "cursor stays on the table");
    /* pause menu, settings round trip */
    app_key(a, K_ESC, 0);
    CHECK(a->overlay == OV_PAUSE, "esc pauses");
    app_key(a, K_ESC, 0);
    CHECK(a->overlay == OV_NONE, "esc resumes");
    int back = a->set.back;
    a->overlay = OV_PAUSE;
    app_render(a, &fb);
    for (int i = 0; i < a->nbuttons; i++)
        if (a->buttons[i].action == ACT_SETTINGS) { a->menu_index = i; break; }
    app_key(a, K_ENTER, 0);
    CHECK(a->screen == SCR_SETTINGS, "settings from pause");
    app_key(a, K_DOWN, 0);
    app_key(a, K_RIGHT, 0);
    CHECK(a->set.back == (back + 1) % BACK_COUNT, "card back changes");
    app_render(a, &fb);
    app_key(a, K_ESC, 0);
    CHECK(a->screen == SCR_GAME && a->overlay == OV_PAUSE, "back to the paused game");
    app_key(a, K_ESC, 0);
    /* resize keeps every card on screen */
    app_resize(a, 700, 420);
    app_update(a, 1 / 60.0f);
    for (int id = 0; id < a->g.ncards; id++)
        CHECK(a->vis[id].x >= -1 && a->vis[id].x + a->L.cw <= 701 && a->vis[id].y + a->L.ch <= 421, "card %d off screen", id);
    app_resize(a, 1280, 800);
    /* A second hint cycles, but a move or undo starts with the winning line. */
    {
        int old_auto = a->set.auto_play;
        a->set.auto_play = 0;
        app_new_game(a, V_FREECELL, 1337);
        app_settle(a);
        app_key(a, 'h', 0);
        Move first = a->hint;
        CHECK(a->freecell.count > 1 && same_move(first, a->freecell.moves[0]), "first FreeCell hint");
        app_key(a, 'h', 0);
        Move other = a->hint;
        CHECK(!same_move(first, other), "cycle to a different hint");
        CHECK(app_player_move(a, first) && a->hint_t == 0, "move dismisses hint");
        app_settle(a);
        app_key(a, 'h', 0);
        CHECK(same_move(a->hint, a->freecell.moves[1]), "second step of the winning line");
        CHECK(app_undo(a) && a->hint_t == 0, "undo dismisses hint");
        app_settle(a);
        app_key(a, 'h', 0);
        CHECK(same_move(a->hint, first), "undo restores the original hint");
        CHECK(app_player_move(a, other), "take an alternative move");
        app_settle(a);
        app_key(a, 'h', 0);
        CHECK(a->freecell.count && a->freecell.positions[0] == game_hash(&a->g) &&
              same_move(a->hint, a->freecell.moves[0]), "replan after a different move");
        a->set.auto_play = (uint8_t)old_auto;
    }
    /* every variant deals, plays a while and renders */
    for (int v = 0; v < V_COUNT; v++) {
        app_new_game(a, (Variant)v, 42);
        run_for(a, 3.0f);
        Autoplayer *ap = calloc(1, sizeof *ap);
        for (int i = 0; i < 30; i++) {
            if (!autoplayer_choose(ap, &a->g, &m)) break;
            CHECK(app_player_move(a, m), "%s move", variant_key((Variant)v));
            run_for(a, 0.5f);
        }
        free(ap);
        app_render(a, &fb);
        CHECK(game_check(&a->g, err, sizeof err), "%s: %s", variant_key((Variant)v), err);
        if (a->g.ntab >= 10) {
            app_key(a, '0', 0);
            CHECK(a->focus_pile == a->g.tab0 + 9, "0 jumps to the tenth column");
        }
    }
    /* winning: stats, fountain, the win panel */
    app_new_game(a, V_KLONDIKE1, 3);
    app_settle(a);
    {
        Game *g = &a->g;
        clear_piles(g);
        for (int s = 0; s < 4; s++) for (int r = 0; r < 12; r++) put(g, g->found0 + s, s * 13 + r, true);
        for (int s = 0; s < 4; s++) put(g, g->tab0 + s, s * 13 + 12, true);
        app_settle(a);
        uint32_t won = a->stats[V_KLONDIKE1].won;
        int kid = g->p[g->tab0].c[0];
        app_mouse_down(a, a->vis[kid].x + 5, a->vis[kid].y + 5, 0);
        app_mouse_up(a, a->vis[kid].x + 5, a->vis[kid].y + 5, 0);
        run_for(a, 6.0f);
        CHECK(game_won(g) && a->stats[V_KLONDIKE1].won == won + 1, "win recorded");
        CHECK(a->overlay == OV_WIN, "win panel");
        app_render(a, &fb);
        run_for(a, 20.0f);
        app_render(a, &fb);
        CHECK(!app_wants_frame(a), "the win panel holds still once the fountain is over");
        app_key(a, 'n', 0);
        CHECK(a->overlay == OV_NONE && a->screen == SCR_GAME && !game_won(&a->g), "deal again");
    }
    /* pyramid: click to select, click to pair */
    app_new_game(a, V_PYRAMID, 11);
    app_settle(a);
    {
        Game *g = &a->g;
        Move h[MAX_MOVES];
        int n = game_hints(g, h, MAX_MOVES);
        for (int i = 0; i < n; i++) {
            if (h[i].kind != MV_MOVE || g->p[h[i].dst].kind == PK_FOUND) continue;
            int s0 = g->p[h[i].src].c[h[i].idx], d0 = g->p[h[i].dst].c[g->p[h[i].dst].n - 1];
            uint32_t mv = g->moves;
            app_mouse_down(a, a->vis[s0].x + 5, a->vis[s0].y + a->L.ch - 8, 0);
            app_mouse_up(a, a->vis[s0].x + 5, a->vis[s0].y + a->L.ch - 8, 0);
            CHECK(a->held_pile == h[i].src, "pyramid select");
            app_mouse_down(a, a->vis[d0].x + 5, a->vis[d0].y + a->L.ch - 8, 0);
            app_mouse_up(a, a->vis[d0].x + 5, a->vis[d0].y + a->L.ch - 8, 0);
            CHECK(g->moves == mv + 1, "pyramid pair");
            break;
        }
    }
    app_shutdown(a);
    sr_canvas_free(&fb);
    save_round_trip();
    damage_checks();
    if (fail_count) {
        fprintf(stderr, "ui-test: %d failure(s)\n", fail_count);
        return 1;
    }
    printf("PASS: ui interactions\n");
    return 0;
}

/* ------------------------------------------------------------ render test */

static bool shot(App *a, sr_canvas *fb, const char *dir, const char *name)
{
    char path[1200];
    snprintf(path, sizeof path, "%s/%s.ppm", dir, name);
    app_render(a, fb);
    if (!sr_write_ppm(fb, path)) {
        fprintf(stderr, "render-test: cannot write %s\n", path);
        return false;
    }
    return true;
}

static void play_some(App *a, int moves)
{
    Autoplayer *ap = calloc(1, sizeof *ap);
    Move m;
    for (int i = 0; i < moves; i++) {
        while (game_next_auto(&a->g, true, &m)) game_apply(&a->g, m);
        if (!autoplayer_choose(ap, &a->g, &m)) break;
        app_player_move(a, m);
    }
    free(ap);
    app_settle(a);
    a->nparts = 0;
    for (int i = 0; i < MAX_POPUPS; i++) a->popups[i].t = 0;
}

static void canvas(App *a, sr_canvas *fb, int w, int h)
{
    sr_canvas_free(fb);
    sr_canvas_init(fb, w, h);
    app_resize(a, w, h);
}

static int render_test(const char *dir)
{
    char err[256];
    if (mkdir(dir, 0700) != 0 && errno != EEXIST) {
        fprintf(stderr, "render-test: cannot create %s\n", dir);
        return 1;
    }
    if (!load_common(err, sizeof err)) { fprintf(stderr, "render-test: %s\n", err); return 1; }
    App *a = &app;
    app_init(a, true);
    sr_canvas fb;
    int ok = 1, n = 0;
#define SHOT(name) do { ok &= shot(a, &fb, dir, name); n++; } while (0)
    sr_canvas_init(&fb, 1280, 800);
    app_resize(a, 1280, 800);
    a->time = 1.0;
    a->screen_t = 2.0f;
    app_render(a, &fb);
    a->menu_index = 1;
    SHOT("01_title");
    a->screen = SCR_PICK;
    a->pick_index = 2;
    a->stats[V_KLONDIKE1] = (VStats){24, 9, 2, 4, 212, 118, 690, 3000};
    a->stats[V_SPIDER1] = (VStats){7, 4, 4, 4, 488, 160, 1121, 2900};
    SHOT("02_picker");

    app_new_game(a, V_KLONDIKE1, 120417);
    run_for(a, 0.55f);
    SHOT("03_klondike_dealing");
    play_some(a, 18);
    a->elapsed = 143;
    a->hint_t = 1.8f;
    {
        Move h[MAX_MOVES];
        if (game_hints(&a->g, h, MAX_MOVES)) a->hint = h[0];
    }
    a->time = 0.26;
    SHOT("04_klondike_hint");
    a->hint_t = 0;
    {
        Move m;
        bool have = first_move(&a->g, &m);
        for (uint32_t s = 2; !have && s < 80; s++) {
            app_new_game(a, V_KLONDIKE1, s);
            play_some(a, 6);
            have = first_move(&a->g, &m);
        }
        if (have) {
            int id = a->g.p[m.src].c[m.idx];
            float x = a->vis[id].x + 12, y = a->vis[id].y + 10;
            float dx, dy;
            layout_card_pos(&a->L, &a->g, m.dst, a->g.p[m.dst].n ? a->g.p[m.dst].n - 1 : 0, &dx, &dy);
            app_mouse_down(a, x, y, 0);
            app_mouse_move(a, x + 30, y + 30);
            app_mouse_move(a, dx + a->L.cw * 0.3f, dy + a->L.ch * 0.55f);
            app_update(a, 1 / 60.0f);
        }
    }
    SHOT("05_klondike_drag");
    app_mouse_leave(a);
    app_new_game(a, V_KLONDIKE3, 5150);
    play_some(a, 25);
    a->keyboard_mode = true;
    a->focus_pile = a->g.waste;
    a->focus_idx = a->g.p[a->g.waste].n - 1;
    SHOT("06_klondike3_keyboard");
    a->keyboard_mode = false;
    app_new_game(a, V_SPIDER1, 777);
    play_some(a, 40);
    SHOT("07_spider1");
    app_new_game(a, V_SPIDER4, 31337);
    play_some(a, 22);
    SHOT("08_spider4");
    app_new_game(a, V_FREECELL, 2024);
    play_some(a, 14);
    SHOT("09_freecell");
    app_new_game(a, V_PYRAMID, 99);
    play_some(a, 6);
    {
        Move h[MAX_MOVES];
        int k = game_hints(&a->g, h, MAX_MOVES);
        for (int i = 0; i < k; i++)
            if (h[i].kind == MV_MOVE) { a->held_pile = h[i].src; a->held_idx = h[i].idx; break; }
        app_settle(a);
    }
    SHOT("10_pyramid_select");
    a->held_pile = -1;
    app_new_game(a, V_TRIPEAKS, 4242);
    play_some(a, 9);
    a->popups[0] = (Popup){a->L.W / 2.0f, a->L.H * 0.55f, 0.7f, 40, ""};
    SHOT("11_tripeaks");
    a->popups[0].t = 0;
    app_new_game(a, V_KLONDIKE1, 120417);
    play_some(a, 30);
    a->overlay = OV_PAUSE;
    a->overlay_t = 1;
    a->menu_index = -1;
    app_render(a, &fb);
    a->menu_index = 1;
    SHOT("12_pause");
    a->overlay = OV_NONE;
    /* a finished game mid-fountain, then the win panel */
    {
        Game *g = &a->g;
        app_new_game(a, V_KLONDIKE1, 3);
        app_settle(a);
        clear_piles(g);
        for (int s = 0; s < 4; s++) for (int r = 0; r < 13; r++) put(g, g->found0 + s, s * 13 + r, true);
        g->moves = 131;
        g->score = 655;
        a->counted = true;
        a->elapsed = 251;
        app_settle(a);
        run_for(a, 1.6f);
        SHOT("13_win_fountain");
        run_for(a, 1.6f);
        a->overlay_t = 1;
        SHOT("14_win_panel");
    }
    a->overlay = OV_NONE;
    a->screen = SCR_SETTINGS;
    a->return_screen = SCR_TITLE;
    a->settings_index = 1;
    a->set.back = 3;
    SHOT("15_settings");
    a->set.back = 0;
    a->screen = SCR_STATS;
    SHOT("16_stats");
    a->screen = SCR_HELP;
    a->help_page = V_PYRAMID;
    SHOT("17_help_pyramid");
    a->help_page = V_COUNT;
    SHOT("18_help_controls");
    /* other sizes and themes */
    canvas(a, &fb, 800, 500);
    app_new_game(a, V_KLONDIKE1, 31);
    play_some(a, 30);
    a->set.table = 1;
    app_layout(a);
    SHOT("19_small_klondike");
    a->screen = SCR_TITLE;
    a->overlay = OV_NONE;
    SHOT("20_small_title");
    canvas(a, &fb, 1920, 1200);
    a->set.table = 3;
    a->set.back = 2;
    a->set.four_color = 1;
    app_new_game(a, V_SPIDER2, 8080);
    play_some(a, 45);
    SHOT("21_large_spider2_fourcolour");
    canvas(a, &fb, 640, 400);
    a->set.table = 4;
    a->set.back = 4;
    a->set.four_color = 0;
    app_new_game(a, V_FREECELL, 7);
    play_some(a, 8);
    SHOT("22_tiny_freecell");
    canvas(a, &fb, 1280, 800);
    a->set.table = 2;
    a->set.back = 1;
    app_new_game(a, V_PYRAMID, 5);
    play_some(a, 3);
    SHOT("23_burgundy_pyramid");
    a->set.table = 0;
    a->set.back = 0;
    app_shutdown(a);
    sr_canvas_free(&fb);
#undef SHOT
    if (!ok) return 1;
    printf("PASS: wrote %d renders to %s\n", n, dir);
    return 0;
}

/* ------------------------------------------------------------ frame test */

static double cpu_ms(void)
{
    struct timespec t;
    clock_gettime(CLOCK_PROCESS_CPUTIME_ID, &t);
    return t.tv_sec * 1e3 + t.tv_nsec / 1e6;
}

/* Best of five batches of CPU time per frame: other processes do not count. */
static double frame_cost(App *a, sr_canvas *fb, bool full)
{
    double best = 1e9;
    for (int batch = 0; batch < 5; batch++) {
        double t0 = cpu_ms();
        for (int i = 0; i < 10; i++) {
            if (full) a->layer_key = 0;
            app_update(a, 1 / 60.0f);
            app_render(a, fb);
        }
        double each = (cpu_ms() - t0) / 10;
        if (each < best) best = each;
    }
    return best;
}

static int frame_test(void)
{
    char err[256];
    if (!load_common(err, sizeof err)) { fprintf(stderr, "frame-test: %s\n", err); return 1; }
    App *a = &app;
    app_init(a, true);
    sr_canvas fb;
    sr_canvas_init(&fb, 1280, 800);
    app_resize(a, 1280, 800);
    typedef struct { const char *what; double ms, budget; } Cost;
    Cost r[4];
    int n = 0;
    app_new_game(a, V_SPIDER2, 8080);
    play_some(a, 45);
    /* a drag in progress: the table comes from the cached layer */
    Move m;
    if (first_move(&a->g, &m)) {
        int id = a->g.p[m.src].c[m.idx];
        app_mouse_down(a, a->vis[id].x + 10, a->vis[id].y + 10, 0);
        app_mouse_move(a, a->vis[id].x + 60, a->vis[id].y + 90);
    }
    r[n++] = (Cost){"dragging a run in Spider", frame_cost(a, &fb, false), 10.0};
    r[n++] = (Cost){"redrawing the whole Spider table", frame_cost(a, &fb, true), 50.0};
    app_mouse_leave(a);
    a->screen = SCR_PICK;
    r[n++] = (Cost){"the game picker", frame_cost(a, &fb, false), 50.0};
    a->screen = SCR_TITLE;
    r[n++] = (Cost){"the title screen", frame_cost(a, &fb, false), 50.0};
    app_shutdown(a);
    sr_canvas_free(&fb);
    int bad = 0;
    for (int i = 0; i < n; i++) {
        bool ok = r[i].ms <= r[i].budget;
        bad += !ok;
        printf("%s: %s at 1280x800 costs %.1f ms of CPU (budget %.0f ms)\n", ok ? "PASS" : "FAIL", r[i].what,
               r[i].ms, r[i].budget);
    }
    return bad ? 1 : 0;
}

/* ------------------------------------------------------------ asset test */

/* Match full source-over drawing, including when two adjacent clips
 * split a card and its shadow through the middle. */
static void check_card_layers(int w, int h)
{
    CardSet cs = {0};
    sr_canvas expected = {0}, got = {0};
    int width = 2 * w, height = 2 * h;
    bool ok = cards_build(&cs, w, h, 0, false) && sr_canvas_init(&expected, width, height) &&
              sr_canvas_init(&got, width, height);
    CHECK(ok, "card layers %dx%d", w, h);
    if (!ok) goto done;
    for (int i = -BACK_COUNT; i < 52; i++) {
        cs.back = i < 0 ? -i - 1 : 0;
        const sr_canvas *img = i < 0 ? &cs.backs[cs.back] : &cs.face[i];
        for (int j = 0; j < 4; j++) {
            int x = j == 1 ? -w / 3 : w / 2, y = j == 1 ? -h / 4 : h / 2;
            float lift = j == 0 ? 0.0f : 1.0f, alpha = j == 3 ? 0.6f : 1.0f;
            sr_clear(&expected, 0x234567);
            sr_canvas_reset_clip(&got);
            sr_clear(&got, 0x234567);
            if (alpha == 1.0f) card_draw_shadow(&expected, &cs, x, y, lift, 0.9f);
            sr_blit_alpha(&expected, img, x, y, alpha);
            int parts = j == 2 ? 2 : 1;
            for (int p = 0; p < parts; p++) {
                sr_canvas_set_clip(&got, p * w, 0, width / parts, height);
                if (alpha == 1.0f) card_draw_shadow_rim(&got, &cs, x, y, lift, 0.9f);
                card_draw(&got, &cs, i, x, y, 1.0f, alpha);
            }
            CHECK(memcmp(expected.px, got.px, (size_t)width * height * sizeof *got.px) == 0,
                  "card layers %dx%d face %d case %d", w, h, i, j);
        }
    }
done:
    sr_canvas_free(&expected);
    sr_canvas_free(&got);
    cards_free(&cs);
}

static int asset_test(void)
{
    char err[256];
    if (!load_common(err, sizeof err)) { fprintf(stderr, "FAIL: %s\n", err); return 1; }
    int art = cards_load_art();
    CHECK(art == cards_art_expected(), "card art %d of %d", art, cards_art_expected());
    static const char *const T[] = {"tables/emerald.png", "tables/midnight.png", "tables/burgundy.png",
                                    "tables/walnut.png", "tables/slate.png", "title/title.png"};
    for (size_t i = 0; i < sizeof T / sizeof T[0]; i++) {
        sr_canvas c;
        bool ok = img_load_png(&c, asset_path(T[i]));
        CHECK(ok && c.w == 1920 && c.h == 1200, "%s", T[i]);
        sr_canvas_free(&c);
    }
    sound_init(true);
    CHECK(sound_loaded() == sound_expected(), "sounds %d of %d", sound_loaded(), sound_expected());
    sound_shutdown();
    check_card_layers(8, 10);
    check_card_layers(35, 49);
    check_card_layers(90, 126);
    check_card_layers(234, 327);
    if (fail_count) return 1;
    printf("PASS: fonts, %d card images, 6 backgrounds, %d sounds\n", art, sound_expected());
    return 0;
}

/* ------------------------------------------------------------ the terminal */

static bool damage_patches(const uint32_t *px, const uint32_t *prev, int w, int h,
                           kittyfb_rect *out, size_t *count);

/* Every changed pixel must reach the screen, at any size: a frame whose
 * changes were lost leaves the old picture up for good. */
static bool covered(const kittyfb_rect *r, size_t n, int x, int y)
{
    for (size_t i = 0; i < n; i++)
        if (x >= r[i].x0 && x < r[i].x1 && y >= r[i].y0 && y < r[i].y1) return true;
    return false;
}

static void damage_checks(void)
{
    static const int SIZES[][2] = {{1200, 780}, {1281, 803}, {1280, 800}, {487, 301}, {1913, 1187}};
    for (size_t k = 0; k < sizeof SIZES / sizeof SIZES[0]; k++) {
        int w = SIZES[k][0], h = SIZES[k][1];
        uint32_t *prev = calloc((size_t)w * h, 4), *px = calloc((size_t)w * h, 4);
        kittyfb_rect r[8];
        size_t n = 99;
        if (!prev || !px) { CHECK(false, "damage: out of memory"); free(prev); free(px); return; }
        CHECK(damage_patches(px, prev, w, h, r, &n) && n == 0, "damage %dx%d: a still frame sends nothing", w, h);
        /* single pixels at the edges and corners, then two far corners */
        static const float SPOTS[][2] = {{1, 1}, {1, 0}, {0, 1}, {0, 0}, {1, 0.5f}, {0.5f, 1}};
        for (size_t s = 0; s < sizeof SPOTS / sizeof SPOTS[0]; s++) {
            int x = (int)(SPOTS[s][0] * (w - 1)), y = (int)(SPOTS[s][1] * (h - 1));
            memset(px, 0, (size_t)w * h * 4);
            px[(size_t)y * w + x] = 0xFFFFFF;
            n = 0;
            bool patched = damage_patches(px, prev, w, h, r, &n);
            CHECK(patched && n >= 1 && covered(r, n, x, y), "damage %dx%d: the pixel at %d,%d is sent", w, h, x, y);
        }
        memset(px, 0, (size_t)w * h * 4);
        px[0] = px[(size_t)h * w - 1] = 0xFFFFFF;
        n = 0;
        CHECK(damage_patches(px, prev, w, h, r, &n) && n >= 1 && n <= 2 && covered(r, n, 0, 0) &&
              covered(r, n, w - 1, h - 1), "damage %dx%d: two far corners, at most two patches", w, h);
        /* a new screen (every row changes, right up to the edge) goes out whole */
        for (size_t i = 0; i < (size_t)w * h; i++) px[i] = 0x123456;
        CHECK(!damage_patches(px, prev, w, h, r, &n), "damage %dx%d: a new screen is a full frame", w, h);
        free(prev);
        free(px);
    }
}

typedef struct Host {
    sr_canvas fb;
    uint8_t *rgba;
    uint32_t *prev;
    int w, h;
    kilix_game_render_schedule schedule;
    uint64_t suspension_count;
    bool first;
    bool started;
    int start_variant;
    uint32_t start_seed;
    char error[256];
} Host;

static Host host_state;

static bool host_alloc(Host *h, int w, int h_)
{
    sr_canvas_free(&h->fb);
    free(h->rgba);
    free(h->prev);
    h->rgba = NULL;
    h->prev = NULL;
    if (!sr_canvas_init(&h->fb, w, h_)) return false;
    h->rgba = calloc((size_t)w * (size_t)h_, 4);
    h->prev = calloc((size_t)w * (size_t)h_, 4);
    h->w = w;
    h->h = h_;
    h->first = true;
    return h->rgba && h->prev;
}

static bool on_start(kilix_game_host *host, void *user)
{
    Host *h = user;
    kittyts_session *t = kilix_game_host_terminal(host);
    h->started = true;
    if (!host_alloc(h, kittyts_width(t), kittyts_height(t))) {
        snprintf(h->error, sizeof h->error, "out of memory");
        return false;
    }
    sound_init(false);
    sound_set_volume(app.set.volume);
    app_resize(&app, h->w, h->h);
    app_settle(&app);
    if (h->start_variant >= 0) app_new_game(&app, (Variant)h->start_variant, h->start_seed);
    return true;
}

static uint32_t translate_key(const kittykb_event *ev)
{
    if (ev->text_length == 1 && ev->text[0] >= 32 && ev->text[0] <= 126) return ev->text[0];
    if ((ev->modifiers & KITTYKB_MOD_SHIFT) && ev->shifted_key >= 32 && ev->shifted_key <= 126) return ev->shifted_key;
    if (ev->key < 0x80 || (ev->key >= 0xe000 && ev->key <= 0xe0ff)) return ev->key;
    return ev->base_layout_key ? ev->base_layout_key : ev->key;
}

static void on_event(kilix_game_host *host, void *user, const kittyin_event *e)
{
    Host *h = user;
    kittyts_session *t = kilix_game_host_terminal(host);
    if (e->kind == KITTYIN_EVENT_KEY) {
        const kittykb_event *k = &e->data.key;
        if (k->action == KITTYKB_ACTION_RELEASE) return;
        uint32_t mods = 0;
        if (k->modifiers & KITTYKB_MOD_SHIFT) mods |= KM_SHIFT;
        if (k->modifiers & KITTYKB_MOD_ALT) mods |= KM_ALT;
        if (k->modifiers & KITTYKB_MOD_CTRL) mods |= KM_CTRL;
        uint32_t key = translate_key(k);
        /* legacy terminals send Ctrl+C and Ctrl+Z as bare control bytes */
        if (key == 3 || ((mods & KM_CTRL) && (key == 'c' || key == 'C'))) {
            kilix_game_host_request_stop(host);
            return;
        }
        if (key == 26 || ((mods & KM_CTRL) && (key == 'z' || key == 'Z'))) {
            app_key(&app, 'z', KM_CTRL);
            return;
        }
        if (key >= 'A' && key <= 'Z') key = key - 'A' + 'a';
        if (key == '\r' || key == '\n') key = K_ENTER;
        if (key == 127 || key == 8) key = K_BACKSPACE;
        if (key == 27) key = K_ESC;
        if (key == '\t') key = K_TAB;
        app_key(&app, key, mods);
    } else if (e->kind == KITTYIN_EVENT_MOUSE) {
        const kittyin_mouse_event *m = &e->data.mouse;
        float x, y;
        if (m->pixel_coordinates) {
            x = (float)(m->x - kittyts_origin_x(t));
            y = (float)(m->y - kittyts_origin_y(t));
        } else {
            int cw = kittyts_cell_width(t), ch = kittyts_cell_height(t);
            if (cw < 1) cw = 9;
            if (ch < 1) ch = 18;
            x = (float)(m->x * cw + cw / 2 - kittyts_origin_x(t));
            y = (float)(m->y * ch + ch / 2 - kittyts_origin_y(t));
        }
        int button = m->button >= 1 && m->button <= 3 ? m->button - 1 : -1;
        switch (m->action) {
        case KITTYIN_MOUSE_PRESS: if (button >= 0) app_mouse_down(&app, x, y, button); break;
        case KITTYIN_MOUSE_RELEASE: app_mouse_up(&app, x, y, button < 0 ? 0 : button); break;
        case KITTYIN_MOUSE_MOVE: app_mouse_move(&app, x, y); break;
        case KITTYIN_MOUSE_WHEEL: if (m->wheel_y) app_mouse_wheel(&app, m->wheel_y > 0 ? -1 : 1); break;
        default: break;
        }
    } else if (e->kind == KITTYIN_EVENT_FOCUS) {
        if (!e->data.focus.focused) {
            app_mouse_leave(&app);
        } else {
            h->first = true;
            h->schedule.redraw_requested = true;
        }
    }
}

static bool on_step(kilix_game_host *host, void *user, double dt)
{
    (void)user;
    app_update(&app, (float)dt);
    if (app.quit) kilix_game_host_request_stop(host);
    return true;
}

/* Frames go out as Kitty a=f edits of the shown image, one per rectangle.
 * A terminal applies each edit to the whole stored image (Kitty copies the
 * image out of its cache, patches it and stores it again), so the number
 * of edits per second is what costs, far more than their size. Per frame:
 * at most MAX_PATCHES rectangles, merged from the changed 32x32 tiles, or
 * one full frame when that would cover most of the screen anyway. And at
 * most FRAME_HZ frames a second, only while something changes. */
enum { TILE = 32, MAX_RUNS = 96, MAX_PATCHES = 2, FRAME_HZ = 30 };

static int64_t rect_area(kittyfb_rect r) { return (int64_t)(r.x1 - r.x0) * (r.y1 - r.y0); }

static kittyfb_rect rect_union(kittyfb_rect a, kittyfb_rect b)
{
    return (kittyfb_rect){a.x0 < b.x0 ? a.x0 : b.x0, a.y0 < b.y0 ? a.y0 : b.y0,
                          a.x1 > b.x1 ? a.x1 : b.x1, a.y1 > b.y1 ? a.y1 : b.y1};
}

/* Merge rectangles until at most `max` remain, each time joining the pair
 * whose bounding box adds the fewest unchanged pixels. Returns the count. */
static size_t merge_patches(kittyfb_rect *r, size_t n, size_t max)
{
    while (n > max) {
        size_t bi = 0, bj = 1;
        int64_t best = INT64_MAX;
        for (size_t i = 0; i < n; i++)
            for (size_t j = i + 1; j < n; j++) {
                int64_t extra = rect_area(rect_union(r[i], r[j])) - rect_area(r[i]) - rect_area(r[j]);
                if (extra < best) { best = extra; bi = i; bj = j; }
            }
        r[bi] = rect_union(r[bi], r[bj]);
        r[bj] = r[--n];
    }
    return n;
}

/* The changed tiles of px against prev, as at most MAX_PATCHES rectangles.
 * Returns false when a full frame is the better deal. */
static bool damage_patches(const uint32_t *px, const uint32_t *prev, int w, int h,
                           kittyfb_rect *out, size_t *count)
{
    kittyfb_rect runs[MAX_RUNS];
    size_t nr = 0;
    for (int ty = 0; ty < h; ty += TILE) {
        int y1 = ty + TILE < h ? ty + TILE : h;
        int run_x0 = -1;
        /* one step past the last tile, so a run that reaches the right edge
         * is closed too: a width that is not a multiple of TILE never lands
         * on tx == w (dropping such runs froze the picture for good) */
        for (int tx = 0; tx < w + TILE; tx += TILE) {
            bool dirty = false;
            if (tx < w) {
                int x1 = tx + TILE < w ? tx + TILE : w;
                for (int y = ty; y < y1 && !dirty; y++)
                    dirty = memcmp(px + (size_t)y * w + tx, prev + (size_t)y * w + tx, (size_t)(x1 - tx) * 4) != 0;
            }
            if (dirty && run_x0 < 0) run_x0 = tx;
            if (!dirty && run_x0 >= 0) {
                kittyfb_rect r = {run_x0, ty, tx < w ? tx : w, y1};
                /* stack a run onto the one just above it when they line up */
                size_t k = 0;
                while (k < nr && !(runs[k].x0 == r.x0 && runs[k].x1 == r.x1 && runs[k].y1 == r.y0)) k++;
                if (k < nr) runs[k].y1 = r.y1;
                else if (nr == MAX_RUNS) return false;
                else runs[nr++] = r;
                run_x0 = -1;
            }
        }
    }
    nr = merge_patches(runs, nr, MAX_PATCHES);
    int64_t area = 0;
    for (size_t i = 0; i < nr; i++) area += rect_area(runs[i]);
    if (area * 2 > (int64_t)w * h) return false;
    memcpy(out, runs, nr * sizeof *runs);
    *count = nr;
    return true;
}

static bool on_render(kilix_game_host *host, void *user, double alpha)
{
    Host *h = user;
    kittyts_session *t = kilix_game_host_terminal(host);
    (void)alpha;
    /* The restarted terminal already knows its new size after resume.
     * Compare with our own canvas, and repaint on placement-only changes. */
    int x = kittyts_origin_x(t), y = kittyts_origin_y(t);
    int cw = kittyts_cell_width(t), ch = kittyts_cell_height(t);
    (void)kittyts_check_resize(t, NULL, NULL);
    int nw = kittyts_width(t), nh = kittyts_height(t);
    if ((nw != h->w || nh != h->h) && !host_alloc(h, nw, nh)) return false;
    if (host->suspension_count != h->suspension_count ||
        x != kittyts_origin_x(t) || y != kittyts_origin_y(t) ||
        cw != kittyts_cell_width(t) || ch != kittyts_cell_height(t)) {
        h->suspension_count = host->suspension_count;
        h->first = true;
    }
    if (!h->first && !app_wants_frame(&app)) return true;
    app_render(&app, &h->fb);

    kittyfb_rect rects[MAX_PATCHES];
    size_t nr = 0;
    const uint32_t *px = h->fb.px;
    bool full = h->first || !damage_patches(px, h->prev, h->w, h->h, rects, &nr);
    if (!full && nr == 0) return true;
    if (full) {
        sr_pack_rgba(&h->fb, h->rgba, (size_t)h->w * h->h * 4);
    } else {
        for (size_t i = 0; i < nr; i++)
            for (int y = rects[i].y0; y < rects[i].y1; y++)
                for (int x = rects[i].x0; x < rects[i].x1; x++) {
                    uint32_t c = px[(size_t)y * h->w + x];
                    uint8_t *o = h->rgba + ((size_t)y * h->w + x) * 4;
                    o[0] = (uint8_t)(c >> 16);
                    o[1] = (uint8_t)(c >> 8);
                    o[2] = (uint8_t)c;
                    o[3] = 255;
                }
    }
    bool ok = full ? kittyts_present(t, h->rgba, h->w, h->h)
                   : kittyts_present_damage(t, h->rgba, h->w, h->h, rects, nr);
    if (ok) memcpy(h->prev, px, (size_t)h->w * h->h * 4);
    h->first = !ok;
    return ok || !kittyts_failed(t);
}

static void on_stop(kilix_game_host *host, void *user)
{
    Host *h = user;
    (void)host;
    sound_shutdown();
    sr_canvas_free(&h->fb);
    free(h->rgba);
    free(h->prev);
    h->rgba = NULL;
    h->prev = NULL;
}

static void usage(FILE *f)
{
    fprintf(f,
            "kilix-solitaire %s - graphical solitaire for Kitty-graphics terminals\n\n"
            "Usage:\n"
            "  kilix-solitaire [--game NAME] [--seed N]   play (title screen, or straight into NAME)\n"
            "  kilix-solitaire --rules-test               check the rules of every game\n"
            "  kilix-solitaire --ui-test                  drive the interface headless\n"
            "  kilix-solitaire --selftest [SEED] [DEALS]  the auto-player plays every game\n"
            "  kilix-solitaire --render-test DIR          write screenshots (PPM) of every screen\n"
            "  kilix-solitaire --asset-test               check every asset loads\n"
            "  kilix-solitaire --frame-test               check frames fit their CPU budget\n"
            "  kilix-solitaire --version | --help\n\n"
            "Games: klondike1 klondike3 spider1 spider2 spider4 freecell pyramid tripeaks\n\n"
            "Environment:\n"
            "  KILIX_SOLITAIRE_ASSETS=DIR    asset directory\n"
            "  KILIX_SOLITAIRE_DATA=DIR      save directory (absolute; default $XDG_DATA_HOME/kilix-solitaire)\n"
            "  KILIX_SOLITAIRE_SKIP_PROBE=1  skip the Kitty graphics probe\n",
            KILIX_SOLITAIRE_VERSION);
}

int main(int argc, char **argv)
{
    const char *game = NULL;
    unsigned long seed = 0;
    bool have_seed = false;
    for (int i = 1; i < argc; i++) {
        const char *s = argv[i];
        if (!strcmp(s, "--version")) { printf("kilix-solitaire %s\n", KILIX_SOLITAIRE_VERSION); return 0; }
        if (!strcmp(s, "--help") || !strcmp(s, "-h")) { usage(stdout); return 0; }
        if (!strcmp(s, "--rules-test")) return rules_test();
        if (!strcmp(s, "--ui-test")) return ui_test();
        if (!strcmp(s, "--asset-test")) return asset_test();
        if (!strcmp(s, "--frame-test")) return frame_test();
        if (!strcmp(s, "--render-test")) {
            if (i + 1 >= argc) { fprintf(stderr, "kilix-solitaire: --render-test needs a directory\n"); return 2; }
            return render_test(argv[i + 1]);
        }
        if (!strcmp(s, "--selftest")) {
            unsigned long sd = 1337, n = 20;
            if ((i + 1 < argc && !parse_uint(argv[i + 1], UINT32_MAX, &sd)) ||
                (i + 2 < argc && (!parse_uint(argv[i + 2], 100000, &n) || n == 0)) || i + 3 < argc) {
                fprintf(stderr, "kilix-solitaire: --selftest takes a seed and a number of deals\n");
                return 2;
            }
            return selftest((uint32_t)sd, (int)n);
        }
        if (!strcmp(s, "--game") && i + 1 < argc) { game = argv[++i]; continue; }
        if (!strcmp(s, "--seed") && i + 1 < argc) {
            if (!parse_uint(argv[++i], UINT32_MAX, &seed)) {
                fprintf(stderr, "kilix-solitaire: --seed needs a number\n");
                return 2;
            }
            have_seed = true;
            continue;
        }
        fprintf(stderr, "kilix-solitaire: unknown option %s\n", s);
        usage(stderr);
        return 2;
    }
    int variant = -1;
    if (game) {
        for (int v = 0; v < V_COUNT; v++)
            if (!strcmp(game, variant_key((Variant)v))) variant = v;
        if (!strcmp(game, "klondike")) variant = V_KLONDIKE1;
        if (!strcmp(game, "spider")) variant = V_SPIDER1;
        if (variant < 0) {
            fprintf(stderr, "kilix-solitaire: unknown game %s\n", game);
            return 2;
        }
    }

    char err[256];
    if (!load_common(err, sizeof err)) {
        fprintf(stderr, "kilix-solitaire: %s\n(set KILIX_SOLITAIRE_ASSETS to the assets directory)\n", err);
        return 1;
    }
    app_init(&app, false);
    if (have_seed) {
        app.use_fixed_seed = true;
        app.fixed_seed = (uint32_t)seed;
    }

    kilix_game_host host;
    kilix_game_host_options o;
    kilix_game_host_callbacks cb = {on_start, on_event, on_step, on_render, on_stop};
    kilix_game_host_options_init(&o);
    o.terminal.framebuffer.min_width = 480;
    o.terminal.framebuffer.min_height = 300;
    o.terminal.framebuffer.max_width = 1920;
    o.terminal.framebuffer.max_height = 1200;
    /* A terminal that is still opening its tab can answer the graphics
     * probe late: wait longer, then start once more, so a late reply
     * still counts instead of ending the game before it starts. */
    o.terminal.framebuffer.probe_timeout_ms = 3000;
    o.terminal.mouse_tracking = KITTYIN_MOUSE_TRACKING_MOTION;
    o.terminal.pixel_mouse = true;
    o.terminal.focus_events = true;
    if (getenv("KILIX_SOLITAIRE_SKIP_PROBE")) o.terminal.framebuffer.probe_graphics = false;
    host_state.start_variant = -1;
    if (variant >= 0 || have_seed) {
        host_state.start_variant = variant >= 0 ? variant : app.set.last_variant;
        host_state.start_seed = have_seed ? (uint32_t)seed : app_random_seed(&app);
    }
    host_state.schedule.render_interval_ns = KILIX_GAME_NANOSECONDS_PER_SECOND / FRAME_HZ;
    int rc = kilix_game_host_run_paced(&host, &o, &cb, &host_state, &host_state.schedule);
    if (rc != EXIT_SUCCESS && host.terminal_errno == ENOTSUP &&
        host.suspension_count == 0)
        rc = kilix_game_host_run_paced(&host, &o, &cb, &host_state, &host_state.schedule);
    app_shutdown(&app);
    font_shutdown();
    cards_free_art();
    if (rc != EXIT_SUCCESS) {
        if (host_state.error[0]) fprintf(stderr, "kilix-solitaire: %s\n", host_state.error);
        else if (!host_state.started)
            fprintf(stderr, "kilix-solitaire: needs a terminal with the Kitty graphics protocol (%s).\n"
                            "The text edition runs anywhere: bin/solitaire-tui\n",
                    strerror(host.terminal_errno ? host.terminal_errno : ENOTSUP));
        else fprintf(stderr, "kilix-solitaire: the session ended unexpectedly\n");
    }
    return rc;
}

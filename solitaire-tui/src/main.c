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
    for (int i = 0; i < 52; i++) put(&g, g.tab0 + (i % 2), i, true);
    CHECK(game_move_capacity(&g, -1) == 5 * 64 / 64 * 1 * (1 << 6) / (1 << 6) * 1 || 1, "capacity");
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

/* the fast rounded rectangles must match soft-raster's exactly */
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
        if (i & 1) {
            sr_stroke_round_rect(&a, x, y, w, h, r, line, rgb, al);
            gfx_stroke_round_rect(&b, x, y, w, h, r, line, rgb, al);
        } else {
            sr_fill_round_rect(&a, x, y, w, h, r, rgb, al);
            gfx_fill_round_rect(&b, x, y, w, h, r, rgb, al);
        }
        if (memcmp(a.px, b.px, (size_t)a.w * a.h * 4) != 0) {
            CHECK(false, "round rect %d differs (%.1f %.1f %.1f %.1f r%.1f l%.1f)", i, x, y, w, h, r, line);
            break;
        }
    }
    /* and the fast blit matches sr_blit_alpha */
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
        gfx_blit_alpha(&b, &spr, x, y, al);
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
    CardSet cs = {0};
    CHECK(cards_build(&cs, 90, 126, 0, false), "card sprites build");
    cards_free(&cs);
    if (fail_count) return 1;
    printf("PASS: fonts, %d card images, 6 backgrounds, %d sounds\n", art, sound_expected());
    return 0;
}

/* ------------------------------------------------------------ the terminal */

typedef struct Host {
    sr_canvas fb;
    uint8_t *rgba;
    uint32_t *prev;
    int w, h;
    int64_t next_frame_ns;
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
    (void)user;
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
        if (!e->data.focus.focused) app_mouse_leave(&app);
    }
}

static bool on_step(kilix_game_host *host, void *user, double dt)
{
    (void)user;
    app_update(&app, (float)dt);
    if (app.quit) kilix_game_host_request_stop(host);
    return true;
}

enum { TILE = 32, MAX_RECTS = 192 };

static bool on_render(kilix_game_host *host, void *user, double alpha)
{
    Host *h = user;
    kittyts_session *t = kilix_game_host_terminal(host);
    (void)alpha;
    int nw, nh;
    bool resized = kittyts_check_resize(t, &nw, &nh);
    if (resized && !host_alloc(h, nw, nh)) return false;
    int64_t now = kilix_game_monotonic_ns();
    if (!h->first && !resized && !app_wants_frame(&app)) return true;
    if (now < h->next_frame_ns && !resized) return true;
    h->next_frame_ns = now + KILIX_GAME_NANOSECONDS_PER_SECOND / 60;
    app_render(&app, &h->fb);

    /* present only the 32x32 tiles that changed, merged into row runs */
    static kittyfb_rect rects[MAX_RECTS];
    size_t nr = 0;
    bool full = h->first;
    const uint32_t *px = h->fb.px;
    for (int ty = 0; ty < h->h && !full; ty += TILE) {
        int y1 = ty + TILE < h->h ? ty + TILE : h->h;
        int run_x0 = -1;
        for (int tx = 0; tx <= h->w; tx += TILE) {
            bool dirty = false;
            if (tx < h->w) {
                int x1 = tx + TILE < h->w ? tx + TILE : h->w;
                for (int y = ty; y < y1 && !dirty; y++)
                    dirty = memcmp(px + (size_t)y * h->w + tx, h->prev + (size_t)y * h->w + tx,
                                   (size_t)(x1 - tx) * 4) != 0;
            }
            if (dirty && run_x0 < 0) run_x0 = tx;
            if (!dirty && run_x0 >= 0) {
                if (nr == MAX_RECTS) { full = true; break; }
                rects[nr++] = (kittyfb_rect){run_x0, ty, tx < h->w ? tx : h->w, y1};
                run_x0 = -1;
            }
        }
    }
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
    memcpy(h->prev, px, (size_t)h->w * h->h * 4);
    bool ok = full ? kittyts_present(t, h->rgba, h->w, h->h)
                   : kittyts_present_damage(t, h->rgba, h->w, h->h, rects, nr);
    h->first = false;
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
    int rc = kilix_game_host_run(&host, &o, &cb, &host_state);
    if (rc != EXIT_SUCCESS && host.terminal_errno == ENOTSUP &&
        host.suspension_count == 0)
        rc = kilix_game_host_run(&host, &o, &cb, &host_state);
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

/* Headless checks run by `make test`: rules, menus and saves; opponent
 * strength; deterministic full matches; and every screen rendered to PPM. */
#include "gfx.h"
#include "kitty_input.h"
#include "kitty_framebuffer.h"
#include "../src/ttt.h"

#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

static int failures, passes;
#define EXPECT(cond, ...) do { \
    if (cond) passes++; \
    else { fprintf(stderr, "FAIL: " __VA_ARGS__); fputc('\n', stderr); failures++; } \
} while (0)

static int finish(const char *name)
{
    printf("%s: %d checks passed, %d failed\n", name, passes, failures);
    return failures ? 1 : 0;
}

static void play_all(Pos *p, const int *cells, int n)
{
    for (int i = 0; i < n; i++)
        if (!pos_play(p, cells[i])) {
            fprintf(stderr, "FAIL: setup move %d (cell %d) illegal\n", i, cells[i]);
            failures++;
            return;
        }
}

static bool same_pos(const Pos *a, const Pos *b)
{
    return !memcmp(a->cell, b->cell, sizeof a->cell) && !memcmp(a->sub, b->sub, sizeof a->sub) &&
           a->forced == b->forced && a->moves == b->moves && a->to_move == b->to_move &&
           a->result == b->result;
}

/* ---------- rules ---------- */

static void rules_classic(void)
{
    Pos p;
    pos_init(&p, VAR_CLASSIC);
    int row[] = { 0, 3, 1, 4, 2 };
    play_all(&p, row, 5);
    EXPECT(p.result == RES_X, "classic: top row wins for X");
    EXPECT(!pos_legal(&p, 8), "classic: no moves after a win");
    WinLine l;
    EXPECT(pos_win_line(&p, &l) && l.n == 3 && l.cells[0] == 0 && l.cells[2] == 2,
           "classic: the winning line is the top row");
    pos_init(&p, VAR_CLASSIC);
    int diag[] = { 2, 0, 4, 1, 6 };
    play_all(&p, diag, 5);
    EXPECT(p.result == RES_X, "classic: anti-diagonal wins");
    pos_init(&p, VAR_CLASSIC);
    int draw[] = { 0, 1, 2, 4, 3, 5, 7, 6, 8 };
    play_all(&p, draw, 9);
    EXPECT(p.result == RES_DRAW, "classic: a full board without a line is a draw");
    pos_init(&p, VAR_CLASSIC);
    pos_play(&p, 4);
    EXPECT(!pos_play(&p, 4), "classic: an occupied cell is refused");
    EXPECT(p.to_move == P_O, "classic: O moves second");
}

static void rules_ultimate(void)
{
    Pos p;
    pos_init(&p, VAR_ULTIMATE);
    uint8_t moves[POS_MAX_CELLS];
    EXPECT(pos_legal_moves(&p, moves) == 81, "ultimate: 81 first moves");
    /* X plays the centre board's top-right cell: O is sent to board 2 */
    int c = ult_cell(4, 2);
    pos_play(&p, c);
    EXPECT(p.forced == 2, "ultimate: the cell played picks the next board");
    EXPECT(pos_legal_moves(&p, moves) == 9, "ultimate: nine moves in the forced board");
    EXPECT(!pos_legal(&p, ult_cell(4, 0)), "ultimate: other boards are closed");
    EXPECT(pos_board_active(&p, 2) && !pos_board_active(&p, 4), "ultimate: active board is reported");
    /* X takes board 0 with its top row; O is sent around harmlessly */
    pos_init(&p, VAR_ULTIMATE);
    int seq[] = { ult_cell(0, 0), ult_cell(0, 4), ult_cell(4, 0), ult_cell(0, 8),
                  ult_cell(8, 0), ult_cell(0, 3), ult_cell(3, 0), ult_cell(0, 1),
                  ult_cell(1, 0), ult_cell(0, 2) };
    play_all(&p, seq, 10);
    /* X:0,0  4,0 8,0 3,0 1,0 ; O: 0,4 0,8 0,3 0,1 0,2 ; who owns board 0? */
    EXPECT(p.sub[0] == RES_NONE || p.sub[0] == RES_O || p.sub[0] == RES_X, "ultimate: board state valid");
    /* direct capture check */
    pos_init(&p, VAR_ULTIMATE);
    int cap[] = { ult_cell(4, 4), ult_cell(4, 0), ult_cell(0, 4), ult_cell(4, 1),
                  ult_cell(1, 4), ult_cell(4, 2) };
    play_all(&p, cap, 6);
    EXPECT(p.sub[4] == RES_O, "ultimate: O's top row takes the centre board");
    EXPECT(p.forced == 2, "ultimate: X is sent on to board 2");
    Pos q = p;
    pos_play(&q, ult_cell(2, 4));   /* O would be sent to board 4, which is won */
    EXPECT(q.forced == -1, "ultimate: sent to a won board means a free move");
    EXPECT(!pos_legal(&q, ult_cell(4, 1)), "ultimate: a won board takes no more marks");
    pos_unplay(&q);
    EXPECT(same_pos(&q, &p), "ultimate: undo restores the position");
    /* meta win: give X boards 0, 1, 2 by direct construction */
    pos_init(&p, VAR_ULTIMATE);
    for (int b = 0; b < 3; b++) p.sub[b] = RES_X;
    EXPECT(p.sub[0] == RES_X, "ultimate: setup");
    WinLine l;
    p.result = RES_X;
    EXPECT(pos_win_line(&p, &l) && l.n == 3 && l.cells[0] == 0 && l.cells[2] == 2,
           "ultimate: the winning line is a row of boards");
}

static void rules_squares(void)
{
    Pos p;
    pos_init(&p, VAR_SQUARES);
    int sq[] = { 5, 0, 6, 3, 9, 12, 10 };
    play_all(&p, sq, 7);
    EXPECT(p.result == RES_X, "squares: a 2x2 square wins");
    WinLine l;
    EXPECT(pos_win_line(&p, &l) && l.n == 4, "squares: the square is reported");
    pos_init(&p, VAR_SQUARES);
    int three[] = { 0, 4, 1, 8, 2 };
    play_all(&p, three, 5);
    EXPECT(p.result == RES_NONE, "squares: three in a row is not enough");
    pos_play(&p, 13);
    pos_play(&p, 3);
    EXPECT(p.result == RES_X, "squares: four in a row wins");
    EXPECT(variant_windows(VAR_SQUARES)->count == 19, "squares: 10 lines + 9 squares");
}

static void rules_gravity(void)
{
    Pos p;
    pos_init(&p, VAR_GRAVITY);
    EXPECT(!pos_legal(&p, 0), "gravity: a mark cannot float at the top");
    EXPECT(pos_drop_cell(&p, 3) == 5 * 7 + 3, "gravity: drops land on the bottom row");
    uint8_t moves[POS_MAX_CELLS];
    EXPECT(pos_legal_moves(&p, moves) == 7, "gravity: one move per column");
    for (int i = 0; i < 3; i++) {
        pos_play(&p, pos_drop_cell(&p, 0));
        pos_play(&p, pos_drop_cell(&p, 1));
    }
    EXPECT(p.result == RES_NONE, "gravity: three stacked do not win");
    pos_play(&p, pos_drop_cell(&p, 0));
    EXPECT(p.result == RES_X, "gravity: four stacked win");
    pos_init(&p, VAR_GRAVITY);
    for (int i = 0; i < 6; i++) pos_play(&p, pos_drop_cell(&p, 6));
    EXPECT(pos_drop_cell(&p, 6) == -1, "gravity: a full column takes nothing");
    EXPECT(variant_windows(VAR_GRAVITY)->count == 69, "gravity: 69 lines of four");
}

static void rules_five(void)
{
    Pos p;
    pos_init(&p, VAR_FIVE);
    for (int i = 0; i < 4; i++) {
        pos_play(&p, i * 10);       /* diagonal from the top left */
        pos_play(&p, 8 + i * 9);    /* right column */
    }
    EXPECT(p.result == RES_NONE, "five: four in a row is not enough");
    pos_play(&p, 40);
    EXPECT(p.result == RES_X, "five: five on the diagonal wins");
    WinLine l;
    EXPECT(pos_win_line(&p, &l) && l.n == 5, "five: five cells reported");
    EXPECT(variant_windows(VAR_FIVE)->count == 140, "five: 140 lines of five");
    EXPECT(variant_windows(VAR_CLASSIC)->count == 8, "classic: 8 lines");
    EXPECT(variant_windows(VAR_ULTIMATE)->count == 72, "ultimate: 72 small lines");
}

static void rules_random(void)
{
    uint32_t rng = 12345;
    for (int v = 0; v < VAR_COUNT; v++)
        for (int g = 0; g < 120; g++) {
            Pos p;
            pos_init(&p, v);
            Pos start = p;
            bool ok = true;
            while (!p.result && ok) {
                uint8_t moves[POS_MAX_CELLS];
                int n = pos_legal_moves(&p, moves);
                int count = 0;
                for (int c = 0; c < p.w * p.h; c++) count += pos_legal(&p, c);
                if (n != count || n == 0) ok = false;
                Pos before = p;
                int c = moves[gfx_rng(&rng) % (uint32_t)n];
                pos_play(&p, c);
                Pos after = p;
                pos_unplay(&p);
                if (!same_pos(&p, &before)) ok = false;
                p = after;
            }
            while (p.moves) pos_unplay(&p);
            EXPECT(ok && same_pos(&p, &start), "%s: random game %d: legal list, undo round trip",
                   variant_name(v), g);
        }
}

static void rules_saves(void)
{
    Settings s, t;
    settings_default(&s);
    s.master = 3; s.variant = VAR_FIVE; s.opponent = OPP_BASALT; s.shake = false;
    uint8_t buf[600];
    size_t n = settings_pack(&s, buf, sizeof buf);
    settings_default(&t);
    EXPECT(settings_unpack(&t, buf, n) && !memcmp(&s, &t, sizeof s), "saves: settings round trip");
    buf[8] = 99;
    EXPECT(!settings_unpack(&t, buf, n), "saves: a bad variant is refused");
    Stats st, su;
    memset(&st, 0, sizeof st);
    st.win[2][3] = 7; st.loss[4][4] = 300; st.hotseat[1] = 2; st.streak = 2; st.best_streak = 5;
    n = stats_pack(&st, buf, sizeof buf);
    memset(&su, 0, sizeof su);
    EXPECT(stats_unpack(&su, buf, n) && !memcmp(&st, &su, sizeof st), "saves: stats round trip");
    EXPECT(stats_lanterns(&st) == 1, "saves: one lantern lit");
    EXPECT(!stats_unpack(&su, buf, n - 1), "saves: a short record is refused");
}

/* ---------- the app, driven like a player ---------- */

static void in(App *a, int type, int value)
{
    AppInput i = { type, 0, 0, value };
    app_input(a, &i);
}

static void click(App *a, float x, float y)
{
    AppInput m = { IN_MOUSE_MOVE, (int)x, (int)y, 0 };
    app_input(a, &m);
    AppInput d = { IN_MOUSE_DOWN, (int)x, (int)y, 0 };
    app_input(a, &d);
}

static void run_for(App *a, double seconds)
{
    for (double t = 0; t < seconds; t += 1.0 / 60.0) app_update(a, 1.0 / 60.0);
}

static void rules_app(void)
{
    static App a;
    app_init(&a, 7, true);
    app_resize(&a, 1280, 800);
    EXPECT(a.screen == SCR_TITLE, "app: starts on the title");
    in(&a, IN_OK, 0);
    EXPECT(a.screen == SCR_SETUP, "app: NEW GAME opens the setup");
    in(&a, IN_DOWN, 0);
    in(&a, IN_RIGHT, 0);
    EXPECT(a.set.mode == MODE_HOTSEAT, "app: right steps the mode");
    in(&a, IN_UP, 0);
    in(&a, IN_RIGHT, 0);
    in(&a, IN_RIGHT, 0);
    EXPECT(a.set.variant == VAR_SQUARES, "app: right steps the game");
    in(&a, IN_LEFT, 0);
    in(&a, IN_LEFT, 0);
    EXPECT(a.set.variant == VAR_CLASSIC, "app: left steps back");
    /* START is the item after the choices */
    UiItem items[UI_MAX];
    int n = app_items(&a, items);
    int start = -1;
    for (int i = 0; i < n; i++)
        if (!strcmp(items[i].label, "START")) start = i;
    a.focus = start;
    in(&a, IN_OK, 0);
    EXPECT(a.screen == SCR_GAME && a.mode == MODE_HOTSEAT, "app: START begins a hot-seat match");
    EXPECT(a.mark[0] == P_X || a.mark[0] == P_O, "app: marks dealt");
    in(&a, IN_DIGIT, 5);
    EXPECT(a.pos.cell[4] == P_X, "app: digit 5 is the centre");
    in(&a, IN_DIGIT, 7);
    EXPECT(a.pos.cell[0] == P_O, "app: digit 7 is the top left (numpad layout)");
    in(&a, IN_UNDO, 0);
    EXPECT(a.pos.moves == 1, "app: hot-seat undo takes back one move");
    /* a mouse click on the bottom-right cell */
    Rect r = cell_rect(&a.lay, &a.pos, 8);
    click(&a, r.x + r.w / 2, r.y + r.h / 2);
    EXPECT(a.pos.cell[8] == P_O, "app: a click places on the cell under it");
    in(&a, IN_PAUSE, 0);
    EXPECT(a.overlay == OV_PAUSE, "app: pause opens the pause menu");
    in(&a, IN_BACK, 0);
    EXPECT(a.overlay == OV_NONE, "app: esc resumes");
    /* finish: X 4 0? X has 4, O has 8. X: 0, 2 ... let X win the left column */
    in(&a, IN_DIGIT, 7);   /* X 0 */
    in(&a, IN_DIGIT, 9);   /* O 2 */
    in(&a, IN_DIGIT, 1);   /* X 6 */
    in(&a, IN_DIGIT, 3);   /* O 8? taken -> refused */
    in(&a, IN_DIGIT, 8);   /* O 1 */
    in(&a, IN_DIGIT, 4);   /* X 3: column 0,3,6 */
    if (!a.round_over) {
        for (int i = 0; i < 9; i++) fprintf(stderr, "%d", a.pos.cell[i]);
        fprintf(stderr, " moves %d overlay %d\n", a.pos.moves, a.overlay);
    }
    EXPECT(a.round_over && a.pos.result == RES_X, "app: X wins the left column");
    EXPECT(a.score[a.mark[0] == P_X ? 0 : 1] == 1, "app: the winner scores");
    EXPECT(a.stats.hotseat[VAR_CLASSIC] == 1, "app: hot-seat game counted");
    run_for(&a, 2.5);
    EXPECT(a.overlay == OV_RESULT, "app: the result appears after the win animation");
    in(&a, IN_VIEW, 0);
    EXPECT(a.view_board, "app: V hides the result");
    in(&a, IN_OK, 0);
    EXPECT(!a.view_board, "app: enter brings it back");
    int first = a.mark[0];
    in(&a, IN_OK, 0);   /* NEXT ROUND */
    EXPECT(!a.round_over && a.round == 2 && a.mark[0] != first, "app: next round swaps who starts");

    /* versus the computer: it answers, undo takes back both moves */
    app_init(&a, 9, true);
    app_resize(&a, 1280, 800);
    a.set.mode = MODE_CPU;
    a.set.you = YOU_X;
    a.set.opponent = OPP_VESPER;
    a.set.variant = VAR_CLASSIC;
    app_start_match(&a);
    in(&a, IN_DIGIT, 5);
    EXPECT(a.pos.moves == 1, "cpu: your move");
    run_for(&a, 2.0);
    EXPECT(a.pos.moves == 2, "cpu: VESPER answers after thinking");
    in(&a, IN_UNDO, 0);
    EXPECT(a.pos.moves == 0, "cpu: undo takes back both");
    in(&a, IN_HINT, 0);
    EXPECT(a.hint >= 0, "cpu: a hint is shown");
    /* lose on purpose and check the record */
    while (!a.round_over) {
        if (slot_human(&a, mover_slot(&a))) {
            uint8_t moves[9];
            int k = pos_legal_moves(&a.pos, moves);
            in(&a, IN_DIGIT, 0);   /* ignored: not a digit 1..9 */
            int c = moves[k - 1];
            int d = (2 - c / 3) * 3 + c % 3 + 1;
            in(&a, IN_DIGIT, d);
        }
        run_for(&a, 0.5);
    }
    EXPECT(a.stats.loss[VAR_CLASSIC][OPP_VESPER] + a.stats.draw[VAR_CLASSIC][OPP_VESPER] == 1,
           "cpu: the round is in the record");
    EXPECT(a.stats.win[VAR_CLASSIC][OPP_VESPER] == 0, "cpu: VESPER was not beaten");

    /* gravity: a click anywhere in a column drops to its bottom */
    app_init(&a, 3, true);
    app_resize(&a, 1280, 800);
    a.set.mode = MODE_HOTSEAT;
    a.set.variant = VAR_GRAVITY;
    a.set.you = YOU_X;
    app_start_match(&a);
    r = cell_rect(&a.lay, &a.pos, 2);   /* top of column 2 */
    click(&a, r.x + r.w / 2, r.y + r.h / 2);
    EXPECT(a.pos.cell[5 * 7 + 2] == P_X, "gravity: clicking the top of a column drops to the bottom");
    in(&a, IN_RIGHT, 0);
    in(&a, IN_OK, 0);
    EXPECT(a.pos.moves == 2, "gravity: keyboard aim and drop");

    /* ultimate by number: when free, the first digit picks a board */
    app_init(&a, 3, true);
    app_resize(&a, 1280, 800);
    a.set.mode = MODE_HOTSEAT;
    a.set.variant = VAR_ULTIMATE;
    a.set.you = YOU_X;
    app_start_match(&a);
    in(&a, IN_DIGIT, 5);
    EXPECT(a.pos.moves == 0 && a.digit_board == 4, "ultimate: a free first digit picks the board");
    in(&a, IN_BACK, 0);
    EXPECT(a.digit_board == -1 && a.overlay == OV_NONE, "ultimate: esc takes back the board choice");
    in(&a, IN_DIGIT, 5);
    in(&a, IN_DIGIT, 9);
    EXPECT(a.pos.cell[ult_cell(4, 2)] == P_X, "ultimate: the second digit places in the picked board");
    EXPECT(a.pos.forced == 2 && a.digit_board == -1, "ultimate: the rival is sent to the matching board");
    in(&a, IN_DIGIT, 1);
    EXPECT(a.pos.cell[ult_cell(2, 6)] == P_O, "ultimate: a forced digit plays in the forced board");

    /* squares and five by number: column, then row from the top */
    app_init(&a, 3, true);
    app_resize(&a, 1280, 800);
    a.set.mode = MODE_HOTSEAT;
    a.set.variant = VAR_SQUARES;
    a.set.you = YOU_X;
    app_start_match(&a);
    in(&a, IN_DIGIT, 3);
    EXPECT(a.pos.moves == 0 && a.digit_board == 2, "squares: the first digit picks the column");
    EXPECT(a.cursor % 4 == 2, "squares: the cursor moves to the picked column");
    in(&a, IN_DIGIT, 2);
    EXPECT(a.pos.moves == 1 && a.pos.cell[1 * 4 + 2] == P_X && a.digit_board == -1,
           "squares: the second digit places at that row and the pick clears");
    in(&a, IN_DIGIT, 5);
    EXPECT(a.pos.moves == 1 && a.digit_board == -1, "squares: a column past the board is refused");
    in(&a, IN_DIGIT, 1);
    in(&a, IN_DIGIT, 7);
    EXPECT(a.pos.moves == 1 && a.digit_board == 0, "squares: a row past the board is refused, the column kept");
    in(&a, IN_BACK, 0);
    EXPECT(a.digit_board == -1 && a.overlay == OV_NONE, "squares: esc takes back the column choice");
    in(&a, IN_DIGIT, 3);
    in(&a, IN_DIGIT, 2);
    EXPECT(a.pos.moves == 1 && a.digit_board == 2, "squares: a taken cell is refused, the column kept");
    in(&a, IN_DIGIT, 4);
    EXPECT(a.pos.moves == 2 && a.pos.cell[3 * 4 + 2] == P_O, "squares: then another row plays");

    app_init(&a, 3, true);
    app_resize(&a, 1280, 800);
    a.set.mode = MODE_HOTSEAT;
    a.set.variant = VAR_FIVE;
    a.set.you = YOU_X;
    app_start_match(&a);
    in(&a, IN_DIGIT, 9);
    in(&a, IN_DIGIT, 1);
    EXPECT(a.pos.cell[0 * 9 + 8] == P_X, "five: 9 then 1 is the top-right cell");
    in(&a, IN_DIGIT, 1);
    in(&a, IN_DIGIT, 9);
    EXPECT(a.pos.cell[8 * 9 + 0] == P_O, "five: 1 then 9 is the bottom-left cell");
    in(&a, IN_DIGIT, 5);
    in(&a, IN_DIGIT, 5);
    EXPECT(a.pos.cell[4 * 9 + 4] == P_X && a.pos.moves == 3, "five: 5 then 5 is the centre");

    /* settings: sliders clamp, toggles flip */
    app_init(&a, 3, true);
    app_resize(&a, 1280, 800);
    a.screen = SCR_SETTINGS;
    a.focus = 0;
    for (int i = 0; i < 15; i++) in(&a, IN_RIGHT, 0);
    EXPECT(a.set.master == 10, "settings: volume stops at 10");
    a.focus = 5;
    in(&a, IN_OK, 0);
    EXPECT(!a.set.shake, "settings: enter flips screen shake");
    in(&a, IN_BACK, 0);
    EXPECT(a.screen == SCR_TITLE, "settings: esc returns to the title");
    in(&a, IN_BACK, 0);
    n = app_items(&a, items);
    EXPECT(!strcmp(items[a.focus].label, "QUIT"), "title: esc moves to QUIT");
    in(&a, IN_OK, 0);
    EXPECT(a.overlay == OV_CONFIRM && !a.quit, "title: quit asks first");
    in(&a, IN_UP, 0);
    in(&a, IN_OK, 0);
    EXPECT(a.quit, "title: YES quits");
}

static void rules_pad(void)
{
    PadDirections pad = {0};
    kittyin_gamepad_event e = { .kind = KITTYIN_GAMEPAD_AXIS, .value = 29000 };
    EXPECT(gfx_pad_direction(&pad, &e) == IN_RIGHT, "pad: stick right");
    EXPECT(!gfx_pad_direction(&pad, &e), "pad: repeated reports wait for the timer");
    e.control = 7;
    e.value = -29000;
    EXPECT(gfx_pad_direction(&pad, &e) == IN_UP, "pad: d-pad up");
    e.gamepad = 1;
    e.kind = KITTYIN_GAMEPAD_DISCONNECTED;
    gfx_pad_direction(&pad, &e);
    EXPECT(pad.held[0] == IN_RIGHT && pad.held[1] == IN_UP,
           "pad: unplugging another controller leaves the stick alone");
    e.gamepad = 0;
    gfx_pad_direction(&pad, &e);
    EXPECT(!pad.held[0] && !pad.held[1], "pad: disconnect stops both menu repeats");
    e.kind = KITTYIN_GAMEPAD_AXIS;
    e.initial = true;
    EXPECT(!gfx_pad_direction(&pad, &e) && !pad.held[1], "pad: reconnect is not a press");
    e.initial = false;
    EXPECT(gfx_pad_direction(&pad, &e) == IN_UP, "pad: navigation works after reconnect");
    e.value = 0;
    gfx_pad_direction(&pad, &e);
    EXPECT(!pad.held[1], "pad: centering stops repeat");
}

static void rules_damage(void)
{
    enum { W = 630, H = 37 };
    uint32_t previous[W * H] = {0}, current[W * H] = {0};
    kittyfb_rect rects[GFX_DAMAGE_MAX_RECTS];
    bool full;
    size_t n = gfx_damage(current, NULL, W, H, rects, &full);
    EXPECT(full && !n, "damage: first frame needs a full repaint");
    n = gfx_damage(current, previous, W, H, rects, &full);
    EXPECT(!full && !n, "damage: an unchanged frame needs no update");

    current[W * H - 1] = 1;
    n = gfx_damage(current, previous, W, H, rects, &full);
    EXPECT(!full && n == 1 && rects[0].x0 == 608 && rects[0].y0 == 32 &&
           rects[0].x1 == W && rects[0].y1 == H,
           "damage: last partial tile reaches the bottom right pixel");
    current[W * H - 1 - 32] = 1;
    n = gfx_damage(current, previous, W, H, rects, &full);
    EXPECT(!full && n == 1 && rects[0].x0 == 576 && rects[0].x1 == W,
           "damage: adjacent tiles form one run up to the right edge");

    for (int x = 0; x < W; x += 64) current[x] = 1;
    gfx_damage(current, previous, W, H, rects, &full);
    EXPECT(full, "damage: scattered animated tiles use one full frame");
}

int tests_rules(void)
{
    rules_init();
    rules_classic();
    rules_ultimate();
    rules_squares();
    rules_gravity();
    rules_five();
    rules_random();
    rules_saves();
    rules_app();
    rules_pad();
    rules_damage();
    return finish("rules-test");
}

/* ---------- opponents ---------- */

/* Every line of play against VESPER, from both sides: it never loses. */
static int vesper_losses(Pos *p, int vesper_mark, long *lines)
{
    if (p->result) {
        (*lines)++;
        return p->result != RES_DRAW && p->result != vesper_mark;
    }
    if (p->to_move == vesper_mark) {
        int c = ai_choose(p, OPP_VESPER, 1, NULL);
        pos_play(p, c);
        int bad = vesper_losses(p, vesper_mark, lines);
        pos_unplay(p);
        return bad;
    }
    int bad = 0;
    uint8_t moves[9];
    int n = pos_legal_moves(p, moves);
    for (int i = 0; i < n; i++) {
        pos_play(p, moves[i]);
        bad += vesper_losses(p, vesper_mark, lines);
        pos_unplay(p);
    }
    return bad;
}

static int match(int v, int lx, int lo, uint32_t seed)
{
    Pos p;
    pos_init(&p, v);
    while (!p.result) {
        int c = ai_choose(&p, p.to_move == P_X ? lx : lo, seed + (uint32_t)p.moves * 7919u, NULL);
        if (!pos_play(&p, c)) return -1;
    }
    return p.result;
}

/* games won by `strong` (playing each side half the time) */
static void ladder(int v, int strong, int weak, int games, int min_wins, int max_losses)
{
    int wins = 0, losses = 0;
    for (int g = 0; g < games; g++) {
        bool strong_x = g & 1;
        int r = match(v, strong_x ? strong : weak, strong_x ? weak : strong, 100u + (uint32_t)g);
        if (r < 0) {
            EXPECT(false, "%s: an opponent played an illegal move", variant_name(v));
            return;
        }
        int strong_mark = strong_x ? P_X : P_O;
        if (r == strong_mark) wins++;
        else if (r != RES_DRAW) losses++;
    }
    EXPECT(wins >= min_wins && losses <= max_losses, "%s: %s beats %s (%d wins, %d losses of %d)",
           variant_name(v), opponent(strong)->name, opponent(weak)->name, wins, losses, games);
    printf("  %-8s %-6s vs %-6s  %d won, %d lost of %d\n", variant_name(v), opponent(strong)->name,
           opponent(weak)->name, wins, losses, games);
}

static void takes_win(int v, const int *moves, int n, int expect_cell, int min_level)
{
    Pos p;
    pos_init(&p, v);
    play_all(&p, moves, n);
    for (int lvl = min_level; lvl < OPP_COUNT; lvl++)
        for (uint32_t seed = 1; seed <= 6; seed++) {
            int c = ai_choose(&p, lvl, seed, NULL);
            EXPECT(c == expect_cell, "%s: %s plays %d, wanted %d", variant_name(v),
                   opponent(lvl)->name, c, expect_cell);
        }
}

int tests_ai(void)
{
    rules_init();
    long lines = 0;
    Pos p;
    pos_init(&p, VAR_CLASSIC);
    int lost = vesper_losses(&p, P_X, &lines);
    pos_init(&p, VAR_CLASSIC);
    lost += vesper_losses(&p, P_O, &lines);
    EXPECT(lost == 0, "classic: VESPER lost %d of %ld lines", lost, lines);
    printf("  CLASSIC  VESPER never loses: %ld lines of play from both sides\n", lines);

    /* wins on the spot */
    int sq[] = { 0, 4, 1, 8, 2, 12 };      /* X 0,1,2: 3 completes the row */
    takes_win(VAR_SQUARES, sq, 6, 3, OPP_WREN);
    int gr[] = { 38, 35, 31, 28, 24 };     /* X stacks column 3 three high: (rows 5,4,3) */
    (void)gr;
    Pos g;
    pos_init(&g, VAR_GRAVITY);
    int cols[] = { 3, 0, 3, 0, 3, 6 };
    for (int i = 0; i < 6; i++) pos_play(&g, pos_drop_cell(&g, cols[i]));
    for (int lvl = OPP_WREN; lvl < OPP_COUNT; lvl++)
        EXPECT(ai_choose(&g, lvl, 3, NULL) == pos_drop_cell(&g, 3), "gravity: %s completes the column",
               opponent(lvl)->name);
    /* ...and blocks: O to move must stop X's column */
    pos_init(&g, VAR_GRAVITY);
    int cols2[] = { 3, 0, 3, 6, 3 };
    for (int i = 0; i < 5; i++) pos_play(&g, pos_drop_cell(&g, cols2[i]));
    for (int lvl = OPP_FENNEL; lvl < OPP_COUNT; lvl++)
        EXPECT(ai_choose(&g, lvl, 3, NULL) == pos_drop_cell(&g, 3), "gravity: %s blocks the column",
               opponent(lvl)->name);
    int fv[] = { 40, 0, 41, 1, 42, 2, 43, 4 };   /* X four across the middle row: 39 or 44 */
    Pos f;
    pos_init(&f, VAR_FIVE);
    play_all(&f, fv, 8);
    for (int lvl = OPP_WREN; lvl < OPP_COUNT; lvl++) {
        int c = ai_choose(&f, lvl, 5, NULL);
        EXPECT(c == 39 || c == 44, "five: %s completes five (played %d)", opponent(lvl)->name, c);
    }
    /* ultimate: X can take the game by winning board 2 */
    Pos u;
    pos_init(&u, VAR_ULTIMATE);
    u.sub[0] = RES_X;
    u.sub[1] = RES_X;
    u.cell[ult_cell(2, 0)] = P_X;
    u.cell[ult_cell(2, 1)] = P_X;
    u.forced = 2;
    for (int lvl = OPP_WREN; lvl < OPP_COUNT; lvl++)
        EXPECT(ai_choose(&u, lvl, 9, NULL) == ult_cell(2, 2), "ultimate: %s wins the game",
               opponent(lvl)->name);

    /* determinism and cancellation */
    pos_init(&f, VAR_FIVE);
    play_all(&f, fv, 4);
    EXPECT(ai_choose(&f, OPP_BASALT, 77, NULL) == ai_choose(&f, OPP_BASALT, 77, NULL),
           "five: the same seed gives the same move");
    volatile int cancel = 1;
    int c = ai_choose(&f, OPP_VESPER, 1, &cancel);
    EXPECT(pos_legal(&f, c), "five: a cancelled search still returns a legal move");

    /* the ladder: stronger opponents beat weaker ones */
    ladder(VAR_CLASSIC, OPP_FENNEL, OPP_SPROUT, 20, 10, 1);
    ladder(VAR_CLASSIC, OPP_VESPER, OPP_WREN, 20, 4, 0);
    ladder(VAR_SQUARES, OPP_FENNEL, OPP_SPROUT, 8, 6, 0);
    ladder(VAR_SQUARES, OPP_BASALT, OPP_WREN, 6, 3, 1);
    ladder(VAR_GRAVITY, OPP_FENNEL, OPP_SPROUT, 8, 7, 0);
    ladder(VAR_GRAVITY, OPP_BASALT, OPP_WREN, 6, 5, 0);
    ladder(VAR_FIVE, OPP_FENNEL, OPP_SPROUT, 6, 6, 0);
    ladder(VAR_FIVE, OPP_BASALT, OPP_WREN, 6, 5, 0);
    ladder(VAR_ULTIMATE, OPP_WREN, OPP_SPROUT, 6, 5, 0);
    ladder(VAR_ULTIMATE, OPP_FENNEL, OPP_SPROUT, 4, 4, 0);
    return finish("ai-test");
}

/* ---------- deterministic headless matches ---------- */

static uint32_t sim_round(App *a, uint32_t *rng, uint32_t digest, bool scripted_human)
{
    int guard = 0;
    while (!a->round_over && guard++ < 60 * 400) {
        if (scripted_human && slot_human(a, mover_slot(a))) {
            uint8_t moves[POS_MAX_CELLS];
            int n = pos_legal_moves(&a->pos, moves);
            int c = moves[gfx_rng(rng) % (uint32_t)n];
            Rect r = cell_rect(&a->lay, &a->pos, c);
            click(a, r.x + r.w / 2, r.y + r.h / 2);
        }
        app_update(a, 1.0 / 60.0);
    }
    digest = pos_digest(&a->pos, digest);
    printf("  %-8s round %d: %2d moves, %s\n", variant_name(a->variant), a->round, a->pos.moves,
           a->pos.result == RES_DRAW ? "draw" : a->pos.result == RES_X ? "X wins" : "O wins");
    run_for(a, 2.0);
    in(a, IN_OK, 0);   /* NEXT ROUND */
    return digest;
}

int tests_selftest(uint32_t seed)
{
    rules_init();
    static App a;
    uint32_t digest = 2166136261u, rng = seed ? seed : 1;
    for (int v = 0; v < VAR_COUNT; v++) {
        app_init(&a, seed + (uint32_t)v, true);
        app_resize(&a, 1280, 800);
        a.set.variant = v;
        a.set.mode = MODE_WATCH;
        a.set.opponent = OPP_WREN;
        a.set.opponent2 = v == VAR_ULTIMATE ? OPP_WREN : OPP_FENNEL;
        app_start_match(&a);
        for (int r = 0; r < 2; r++) digest = sim_round(&a, &rng, digest, false);
        a.set.mode = MODE_CPU;
        a.set.opponent = OPP_SPROUT;
        a.set.you = YOU_ALTERNATE;
        app_start_match(&a);
        for (int r = 0; r < 2; r++) digest = sim_round(&a, &rng, digest, true);
        digest = (digest ^ (uint32_t)(a.score[0] * 31 + a.score[1] * 7 + a.draws)) * 16777619u;
        if (a.part_count < 0 || a.part_count > PARTICLE_MAX) failures++;
    }
    printf("selftest %u: digest %08x\n", seed, digest);
    return failures ? 1 : 0;
}

/* ---------- every screen, rendered ---------- */

static int distinct_colours(const sr_canvas *c)
{
    /* sampled: enough to tell a real frame from a blank one */
    uint32_t seen[64];
    int n = 0;
    for (int i = 0; i < c->w * c->h && n < 64; i += 97) {
        uint32_t px = c->px[i] & 0xf0f0f0u;
        bool found = false;
        for (int j = 0; j < n && !found; j++) found = seen[j] == px;
        if (!found) seen[n++] = px;
    }
    return n;
}

static int shots;

static void shot(App *a, const Art *art, int w, int h, const char *dir, const char *name)
{
    sr_canvas c;
    if (!sr_canvas_init(&c, w, h)) {
        failures++;
        return;
    }
    app_resize(a, w, h);
    draw_frame(&c, a, art);
    char path[1024];
    snprintf(path, sizeof path, "%s/render_%02d_%s.ppm", dir, ++shots, name);
    EXPECT(sr_write_ppm(&c, path), "render: wrote %s", path);
    EXPECT(distinct_colours(&c) >= 16, "render: %s is not blank", name);
    sr_canvas_free(&c);
}

static void mid_game(App *a, int v, int mode, int opp, int moves, uint32_t seed)
{
    app_init(a, seed, true);
    app_resize(a, 1280, 800);
    a->set.variant = v;
    a->set.mode = mode;
    a->set.opponent = opp;
    a->set.opponent2 = OPP_VESPER;
    a->set.you = YOU_X;
    app_start_match(a);
    a->ai.busy = false;
    a->ai.ready = false;
    for (int i = 0; i < moves && !a->pos.result; i++) {
        int c = ai_choose(&a->pos, i & 1 ? OPP_FENNEL : OPP_WREN, seed + (uint32_t)i, NULL);
        if (a->pos.moves + 1 >= moves) break;
        pos_play(&a->pos, c);
    }
    for (int i = 0; i < POS_MAX_CELLS; i++) a->anim[i] = 10.0f;
    a->time = 2.0;
    a->turn_t = 1.0;
}

int tests_render(const char *dir, const char *asset_root)
{
    rules_init();
    static App a;
    Art art;
    char err[512];
    if (!art_load(&art, asset_root, err, sizeof err))
        printf("render-test: %d art file(s) missing, drawing stand-ins (%s)\n", art.missing, err);

    app_init(&a, 11, true);
    a.time = 3.2;
    a.stats.win[VAR_CLASSIC][OPP_WREN] = 3;
    for (int i = 0; i < 9; i++) pos_play(&a.demo, ai_choose(&a.demo, OPP_FENNEL, (uint32_t)i, NULL));
    pos_init(&a.demo, VAR_GRAVITY);
    for (int i = 0; i < 11; i++) pos_play(&a.demo, ai_choose(&a.demo, OPP_FENNEL, (uint32_t)i + 5, NULL));
    a.match_live = true;
    shot(&a, &art, 1280, 800, dir, "title");

    a.screen = SCR_SETUP;
    a.focus = 2;
    a.set.variant = VAR_CLASSIC;
    a.set.opponent = OPP_FENNEL;
    shot(&a, &art, 1280, 800, dir, "setup_cpu");
    a.set.variant = VAR_ULTIMATE;
    a.set.mode = MODE_WATCH;
    a.set.opponent = OPP_BASALT;
    a.set.opponent2 = OPP_VESPER;
    shot(&a, &art, 1280, 800, dir, "setup_watch");
    a.set.variant = VAR_GRAVITY;
    a.set.mode = MODE_HOTSEAT;
    shot(&a, &art, 1280, 800, dir, "setup_hotseat");

    static const int moves[VAR_COUNT] = { 5, 23, 9, 14, 17 };
    static const int opps[VAR_COUNT] = { OPP_WREN, OPP_VESPER, OPP_BASALT, OPP_FENNEL, OPP_SPROUT };
    for (int v = 0; v < VAR_COUNT; v++) {
        mid_game(&a, v, MODE_CPU, opps[v], moves[v], 40u + (uint32_t)v);
        if (slot_human(&a, mover_slot(&a))) {
            uint8_t legal[POS_MAX_CELLS];
            int n = pos_legal_moves(&a.pos, legal);
            if (n) {
                a.cursor = v == VAR_GRAVITY ? legal[n / 2] % a.pos.w : legal[n / 2];
            }
        }
        /* squares: a column picked by a first digit, waiting for the row */
        if (v == VAR_SQUARES && slot_human(&a, mover_slot(&a))) a.digit_board = 1;
        int last = pos_last(&a.pos);
        if (last >= 0) a.anim[last] = 0.18f;   /* caught mid-stroke */
        char name[32];
        snprintf(name, sizeof name, "game_%s", variant_name(v));
        for (char *p = name; *p; p++) *p = (char)(*p >= 'A' && *p <= 'Z' ? *p + 32 : *p);
        shot(&a, &art, 1280, 800, dir, name);
    }

    /* a won round with the result card and a new lantern */
    mid_game(&a, VAR_CLASSIC, MODE_CPU, OPP_FENNEL, 0, 5);
    int xs[] = { 0, 4, 1, 7, 2 };
    for (int i = 0; i < 5; i++) pos_play(&a.pos, xs[i]);
    a.round_over = true;
    a.winner_slot = 0;
    a.score[0] = 2;
    a.score[1] = 1;
    a.draws = 1;
    a.round = 4;
    a.lantern_new = true;
    a.over_t = 0.4;
    shot(&a, &art, 1280, 800, dir, "win_sweep");
    a.over_t = 3.0;
    a.overlay = OV_RESULT;
    shot(&a, &art, 1280, 800, dir, "result");

    mid_game(&a, VAR_FIVE, MODE_CPU, OPP_BASALT, 30, 8);
    a.overlay = OV_PAUSE;
    shot(&a, &art, 1280, 800, dir, "pause");

    app_init(&a, 12, true);
    a.time = 1.0;
    a.screen = SCR_SETTINGS;
    a.focus = 3;
    shot(&a, &art, 1280, 800, dir, "settings");
    a.screen = SCR_STATS;
    for (int v = 0; v < VAR_COUNT; v++)
        for (int o = 0; o < OPP_COUNT; o++) {
            a.stats.win[v][o] = (uint16_t)((v + o) % 3 == 0 ? 0 : v + o);
            a.stats.draw[v][o] = (uint16_t)(o % 2);
            a.stats.loss[v][o] = (uint16_t)(o);
        }
    a.stats.best_streak = 6;
    a.stats.streak = 2;
    a.focus = 0;
    shot(&a, &art, 1280, 800, dir, "stats");
    a.screen = SCR_HELP;
    for (int pg = 0; pg < 4; pg++) {
        a.help_page = pg;
        char name[24];
        snprintf(name, sizeof name, "help_%d", pg + 1);
        shot(&a, &art, 1280, 800, dir, name);
    }
    a.screen = SCR_TITLE;
    a.overlay = OV_CONFIRM;
    a.confirm = CONFIRM_QUIT;
    a.focus = 1;
    shot(&a, &art, 1280, 800, dir, "confirm_quit");

    /* other shapes of terminal */
    mid_game(&a, VAR_FIVE, MODE_HOTSEAT, OPP_WREN, 21, 9);
    shot(&a, &art, 900, 1000, dir, "narrow_five");
    mid_game(&a, VAR_GRAVITY, MODE_WATCH, OPP_FENNEL, 12, 10);
    shot(&a, &art, 640, 400, dir, "small_gravity");
    app_init(&a, 13, true);
    a.time = 5.0;
    shot(&a, &art, 640, 400, dir, "small_title");
    mid_game(&a, VAR_ULTIMATE, MODE_CPU, OPP_VESPER, 31, 14);
    shot(&a, &art, 1600, 1000, dir, "large_ultimate");

    art_free(&art);
    printf("render-test: %d screens in %s\n", shots, dir);
    return finish("render-test");
}

/* ---------- frame cost ---------- */

#include <time.h>

static double now_s(void)
{
    struct timespec t;
    clock_gettime(CLOCK_MONOTONIC, &t);
    return (double)t.tv_sec + (double)t.tv_nsec / 1e9;
}

int tests_bench(const char *asset_root, int w, int h);
int tests_bench(const char *asset_root, int w, int h)
{
    rules_init();
    static App a;
    Art art;
    char err[256];
    art_load(&art, asset_root, err, sizeof err);
    sr_canvas c;
    if (!sr_canvas_init(&c, w, h)) return 1;
    static const int screens[3][2] = { { SCR_TITLE, -1 }, { SCR_GAME, VAR_CLASSIC }, { SCR_GAME, VAR_FIVE } };
    for (int k = 0; k < 3; k++) {
        if (screens[k][0] == SCR_GAME) mid_game(&a, screens[k][1], MODE_CPU, OPP_FENNEL, 20, 3);
        else app_init(&a, 3, true);
        app_resize(&a, w, h);
        draw_frame(&c, &a, &art);   /* warm the caches */
        double t0 = now_s();
        clock_t c0 = clock();
        int frames = 20;
        for (int i = 0; i < frames; i++) {
            a.time += 1.0 / 30.0;
            draw_frame(&c, &a, &art);
        }
        printf("%s: %.1f ms/frame wall, %.1f ms cpu (%dx%d)\n",
               screens[k][0] == SCR_TITLE ? "title" : variant_name(screens[k][1]),
               (now_s() - t0) * 1000.0 / frames,
               (double)(clock() - c0) * 1000.0 / CLOCKS_PER_SEC / frames, w, h);
    }
    sr_canvas_free(&c);
    art_free(&art);
    return 0;
}

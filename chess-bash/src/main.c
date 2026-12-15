#include "chess_bash.h"
#include "kitty_input.h"
#include <errno.h>
#include <limits.h>
#include <math.h>
#include <signal.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>
#include <time.h>
#include <unistd.h>

static void on_signal(int sig)
{
    (void)sig;
    term_emergency_restore();
    _exit(1);
}

/* ---------- asset root resolution ----------
 * Assets are found relative to the executable (repo checkout or installed
 * under PREFIX/share/chess-bash), overridable with CHESS_BASH_ASSETS. */
static char asset_root[512] = "assets";

void asset_paths_init(void)
{
    const char *env = getenv("CHESS_BASH_ASSETS");
    if (env && *env) {
        snprintf(asset_root, sizeof asset_root, "%s", env);
        return;
    }
    char exe[400];
    ssize_t n = readlink("/proc/self/exe", exe, sizeof exe - 1);
    if (n <= 0) return;
    exe[n] = '\0';
    char *slash = strrchr(exe, '/');
    if (!slash) return;
    *slash = '\0';
    char cand[512];
    snprintf(cand, sizeof cand, "%s/assets", exe);
    if (access(cand, F_OK) == 0) {
        snprintf(asset_root, sizeof asset_root, "%s", cand);
        return;
    }
    snprintf(cand, sizeof cand, "%s/../share/chess-bash/assets", exe);
    if (access(cand, F_OK) == 0)
        snprintf(asset_root, sizeof asset_root, "%s", cand);
}

const char *asset_path(const char *rel)
{
    static char bufs[4][768];
    static int bi;
    bi = (bi + 1) & 3;
    snprintf(bufs[bi], sizeof bufs[bi], "%s/%s", asset_root, rel);
    return bufs[bi];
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

/* Game time follows the clock rather than the frame count, so a frame that
 * takes longer than its slot does not slow the animations, the intro or the
 * confirmation timers.  A long stall is dropped instead of being replayed. */
enum { MAX_CATCHUP_TICKS = 8 };

static int ticks_due(double elapsed_ms, double *carry_ms)
{
    const double tick_ms = 1000.0 * TICK_DT;
    if (elapsed_ms > 0) *carry_ms += elapsed_ms;
    int due = (int)(*carry_ms / tick_ms);
    if (due > MAX_CATCHUP_TICKS) {
        *carry_ms = 0;
        return MAX_CATCHUP_TICKS;
    }
    *carry_ms -= due * tick_ms;
    return due;
}

static char render_output_dir[768] = ".";
static bool render_output_ready;

static bool ensure_one_directory(const char *path)
{
    if (mkdir(path, 0777) == 0) return true;
    if (errno != EEXIST) return false;
    struct stat st;
    return stat(path, &st) == 0 && S_ISDIR(st.st_mode);
}

static bool render_output_init(void)
{
    if (render_output_ready) return true;
    const char *env = getenv("CHESS_BASH_RENDER_DIR");
    const char *dir = env && *env ? env : ".";
    size_t len = strlen(dir);
    if (len >= sizeof render_output_dir) {
        fprintf(stderr, "render-test: CHESS_BASH_RENDER_DIR is too long\n");
        return false;
    }
    memcpy(render_output_dir, dir, len + 1);
    while (len > 1 && render_output_dir[len - 1] == '/')
        render_output_dir[--len] = '\0';

    char tmp[sizeof render_output_dir];
    memcpy(tmp, render_output_dir, len + 1);
    for (char *p = tmp + 1; *p; p++) {
        if (*p != '/') continue;
        *p = '\0';
        if (!ensure_one_directory(tmp)) {
            fprintf(stderr, "render-test: cannot create output directory %s: %s\n",
                    tmp, strerror(errno));
            return false;
        }
        *p = '/';
    }
    if (!ensure_one_directory(tmp)) {
        fprintf(stderr, "render-test: cannot create output directory %s: %s\n",
                tmp, strerror(errno));
        return false;
    }
    render_output_ready = true;
    return true;
}

static int render_dumped;

static bool dump_render(const char *name)
{
    if (!render_output_init()) return false;
    render_dumped++;
    char path[1024];
    int n = snprintf(path, sizeof path, "%s/%s", render_output_dir, name);
    if (n < 0 || (size_t)n >= sizeof path) {
        fprintf(stderr, "render-test: output path is too long for %s\n", name);
        return false;
    }
    if (!render_dump_ppm(path)) {
        fprintf(stderr, "render-test: failed to write %s: %s\n",
                path, strerror(errno));
        return false;
    }
    return true;
}

static bool kings_present(void)
{
    return game_king_square(SIDE_WHITE) >= 0 && game_king_square(SIDE_BLACK) >= 0;
}

static int selftest(unsigned seed, int plies)
{
    if (plies <= 0) plies = 160;
    game_init(1000, 640, seed);
    game_start(MODE_HUMAN_HUMAN);
    for (int i = 0; i < plies && G.state != GS_GAMEOVER; i++) {
        game_generate_legal();
        if (G.legal_count <= 0) break;
        int idx = (int)((seed * 33u + (unsigned)i * 17u) % (unsigned)G.legal_count);
        char uci[8];
        game_move_to_uci(G.legal[idx], uci);
        if (!game_apply_uci_move(uci)) {
            printf("FAIL: rejected legal move %s at ply %d\n", uci, i);
            game_shutdown();
            return 1;
        }
        int guard = 0;
        while (G.state == GS_ANIMATING && guard++ < 400)
            game_tick();
        if (G.state == GS_ANIMATING) {
            printf("FAIL: animation for %s never finished\n", uci);
            game_shutdown();
            return 1;
        }
        if (!kings_present()) {
            printf("FAIL: missing king after %s at ply %d\n", uci, i);
            game_shutdown();
            return 1;
        }
    }
    printf("PASS: seed=%u plies=%d final_state=%d history_len=%zu legal=%d\n",
           seed, plies, G.state, strlen(G.uci_history), G.legal_count);
    game_shutdown();
    return 0;
}

static void anim_run_until(float t)
{
    int guard = 0;
    while (G.state == GS_ANIMATING && G.anim.t < t && guard++ < 500)
        game_tick();
}

static void anim_run_out(void)
{
    int guard = 0;
    while (G.state == GS_ANIMATING && guard++ < 500)
        game_tick();
}

static bool test_apply_moves(const char *moves)
{
    char buf[4096];
    snprintf(buf, sizeof buf, "%s", moves);
    for (char *tok = strtok(buf, " "); tok; tok = strtok(NULL, " ")) {
        if (!game_apply_uci_move(tok)) return false;
        anim_run_out();
    }
    return true;
}

static int perft_test(void)
{
    static const struct {
        const char *name;
        const char *fen;
        int depth;
        uint64_t expected;
    } cases[] = {
        {
            "start position",
            "rnbqkbnr/pppppppp/8/8/8/8/PPPPPPPP/RNBQKBNR w KQkq - 0 1",
            4, 197281,
        },
        {
            "Kiwipete",
            "r3k2r/p1ppqpb1/bn2pnp1/3PN3/1p2P3/2N2Q1p/PPPBBPPP/R3K2R w KQkq - 0 1",
            3, 97862,
        },
    };

    int failures = 0;
    game_init(1000, 640, 123);
    game_start(MODE_HUMAN_HUMAN);
    for (size_t i = 0; i < sizeof cases / sizeof cases[0]; i++) {
        if (!game_load_fen(cases[i].fen)) {
            printf("FAIL: perft %s FEN rejected\n", cases[i].name);
            failures++;
            continue;
        }
        uint64_t nodes = game_perft(cases[i].depth);
        if (nodes != cases[i].expected) {
            printf("FAIL: perft %s depth %d = %llu, expected %llu\n",
                   cases[i].name, cases[i].depth,
                   (unsigned long long)nodes,
                   (unsigned long long)cases[i].expected);
            failures++;
        } else {
            printf("PASS: perft %s depth %d = %llu\n",
                   cases[i].name, cases[i].depth,
                   (unsigned long long)nodes);
        }
    }
    game_shutdown();
    if (failures)
        printf("perft-test: %d failure%s\n", failures, failures == 1 ? "" : "s");
    return failures ? 1 : 0;
}

static int perft_run(int depth, const char *fen)
{
    if (depth < 0 || depth > 8) {
        fprintf(stderr, "perft: depth must be between 0 and 8\n");
        return 2;
    }
    game_init(1000, 640, 1);
    game_start(MODE_HUMAN_HUMAN);
    if (fen && !game_load_fen(fen)) {
        fprintf(stderr, "perft: invalid FEN\n");
        game_shutdown();
        return 2;
    }
    uint64_t nodes = game_perft(depth);
    printf("perft depth=%d nodes=%llu\n", depth, (unsigned long long)nodes);
    game_shutdown();
    return 0;
}

static int rules_test(void)
{
    int failures = 0;
    game_init(1000, 640, 123);
    game_start(MODE_HUMAN_HUMAN);

#define EXPECT(cond, label) do { \
    if (!(cond)) { printf("FAIL: %s\n", label); failures++; } \
} while (0)

    EXPECT(G.engines[0].in_fd == -1 && G.engines[0].out_fd == -1 &&
           G.engines[1].in_fd == -1 && G.engines[1].out_fd == -1,
           "unused engine descriptors are safely initialized");
    EXPECT(!game_apply_uci_move("z9z1"), "malformed UCI is rejected");
    EXPECT(!game_apply_uci_move("e2e4queen"), "overlong UCI is rejected");
    EXPECT(!game_apply_uci_move("e2e4q"),
           "promotion suffix on an ordinary move is rejected");

    const char *promotion_run =
        "a2a4 h7h5 a4a5 h5h4 a5a6 h4h3 a6b7 h3g2";
    EXPECT(test_apply_moves(promotion_run), "promotion setup is legal");
    EXPECT(!game_apply_uci_move("b7a8"), "UCI promotion requires a suffix");
    EXPECT(game_apply_uci_move("b7a8n"), "suffixed UCI promotion is accepted");
    anim_run_out();

    /* Castling rights alone are not enough when a rook is absent. */
    memset(G.board, '.', sizeof G.board);
    G.board[make_sq(4, 0)] = 'K';
    G.board[make_sq(4, 7)] = 'k';
    G.side = SIDE_WHITE;
    G.castle_wk = G.castle_wq = true;
    G.castle_bk = G.castle_bq = false;
    G.ep_square = -1;
    game_generate_legal();
    bool found_castle = false;
    for (int i = 0; i < G.legal_count; i++)
        if (G.legal[i].castle) found_castle = true;
    EXPECT(!found_castle, "castling requires the rook");

    G.board[make_sq(4, 7)] = '.';
    G.board[make_sq(4, 1)] = 'k';
    game_generate_legal();
    bool captures_king = false;
    for (int i = 0; i < G.legal_count; i++)
        if (G.legal[i].to == make_sq(4, 1)) captures_king = true;
    EXPECT(!captures_king, "a king is checked, never captured");

    /* A pinned pawn has no en-passant right for repetition identity. */
    game_start(MODE_HUMAN_HUMAN);
    const char *pinned_ep_repetition =
        "d2d4 e7e5 e2e3 e5d4 g1f3 g8f6 e3e4 g7g6 "
        "e4e5 f8g7 b2b3 e8g8 c2c3 f8e8 a2a3 d7d5 "
        "f3g1 f6h5 g1f3 h5f6 f3g1 f6h5 g1f3 h5f6";
    EXPECT(test_apply_moves(pinned_ep_repetition), "pinned-EP sequence is legal");
    EXPECT(G.state == GS_GAMEOVER && G.result_kind == RESULT_REPETITION,
           "pinned en-passant position repeats three times");

    /* Check feedback must clear as soon as the checked side answers it. */
    game_start(MODE_HUMAN_HUMAN);
    EXPECT(test_apply_moves("e2e4 d7d5 f1b5 c7c6"), "check-answer sequence is legal");
    EXPECT(G.check_flash <= 0 && G.check_sq < 0 && !game_side_in_check(G.side),
           "answered check clears its warning");

    /* A reversible 100th halfmove is adjudicated as a fifty-move draw. */
    bool loaded = game_load_fen("8/8/8/8/8/8/6R1/K6k w - - 99 50");
    EXPECT(loaded, "fifty-move fixture FEN loads");
    if (loaded) {
        EXPECT(game_apply_uci_move("g2g3"), "fifty-move fixture move is legal");
        anim_run_out();
        EXPECT(G.state == GS_GAMEOVER && G.result_kind == RESULT_FIFTY_MOVE,
               "100th quiet halfmove triggers fifty-move draw");
    }

    /* Qg6 leaves the cornered king with no legal square but not in check. */
    loaded = game_load_fen("7k/5K2/8/5Q2/8/8/8/8 w - - 0 1");
    EXPECT(loaded, "stalemate fixture FEN loads");
    if (loaded) {
        EXPECT(game_apply_uci_move("f5g6"), "stalemate fixture move is legal");
        anim_run_out();
        EXPECT(G.state == GS_GAMEOVER && G.result_kind == RESULT_STALEMATE,
               "move with no legal reply and no check is stalemate");
    }

    loaded = game_load_fen("7k/8/8/8/8/8/6B1/K7 w - - 0 1");
    EXPECT(loaded, "insufficient-material fixture FEN loads");
    if (loaded) {
        EXPECT(game_apply_uci_move("g2f3"),
               "insufficient-material fixture move is legal");
        anim_run_out();
        EXPECT(G.state == GS_GAMEOVER && G.result_kind == RESULT_MATERIAL,
               "king and bishop versus king is insufficient material");
    }

    loaded = game_load_fen("4k3/8/8/3pP3/8/8/8/4K3 w - d6 0 1");
    EXPECT(loaded, "en-passant fixture FEN loads");
    if (loaded) {
        EXPECT(game_apply_uci_move("e5d6"), "en-passant capture is legal");
        anim_run_out();
        EXPECT(G.board[make_sq(3, 5)] == 'P' &&
               G.board[make_sq(3, 4)] == '.' &&
               G.captured_count[SIDE_WHITE] == 1 &&
               G.captured[SIDE_WHITE][0] == 'p',
               "en-passant moves the pawn and removes the bypassed pawn");
    }

    EXPECT(!game_load_fen("4k3/8/8/8/8/8/3PP3/4K3 w - e3 0 1"),
           "an en-passant square behind the side to move is rejected");
    EXPECT(!game_load_fen("4k3/8/8/4P3/8/8/8/4K3 w - d6 0 1"),
           "an en-passant square with no pawn to capture is rejected");
    EXPECT(game_load_fen("4k3/8/8/8/3pP3/8/8/4K3 b - e3 0 1"),
           "a consistent en-passant square for Blue still loads");

    /* The black rook attacks f1 only: White may castle long, not through f1. */
    loaded = game_load_fen("r3k2r/8/8/8/8/8/5r2/R3K2R w KQkq - 0 1");
    EXPECT(loaded, "castling-through-check fixture FEN loads");
    if (loaded) {
        EXPECT(!game_apply_uci_move("e1g1"),
               "castling through an attacked transit square is rejected");
        EXPECT(game_apply_uci_move("e1c1"),
               "castling on the unattacked side remains legal");
        anim_run_out();
        EXPECT(G.board[make_sq(2, 0)] == 'K' &&
               G.board[make_sq(3, 0)] == 'R',
               "legal castling moves both king and rook");
    }

    /* Blue-side controls follow the rotated view, not absolute coordinates. */
    G.human_white = false;
    game_start(MODE_HUMAN_AI);
    EXPECT(test_apply_moves("e2e4"), "computer opening move is legal");
    int cursor_before = G.cursor;
    game_handle_key(KEY_LEFT);
    EXPECT(G.cursor == make_sq(sq_file(cursor_before) + 1, sq_rank(cursor_before)),
           "Blue-side cursor follows the rotated board");

    game_handle_key('n');
    EXPECT(G.state == GS_PLAYING && G.leave_arm > 0,
           "first N asks before abandoning a game");
    game_handle_key(KEY_RIGHT);
    EXPECT(G.state == GS_PLAYING && G.leave_arm <= 0,
           "another action cancels leave confirmation");
    game_handle_key('n');
    game_handle_key('n');
    EXPECT(G.state == GS_TITLE, "second N confirms leaving the game");

    G.human_white = true;

    /* Take-back replays the game to the mover's previous turn. */
    G.human_white = true;
    game_start(MODE_HUMAN_HUMAN);
    game_handle_key('u');
    EXPECT(G.ply_count == 0 && G.state == GS_PLAYING,
           "take-back with no moves played changes nothing");
    EXPECT(test_apply_moves("e2e4 d7d5 e4d5"), "take-back fixture moves are legal");
    game_handle_key('u');
    EXPECT(G.state == GS_PLAYING && G.ply_count == 2 && G.side == SIDE_WHITE &&
           G.board[make_sq(4, 3)] == 'P' && G.board[make_sq(3, 4)] == 'p' &&
           G.captured_count[SIDE_WHITE] == 0 &&
           !strcmp(G.uci_history, "e2e4 d7d5") && !strcmp(G.last_move, "d7d5"),
           "take-back restores the captured pawn, the tray and the history");
    game_handle_key(KEY_BACKSPACE);
    game_handle_key('u');
    EXPECT(G.ply_count == 0 && G.side == SIDE_WHITE && !G.uci_history[0] &&
           G.board[make_sq(4, 1)] == 'P' && G.board[make_sq(3, 6)] == 'p',
           "repeated take-back reaches the opening position");
    EXPECT(test_apply_moves("e2e4 a7a6 e4e5 d7d5 a2a3"),
           "en-passant take-back fixture is legal");
    game_handle_key('u');
    EXPECT(G.ep_square == make_sq(3, 5) && game_apply_uci_move("e5d6"),
           "take-back restores the en-passant right");
    anim_run_out();

    game_start(MODE_HUMAN_HUMAN);
    EXPECT(test_apply_moves("f2f3 e7e5 g2g4 d8h4"), "Fool's Mate is legal");
    EXPECT(G.state == GS_GAMEOVER && G.result_kind == RESULT_CHECKMATE,
           "Fool's Mate ends the game");
    for (int i = 0; i < 60; i++) game_tick();
    game_handle_key('v');
    EXPECT(G.state == GS_GAMEOVER && G.over_hidden,
           "V puts the result banner aside without leaving the game");
    game_handle_key('v');
    EXPECT(!G.over_hidden, "V brings the result banner back");
    game_handle_key('u');
    EXPECT(G.state == GS_PLAYING && G.side == SIDE_BLACK && G.ply_count == 3 &&
           G.result_kind == RESULT_NONE && G.board[make_sq(3, 7)] == 'q',
           "take-back undoes a checkmate");

    /* Against the computer, the reply goes back with the move before it. */
    game_start(MODE_HUMAN_AI);
    EXPECT(test_apply_moves("e2e4 e7e5 g1f3"), "computer-game fixture is legal");
    game_handle_key('u');
    EXPECT(G.ply_count == 2 && G.side == SIDE_WHITE && game_is_human_turn(),
           "take-back while the computer is to move returns the human's move");
    game_handle_key('u');
    EXPECT(G.ply_count == 0 && game_is_human_turn(),
           "take-back on the human's turn also returns the computer's reply");
    G.human_white = false;
    game_start(MODE_HUMAN_AI);
    EXPECT(test_apply_moves("e2e4"), "computer opening is legal");
    game_handle_key('u');
    EXPECT(G.ply_count == 1 && !game_can_take_back(),
           "the computer's opening move cannot be taken back by Blue");
    G.human_white = true;
    game_start(MODE_AI_AI);
    EXPECT(test_apply_moves("e2e4"), "computer-match fixture is legal");
    game_handle_key('u');
    EXPECT(G.ply_count == 1, "a computer match has no take-back");

    /* A resignation is final; a held key is not a second press. */
    game_start(MODE_HUMAN_HUMAN);
    EXPECT(test_apply_moves("e2e4"), "resign fixture is legal");
    game_handle_key('r');
    game_handle_key('r');
    for (int i = 0; i < 60; i++) game_tick();
    game_handle_key('u');
    EXPECT(G.state == GS_GAMEOVER && G.result_kind == RESULT_RESIGN,
           "a resignation cannot be taken back");
    EXPECT(!game_key_repeats('r') && !game_key_repeats('n') &&
           !game_key_repeats(KEY_ENTER) && !game_key_repeats('u') &&
           game_key_repeats(KEY_LEFT) && game_key_repeats('w'),
           "only navigation keys auto-repeat");

    /* Skipping a battle must not play every remaining cue at once. */
    G.fast_anim = false;
    game_start(MODE_HUMAN_HUMAN);
    EXPECT(test_apply_moves("e2e4 d7d5"), "skip fixture moves are legal");
    EXPECT(game_apply_uci_move("e4d5"), "skip fixture capture is legal");
    game_tick();
    unsigned cues_before = sound_request_count();
    game_handle_key('s');
    anim_run_out();
    EXPECT(G.state == GS_PLAYING && G.board[make_sq(3, 4)] == 'P',
           "a skipped battle still completes the capture");
    EXPECT(sound_request_count() - cues_before == 1,
           "a skipped battle plays one cue, not all of them together");

    /* Game time follows elapsed time, whatever the frame rate. */
    double carry = 0;
    EXPECT(ticks_due(1000.0 / 30.0 + 0.01, &carry) == 2,
           "an on-time 30 Hz frame advances two ticks");
    carry = 0;
    EXPECT(ticks_due(2000.0 / 30.0 + 0.01, &carry) == 4,
           "a frame that took twice as long advances twice as far");
    carry = 0;
    int ticked = 0;
    for (int i = 0; i < 90; i++)
        ticked += ticks_due(1000.0 / 90.0, &carry);
    EXPECT(ticked >= 59 && ticked <= 60,
           "short frames still add up to sixty ticks a second");
    carry = 0;
    EXPECT(ticks_due(5000.0, &carry) == MAX_CATCHUP_TICKS && carry == 0,
           "a long stall is dropped, not replayed");
    game_shutdown();
#undef EXPECT
    if (failures) {
        printf("rules-test: %d failure%s\n", failures, failures == 1 ? "" : "s");
        return 1;
    }
    printf("PASS: rules, adjudication, feedback, confirmation, and Blue-side view\n");
    return 0;
}

static int render_test(unsigned seed)
{
    bool ok = false;
    char asset_error[256];
    game_init(1000, 640, seed);
    render_init(G.W, G.H);
    if (!render_output_init()) goto done;
    if (!render_validate_assets(asset_error, sizeof asset_error)) {
        fprintf(stderr, "render-test: %s\n", asset_error);
        goto done;
    }

#define DUMP_RENDER(name) do { if (!dump_render(name)) goto done; } while (0)
#define APPLY_RENDER_MOVE(uci) do { \
    if (!game_apply_uci_move(uci)) { \
        fprintf(stderr, "render-test: expected legal move %s was rejected\n", uci); \
        goto done; \
    } \
} while (0)

    G.state = GS_INTRO;
    G.intro_t = 3.1f;
    G.fade_t = 0;
    render_frame();
    DUMP_RENDER("render_intro.ppm");

    game_reset_to_title();
    G.title_t = 1.4f;
    G.fade_t = 0;
    render_frame();
    DUMP_RENDER("render_title.ppm");

    game_start(MODE_HUMAN_HUMAN);
    G.fade_t = 0;
    render_frame();
    DUMP_RENDER("render_board.ppm");

    /* Every theme must load and frame the centered software board cleanly. */
    for (int theme = 0; theme < BOARD_THEME_COUNT; theme++) {
        G.board_theme = theme;
        render_set_theme(theme);
        render_frame();
        char path[64];
        snprintf(path, sizeof path, "render_theme_%d.ppm", theme);
        DUMP_RENDER(path);
    }
    G.board_theme = 0;
    render_set_theme(0);

    game_handle_key(KEY_ENTER);   /* e2 selected: distinct move/capture cues */
    G.fade_t = 0;
    render_frame();
    DUMP_RENDER("render_selected.ppm");

    G.W = 640;
    G.H = 414;                    /* typical 80x24 terminal geometry */
    render_resize(G.W, G.H);
    game_handle_key('n');         /* confirmation must remain visible compact */
    G.fade_t = 0;
    render_frame();
    DUMP_RENDER("render_compact.ppm");
    game_handle_key(KEY_ESC);
    G.W = 1000;
    G.H = 640;
    render_resize(G.W, G.H);

    APPLY_RENDER_MOVE("e2e4");
    anim_run_until(0.55f);
    G.fade_t = 0;
    render_frame();
    DUMP_RENDER("render_move.ppm");
    anim_run_out();

    APPLY_RENDER_MOVE("d7d5");
    anim_run_out();
    G.cursor = make_sq(4, 3);
    game_handle_key(KEY_ENTER);
    G.fade_t = 0;
    render_frame();
    DUMP_RENDER("render_capture_target.ppm");
    game_handle_key(KEY_ESC);
    APPLY_RENDER_MOVE("e4d5");
    anim_run_until(0.40f);
    G.fade_t = 0;
    render_frame();
    DUMP_RENDER("render_battle_windup.ppm");
    anim_run_until(0.52f);
    G.fade_t = 0;
    render_frame();
    DUMP_RENDER("render_battle_strike.ppm");
    anim_run_until(0.70f);
    G.fade_t = 0;
    render_frame();
    DUMP_RENDER("render_battle_fall.ppm");
    anim_run_out();

    /* castling: king and rook both animate */
    APPLY_RENDER_MOVE("g8f6");
    anim_run_out();
    APPLY_RENDER_MOVE("g1f3");
    anim_run_out();
    APPLY_RENDER_MOVE("g7g6");
    anim_run_out();
    APPLY_RENDER_MOVE("f1e2");
    anim_run_out();
    APPLY_RENDER_MOVE("f8g7");
    anim_run_out();
    APPLY_RENDER_MOVE("e1g1");
    anim_run_until(0.62f);
    G.fade_t = 0;
    render_frame();
    DUMP_RENDER("render_castle.ppm");
    anim_run_out();

    /* promotion chooser on a hand-built position */
    memset(G.board, '.', sizeof G.board);
    G.board[make_sq(4, 0)] = 'K';
    G.board[make_sq(4, 7)] = 'k';
    G.board[make_sq(0, 6)] = 'P';
    G.castle_wk = G.castle_wq = G.castle_bk = G.castle_bq = false;
    G.ep_square = -1;
    G.side = SIDE_WHITE;
    G.state = GS_PLAYING;
    G.anim.active = false;
    game_generate_legal();
    if (!game_apply_human_target(make_sq(0, 6), make_sq(0, 7))) {
        fprintf(stderr, "render-test: promotion chooser move was rejected\n");
        goto done;
    }
    G.fade_t = 0;
    render_frame();
    DUMP_RENDER("render_promo.ppm");
    game_handle_key(KEY_ENTER);
    anim_run_until(0.95f);
    G.fade_t = 0;
    render_frame();
    DUMP_RENDER("render_promo_sparkle.ppm");
    anim_run_out();

    /* a Blue human gets a rotated board with their army nearest them */
    G.human_white = false;
    game_start(MODE_HUMAN_AI);
    APPLY_RENDER_MOVE("e2e4");
    anim_run_out();
    G.fade_t = 0;
    render_frame();
    DUMP_RENDER("render_blue_side.ppm");
    G.human_white = true;

    /* captured trays with a midgame's worth of prisoners at 1000x640 */
    game_start(MODE_HUMAN_HUMAN);
    memcpy(G.captured[SIDE_WHITE], "ppppnbrq", 8);
    G.captured_count[SIDE_WHITE] = 8;
    memcpy(G.captured[SIDE_BLACK], "PPPNBR", 6);
    G.captured_count[SIDE_BLACK] = 6;
    G.fade_t = 0;
    render_frame();
    DUMP_RENDER("render_trays.ppm");

    /* fool's mate for the finale */
    game_start(MODE_HUMAN_HUMAN);
    const char *fools[] = { "f2f3", "e7e5", "g2g4", "d8h4" };
    for (int i = 0; i < 4; i++) {
        APPLY_RENDER_MOVE(fools[i]);
        anim_run_out();
    }
    if (G.state != GS_GAMEOVER || G.result_kind != RESULT_CHECKMATE) {
        fprintf(stderr, "render-test: Fool's Mate did not reach checkmate\n");
        goto done;
    }
    for (int i = 0; i < 70; i++)
        game_tick();
    G.fade_t = 0;
    render_frame();
    DUMP_RENDER("render_gameover.ppm");

    /* the menu pages */
    game_reset_to_title();
    G.title_t = 2.0f;
    static const struct { int page; const char *name; } pages[] = {
        { PAGE_SETUP, "render_page_setup.ppm" },
        { PAGE_CAMPAIGN, "render_page_campaign.ppm" },
        { PAGE_PUZZLES, "render_page_puzzles.ppm" },
        { PAGE_RECORDS, "render_page_records.ppm" },
    };
    G.profile.campaign_unlocked = 3;
    G.profile.campaign_cleared = 3;
    G.profile.puzzles_solved = 5;
    G.profile.wins = 9;
    G.profile.losses = 4;
    G.profile.draws = 2;
    G.profile.level_wins[0] = 5;
    G.profile.level_wins[2] = 4;
    G.profile.best_streak = 5;
    for (size_t i = 0; i < sizeof pages / sizeof pages[0]; i++) {
        G.page = pages[i].page;
        G.page_row[PAGE_CAMPAIGN] = 2;
        G.fade_t = 0;
        render_frame();
        DUMP_RENDER(pages[i].name);
    }
    G.page = PAGE_MAIN;
    G.overlay = OV_SETTINGS;
    G.overlay_row = 1;
    G.fade_t = 0;
    render_frame();
    DUMP_RENDER("render_settings.ppm");
    G.overlay = OV_HELP;
    G.help_page = 0;
    G.fade_t = 0;
    render_frame();
    DUMP_RENDER("render_help.ppm");
    G.overlay = OV_NONE;

    /* a campaign battle under a clock, paused */
    game_start_campaign(2);
    G.clock_kind = 3;
    for (int i = 0; i < 3; i++) game_tick();
    G.overlay = OV_PAUSE;
    G.overlay_row = 0;
    G.fade_t = 0;
    render_frame();
    DUMP_RENDER("render_pause.ppm");
    G.overlay = OV_NONE;
    G.fade_t = 0;
    render_frame();
    DUMP_RENDER("render_campaign_board.ppm");

    /* a blitz game: clocks, captures and the move list in a wide window */
    G.W = 1280;
    G.H = 760;
    render_resize(G.W, G.H);
    G.clock_kind = 2;
    game_start(MODE_HUMAN_HUMAN);
    {
        const char *line[] = { "e2e4", "d7d5", "e4d5", "d8d5", "b1c3", "d5a5", "d2d4",
                               "c7c6", "g1f3", "c8g4", "f1e2", "e7e6", "e1g1" };
        for (size_t i = 0; i < sizeof line / sizeof line[0]; i++) {
            APPLY_RENDER_MOVE(line[i]);
            anim_run_out();
        }
    }
    G.clock[0] = 97.0f;
    G.clock[1] = 8.4f;
    G.clock_running = true;
    G.fade_t = 0;
    G.toast_t = 0;
    render_frame();
    DUMP_RENDER("render_blitz_wide.ppm");
    G.clock_kind = 0;
    G.W = 1000;
    G.H = 640;
    render_resize(G.W, G.H);

    /* a puzzle with the council's hint arrow showing */
    game_start_puzzle(0);
    G.hint_from = make_sq(0, 0);
    G.hint_to = make_sq(0, 7);
    G.hint_t = 1.0f;
    G.fade_t = 0;
    render_frame();
    DUMP_RENDER("render_puzzle_hint.ppm");

    /* the same screens squeezed into an 80x24 terminal */
    G.W = 640;
    G.H = 414;
    render_resize(G.W, G.H);
    G.fade_t = 0;
    render_frame();
    DUMP_RENDER("render_compact_puzzle.ppm");
    game_reset_to_title();
    G.fade_t = 0;
    render_frame();
    DUMP_RENDER("render_compact_title.ppm");
    G.page = PAGE_CAMPAIGN;
    G.fade_t = 0;
    render_frame();
    DUMP_RENDER("render_compact_campaign.ppm");
    G.W = 1000;
    G.H = 640;
    render_resize(G.W, G.H);

    ok = true;

done:
    render_shutdown();
    game_shutdown();
    if (ok)
        printf("wrote %d render-test PPMs to %s\n", render_dumped, render_output_dir);
#undef APPLY_RENDER_MOVE
#undef DUMP_RENDER
    return ok ? 0 : 1;
}

static double cpu_ms(void)
{
    struct timespec ts;
    clock_gettime(CLOCK_PROCESS_CPUTIME_ID, &ts);
    return ts.tv_sec * 1000.0 + ts.tv_nsec / 1e6;
}

/* The interactive loop draws at 30 Hz, so composing one board frame has to
 * cost less CPU than the frame it is shown in.  CPU time, and the best of
 * several batches, keep a busy host from failing this. */
static int frame_test(void)
{
    enum { BATCHES = 5, FRAMES = 20 };
    const double budget_ms = 1000.0 / 30.0;
    char asset_error[256];
    game_init(1000, 640, 1);
    render_init(G.W, G.H);
    if (!render_validate_assets(asset_error, sizeof asset_error)) {
        fprintf(stderr, "frame-test: %s\n", asset_error);
        render_shutdown();
        game_shutdown();
        return 1;
    }
    game_start(MODE_HUMAN_HUMAN);
    game_handle_key(KEY_ENTER);   /* a selected piece with move markers */
    double best = 1e9;
    for (int batch = 0; batch < BATCHES; batch++) {
        double start = cpu_ms();
        for (int i = 0; i < FRAMES; i++) {
            game_tick();
            render_frame();
            (void)render_fb();
        }
        double each = (cpu_ms() - start) / FRAMES;
        if (each < best) best = each;
    }
    render_shutdown();
    game_shutdown();
    if (best > budget_ms) {
        printf("FAIL: a %dx%d board frame costs %.1f ms of CPU; the budget is %.1f ms\n",
               1000, 640, best, budget_ms);
        return 1;
    }
    printf("PASS: a %dx%d board frame costs %.1f ms of CPU (budget %.1f ms)\n",
           1000, 640, best, budget_ms);
    return 0;
}

static int sound_test(void)
{
    bool ok = sound_init();
    if (!ok) {
        printf("sound-test: no supported audio sink found; game will run silent\n");
        sound_shutdown();
        return 0;
    }
    printf("sound-test: playing select, move, capture, fall, start trumpet, win trumpet, check,\n"
           "            puzzle solved, campaign unlock, clock warning, clock ticks\n");
    sound_play(SND_SELECT, 0.7f, 1.0f);
    sleep_ms(220);
    sound_play(SND_MOVE, 0.8f, 1.0f);
    sleep_ms(380);
    sound_play(SND_CAPTURE, 0.8f, 1.0f);
    sleep_ms(600);
    sound_play(SND_FALL, 0.8f, 1.0f);
    sleep_ms(900);
    sound_play(SND_START_TRUMPET, 0.8f, 1.0f);
    sleep_ms(1400);
    sound_play(SND_WIN_TRUMPET, 0.8f, 1.0f);
    sleep_ms(2600);
    sound_play(SND_CHECK, 0.8f, 1.0f);
    sleep_ms(600);
    sound_play(SND_PUZZLE_SOLVED, 0.8f, 1.0f);
    sleep_ms(1300);
    sound_play(SND_UNLOCK, 0.8f, 1.0f);
    sleep_ms(1500);
    sound_play(SND_CLOCK_WARN, 0.7f, 1.0f);
    sleep_ms(800);
    for (int i = 0; i < 4; i++) {
        sound_play(SND_CLOCK_TICK, i < 2 ? 0.55f : 0.70f, i < 2 ? 1.0f : 1.12f);
        sleep_ms(1000);
    }
    sound_shutdown();
    return 0;
}

/* ---------- built-in engine tests ---------- */

static int ai_suite(void)
{
    int failures = 0;
#define AI_EXPECT(cond, ...) do { \
    if (!(cond)) { printf("FAIL: " __VA_ARGS__); printf("\n"); failures++; } \
} while (0)
    static const struct { const char *fen; int depth; uint64_t nodes; } perfts[] = {
        { AI_START_FEN, 4, 197281 },
        { "r3k2r/p1ppqpb1/bn2pnp1/3PN3/1p2P3/2N2Q1p/PPPBBPPP/R3K2R w KQkq - 0 1", 3, 97862 },
        { "8/2p5/3p4/KP5r/1R3p1k/8/4P1P1/8 w - - 0 1", 4, 43238 },
        { "r3k2r/Pppp1ppp/1b3nbN/nP6/BBP1P3/q4N2/Pp1P2PP/R2Q1RK1 w kq - 0 1", 3, 9467 },
        { "rnbq1k1r/pp1Pbppp/2p5/8/2B5/8/PPP1NnPP/RNBQK2R w KQ - 1 8", 3, 62379 },
    };
    for (size_t i = 0; i < sizeof perfts / sizeof perfts[0]; i++) {
        uint64_t n = ai_perft(perfts[i].fen, perfts[i].depth);
        AI_EXPECT(n == perfts[i].nodes, "engine perft %zu depth %d = %llu, expected %llu",
                  i, perfts[i].depth, (unsigned long long)n,
                  (unsigned long long)perfts[i].nodes);
    }

    /* tactics every level from Captain up must find */
    static const struct { const char *fen; const char *best; const char *what; } tactics[] = {
        { "6k1/5ppp/8/8/8/8/8/R5K1 w - - 0 1", "a1a8", "back-rank mate in one" },
        { "6rk/6pp/8/6N1/8/8/8/6K1 w - - 0 1", "g5f7", "smothered mate in one" },
        { "r1bqkb1r/pppp1ppp/2n2n2/4p2Q/2B1P3/8/PPPP1PPP/RNB1K1NR w KQkq - 4 4", "h5f7",
          "scholar's mate" },
        { "4k3/8/8/2q5/8/8/8/2Q1K3 w - - 0 1", "c1c5", "take the undefended queen" },
        { "k7/8/1K6/8/8/8/8/7R w - - 0 1", "h1h8", "rook mate in one" },
    };
    for (size_t i = 0; i < sizeof tactics / sizeof tactics[0]; i++) {
        for (int level = 3; level < AI_LEVELS; level++) {
            char mv[8] = {0};
            bool ok = ai_think(tactics[i].fen, "", level, 7, 400, mv, NULL);
            AI_EXPECT(ok && !strcmp(mv, tactics[i].best), "%s at %s: played %s, wanted %s",
                      tactics[i].what, ai_level_name(level), mv, tactics[i].best);
        }
    }

    /* the queen, not the blocked rook, delivers the back-rank mate */
    {
        char mv[8] = {0};
        bool ok = ai_think("6k1/5ppp/8/8/8/8/1Q6/1R4K1 w - - 0 1", "", 4, 9, 800, mv, NULL);
        AI_EXPECT(ok && (!strcmp(mv, "b2b8") || !strcmp(mv, "b1b8")),
                  "Warlord finds the back-rank mate, played %s", mv);
    }

    /* the solver behind the puzzles */
    char sol[8][8];
    AI_EXPECT(ai_mating_moves("6k1/5ppp/8/8/8/8/8/R5K1 w - - 0 1", 1, sol, 8) == 1 &&
              !strcmp(sol[0], "a1a8"), "solver: one mate in one");
    AI_EXPECT(ai_mating_moves(AI_START_FEN, 2, sol, 8) == 0, "solver: no mate from the start");
    AI_EXPECT(ai_forced_mate(AI_START_FEN, "f2f3 e7e5 g2g4 d8h4", 1),
              "solver: Fool's Mate is mate");
    AI_EXPECT(!ai_forced_mate(AI_START_FEN, "f2f3 e7e5 g2g4", 1),
              "solver: a position with replies is not mate");

    /* time control and the asynchronous worker */
    {
        AiInfo info = {0};
        char mv[8] = {0};
        bool ok = ai_think(AI_START_FEN, "e2e4 e7e5 g1f3 b8c6", AI_LEVELS - 1, 3, 250, mv, &info);
        AI_EXPECT(ok && info.ms < 1000 && info.depth >= 3,
                  "a 250 ms search keeps its budget (%d ms, depth %d)", info.ms, info.depth);
        AI_EXPECT(ai_start(AI_START_FEN, "", 2, 5, 0), "async request accepted");
        AI_EXPECT(!ai_start(AI_START_FEN, "", 2, 5, 0), "a second request waits its turn");
        int r = ENGINE_PENDING;
        for (int i = 0; i < 4000 && r == ENGINE_PENDING; i++) {
            r = ai_poll(mv, NULL);
            if (r == ENGINE_PENDING) sleep_ms(1);
        }
        AI_EXPECT(r == ENGINE_DONE && strlen(mv) >= 4, "async reply arrives");
        AI_EXPECT(ai_start(AI_START_FEN, "", AI_LEVELS - 1, 5, 5000), "long request accepted");
        double t0 = now_ms();
        ai_cancel();
        AI_EXPECT(now_ms() - t0 < 500 && !ai_busy(), "cancel stops a long search promptly");
    }

    /* the levels are ordered: Warlord beats the Recruit */
    {
        int score2 = 0;   /* half points for the stronger side */
        for (int g = 0; g < 2; g++) {
            char moves[UCI_HISTORY_MAX] = "";
            int strong = g & 1 ? SIDE_BLACK : SIDE_WHITE;
            int result = 1;   /* 2 strong wins, 1 draw, 0 strong loses */
            game_init(1000, 640, 77u + (unsigned)g);
            game_start(MODE_HUMAN_HUMAN);
            for (int ply = 0; ply < 200; ply++) {
                int side = G.side;
                int level = side == strong ? 4 : 0;
                char mv[8];
                if (!ai_think(AI_START_FEN, moves, level, 100u + (unsigned)ply, 40, mv, NULL)) break;
                if (!game_apply_uci_move(mv)) break;
                anim_run_out();
                size_t len = strlen(moves);
                snprintf(moves + len, sizeof moves - len, "%s%s", len ? " " : "", mv);
                if (G.state == GS_GAMEOVER) break;
            }
            if (G.state == GS_GAMEOVER && G.winner_side >= 0)
                result = G.winner_side == strong ? 2 : 0;
            else if (G.state != GS_GAMEOVER) {
                /* adjudicate long games on material */
                int ev = ai_static_eval(AI_START_FEN, moves);
                if (strong == SIDE_BLACK) ev = -ev;
                result = ev > 200 ? 2 : ev < -200 ? 0 : 1;
            }
            score2 += result;
            game_shutdown();
        }
        AI_EXPECT(score2 >= 3, "Warlord should beat the Recruit (scored %d of 4 half points)", score2);
    }
#undef AI_EXPECT
    if (failures) {
        printf("ai-suite: %d failure%s\n", failures, failures == 1 ? "" : "s");
        return 1;
    }
    printf("PASS: engine perft, tactics at every strong level, solver, timing, async, level order\n");
    return 0;
}

/* how deep and fast each level searches a few typical positions */
static int ai_bench(void)
{
    static const char *fens[] = {
        AI_START_FEN,
        "r1bqkb1r/pppp1ppp/2n2n2/4p3/2B1P3/5N2/PPPP1PPP/RNBQK2R w KQkq - 4 4",
        "r3k2r/p1ppqpb1/bn2pnp1/3PN3/1p2P3/2N2Q1p/PPPBBPPP/R3K2R w KQkq - 0 1",
        "8/2p5/3p4/KP5r/1R3p1k/8/4P1P1/8 w - - 0 1",
    };
    for (int level = 0; level < AI_LEVELS; level++) {
        for (size_t i = 0; i < sizeof fens / sizeof fens[0]; i++) {
            AiInfo info = {0};
            char mv[8] = {0};
            ai_think(fens[i], "", level, 1, 0, mv, &info);
            printf("%-12s pos%zu %-6s depth %2d score %6d nodes %9llu %5d ms %6.0f knps\n",
                   ai_level_name(level), i, mv, info.depth, info.score,
                   (unsigned long long)info.nodes, info.ms,
                   info.ms ? (double)info.nodes / info.ms : 0.0);
        }
    }
    return 0;
}

/* ---------- interface, input and persistence tests ---------- */

static bool click_square(int sq)
{
    float x, y;
    if (!render_square_screen(sq, &x, &y)) return false;
    game_handle_mouse(MOUSE_MOVE, (int)x, (int)y);
    game_handle_mouse(MOUSE_PRESS, (int)x, (int)y);
    game_handle_mouse(MOUSE_RELEASE, (int)x, (int)y);
    return true;
}

/* find any pixel that the last frame registered for this hit id */
static bool find_hit(int id, int *ox, int *oy)
{
    for (int y = 2; y < G.H; y += 3)
        for (int x = 2; x < G.W; x += 3)
            if (render_hit_test(x, y) == id) { *ox = x; *oy = y; return true; }
    return false;
}

static bool click_hit(int id)
{
    int x, y;
    if (!find_hit(id, &x, &y)) return false;
    game_handle_mouse(MOUSE_MOVE, x, y);
    game_handle_mouse(MOUSE_PRESS, x, y);
    game_handle_mouse(MOUSE_RELEASE, x, y);
    return true;
}

static int ui_test(void)
{
    int failures = 0;
#define UI_EXPECT(cond, ...) do { \
    if (!(cond)) { printf("FAIL: " __VA_ARGS__); printf("\n"); failures++; } \
} while (0)

    /* profile: encode/decode round trip and rejection of damaged records */
    {
        Profile a, b;
        profile_defaults(&a);
        a.music_vol = 3; a.sfx_vol = 10; a.show_coords = false; a.hints = false;
        a.difficulty = 5; a.board_theme = 4; a.clock_kind = 2; a.human_white = false;
        a.wins = 12; a.losses = 7; a.draws = 1; a.games = 25; a.level_wins[3] = 4;
        a.best_streak = 6; a.fastest_mate = 9; a.campaign_unlocked = 4;
        a.campaign_cleared = 7; a.puzzles_solved = 0x8000000000000005ull;
        uint8_t buf[600];
        size_t n = profile_encode(&a, buf, sizeof buf);
        UI_EXPECT(n > 0 && profile_decode(&b, buf, n), "profile round trip decodes");
        UI_EXPECT(b.music_vol == 3 && b.sfx_vol == 10 && !b.show_coords && !b.hints &&
                  b.difficulty == 5 && b.board_theme == 4 && b.clock_kind == 2 &&
                  !b.human_white && b.wins == 12 && b.losses == 7 && b.games == 25 &&
                  b.level_wins[3] == 4 && b.best_streak == 6 && b.fastest_mate == 9 &&
                  b.campaign_unlocked == 4 && b.campaign_cleared == 7 &&
                  b.puzzles_solved == 0x8000000000000005ull,
                  "profile round trip keeps every field");
        UI_EXPECT(!profile_decode(&b, buf, n - 1), "a truncated profile is rejected");
        uint8_t bad[600];
        memcpy(bad, buf, n);
        bad[0] ^= 0xff;
        UI_EXPECT(!profile_decode(&b, bad, n), "a profile with a bad magic is rejected");
        memcpy(bad, buf, n);
        bad[11] = 99;   /* difficulty byte */
        UI_EXPECT(!profile_decode(&b, bad, n), "an out-of-range difficulty is rejected");

        /* on disk, in a private temporary data directory */
        char dir[256];
        const char *tmp = getenv("TMPDIR");
        snprintf(dir, sizeof dir, "%s/chess-bash-profile-XXXXXX", tmp && *tmp ? tmp : "/tmp");
        if (mkdtemp(dir)) {
            char *old_home = getenv("CHESS_BASH_DATA_HOME");
            char *old_off = getenv("CHESS_BASH_NO_PROFILE");
            char saved_home[512] = "";
            if (old_home) snprintf(saved_home, sizeof saved_home, "%s", old_home);
            setenv("CHESS_BASH_DATA_HOME", dir, 1);
            unsetenv("CHESS_BASH_NO_PROFILE");
            Profile c;
            UI_EXPECT(!profile_load(&c) && c.difficulty == 2, "no profile yet: defaults");
            UI_EXPECT(profile_save(&a), "profile saves to %s", dir);
            UI_EXPECT(profile_load(&c) && c.wins == 12 && c.board_theme == 4,
                      "profile loads back from disk");
            char path[512];
            snprintf(path, sizeof path, "%s", profile_path_hint());
            FILE *f = fopen(path, "r+b");
            if (f) {
                fseek(f, -3, SEEK_END);
                int ch = fgetc(f);
                fseek(f, -3, SEEK_END);
                fputc(ch ^ 0x5a, f);
                fclose(f);
            }
            UI_EXPECT(f && !profile_load(&c) && c.wins == 0,
                      "a damaged profile file falls back to defaults");
            setenv("CHESS_BASH_NO_PROFILE", "1", 1);
            UI_EXPECT(!profile_save(&a), "CHESS_BASH_NO_PROFILE disables saving");
            unlink(path);
            /* kilix-state keeps the file in an app directory under the root */
            char *slash = strrchr(path, '/');
            if (slash) { *slash = '\0'; if (strcmp(path, dir)) rmdir(path); }
            rmdir(dir);
            if (saved_home[0]) setenv("CHESS_BASH_DATA_HOME", saved_home, 1);
            else unsetenv("CHESS_BASH_DATA_HOME");
            if (old_off) setenv("CHESS_BASH_NO_PROFILE", "1", 1);
            else unsetenv("CHESS_BASH_NO_PROFILE");
        } else {
            printf("FAIL: cannot create a temporary data directory\n");
            failures++;
        }
    }

    /* Feed real SGR coordinates so a second one-based conversion fails. */
    {
        const uint8_t reports[] = "\x1b[<0;1;1M\x1b[<0;11;6M";
        kittyin_input parser;
        kittyin_event event;
        kittyin_input_init(&parser);
        kittyin_input_set_pixel_coordinates(&parser, false);
        kittyin_input_feed(&parser, reports, sizeof reports - 1);
        UI_EXPECT(kittyin_input_next(&parser, &event) && event.kind == KITTYIN_EVENT_MOUSE &&
                  !event.data.mouse.pixel_coordinates &&
                  term_mouse_axis(event.data.mouse.x, false, 8, 0) == 4 &&
                  term_mouse_axis(event.data.mouse.y, false, 16, 0) == 8,
                  "the first cell lands inside the frame");
        UI_EXPECT(kittyin_input_next(&parser, &event) && event.kind == KITTYIN_EVENT_MOUSE &&
                  term_mouse_axis(event.data.mouse.x, false, 8, 16) == 68 &&
                  term_mouse_axis(event.data.mouse.y, false, 16, 32) == 56,
                  "cell centres follow the board in a wide terminal");
        UI_EXPECT(term_mouse_axis(84, true, 8, 16) == 68 &&
                  term_mouse_axis(0, true, 8, 16) == -16,
                  "pixel reports preserve positions and margins");
        UI_EXPECT(term_mouse_axis(INT_MAX, false, 8, 16) < 0,
                  "oversize cell reports stay outside the frame");
    }

    /* gamepad mapping */
    UI_EXPECT(term_key_from_gamepad(KITTYIN_GAMEPAD_BUTTON, 0, 1) == KEY_ENTER, "pad A selects");
    UI_EXPECT(term_key_from_gamepad(KITTYIN_GAMEPAD_BUTTON, 1, 1) == KEY_ESC, "pad B cancels");
    UI_EXPECT(term_key_from_gamepad(KITTYIN_GAMEPAD_BUTTON, 3, 1) == 'h', "pad Y hints");
    UI_EXPECT(term_key_from_gamepad(KITTYIN_GAMEPAD_BUTTON, 7, 1) == 'p', "pad Start pauses");
    UI_EXPECT(term_key_from_gamepad(KITTYIN_GAMEPAD_BUTTON, 0, 0) == -1, "pad release is silent");
    UI_EXPECT(term_key_from_gamepad(KITTYIN_GAMEPAD_AXIS, 0, 32767) == KEY_RIGHT, "stick right");
    UI_EXPECT(term_key_from_gamepad(KITTYIN_GAMEPAD_AXIS, 7, -32767) == KEY_UP, "d-pad up");
    UI_EXPECT(term_key_from_gamepad(KITTYIN_GAMEPAD_AXIS, 1, 900) == -1, "dead zone ignored");

    game_init(1000, 640, 5);
    render_init(G.W, G.H);
    char asset_error[256];
    if (!render_validate_assets(asset_error, sizeof asset_error)) {
        printf("FAIL: %s\n", asset_error);
        render_shutdown();
        game_shutdown();
        return 1;
    }

    /* every square picks back to itself, at two window sizes */
    game_start(MODE_HUMAN_HUMAN);
    for (int pass = 0; pass < 2; pass++) {
        render_frame();
        int bad = 0;
        for (int sq = 0; sq < 64; sq++) {
            float x, y;
            int got = render_square_screen(sq, &x, &y) ? render_pick_square((int)x, (int)y) : -2;
            /* an empty square may sit behind a piece's body: that piece wins */
            bool occluded = G.board[sq] == '.' && got >= 0 && G.board[got] != '.';
            if (got != sq && !occluded) {
                bad++;
                if (getenv("CHESS_BASH_DEBUG_PICK"))
                    printf("  sq %c%d at %.0f,%.0f picks %d\n", 'a' + sq % 8, sq / 8 + 1, x, y,
                           render_pick_square((int)x, (int)y));
            }
        }
        UI_EXPECT(bad == 0, "%d squares fail to pick back at %dx%d", bad, G.W, G.H);
        G.W = 640; G.H = 414;
        render_resize(G.W, G.H);
    }
    G.W = 1000; G.H = 640;
    render_resize(G.W, G.H);
    render_frame();
    {
        G.selected = make_sq(4, 1);
        game_generate_legal();
        float x, y;
        render_square_screen(make_sq(4, 2), &x, &y);
        UI_EXPECT(render_pick_square((int)x, (int)y) == make_sq(4, 2),
                  "a legal target wins over the body of the piece in front");
        G.selected = -1;
    }

    /* mouse play: click-click, then drag and drop */
    UI_EXPECT(click_square(make_sq(4, 1)) && G.selected == make_sq(4, 1), "click selects e2");
    click_square(make_sq(4, 3));
    anim_run_out();
    UI_EXPECT(G.board[make_sq(4, 3)] == 'P' && G.side == SIDE_BLACK, "click e4 moves the pawn");
    render_frame();
    {
        float x0, y0, x1, y1;
        render_square_screen(make_sq(3, 6), &x0, &y0);
        render_square_screen(make_sq(3, 4), &x1, &y1);
        game_handle_mouse(MOUSE_MOVE, (int)x0, (int)y0);
        game_handle_mouse(MOUSE_PRESS, (int)x0, (int)y0);
        game_handle_mouse(MOUSE_MOVE, (int)x1, (int)y1);
        game_handle_mouse(MOUSE_RELEASE, (int)x1, (int)y1);
        anim_run_out();
        UI_EXPECT(G.board[make_sq(3, 4)] == 'p', "dragging d7 to d5 moves the pawn");
    }
    UI_EXPECT(G.san_count == 2 && !strcmp(G.san[0], "e4") && !strcmp(G.san[1], "d5"),
              "SAN list reads e4 d5");

    /* notation for captures, pieces, checks and mate */
    game_start(MODE_HUMAN_HUMAN);
    {
        const char *line[] = { "e2e4", "d7d5", "e4d5", "d8d5", "g1f3", "d5e5", "f1e2",
                               "e5e4" };
        for (size_t i = 0; i < sizeof line / sizeof line[0]; i++) {
            game_apply_uci_move(line[i]);
            anim_run_out();
        }
        UI_EXPECT(!strcmp(G.san[2], "exd5") && !strcmp(G.san[3], "Qxd5") &&
                  !strcmp(G.san[4], "Nf3") && !strcmp(G.san[5], "Qe5+") &&
                  !strcmp(G.san[6], "Be2"), "SAN: %s %s %s %s %s", G.san[2], G.san[3],
                  G.san[4], G.san[5], G.san[6]);
        game_apply_uci_move("e1g1");
        anim_run_out();
        UI_EXPECT(!strcmp(G.san[8], "O-O"), "SAN castles as O-O (got %s)", G.san[8]);
    }
    game_start(MODE_HUMAN_HUMAN);
    {
        const char *fools[] = { "f2f3", "e7e5", "g2g4", "d8h4" };
        for (int i = 0; i < 4; i++) { game_apply_uci_move(fools[i]); anim_run_out(); }
        UI_EXPECT(!strcmp(G.san[3], "Qh4#"), "SAN marks mate (got %s)", G.san[3]);
    }

    /* pause freezes the clock; the flag falls when it runs out */
    G.clock_kind = 1;
    game_start(MODE_HUMAN_HUMAN);
    for (int i = 0; i < 20; i++) game_tick();
    UI_EXPECT(G.clock[0] > 0 && G.clock_inc > 0, "a bullet game has clocks");
    G.clock_running = true;
    game_handle_key(KEY_ESC);
    UI_EXPECT(G.overlay == OV_PAUSE, "Esc pauses the game");
    float before = G.clock[SIDE_WHITE];
    for (int i = 0; i < 30; i++) game_tick();
    UI_EXPECT(G.clock[SIDE_WHITE] == before, "the clock stops while paused");
    game_handle_key(KEY_ESC);
    UI_EXPECT(G.overlay == OV_NONE, "Esc resumes");
    {
        unsigned warn0 = sound_cue_count(SND_CLOCK_WARN);
        unsigned tick0 = sound_cue_count(SND_CLOCK_TICK);
        G.clock[SIDE_WHITE] = 20.2f;
        for (int i = 0; i < 30; i++) game_tick();
        UI_EXPECT(sound_cue_count(SND_CLOCK_WARN) == warn0 + 1 &&
                  sound_cue_count(SND_CLOCK_TICK) == tick0,
                  "crossing 20 s sounds the low-clock warning once");
        G.clock[SIDE_WHITE] = 20.2f;
        for (int i = 0; i < 30; i++) game_tick();
        UI_EXPECT(sound_cue_count(SND_CLOCK_WARN) == warn0 + 1,
                  "the low-clock warning sounds once per side per game");
        G.clock[SIDE_WHITE] = 9.5f;
        for (int i = 0; i < 100; i++) game_tick();
        UI_EXPECT(sound_cue_count(SND_CLOCK_TICK) == tick0 + 2,
                  "the clock ticks once a second under 10 s (%u ticks)",
                  sound_cue_count(SND_CLOCK_TICK) - tick0);
    }
    G.clock[SIDE_WHITE] = 0.05f;
    for (int i = 0; i < 10; i++) game_tick();
    UI_EXPECT(G.state == GS_GAMEOVER && G.result_kind == RESULT_TIMEOUT &&
              G.winner_side == SIDE_BLACK, "Red's flag falls and Blue wins on time");
    G.clock_kind = 0;

    /* the title menu answers the mouse */
    game_reset_to_title();
    G.fade_t = 0;
    render_frame();
    UI_EXPECT(click_hit(HIT_MAIN + MAIN_CAMPAIGN) && G.page == PAGE_CAMPAIGN,
              "clicking Campaign opens the campaign page");
    render_frame();
    UI_EXPECT(click_hit(HIT_BACK) && G.page == PAGE_MAIN, "Back returns to the main menu");
    render_frame();
    UI_EXPECT(click_hit(HIT_MAIN + MAIN_SETTINGS) && G.overlay == OV_SETTINGS,
              "Settings opens over the title");
    bool coords = G.profile.show_coords;
    G.profile_dirty = false;
    render_frame();
    UI_EXPECT(click_hit(HIT_SETTINGS + SET_COORDS) && G.profile.show_coords != coords &&
              G.profile_dirty, "a settings toggle flips and marks the profile for saving");
    render_frame();
    click_hit(HIT_SETTINGS + SET_BACK);
    UI_EXPECT(G.overlay == OV_NONE, "Done closes settings");
    render_frame();
    UI_EXPECT(click_hit(HIT_MAIN + MAIN_PUZZLES) && G.page == PAGE_PUZZLES, "Puzzles page opens");
    render_frame();
    UI_EXPECT(click_hit(HIT_PUZZLE + 0) && G.kind == KIND_PUZZLE && G.state == GS_PLAYING,
              "clicking a puzzle starts it");

    /* a wrong puzzle move is taken back; the right one solves it */
    {
        const Puzzle *pz = puzzle_get(0);
        char sol[2][8];
        ai_mating_moves(pz->fen, pz->mate_in, sol, 2);
        game_apply_uci_move("g1f1");
        anim_run_out();
        for (int i = 0; i < 120 && G.ply_count > 0; i++) game_tick();
        UI_EXPECT(G.ply_count == 0 && G.puzzle_fails == 1, "a wrong puzzle move is undone");
        unsigned solved0 = sound_cue_count(SND_PUZZLE_SOLVED);
        unsigned trumpet0 = sound_cue_count(SND_WIN_TRUMPET);
        game_apply_uci_move(sol[0]);
        anim_run_out();
        for (int i = 0; i < 10; i++) game_tick();
        UI_EXPECT(G.state == GS_GAMEOVER && (G.profile.puzzles_solved & 1u),
                  "the key move solves the puzzle and records it");
        UI_EXPECT(sound_cue_count(SND_PUZZLE_SOLVED) == solved0 + 1 &&
                  sound_cue_count(SND_WIN_TRUMPET) == trumpet0,
                  "a solved puzzle rings its own cue instead of the battle fanfare");
    }

    /* every puzzle hands the player the side to move, Blue ones turned round */
    {
        int bad = 0;
        for (int i = 0; i < puzzle_count(); i++) {
            game_start_puzzle(i);
            bool blue = strstr(puzzle_get(i)->fen, " b ") != NULL;
            if (G.side != game_human_side() || !game_is_human_turn() ||
                game_view_flipped() != blue)
                bad++;
        }
        UI_EXPECT(bad == 0, "%d puzzles start with the wrong side or view", bad);
    }

    /* the attract mode plays itself; a key brings the title back */
    {
        game_reset_to_title();
        G.headless = false;
        G.idle_t = 39.9f;
        for (int i = 0; i < 10 && G.kind != KIND_DEMO; i++) game_tick();
        UI_EXPECT(G.kind == KIND_DEMO && G.mode == MODE_AI_AI,
                  "an idle title screen starts the demonstration");
        G.fast_anim = true;
        double t0 = now_ms();
        while (G.ply_count < 4 && now_ms() - t0 < 8000) {
            game_tick();
            sleep_ms(2);
        }
        UI_EXPECT(G.ply_count >= 4, "the demonstration plays moves (%d)", G.ply_count);
        game_handle_key('x');
        UI_EXPECT(G.state == GS_TITLE && G.kind != KIND_DEMO, "any key leaves the demonstration");
        G.headless = true;
    }

    /* campaign: beating a general unlocks the next */
    game_start_campaign(0);
    UI_EXPECT(G.kind == KIND_CAMPAIGN && G.mode == MODE_HUMAN_AI && G.campaign_stage == 0 &&
              campaign_general(0)->level == 0, "campaign stage 1 is against the Recruit");
    G.profile.campaign_unlocked = 1;
    game_load_fen("6k1/5ppp/8/8/8/8/8/R5K1 w - - 0 1");
    G.kind = KIND_CAMPAIGN;
    G.state = GS_PLAYING;
    unsigned unlock0 = sound_cue_count(SND_UNLOCK);
    game_apply_uci_move("a1a8");
    anim_run_out();
    for (int i = 0; i < 5; i++) game_tick();
    UI_EXPECT(G.state == GS_GAMEOVER && G.profile.campaign_unlocked == 2 &&
              (G.profile.campaign_cleared & 1u), "victory unlocks the second general");
    UI_EXPECT(sound_cue_count(SND_UNLOCK) == unlock0,
              "the unlock cue waits for the victory fanfare");
    for (int i = 0; i < 80; i++) game_tick();
    UI_EXPECT(sound_cue_count(SND_UNLOCK) == unlock0 + 1,
              "unlocking the next general sounds its cue once");

    render_shutdown();
    game_shutdown();
#undef UI_EXPECT
    if (failures) {
        printf("ui-test: %d failure%s\n", failures, failures == 1 ? "" : "s");
        return 1;
    }
    printf("PASS: profile, gamepad, picking, mouse play, SAN, clocks, pause, menus, puzzles, campaign\n");
    return 0;
}

/* every shipped puzzle must be a proven mate with exactly one key move */
static int puzzle_test(void)
{
    int failures = 0, n = puzzle_count();
    for (int i = 0; i < n; i++) {
        const Puzzle *p = puzzle_get(i);
        char sol[8][8];
        int found = ai_mating_moves(p->fen, p->mate_in, sol, 8);
        int shorter = p->mate_in > 1 ? ai_mating_moves(p->fen, p->mate_in - 1, NULL, 0) : 0;
        if (getenv("CHESS_BASH_PUZZLE_VERBOSE") && found >= 1) {
            /* the piece letter on the key move's square */
            int file = sol[0][0] - 'a', rank = sol[0][1] - '1', f = 0, r = 7;
            char piece = '?';
            for (const char *c = p->fen; *c && *c != ' '; c++) {
                if (*c == '/') { r--; f = 0; continue; }
                if (*c >= '1' && *c <= '8') { f += *c - '0'; continue; }
                if (f == file && r == rank) piece = *c;
                f++;
            }
            printf("%2d M%d %c %s %s\n", i + 1, p->mate_in, piece, sol[0], p->fen);
        }
        if (found != 1 || shorter != 0) {
            printf("FAIL: puzzle %d \"%s\" has %d key moves for mate in %d (%d shorter)\n",
                   i + 1, p->name, found, p->mate_in, shorter);
            failures++;
        }
    }
    if (n < 1) { printf("FAIL: no puzzles\n"); failures++; }
    if (failures) return 1;
    printf("PASS: %d puzzles, each a forced mate with one key move\n", n);
    return 0;
}

/* Harvest puzzle candidates from engine self-play: positions where the side
 * to move has exactly one move that forces mate in N and no shorter mate. */
static int puzzle_gen(unsigned seed, int games)
{
    int found = 0;
    for (int g = 0; g < games; g++) {
        char moves[UCI_HISTORY_MAX] = "";
        game_init(1000, 640, seed + (unsigned)g);
        game_start(MODE_HUMAN_HUMAN);
        for (int ply = 0; ply < 160 && G.state != GS_GAMEOVER; ply++) {
            char fen[100];
            game_current_fen(fen, sizeof fen);
            if (ply >= 12) {
                for (int n = 1; n <= 3; n++) {
                    char sol[4][8];
                    int c = ai_mating_moves(fen, n, sol, 4);
                    if (c > 1) break;
                    if (c == 1) {
                        if (n >= 2 || (ply & 3) == 0) {
                            printf("{ \"%s\", %d, \"game %u ply %d\" },\n", fen, n,
                                   seed + (unsigned)g, ply);
                            found++;
                        }
                        break;
                    }
                }
            }
            int level = (int)((seed + (unsigned)g + (unsigned)ply) % 3u) + 1;
            char mv[8];
            if (!ai_think(AI_START_FEN, moves, level, (seed + (unsigned)g) * 2654435761u + (unsigned)ply, 60, mv, NULL))
                break;
            if (!game_apply_uci_move(mv)) break;
            anim_run_out();
            size_t len = strlen(moves);
            snprintf(moves + len, sizeof moves - len, "%s%s", len ? " " : "", mv);
        }
        game_shutdown();
    }
    fprintf(stderr, "puzzle-gen: %d candidates\n", found);
    return 0;
}

/* Checked before the terminal is taken over: with an asset missing the game
 * would otherwise start and draw a board with no pieces on it. */
static bool assets_ready(void)
{
    char error[256];
    render_init(480, 320);
    bool ok = render_validate_assets(error, sizeof error);
    render_shutdown();
    if (!ok)
        fprintf(stderr, "chess-bash: %s\n"
                "chess-bash: looked in %s; set CHESS_BASH_ASSETS to the asset directory\n",
                error, asset_path(""));
    return ok;
}

static int run_interactive(void)
{
    int w, h;
    if (!assets_ready())
        return 1;
    if (!term_init(&w, &h)) {
        fprintf(stderr, "chess-bash: needs an interactive kitty-protocol terminal\n");
        fprintf(stderr, "or run --selftest / --render-test.\n");
        return 1;
    }
    signal(SIGINT, on_signal);
    signal(SIGTERM, on_signal);
    signal(SIGHUP, on_signal);
    signal(SIGSEGV, on_signal);
    signal(SIGBUS, on_signal);
    signal(SIGFPE, on_signal);
    signal(SIGABRT, on_signal);
    atexit(term_shutdown);

    game_init(w, h, (uint32_t)time(NULL));
    G.headless = false;
    (void)profile_load(&G.profile);
    G.profile_dirty = true;
    game_apply_settings();
    render_init(w, h);
    render_set_theme(G.board_theme);
    sound_init();
    sound_set_volumes(G.profile.music_vol, G.profile.sfx_vol);
    if (G.music_on)
        sound_music_play(MUS_BATTLE, 0.38f, true);
    sound_play(SND_START_TRUMPET, 0.7f, 1.0f);
    double last_save = 0;

    const double frame_ms = 1000.0 / 30.0;
    double next = now_ms();
    double last = next, carry = 0;
    while (!G.quit) {
        int key;
        while ((key = term_poll_key()) != -1)
            game_handle_key(key);

        int nw, nh;
        if (term_check_resize(&nw, &nh) && (nw != G.W || nh != G.H)) {
            G.W = nw;
            G.H = nh;
            render_resize(nw, nh);
        }

        double now = now_ms();
        int due = ticks_due(now - last, &carry);
        last = now;
        for (int i = 0; i < due; i++)
            game_tick();
        render_frame();
        term_present(render_fb(), G.W, G.H);

        /* records and settings reach the disk within a second or two */
        if (G.profile_dirty && now - last_save > 1500.0) {
            G.profile_dirty = false;
            last_save = now;
            (void)profile_save(&G.profile);
        }

        next += frame_ms;
        double wait = next - now_ms();
        if (wait < -100) next = now_ms();
        sleep_ms(wait);
    }

    if (G.profile_dirty) (void)profile_save(&G.profile);
    render_shutdown();
    sound_shutdown();
    game_shutdown();
    return 0;
}

static void print_usage(void)
{
    printf("chess-bash - animated battle chess for kitty terminals\n\n"
           "usage: chess-bash [option]\n"
           "  (no option)          play (needs a kitty-graphics terminal)\n"
           "  --selftest [seed] [plies]   headless rules exercise\n"
           "  --rules-test                run deterministic rule/UX regressions\n"
           "  --perft-test                run standard move-generator perft cases\n"
           "  --perft depth [fen]         count legal move-tree nodes (quote FEN)\n"
           "  --fallback-test             smoke-test the built-in AI without an engine\n"
           "  --ai-suite                  test the built-in engine and its levels\n"
           "  --ai-bench                  print each level's depth and speed\n"
           "  --ai-test ms difficulty     ask the configured engine for one move\n"
           "  --puzzle-test               prove every bundled puzzle\n"
           "  --puzzle-gen seed games     print puzzle candidates from self-play\n"
           "  --ui-test                   test menus, input, clocks and the profile\n"
           "  --render-test [seed]        dump screenshots of every screen\n"
           "  --frame-test                check a board frame fits the frame budget\n"
           "  --sound-test                play every sound cue and exit\n"
           "  --sound-check               check every cue and track's loudness\n"
           "  --sound-export DIR          write every cue and music track as WAV\n"
           "                              files under DIR/sfx and DIR/music\n"
           "  --version                   print version\n"
           "  --help                      this text\n\n"
           "environment:\n"
           "  STOCKFISH=/path/to/engine   UCI engine for Quick Battles\n"
           "  CHESS_BASH_NO_STOCKFISH=1   always use the built-in engine\n"
           "  CHESS_BASH_DATA_HOME=/dir   where settings and records are kept\n"
           "  CHESS_BASH_NO_PROFILE=1     do not load or save settings and records\n"
           "  CHESS_BASH_NO_MOUSE=1       do not enable mouse reporting\n"
           "  CHESS_BASH_NO_GAMEPAD=1     do not look for joysticks\n"
           "  CHESS_BASH_ASSETS=/dir      override the asset directory\n"
           "  CHESS_BASH_RENDER_DIR=/dir  render/battle-test output directory\n"
           "  CHESS_BASH_SKIP_PROBE=1     skip the kitty-graphics probe\n\n"
           "keys: arrows/WASD move - ENTER select - ESC/P pause - H hint -\n"
           "      U take back - R resign - F1 help - M music - F fast battles -\n"
           "      S skip battle - N twice to menu - V view the board - Q quit\n"
           "mouse: click or drag pieces; gamepad: D-pad, A, B, X undo, Y hint\n");
}

static bool parse_uint_arg(const char *text, unsigned max, unsigned *value)
{
    char *end = NULL;
    errno = 0;
    unsigned long parsed = strtoul(text, &end, 10);
    if (!text[0] || text[0] == '-' || errno == ERANGE || *end ||
        parsed > UINT_MAX || parsed > max)
        return false;
    *value = (unsigned)parsed;
    return true;
}

static bool parse_int_arg(const char *text, int min, int max, int *value)
{
    char *end = NULL;
    errno = 0;
    long parsed = strtol(text, &end, 10);
    if (!text[0] || errno == ERANGE || *end || parsed < min || parsed > max)
        return false;
    *value = (int)parsed;
    return true;
}

/* apply a space-separated UCI move list headlessly and report the outcome */
static int script_test(const char *moves)
{
    game_init(1000, 640, 1);
    game_start(MODE_HUMAN_HUMAN);
    char buf[4096];
    snprintf(buf, sizeof buf, "%s", moves ? moves : "");
    for (char *tok = strtok(buf, " "); tok; tok = strtok(NULL, " ")) {
        if (G.state == GS_GAMEOVER) break;
        if (!game_apply_uci_move(tok)) {
            printf("FAIL: rejected %s\n", tok);
            game_shutdown();
            return 1;
        }
        int guard = 0;
        while (G.state == GS_ANIMATING && guard++ < 500)
            game_tick();
    }
    printf("state=%d result_kind=%d result=\"%s\" halfmove=%d\n",
           G.state, G.result_kind, G.result, G.halfmove_clock);
    game_shutdown();
    return 0;
}

/* apply a move list, then snapshot the final move's animation at several
 * points — the tuning loop for battle choreography */
static int battle_test(const char *moves)
{
    bool ok = false;
    char asset_error[256];
    game_init(1000, 640, 1);
    render_init(G.W, G.H);
    if (!render_output_init()) goto done;
    if (!render_validate_assets(asset_error, sizeof asset_error)) {
        fprintf(stderr, "battle-test: %s\n", asset_error);
        goto done;
    }
    game_start(MODE_HUMAN_HUMAN);
    char buf[4096];
    snprintf(buf, sizeof buf, "%s", moves ? moves : "");
    char *toks[128];
    int n = 0;
    for (char *tok = strtok(buf, " "); tok && n < 128; tok = strtok(NULL, " "))
        toks[n++] = tok;
    for (int i = 0; i < n; i++) {
        if (!game_apply_uci_move(toks[i])) {
            printf("FAIL: rejected %s\n", toks[i]);
            goto done;
        }
        if (i < n - 1)
            anim_run_out();
    }
    const float snaps[] = { 0.15f, 0.30f, 0.42f, 0.52f, 0.66f, 0.90f };
    for (int i = 0; i < 6; i++) {
        anim_run_until(snaps[i]);
        render_frame();
        char path[64];
        snprintf(path, sizeof path, "battle_%02d.ppm", i);
        if (!dump_render(path)) goto done;
    }
    anim_run_out();
    ok = true;

done:
    render_shutdown();
    game_shutdown();
    if (ok)
        printf("wrote %s/battle_00..05.ppm\n", render_output_dir);
    return ok ? 0 : 1;
}

/* run AI vs AI headlessly against $STOCKFISH (or the fallback AI) */
static int ai_test(int max_ticks, int difficulty)
{
    if (max_ticks <= 0) max_ticks = 36000;
    game_init(1000, 640, 99);
    if (difficulty >= 0 && difficulty < DIFF_COUNT)
        G.difficulty = difficulty;
    game_start(MODE_AI_AI);
    int ticks = 0;
    while (G.state != GS_GAMEOVER && ticks++ < max_ticks) {
        game_tick();
        sleep_ms(1);   /* keep the poll loop from outrunning the engine */
    }
    engine_cancel_all();   /* stabilize engine state/name before reporting */
    G.ai_thinking = false;
    printf("%s: ticks=%d plies=%d state=%d result=\"%s\" engine0=%s engine1=%s\n",
           G.state == GS_GAMEOVER ? "DONE" : "TIMEOUT",
           ticks, G.ply_count, G.state, G.result,
           G.engines[0].ok ? G.engines[0].name : "fallback",
           G.engines[1].ok ? G.engines[1].name : "fallback");
    bool completed = G.state == GS_GAMEOVER;
    game_shutdown();
    return completed ? 0 : 1;
}

static int fallback_test(void)
{
    enum { TARGET_PLIES = 6, MAX_TICKS = 4000 };
    if (setenv("STOCKFISH", "/definitely/missing/chess-bash-stockfish", 1) != 0) {
        fprintf(stderr, "fallback-test: cannot set STOCKFISH: %s\n", strerror(errno));
        return 1;
    }

    game_init(1000, 640, 0x51a7u);
    G.difficulty = 0;
    G.fast_anim = true;
    game_start(MODE_AI_AI);
    int ticks = 0;
    while (G.ply_count < TARGET_PLIES && G.state != GS_GAMEOVER &&
           ticks++ < MAX_TICKS) {
        game_tick();
        if (G.ai_thinking)
            sleep_ms(1);   /* let the async missing-engine probe complete */
    }

    bool engines_inactive = !G.ai_thinking;
    for (int i = 0; i < 2; i++) {
        engines_inactive = engines_inactive && G.engine_attempted[i] &&
                           !G.engines[i].ok && G.engines[i].pid <= 0 &&
                           G.engines[i].in_fd == -1 && G.engines[i].out_fd == -1;
    }
    bool played = G.ply_count >= TARGET_PLIES && kings_present() &&
                  G.uci_history[0] != '\0';
    if (!played || !engines_inactive) {
        fprintf(stderr,
                "FAIL: fallback AI plies=%d ticks=%d state=%d thinking=%d "
                "engine0=%d engine1=%d\n",
                G.ply_count, ticks, G.state, G.ai_thinking,
                G.engines[0].ok, G.engines[1].ok);
        game_shutdown();
        return 1;
    }

    game_generate_legal();
    printf("PASS: built-in fallback AI completed %d legal plies with no external engine\n",
           G.ply_count);
    game_shutdown();
    return 0;
}

int main(int argc, char **argv)
{
    asset_paths_init();
    if (argc == 3 && !strcmp(argv[1], "--script")) {
        return script_test(argv[2]);
    }
    if (argc > 1 && !strcmp(argv[1], "--ai-test")) {
        int ticks = 0, difficulty = -1;
        if (argc > 4 || (argc > 2 && !parse_int_arg(argv[2], 1, 10000000, &ticks)) ||
            (argc > 3 && !parse_int_arg(argv[3], 0, DIFF_COUNT - 1, &difficulty))) {
            fprintf(stderr, "chess-bash: invalid --ai-test arguments\n");
            return 2;
        }
        return ai_test(ticks, difficulty);
    }
    if (argc == 2 && !strcmp(argv[1], "--ai-suite")) {
        return ai_suite();
    }
    if (argc == 2 && !strcmp(argv[1], "--ai-bench")) {
        return ai_bench();
    }
    if (argc == 2 && !strcmp(argv[1], "--ui-test")) {
        return ui_test();
    }
    if (argc == 2 && !strcmp(argv[1], "--puzzle-test")) {
        return puzzle_test();
    }
    if (argc == 4 && !strcmp(argv[1], "--puzzle-gen")) {
        unsigned seed = 0;
        int games = 0;
        if (!parse_uint_arg(argv[2], UINT_MAX, &seed) ||
            !parse_int_arg(argv[3], 1, 10000, &games)) {
            fprintf(stderr, "chess-bash: invalid --puzzle-gen arguments\n");
            return 2;
        }
        return puzzle_gen(seed, games);
    }
    if (argc == 2 && !strcmp(argv[1], "--fallback-test")) {
        return fallback_test();
    }
    if (argc == 3 && !strcmp(argv[1], "--battle-test")) {
        return battle_test(argv[2]);
    }
    if (argc == 2 && (!strcmp(argv[1], "--help") || !strcmp(argv[1], "-h"))) {
        print_usage();
        return 0;
    }
    if (argc > 1 && !strcmp(argv[1], "--selftest")) {
        unsigned seed = 1337;
        int plies = 160;
        if (argc > 4 || (argc > 2 && !parse_uint_arg(argv[2], UINT_MAX, &seed)) ||
            (argc > 3 && !parse_int_arg(argv[3], 1, 10000000, &plies))) {
            fprintf(stderr, "chess-bash: invalid --selftest arguments\n");
            return 2;
        }
        return selftest(seed, plies);
    }
    if (argc == 2 && !strcmp(argv[1], "--rules-test")) {
        return rules_test();
    }
    if (argc == 2 && !strcmp(argv[1], "--perft-test")) {
        return perft_test();
    }
    if (argc > 1 && !strcmp(argv[1], "--perft")) {
        if (argc < 3 || argc > 4) {
            fprintf(stderr, "chess-bash: --perft requires a depth\n");
            return 2;
        }
        char *end;
        long depth = strtol(argv[2], &end, 10);
        if (*argv[2] == '\0' || *end || depth < 0 || depth > 8) {
            fprintf(stderr, "chess-bash: invalid perft depth '%s'\n", argv[2]);
            return 2;
        }
        return perft_run((int)depth, argc > 3 ? argv[3] : NULL);
    }
    if (argc > 1 && !strcmp(argv[1], "--render-test")) {
        unsigned seed = 1337;
        if (argc > 3 || (argc > 2 && !parse_uint_arg(argv[2], UINT_MAX, &seed))) {
            fprintf(stderr, "chess-bash: invalid --render-test arguments\n");
            return 2;
        }
        return render_test(seed);
    }
    if (argc == 2 && !strcmp(argv[1], "--frame-test")) {
        return frame_test();
    }
    if (argc == 2 && !strcmp(argv[1], "--sound-test")) {
        return sound_test();
    }
    if (argc == 2 && !strcmp(argv[1], "--sound-check")) {
        asset_paths_init();
        int bad = sound_check();
        if (bad) {
            printf("FAIL: %d cue bank(s) or track(s) off the loudness target\n", bad);
            return 1;
        }
        printf("PASS: every cue bank and music track on its loudness target\n");
        return 0;
    }
    if (argc > 1 && !strcmp(argv[1], "--sound-export")) {
        if (argc != 3 || !*argv[2]) {
            fprintf(stderr, "chess-bash: usage: --sound-export DIR\n");
            return 2;
        }
        asset_paths_init();
        int n = sound_export(argv[2]);
        if (n < 0) return 1;
        printf("sound-export: %d files written\n", n);
        return 0;
    }
    if (argc == 2 && !strcmp(argv[1], "--version")) {
        printf("chess-bash 0.3.0\n");
        return 0;
    }
    if (argc > 1) {
        fprintf(stderr, "chess-bash: unknown option '%s'\n", argv[1]);
        print_usage();
        return 2;
    }
    return run_interactive();
}

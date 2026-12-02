/* game.c - play session rules and presentation timing. Contract: game.h. */
#include "game.h"

#include <math.h>
#include <stdlib.h>
#include <string.h>

enum { RIPPLE_MS_PER_STEP = 45 };

void game_settle(Game *game)
{
    int cells = game_cells(game);
    for (int i = 0; i < MAX_CELLS; i++) {
        uint8_t v = i < cells ? game->board.v[i] : 0u;
        game->visual[i] = v;
        game->delay[i] = 0.0f;
        game->glow[i] = game->puzzle.rules.states > 1 ?
            (float)v / (float)(game->puzzle.rules.states - 1) : 0.0f;
        game->bounce[i] = 0.0f;
    }
}

void game_start(Game *game, PlayMode mode, int level, const Puzzle *puzzle)
{
    double pulse = game->pulse;
    memset(game, 0, sizeof *game);
    game->pulse = pulse;
    game->mode = mode;
    game->level = level;
    game->puzzle = *puzzle;
    game->board = puzzle->start;
    game->hover_cell = -1;
    game->pressed_cell = -1;
    game->hint_cell = -1;
    game->focus_cell = -1;
    /* Focus the present cell closest to the centre. */
    {
        int best = 1 << 30;
        const PuzzleRules *r = &puzzle->rules;
        for (int i = 0; i < r->w * r->h; i++) {
            int dx = 2 * (i % r->w) - (r->w - 1);
            int dy = 2 * (i / r->w) - (r->h - 1);
            if (rules_has_cell(r, i) && dx * dx + dy * dy < best) {
                best = dx * dx + dy * dy;
                game->focus_cell = i;
            }
        }
    }
    game_settle(game);
}

void game_restart(Game *game)
{
    Puzzle puzzle = game->puzzle;
    int focus = game->focus_cell;
    bool keyboard = game->keyboard_focus;
    game_start(game, game->mode, game->level, &puzzle);
    game->focus_cell = focus;
    game->keyboard_focus = keyboard;
}

int game_cells(const Game *game)
{
    return game->puzzle.rules.w * game->puzzle.rules.h;
}

bool game_cell_present(const Game *game, int cell)
{
    return rules_has_cell(&game->puzzle.rules, cell);
}

int game_lit(const Game *game)
{
    return rules_board_lit(&game->puzzle.rules, &game->board);
}

static void schedule_ripple(Game *game, int origin, uint64_t reach)
{
    const PuzzleRules *r = &game->puzzle.rules;
    int ox = origin % r->w;
    int oy = origin / r->w;
    for (int i = 0; i < r->w * r->h; i++) {
        int dx;
        int dy;
        int steps;
        if ((reach & (UINT64_C(1) << i)) == 0u) continue;
        dx = abs(i % r->w - ox);
        dy = abs(i / r->w - oy);
        if (r->wrap) {
            dx = imini(dx, r->w - dx);
            dy = imini(dy, r->h - dy);
        }
        steps = imaxi(dx, dy);
        game->delay[i] = (float)(steps * RIPPLE_MS_PER_STEP) / 1000.0f;
    }
}

bool game_press(Game *game, int cell, bool *ended_on)
{
    uint64_t reach;
    if (game->won || !game_cell_present(game, cell)) return false;
    if (game->history_len == HISTORY_CAP) {
        memmove(game->history, game->history + 1,
                sizeof game->history - sizeof game->history[0]);
        game->history_len--;
    }
    game->history[game->history_len++] = game->board;
    reach = rules_reach(&game->puzzle.rules, cell);
    (void)rules_press(&game->puzzle.rules, &game->board, cell);
    game->moves++;
    game->focus_cell = cell;
    game->bounce[cell] = 1.0f;
    if (game->hint_cell == cell) game->hint_cell = -1;
    schedule_ripple(game, cell, reach);
    if (ended_on != NULL) *ended_on = game->board.v[cell] != 0u;
    if (rules_board_dark(&game->puzzle.rules, &game->board)) {
        game->won = true;
        game->win_time = 0.0;
        game->hint_cell = -1;
    }
    return true;
}

bool game_undo(Game *game)
{
    const PuzzleRules *r = &game->puzzle.rules;
    if (game->won || game->history_len <= 0) return false;
    game->board = game->history[--game->history_len];
    if (game->moves > 0) game->moves--;
    /* Undo resolves immediately: every cell shows its restored state. */
    for (int i = 0; i < r->w * r->h; i++) game->delay[i] = 0.0f;
    game->hint_cell = -1;
    return true;
}

int game_hint(Game *game)
{
    uint8_t presses[MAX_CELLS];
    const PuzzleRules *r = &game->puzzle.rules;
    int best = -1;
    int best_distance = 1 << 30;
    int fx;
    int fy;
    if (game->won) return -1;
    if (rules_solve(r, &game->board, presses, NULL) <= 0) return -1;
    fx = game->focus_cell >= 0 ? game->focus_cell % r->w : r->w / 2;
    fy = game->focus_cell >= 0 ? game->focus_cell / r->w : r->h / 2;
    for (int i = 0; i < r->w * r->h; i++) {
        int dx = i % r->w - fx;
        int dy = i / r->w - fy;
        if (presses[i] == 0u) continue;
        if (dx * dx + dy * dy < best_distance) {
            best_distance = dx * dx + dy * dy;
            best = i;
        }
    }
    if (best >= 0) {
        game->hint_cell = best;
        game->hint_time = 0.0;
        game->hints++;
    }
    return best;
}

void game_move_focus(Game *game, int dx, int dy)
{
    const PuzzleRules *r = &game->puzzle.rules;
    int col = game->focus_cell >= 0 ? game->focus_cell % r->w : 0;
    int row = game->focus_cell >= 0 ? game->focus_cell / r->w : 0;
    /* Step over holes; give up after a full lap. */
    for (int step = 0; step < MAX_BOARD; step++) {
        col = (col + dx + r->w) % r->w;
        row = (row + dy + r->h) % r->h;
        if (rules_has_cell(r, row * r->w + col)) break;
    }
    if (rules_has_cell(r, row * r->w + col)) game->focus_cell = row * r->w + col;
    game->keyboard_focus = true;
}

uint64_t game_update(Game *game, double dt, bool reduced_motion,
                     uint64_t *went_dark)
{
    const PuzzleRules *r = &game->puzzle.rules;
    uint64_t changed = 0u;
    float ease = reduced_motion ? 1.0f : (float)(1.0 - exp(-dt * 16.0));
    if (went_dark != NULL) *went_dark = 0u;
    game->pulse += dt;
    if (game->pulse > 1000.0) game->pulse -= 1000.0;
    if (game->won) game->win_time += dt;
    else if (game->mode != MODE_DEMO) game->elapsed += dt;
    game->hint_time += dt;
    for (int i = 0; i < r->w * r->h; i++) {
        float target;
        if (game->visual[i] != game->board.v[i]) {
            game->delay[i] -= (float)dt;
            if (reduced_motion || game->delay[i] <= 0.0f) {
                game->delay[i] = 0.0f;
                game->visual[i] = game->board.v[i];
                game->bounce[i] = fmaxf(game->bounce[i], 0.7f);
                changed |= UINT64_C(1) << i;
                if (game->visual[i] == 0u && went_dark != NULL)
                    *went_dark |= UINT64_C(1) << i;
            }
        }
        target = (float)game->visual[i] / (float)(r->states - 1);
        game->glow[i] += (target - game->glow[i]) * ease;
        game->bounce[i] -= (float)dt * 6.0f;
        if (game->bounce[i] < 0.0f) game->bounce[i] = 0.0f;
    }
    return changed;
}

GameRect board_cell_rect(const PuzzleRules *rules, GameRect area, int cell)
{
    int cols = rules->w;
    int rows = rules->h;
    int size = 68;
    int gap;
    int span_w;
    int span_h;
    GameRect rect = {0, 0, 0, 0};
    /* Largest cell (<= 68) whose grid with a proportional gap fits. */
    for (; size > 6; size--) {
        gap = imaxi(3, size / 7);
        if (cols * size + (cols - 1) * gap <= area.w &&
            rows * size + (rows - 1) * gap <= area.h)
            break;
    }
    gap = imaxi(3, size / 7);
    span_w = cols * size + (cols - 1) * gap;
    span_h = rows * size + (rows - 1) * gap;
    if (cell < 0 || cell >= cols * rows) return rect;
    rect.x = area.x + (area.w - span_w) / 2 + (cell % cols) * (size + gap);
    rect.y = area.y + (area.h - span_h) / 2 + (cell / cols) * (size + gap);
    rect.w = size;
    rect.h = size;
    return rect;
}

int board_cell_at(const PuzzleRules *rules, GameRect area, int x, int y)
{
    for (int cell = 0; cell < rules->w * rules->h; cell++) {
        GameRect r;
        if (!rules_has_cell(rules, cell)) continue;
        r = board_cell_rect(rules, area, cell);
        if (x >= r.x && x < r.x + r.w && y >= r.y && y < r.y + r.h)
            return cell;
    }
    return -1;
}

bool game_selftest(void)
{
    Game game;
    Puzzle puzzle;
    bool ended_on = false;
    int hint;
    int guard = 0;
    uint64_t dark = 0u;
    GameRect area = {0, 0, 300, 300};

    if (!levels_campaign(5, &puzzle)) return false;   /* 5x5 classic */
    memset(&game, 0, sizeof game);
    game_start(&game, MODE_CAMPAIGN, 5, &puzzle);
    if (game.focus_cell != 12 || game.moves != 0 || game.won) return false;

    /* Press twice is identity; undo restores, moves count back. */
    if (!game_press(&game, 12, &ended_on) || !game_press(&game, 12, &ended_on) ||
        !rules_board_equal(&puzzle.rules, &game.board, &puzzle.start) ||
        game.moves != 2)
        return false;
    if (!game_undo(&game) || game.moves != 1 || !game_undo(&game) ||
        game.moves != 0 || game_undo(&game))
        return false;

    /* The ripple shows neighbours after the pressed cell. */
    game_press(&game, 12, &ended_on);
    (void)game_update(&game, 0.001, false, &dark);
    if (game.visual[12] != game.board.v[12] ||
        game.visual[13] == game.board.v[13])
        return false;
    (void)game_update(&game, 0.1, false, &dark);
    if (game.visual[13] != game.board.v[13]) return false;
    game_restart(&game);

    /* Following hints solves the puzzle in exactly par presses. */
    while (!game.won && guard++ < 64) {
        hint = game_hint(&game);
        if (hint < 0 || !game_press(&game, hint, NULL)) return false;
    }
    if (!game.won || game.moves != puzzle.par || game.hints != puzzle.par)
        return false;
    if (game_press(&game, 0, NULL) || game_hint(&game) != -1) return false;

    /* Shaped boards: focus skips holes, holes are not hit. */
    if (!levels_campaign(15, &puzzle)) return false;   /* hedge maze */
    game_start(&game, MODE_CAMPAIGN, 15, &puzzle);
    if (!game_cell_present(&game, game.focus_cell)) return false;
    game.focus_cell = 5;   /* left column, row 1 */
    game_move_focus(&game, 1, 0);
    if (game.focus_cell != 9) return false;  /* skips three holes */
    if (board_cell_at(&puzzle.rules, area, 150, 150) != 12) return false;
    {
        GameRect hole = board_cell_rect(&puzzle.rules, area, 6);
        if (board_cell_at(&puzzle.rules, area, hole.x + 2, hole.y + 2) != -1)
            return false;
    }
    return true;
}

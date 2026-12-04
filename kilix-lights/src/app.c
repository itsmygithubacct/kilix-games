/* app.c - screen flow, input, progression and effects triggers.
 * Contract: src/app.h. Drawing lives in src/view.c. */
#include "app.h"

#include "art.h"
#include "draw.h"
#include "sound.h"

#include <math.h>
#include <stdio.h>
#include <string.h>
#include <time.h>

enum {
    DEMO_IDLE_SECONDS = 25,
    DEMO_PUZZLES = 3,
    DATE_CHECK_SECONDS = 20,
    SAVE_RETRY_SECONDS = 30,
    RUSH_HINT_PENALTY = 5
};

static const double RESULT_DELAY = 0.9;   /* cascade before the panel */
/* Ignore keys briefly after a screen appears, for terminals that resend a
 * held key as new presses instead of marking them as repeats. */
static const double TITLE_ESC_GRACE = 0.7;
static const double ESC_QUIET_GAP = 0.25;
static const double RESULT_KEY_GRACE = 0.4;
static const double STAR_TIMES[3] = {0.35, 0.65, 0.95};

/* ---------------------------------------------------------------- utils */

static bool in_rect(GameRect r, int x, int y)
{
    return x >= r.x && x < r.x + r.w && y >= r.y && y < r.y + r.h;
}

static GameRect rect(int x, int y, int w, int h)
{
    GameRect r = {x, y, w, h};
    return r;
}

GameRect app_board_area(void)
{
    return rect(BOARD_PANEL_X + 14, BOARD_PANEL_Y + 34, BOARD_PANEL_W - 28,
                BOARD_PANEL_H - 46);
}

/* The Daily puzzle follows the UTC calendar, so every player in every time
 * zone gets the same puzzle at the same moment (it changes at 00:00 UTC). */
uint32_t app_utc_date(time_t when)
{
    struct tm parts;
    if (gmtime_r(&when, &parts) == NULL) return 20260101u;
    return (uint32_t)(parts.tm_year + 1900) * 10000u +
           (uint32_t)(parts.tm_mon + 1) * 100u + (uint32_t)parts.tm_mday;
}

static uint32_t current_date(void)
{
    return app_utc_date(time(NULL));
}

static void toast(App *app, const char *text)
{
    snprintf(app->toast, sizeof app->toast, "%s", text);
    app->toast_time = 2.6;
}

static void apply_audio_settings(const App *app)
{
    sound_set_volumes(app->settings.master, app->settings.sfx,
                      app->settings.music);
    sound_set_enabled(!app->settings.muted);
}

static void save_settings(App *app)
{
    if (app->persist && !app->keep_settings_file)
        (void)save_store_settings(&app->settings, app->data_dir);
}

static void save_progress(App *app)
{
    if (!app->persist || app->keep_progress_file || !app->progress_dirty)
        return;
    if (save_store_progress(&app->progress, app->data_dir)) {
        app->progress_dirty = false;
        app->save_retry = 0.0;
    } else {
        /* A read-only or full disk: try again later, not every frame. */
        app->save_retry = SAVE_RETRY_SECONDS;
    }
}

void app_save(App *app)
{
    save_settings(app);
    app->progress_dirty = true;
    save_progress(app);
}

Backdrop app_backdrop(const App *app)
{
    Screen screen = app->screen;
    if ((screen == SCREEN_HELP || screen == SCREEN_SETTINGS) &&
        app->back_to_pause)
        screen = SCREEN_PLAY;
    if (screen == SCREEN_LEVELS)
        return (Backdrop)(BACKDROP_WORKSHOP + app->chapter);
    if (screen == SCREEN_PLAY) {
        const PuzzleRules *r = &app->game.puzzle.rules;
        if (app->game.mode == MODE_CAMPAIGN)
            return (Backdrop)(BACKDROP_WORKSHOP +
                              app->game.level / LEVELS_PER_CHAPTER);
        if (app->game.mode == MODE_DEMO)
            return (Backdrop)(BACKDROP_WORKSHOP +
                              app->demo_count % CHAPTER_COUNT);
        if (r->states == 3) return BACKDROP_THEATRE;
        if (r->wrap) return BACKDROP_POWER;
        if (r->wiring != WIRE_PLUS) return BACKDROP_OBSERVATORY;
        if (rules_present(r) != rules_cells(r)) return BACKDROP_GREENHOUSE;
        return app->game.mode == MODE_DAILY ? BACKDROP_GREENHOUSE :
                                              BACKDROP_WORKSHOP;
    }
    return BACKDROP_TITLE;
}

/* ------------------------------------------------------------ buttons */

static Button *add(Button *out, int *count, int capacity, int id, GameRect r,
                   const char *label, int focus_index)
{
    Button *b;
    if (*count >= capacity) return NULL;
    b = &out[(*count)++];
    memset(b, 0, sizeof *b);
    b->id = id;
    b->rect = r;
    snprintf(b->label, sizeof b->label, "%s", label != NULL ? label : "");
    b->focus_index = focus_index;
    b->enabled = true;
    return b;
}

static const char *const title_labels[TITLE_MENU_ITEMS] = {
    "CAMPAIGN", "QUICK PLAY", "DAILY PUZZLE", "RUSH", "STATS", "SETTINGS",
    "HELP", "QUIT"
};

static bool campaign_has_next(const App *app)
{
    int next = app->game.level + 1;
    return app->game.mode == MODE_CAMPAIGN && next < LEVEL_COUNT &&
           progress_level_unlocked(&app->progress, next);
}

static const char *const settings_labels[SETTINGS_ROWS] = {
    "MASTER VOLUME", "EFFECTS VOLUME", "MUSIC VOLUME", "SOUND", "ANIMATION",
    "SCREEN SHAKE", "SHOW TIMER", "TITLE DEMO", "RESET PROGRESS"
};

int app_buttons(const App *app, Button *out, int capacity)
{
    return app_buttons_layer(app, app->overlay != OVERLAY_NONE ? 1 : 0, out,
                             capacity);
}

static int overlay_buttons(const App *app, Button *out, int capacity)
{
    int n = 0;
    Button *b;

    if (app->overlay == OVERLAY_CONFIRM) {
        add(out, &n, capacity, BTN_YES, rect(222, 214, 90, 26), "YES", 0);
        add(out, &n, capacity, BTN_NO, rect(328, 214, 90, 26), "NO", 1);
        return n;
    }
    if (app->screen == SCREEN_PLAY && app->overlay == OVERLAY_PAUSE) {
        static const struct { int id; const char *label; } items[] = {
            {BTN_RESUME, "RESUME"}, {BTN_RESTART, "RESTART"},
            {BTN_PAUSE_HELP, "HELP"}, {BTN_PAUSE_SETTINGS, "SETTINGS"},
            {BTN_TO_TITLE, "QUIT TO TITLE"}
        };
        for (int i = 0; i < 5; i++) {
            b = add(out, &n, capacity, items[i].id,
                    rect(156, 124 + i * 32, 140, 26), items[i].label, i);
            /* A solved Rush board is already banked: it cannot be replayed. */
            if (b != NULL && items[i].id == BTN_RESTART)
                b->enabled = !(app->game.mode == MODE_RUSH && app->game.won);
        }
        return n;
    }
    if (app->screen == SCREEN_PLAY && app->overlay == OVERLAY_RESULT) {
        int y = 266;
        if (app->game.mode == MODE_CAMPAIGN) {
            const char *next_label =
                (app->game.level + 1) % LEVELS_PER_CHAPTER == 0 ?
                "NEXT ROOM" : "NEXT";
            b = add(out, &n, capacity, BTN_NEXT, rect(88, y, 88, 26),
                    next_label, 0);
            if (b != NULL) b->enabled = campaign_has_next(app);
            add(out, &n, capacity, BTN_RETRY, rect(182, y, 88, 26), "RETRY", 1);
            add(out, &n, capacity, BTN_RESULT_MENU, rect(276, y, 88, 26),
                "LEVELS", 2);
        } else if (app->game.mode == MODE_QUICK) {
            add(out, &n, capacity, BTN_NEW, rect(88, y, 88, 26), "NEW", 0);
            add(out, &n, capacity, BTN_RETRY, rect(182, y, 88, 26), "RETRY", 1);
            add(out, &n, capacity, BTN_RESULT_MENU, rect(276, y, 88, 26),
                "MENU", 2);
        } else {
            add(out, &n, capacity, BTN_RETRY, rect(135, y, 88, 26), "RETRY", 0);
            add(out, &n, capacity, BTN_RESULT_MENU, rect(229, y, 88, 26),
                "MENU", 1);
        }
        return n;
    }
    return n;
}

static int screen_buttons(const App *app, Button *out, int capacity)
{
    int n = 0;
    Button *b;

    switch (app->screen) {
    case SCREEN_TITLE:
        if (app->demo) break;
        for (int i = 0; i < TITLE_MENU_ITEMS; i++)
            add(out, &n, capacity, BTN_CAMPAIGN + i,
                rect(436, 160 + i * 27, 172, 23), title_labels[i], i);
        break;
    case SCREEN_PLAY: {
        bool demo = app->game.mode == MODE_DEMO;
        int y = 250;
        if (demo) break;
        b = add(out, &n, capacity, BTN_HINT, rect(SIDE_X + 10, y, 77, 24),
                "T HINT", 0);
        if (b != NULL) b->enabled = !app->game.won;
        b = add(out, &n, capacity, BTN_UNDO, rect(SIDE_X + 91, y, 77, 24),
                "U UNDO", 1);
        if (b != NULL) b->enabled = app->game.history_len > 0 && !app->game.won;
        b = add(out, &n, capacity, BTN_RESET, rect(SIDE_X + 10, y + 28, 77, 24),
                "R RESET", 2);
        if (b != NULL) b->enabled = app->game.moves > 0 && !app->game.won;
        b = add(out, &n, capacity, BTN_NEW, rect(SIDE_X + 91, y + 28, 77, 24),
                "N NEW", 3);
        if (b != NULL) b->enabled = app->game.mode == MODE_QUICK;
        add(out, &n, capacity, BTN_MENU, rect(SIDE_X + 10, y + 56, 158, 24),
            "ESC MENU", 4);
        break;
    }
    case SCREEN_LEVELS:
        for (int c = 0; c < CHAPTER_COUNT; c++) {
            static const char *const tabs[CHAPTER_COUNT] = {
                "WORKSHOP", "GREENHOUSE", "OBSERVATORY", "THEATRE", "POWERHOUSE"
            };
            b = add(out, &n, capacity, BTN_CHAPTER0 + c,
                    rect(22 + c * 120, 10, 116, 26), tabs[c], -1);
            if (b != NULL) {
                b->enabled = progress_chapter_unlocked(&app->progress, c);
                b->active = c == app->chapter;
                b->style = 1;
            }
        }
        for (int i = 0; i < LEVELS_PER_CHAPTER; i++) {
            int level = app->chapter * LEVELS_PER_CHAPTER + i;
            b = add(out, &n, capacity, BTN_LEVEL0 + i,
                    rect(22 + (i % 5) * 121, 104 + (i / 5) * 128, 112, 120),
                    levels_name(level), i);
            if (b != NULL) {
                b->enabled = progress_level_unlocked(&app->progress, level);
                b->style = 1;
            }
        }
        add(out, &n, capacity, BTN_BACK, rect(22, 364, 96, 26), "ESC BACK",
            LEVELS_PER_CHAPTER);
        break;
    case SCREEN_QUICK:
        for (int row = 0; row < 3; row++) {
            int y = 104 + row * 46;
            b = add(out, &n, capacity, BTN_QROW0 + row, rect(80, y, 280, 34), "",
                    row);
            if (b != NULL) b->style = 1;
            b = add(out, &n, capacity, BTN_QLEFT0 + row, rect(196, y + 5, 24, 24),
                    "", -1);
            if (b != NULL) b->style = 2;
            b = add(out, &n, capacity, BTN_QRIGHT0 + row,
                    rect(332, y + 5, 24, 24), "", -1);
            if (b != NULL) b->style = 2;
        }
        add(out, &n, capacity, BTN_START, rect(250, 312, 140, 28),
            "ENTER START", 3);
        add(out, &n, capacity, BTN_BACK, rect(80, 312, 96, 28), "ESC BACK", 4);
        break;
    case SCREEN_SETTINGS:
        for (int row = 0; row < SETTINGS_ROWS; row++) {
            int y = 72 + row * 26;
            b = add(out, &n, capacity, BTN_SROW0 + row, rect(110, y, 420, 24),
                    settings_labels[row], row);
            if (b != NULL) b->style = 1;
            if (row == SETTINGS_ROWS - 1) continue;
            b = add(out, &n, capacity, BTN_SLEFT0 + row, rect(352, y, 22, 24),
                    "", -1);
            if (b != NULL) b->style = 2;
            b = add(out, &n, capacity, BTN_SRIGHT0 + row, rect(504, y, 22, 24),
                    "", -1);
            if (b != NULL) b->style = 2;
        }
        add(out, &n, capacity, BTN_BACK, rect(272, 340, 96, 26), "ESC BACK",
            SETTINGS_ROWS);
        break;
    case SCREEN_STATS:
        add(out, &n, capacity, BTN_BACK, rect(272, 340, 96, 26), "ESC BACK", 0);
        break;
    case SCREEN_HELP:
        b = add(out, &n, capacity, BTN_HELP_PREV, rect(60, 340, 96, 26),
                "< PREV", 0);
        if (b != NULL) b->enabled = app->help_page > 0;
        add(out, &n, capacity, BTN_BACK, rect(272, 340, 96, 26), "ESC BACK", 1);
        b = add(out, &n, capacity, BTN_HELP_NEXT, rect(484, 340, 96, 26),
                "NEXT >", 2);
        if (b != NULL) b->enabled = app->help_page < HELP_PAGES - 1;
        break;
    case SCREEN_RUSH_END:
        add(out, &n, capacity, BTN_RUSH_AGAIN, rect(214, 318, 100, 28),
            "AGAIN", 0);
        add(out, &n, capacity, BTN_RESULT_MENU, rect(326, 318, 100, 28),
            "MENU", 1);
        break;
    default:
        break;
    }
    return n;
}

int app_buttons_layer(const App *app, int layer, Button *out, int capacity)
{
    return layer == 0 ? screen_buttons(app, out, capacity) :
                        overlay_buttons(app, out, capacity);
}

static int focus_count(const App *app)
{
    Button buttons[MAX_BUTTONS];
    int n = app_buttons(app, buttons, MAX_BUTTONS);
    int count = 0;
    for (int i = 0; i < n; i++)
        if (buttons[i].focus_index >= 0) count++;
    return count;
}

static int button_for_focus(const App *app, int focus, Button *found)
{
    Button buttons[MAX_BUTTONS];
    int n = app_buttons(app, buttons, MAX_BUTTONS);
    for (int i = 0; i < n; i++)
        if (buttons[i].focus_index == focus) {
            if (found != NULL) *found = buttons[i];
            return buttons[i].id;
        }
    return BTN_NONE;
}

static bool button_enabled(const App *app, int id)
{
    Button buttons[MAX_BUTTONS];
    int n = app_buttons(app, buttons, MAX_BUTTONS);
    for (int i = 0; i < n; i++)
        if (buttons[i].id == id) return buttons[i].enabled;
    return false;
}

int app_target_at(const App *app, int x, int y)
{
    Button buttons[MAX_BUTTONS];
    int n = app_buttons(app, buttons, MAX_BUTTONS);
    /* Arrows sit on top of their rows: test them first. */
    for (int pass = 0; pass < 2; pass++)
        for (int i = 0; i < n; i++) {
            if ((buttons[i].style == 2) != (pass == 0)) continue;
            if (in_rect(buttons[i].rect, x, y)) return buttons[i].id;
        }
    if (app->screen == SCREEN_PLAY && app->overlay == OVERLAY_NONE &&
        app->game.mode != MODE_DEMO && !app->game.won) {
        const PuzzleRules *r = &app->game.puzzle.rules;
        GameRect area = app_board_area();
        for (int cell = 0; cell < r->w * r->h; cell++) {
            GameRect c;
            if (!rules_has_cell(r, cell)) continue;
            c = board_cell_rect(r, area, cell);
            if (art_switch_hit(c.x, c.y, c.w, x, y)) return cell;
        }
    }
    return BTN_NONE;
}

/* --------------------------------------------------------- transitions */

static void begin_screen(App *app, Screen screen)
{
    app->screen = screen;
    app->overlay = OVERLAY_NONE;
    app->screen_time = 0.0;
    app->hover_target = BTN_NONE;
    app->captured_target = BTN_NONE;
}

typedef void (*Action)(App *app, int arg);

static void transition(App *app, Action action, int arg)
{
    if (app->settings.reduced_motion || app->fade_phase != 0) {
        if (app->fade_phase != 0) {
            /* Collapse an in-flight fade: finish it, then act. */
            app->fade_phase = 0;
            app->fade = 0.0;
        }
        action(app, arg);
        return;
    }
    app->fade_phase = 1;
    app->fade_action = action;
    app->fade_arg = arg;
}

static void act_open(App *app, int screen)
{
    begin_screen(app, (Screen)screen);
    if (screen == SCREEN_TITLE) {
        app->focus = 0;
        app->idle = 0.0;
        app->demo = false;
    } else if (screen == SCREEN_LEVELS) {
        app->focus = app->level_focus;
    } else if (screen == SCREEN_HELP) {
        app->focus = 2;
        app->help_time = 0.0;
    } else {
        app->focus = 0;
    }
}

void app_open(App *app, Screen screen)
{
    act_open(app, (int)screen);
}

static void go(App *app, Screen screen)
{
    transition(app, act_open, (int)screen);
}

/* ---------------------------------------------------------- play modes */

static void enter_play(App *app, PlayMode mode, int level, const Puzzle *p)
{
    game_start(&app->game, mode, level, p);
    begin_screen(app, SCREEN_PLAY);
    app->result_stars = 0;
    app->result_record = false;
    app->result_time = 0.0;
    app->unlocked_chapter = -1;
    app->game.keyboard_focus = app->keyboard_mode;
    fx_clear(&app->fx);
}

void app_start_campaign(App *app, int level)
{
    Puzzle puzzle;
    if (!levels_campaign(level, &puzzle)) return;
    app->chapter = level / LEVELS_PER_CHAPTER;
    app->level_focus = level % LEVELS_PER_CHAPTER;
    enter_play(app, MODE_CAMPAIGN, level, &puzzle);
}

void app_start_quick(App *app)
{
    Puzzle puzzle;
    app->seed = app->seed * 1664525u + 1013904223u;
    levels_quick(app->settings.quick_size, app->settings.quick_wiring,
                 app->settings.quick_difficulty, app->seed, &puzzle);
    enter_play(app, MODE_QUICK, 0, &puzzle);
}

void app_start_daily(App *app)
{
    Puzzle puzzle;
    app->daily_day = app->today;
    levels_daily(app->daily_day, &puzzle);
    enter_play(app, MODE_DAILY, 0, &puzzle);
}

void app_start_rush(App *app)
{
    Puzzle puzzle;
    app->seed = app->seed * 1664525u + 1013904223u;
    levels_rush(0, app->seed, &puzzle);
    enter_play(app, MODE_RUSH, 0, &puzzle);
    app->rush_left = RUSH_SECONDS;
    app->rush_score = 0;
    app->rush_solved = 0;
    app->rush_rank = -1;
    app->rush_popup = 0.0;
    app->rush_next = 0.0;
}

static void demo_puzzle(App *app)
{
    static const int picks[CHAPTER_COUNT] = {7, 17, 26, 35, 44};
    Puzzle puzzle;
    int level = picks[app->demo_count % CHAPTER_COUNT];
    if (!levels_campaign(level, &puzzle)) return;
    enter_play(app, MODE_DEMO, level, &puzzle);
    app->demo_timer = -0.8;
}

void app_start_demo(App *app)
{
    app->demo = true;
    app->demo_count = (int)(app->seed % CHAPTER_COUNT);
    app->demo_played = 0;
    demo_puzzle(app);
}

static void act_campaign(App *app, int level) { app_start_campaign(app, level); }
static void act_quick(App *app, int arg) { (void)arg; app_start_quick(app); }
static void act_daily(App *app, int arg) { (void)arg; app_start_daily(app); }
static void act_rush(App *app, int arg) { (void)arg; app_start_rush(app); }
static void act_demo(App *app, int arg) { (void)arg; app_start_demo(app); }

static void act_rush_end(App *app, int arg)
{
    (void)arg;
    begin_screen(app, SCREEN_RUSH_END);
    app->focus = 0;
}

void app_finish_rush(App *app)
{
    app->rush_left = 0.0;
    app->rush_rank = progress_record_rush(&app->progress,
                                          (uint32_t)app->rush_score,
                                          app->rush_solved, app->today);
    app->progress_dirty = true;
    save_progress(app);
    sound_play(app->rush_rank == 0 ? CUE_UNLOCK : CUE_SOLVE, 0.8f, 1.0f, 0.0f);
    transition(app, act_rush_end, 0);
}

static void stop_demo(App *app)
{
    app->demo = false;
    act_open(app, SCREEN_TITLE);
}

/* -------------------------------------------------------------- winning */

static void celebrate(App *app)
{
    const PuzzleRules *r = &app->game.puzzle.rules;
    GameRect area = app_board_area();
    uint32_t accent = levels_chapter(app_backdrop(app) - BACKDROP_WORKSHOP)->accent;
    if (app->settings.reduced_motion) return;
    for (int i = 0; i < r->w * r->h; i++) {
        GameRect c;
        if (!rules_has_cell(r, i)) continue;
        c = board_cell_rect(r, area, i);
        fx_motes(&app->fx, (float)(c.x + c.w / 2), (float)(c.y + c.h / 2), 2,
                 accent);
    }
    if (app->settings.shake) fx_shake(&app->fx, 3.0f);
}

static void on_win(App *app)
{
    Game *g = &app->game;
    Progress *p = &app->progress;
    int chapter;
    bool before;

    celebrate(app);
    if (g->mode == MODE_DEMO) {
        sound_play(CUE_SOLVE, 0.5f, 1.0f, 0.0f);
        return;
    }
    p->solved_total++;
    p->presses_total += (uint32_t)g->moves;
    p->hints_total += (uint32_t)g->hints;
    if (g->moves <= g->puzzle.par && g->hints == 0) p->perfect_total++;
    app->progress_dirty = true;

    if (g->mode == MODE_RUSH) {
        int points = levels_rush_points(g->puzzle.par, g->moves);
        app->rush_score += points;
        app->rush_solved++;
        app->rush_left += RUSH_SOLVE_BONUS_SECONDS;
        app->rush_last_points = points;
        app->rush_popup = 1.4;
        app->rush_next = 0.75;
        sound_play(CUE_STAR, 0.8f, 1.0f + 0.04f * (float)imini(8, app->rush_solved),
                   0.0f);
        return;
    }

    sound_play(CUE_SOLVE, 0.9f, 1.0f, 0.0f);
    app->result_stars = levels_stars(g->puzzle.par, g->moves, g->hints);
    app->result_time = -RESULT_DELAY;
    app->result_record = false;
    app->unlocked_chapter = -1;
    app->overlay = OVERLAY_RESULT;
    app->overlay_focus = 0;

    switch (g->mode) {
    case MODE_CAMPAIGN: {
        uint16_t previous = p->best_moves[g->level];
        chapter = g->level / LEVELS_PER_CHAPTER;
        before = progress_chapter_unlocked(p, chapter + 1);
        (void)progress_record_level(p, g->level, g->moves, app->result_stars);
        app->result_record = previous != 0u && g->moves < previous;
        if (!before && progress_chapter_unlocked(p, chapter + 1)) {
            char line[48];
            app->unlocked_chapter = chapter + 1;
            snprintf(line, sizeof line, "UNLOCKED: %s",
                     levels_chapter(chapter + 1)->name);
            toast(app, line);
        }
        if (!campaign_has_next(app)) app->overlay_focus = 1;
        break;
    }
    case MODE_QUICK: {
        uint16_t *best = &p->quick_best[g->puzzle.rules.w - 3]
                                       [app->settings.quick_wiring];
        int score = imaxi(0, g->moves - g->puzzle.par) + 1;
        if (app->settings.quick_wiring == QUICK_WRAP)
            best = &p->quick_best[app->settings.quick_size - 3][QUICK_WRAP];
        if (*best == 0u || score < *best) {
            app->result_record = *best != 0u;
            *best = (uint16_t)score;
        }
        break;
    }
    case MODE_DAILY: {
        /* Credit the day the puzzle belongs to, even past midnight. */
        bool first = p->daily_last != app->daily_day;
        uint16_t previous = first ? 0u : p->daily_best_moves;
        progress_record_daily(p, app->daily_day, g->moves);
        app->result_record = !first && g->moves < previous;
        break;
    }
    default:
        break;
    }
    save_progress(app);
}

/* ------------------------------------------------------------ actions */

static void press_cell(App *app, int cell)
{
    bool ended_on = false;
    if (!game_press(&app->game, cell, &ended_on)) return;
    sound_play_switch(ended_on);
    if (app->game.won) on_win(app);
}

static void hint(App *app)
{
    int cell;
    if (app->game.won || app->game.mode == MODE_DEMO) return;
    cell = game_hint(&app->game);
    if (cell < 0) {
        sound_play(CUE_DENY, 0.7f, 1.0f, 0.0f);
        return;
    }
    if (app->game.mode == MODE_RUSH) {
        /* The penalty can bring the clock down to its last second, but
         * never puts time back. */
        app->rush_left = fmin(app->rush_left,
                              fmax(1.0, app->rush_left - RUSH_HINT_PENALTY));
    }
    app->game.focus_cell = cell;
    sound_play(CUE_HINT, 0.7f, 1.0f, 0.0f);
}

static void adjust_quick(App *app, int row, int dir)
{
    Settings *s = &app->settings;
    if (row == 0)
        s->quick_size = (uint8_t)(3 + (s->quick_size - 3 + dir + 5) % 5);
    else if (row == 1)
        s->quick_wiring = (uint8_t)((s->quick_wiring + dir + QUICK_WIRING_COUNT) %
                                    QUICK_WIRING_COUNT);
    else if (row == 2)
        s->quick_difficulty = (uint8_t)((s->quick_difficulty + dir + DIFF_COUNT) %
                                        DIFF_COUNT);
    sound_play(CUE_UI_MOVE, 0.8f, dir > 0 ? 1.1f : 0.95f, 0.0f);
}

static void adjust_setting(App *app, int row, int dir)
{
    Settings *s = &app->settings;
    uint8_t *volume = row == 0 ? &s->master : (row == 1 ? &s->sfx :
                      (row == 2 ? &s->music : NULL));
    if (volume != NULL) {
        int v = iclampi(*volume + dir, 0, VOLUME_STEPS);
        if (v == *volume) {
            sound_play(CUE_DENY, 0.5f, 1.0f, 0.0f);
            return;
        }
        *volume = (uint8_t)v;
    } else if (row == 3) {
        s->muted = !s->muted;
    } else if (row == 4) {
        s->reduced_motion = !s->reduced_motion;
        if (s->reduced_motion) fx_clear(&app->fx);
    } else if (row == 5) {
        s->shake = !s->shake;
    } else if (row == 6) {
        s->show_timer = !s->show_timer;
    } else if (row == 7) {
        s->attract = !s->attract;
    } else {
        return;
    }
    apply_audio_settings(app);
    sound_play(CUE_UI_MOVE, 0.8f, dir > 0 ? 1.1f : 0.95f, 0.0f);
    save_settings(app);
}

static void open_aside(App *app, Screen screen)
{
    /* Help and settings return to wherever they were opened from. */
    app->back_to_pause = app->screen == SCREEN_PLAY;
    app->back_screen = app->screen;
    if (screen == SCREEN_HELP) app->help_page = 0;
    act_open(app, (int)screen);
}

static void close_aside(App *app)
{
    if (app->back_to_pause) {
        app->back_to_pause = false;
        app->screen = SCREEN_PLAY;
        app->overlay = OVERLAY_PAUSE;
        app->overlay_focus = 0;
        return;
    }
    act_open(app, app->back_screen == SCREEN_SETTINGS ||
                  app->back_screen == SCREEN_HELP ? SCREEN_TITLE :
                  app->back_screen);
}

static void act_levels_from_result(App *app, int arg)
{
    (void)arg;
    act_open(app, SCREEN_LEVELS);
}

static void activate(App *app, int id)
{
    Game *g = &app->game;
    if (id >= 0 && id < MAX_CELLS) {
        press_cell(app, id);
        return;
    }
    if (!button_enabled(app, id)) {
        sound_play(CUE_DENY, 0.6f, 1.0f, 0.0f);
        return;
    }
    if (id != BTN_QUIT) {
        sound_play(id == BTN_BACK || id == BTN_RESUME || id == BTN_NO ?
                   CUE_UI_BACK : CUE_UI_SELECT, 0.8f, 1.0f, 0.0f);
    }
    switch (id) {
    case BTN_CAMPAIGN:
        app->chapter = 0;
        for (int c = CHAPTER_COUNT - 1; c >= 0; c--)
            if (progress_chapter_unlocked(&app->progress, c)) {
                app->chapter = c;
                break;
            }
        /* Focus the first unsolved level of the newest chapter. */
        app->level_focus = 0;
        for (int i = 0; i < LEVELS_PER_CHAPTER; i++)
            if (app->progress.stars[app->chapter * LEVELS_PER_CHAPTER + i] == 0u) {
                app->level_focus = i;
                break;
            }
        go(app, SCREEN_LEVELS);
        break;
    case BTN_QUICK: go(app, SCREEN_QUICK); break;
    case BTN_DAILY: transition(app, act_daily, 0); break;
    case BTN_RUSH: transition(app, act_rush, 0); break;
    case BTN_STATS: go(app, SCREEN_STATS); break;
    case BTN_SETTINGS: open_aside(app, SCREEN_SETTINGS); break;
    case BTN_HELP: open_aside(app, SCREEN_HELP); break;
    case BTN_QUIT: break;   /* handled by the caller */

    case BTN_HINT: hint(app); break;
    case BTN_UNDO:
        if (!game_undo(g)) sound_play(CUE_DENY, 0.6f, 1.0f, 0.0f);
        break;
    case BTN_RESET: game_restart(g); break;
    case BTN_NEW:
        if (g->mode == MODE_QUICK) app_start_quick(app);
        break;
    case BTN_MENU:
        app->overlay = OVERLAY_PAUSE;
        app->overlay_focus = 0;
        break;

    case BTN_RESUME: app->overlay = OVERLAY_NONE; break;
    case BTN_RESTART:
        app->overlay = OVERLAY_NONE;
        game_restart(g);
        break;
    case BTN_PAUSE_HELP: open_aside(app, SCREEN_HELP); break;
    case BTN_PAUSE_SETTINGS: open_aside(app, SCREEN_SETTINGS); break;
    case BTN_TO_TITLE:
        if (g->mode == MODE_RUSH) {
            app->overlay = OVERLAY_NONE;
            app_finish_rush(app);
        } else {
            go(app, g->mode == MODE_CAMPAIGN ? SCREEN_LEVELS : SCREEN_TITLE);
        }
        break;

    case BTN_NEXT: transition(app, act_campaign, g->level + 1); break;
    case BTN_RETRY:
        app->overlay = OVERLAY_NONE;
        if (g->mode == MODE_DAILY || g->mode == MODE_CAMPAIGN ||
            g->mode == MODE_QUICK)
            game_restart(g);
        break;
    case BTN_RESULT_MENU:
        if (app->screen == SCREEN_RUSH_END) go(app, SCREEN_TITLE);
        else if (g->mode == MODE_CAMPAIGN)
            transition(app, act_levels_from_result, 0);
        else if (g->mode == MODE_QUICK) go(app, SCREEN_QUICK);
        else go(app, SCREEN_TITLE);
        break;

    case BTN_BACK:
        if (app->screen == SCREEN_SETTINGS || app->screen == SCREEN_HELP)
            close_aside(app);
        else go(app, SCREEN_TITLE);
        break;
    case BTN_START: transition(app, act_quick, 0); break;
    case BTN_HELP_PREV:
        if (app->help_page > 0) app->help_page--;
        app->help_time = 0.0;
        break;
    case BTN_HELP_NEXT:
        if (app->help_page < HELP_PAGES - 1) app->help_page++;
        app->help_time = 0.0;
        break;
    case BTN_RUSH_AGAIN: transition(app, act_rush, 0); break;
    case BTN_YES:
        progress_defaults(&app->progress);
        app->progress_dirty = true;
        app->keep_progress_file = false;   /* the player chose to replace it */
        save_progress(app);
        app->overlay = OVERLAY_NONE;
        toast(app, "PROGRESS RESET");
        break;
    case BTN_NO: app->overlay = OVERLAY_NONE; break;
    default:
        if (id >= BTN_CHAPTER0 && id <= BTN_CHAPTER_LAST) {
            app->chapter = id - BTN_CHAPTER0;
            app->level_focus = 0;
            app->focus = 0;
        } else if (id >= BTN_LEVEL0 && id <= BTN_LEVEL_LAST) {
            app->level_focus = id - BTN_LEVEL0;
            transition(app, act_campaign,
                       app->chapter * LEVELS_PER_CHAPTER + app->level_focus);
        } else if (id >= BTN_QLEFT0 && id <= BTN_QLEFT_LAST) {
            adjust_quick(app, id - BTN_QLEFT0, -1);
        } else if (id >= BTN_QRIGHT0 && id <= BTN_QRIGHT_LAST) {
            adjust_quick(app, id - BTN_QRIGHT0, 1);
        } else if (id >= BTN_QROW0 && id <= BTN_QROW_LAST) {
            adjust_quick(app, id - BTN_QROW0, 1);
        } else if (id >= BTN_SLEFT0 && id <= BTN_SLEFT_LAST) {
            adjust_setting(app, id - BTN_SLEFT0, -1);
        } else if (id >= BTN_SRIGHT0 && id <= BTN_SRIGHT_LAST) {
            adjust_setting(app, id - BTN_SRIGHT0, 1);
        } else if (id >= BTN_SROW0 && id <= BTN_SROW_LAST) {
            int row = id - BTN_SROW0;
            if (row == SETTINGS_ROWS - 1) {
                app->overlay = OVERLAY_CONFIRM;
                app->overlay_focus = 1;
            } else {
                adjust_setting(app, row, 1);
            }
        }
        break;
    }
}

/* -------------------------------------------------------------- input */

static bool key_is(uint32_t key, char lower)
{
    return key == (uint32_t)lower || key == (uint32_t)(lower - 'a' + 'A');
}

static int *focus_slot(App *app)
{
    return app->overlay != OVERLAY_NONE ? &app->overlay_focus : &app->focus;
}

static void move_focus(App *app, int delta)
{
    int count = focus_count(app);
    int *slot = focus_slot(app);
    if (count <= 0) return;
    *slot = (*slot + delta + count) % count;
    sound_play(CUE_UI_MOVE, 0.7f, 1.0f, 0.0f);
}

static void activate_focus(App *app)
{
    int id = button_for_focus(app, *focus_slot(app), NULL);
    if (id != BTN_NONE) activate(app, id);
}

static AppAction handle_play_key(App *app, uint32_t key)
{
    Game *g = &app->game;
    if (key == KEY_ESCAPE || key_is(key, 'p')) {
        app->overlay = OVERLAY_PAUSE;
        app->overlay_focus = 0;
        sound_play(CUE_UI_SELECT, 0.7f, 1.0f, 0.0f);
    } else if (key == KEY_LEFT || key_is(key, 'a')) game_move_focus(g, -1, 0);
    else if (key == KEY_RIGHT || key_is(key, 'd')) game_move_focus(g, 1, 0);
    else if (key == KEY_UP || key_is(key, 'w')) game_move_focus(g, 0, -1);
    else if (key == KEY_DOWN || key_is(key, 's')) game_move_focus(g, 0, 1);
    else if (key == KEY_ENTER || key == ' ') {
        g->keyboard_focus = true;
        press_cell(app, g->focus_cell);
    } else if (key_is(key, 't')) hint(app);
    else if (key_is(key, 'u') || key == KEY_BACKSPACE) activate(app, BTN_UNDO);
    else if (key_is(key, 'r')) activate(app, BTN_RESET);
    else if (key_is(key, 'n')) activate(app, BTN_NEW);
    else if (key == '?' || key_is(key, 'h')) open_aside(app, SCREEN_HELP);
    else if ((key == '3' || key == '4' || key == '5' || key == '6' ||
              key == '7') && g->mode == MODE_RUSH) {
        /* Leaving a run is done from the pause menu, which records it. */
        sound_play(CUE_DENY, 0.6f, 1.0f, 0.0f);
    } else if (key == '3' || key == '4' || key == '5' || key == '6' ||
               key == '7') {
        app->settings.quick_size = (uint8_t)(key - '0');
        app->settings.quick_wiring = QUICK_PLUS;
        save_settings(app);
        app_start_quick(app);
        app->game.keyboard_focus = true;
    }
    return APP_CONTINUE;
}

/* Held keys repeat only for movement and undo. A held Esc or Enter must
 * never fall through to the next screen (backing out into a quit, or
 * skipping a result panel into the next level). */
static bool key_repeats(uint32_t key)
{
    return key == KEY_LEFT || key == KEY_RIGHT || key == KEY_UP ||
           key == KEY_DOWN || key_is(key, 'w') || key_is(key, 'a') ||
           key_is(key, 's') || key_is(key, 'd') || key_is(key, 'u') ||
           key == KEY_BACKSPACE;
}

static AppAction handle_key(App *app, uint32_t key, bool repeat)
{
    if (key == KEY_ESCAPE) {
        /* Esc quits from the title only after a quiet gap, so a held Esc
         * (resent as fresh presses by terminals without repeat reporting)
         * can back out of a screen but never carries on into a quit. */
        app->esc_fresh = app->time - app->last_esc >= ESC_QUIET_GAP;
        app->last_esc = app->time;
    }
    if (repeat && !key_repeats(key)) return APP_CONTINUE;
    app->captured_target = BTN_NONE;
    app->game.pressed_cell = -1;
    app->idle = 0.0;
    app->keyboard_mode = true;

    if (app->demo) {
        if (key_is(key, 'q')) return APP_QUIT;
        stop_demo(app);
        return APP_CONTINUE;
    }
    if (key_is(key, 'q')) return APP_QUIT;
    if (key_is(key, 'm')) {
        app->settings.muted = !app->settings.muted;
        apply_audio_settings(app);
        save_settings(app);
        toast(app, app->settings.muted ? "SOUND OFF" : "SOUND ON");
        return APP_CONTINUE;
    }
    if (app->fade_phase != 0) return APP_CONTINUE;

    if (app->overlay == OVERLAY_CONFIRM) {
        if (key == KEY_ESCAPE || key_is(key, 'n')) activate(app, BTN_NO);
        else if (key_is(key, 'y')) activate(app, BTN_YES);
        else if (key == KEY_LEFT || key == KEY_UP) move_focus(app, -1);
        else if (key == KEY_RIGHT || key == KEY_DOWN || key == KEY_TAB)
            move_focus(app, 1);
        else if (key == KEY_ENTER || key == ' ') activate_focus(app);
        return APP_CONTINUE;
    }
    if (app->screen == SCREEN_PLAY && app->overlay == OVERLAY_PAUSE) {
        if (key == KEY_ESCAPE || key_is(key, 'p')) activate(app, BTN_RESUME);
        else if (key == KEY_UP || key == KEY_LEFT) move_focus(app, -1);
        else if (key == KEY_DOWN || key == KEY_RIGHT || key == KEY_TAB)
            move_focus(app, 1);
        else if (key == KEY_ENTER || key == ' ') activate_focus(app);
        else if (key == '?' || key_is(key, 'h')) open_aside(app, SCREEN_HELP);
        return APP_CONTINUE;
    }
    if (app->screen == SCREEN_PLAY && app->overlay == OVERLAY_RESULT) {
        if (app->result_time < 0.0) {
            app->result_time = 0.0;   /* skip the cascade */
            return APP_CONTINUE;
        }
        if (app->result_time < RESULT_KEY_GRACE) return APP_CONTINUE;
        if (key == KEY_LEFT || key == KEY_UP) move_focus(app, -1);
        else if (key == KEY_RIGHT || key == KEY_DOWN || key == KEY_TAB)
            move_focus(app, 1);
        else if (key == KEY_ENTER || key == ' ') activate_focus(app);
        else if (key == KEY_ESCAPE) activate(app, BTN_RESULT_MENU);
        else if (key_is(key, 'r')) activate(app, BTN_RETRY);
        else if (key_is(key, 'n'))
            activate(app, app->game.mode == MODE_CAMPAIGN ? BTN_NEXT : BTN_NEW);
        return APP_CONTINUE;
    }

    switch (app->screen) {
    case SCREEN_TITLE:
        /* Terminals without repeat reporting resend a held Esc as fresh
         * presses: one that arrives just after backing out is ignored. */
        if (key == KEY_ESCAPE) {
            if (app->screen_time >= TITLE_ESC_GRACE && app->esc_fresh)
                return APP_QUIT;
            return APP_CONTINUE;
        }
        if (key == KEY_UP || key == KEY_LEFT) move_focus(app, -1);
        else if (key == KEY_DOWN || key == KEY_RIGHT || key == KEY_TAB)
            move_focus(app, 1);
        else if (key == KEY_ENTER || key == ' ') {
            if (button_for_focus(app, app->focus, NULL) == BTN_QUIT)
                return APP_QUIT;
            activate_focus(app);
        } else if (key == '?' || key_is(key, 'h')) activate(app, BTN_HELP);
        else if (key == '3' || key == '5' || key == '7') {
            app->settings.quick_size = (uint8_t)(key - '0');
            app->settings.quick_wiring = QUICK_PLUS;
            transition(app, act_quick, 0);
        }
        break;
    case SCREEN_PLAY:
        if (app->game.mode == MODE_RUSH && app->game.won) break;
        return handle_play_key(app, key);
    case SCREEN_LEVELS: {
        int *f = &app->focus;
        if (key == KEY_ESCAPE) activate(app, BTN_BACK);
        else if (key == KEY_TAB || key == ']' || key == KEY_PAGE_DOWN ||
                 key == '[' || key == KEY_PAGE_UP) {
            int dir = (key == '[' || key == KEY_PAGE_UP) ? -1 : 1;
            int c = (app->chapter + dir + CHAPTER_COUNT) % CHAPTER_COUNT;
            if (progress_chapter_unlocked(&app->progress, c)) {
                app->chapter = c;
                *f = 0;
                sound_play(CUE_UI_MOVE, 0.8f, 1.0f, 0.0f);
            } else {
                sound_play(CUE_DENY, 0.6f, 1.0f, 0.0f);
            }
        } else if (key == KEY_LEFT || key_is(key, 'a')) {
            *f = *f >= LEVELS_PER_CHAPTER ? LEVELS_PER_CHAPTER - 1 :
                 (*f + LEVELS_PER_CHAPTER - 1) % LEVELS_PER_CHAPTER;
            sound_play(CUE_UI_MOVE, 0.7f, 1.0f, 0.0f);
        } else if (key == KEY_RIGHT || key_is(key, 'd')) {
            *f = *f >= LEVELS_PER_CHAPTER ? 0 : (*f + 1) % LEVELS_PER_CHAPTER;
            sound_play(CUE_UI_MOVE, 0.7f, 1.0f, 0.0f);
        } else if (key == KEY_UP || key_is(key, 'w')) {
            *f = *f >= LEVELS_PER_CHAPTER ? 5 : (*f + 5) % LEVELS_PER_CHAPTER;
            sound_play(CUE_UI_MOVE, 0.7f, 1.0f, 0.0f);
        } else if (key == KEY_DOWN || key_is(key, 's')) {
            *f = *f >= LEVELS_PER_CHAPTER ? 0 :
                 (*f < 5 ? *f + 5 : LEVELS_PER_CHAPTER);
            sound_play(CUE_UI_MOVE, 0.7f, 1.0f, 0.0f);
        } else if (key >= '1' && key <= '9') {
            *f = (int)(key - '1');
        } else if (key == '0') {
            *f = 9;
        } else if (key == KEY_ENTER || key == ' ') {
            activate_focus(app);
        }
        if (*f < LEVELS_PER_CHAPTER) app->level_focus = *f;
        break;
    }
    case SCREEN_QUICK:
        if (key == KEY_ESCAPE) activate(app, BTN_BACK);
        else if (key == KEY_UP || key_is(key, 'w')) move_focus(app, -1);
        else if (key == KEY_DOWN || key_is(key, 's') || key == KEY_TAB)
            move_focus(app, 1);
        else if ((key == KEY_LEFT || key_is(key, 'a')) && app->focus < 3)
            adjust_quick(app, app->focus, -1);
        else if ((key == KEY_RIGHT || key_is(key, 'd')) && app->focus < 3)
            adjust_quick(app, app->focus, 1);
        else if (key == KEY_ENTER || key == ' ') {
            if (app->focus < 3) activate(app, BTN_START);
            else activate_focus(app);
        }
        break;
    case SCREEN_SETTINGS:
        if (key == KEY_ESCAPE) activate(app, BTN_BACK);
        else if (key == KEY_UP || key_is(key, 'w')) move_focus(app, -1);
        else if (key == KEY_DOWN || key_is(key, 's') || key == KEY_TAB)
            move_focus(app, 1);
        else if ((key == KEY_LEFT || key_is(key, 'a')) &&
                 app->focus < SETTINGS_ROWS - 1)
            adjust_setting(app, app->focus, -1);
        else if ((key == KEY_RIGHT || key_is(key, 'd')) &&
                 app->focus < SETTINGS_ROWS - 1)
            adjust_setting(app, app->focus, 1);
        else if (key == KEY_ENTER || key == ' ') activate_focus(app);
        break;
    case SCREEN_STATS:
        if (key == KEY_ESCAPE || key == KEY_ENTER || key == ' ')
            activate(app, BTN_BACK);
        break;
    case SCREEN_HELP:
        if (key == KEY_ESCAPE) activate(app, BTN_BACK);
        else if (key == KEY_LEFT || key_is(key, 'a')) {
            if (app->help_page > 0) activate(app, BTN_HELP_PREV);
        } else if (key == KEY_RIGHT || key_is(key, 'd')) {
            if (app->help_page < HELP_PAGES - 1) activate(app, BTN_HELP_NEXT);
        } else if (key == KEY_UP) move_focus(app, -1);
        else if (key == KEY_DOWN || key == KEY_TAB) move_focus(app, 1);
        else if (key == KEY_ENTER || key == ' ') activate_focus(app);
        break;
    case SCREEN_RUSH_END:
        if (key == KEY_ESCAPE) activate(app, BTN_RESULT_MENU);
        else if (key == KEY_LEFT || key == KEY_UP) move_focus(app, -1);
        else if (key == KEY_RIGHT || key == KEY_DOWN || key == KEY_TAB)
            move_focus(app, 1);
        else if (key == KEY_ENTER || key == ' ') activate_focus(app);
        break;
    default:
        break;
    }
    return APP_CONTINUE;
}

static void hover_focus(App *app, int target)
{
    Button buttons[MAX_BUTTONS];
    int n = app_buttons(app, buttons, MAX_BUTTONS);
    for (int i = 0; i < n; i++)
        if (buttons[i].id == target && buttons[i].focus_index >= 0 &&
            buttons[i].enabled) {
            int *slot = focus_slot(app);
            if (*slot != buttons[i].focus_index) {
                *slot = buttons[i].focus_index;
                if (app->screen == SCREEN_LEVELS &&
                    target >= BTN_LEVEL0 && target <= BTN_LEVEL_LAST)
                    app->level_focus = target - BTN_LEVEL0;
                sound_play(CUE_UI_MOVE, 0.45f, 1.0f, 0.0f);
            }
        }
    /* Settings/quick arrows focus their row. */
    if (target >= BTN_SLEFT0 && target <= BTN_SRIGHT_LAST)
        app->focus = (target - BTN_SLEFT0) % SETTINGS_ROWS;
    if (target >= BTN_QLEFT0 && target <= BTN_QRIGHT_LAST)
        app->focus = (target - BTN_QLEFT0) % 3;
}

static void wheel(App *app, int direction)
{
    int target = app->hover_target;
    if (app->screen == SCREEN_SETTINGS && target >= BTN_SROW0 &&
        target <= BTN_SRIGHT_LAST) {
        int row = (target - BTN_SROW0) % SETTINGS_ROWS;
        if (target >= BTN_SLEFT0) row = (target - BTN_SLEFT0) % SETTINGS_ROWS;
        if (row < SETTINGS_ROWS - 1) adjust_setting(app, row, direction);
    } else if (app->screen == SCREEN_QUICK && target >= BTN_QROW0 &&
               target <= BTN_QRIGHT_LAST) {
        adjust_quick(app, (target - BTN_QROW0) % 3, direction);
    } else if (app->screen == SCREEN_LEVELS) {
        int c = app->chapter - direction;
        if (c >= 0 && c < CHAPTER_COUNT &&
            progress_chapter_unlocked(&app->progress, c)) {
            app->chapter = c;
            sound_play(CUE_UI_MOVE, 0.6f, 1.0f, 0.0f);
        }
    } else if (app->screen == SCREEN_HELP) {
        activate(app, direction < 0 ? BTN_HELP_NEXT : BTN_HELP_PREV);
    }
}

AppAction app_handle(App *app, const input_event *event)
{
    int target;
    if (event->kind == IN_KEY_DOWN || event->kind == IN_KEY_REPEAT)
        return handle_key(app, event->key, event->kind == IN_KEY_REPEAT);
    if (event->kind == IN_MOUSE_LEAVE) {
        app->mouse_in_view = false;
        app->hover_target = BTN_NONE;
        app->captured_target = BTN_NONE;
        app->game.hover_cell = -1;
        app->game.pressed_cell = -1;
        return APP_CONTINUE;
    }
    if (event->kind == IN_FOCUS_LOST) {
        /* Switching away mid-puzzle pauses, so the Rush clock stops too. */
        if (app->screen == SCREEN_PLAY && app->overlay == OVERLAY_NONE &&
            app->game.mode != MODE_DEMO &&
            (!app->game.won || app->game.mode == MODE_RUSH)) {
            app->overlay = OVERLAY_PAUSE;
            app->overlay_focus = 0;
        }
        return APP_CONTINUE;
    }
    if (event->kind != IN_MOUSE_MOVE && event->kind != IN_MOUSE_DOWN &&
        event->kind != IN_MOUSE_UP && event->kind != IN_MOUSE_WHEEL)
        return APP_CONTINUE;

    if (event->kind != IN_MOUSE_MOVE ||
        event->mx != app->mouse_x || event->my != app->mouse_y)
        app->idle = 0.0;
    app->mouse_x = event->mx;
    app->mouse_y = event->my;
    app->mouse_in_view = event->in_view;
    if (app->demo) {
        if (event->kind == IN_MOUSE_DOWN) stop_demo(app);
        return APP_CONTINUE;
    }
    target = event->in_view ? app_target_at(app, event->mx, event->my) :
                              BTN_NONE;
    if (target != app->hover_target && target != BTN_NONE &&
        event->kind == IN_MOUSE_MOVE)
        hover_focus(app, target);
    app->hover_target = target;
    app->game.hover_cell = target >= 0 && target < MAX_CELLS ? target : -1;
    if (app->fade_phase != 0) return APP_CONTINUE;

    if (event->kind == IN_MOUSE_MOVE) {
        if (app->game.hover_cell >= 0) app->game.keyboard_focus = false;
        app->keyboard_mode = false;
    } else if (event->kind == IN_MOUSE_WHEEL) {
        wheel(app, event->wheel);
    } else if (event->kind == IN_MOUSE_DOWN && event->button == 0) {
        if (app->overlay == OVERLAY_RESULT && app->result_time < 0.0) {
            app->result_time = 0.0;
            return APP_CONTINUE;
        }
        app->captured_target = target;
        app->game.pressed_cell = target >= 0 && target < MAX_CELLS ? target : -1;
        app->game.keyboard_focus = false;
        app->keyboard_mode = false;
    } else if (event->kind == IN_MOUSE_UP && event->button == 0) {
        int captured = app->captured_target;
        app->captured_target = BTN_NONE;
        app->game.pressed_cell = -1;
        if (captured != BTN_NONE && target == captured) {
            if (captured == BTN_QUIT) return APP_QUIT;
            activate(app, captured);
        }
    } else if (event->kind == IN_MOUSE_DOWN && event->button == 2 &&
               app->screen == SCREEN_PLAY && app->overlay == OVERLAY_NONE) {
        /* Right click undoes: a quick, forgiving gesture. */
        if (app->game.mode != MODE_DEMO) activate(app, BTN_UNDO);
    }
    return APP_CONTINUE;
}

/* ------------------------------------------------------------- update */

static void update_play(App *app, double dt)
{
    Game *g = &app->game;
    bool paused = app->overlay == OVERLAY_PAUSE ||
                  app->overlay == OVERLAY_CONFIRM;
    uint64_t dark = 0u;

    if (!paused) {
        (void)game_update(g, dt, app->settings.reduced_motion, &dark);
        if (dark != 0u && !app->settings.reduced_motion) {
            const PuzzleRules *r = &g->puzzle.rules;
            GameRect area = app_board_area();
            int sparks = 0;
            for (int i = 0; i < r->w * r->h; i++) {
                GameRect c;
                if ((dark & (UINT64_C(1) << i)) == 0u) continue;
                c = board_cell_rect(r, area, i);
                fx_sparks(&app->fx, (float)(c.x + c.w / 2),
                          (float)(c.y + c.h / 2), 7, 0xffc15a,
                          60.0f + (float)c.w);
                sparks++;
            }
            if (sparks > 0)
                sound_play(CUE_SPARK, 0.22f + 0.04f * (float)imini(sparks, 5),
                           0.9f + 0.05f * (float)(sparks % 4), 0.0f);
        }
        if (g->mode != MODE_DEMO && !g->won && app->screen == SCREEN_PLAY) {
            static double carry;
            carry += dt;
            if (carry >= 1.0) {
                app->progress.play_seconds += (uint32_t)carry;
                carry -= (double)(uint32_t)carry;
            }
        }
    }

    if (app->overlay == OVERLAY_RESULT) {
        double before = app->result_time;
        app->result_time += dt;
        for (int s = 0; s < app->result_stars; s++)
            if (before < STAR_TIMES[s] && app->result_time >= STAR_TIMES[s])
                sound_play(CUE_STAR, 0.75f, 1.0f + 0.12f * (float)s, 0.0f);
        if (before < 1.3 && app->result_time >= 1.3 &&
            (app->unlocked_chapter >= 0 || app->result_record))
            sound_play(CUE_UNLOCK, 0.7f, 1.0f, 0.0f);
    }

    if (g->mode == MODE_RUSH && !paused) {
        app->rush_popup -= dt;
        if (g->won) {
            app->rush_next -= dt;
            if (app->rush_next <= 0.0) {
                Puzzle puzzle;
                int index = g->level + 1;
                bool focus = g->keyboard_focus;
                levels_rush(index, app->seed, &puzzle);
                game_start(g, MODE_RUSH, index, &puzzle);
                g->keyboard_focus = focus;
            }
        } else if (app->fade_phase == 0) {
            app->rush_left -= dt;
            if (app->rush_left <= 0.0) app_finish_rush(app);
        }
    }

    if (g->mode == MODE_DEMO) {
        app->demo_timer += dt;
        if (!g->won && app->demo_timer >= 0.6) {
            int cell = game_hint(g);
            app->demo_timer = 0.0;
            if (cell >= 0) {
                g->keyboard_focus = true;
                press_cell(app, cell);
            }
        } else if (g->won && g->win_time > 2.2) {
            app->demo_count++;
            if (++app->demo_played >= DEMO_PUZZLES) stop_demo(app);
            else demo_puzzle(app);
        }
    }
}

void app_update(App *app, double dt)
{
    app->time += dt;
    app->screen_time += dt;
    app->help_time += dt;
    if (app->toast_time > 0.0) app->toast_time -= dt;

    if (app->fade_phase == 1) {
        app->fade += dt * 6.0;
        if (app->fade >= 1.0) {
            app->fade = 1.0;
            app->fade_phase = 2;
            if (app->fade_action != NULL) app->fade_action(app, app->fade_arg);
            app->fade_action = NULL;
        }
    } else if (app->fade_phase == 2) {
        app->fade -= dt * 5.0;
        if (app->fade <= 0.0) {
            app->fade = 0.0;
            app->fade_phase = 0;
        }
    }

    fx_update(&app->fx, dt);
    /* Each room has its own loop; the title and menus use the workshop's. */
    sound_music_room((int)app_backdrop(app));
    sound_update(dt);
    if (app->screen == SCREEN_PLAY) update_play(app, dt);
    if (app->screen == SCREEN_TITLE && !app->demo && app->fade_phase == 0) {
        app->idle += dt;
        if (app->settings.attract && app->idle > DEMO_IDLE_SECONDS) {
            app->idle = 0.0;
            transition(app, act_demo, 0);
        }
    }
    if (app->save_retry > 0.0) app->save_retry -= dt;
    if (app->progress_dirty && app->screen != SCREEN_PLAY &&
        app->save_retry <= 0.0)
        save_progress(app);
    if (app->persist) {
        /* A session left open past midnight moves on to the new day. */
        app->date_check -= dt;
        if (app->date_check <= 0.0) {
            app->date_check = DATE_CHECK_SECONDS;
            app->today = current_date();
        }
    }
}

void app_draw(const App *app, Canvas *canvas)
{
    view_draw(app, canvas);
}

/* --------------------------------------------------------------- init */

void app_init(App *app)
{
    memset(app, 0, sizeof *app);
    settings_defaults(&app->settings);
    progress_defaults(&app->progress);
    app->today = 20261201u;
    app->seed = 0x4c494748u;
    app->hover_target = BTN_NONE;
    app->captured_target = BTN_NONE;
    app->unlocked_chapter = -1;
    app->rush_rank = -1;
    fx_init(&app->fx, 0x5eedu);
    app_open(app, SCREEN_TITLE);
    /* A board for anything that draws the play screen before a mode starts. */
    app_start_campaign(app, 5);
    app_open(app, SCREEN_TITLE);
}

void app_load(App *app, const char *data_dir)
{
    app->keep_settings_file =
        save_load_settings(&app->settings, data_dir) == SAVE_UNREADABLE;
    app->keep_progress_file =
        save_load_progress(&app->progress, data_dir) == SAVE_UNREADABLE;
    app->data_dir = data_dir;
    app->persist = true;
    if (app->keep_progress_file)
        toast(app, "SAVE UNREADABLE - PROGRESS WILL NOT BE SAVED");
    app->today = current_date();
    app->seed ^= (uint32_t)time(NULL);
    apply_audio_settings(app);
}

/* ------------------------------------------------------------ selftest */

static void send_mouse(App *app, input_kind kind, int x, int y, uint8_t button)
{
    input_event event;
    memset(&event, 0, sizeof event);
    event.kind = kind;
    event.mx = (int16_t)x;
    event.my = (int16_t)y;
    event.button = button;
    event.in_view = true;
    (void)app_handle(app, &event);
}

static void send_key(App *app, uint32_t key)
{
    input_event event;
    memset(&event, 0, sizeof event);
    event.kind = IN_KEY_DOWN;
    event.key = key;
    (void)app_handle(app, &event);
}

static void send_repeat(App *app, uint32_t key)
{
    input_event event;
    memset(&event, 0, sizeof event);
    event.kind = IN_KEY_REPEAT;
    event.key = key;
    (void)app_handle(app, &event);
}

static bool solve_with_hints(App *app)
{
    while (!app->game.won) {
        int cell = game_hint(&app->game);
        if (cell < 0) return false;
        press_cell(app, cell);
    }
    return true;
}

static void click(App *app, int id)
{
    Button buttons[MAX_BUTTONS];
    int n = app_buttons(app, buttons, MAX_BUTTONS);
    for (int i = 0; i < n; i++)
        if (buttons[i].id == id) {
            GameRect r = buttons[i].rect;
            send_mouse(app, IN_MOUSE_DOWN, r.x + r.w / 2, r.y + r.h / 2, 0);
            send_mouse(app, IN_MOUSE_UP, r.x + r.w / 2, r.y + r.h / 2, 0);
            return;
        }
}

bool app_interaction_selftest(void)
{
    static App app;   /* large */
    uint64_t before;
    GameRect center;
    GameRect neighbor;
    Board start;
    int x;
    int y;

    app_init(&app);
    app.settings.reduced_motion = true;   /* immediate transitions */
    sound_reset_trace();

    /* Title -> campaign -> first level, all by mouse. */
    if (app.screen != SCREEN_TITLE ||
        app_target_at(&app, 436 + 80, 160 + 10) != BTN_CAMPAIGN)
        return false;
    click(&app, BTN_CAMPAIGN);
    if (app.screen != SCREEN_LEVELS || app.chapter != 0) return false;
    click(&app, BTN_LEVEL0 + 2);   /* locked: needs level 1 solved */
    if (app.screen != SCREEN_LEVELS) return false;
    click(&app, BTN_LEVEL0);
    if (app.screen != SCREEN_PLAY || app.game.mode != MODE_CAMPAIGN ||
        app.game.level != 0)
        return false;

    /* Exact sprite hits, capture and release semantics on a 3x3 board. */
    center = board_cell_rect(&app.game.puzzle.rules, app_board_area(), 4);
    x = center.x + center.w / 2;
    y = center.y + center.h / 2;
    if (app_target_at(&app, x, y) != 4) return false;
    if (app_target_at(&app, center.x, center.y) == 4) return false;
    neighbor = board_cell_rect(&app.game.puzzle.rules, app_board_area(), 5);
    before = 0u;
    start = app.game.board;
    send_mouse(&app, IN_MOUSE_DOWN, x, y, 0);
    send_mouse(&app, IN_MOUSE_UP, neighbor.x + neighbor.w / 2,
               neighbor.y + neighbor.h / 2, 0);
    if (!rules_board_equal(&app.game.puzzle.rules, &app.game.board, &start) ||
        sound_trace_count() != 0u)
        return false;
    (void)before;

    /* The tutorial: one press in the middle wins with three stars. */
    send_mouse(&app, IN_MOUSE_DOWN, x, y, 0);
    send_mouse(&app, IN_MOUSE_UP, x, y, 0);
    if (!app.game.won || app.game.moves != 1 || sound_trace_count() != 1u ||
        app.overlay != OVERLAY_RESULT || app.result_stars != 3 ||
        app.progress.stars[0] != 3u || app.progress.solved_total != 1u ||
        sound_trace_cue(CUE_SOLVE) != 1u)
        return false;
    /* Clicks on the board are inert under the result panel. */
    if (app_target_at(&app, x, y) >= 0) return false;
    app.result_time = 2.0;
    click(&app, BTN_NEXT);
    if (app.game.level != 1 || app.overlay != OVERLAY_NONE) return false;

    /* Keyboard: undo, reset, hint, pause and resume. */
    send_key(&app, KEY_ENTER);
    if (app.game.moves != 1) return false;
    send_key(&app, 'u');
    if (app.game.moves != 0) return false;
    send_key(&app, 't');
    if (app.game.hints != 1 || app.game.hint_cell < 0 ||
        sound_trace_cue(CUE_HINT) != 1u)
        return false;
    send_key(&app, KEY_ESCAPE);
    if (app.overlay != OVERLAY_PAUSE) return false;
    send_key(&app, KEY_ESCAPE);
    if (app.overlay != OVERLAY_NONE) return false;
    /* Right click undoes. */
    send_key(&app, KEY_ENTER);
    send_mouse(&app, IN_MOUSE_DOWN, 10, 10, 2);
    if (app.game.moves != 0) return false;

    /* Help opened from pause returns to the paused game. */
    send_key(&app, KEY_ESCAPE);
    click(&app, BTN_PAUSE_HELP);
    if (app.screen != SCREEN_HELP) return false;
    send_key(&app, KEY_RIGHT);
    if (app.help_page != 1) return false;
    send_key(&app, KEY_ESCAPE);
    if (app.screen != SCREEN_PLAY || app.overlay != OVERLAY_PAUSE) return false;
    click(&app, BTN_TO_TITLE);
    if (app.screen != SCREEN_LEVELS) return false;
    send_key(&app, KEY_ESCAPE);
    if (app.screen != SCREEN_TITLE) return false;

    /* Settings: arrows change values, mute toggles. */
    click(&app, BTN_SETTINGS);
    if (app.screen != SCREEN_SETTINGS) return false;
    {
        int master = app.settings.master;
        click(&app, BTN_SLEFT0);
        if (app.settings.master != master - 1) return false;
        send_key(&app, KEY_RIGHT);   /* focus is row 0 after the arrow */
        if (app.settings.master != master) return false;
    }
    send_key(&app, 'm');
    if (!app.settings.muted || sound_is_enabled()) return false;
    send_key(&app, 'm');
    send_key(&app, KEY_ESCAPE);
    if (app.screen != SCREEN_TITLE) return false;

    /* Quick play: legacy 3/5/7 keys start a board of that size. */
    send_key(&app, '7');
    if (app.screen != SCREEN_PLAY || app.game.mode != MODE_QUICK ||
        app.game.puzzle.rules.w != 7)
        return false;
    send_key(&app, '3');
    if (app.game.puzzle.rules.w != 3) return false;
    send_key(&app, 'n');
    if (app.game.mode != MODE_QUICK || app.game.moves != 0) return false;

    /* Rush: solving banks points and time, the clock ends the run. */
    app_start_rush(&app);
    while (!app.game.won) {
        int cell = game_hint(&app.game);
        if (cell < 0) return false;
        press_cell(&app, cell);
    }
    if (app.rush_solved != 1 || app.rush_score <= 0) return false;
    app_update(&app, 1.0);
    if (app.game.won || app.game.level != 1) return false;
    /* Losing terminal focus pauses, and a paused clock does not run. */
    {
        input_event event;
        double left = app.rush_left;
        memset(&event, 0, sizeof event);
        event.kind = IN_FOCUS_LOST;
        (void)app_handle(&app, &event);
        if (app.overlay != OVERLAY_PAUSE) return false;
        app_update(&app, 5.0);
        if (app.rush_left != left) return false;
        send_key(&app, KEY_ESCAPE);
        if (app.overlay != OVERLAY_NONE) return false;
    }
    app_update(&app, RUSH_SECONDS + 60.0);
    if (app.screen != SCREEN_RUSH_END || app.progress.rush[0].score == 0u)
        return false;

    /* A solved Rush board cannot be restarted and scored again. */
    app_start_rush(&app);
    if (!solve_with_hints(&app)) return false;
    {
        int score = app.rush_score;
        activate(&app, BTN_MENU);
        if (app.overlay != OVERLAY_PAUSE || button_enabled(&app, BTN_RESTART))
            return false;
        activate(&app, BTN_RESTART);
        if (!app.game.won || app.rush_score != score) return false;
        activate(&app, BTN_RESUME);
        /* Focus loss during the pause between boards still pauses. */
        {
            input_event event;
            memset(&event, 0, sizeof event);
            event.kind = IN_FOCUS_LOST;
            (void)app_handle(&app, &event);
            if (app.overlay != OVERLAY_PAUSE) return false;
            activate(&app, BTN_RESUME);
        }
        app_update(&app, 1.0);
        /* Quick-size keys do not silently abandon a run. */
        send_key(&app, '5');
        if (app.game.mode != MODE_RUSH) return false;
        /* A hint penalty never adds time. */
        app.rush_left = 0.5;
        hint(&app);
        if (app.rush_left > 0.5) return false;
    }

    /* Held keys: Esc backing out of a screen must not then quit from the
     * title, and a held Enter must not skip past the result panel. */
    app_update(&app, 1.0);
    app_open(&app, SCREEN_STATS);
    {
        input_event event;
        memset(&event, 0, sizeof event);
        event.kind = IN_KEY_DOWN;
        event.key = KEY_ESCAPE;
        if (app_handle(&app, &event) == APP_QUIT) return false;
        for (int i = 0; i < 30; i++) app_update(&app, 1.0 / 60.0);
        send_repeat(&app, KEY_ESCAPE);           /* kitty-style repeat */
        if (app.screen != SCREEN_TITLE) return false;
        /* Legacy terminals: the held key returns as presses ~30 ms apart. */
        for (int i = 0; i < 90; i++) {
            app_update(&app, 1.0 / 30.0);
            if (app_handle(&app, &event) == APP_QUIT) return false;
        }
        /* Released, then pressed again: now it quits. */
        app_update(&app, 0.5);
        if (app_handle(&app, &event) != APP_QUIT) return false;
    }
    app_start_campaign(&app, 0);
    if (!solve_with_hints(&app)) return false;
    app_update(&app, 2.0);
    for (int i = 0; i < 5; i++) send_repeat(&app, KEY_ENTER);
    if (app.game.level != 0 || app.overlay != OVERLAY_RESULT) return false;

    /* The idle demo shows exactly DEMO_PUZZLES boards, whatever the seed. */
    for (uint32_t seed = 0u; seed < 5u; seed++) {
        int frames = 0;
        app.seed = seed;
        app_start_demo(&app);
        while (app.demo && frames++ < 60 * 300)
            app_update(&app, 1.0 / 60.0);
        if (app.demo || app.demo_played != DEMO_PUZZLES) return false;
    }

    /* Each room plays its own loop; menus go back to the title's. */
    for (int level = 0; level < LEVEL_COUNT; level += LEVELS_PER_CHAPTER) {
        app_start_campaign(&app, level);
        app_update(&app, 1.0 / 60.0);
        if (sound_music_room_current() !=
                BACKDROP_WORKSHOP + level / LEVELS_PER_CHAPTER ||
            sound_music_cue_for_room(sound_music_room_current()) !=
                (level == 0 ? CUE_MUSIC
                            : (SoundCue)(CUE_MUSIC + level / LEVELS_PER_CHAPTER)))
            return false;
    }
    app_open(&app, SCREEN_TITLE);
    app_update(&app, 1.0 / 60.0);
    if (sound_music_room_current() != BACKDROP_TITLE ||
        sound_music_cue_for_room(BACKDROP_TITLE) != CUE_MUSIC)
        return false;

    /* The Daily follows the UTC calendar: the same day everywhere. */
    {
        static const struct { time_t when; uint32_t day; } dates[] = {
            {0, 19700101u},
            {1764633599, 20251201u},    /* 2025-12-01 23:59:59 UTC */
            {1764633600, 20251202u},    /* midnight UTC: the next puzzle */
            {1798761599, 20261231u},
            {1798761600, 20270101u},
            {1803859200, 20270301u},    /* after 28 February 2027 */
        };
        for (size_t i = 0; i < sizeof dates / sizeof dates[0]; i++)
            if (app_utc_date(dates[i].when) != dates[i].day) return false;
    }

    /* Quit is reported, not acted on. */
    app_open(&app, SCREEN_TITLE);
    {
        input_event event;
        memset(&event, 0, sizeof event);
        event.kind = IN_KEY_DOWN;
        event.key = 'q';
        if (app_handle(&app, &event) != APP_QUIT) return false;
    }
    return true;
}

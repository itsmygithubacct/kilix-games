/* view.c - draws every screen from a const App. Contract: app.h. */
#include "app.h"

#include "art.h"
#include "draw.h"
#include "font.h"
#include "sound.h"
#include "ui.h"

#include <math.h>
#include <stdio.h>
#include <string.h>

#ifndef KILIX_LIGHTS_VERSION
#define KILIX_LIGHTS_VERSION "2.0.0"
#endif

static GameRect R(int x, int y, int w, int h)
{
    GameRect r = {x, y, w, h};
    return r;
}

static uint32_t accent_for(const App *app)
{
    int room = (int)app_backdrop(app) - BACKDROP_WORKSHOP;
    if (room < 0) return 0xf2b950;
    return levels_chapter(room)->accent;
}

static unsigned button_state(const App *app, const Button *b, int focus)
{
    unsigned state = 0u;
    if (!b->enabled) return BUTTON_DISABLED;
    if (app->hover_target == b->id) state |= BUTTON_HOVER;
    if (app->captured_target == b->id && app->hover_target == b->id)
        state |= BUTTON_PRESSED;
    if (b->focus_index >= 0 && b->focus_index == focus &&
        (app->keyboard_mode || app->hover_target == BTN_NONE))
        state |= BUTTON_FOCUS;
    if (b->active) state |= BUTTON_ACTIVE;
    return state;
}

static void draw_layer(const App *app, Canvas *c, int layer, int focus,
                       uint32_t accent)
{
    Button buttons[MAX_BUTTONS];
    int n = app_buttons_layer(app, layer, buttons, MAX_BUTTONS);
    for (int i = 0; i < n; i++)
        if (buttons[i].style == 0)
            ui_button(c, buttons[i].rect, buttons[i].label,
                      button_state(app, &buttons[i], focus), accent);
}

static void draw_buttons(const App *app, Canvas *c, int focus, uint32_t accent)
{
    draw_layer(app, c, app->overlay != OVERLAY_NONE ? 1 : 0, focus, accent);
}

static void format_time(char *out, size_t size, double seconds)
{
    int total = (int)seconds;
    if (total < 0) total = 0;
    snprintf(out, size, "%d:%02d", total / 60, total % 60);
}

static void tip_bar(Canvas *c, const char *text)
{
    int w = draw_text_width(text) + 24;
    int x = 320 - w / 2;
    if (text == NULL || text[0] == '\0') return;
    draw_blend_rect(c, x, TIP_Y, w, 22, 0x050b0c, 185u);
    draw_frame(c, x, TIP_Y, w, 22, 1, 0x5a4a2a);
    ui_text_center(c, 320, TIP_Y + 4, text, 0xe6d8bc);
}

/* ------------------------------------------------------------- board */

static void draw_lever(Canvas *c, GameRect r, float light, bool pressed)
{
    int width = imaxi(3, r.w / 9);
    int height = imaxi(8, r.h / 4);
    int cx = r.x + r.w / 2;
    int cy = r.y + r.h / 2 + (pressed ? 1 : 0);
    /* Lever travels from down (off) to up (fully lit). */
    int top = cy - 2 - (int)lroundf(light * (float)(height - 4));
    uint32_t body = pressed ? 0x110e0b : 0x261d17;
    draw_round_rect(c, cx - width / 2, top, width, height,
                    imaxi(1, width / 2), body);
    draw_rect(c, cx - width / 2 + 1, top + 2, 1, imaxi(2, height - 5),
              draw_mix(0x74644f, 0xdab46d, (unsigned)(light * 255.0f)));
    draw_disc(c, cx, light >= 0.5f ? top + 2 : top + height - 3,
              imaxi(1, width / 3),
              draw_mix(0x3b3229, 0xf5d489, (unsigned)(light * 255.0f)));
}

static void draw_hole(Canvas *c, GameRect r)
{
    int inset = imaxi(3, r.w / 6);
    draw_blend_rect(c, r.x + inset, r.y + inset, r.w - 2 * inset,
                    r.h - 2 * inset, 0x000000, 70u);
    draw_frame(c, r.x + inset, r.y + inset, r.w - 2 * inset, r.h - 2 * inset,
               1, 0x2e3b3c);
    draw_disc(c, r.x + r.w / 2, r.y + r.h / 2, imaxi(1, r.w / 16), 0x3a4646);
}

static void draw_wrap_marks(Canvas *c, const PuzzleRules *rules, GameRect area,
                            uint32_t accent, double t)
{
    /* Cable stubs leave every edge row/column: the wiring wraps round. */
    for (int i = 0; i < rules->w; i++) {
        GameRect top = board_cell_rect(rules, area, i);
        GameRect bottom = board_cell_rect(rules, area, (rules->h - 1) * rules->w + i);
        unsigned a = (unsigned)(110.0 + 60.0 * sin(t * 2.0 + i));
        draw_blend_rect(c, top.x + top.w / 2 - 1, top.y - 9, 3, 7, accent, a);
        draw_blend_rect(c, bottom.x + bottom.w / 2 - 1, bottom.y + bottom.h + 2,
                        3, 7, accent, a);
    }
    for (int j = 0; j < rules->h; j++) {
        GameRect left = board_cell_rect(rules, area, j * rules->w);
        GameRect right = board_cell_rect(rules, area, j * rules->w + rules->w - 1);
        unsigned a = (unsigned)(110.0 + 60.0 * sin(t * 2.0 + j));
        draw_blend_rect(c, left.x - 9, left.y + left.h / 2 - 1, 7, 3, accent, a);
        draw_blend_rect(c, right.x + right.w + 2, right.y + right.h / 2 - 1, 7, 3,
                        accent, a);
    }
}

static void draw_board(const App *app, Canvas *c, GameRect area,
                       bool interactive)
{
    const Game *g = &app->game;
    const PuzzleRules *r = &g->puzzle.rules;
    double pulse = 0.5 + 0.5 * sin(g->pulse * 3.2);
    int preview = -1;
    uint64_t reach = 0u;
    uint32_t accent = accent_for(app);

    if (interactive && !g->won) {
        if (g->hover_cell >= 0) preview = g->hover_cell;
        else if (g->keyboard_focus) preview = g->focus_cell;
    }
    if (preview >= 0) reach = rules_reach(r, preview);
    if (r->wrap) draw_wrap_marks(c, r, area, accent, g->pulse);

    /* Light pools first so neighbouring glows overlap under the plates. */
    for (int cell = 0; cell < r->w * r->h; cell++) {
        GameRect cr;
        float light;
        if (!rules_has_cell(r, cell)) continue;
        cr = board_cell_rect(r, area, cell);
        light = g->glow[cell];
        if (light > 0.02f)
            draw_glow(c, cr.x + cr.w / 2, cr.y + cr.h / 2, cr.w * 9 / 10,
                      0xffa834, (unsigned)(light * (float)(70.0 + pulse * 25.0)));
    }
    for (int cell = 0; cell < r->w * r->h; cell++) {
        GameRect cr = board_cell_rect(r, area, cell);
        bool hover = interactive && app->hover_target == cell;
        bool focus = interactive && g->keyboard_focus && g->focus_cell == cell &&
                     !g->won;
        bool pressed = g->pressed_cell == cell;
        float light;
        if (!rules_has_cell(r, cell)) {
            draw_hole(c, cr);
            continue;
        }
        light = g->glow[cell];
        cr.y -= (int)lroundf(g->bounce[cell] * 2.0f);
        art_draw_switch(c, cr.x, cr.y, cr.w, light, hover, focus, pressed);
        draw_lever(c, cr, light, pressed);
        if (r->states == 3 && cr.w >= 24) {
            /* Two pips read the dimmer level without relying on colour. */
            for (int pip = 0; pip < 2; pip++) {
                bool on = g->visual[cell] > pip;
                int px = cr.x + cr.w / 2 - 5 + pip * 10;
                int py = cr.y + cr.h - imaxi(5, cr.h / 8);
                draw_disc(c, px, py, 2, on ? 0xffe08a : 0x2a2622);
                if (on) draw_glow(c, px, py, 5, 0xffc05a, 120u);
            }
        }
        if ((reach & (UINT64_C(1) << cell)) != 0u) {
            /* Reach preview: brackets on every switch this press flips. */
            uint32_t col = cell == preview ? 0xfff3c4 : 0x9de8ff;
            int k = imaxi(4, cr.w / 5);
            draw_rect(c, cr.x - 2, cr.y - 2, k, 2, col);
            draw_rect(c, cr.x - 2, cr.y - 2, 2, k, col);
            draw_rect(c, cr.x + cr.w + 2 - k, cr.y - 2, k, 2, col);
            draw_rect(c, cr.x + cr.w, cr.y - 2, 2, k, col);
            draw_rect(c, cr.x - 2, cr.y + cr.h, k, 2, col);
            draw_rect(c, cr.x - 2, cr.y + cr.h + 2 - k, 2, k, col);
            draw_rect(c, cr.x + cr.w + 2 - k, cr.y + cr.h, k, 2, col);
            draw_rect(c, cr.x + cr.w, cr.y + cr.h + 2 - k, 2, k, col);
        }
        if (g->hint_cell == cell) {
            double h = 0.5 + 0.5 * sin(g->hint_time * 7.0);
            draw_glow(c, cr.x + cr.w / 2, cr.y + cr.h / 2, cr.w,
                      0x7fe8ff, (unsigned)(80.0 + 90.0 * h));
            draw_ring_hard(c, cr.x + cr.w / 2, cr.y + cr.h / 2,
                           cr.w / 2 + 4, cr.w / 2 + 2, 0xbff4ff);
        }
    }
}

static void board_header(const App *app, Canvas *c)
{
    const Game *g = &app->game;
    char left[48];
    char right[24];
    uint32_t accent = accent_for(app);
    switch (g->mode) {
    case MODE_CAMPAIGN:
        snprintf(left, sizeof left, "%s  %d-%d",
                 levels_chapter(g->level / LEVELS_PER_CHAPTER)->name,
                 g->level / LEVELS_PER_CHAPTER + 1,
                 g->level % LEVELS_PER_CHAPTER + 1);
        break;
    case MODE_QUICK: snprintf(left, sizeof left, "QUICK PLAY"); break;
    case MODE_DAILY: snprintf(left, sizeof left, "DAILY PUZZLE"); break;
    case MODE_RUSH: snprintf(left, sizeof left, "RUSH  BOARD %d", g->level + 1);
        break;
    default: snprintf(left, sizeof left, "DEMO"); break;
    }
    snprintf(right, sizeof right, "LIT %d", game_lit(g));
    ui_text(c, BOARD_PANEL_X + 14, BOARD_PANEL_Y + 10, left, accent);
    ui_text_right(c, BOARD_PANEL_X + BOARD_PANEL_W - 16, BOARD_PANEL_Y + 10,
                  right, game_lit(g) == 0 ? UI_GOOD : 0xf0d79c);
    draw_glow(c, BOARD_PANEL_X + BOARD_PANEL_W - 24 - draw_text_width(right),
              BOARD_PANEL_Y + 17, 8, 0xffb43d, game_lit(g) > 0 ? 160u : 0u);
    draw_disc(c, BOARD_PANEL_X + BOARD_PANEL_W - 24 - draw_text_width(right),
              BOARD_PANEL_Y + 17, 3, game_lit(g) > 0 ? 0xffd27a : 0x3a3a34);
    draw_blend_rect(c, BOARD_PANEL_X + 10, BOARD_PANEL_Y + 30,
                    BOARD_PANEL_W - 20, 1, accent, 70u);
}

static void sidebar(const App *app, Canvas *c)
{
    const Game *g = &app->game;
    const PuzzleRules *r = &g->puzzle.rules;
    uint32_t accent = accent_for(app);
    char line[48];
    int x = SIDE_X + 12;
    int right = SIDE_X + SIDE_W - 12;
    int y = SIDE_Y + 10;

    ui_panel(c, R(SIDE_X, SIDE_Y, SIDE_W, SIDE_H), 185u, UI_BRASS);
    ui_text(c, x, y, g->puzzle.title, UI_BRASS_HI);
    y += 22;
    ui_wiring_icon(c, x, y, 7, r->wiring, accent);
    snprintf(line, sizeof line, "%s WIRING", rules_wiring_name(r->wiring));
    ui_text(c, x + 34, y, line, UI_INK);
    snprintf(line, sizeof line, "%s%s%s", r->wrap ? "WRAPS " : "",
             r->states == 3 ? "DIMMERS" : "",
             !r->wrap && r->states == 2 ?
             (rules_present(r) != rules_cells(r) ? "SHAPED" : "ON / OFF") : "");
    ui_text(c, x + 34, y + 16, line, UI_MUTED);
    y += 38;
    draw_blend_rect(c, x, y, SIDE_W - 24, 1, UI_BRASS, 90u);
    y += 8;

    if (g->mode == MODE_DEMO) {
        double k = 0.5 + 0.5 * sin(app->time * 3.0);
        ui_text_center(c, SIDE_X + SIDE_W / 2, y + 20, "AUTOPLAY",
                       draw_mix(UI_BRASS_HI, 0xffffff, (unsigned)(k * 140.0)));
        ui_text_center(c, SIDE_X + SIDE_W / 2, y + 48, "THE SOLVER IS", UI_MUTED);
        ui_text_center(c, SIDE_X + SIDE_W / 2, y + 66, "PLAYING A", UI_MUTED);
        ui_text_center(c, SIDE_X + SIDE_W / 2, y + 84, "SAMPLE ROOM", UI_MUTED);
        ui_text_center(c, SIDE_X + SIDE_W / 2, y + 140, "PRESS ANY KEY", UI_INK);
        return;
    } else if (g->mode == MODE_RUSH) {
        char t[16];
        double left = app->rush_left;
        uint32_t col = left < 15.0 && fmod(app->time, 0.5) < 0.25 ? UI_WARN :
                       0xfff0cf;
        ui_text(c, x, y + 4, "TIME", UI_MUTED);
        format_time(t, sizeof t, left + 0.999);
        font_draw_scaled(c, right - ui_text_width(t, 2), y, t, col, 2);
        y += 34;
        ui_text(c, x, y, "SCORE", UI_MUTED);
        snprintf(line, sizeof line, "%d", app->rush_score);
        ui_text_right(c, right, y, line, UI_BRASS_HI);
        y += 20;
        ui_text(c, x, y, "SOLVED", UI_MUTED);
        snprintf(line, sizeof line, "%d", app->rush_solved);
        ui_text_right(c, right, y, line, UI_INK);
        y += 20;
        ui_text(c, x, y, "PAR", UI_MUTED);
        snprintf(line, sizeof line, "%d / %d", g->moves, g->puzzle.par);
        ui_text_right(c, right, y, line, UI_INK);
    } else {
        int stars;
        ui_text(c, x, y + 4, "MOVES", UI_MUTED);
        snprintf(line, sizeof line, "%d", g->moves);
        font_draw_scaled(c, right - ui_text_width(line, 2), y, line,
                         g->moves > levels_star_limit(g->puzzle.par, 2) ?
                         UI_WARN : 0xfff0cf, 2);
        y += 32;
        ui_text(c, x, y, "PAR", UI_MUTED);
        snprintf(line, sizeof line, "%d", g->puzzle.par);
        ui_text_right(c, right, y, line, UI_INK);
        y += 22;
        stars = g->won ? levels_stars(g->puzzle.par, g->moves, g->hints) :
                (g->moves <= levels_star_limit(g->puzzle.par, 3) && g->hints == 0 ?
                 3 : (g->moves <= levels_star_limit(g->puzzle.par, 2) ? 2 : 1));
        for (int s = 0; s < 3; s++)
            ui_star(c, SIDE_X + SIDE_W / 2 - 30 + s * 30, y + 8, 10, s < stars,
                    0xffd35a);
        y += 24;
        if (app->settings.show_timer) {
            char t[16];
            format_time(t, sizeof t, g->elapsed);
            ui_text(c, x, y, "TIME", UI_MUTED);
            ui_text_right(c, right, y, t, UI_INK);
        }
        if (g->mode == MODE_CAMPAIGN && app->progress.best_moves[g->level] > 0) {
            snprintf(line, sizeof line, "BEST %d",
                     app->progress.best_moves[g->level]);
            ui_text_right(c, right, y + 18, line, UI_GOOD);
        }
    }
    draw_layer(app, c, 0, app->overlay == OVERLAY_NONE ? -1 : -2, accent);
}

static const char *play_tip(const App *app, char *buffer, size_t size)
{
    const Game *g = &app->game;
    int target = app->hover_target;
    if (g->mode == MODE_DEMO) return "DEMO - PRESS ANY KEY";
    if (g->won) return g->mode == MODE_RUSH ? "WIRED! NEXT BOARD..." :
                                              "EVERY LIGHT IS OUT";
    if (target >= 0 && target < MAX_CELLS) {
        snprintf(buffer, size, "SWITCH %c%d - FLIPS THE MARKED SWITCHES",
                 'A' + target % g->puzzle.rules.w,
                 target / g->puzzle.rules.w + 1);
        return buffer;
    }
    switch (target) {
    case BTN_HINT: return g->mode == MODE_RUSH ? "SHOW A PRESS - COSTS 5 SECONDS" :
                                                 "SHOW A PRESS - CAPS STARS AT 2";
    case BTN_UNDO: return "TAKE BACK THE LAST PRESS (OR RIGHT CLICK)";
    case BTN_RESET: return "RESTORE THIS PUZZLE TO ITS START";
    case BTN_NEW: return "WIRE A FRESH PUZZLE";
    case BTN_MENU: return "PAUSE, RESTART, SETTINGS, QUIT";
    default: break;
    }
    if (g->moves == 0 && g->puzzle.tip != NULL) return g->puzzle.tip;
    if (g->moves == 0 && g->mode == MODE_RUSH)
        return "SOLVE FAST - EACH BOARD ADDS 8 SECONDS";
    return "ARROWS + ENTER OR CLICK - T HINT - U UNDO";
}

static void draw_result(const App *app, Canvas *c)
{
    const Game *g = &app->game;
    uint32_t accent = accent_for(app);
    double t = app->result_time;
    GameRect panel = R(76, 92, 300, 210);
    char line[48];
    char time_text[16];
    if (t < 0.0) return;
    {
        double k = t < 0.25 ? t / 0.25 : 1.0;
        int lift = (int)((1.0 - k) * 18.0);
        panel.y += lift;
        draw_blend_rect(c, BOARD_PANEL_X, BOARD_PANEL_Y, BOARD_PANEL_W,
                        BOARD_PANEL_H, 0x020707, (unsigned)(110.0 * k));
    }
    ui_panel(c, panel, 236u, UI_BRASS_HI);
    ui_text_big(c, panel.x + panel.w / 2, panel.y + 14, "LIGHTS OUT!", 0xffdd7c, 2);
    for (int s = 0; s < 3; s++) {
        double since = t - (0.35 + 0.3 * s);
        bool earned = s < app->result_stars && since >= 0.0;
        int radius = 15;
        if (earned && since < 0.25) radius = (int)(15.0 + 8.0 * sin(since / 0.25 * M_PI));
        ui_star(c, panel.x + panel.w / 2 - 44 + s * 44, panel.y + 70, radius,
                earned, 0xffd35a);
    }
    snprintf(line, sizeof line, "MOVES %d   PAR %d", g->moves, g->puzzle.par);
    ui_text_center(c, panel.x + panel.w / 2, panel.y + 98, line, UI_INK);
    format_time(time_text, sizeof time_text, g->elapsed);
    if (g->hints > 0)
        snprintf(line, sizeof line, "TIME %s   HINTS %d", time_text, g->hints);
    else
        snprintf(line, sizeof line, "TIME %s", time_text);
    ui_text_center(c, panel.x + panel.w / 2, panel.y + 118, line, UI_MUTED);
    if (t > 1.2) {
        const char *flag = NULL;
        if (app->unlocked_chapter >= 0) {
            snprintf(line, sizeof line, "NEW ROOM: %s",
                     levels_chapter(app->unlocked_chapter)->name);
            flag = line;
        } else if (app->result_record) {
            flag = "NEW BEST!";
        } else if (g->moves <= g->puzzle.par && g->hints == 0) {
            flag = "PERFECT - SOLVED AT PAR";
        }
        if (flag != NULL)
            ui_text_center(c, panel.x + panel.w / 2, panel.y + 142, flag,
                           (int)(t * 4.0) % 2 == 0 ? accent : UI_BRASS_HI);
    }
    draw_buttons(app, c, app->overlay_focus, accent);
}

static void draw_pause(const App *app, Canvas *c)
{
    GameRect panel = R(136, 80, 180, 216);
    draw_darken(c, 0, 0, CANVAS_W, CANVAS_H, 140u);
    ui_panel(c, panel, 240u, UI_BRASS_HI);
    ui_text_big(c, panel.x + panel.w / 2, panel.y + 12, "PAUSED", 0xffdd7c, 2);
    draw_buttons(app, c, app->overlay_focus, accent_for(app));
}

static void draw_play(const App *app, Canvas *c)
{
    const Game *g = &app->game;
    const PuzzleRules *r = &g->puzzle.rules;
    int present = rules_present(r);
    int lit = game_lit(g);
    char tip[80];
    /* The room darkens as its lights go out. */
    unsigned keep = 255u - (unsigned)(85 * (present - lit) / imaxi(1, present));
    draw_darken(c, 0, 0, CANVAS_W, CANVAS_H, keep);

    ui_panel(c, R(BOARD_PANEL_X, BOARD_PANEL_Y, BOARD_PANEL_W, BOARD_PANEL_H),
             168u, UI_BRASS);
    board_header(app, c);
    draw_board(app, c, app_board_area(), app->overlay == OVERLAY_NONE &&
               g->mode != MODE_DEMO);
    sidebar(app, c);
    fx_draw(&app->fx, c);

    if (g->mode == MODE_RUSH && app->rush_popup > 0.0) {
        char pts[24];
        int rise = (int)((1.4 - app->rush_popup) * 30.0);
        snprintf(pts, sizeof pts, "+%d", app->rush_last_points);
        ui_text_big(c, BOARD_PANEL_X + BOARD_PANEL_W / 2, 170 - rise, pts,
                    0xffe08a, 3);
        ui_text_center(c, BOARD_PANEL_X + BOARD_PANEL_W / 2, 220 - rise,
                       "+8 SECONDS", UI_GOOD);
    }
    if (app->overlay == OVERLAY_RESULT) draw_result(app, c);
    tip_bar(c, play_tip(app, tip, sizeof tip));
    if (app->overlay == OVERLAY_PAUSE) draw_pause(app, c);
}

/* ------------------------------------------------------------- title */

static void draw_sky(const App *app, Canvas *c)
{
    uint32_t state = 0x51a7u;
    for (int i = 0; i < 46; i++) {
        int x = 130 + (int)(rules_random(&state) % 380u);
        int y = 4 + (int)(rules_random(&state) % 128u);
        double phase = (double)(rules_random(&state) % 628u) / 100.0;
        double k = 0.5 + 0.5 * sin(app->time * (0.6 + (i % 5) * 0.3) + phase);
        draw_blend_rect(c, x, y, 1, 1, 0xdfefff, (unsigned)(60.0 + 150.0 * k));
    }
}

static void draw_title(const App *app, Canvas *c)
{
    double t = app->screen_time;
    float power = (float)fmin(1.0, t / 1.1);
    char line[48];
    /* Power-up flicker as the sign comes on. */
    if (t < 1.1 && ((int)(t * 23.0) % 5 == 0)) power *= 0.35f;
    if (app->settings.reduced_motion) power = 1.0f;
    draw_sky(app, c);
    ui_marquee(c, 320, 14, "KILIX", 7, 0x8fe3ff, app->time, power);
    ui_marquee(c, 320, 70, "LIGHTS", 7, 0xffc45a, app->time + 1.0, power);
    ui_text_center(c, 320, 126, "SWITCH EVERY LIGHT OFF", 0xc9d6d0);

    ui_panel(c, R(424, 148, 196, 230), 200u, UI_BRASS);
    draw_buttons(app, c, app->focus, 0xf2b950);

    /* Progress at a glance. */
    draw_blend_rect(c, 14, 352, 238, 38, 0x050b0c, 170u);
    draw_frame(c, 14, 352, 238, 38, 1, 0x5a4a2a);
    ui_star(c, 30, 365, 8, true, 0xffd35a);
    snprintf(line, sizeof line, "%d / %d", progress_total_stars(&app->progress),
             LEVEL_COUNT * 3);
    ui_text(c, 44, 358, line, UI_INK);
    if (app->progress.daily_streak > 0)
        snprintf(line, sizeof line, "DAILY STREAK %d", app->progress.daily_streak);
    else
        snprintf(line, sizeof line, "%u SOLVED", app->progress.solved_total);
    ui_text(c, 130, 358, line, UI_MUTED);
    ui_text(c, 24, 374, "ENTER SELECT  ? HELP  Q QUIT", 0x8d9a96);
    ui_text_right(c, 620, 386, "V" KILIX_LIGHTS_VERSION, 0x6e7a77);
}

/* ------------------------------------------------------------ levels */

static void draw_levels(const App *app, Canvas *c)
{
    const ChapterInfo *info = levels_chapter(app->chapter);
    Button buttons[MAX_BUTTONS];
    int n = app_buttons(app, buttons, MAX_BUTTONS);
    char line[48];

    draw_darken(c, 0, 0, CANVAS_W, CANVAS_H, 200u);
    for (int i = 0; i < n; i++) {
        const Button *b = &buttons[i];
        if (b->id >= BTN_CHAPTER0 && b->id <= BTN_CHAPTER_LAST) {
            int chapter = b->id - BTN_CHAPTER0;
            uint32_t acc = levels_chapter(chapter)->accent;
            bool hover = app->hover_target == b->id;
            draw_blend_rect(c, b->rect.x, b->rect.y, b->rect.w, b->rect.h,
                            b->active ? draw_mix(acc, 0x000000, 150u) : 0x081214,
                            b->active ? 230u : 190u);
            draw_frame(c, b->rect.x, b->rect.y, b->rect.w, b->rect.h,
                       b->active ? 2 : 1,
                       b->active || hover ? acc : 0x4a4232);
            if (b->enabled) {
                ui_text_center(c, b->rect.x + b->rect.w / 2, b->rect.y + 6,
                               b->label, b->active ? 0xfff3d6 :
                               draw_mix(acc, 0xa0a0a0, 120u));
            } else {
                ui_lock(c, b->rect.x + b->rect.w / 2, b->rect.y + 13, 0x6f6a5c);
            }
        }
    }
    ui_panel(c, R(22, 44, 596, 54), 200u, info->accent);
    font_draw_scaled(c, 37, 51, info->name, 0x060c0e, 2);
    font_draw_scaled(c, 36, 50, info->name, info->accent, 2);
    ui_text(c, 36, 80, info->twist, UI_MUTED);
    ui_star(c, 542, 64, 9, true, 0xffd35a);
    snprintf(line, sizeof line, "%d/%d",
             progress_chapter_stars(&app->progress, app->chapter),
             LEVELS_PER_CHAPTER * 3);
    ui_text(c, 556, 57, line, UI_INK);

    for (int i = 0; i < n; i++) {
        const Button *b = &buttons[i];
        int index;
        int level;
        bool focus;
        bool hover;
        Puzzle puzzle;
        GameRect r;
        if (b->id < BTN_LEVEL0 || b->id > BTN_LEVEL_LAST) continue;
        index = b->id - BTN_LEVEL0;
        level = app->chapter * LEVELS_PER_CHAPTER + index;
        r = b->rect;
        focus = app->focus == index;
        hover = app->hover_target == b->id;
        if ((focus || hover) && b->enabled)
            draw_glow(c, r.x + r.w / 2, r.y + r.h / 2, r.w * 3 / 4, info->accent,
                      60u);
        draw_blend_rect(c, r.x, r.y, r.w, r.h, b->enabled ? 0x0c2226 : 0x070c0d,
                        b->enabled ? 225u : 215u);
        draw_frame(c, r.x, r.y, r.w, r.h, focus || hover ? 2 : 1,
                   focus || hover ? (b->enabled ? info->accent : 0x6f6a5c) :
                   0x5a4a2a);
        snprintf(line, sizeof line, "%d", index + 1);
        font_draw_scaled(c, r.x + 8, r.y + 6, line,
                         b->enabled ? UI_BRASS_HI : 0x5d5a50, 2);
        if (!b->enabled) {
            ui_lock(c, r.x + r.w / 2, r.y + r.h / 2, 0x6f6a5c);
            continue;
        }
        for (int s = 0; s < 3; s++)
            ui_star(c, r.x + r.w - 40 + s * 14, r.y + 14, 6,
                    s < app->progress.stars[level], 0xffd35a);
        if (levels_campaign(level, &puzzle))
            ui_mini_board(c, R(r.x + 16, r.y + 34, r.w - 32, 54), &puzzle.rules,
                          app->progress.stars[level] > 0 ? NULL : &puzzle.start,
                          info->accent);
        ui_text_center(c, r.x + r.w / 2, r.y + r.h - 22, b->label,
                       app->progress.stars[level] > 0 ? UI_GOOD : UI_INK);
    }
    draw_buttons(app, c, app->focus, info->accent);
    {
        int level = app->chapter * LEVELS_PER_CHAPTER + app->level_focus;
        const char *text = "ENTER PLAY   TAB NEXT ROOM   1-0 PICK";
        if (app->level_focus < LEVELS_PER_CHAPTER &&
            !progress_level_unlocked(&app->progress, level))
            text = "SOLVE THE EARLIER LEVELS TO OPEN THIS ONE";
        else if (app->level_focus < LEVELS_PER_CHAPTER &&
                 app->progress.best_moves[level] > 0) {
            Puzzle puzzle;
            if (levels_campaign(level, &puzzle)) {
                snprintf(line, sizeof line, "BEST %d MOVES - PAR %d",
                         app->progress.best_moves[level], puzzle.par);
                text = line;
            }
        }
        draw_blend_rect(c, 130, 364, 488, 26, 0x050b0c, 185u);
        draw_frame(c, 130, 364, 488, 26, 1, 0x5a4a2a);
        ui_text_center(c, 374, 370, text, 0xe6d8bc);
    }
}

/* ------------------------------------------------------------- quick */

static const char *const wiring_notes[QUICK_WIRING_COUNT] = {
    "FLIPS ITSELF AND FOUR NEIGHBOURS",
    "FLIPS ITSELF AND FOUR DIAGONALS",
    "FLIPS ALL EIGHT AROUND IT",
    "PLUS WIRING THAT WRAPS AT EDGES",
    "PLUS WIRING - DIM, BRIGHT, OFF",
};

static void draw_quick(const App *app, Canvas *c)
{
    const Settings *s = &app->settings;
    Button buttons[MAX_BUTTONS];
    int n = app_buttons(app, buttons, MAX_BUTTONS);
    char line[48];
    Puzzle preview;
    uint32_t accent = 0xf2b950;
    static const char *const labels[3] = {"SIZE", "WIRING", "DIFFICULTY"};

    draw_darken(c, 0, 0, CANVAS_W, CANVAS_H, 150u);
    ui_panel(c, R(60, 36, 520, 318), 220u, UI_BRASS);
    ui_text_big(c, 320, 48, "QUICK PLAY", UI_BRASS_HI, 2);
    for (int i = 0; i < n; i++) {
        const Button *b = &buttons[i];
        int row;
        bool focus;
        if (b->id < BTN_QROW0 || b->id > BTN_QROW_LAST) continue;
        row = b->id - BTN_QROW0;
        focus = app->focus == row;
        if (focus) {
            draw_blend_rect(c, b->rect.x, b->rect.y, b->rect.w, b->rect.h,
                            accent, 40u);
            draw_glow(c, b->rect.x + 8, b->rect.y + 17, 7, accent, 200u);
            draw_disc(c, b->rect.x + 8, b->rect.y + 17, 2, 0xfff0c0);
        }
        ui_text(c, b->rect.x + 18, b->rect.y + 10, labels[row],
                focus ? 0xfff3d6 : UI_MUTED);
        if (row == 0) snprintf(line, sizeof line, "%dX%d", s->quick_size, s->quick_size);
        else if (row == 1) snprintf(line, sizeof line, "%s",
                                    levels_quick_wiring_name(s->quick_wiring));
        else snprintf(line, sizeof line, "%s",
                      levels_difficulty_name(s->quick_difficulty));
        ui_text_center(c, 276, b->rect.y + 10, line, focus ? UI_BRASS_HI : UI_INK);
    }
    for (int i = 0; i < n; i++) {
        const Button *b = &buttons[i];
        if (b->style != 2) continue;
        ui_arrow(c, b->rect.x + b->rect.w / 2, b->rect.y + b->rect.h / 2,
                 b->id >= BTN_QRIGHT0 ? 1 : -1,
                 app->hover_target == b->id ? 0xffffff : UI_BRASS);
    }
    ui_text(c, 96, 248, wiring_notes[s->quick_wiring], UI_MUTED);
    {
        uint16_t best = app->progress.quick_best[s->quick_size - 3][s->quick_wiring];
        if (best > 0) {
            if (best == 1) snprintf(line, sizeof line, "BEST: SOLVED AT PAR");
            else snprintf(line, sizeof line, "BEST: PAR + %d", best - 1);
            ui_text(c, 96, 270, line, UI_GOOD);
        }
    }
    /* A live preview: a sample of what this setting wires up. */
    levels_quick(s->quick_size, s->quick_wiring, s->quick_difficulty, 7u, &preview);
    draw_blend_rect(c, 384, 92, 172, 172, 0x050b0c, 160u);
    draw_frame(c, 384, 92, 172, 172, 1, 0x5a4a2a);
    ui_mini_board(c, R(396, 104, 148, 148), &preview.rules, &preview.start,
                  accent);
    snprintf(line, sizeof line, "SAMPLE PAR %d", preview.par);
    ui_text_center(c, 470, 272, line, UI_MUTED);
    draw_buttons(app, c, app->focus, accent);
}

/* ---------------------------------------------------------- settings */

static void draw_settings(const App *app, Canvas *c)
{
    Button buttons[MAX_BUTTONS];
    int n = app_buttons(app, buttons, MAX_BUTTONS);
    char value[24];
    uint32_t accent = 0xf2b950;

    draw_darken(c, 0, 0, CANVAS_W, CANVAS_H, 140u);
    ui_panel(c, R(90, 18, 460, 360), 225u, UI_BRASS);
    ui_text_big(c, 320, 30, "SETTINGS", UI_BRASS_HI, 2);
    for (int i = 0; i < n; i++) {
        const Button *b = &buttons[i];
        int row;
        bool focus;
        if (b->id < BTN_SROW0 || b->id > BTN_SROW_LAST) continue;
        row = b->id - BTN_SROW0;
        focus = app->focus == row;
        if (focus) {
            draw_blend_rect(c, b->rect.x, b->rect.y, b->rect.w, b->rect.h,
                            accent, 38u);
            draw_glow(c, b->rect.x + 8, b->rect.y + 12, 7, accent, 200u);
            draw_disc(c, b->rect.x + 8, b->rect.y + 12, 2, 0xfff0c0);
        }
        ui_text(c, b->rect.x + 20, b->rect.y + 5, b->label,
                row == SETTINGS_ROWS - 1 ? UI_WARN :
                (focus ? 0xfff3d6 : UI_INK));
        if (row == SETTINGS_ROWS - 1) continue;
        if (row < 3) {
            int v = row == 0 ? app->settings.master :
                    (row == 1 ? app->settings.sfx : app->settings.music);
            ui_meter(c, 382, b->rect.y + 3, v, VOLUME_STEPS,
                     app->settings.muted ? 0x7a7466 : accent);
            snprintf(value, sizeof value, "%d", v);
            ui_text_right(c, 498, b->rect.y + 5, value, UI_INK);
        } else {
            const Settings *s = &app->settings;
            bool on = row == 3 ? !s->muted : row == 4 ? !s->reduced_motion :
                      row == 5 ? s->shake : row == 6 ? s->show_timer :
                      s->attract;
            snprintf(value, sizeof value, "%s",
                     row == 4 ? (on ? "FULL" : "REDUCED") : (on ? "ON" : "OFF"));
            ui_text_center(c, 439, b->rect.y + 5, value,
                           on ? UI_GOOD : 0xc0a090);
        }
    }
    for (int i = 0; i < n; i++) {
        const Button *b = &buttons[i];
        if (b->style != 2) continue;
        ui_arrow(c, b->rect.x + b->rect.w / 2, b->rect.y + b->rect.h / 2,
                 b->id >= BTN_SRIGHT0 ? 1 : -1,
                 app->hover_target == b->id ? 0xffffff : UI_BRASS);
    }
    if (!sound_available())
        ui_text_center(c, 320, 314, "NO AUDIO OUTPUT FOUND - PLAYING SILENTLY",
                       0x8d9a96);
    draw_buttons(app, c, app->focus, accent);
}

/* ------------------------------------------------------------- stats */

static void stat_row(Canvas *c, int x, int y, int w, const char *label,
                     const char *value)
{
    ui_text(c, x, y, label, UI_MUTED);
    ui_text_right(c, x + w, y, value, UI_INK);
}

static void draw_stats(const App *app, Canvas *c)
{
    const Progress *p = &app->progress;
    char v[32];
    int y = 92;
    draw_darken(c, 0, 0, CANVAS_W, CANVAS_H, 140u);
    ui_panel(c, R(36, 22, 568, 352), 225u, UI_BRASS);
    ui_text_big(c, 320, 34, "STATS", UI_BRASS_HI, 2);

    ui_text(c, 60, 70, "WORKBENCH", 0xf2b950);
    snprintf(v, sizeof v, "%d / %d", progress_total_stars(p), LEVEL_COUNT * 3);
    stat_row(c, 60, y, 240, "CAMPAIGN STARS", v); y += 20;
    {
        int solved = 0;
        for (int i = 0; i < LEVEL_COUNT; i++) solved += p->stars[i] > 0u;
        snprintf(v, sizeof v, "%d / %d", solved, LEVEL_COUNT);
    }
    stat_row(c, 60, y, 240, "LEVELS SOLVED", v); y += 20;
    snprintf(v, sizeof v, "%u", p->solved_total);
    stat_row(c, 60, y, 240, "PUZZLES SOLVED", v); y += 20;
    snprintf(v, sizeof v, "%u", p->perfect_total);
    stat_row(c, 60, y, 240, "SOLVED AT PAR", v); y += 20;
    snprintf(v, sizeof v, "%u", p->presses_total);
    stat_row(c, 60, y, 240, "SWITCHES FLIPPED", v); y += 20;
    snprintf(v, sizeof v, "%u", p->hints_total);
    stat_row(c, 60, y, 240, "HINTS TAKEN", v); y += 20;
    snprintf(v, sizeof v, "%uH %02uM", p->play_seconds / 3600u,
             p->play_seconds / 60u % 60u);
    stat_row(c, 60, y, 240, "TIME PLAYED", v); y += 28;
    ui_text(c, 60, y, "DAILY PUZZLE", 0xf2b950); y += 22;
    snprintf(v, sizeof v, "%u", p->daily_streak);
    stat_row(c, 60, y, 240, "CURRENT STREAK", v); y += 20;
    snprintf(v, sizeof v, "%u", p->daily_best_streak);
    stat_row(c, 60, y, 240, "BEST STREAK", v); y += 20;
    if (p->daily_last == app->today && p->daily_best_moves > 0)
        snprintf(v, sizeof v, "%u MOVES", p->daily_best_moves);
    else
        snprintf(v, sizeof v, "NOT YET");
    stat_row(c, 60, y, 240, "TODAY", v);

    ui_text(c, 348, 70, "RUSH HIGH SCORES", 0xf2b950);
    for (int i = 0; i < RUSH_TABLE; i++) {
        char rank[16];
        int ry = 92 + i * 20;
        snprintf(rank, sizeof rank, "%d.", i + 1);
        ui_text(c, 348, ry, rank, UI_MUTED);
        if (p->rush[i].score == 0u) {
            ui_text(c, 376, ry, "---", 0x5d6866);
            continue;
        }
        snprintf(v, sizeof v, "%u", p->rush[i].score);
        ui_text(c, 376, ry, v, i == 0 ? UI_BRASS_HI : UI_INK);
        snprintf(v, sizeof v, "%u BOARDS", p->rush[i].solved);
        ui_text_right(c, 580, ry, v, UI_MUTED);
    }
    snprintf(v, sizeof v, "%u", p->rush_runs);
    stat_row(c, 348, 196, 232, "RUNS PLAYED", v);
    ui_text(c, 348, 224, "ROOMS", 0xf2b950);
    for (int ch = 0; ch < CHAPTER_COUNT; ch++) {
        static const char *const names[CHAPTER_COUNT] = {
            "WORKSHOP", "GREENHOUSE", "OBSERVATORY", "THEATRE", "POWERHOUSE"
        };
        int ry = 246 + ch * 18;
        const ChapterInfo *info = levels_chapter(ch);
        bool open = progress_chapter_unlocked(p, ch);
        ui_text(c, 348, ry, names[ch], open ? UI_MUTED : 0x4d5654);
        if (!open) {
            ui_lock(c, 574, ry + 7, 0x5d6866);
            continue;
        }
        draw_rect(c, 448, ry + 5, 100, 5, 0x223033);
        draw_rect(c, 448, ry + 5, 100 * progress_chapter_stars(p, ch) /
                  (LEVELS_PER_CHAPTER * 3), 5, info->accent);
        snprintf(v, sizeof v, "%d", progress_chapter_stars(p, ch));
        ui_text_right(c, 580, ry, v, UI_INK);
    }
    draw_buttons(app, c, app->focus, 0xf2b950);
}

/* -------------------------------------------------------------- help */

static void help_demo_board(const App *app, Canvas *c, GameRect area,
                            int wiring, int states, bool wrap, double t)
{
    PuzzleRules r = rules_make(wrap ? 4 : 3, wrap ? 4 : 3, (Wiring)wiring,
                               states, wrap);
    Board b;
    int presses = (int)(t / 1.4) % (states == 3 ? 3 : 2);
    int origin = wrap ? 0 : 4;
    memset(&b, 0, sizeof b);
    for (int i = 0; i < presses; i++) (void)rules_press(&r, &b, origin);
    for (int cell = 0; cell < r.w * r.h; cell++) {
        GameRect cr = board_cell_rect(&r, area, cell);
        float light = (float)b.v[cell] / (float)(states - 1);
        if (light > 0.0f)
            draw_glow(c, cr.x + cr.w / 2, cr.y + cr.h / 2, cr.w, 0xffa834,
                      (unsigned)(light * 90.0f));
        art_draw_switch(c, cr.x, cr.y, cr.w, light, false, cell == origin, false);
        draw_lever(c, cr, light, false);
    }
    (void)app;
}

static void draw_help(const App *app, Canvas *c)
{
    static const char *const titles[HELP_PAGES] = {
        "HOW TO PLAY", "WIRINGS", "CONTROLS", "STARS AND MODES"
    };
    char page[32];
    double t = app->help_time;
    draw_darken(c, 0, 0, CANVAS_W, CANVAS_H, 140u);
    ui_panel(c, R(36, 22, 568, 352), 228u, UI_BRASS);
    ui_text_big(c, 320, 34, titles[app->help_page], UI_BRASS_HI, 2);

    if (app->help_page == 0) {
        static const char *const lines[] = {
            "EVERY SWITCH FLIPS ITSELF AND THE", "SWITCHES WIRED TO IT.", "",
            "TURN EVERY LIGHT OFF TO WIN.", "",
            "ORDER NEVER MATTERS, AND A SECOND", "PRESS UNDOES THE FIRST.", "",
            "PAR IS THE FEWEST PRESSES THAT", "CAN DO IT. HOVER A SWITCH TO",
            "SEE WHAT IT WILL FLIP."
        };
        draw_blend_rect(c, 66, 92, 190, 190, 0x050b0c, 150u);
        help_demo_board(app, c, R(76, 102, 170, 170), WIRE_PLUS, 2, false, t);
        ui_text_center(c, 161, 290, "WATCH THE MIDDLE SWITCH", UI_MUTED);
        for (size_t i = 0; i < sizeof lines / sizeof lines[0]; i++)
            ui_text(c, 286, 96 + (int)i * 18, lines[i], UI_INK);
    } else if (app->help_page == 1) {
        static const struct {
            const char *name;
            const char *a;
            const char *b;
            int wiring;
            int states;
            bool wrap;
        } kinds[5] = {
            {"PLUS", "ITSELF AND", "FOUR SIDES", WIRE_PLUS, 2, false},
            {"CROSS", "ITSELF AND", "4 DIAGONALS", WIRE_CROSS, 2, false},
            {"BLOCK", "ITSELF AND", "ALL EIGHT", WIRE_BLOCK, 2, false},
            {"WRAP", "EDGES REACH", "THE FAR SIDE", WIRE_PLUS, 2, true},
            {"DIMMER", "DIM, BRIGHT,", "THEN OFF", WIRE_PLUS, 3, false},
        };
        for (int k = 0; k < 5; k++) {
            int x = 50 + k * 110;
            draw_blend_rect(c, x, 84, 100, 236, 0x050b0c, 150u);
            draw_frame(c, x, 84, 100, 236, 1, 0x5a4a2a);
            ui_text_center(c, x + 50, 92, kinds[k].name, UI_BRASS_HI);
            help_demo_board(app, c, R(x + 8, 116, 84, 84), kinds[k].wiring,
                            kinds[k].states, kinds[k].wrap, t + k * 0.3);
            ui_text_center(c, x + 50, 214, kinds[k].a, UI_INK);
            ui_text_center(c, x + 50, 232, kinds[k].b, UI_INK);
            ui_text_center(c, x + 50, 262,
                           k == 0 ? "WORKSHOP" : k == 1 || k == 2 ? "OBSERVATORY" :
                           k == 3 ? "POWERHOUSE" : "THEATRE", UI_MUTED);
            if (k == 0)
                ui_text_center(c, x + 50, 282, "+ GREENHOUSE", UI_MUTED);
        }
    } else if (app->help_page == 2) {
        static const struct { const char *key; const char *what; } keys[] = {
            {"ARROWS/WASD", "MOVE"}, {"ENTER/SPACE", "FLIP SWITCH"},
            {"CLICK", "FLIP SWITCH"}, {"RIGHT CLICK", "UNDO"},
            {"T", "HINT"}, {"U", "UNDO"}, {"R", "RESET PUZZLE"},
            {"N", "NEW / NEXT"}, {"ESC / P", "PAUSE / BACK"},
            {"M", "MUTE"}, {"3 - 7", "QUICK BOARD SIZE"}, {"? / H", "HELP"},
            {"TAB  [ ]", "CHANGE ROOM"}, {"Q", "QUIT"},
        };
        for (size_t i = 0; i < sizeof keys / sizeof keys[0]; i++) {
            int col = (int)i % 2;
            int row = (int)i / 2;
            int x = 70 + col * 270;
            int y = 86 + row * 34;
            int w = ui_keycap(c, x, y, keys[i].key);
            ui_text(c, x + w + 10, y + 3, keys[i].what, UI_INK);
        }
    } else {
        static const char *const lines[] = {
            "CAMPAIGN  FIVE ROOMS OF TEN LEVELS. SOLVE SIX",
            "          TO OPEN THE NEXT ROOM.",
            "QUICK     ANY SIZE AND WIRING, FRESH EVERY TIME.",
            "DAILY     ONE PUZZLE A DAY. KEEP A STREAK.",
            "RUSH      THREE MINUTES. EACH SOLVE ADDS 8 SECONDS;",
            "          HINTS COST 5.",
        };
        for (int s = 0; s < 3; s++) {
            int y = 92 + s * 30;
            for (int k = 0; k < 3; k++)
                ui_star(c, 74 + k * 18, y + 7, 7, k <= 2 - s, 0xffd35a);
            ui_text(c, 136, y, s == 0 ? "SOLVE AT PAR WITHOUT HINTS" :
                    s == 1 ? "WITHIN PAR + HALF, OR WITH HINTS" :
                    "ANY SOLVE", UI_INK);
        }
        for (size_t i = 0; i < sizeof lines / sizeof lines[0]; i++)
            ui_text(c, 66, 194 + (int)i * 20, lines[i], UI_INK);
    }
    snprintf(page, sizeof page, "%d / %d", app->help_page + 1, HELP_PAGES);
    ui_text_center(c, 214, 346, page, UI_MUTED);
    draw_buttons(app, c, app->focus, 0xf2b950);
}

/* --------------------------------------------------------- rush end */

static void draw_rush_end(const App *app, Canvas *c)
{
    char line[48];
    draw_darken(c, 0, 0, CANVAS_W, CANVAS_H, 140u);
    ui_panel(c, R(140, 40, 360, 318), 230u, UI_BRASS_HI);
    ui_text_big(c, 320, 54, "TIME!", UI_BRASS_HI, 3);
    snprintf(line, sizeof line, "%d", app->rush_score);
    ui_text_big(c, 320, 104, line, 0xfff0cf, 3);
    snprintf(line, sizeof line, "%d BOARDS WIRED", app->rush_solved);
    ui_text_center(c, 320, 154, line, UI_INK);
    if (app->rush_rank >= 0) {
        snprintf(line, sizeof line, app->rush_rank == 0 ? "NEW HIGH SCORE!" :
                 "HIGH SCORE #%d", app->rush_rank + 1);
        ui_text_center(c, 320, 176, line,
                       (int)(app->screen_time * 4.0) % 2 ? 0xf2b950 : UI_BRASS_HI);
    }
    for (int i = 0; i < 3 && app->progress.rush[i].score > 0u; i++) {
        snprintf(line, sizeof line, "%d.  %u", i + 1, app->progress.rush[i].score);
        ui_text_center(c, 320, 206 + i * 20, line,
                       i == app->rush_rank ? UI_BRASS_HI : UI_MUTED);
    }
    draw_buttons(app, c, app->focus, 0xf2b950);
}

static void draw_confirm(const App *app, Canvas *c)
{
    draw_darken(c, 0, 0, CANVAS_W, CANVAS_H, 120u);
    ui_panel(c, R(200, 140, 240, 116), 245u, UI_WARN);
    ui_text_center(c, 320, 156, "RESET ALL PROGRESS?", UI_WARN);
    ui_text_center(c, 320, 180, "STARS, RECORDS, SCORES", UI_MUTED);
    draw_buttons(app, c, app->overlay_focus, UI_WARN);
}

/* -------------------------------------------------------------- main */

static void shift_canvas(Canvas *c, int dx, int dy)
{
    static uint32_t copy[CANVAS_W * CANVAS_H];
    if (dx == 0 && dy == 0) return;
    memcpy(copy, c->px, sizeof copy);
    for (int y = 0; y < CANVAS_H; y++) {
        int sy = iclampi(y - dy, 0, CANVAS_H - 1);
        for (int x = 0; x < CANVAS_W; x++) {
            int sx = iclampi(x - dx, 0, CANVAS_W - 1);
            c->px[y * CANVAS_W + x] = copy[sy * CANVAS_W + sx];
        }
    }
}

void view_draw(const App *app, Canvas *c)
{
    art_draw_backdrop(c, app_backdrop(app));
    switch (app->screen) {
    case SCREEN_TITLE: draw_title(app, c); break;
    case SCREEN_LEVELS: draw_levels(app, c); break;
    case SCREEN_QUICK: draw_quick(app, c); break;
    case SCREEN_PLAY: draw_play(app, c); break;
    case SCREEN_SETTINGS: draw_settings(app, c); break;
    case SCREEN_STATS: draw_stats(app, c); break;
    case SCREEN_HELP: draw_help(app, c); break;
    case SCREEN_RUSH_END: draw_rush_end(app, c); break;
    default: break;
    }
    if (app->screen != SCREEN_PLAY) fx_draw(&app->fx, c);
    if (app->overlay == OVERLAY_CONFIRM) draw_confirm(app, c);
    if (app->toast_time > 0.0) {
        int w = draw_text_width(app->toast) + 28;
        unsigned a = (unsigned)(fmin(1.0, app->toast_time * 3.0) * 230.0);
        draw_blend_rect(c, 320 - w / 2, 4, w, 22, 0x0c1a10, a);
        draw_frame(c, 320 - w / 2, 4, w, 22, 1, UI_GOOD);
        ui_text_center(c, 320, 8, app->toast, UI_GOOD);
    }
    if (!app->settings.reduced_motion) {
        int dx;
        int dy;
        fx_offset(&app->fx, &dx, &dy);
        shift_canvas(c, dx, dy);
    }
    if (app->fade > 0.0)
        draw_darken(c, 0, 0, CANVAS_W, CANVAS_H,
                    (unsigned)(255.0 * (1.0 - fmin(1.0, app->fade))));
}

/* app.h - screens, menus, input routing, progression and presentation.
 *
 * app.c owns state and input; view.c draws a const App. Every clickable
 * thing comes from app_buttons(), so drawing and hit-testing can never
 * disagree. Board cells are targets 0..48; buttons are ButtonId values.
 */
#ifndef KILIX_LIGHTS_APP_H
#define KILIX_LIGHTS_APP_H

#include "art.h"
#include "canvas.h"
#include "fx.h"
#include "game.h"
#include "input.h"
#include "save.h"

#include <time.h>

/* Fixed canvas layout (640x400 logical pixels). */
enum {
    BOARD_PANEL_X = 14, BOARD_PANEL_Y = 30, BOARD_PANEL_W = 424,
    BOARD_PANEL_H = 336,
    SIDE_X = 448, SIDE_Y = 30, SIDE_W = 178, SIDE_H = 336,
    TIP_Y = 372
};

typedef enum AppAction {
    APP_CONTINUE = 0,
    APP_QUIT
} AppAction;

typedef enum Screen {
    SCREEN_TITLE = 0,
    SCREEN_LEVELS,
    SCREEN_QUICK,
    SCREEN_PLAY,
    SCREEN_SETTINGS,
    SCREEN_STATS,
    SCREEN_HELP,
    SCREEN_RUSH_END,
    SCREEN_COUNT
} Screen;

typedef enum Overlay {
    OVERLAY_NONE = 0,
    OVERLAY_PAUSE,
    OVERLAY_RESULT,
    OVERLAY_CONFIRM
} Overlay;

typedef enum ButtonId {
    BTN_NONE = -1,
    BTN_FIRST = 100,
    /* title menu */
    BTN_CAMPAIGN = BTN_FIRST, BTN_QUICK, BTN_DAILY, BTN_RUSH, BTN_STATS,
    BTN_SETTINGS, BTN_HELP, BTN_QUIT,
    /* play sidebar */
    BTN_HINT, BTN_UNDO, BTN_RESET, BTN_NEW, BTN_MENU,
    /* pause */
    BTN_RESUME, BTN_RESTART, BTN_PAUSE_HELP, BTN_PAUSE_SETTINGS, BTN_TO_TITLE,
    /* result */
    BTN_NEXT, BTN_RETRY, BTN_RESULT_MENU,
    /* level select */
    BTN_CHAPTER0, BTN_CHAPTER_LAST = BTN_CHAPTER0 + CHAPTER_COUNT - 1,
    BTN_LEVEL0, BTN_LEVEL_LAST = BTN_LEVEL0 + LEVELS_PER_CHAPTER - 1,
    BTN_BACK,
    /* quick setup: value rows and their arrows */
    BTN_QROW0, BTN_QROW_LAST = BTN_QROW0 + 2,
    BTN_QLEFT0, BTN_QLEFT_LAST = BTN_QLEFT0 + 2,
    BTN_QRIGHT0, BTN_QRIGHT_LAST = BTN_QRIGHT0 + 2,
    BTN_START,
    /* settings rows and arrows */
    BTN_SROW0, BTN_SROW_LAST = BTN_SROW0 + 8,
    BTN_SLEFT0, BTN_SLEFT_LAST = BTN_SLEFT0 + 8,
    BTN_SRIGHT0, BTN_SRIGHT_LAST = BTN_SRIGHT0 + 8,
    /* help pages */
    BTN_HELP_PREV, BTN_HELP_NEXT,
    /* rush summary */
    BTN_RUSH_AGAIN,
    /* confirm */
    BTN_YES, BTN_NO,
    BTN_END
} ButtonId;

enum {
    SETTINGS_ROWS = 9,     /* + BACK */
    HELP_PAGES = 4,
    MAX_BUTTONS = 40,
    TITLE_MENU_ITEMS = 8
};

typedef struct Button {
    int id;
    GameRect rect;
    char label[28];
    int focus_index;       /* keyboard order, -1 if not focusable */
    bool enabled;
    bool active;           /* selected / current value */
    int style;             /* 0 button, 1 invisible hit area, 2 arrow */
} Button;

typedef struct App {
    Screen screen;
    Overlay overlay;
    Screen back_screen;           /* where help/settings return */
    bool back_to_pause;
    int focus;                    /* keyboard focus within the screen */
    int overlay_focus;
    int hover_target;
    int captured_target;
    int mouse_x;
    int mouse_y;
    bool mouse_in_view;
    bool keyboard_mode;           /* show focus rings */

    Game game;
    Settings settings;
    Progress progress;
    bool persist;                 /* write saves (interactive only) */
    bool keep_settings_file;      /* an unreadable file is left alone */
    bool keep_progress_file;
    const char *data_dir;         /* NULL = default location */
    double last_esc;              /* app->time of the last Esc key */
    bool esc_fresh;               /* that Esc followed a quiet gap */
    double save_retry;            /* seconds before retrying a failed save */
    double date_check;            /* seconds before re-reading the date */
    bool progress_dirty;
    uint32_t today;               /* YYYYMMDD, UTC calendar */
    uint32_t daily_day;           /* the day the open daily belongs to */
    uint32_t seed;

    /* level select */
    int chapter;
    int level_focus;
    /* help */
    int help_page;
    double help_time;
    /* result */
    int result_stars;
    bool result_record;
    double result_time;
    int unlocked_chapter;         /* chapter just unlocked, or -1 */
    /* rush */
    double rush_left;
    int rush_score;
    int rush_solved;
    int rush_rank;
    int rush_last_points;
    double rush_popup;
    double rush_next;             /* delay before the next rush board */
    /* demo / attract */
    bool demo;
    double idle;
    double demo_timer;
    int demo_count;               /* picks the room; never reset */
    int demo_played;              /* boards shown this demo */
    /* presentation */
    Fx fx;
    double time;
    double screen_time;
    double fade;                  /* 0 = clear, 1 = black */
    int fade_phase;               /* 0 none, 1 out, 2 in */
    Screen fade_to;
    void (*fade_action)(struct App *app, int arg);
    int fade_arg;
    char toast[48];
    double toast_time;
    int confirm_action;
} App;

void app_init(App *app);
/* Interactive startup: load settings/progress and enable saving. */
void app_load(App *app, const char *data_dir);
void app_save(App *app);
AppAction app_handle(App *app, const input_event *event);
void app_update(App *app, double dt);
void app_draw(const App *app, Canvas *canvas);

/* Topmost clickable layer: the overlay's buttons when one is open. */
int app_buttons(const App *app, Button *out, int capacity);
/* layer 0 = the screen underneath, layer 1 = the open overlay (if any). */
int app_buttons_layer(const App *app, int layer, Button *out, int capacity);
int app_target_at(const App *app, int x, int y);
GameRect app_board_area(void);
Backdrop app_backdrop(const App *app);
/* YYYYMMDD of the UTC calendar day containing `when` (the Daily's day). */
uint32_t app_utc_date(time_t when);

/* Direct entry points (also used by the headless frame tests). */
void app_open(App *app, Screen screen);
void app_start_campaign(App *app, int level);
void app_start_quick(App *app);
void app_start_daily(App *app);
void app_start_rush(App *app);
void app_start_demo(App *app);
void app_finish_rush(App *app);

bool app_interaction_selftest(void);

/* view.c */
void view_draw(const App *app, Canvas *canvas);

#endif

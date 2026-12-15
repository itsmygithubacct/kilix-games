/* Menus, settings, help and records screens, and how keys and the mouse
 * drive them and the game. The renderer lays out the clickable rows each
 * frame (G.ui); this file only reads them. */
#include "kitty_brokeout.h"

static void beep(float vol, float pitch) { sound_play(SND_MENU, vol, pitch); }

static bool key_up(int key)    { return key == KEY_UP || key == 'w'; }
static bool key_down(int key)  { return key == KEY_DOWN || key == 's'; }
static bool key_left(int key)  { return key == KEY_LEFT || key == 'a'; }
static bool key_right(int key) { return key == KEY_RIGHT || key == 'd'; }
static bool key_ok(int key)    { return key == KEY_ENTER || key == ' '; }

void game_settings_changed(void)
{
    G.soundEnabled = !G.settings.muted;
    sound_set_enabled(G.soundEnabled);
    sound_set_volume((float)G.settings.volume / 10.0f);
    G.settings.player = G.player;
    profile_save();
}

static void toggle_sound(void)
{
    G.settings.muted = !G.settings.muted;
    game_settings_changed();
    beep(0.4f, G.settings.muted ? 0.75f : 1.15f);
}

static int unlocked_zones(void)
{
    return game_zone_of_level(G.records.campaignReached) + 1;
}

/* Rows of the main menu that are shown right now. */
bool ui_title_row_visible(int row);
bool ui_title_row_visible(int row)
{
    if (row == MENU_ZONE) return G.settings.mode == MODE_CAMPAIGN && unlocked_zones() > 1;
    return row >= 0 && row < MENU_ROWS;
}

static int step_row(int row, int rows, int dir, bool (*visible)(int))
{
    for (int i = 0; i < rows; i++) {
        row = (row + rows + dir) % rows;
        if (!visible || visible(row)) return row;
    }
    return row;
}

static void open_screen(int state, int from)
{
    G.returnState = from;
    G.state = state;
    G.stateTimer = 0.0f;
    if (state == GS_SETTINGS) G.setRow = SET_VOLUME;
    if (state == GS_HELP) G.helpPage = 0;
    if (state == GS_RECORDS) G.recordsMode = G.settings.mode;
    beep(0.4f, 1.0f);
}

static void close_screen(void)
{
    G.state = G.returnState == GS_PAUSED ? GS_PAUSED : GS_TITLE;
    G.stateTimer = 0.0f;
    beep(0.35f, 0.88f);
}

static void start_run(void)
{
    beep(0.5f, 1.1f);
    game_start_run();
}

static void change_option(int row, int dir)
{
    switch (row) {
    case MENU_MODE:
        G.settings.mode = (G.settings.mode + MODE_COUNT + dir) % MODE_COUNT;
        if (G.startZone >= unlocked_zones()) G.startZone = 0;
        break;
    case MENU_ZONE:
        G.startZone = (G.startZone + unlocked_zones() + dir) % unlocked_zones();
        break;
    case MENU_PLAYER:
        G.player = (G.player + PLAYER_COUNT + dir) % PLAYER_COUNT;
        break;
    default:
        return;
    }
    beep(0.4f, dir > 0 ? 1.1f : 0.9f);
    G.settings.player = G.player;
    profile_save();
}

static void title_activate(int row)
{
    switch (row) {
    case MENU_START: start_run(); break;
    case MENU_MODE: case MENU_ZONE: case MENU_PLAYER: change_option(row, 1); break;
    case MENU_SETTINGS: open_screen(GS_SETTINGS, GS_TITLE); break;
    case MENU_HELP: open_screen(GS_HELP, GS_TITLE); break;
    case MENU_RECORDS: open_screen(GS_RECORDS, GS_TITLE); break;
    default: G.quit = true; break;
    }
}

static void title_key(int key)
{
    if (key_up(key) || key_down(key)) {
        G.menuRow = step_row(G.menuRow, MENU_ROWS, key_up(key) ? -1 : 1, ui_title_row_visible);
        beep(0.3f, 1.0f);
    } else if (key_left(key) || key_right(key)) {
        change_option(G.menuRow, key_left(key) ? -1 : 1);
    } else if (key == 'n') {
        change_option(MENU_PLAYER, 1);
    } else if (key == 'c' || key == 'h') {
        open_screen(GS_HELP, GS_TITLE);
    } else if (key == 'r') {
        start_run();
    } else if (key == KEY_ESC) {
        G.menuRow = MENU_QUIT;                       /* never quits by itself */
        beep(0.3f, 0.9f);
    } else if (key_ok(key)) {
        title_activate(G.menuRow);
    }
}

static void settings_change(int row, int dir)
{
    Settings *s = &G.settings;
    switch (row) {
    case SET_VOLUME:
        s->volume += dir;
        if (s->volume < 0) s->volume = 0;
        if (s->volume > 10) s->volume = 10;
        break;
    case SET_MUTE: s->muted = !s->muted; break;
    case SET_DIFFICULTY: s->difficulty = (s->difficulty + DIFF_COUNT + dir) % DIFF_COUNT; break;
    case SET_SHAKE: s->shake = !s->shake; break;
    case SET_PARTICLES: s->fullParticles = !s->fullParticles; break;
    case SET_MOUSE: s->mouse = !s->mouse; break;
    case SET_BACKDROP: s->backdrop = (s->backdrop + BACKDROP_COUNT + dir) % BACKDROP_COUNT; break;
    default: return;
    }
    game_settings_changed();
    beep(0.4f, dir > 0 ? 1.1f : 0.9f);
}

static void settings_key(int key)
{
    if (key_up(key) || key_down(key)) {
        G.setRow = step_row(G.setRow, SET_ROWS, key_up(key) ? -1 : 1, NULL);
        beep(0.3f, 1.0f);
    } else if (key_left(key) || key_right(key)) {
        settings_change(G.setRow, key_left(key) ? -1 : 1);
    } else if (key == KEY_ESC || key == KEY_BACKSPACE || (key_ok(key) && G.setRow == SET_BACK)) {
        close_screen();
    } else if (key_ok(key)) {
        settings_change(G.setRow, 1);
    } else if (key == 'm') {
        toggle_sound();
    }
}

static void help_key(int key)
{
    if (key_left(key) || key_up(key)) {
        G.helpPage = (G.helpPage + HELP_PAGES - 1) % HELP_PAGES;
        beep(0.3f, 0.95f);
    } else if (key_right(key) || key_down(key) || key == KEY_TAB) {
        G.helpPage = (G.helpPage + 1) % HELP_PAGES;
        beep(0.3f, 1.05f);
    } else if (key == KEY_ESC || key == KEY_ENTER || key == ' ' || key == 'c' || key == 'h' ||
               key == KEY_BACKSPACE) {
        close_screen();
    }
}

static void records_key(int key)
{
    if (key_left(key) || key_right(key) || key == KEY_TAB) {
        int dir = key_left(key) ? -1 : 1;
        G.recordsMode = (G.recordsMode + MODE_COUNT + dir) % MODE_COUNT;
        beep(0.3f, 1.0f);
    } else if (key == KEY_ESC || key_ok(key) || key == KEY_BACKSPACE) {
        close_screen();
    }
}

static void pause_activate(int choice)
{
    switch (choice) {
    case PAUSE_RESUME:
        G.state = G.pausedFrom == GS_LEVEL_CLEAR || G.pausedFrom == GS_BALL_LOST
                  ? G.pausedFrom : GS_PLAYING;
        beep(0.35f, 1.0f);
        break;
    case PAUSE_RESTART:
        game_abandon_run();
        start_run();
        break;
    case PAUSE_SETTINGS: open_screen(GS_SETTINGS, GS_PAUSED); break;
    case PAUSE_HELP: open_screen(GS_HELP, GS_PAUSED); break;
    case PAUSE_MENU:
        game_abandon_run();
        game_reset_to_title();
        beep(0.35f, 0.86f);
        break;
    case PAUSE_QUIT:
        game_abandon_run();
        G.quit = true;
        break;
    default: break;
    }
}

static void pause_key(int key)
{
    if (key_up(key) || key_down(key)) {
        G.pauseRow = step_row(G.pauseRow, PAUSE_ROWS, key_up(key) ? -1 : 1, NULL);
        beep(0.3f, 1.0f);
        return;
    }
    if (key == KEY_ESC || key == 'p') pause_activate(PAUSE_RESUME);
    else if (key == 'r') pause_activate(PAUSE_RESTART);
    else if (key_ok(key)) pause_activate(G.pauseRow);
}

static void over_activate(int row)
{
    switch (row) {
    case OVER_AGAIN: start_run(); break;
    case OVER_MENU: game_reset_to_title(); beep(0.35f, 0.86f); break;
    default: G.quit = true; break;
    }
}

static void gameover_key(int key)
{
    /* the result screen ignores keys for a moment so a held key cannot skip it */
    if (G.stateTimer < 0.6f) return;
    if (key_up(key) || key_down(key)) {
        G.overRow = step_row(G.overRow, OVER_ROWS, key_up(key) ? -1 : 1, NULL);
        beep(0.3f, 1.0f);
        return;
    }
    if (key == KEY_ESC) { game_reset_to_title(); return; }
    if (key == 'r') { start_run(); return; }
    if (key_ok(key)) over_activate(G.overRow);
}

static void open_pause(void)
{
    G.pausedFrom = G.state;
    G.state = GS_PAUSED;
    G.pauseRow = PAUSE_RESUME;
    beep(0.35f, 1.0f);
}

void game_handle_pad(unsigned pressed)
{
    bool inPlay = G.state == GS_PLAYING || G.state == GS_BALL_LOST || G.state == GS_LEVEL_CLEAR;
    if (pressed & PAD_UP) game_handle_key(KEY_UP);
    if (pressed & PAD_DOWN) game_handle_key(KEY_DOWN);
    if (pressed & PAD_LEFT) game_handle_key(KEY_LEFT);
    if (pressed & PAD_RIGHT) game_handle_key(KEY_RIGHT);
    if (pressed & (PAD_A | PAD_X)) game_handle_key(KEY_ENTER);
    if ((pressed & PAD_B) && !inPlay) game_handle_key(KEY_ESC);
    if (pressed & PAD_START) game_handle_key(inPlay ? 'p' : KEY_ENTER);
}

void game_handle_key(int key)
{
    if (key >= 'A' && key <= 'Z') key += 'a' - 'A';
    G.idleTimer = 0.0f;

    if (G.demo) {                       /* any key ends the attract demo */
        game_stop_demo();
        return;
    }
    if (key == 'm' && G.state != GS_SETTINGS) {
        toggle_sound();
        return;
    }
    switch (G.state) {
    case GS_TITLE: title_key(key); return;
    case GS_HELP: help_key(key); return;
    case GS_SETTINGS: settings_key(key); return;
    case GS_RECORDS: records_key(key); return;
    case GS_PAUSED: pause_key(key); return;
    case GS_GAMEOVER: case GS_VICTORY: gameover_key(key); return;
    default: break;
    }

    if (key == 'r') {
        game_abandon_run();
        start_run();
        return;
    }
    if (key == KEY_ESC || key == 'p') {
        /* the pause menu is the way out from any of these, the clear screen included */
        open_pause();
        return;
    }
    if (key == 'n' && G.player != PLAYER_YOU) {
        /* hand the paddle over, or take it back */
        G.controller = G.controller == PLAYER_YOU ? G.player : PLAYER_YOU;
        G.assisted = true;
        game_set_held_controls(G.heldControls, false, false);
        G.paddle.intentTimer = 0.0f;
        beep(0.4f, G.controller == PLAYER_YOU ? 0.9f : 1.2f);
        return;
    }

    if (G.state == GS_PLAYING || G.state == GS_BALL_LOST) {
        if (G.controller != PLAYER_YOU) return;
        if (key_left(key)) game_move_intent(-1.0f);
        else if (key_right(key)) game_move_intent(1.0f);
        else if (key_down(key)) game_center_aim();
        else if (key == KEY_ENTER || key == ' ' || key_up(key)) game_action_press();
        return;
    }

    if (G.state == GS_LEVEL_CLEAR && G.mode != MODE_RUSH && G.stateTimer > 0.5f) {
        if (key == KEY_ENTER || key == ' ' || key_up(key)) {
            beep(0.45f, 1.12f);
            game_advance_level();
        }
    }
}

/* ---------- mouse ---------- */

static int ui_hit(float x, float y)
{
    for (int i = 0; i < G.uiCount; i++) {
        const UiRect *r = &G.ui[i];
        if (x >= r->x && x < r->x + r->w && y >= r->y && y < r->y + r->h) return i;
    }
    return -1;
}

static bool menu_state(void)
{
    return G.state == GS_TITLE || G.state == GS_PAUSED || G.state == GS_SETTINGS ||
           G.state == GS_GAMEOVER || G.state == GS_VICTORY || G.state == GS_HELP ||
           G.state == GS_RECORDS;
}

void game_mouse_move(float x, float y)
{
    bool moved = !G.mouseSeen || x != G.mouseX || y != G.mouseY;
    G.mouseX = x;
    G.mouseY = y;
    G.mouseSeen = true;
    if (!moved) return;
    G.mouseIdle = 0.0f;
    G.idleTimer = 0.0f;
    if (!menu_state() || G.demo) return;
    int hit = ui_hit(x, y);
    if (hit < 0) return;
    int row = G.ui[hit].row;
    if (row < 0) return;
    int *sel = G.state == GS_TITLE ? &G.menuRow : G.state == GS_PAUSED ? &G.pauseRow
             : G.state == GS_SETTINGS ? &G.setRow
             : (G.state == GS_GAMEOVER || G.state == GS_VICTORY) ? &G.overRow : NULL;
    if (sel && *sel != row) {
        *sel = row;
        beep(0.2f, 1.05f);
    }
}

void game_mouse_click(float x, float y)
{
    game_mouse_move(x, y);
    if (G.demo) {
        game_stop_demo();
        return;
    }
    int hit = ui_hit(x, y);
    const UiRect *r = hit >= 0 ? &G.ui[hit] : NULL;
    /* left third of an option row steps back, the rest steps forward */
    int dir = r && x < r->x + r->w * 0.3f ? -1 : 1;
    switch (G.state) {
    case GS_TITLE:
        if (!r) return;
        if (r->row == MENU_MODE || r->row == MENU_ZONE || r->row == MENU_PLAYER)
            change_option(r->row, dir);
        else title_activate(r->row);
        return;
    case GS_PAUSED:
        if (r) pause_activate(r->row);
        return;
    case GS_SETTINGS:
        if (!r) return;
        if (r->row == SET_BACK) close_screen();
        else settings_change(r->row, dir);
        return;
    case GS_GAMEOVER: case GS_VICTORY:
        if (r && G.stateTimer >= 0.6f) over_activate(r->row);
        return;
    case GS_HELP:
        if (r && r->row >= 100) { G.helpPage = r->row - 100; beep(0.3f, 1.0f); }
        else if (r && r->row == -2) close_screen();
        else help_key(KEY_RIGHT);
        return;
    case GS_RECORDS:
        if (r && r->row >= 100) { G.recordsMode = r->row - 100; beep(0.3f, 1.0f); }
        else if (r && r->row == -2) close_screen();
        return;
    case GS_LEVEL_CLEAR:
        game_handle_key(KEY_ENTER);
        return;
    case GS_PLAYING: case GS_BALL_LOST:
        if (r && r->row == -3) { open_pause(); return; }
        if (G.controller == PLAYER_YOU) game_action_press();
        return;
    default:
        return;
    }
}

void game_mouse_wheel(int dy)
{
    if (!dy) return;
    G.idleTimer = 0.0f;
    if ((G.state == GS_PLAYING || G.state == GS_BALL_LOST) && G.controller == PLAYER_YOU)
        game_aim(dy > 0 ? 0.075f : -0.075f);
    else if (G.state == GS_TITLE || G.state == GS_PAUSED || G.state == GS_SETTINGS)
        game_handle_key(dy > 0 ? KEY_DOWN : KEY_UP);
}

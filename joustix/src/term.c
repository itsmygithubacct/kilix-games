/* Game-facing adapter over the shared terminal-session lifecycle. */
#include "joustix.h"
#include "kitty_terminal_session.h"

#include <errno.h>
#include <math.h>
#include <stdlib.h>
#include <unistd.h>

static kittyts_session terminal;
static kittyin_gamepads pads;
static bool pad_connected[2], pad_flap[2], pointer_down, activity;
static int pad_axes[2][2];
static float pointer_x;


bool term_init(int *out_w, int *out_h)
{
    kittyts_options options;
    kittyts_session_init(&terminal);
    kittyts_options_init(&options);
    kittyin_gamepads_init(&pads);
    options.mouse_tracking = KITTYIN_MOUSE_TRACKING_DRAG;
    options.pixel_mouse = true;
    options.framebuffer.min_width = 480;
    options.framebuffer.min_height = 270;
    options.framebuffer.max_width = 1440;
    options.framebuffer.max_height = 900;
    if (getenv("JOUSTIX_SKIP_PROBE"))
        options.framebuffer.probe_graphics = false;
    /* A terminal that is still opening its tab can answer the graphics
     * probe late: wait longer, then probe once more, so a late reply
     * still counts instead of ending the game before it starts. */
    options.framebuffer.probe_timeout_ms = 3000;
    if (kittyts_start(&terminal, STDIN_FILENO, STDOUT_FILENO, &options) != 0 &&
        (errno != ENOTSUP ||
         kittyts_start(&terminal, STDIN_FILENO, STDOUT_FILENO, &options) != 0))
        return false;
    *out_w = kittyts_width(&terminal);
    *out_h = kittyts_height(&terminal);
    return true;
}

bool term_check_resize(int *out_w, int *out_h)
{
    return kittyts_check_resize(&terminal, out_w, out_h);
}

void term_present(const uint8_t *rgba, int w, int h)
{
    (void)kittyts_present(&terminal, rgba, w, h);
}

int term_read_input(void)
{
    return kittyts_read_input(&terminal);
}

bool term_next_key_event(kittykb_event *event)
{
    kittyin_event input;
    while (kittyts_next_event(&terminal, &input)) {
        if (input.kind == KITTYIN_EVENT_KEY) {
            *event = input.data.key;
            if (event->action == KITTYKB_ACTION_PRESS) activity = true;
            return true;
        }
        if (input.kind == KITTYIN_EVENT_FOCUS && !input.data.focus.focused) pointer_down = false;
        if (input.kind != KITTYIN_EVENT_MOUSE) continue;
        kittyin_mouse_event m = input.data.mouse;
        if (m.action == KITTYIN_MOUSE_RELEASE) { pointer_down = false; continue; }
        if (m.action == KITTYIN_MOUSE_WHEEL) {
            activity = true;
            if (G.state != GS_PLAYING) game_handle_key(m.wheel_y > 0 ? KEY_UP : KEY_DOWN);
            continue;
        }
        float scale = fminf(G.W / LOGICAL_W, G.H / LOGICAL_H);
        float px = m.pixel_coordinates ? m.x : (m.x + .5f) * kittyts_cell_width(&terminal);
        float py = m.pixel_coordinates ? m.y : (m.y + .5f) * kittyts_cell_height(&terminal);
        float x = (px - kittyts_origin_x(&terminal) - (G.W - LOGICAL_W * scale) / 2) / scale;
        float y = (py - kittyts_origin_y(&terminal) - (G.H - LOGICAL_H * scale) / 2) / scale;
        pointer_x = x;
        if (m.action != KITTYIN_MOUSE_PRESS || m.button != 1) continue;
        activity = true;
        if (x < 0 || x >= LOGICAL_W || y < 0 || y >= LOGICAL_H) continue;
        if (G.state == GS_PLAYING) { pointer_down = true; continue; }
        int row = (int)floorf((y - 54) / 12);
        if (G.state == GS_TITLE && x >= 10 && x <= 144 && row >= 0 && row < MENU_ROWS)
            G.menu_row = row;
        else if (G.state == GS_SETTINGS && x >= 10 && x <= 144 && row >= 0 && row < 5)
            G.settings_row = row;
        else if (G.state == GS_PAUSED && x >= 96 && x <= 224 && y >= 73 && y < 121)
            G.pause_row = (int)(y - 73) / 12;
        else if (G.state == GS_GAMEOVER && x >= 74 && x <= 246 && y >= 93 && y < 129)
            G.gameover_choice = (int)(y - 93) / 12;
        else if (G.state != GS_RECORDS && G.state != GS_HELP) continue;
        game_handle_key(KEY_ENTER);
    }
    return false;
}

bool term_key_down(uint32_t key)
{
    return kittyts_key_down(&terminal, key);
}

bool term_has_release_events(void)
{
    return kittyts_has_release_events(&terminal);
}

bool term_take_activity(void)
{
    bool result = activity;
    activity = false;
    return result;
}

void term_poll_pads(int64_t ms)
{
    kittyin_gamepads_poll(&pads, ms);
    kittyin_gamepad_event e;
    while (kittyin_gamepads_next(&pads, &e)) {
        if (e.gamepad > 1) continue;
        int seat = e.gamepad;
        if (e.kind == KITTYIN_GAMEPAD_DISCONNECTED) {
            pad_connected[seat] = pad_flap[seat] = false;
            pad_axes[seat][0] = pad_axes[seat][1] = 0;
        } else if (e.kind == KITTYIN_GAMEPAD_CONNECTED) pad_connected[seat] = true;
        else if (e.kind == KITTYIN_GAMEPAD_AXIS) {
            int direction = (e.value > 12000) - (e.value < -12000);
            if (e.control >= 2) continue;
            int previous = pad_axes[seat][e.control];
            pad_axes[seat][e.control] = direction;
            if (e.initial || !direction || direction == previous) continue;
            activity = true;
            if (G.state != GS_PLAYING && G.state != GS_WAVE) {
                game_handle_key(e.control ? (direction > 0 ? KEY_DOWN : KEY_UP)
                                          : (direction > 0 ? KEY_RIGHT : KEY_LEFT));
            }
        } else if (e.kind == KITTYIN_GAMEPAD_BUTTON) {
            if (e.control == 0) pad_flap[seat] = e.value != 0;
            if (e.initial || !e.value) continue;
            activity = true;
            if (e.control == 0 && G.state != GS_PLAYING) game_handle_key(KEY_ENTER);
            if (e.control == 7 || e.control == 1) game_handle_key(KEY_ESC);
        }
    }
}

bool term_flight_input(int seat, int axis)
{
    if (seat == 0 && pointer_down && G.state == GS_PLAYING) {
        float delta = pointer_x - (G.player.x + 9);
        if (!axis || (axis < 0 ? delta < -3 : delta > 3)) return true;
    }
    return pad_connected[seat] && (axis ? pad_axes[seat][0] == axis : pad_flap[seat]);
}

void term_shutdown(void)
{
    kittyin_gamepads_close(&pads);
    kittyts_stop(&terminal);
}

void term_emergency_restore(void)
{
    kittyts_emergency_restore(&terminal);
}

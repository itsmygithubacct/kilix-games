/*
 * Game-facing terminal API over the SDK's Kitty terminal session: the
 * framebuffer presenter, keyboard, mouse (pixel reports when the terminal
 * offers them, cells otherwise) and Linux joysticks.
 */
#include "chess_bash.h"
#include "kitty_terminal_session.h"
#include "kitty_input_posix.h"

#include <errno.h>
#include <limits.h>
#include <stdlib.h>
#include <time.h>
#include <unistd.h>

static kittyts_session terminal;
static kittyin_gamepads pads;
static bool terminal_active;
static bool pads_active;
static volatile int shutdown_claimed;

/* held gamepad directions repeat like a held arrow key */
static int pad_dir_key[2] = { -1, -1 };      /* per axis pair: x, y */
static double pad_dir_next[2];

static double mono_ms(void)
{
    struct timespec ts;
    clock_gettime(CLOCK_MONOTONIC, &ts);
    return ts.tv_sec * 1000.0 + ts.tv_nsec / 1e6;
}

bool term_init(int *outW, int *outH)
{
    kittyts_options options;

    kittyts_session_init(&terminal);
    kittyts_options_init(&options);
    options.framebuffer.min_width = 480;
    options.framebuffer.min_height = 320;
    options.framebuffer.max_width = 1600;
    options.framebuffer.max_height = 1000;
    if (getenv("CHESS_BASH_SKIP_PROBE")) options.framebuffer.probe_graphics = false;
    options.keyboard.flags = KITTYKB_FLAGS_KEY_STATE;
    if (getenv("CHESS_BASH_NO_MOUSE")) {
        options.mouse_tracking = KITTYIN_MOUSE_TRACKING_OFF;
    } else {
        options.mouse_tracking = KITTYIN_MOUSE_TRACKING_MOTION;
        options.pixel_mouse = true;
    }
    /* A terminal that is still opening its tab can answer the graphics
     * probe late: wait longer, then probe once more, so a late reply
     * still counts instead of ending the game before it starts. */
    options.framebuffer.probe_timeout_ms = 3000;
    if (kittyts_start(&terminal, STDIN_FILENO, STDOUT_FILENO, &options) != 0 &&
        (errno != ENOTSUP ||
         kittyts_start(&terminal, STDIN_FILENO, STDOUT_FILENO, &options) != 0))
        return false;
    terminal_active = true;
    shutdown_claimed = 0;
    if (!getenv("CHESS_BASH_NO_GAMEPAD")) {
        kittyin_gamepads_init(&pads);
        pads_active = true;
    }
    *outW = kittyts_width(&terminal);
    *outH = kittyts_height(&terminal);
    return true;
}

bool term_check_resize(int *outW, int *outH)
{
    return terminal_active && kittyts_check_resize(&terminal, outW, outH);
}

void term_present(const uint8_t *rgba, int w, int h)
{
    if (terminal_active)
        (void)kittyts_present(&terminal, rgba, w, h);
}

static bool claim_shutdown(void)
{
    if (!terminal_active) return false;
    return !__sync_lock_test_and_set(&shutdown_claimed, 1);
}

void term_shutdown(void)
{
    if (!claim_shutdown()) return;
    if (pads_active) {
        kittyin_gamepads_close(&pads);
        pads_active = false;
    }
    kittyts_stop(&terminal);
    terminal_active = false;
}

void term_emergency_restore(void)
{
    if (!claim_shutdown()) return;
    kittyts_emergency_restore(&terminal);
}

static int game_key(uint32_t key)
{
    switch (key) {
    case KITTYKB_KEY_ENTER: return KEY_ENTER;
    case KITTYKB_KEY_BACKSPACE: return KEY_BACKSPACE;
    case KITTYKB_KEY_TAB: return KEY_TAB;
    case KITTYKB_KEY_ESCAPE: return KEY_ESC;
    case KITTYKB_KEY_UP: return KEY_UP;
    case KITTYKB_KEY_DOWN: return KEY_DOWN;
    case KITTYKB_KEY_LEFT: return KEY_LEFT;
    case KITTYKB_KEY_RIGHT: return KEY_RIGHT;
    case KITTYKB_KEY_PAGE_UP: return KEY_PAGE_UP;
    case KITTYKB_KEY_PAGE_DOWN: return KEY_PAGE_DOWN;
    case KITTYKB_KEY_HOME: return KEY_HOME;
    case KITTYKB_KEY_END: return KEY_END;
    case KITTYKB_KEY_F1: return KEY_F1;
    default: return key <= 0x7fU ? (int)key : -1;
    }
}

/* The input decoder has already converted both reports to zero-based
 * coordinates. Aim at cell centres and account for the frame placement. */
int term_mouse_axis(int coordinate, bool pixels, int cell_size, int origin)
{
    int64_t pos = coordinate;
    if (!pixels) pos = pos * cell_size + cell_size / 2;
    pos -= origin;
    return pos < INT_MIN || pos > INT_MAX ? -1 : (int)pos;
}

static void deliver_mouse(const kittyin_mouse_event *m)
{
    int cw = kittyts_cell_width(&terminal), ch = kittyts_cell_height(&terminal);
    int x = term_mouse_axis(m->x, m->pixel_coordinates, cw > 0 ? cw : 8,
                            kittyts_origin_x(&terminal));
    int y = term_mouse_axis(m->y, m->pixel_coordinates, ch > 0 ? ch : 16,
                            kittyts_origin_y(&terminal));
    int action;
    switch (m->action) {
    case KITTYIN_MOUSE_PRESS:
        if (m->button != 1u) return;      /* left button only */
        action = MOUSE_PRESS;
        break;
    case KITTYIN_MOUSE_RELEASE:
        if (m->button != 1u && m->button != 0u) return;
        action = MOUSE_RELEASE;
        break;
    case KITTYIN_MOUSE_WHEEL:
        if (m->wheel_y == 0) return;
        action = m->wheel_y < 0 ? MOUSE_WHEEL_UP : MOUSE_WHEEL_DOWN;
        break;
    default:
        action = MOUSE_MOVE;
        break;
    }
    game_handle_mouse(action, x, y);
}

/*
 * Linux joystick API layout as reported by common pads: buttons 0 A,
 * 1 B, 2 X, 3 Y, 6 Back/Select, 7 Start; axes 0/1 left stick, 6/7 the
 * D-pad hat.  Returns the game key for a button press, the direction key
 * an axis value points to, or -1.
 */
int term_key_from_gamepad(int control_kind, int control, int value)
{
    if (control_kind == KITTYIN_GAMEPAD_BUTTON) {
        if (value == 0) return -1;
        switch (control) {
        case 0: return KEY_ENTER;
        case 1: return KEY_ESC;
        case 2: return 'u';
        case 3: return 'h';
        case 6: return KEY_F1;
        case 7: return 'p';
        case 9: return 'p';     /* Start on pads with a 10-button layout */
        default: return -1;
        }
    }
    if (control_kind == KITTYIN_GAMEPAD_AXIS) {
        const int dead = 16000;
        bool horizontal = control == 0 || control == 6;
        bool vertical = control == 1 || control == 7;
        if (!horizontal && !vertical) return -1;
        if (value > dead) return horizontal ? KEY_RIGHT : KEY_DOWN;
        if (value < -dead) return horizontal ? KEY_LEFT : KEY_UP;
        return -1;
    }
    return -1;
}

static int poll_gamepads(void)
{
    if (!pads_active) return -1;
    double now = mono_ms();
    kittyin_gamepads_poll(&pads, (int64_t)now);
    kittyin_gamepad_event ev;
    int out = -1;
    while (kittyin_gamepads_next(&pads, &ev)) {
        if (ev.initial) continue;    /* the state a pad reports on connect */
        if (ev.kind == KITTYIN_GAMEPAD_AXIS) {
            int pair = ev.control == 0 || ev.control == 6 ? 0
                     : ev.control == 1 || ev.control == 7 ? 1 : -1;
            if (pair < 0) continue;
            int key = term_key_from_gamepad(ev.kind, ev.control, ev.value);
            if (key != pad_dir_key[pair]) {
                pad_dir_key[pair] = key;
                pad_dir_next[pair] = now + 380.0;
                if (key >= 0 && out < 0) out = key;
            }
        } else if (ev.kind == KITTYIN_GAMEPAD_BUTTON) {
            int key = term_key_from_gamepad(ev.kind, ev.control, ev.value);
            if (key >= 0 && out < 0) out = key;
        } else if (ev.kind == KITTYIN_GAMEPAD_DISCONNECTED) {
            pad_dir_key[0] = pad_dir_key[1] = -1;
        }
    }
    if (out >= 0) return out;
    for (int i = 0; i < 2; i++) {
        if (pad_dir_key[i] >= 0 && now >= pad_dir_next[i]) {
            pad_dir_next[i] = now + 110.0;
            return pad_dir_key[i];
        }
    }
    return -1;
}

int term_poll_key(void)
{
    kittyin_event event;
    if (!terminal_active) return -1;
    if (kittyts_read_input(&terminal) < 0 && errno != EAGAIN && errno != EWOULDBLOCK)
        return poll_gamepads();
    while (kittyts_next_event(&terminal, &event)) {
        if (event.kind == KITTYIN_EVENT_MOUSE) {
            deliver_mouse(&event.data.mouse);
            continue;
        }
        if (event.kind != KITTYIN_EVENT_KEY) continue;
        const kittykb_event *k = &event.data.key;
        if (k->action == KITTYKB_ACTION_RELEASE) continue;
        if ((k->modifiers & KITTYKB_MOD_CTRL) && (k->key == 'c' || k->key == 'C')) {
            G.quit = true;
            return -1;
        }
        int key = game_key(k->key);
        if (k->action == KITTYKB_ACTION_REPEAT && !game_key_repeats(key))
            continue;
        if (key >= 0) return key;
    }
    return poll_gamepads();
}

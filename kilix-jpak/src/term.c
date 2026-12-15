/* Terminal layer over the shared kitty-terminal-session: Kitty graphics
 * frames, keyboard with held-key state, SGR mouse (pixel coordinates where
 * the terminal offers them), window resize and Linux joysticks. */
#include "kilix_jpak.h"
#include "kitty_terminal_session.h"

#include <errno.h>
#include <stdlib.h>
#include <time.h>
#include <unistd.h>

static kittyts_session session;
static bool session_active;
static bool presentation_failed;
static kittyin_gamepads pads;
static bool pads_active;
static int pad_axis_x, pad_axis_y;
static unsigned pad_held;

bool term_init(int *out_width, int *out_height)
{
    kittyts_options options;
    presentation_failed = false;
    kittyts_session_init(&session);
    kittyts_options_init(&options);
    /* A 640 by 400 window loses partial cells and the prompt row. */
    options.framebuffer.min_width = 600;
    options.framebuffer.min_height = 360;
    options.framebuffer.max_width = 1600;
    options.framebuffer.max_height = 1000;
    options.mouse_tracking = KITTYIN_MOUSE_TRACKING_MOTION;
    options.pixel_mouse = true;
    if (getenv("KILIX_JPAK_SKIP_PROBE"))
        options.framebuffer.probe_graphics = false;
    /* A terminal that is still opening its tab can answer the graphics
     * probe late: wait longer, then probe once more, so a late reply
     * still counts instead of ending the game before it starts. */
    options.framebuffer.probe_timeout_ms = 3000;
    if (kittyts_start(&session, STDIN_FILENO, STDOUT_FILENO, &options) != 0 &&
        (errno != ENOTSUP ||
         kittyts_start(&session, STDIN_FILENO, STDOUT_FILENO, &options) != 0))
        return false;
    session_active = true;
    kittyin_gamepads_init(&pads);
    pads_active = true;
    *out_width = kittyts_width(&session);
    *out_height = kittyts_height(&session);
    return true;
}

bool term_check_resize(int *out_width, int *out_height)
{
    return session_active && kittyts_check_resize(&session, out_width, out_height);
}

void term_present(const uint8_t *rgba, int width, int height)
{
    if (session_active && !kittyts_present(&session, rgba, width, height))
        presentation_failed = true;
}

int term_read_input(void)
{
    if (!session_active || presentation_failed) {
        errno = EIO;
        return -1;
    }
    int r = kittyts_read_input(&session);
    if (r < 0 && (errno == EAGAIN || errno == EWOULDBLOCK || errno == EINTR)) return 0;
    return r;
}

bool term_next_event(TermEvent *out)
{
    kittyin_event event;
    while (session_active && kittyts_next_event(&session, &event)) {
        if (event.kind == KITTYIN_EVENT_KEY) {
            out->kind = 1;
            out->key = event.data.key;
            return true;
        }
        if (event.kind == KITTYIN_EVENT_MOUSE) {
            const kittyin_mouse_event *m = &event.data.mouse;
            float x, y;
            if (m->pixel_coordinates) {
                x = (float)m->x;
                y = (float)m->y;
            } else {
                x = ((float)m->x + .5f) * (float)kittyts_cell_width(&session);
                y = ((float)m->y + .5f) * (float)kittyts_cell_height(&session);
            }
            out->kind = 2;
            out->mx = x - (float)kittyts_origin_x(&session);
            out->my = y - (float)kittyts_origin_y(&session);
            out->button = m->button <= 3 ? m->button : 0;
            out->action = m->action;
            out->wheel = m->wheel_y;
            return true;
        }
    }
    return false;
}

bool term_key_down(uint32_t key)
{
    return session_active && kittyts_key_down(&session, key);
}

bool term_has_release_events(void)
{
    return session_active && kittyts_has_release_events(&session);
}

static int64_t mono_ms(void)
{
    struct timespec ts;
    clock_gettime(CLOCK_MONOTONIC, &ts);
    return (int64_t)ts.tv_sec * 1000 + ts.tv_nsec / 1000000;
}

/* Common Linux joystick layout: axes 0/1 the left stick, 6/7 the d-pad;
 * button 0 A, 1 B, 2 X, 3 Y, 7 or 9 Start. */
void term_poll_gamepads(unsigned *pressed, unsigned *held)
{
    unsigned edge = 0u;
    if (pads_active) {
        kittyin_gamepads_poll(&pads, mono_ms());
        kittyin_gamepad_event ev;
        while (kittyin_gamepads_next(&pads, &ev)) {
            if (ev.kind == KITTYIN_GAMEPAD_DISCONNECTED) {
                pad_axis_x = pad_axis_y = 0;
                pad_held = 0u;
            } else if (ev.kind == KITTYIN_GAMEPAD_AXIS && !ev.initial) {
                if (ev.control == 0 || ev.control == 6) pad_axis_x = ev.value;
                else if (ev.control == 1 || ev.control == 7) pad_axis_y = ev.value;
            } else if (ev.kind == KITTYIN_GAMEPAD_BUTTON && !ev.initial) {
                unsigned bit = ev.control == 0 ? PAD_A : ev.control == 1 ? PAD_B
                             : ev.control == 2 ? PAD_X : ev.control == 3 ? PAD_Y
                             : (ev.control == 7 || ev.control == 9) ? PAD_START : 0u;
                if (ev.value) {
                    if (!(pad_held & bit)) edge |= bit;
                    pad_held |= bit;
                } else {
                    pad_held &= ~bit;
                }
            }
        }
    }
    static unsigned dir_held;
    unsigned dirs = (pad_axis_y < -16000 ? PAD_UP : 0u) | (pad_axis_y > 16000 ? PAD_DOWN : 0u) |
                    (pad_axis_x < -16000 ? PAD_LEFT : 0u) | (pad_axis_x > 16000 ? PAD_RIGHT : 0u);
    edge |= dirs & ~dir_held;
    dir_held = dirs;
    *pressed = edge;
    *held = pad_held | dirs;
}

void term_shutdown(void)
{
    if (pads_active) {
        kittyin_gamepads_close(&pads);
        pads_active = false;
    }
    if (!session_active) return;
    session_active = false;
    kittyts_stop(&session);
    presentation_failed = false;
}

void term_emergency_restore(void)
{
    if (session_active) kittyts_emergency_restore(&session);
}

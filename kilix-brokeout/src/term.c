/* Terminal layer over the shared kitty-terminal-session: kitty graphics
 * frames, keyboard with held-key state, SGR mouse (pixel coordinates where
 * the terminal offers them), window resize, and Linux joysticks.
 */
#include "kitty_brokeout.h"
#include "kitty_terminal_session.h"

#include <errno.h>
#include <stdlib.h>
#include <time.h>
#include <unistd.h>

static kittyts_session session;
static bool sessionActive = false;
static kittyin_gamepads pads;
static bool padsActive = false;

bool term_init(int *outW, int *outH)
{
    kittyts_options options;

    kittyts_session_init(&session);
    kittyts_options_init(&options);
    /* The framebuffer defaults clamp the frame to 640x400..1600x1000, snapped
       to whole cells and centred, with one row left for the prompt. Window
       changes are followed through SIGWINCH and term_check_resize(). */
    options.mouse_tracking = KITTYIN_MOUSE_TRACKING_MOTION;
    options.pixel_mouse = true;
    options.focus_events = true;
    if (getenv("KITTY_BROKEOUT_SKIP_PROBE")) options.framebuffer.probe_graphics = false;
    /* A terminal that is still opening its tab can answer the graphics
     * probe late: wait longer, then probe once more, so a late reply
     * still counts instead of ending the game before it starts. */
    options.framebuffer.probe_timeout_ms = 3000;
    if (kittyts_start(&session, STDIN_FILENO, STDOUT_FILENO, &options) != 0 &&
        (errno != ENOTSUP ||
         kittyts_start(&session, STDIN_FILENO, STDOUT_FILENO, &options) != 0))
        return false;
    sessionActive = true;

    kittyin_gamepads_init(&pads);
    padsActive = true;

    *outW = kittyts_width(&session);
    *outH = kittyts_height(&session);
    return true;
}

bool term_inline_frames(void)
{
    return sessionActive && kittyts_active_transport(&session) != KITTYFB_TRANSPORT_SHM;
}

bool term_check_resize(int *outW, int *outH)
{
    return sessionActive && kittyts_check_resize(&session, outW, outH);
}

void term_present(const uint8_t *rgba, int w, int h)
{
    if (!sessionActive) return;
    (void)kittyts_present(&session, rgba, w, h);
}

void term_shutdown(void)
{
    if (padsActive) {
        kittyin_gamepads_close(&pads);
        padsActive = false;
    }
    if (!sessionActive) return;
    sessionActive = false;
    kittyts_stop(&session);
}

/* async-signal path: the session writes one prebuilt restore sequence */
void term_emergency_restore(void)
{
    if (!sessionActive) return;
    kittyts_emergency_restore(&session);
}

int term_read_input(void)
{
    if (!sessionActive) {
        errno = EINVAL;
        return -1;
    }
    int r = kittyts_read_input(&session);
    if (r < 0 && (errno == EAGAIN || errno == EWOULDBLOCK || errno == EINTR)) return 0;
    return r;
}

bool term_next_event(TermEvent *out)
{
    kittyin_event event;
    while (sessionActive && kittyts_next_event(&session, &event)) {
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
                x = ((float)m->x + 0.5f) * (float)kittyts_cell_width(&session);
                y = ((float)m->y + 0.5f) * (float)kittyts_cell_height(&session);
            }
            out->kind = 2;
            out->mx = x - (float)kittyts_origin_x(&session);
            out->my = y - (float)kittyts_origin_y(&session);
            out->button = m->button <= 3 ? m->button : 0;
            out->action = m->action;
            out->wheel = m->wheel_y;
            return true;
        }
        /* focus and paste events are not used */
    }
    return false;
}

bool term_key_down(uint32_t key)
{
    return sessionActive && kittyts_key_down(&session, key);
}

bool term_has_release_events(void)
{
    return sessionActive && kittyts_has_release_events(&session);
}

static int64_t mono_ms(void)
{
    struct timespec ts;
    clock_gettime(CLOCK_MONOTONIC, &ts);
    return (int64_t)ts.tv_sec * 1000 + ts.tv_nsec / 1000000;
}

/* Common Linux joystick layout: axis 0/1 the left stick, 6/7 the d-pad;
   button 0 A, 1 B, 2 X, 7 Start (9 on some pads). Events replayed at
   connection (initial) report state, not presses. */
unsigned pad_map_event(PadMap *pad, int kind, int control, int value, bool initial)
{
    unsigned edge = 0u;
    if (kind == KITTYIN_GAMEPAD_DISCONNECTED) {
        pad->axisX = pad->axisY = 0;
        pad->held = 0u;
    } else if (kind == KITTYIN_GAMEPAD_AXIS && !initial) {
        if (control == 0 || control == 6) pad->axisX = value;
        else if (control == 1 || control == 7) pad->axisY = value;
    } else if (kind == KITTYIN_GAMEPAD_BUTTON && !initial) {
        unsigned bit = control == 0 ? PAD_A : control == 1 ? PAD_B
                     : control == 2 ? PAD_X
                     : (control == 7 || control == 9) ? PAD_START : 0u;
        if (value) {
            if (!(pad->held & bit)) edge |= bit;
            pad->held |= bit;
        } else {
            pad->held &= ~bit;
        }
    }
    return edge;
}

/* stick and d-pad directions become presses on their edges */
unsigned pad_map_poll(PadMap *pad, unsigned *held)
{
    unsigned dirs = (pad->axisY < -16000 ? PAD_UP : 0u) | (pad->axisY > 16000 ? PAD_DOWN : 0u) |
                    (pad->axisX < -16000 ? PAD_LEFT : 0u) | (pad->axisX > 16000 ? PAD_RIGHT : 0u);
    unsigned edge = dirs & ~pad->dirHeld;
    pad->dirHeld = dirs;
    *held = pad->held | dirs;
    return edge;
}

static PadMap padMap;

void term_poll_gamepads(int *axisX, int *axisY, unsigned *pressed, unsigned *held)
{
    unsigned edge = 0u;
    if (padsActive) {
        kittyin_gamepads_poll(&pads, mono_ms());
        kittyin_gamepad_event ev;
        while (kittyin_gamepads_next(&pads, &ev))
            edge |= pad_map_event(&padMap, (int)ev.kind, ev.control, ev.value, ev.initial);
    }
    edge |= pad_map_poll(&padMap, held);
    *axisX = padMap.axisX;
    *axisY = padMap.axisY;
    *pressed = edge;
}

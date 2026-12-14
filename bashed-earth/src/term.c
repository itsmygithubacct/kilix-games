/* Terminal layer over the shared kitty-terminal-session: kitty graphics
 * frames, keyboard with held-key state, SGR mouse (pixel coordinates where
 * the terminal offers them, routed to ui_mouse), window resize, and Linux
 * joysticks. */
#include "bashed_earth.h"
#include "kitty_terminal_session.h"

#include <errno.h>
#include <stdlib.h>
#include <time.h>
#include <unistd.h>

static kittyts_session session;
static bool sessionActive;
static kittyin_gamepads pads;
static bool padsActive;
static int padAxisX, padAxisY;
static unsigned padHeld;

static volatile bool sessionInit;

bool term_init(int *outW, int *outH)
{
    kittyts_options options;

    kittyts_session_init(&session);
    sessionInit = true;               /* from here a signal can restore it */
    kittyts_options_init(&options);
    /* The framebuffer defaults clamp the frame to 640x400..1600x1000, snapped
     * to whole cells and centred, with one row left for the prompt. */
    options.mouse_tracking = KITTYIN_MOUSE_TRACKING_MOTION;
    options.pixel_mouse = true;
    options.focus_events = false;
    if (getenv("BASHED_EARTH_SKIP_PROBE")) options.framebuffer.probe_graphics = false;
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
    if (sessionActive) (void)kittyts_present(&session, rgba, w, h);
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
    /* also while kittyts_start is still setting the terminal up: the
     * session's own guards know which layers need putting back */
    if (sessionActive || sessionInit) kittyts_emergency_restore(&session);
}

/* Ctrl+C: as a kitty key event (on any layout: a Cyrillic or Greek
 * keyboard reports the letter in its base-layout field), or the bare ETX
 * byte of a legacy keyboard (the terminal is raw, so it is not a signal).
 * docs/sdk-proposal-interrupt.md proposes this as kittyts_is_interrupt(). */
static bool is_interrupt(const kittykb_event *ev)
{
    if (ev->key == 3u) return true;
    if (!(ev->modifiers & KITTYKB_MOD_CTRL)) return false;
    return kittykb_event_matches_key(ev, 'c') || kittykb_event_matches_key(ev, 'C');
}

bool term_interrupt_check(uint32_t key, uint32_t baseLayoutKey, bool ctrl)
{
    kittykb_event ev = { .key = key, .base_layout_key = baseLayoutKey,
                         .modifiers = ctrl ? KITTYKB_MOD_CTRL : 0u };
    return is_interrupt(&ev);
}

static int game_key(const kittykb_event *ev)
{
    bool shift = (ev->modifiers & KITTYKB_MOD_SHIFT) != 0;
    switch (ev->key) {
    case KITTYKB_KEY_ENTER: return KEY_ENTER;
    case KITTYKB_KEY_BACKSPACE: return KEY_BACKSPACE;
    case KITTYKB_KEY_TAB: return shift ? KEY_BACKTAB : KEY_TAB;
    case KITTYKB_KEY_ESCAPE: return KEY_ESC;
    case KITTYKB_KEY_UP: return shift ? KEY_SHIFT_UP : KEY_UP;
    case KITTYKB_KEY_DOWN: return shift ? KEY_SHIFT_DOWN : KEY_DOWN;
    case KITTYKB_KEY_LEFT: return shift ? KEY_SHIFT_LEFT : KEY_LEFT;
    case KITTYKB_KEY_RIGHT: return shift ? KEY_SHIFT_RIGHT : KEY_RIGHT;
    case KITTYKB_KEY_F1: return KEY_F1;
    case KITTYKB_KEY_PAGE_UP: return KEY_PGUP;
    case KITTYKB_KEY_PAGE_DOWN: return KEY_PGDN;
    default: break;
    }
    uint32_t k = ev->key;
    if (k >= 0x80 && ev->base_layout_key && ev->base_layout_key < 0x80) k = ev->base_layout_key;
    if (k >= 'a' && k <= 'z' && shift) k = k - 'a' + 'A';
    return k <= 0x7fU ? (int)k : -1;
}

static void dispatch_mouse(const kittyin_mouse_event *m)
{
    float x, y;
    if (m->pixel_coordinates) {
        x = (float)m->x;
        y = (float)m->y;
    } else {
        x = ((float)m->x + 0.5f) * (float)kittyts_cell_width(&session);
        y = ((float)m->y + 0.5f) * (float)kittyts_cell_height(&session);
    }
    x -= (float)kittyts_origin_x(&session);
    y -= (float)kittyts_origin_y(&session);
    int fx, fy;
    render_window_to_field((int)x, (int)y, &fx, &fy);
    ui_mouse(fx, fy, m->button, m->action, m->wheel_y);
}

int term_poll_key(void)
{
    kittyin_event event;
    if (!sessionActive) return -1;
    if (kittyts_read_input(&session) < 0 && errno != EAGAIN && errno != EWOULDBLOCK && errno != EINTR)
        return -1;
    while (kittyts_next_event(&session, &event)) {
        if (event.kind == KITTYIN_EVENT_MOUSE) {
            dispatch_mouse(&event.data.mouse);
            continue;
        }
        if (event.kind != KITTYIN_EVENT_KEY) continue;
        const kittykb_event *ev = &event.data.key;
        if (ev->action == KITTYKB_ACTION_RELEASE) continue;
        /* with release reporting, held aim and drive keys are polled by
         * ui_tick, so their auto-repeats would double the motion */
        if (ev->action == KITTYKB_ACTION_REPEAT && kittyts_has_release_events(&session) &&
            G.gameState == GS_PLAYING && G.screen == SCR_NONE && !G.showWeaponPicker &&
            (ev->key == KITTYKB_KEY_LEFT || ev->key == KITTYKB_KEY_RIGHT ||
             ev->key == KITTYKB_KEY_UP || ev->key == KITTYKB_KEY_DOWN ||
             ev->key == 'a' || ev->key == 'd'))
            continue;
        if (is_interrupt(ev)) {
            G.quit = true;
            return -1;
        }
        int key = game_key(ev);
        if (key >= 0) return key;
    }
    return -1;
}

bool term_key_down(int key)
{
    if (!sessionActive) return false;
    uint32_t k;
    switch (key) {
    case KEY_LEFT: k = KITTYKB_KEY_LEFT; break;
    case KEY_RIGHT: k = KITTYKB_KEY_RIGHT; break;
    case KEY_UP: k = KITTYKB_KEY_UP; break;
    case KEY_DOWN: k = KITTYKB_KEY_DOWN; break;
    default: k = (uint32_t)key; break;
    }
    return kittyts_key_down(&session, k);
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
 * buttons 0 A, 1 B, 2 X, 3 Y, 4 LB, 5 RB, 6 Back, 7 Start (9 on some pads). */
void term_poll_gamepads(int *axisX, int *axisY, unsigned *pressed, unsigned *held)
{
    unsigned edge = 0u;
    if (padsActive) {
        kittyin_gamepads_poll(&pads, mono_ms());
        kittyin_gamepad_event ev;
        while (kittyin_gamepads_next(&pads, &ev)) {
            if (ev.kind == KITTYIN_GAMEPAD_DISCONNECTED) {
                padAxisX = padAxisY = 0;
                padHeld = 0u;
            } else if (ev.kind == KITTYIN_GAMEPAD_AXIS && !ev.initial) {
                if (ev.control == 0 || ev.control == 6) padAxisX = ev.value;
                else if (ev.control == 1 || ev.control == 7) padAxisY = ev.value;
            } else if (ev.kind == KITTYIN_GAMEPAD_BUTTON && !ev.initial) {
                unsigned bit = ev.control == 0 ? PAD_A : ev.control == 1 ? PAD_B
                             : ev.control == 2 ? PAD_X : ev.control == 3 ? PAD_Y
                             : ev.control == 4 ? PAD_LB : ev.control == 5 ? PAD_RB
                             : ev.control == 6 || ev.control == 8 ? PAD_BACK
                             : (ev.control == 7 || ev.control == 9) ? PAD_START : 0u;
                if (ev.value) {
                    if (!(padHeld & bit)) edge |= bit;
                    padHeld |= bit;
                } else {
                    padHeld &= ~bit;
                }
            }
        }
    }
    static unsigned dirHeld;
    unsigned dirs = (padAxisY < -16000 ? PAD_UP : 0u) | (padAxisY > 16000 ? PAD_DOWN : 0u) |
                    (padAxisX < -16000 ? PAD_LEFT : 0u) | (padAxisX > 16000 ? PAD_RIGHT : 0u);
    edge |= dirs & ~dirHeld;
    dirHeld = dirs;
    *axisX = padAxisX;
    *axisY = padAxisY;
    *pressed = edge;
    *held = padHeld | dirs;
}

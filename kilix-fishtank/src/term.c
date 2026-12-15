/* Terminal, framebuffer, keyboard, and mouse glue over one shared session. */
#include "fishtank.h"
#include "kitty_terminal_session.h"

#include <errno.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>
#include <sys/ioctl.h>
#include <unistd.h>

static kittyts_session terminal;
static bool terminal_active;
static kittyin_gamepads pads;
static kittyin_action_map pad_map;
static uint8_t *scaled;
static int display_w, display_h, offset_x, offset_y, draw_w, draw_h;

static void configure_pad(void)
{
    kittyin_gamepads_init(&pads);
    kittyin_action_map_init(&pad_map);
    for (unsigned i=0; i<8; ++i)
        kittyin_action_map_bind_gamepad_button(&pad_map,i,KITTYIN_GAMEPAD_ANY,i);
    for (int axis=0;axis<2;++axis) for (int side=0;side<2;++side) {
        int action = 8 + axis*2 + side;
        kittyin_action_map_bind_gamepad_axis(&pad_map,action,KITTYIN_GAMEPAD_ANY,axis,side ? 1 : -1);
        kittyin_action_map_bind_gamepad_axis(&pad_map,action,KITTYIN_GAMEPAD_ANY,axis+6,side ? 1 : -1);
    }
}

static void pad_frame(void)
{
    struct timespec ts;
    clock_gettime(CLOCK_MONOTONIC,&ts);
    int64_t ms = ts.tv_sec*1000LL + ts.tv_nsec/1000000;
    kittyin_gamepads_poll(&pads,ms);
    kittyin_gamepad_event event;
    kittyin_action_event actions[32];
    const int keys[] = {KEY_ENTER, KEY_ESC, 'j', 'd', 't', 'h', 'o', 'p',
                        KEY_LEFT, KEY_RIGHT, KEY_UP, KEY_DOWN};
    for (;;) {
        bool input = kittyin_gamepads_next(&pads,&event);
        size_t count = input ? kittyin_action_map_gamepad(&pad_map,&event,actions,32)
                             : kittyin_action_map_advance(&pad_map,33,actions,32);
        for (size_t i=0;i<count;++i) {
            int id = actions[i].action;
            if (id < 12 && (actions[i].phase == KITTYIN_ACTION_PRESS ||
                (id >= 8 && actions[i].phase == KITTYIN_ACTION_REPEAT)))
                game_handle_key(keys[id]);
        }
        if (!input) break;
    }
}
static int cell_width = 9, cell_height = 18;
static int origin_column = 1, origin_row = 1;

static void update_mouse_geometry(int width, int height)
{
    struct winsize window;
    int columns = 80, rows = 24;

    if (ioctl(STDOUT_FILENO, TIOCGWINSZ, &window) == 0) {
        if (window.ws_col > 0) columns = window.ws_col;
        if (window.ws_row > 0) rows = window.ws_row;
    }
    cell_width = kittyts_cell_width(&terminal);
    cell_height = kittyts_cell_height(&terminal);
    if (cell_width < 1) cell_width = 1;
    if (cell_height < 1) cell_height = 1;

    int image_columns = (width + cell_width - 1) / cell_width;
    int image_rows = (height + cell_height - 1) / cell_height;
    origin_column = 1 + (columns - image_columns) / 2;
    origin_row = 1 + ((rows - 1) - image_rows) / 2;
    if (origin_column < 1) origin_column = 1;
    if (origin_row < 1) origin_row = 1;
}

bool term_init(int *outW, int *outH)
{
    kittyts_options options;

    if (outW == NULL || outH == NULL) {
        errno = EINVAL;
        return false;
    }
    kittyts_session_init(&terminal);
    kittyts_options_init(&options);
    options.framebuffer.install_winch_handler = true;
    options.framebuffer.min_width = options.framebuffer.min_height = 1;
    options.mouse_tracking = KITTYIN_MOUSE_TRACKING_MOTION;
    /* Cell coordinates remain portable to terminals without SGR pixels. */
    options.pixel_mouse = false;
    options.focus_events = true;
    /* A terminal that is still opening its tab can answer the graphics
     * probe late: wait longer, then probe once more, so a late reply
     * still counts instead of ending the game before it starts. */
    options.framebuffer.probe_timeout_ms = 3000;
    if (kittyts_start(&terminal, STDIN_FILENO, STDOUT_FILENO, &options) != 0 &&
        (errno != ENOTSUP ||
         kittyts_start(&terminal, STDIN_FILENO, STDOUT_FILENO, &options) != 0))
        return false;

    terminal_active = true;
    *outW = kittyts_width(&terminal);
    *outH = kittyts_height(&terminal);
    display_w = *outW; display_h = *outH;
    update_mouse_geometry(display_w, display_h);
    // A stable simulation space preserves a dive and its layout through resize.
    *outW = (int)clampf(display_w, 640, 1280);
    *outH = (int)clampf(display_h, 390, 800);
    // Limit extreme aspect ratios while filling ordinary terminal windows.
    if (*outW > *outH * 2) *outW = *outH * 2;
    if (*outH > *outW * 3 / 4) *outH = *outW * 3 / 4;
    configure_pad();
    return true;
}

void term_present(const uint8_t *rgba, int width, int height)
{
    if (!terminal_active) return;
    int w, h;
    if (kittyts_check_resize(&terminal,&w,&h)) {
        display_w=w; display_h=h;
        update_mouse_geometry(w,h);
        free(scaled); scaled=NULL;
    }
    if (!scaled) scaled=calloc((size_t)display_w*display_h,4);
    if (!scaled) return;
    draw_w=display_w; draw_h=display_w*height/width;
    if (draw_h>display_h) { draw_h=display_h; draw_w=display_h*width/height; }
    if (draw_w < 1 || draw_h < 1) return;
    offset_x=(display_w-draw_w)/2; offset_y=(display_h-draw_h)/2;
    if (draw_w == width && draw_h == height && display_w == width && display_h == height) {
        (void)kittyts_present(&terminal, rgba, width, height);
        pad_frame();
        return;
    }
    for (int y = 0; y < draw_h; ++y) {
        int v = y * (height-1) * 256 / (draw_h > 1 ? draw_h-1 : 1);
        int sy = v >> 8, fy = v & 255;
        const uint8_t *row = rgba + (size_t)sy*width*4;
        const uint8_t *below = sy+1 < height ? row+width*4 : row;
        uint8_t *dst = scaled + 4*((size_t)(y+offset_y)*display_w+offset_x);
        for (int x = 0; x < draw_w; ++x) {
            int u = x * (width-1) * 256 / (draw_w > 1 ? draw_w-1 : 1);
            int ix = (u >> 8)*4, jx = ix+4 < width*4 ? ix+4 : ix, fx = u & 255;
            for (int c=0;c<3;++c) {
                int a = row[ix+c]*(256-fx) + row[jx+c]*fx;
                int b = below[ix+c]*(256-fx) + below[jx+c]*fx;
                dst[c] = (uint8_t)((a*(256-fy)+b*fy+32768)>>16);
            }
            dst[3]=255;
            dst+=4;
        }
    }
    (void)kittyts_present(&terminal,scaled,display_w,display_h);
    pad_frame();
}

void term_shutdown(void)
{
    if (!terminal_active) return;
    kittyin_gamepads_close(&pads);
    free(scaled); scaled=NULL;
    kittyts_stop(&terminal);
    terminal_active = false;
}

void term_emergency_restore(void)
{
    if (!terminal_active) return;
    kittyts_emergency_restore(&terminal);
    terminal_active = false;
}

static void update_mouse(const kittyin_mouse_event *mouse)
{
    int x = (mouse->x - (origin_column - 1)) * cell_width;
    int y = (mouse->y - (origin_row - 1)) * cell_height;

    if (draw_w && draw_h) { x=(x-offset_x)*G.W/draw_w; y=(y-offset_y)*G.H/draw_h; }
    if (G.W > 0) x = (int)clampf((float)x, 0.0f, (float)(G.W - 1));
    if (G.H > 0) y = (int)clampf((float)y, 0.0f, (float)(G.H - 1));
    G.mouseX = x;
    G.mouseY = y;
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
    default: return key <= 0x7fU ? (int)key : -1;
    }
}

int term_poll_key(void)
{
    kittyin_event event;

    if (!terminal_active) return -1;
    if (kittyts_read_input(&terminal) < 0 && errno != EAGAIN &&
        errno != EWOULDBLOCK)
        return -1;

    while (kittyts_next_event(&terminal, &event)) {
        if (event.kind == KITTYIN_EVENT_MOUSE) {
            const kittyin_mouse_event *mouse = &event.data.mouse;
            update_mouse(mouse);
            if (mouse->action == KITTYIN_MOUSE_PRESS && mouse->button == 1u)
                return KEY_MOUSE;
            return KEY_MOUSE_MOVE;
        }
        if (event.kind != KITTYIN_EVENT_KEY ||
            event.data.key.action == KITTYKB_ACTION_RELEASE)
            continue;
        if (kittyts_is_interrupt(&event.data.key)) continue;
        int key = game_key(event.data.key.key);
        if (event.data.key.action == KITTYKB_ACTION_REPEAT &&
            (key == KEY_ESC || key == 'p' || key == 'P' ||
             (key == KEY_ENTER && (G.paused || G.screen != WATER))))
            continue;
        if (key >= 0) return key;
    }
    return -1;
}

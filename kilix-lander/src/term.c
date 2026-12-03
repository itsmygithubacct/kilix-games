/* Keep simulation coordinates stable when the terminal changes shape. */
#include "terminal_lander.h"
#include "kitty_terminal_session.h"
#include <errno.h>
#include <math.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>

static kittyts_session session;
static kittyin_gamepads pads;
static int width, height, vw, vh, ox, oy;
static uint32_t *scaled, *previous;
static bool mouseBurn, padBurn;
static int mouseSide, stick, vertical;

static void viewport(void)
{
    float scale = fminf(width/960.f, height/600.f);
    vw = (int)fmaxf(1,960*scale);
    vh = (int)fmaxf(1,600*scale);
    ox = (width-vw)/2;
    oy = (height-vh)/2;
}

bool term_init(int *outW, int *outH)
{
    if (!isatty(0) || !isatty(1)) return false;
    kittyts_options opts;
    kittyts_options_init(&opts);
    opts.framebuffer.min_width = 1;
    opts.framebuffer.min_height = 1;
    opts.framebuffer.max_width = 1600;
    opts.framebuffer.max_height = 1000;
    opts.mouse_tracking = KITTYIN_MOUSE_TRACKING_DRAG;
    opts.focus_events = true;
    kittyts_session_init(&session);
    /* A terminal that is still opening its tab can answer the graphics
     * probe late: wait longer, then probe once more, so a late reply
     * still counts instead of ending the game before it starts. */
    opts.framebuffer.probe_timeout_ms = 3000;
    if (kittyts_start(&session,0,1,&opts) != 0 &&
        (errno != ENOTSUP ||
         kittyts_start(&session,0,1,&opts) != 0))
        return false;
    kittyin_gamepads_init(&pads);
    width = kittyts_width(&session);
    height = kittyts_height(&session);
    viewport();
    *outW = 960;
    *outH = 600;
    return true;
}

void term_shutdown(void)
{
    kittyin_gamepads_close(&pads);
    kittyts_stop(&session);
    free(scaled);
    free(previous);
    scaled = previous = NULL;
}

void term_emergency_restore(void) { kittyts_emergency_restore(&session); }

void term_present(const uint8_t *rgba, int w, int h)
{
    int oldX = kittyts_origin_x(&session), oldY = kittyts_origin_y(&session);
    if (kittyts_check_resize(&session, &width, &height)) {
        viewport();
        free(scaled);
        free(previous);
        scaled = previous = NULL;
    }
    const uint32_t *frame = (const uint32_t *)rgba;
    size_t bytes = (size_t)width * height * sizeof *frame;
    if (w != width || h != height) {
        if (!scaled) scaled = calloc(1, bytes);
        if (!scaled) return;
        for (int y = 0; y < vh; y++) {
            const uint32_t *row = frame + (y * h / vh) * w;
            for (int x = 0; x < vw; x++) scaled[(oy+y)*width+ox+x] = row[x*w/vw];
        }
        frame = scaled;
    }

    /* A flight changes small regions of a detailed static plate. Let the
       kit merge changed tiles and select full frames when those are cheaper. */
    bool ok;
    if (!previous || oldX != kittyts_origin_x(&session) || oldY != kittyts_origin_y(&session)) {
        ok = kittyts_present(&session, (const uint8_t *)frame, width, height);
        if (!previous) previous = malloc(bytes);
    } else {
        kittyfb_rect dirty[48];
        size_t count = 0;
        for (int ty = 0; ty < 6; ty++) for (int tx = 0; tx < 8; tx++) {
            kittyfb_rect r = {tx*width/8, ty*height/6, (tx+1)*width/8, (ty+1)*height/6};
            for (int y = r.y0; y < r.y1; y++) {
                int off = y*width+r.x0;
                if (memcmp(frame+off, previous+off, (size_t)(r.x1-r.x0)*sizeof *frame)) {
                    dirty[count++] = r;
                    break;
                }
            }
        }
        if (!count) return;
        ok = kittyts_present_damage(&session, (const uint8_t *)frame, width, height, dirty, count);
    }
    if (ok && previous) memcpy(previous, frame, bytes);
    if (!ok && kittyts_failed(&session)) G.quit = true;
}

int term_read_input(void) { return kittyts_read_input(&session); }
bool term_key_down(uint32_t key) { return kittyts_key_down(&session,key); }
bool term_has_release_events(void) { return kittyts_has_release_events(&session); }

bool term_next_key_event(kittykb_event *out)
{
    kittyin_event ev;
    while (kittyts_next_event(&session,&ev)) {
        if (ev.kind==KITTYIN_EVENT_KEY) { *out=ev.data.key; return true; }
        if (ev.kind==KITTYIN_EVENT_FOCUS && !ev.data.focus.focused) {
            mouseBurn = padBurn = false;
            stick = mouseSide = 0;
            if (G.state==GS_PLAYING) game_handle_key(KEY_ESC);
        }
        if (ev.kind!=KITTYIN_EVENT_MOUSE) continue;
        kittyin_mouse_event m=ev.data.mouse;
        int x=(m.x-kittyts_origin_x(&session)-ox)*960/vw;
        int y=(m.y-kittyts_origin_y(&session)-oy)*600/vh;
        if (m.action==KITTYIN_MOUSE_RELEASE) { mouseBurn=false; mouseSide=0; }
        else if (m.action==KITTYIN_MOUSE_PRESS && (G.demo || G.state!=GS_PLAYING)) render_click(x,y);
        else if (m.action==KITTYIN_MOUSE_PRESS && m.button==3) game_handle_key(KEY_ESC);
        else if ((m.action==KITTYIN_MOUSE_PRESS || m.action==KITTYIN_MOUSE_MOVE) &&
                 m.button==1 && G.state==GS_PLAYING) {
            mouseBurn=true;
            mouseSide=x<320 ? -1 : x>=640 ? 1 : 0;
        }
    }
    return false;
}

void term_controller(double now, bool *up, bool *left, bool *right)
{
    kittyin_gamepads_poll(&pads,(int64_t)now);
    kittyin_gamepad_event e;
    while (kittyin_gamepads_next(&pads,&e)) {
        if (e.gamepad!=0) continue;
        if (e.kind==KITTYIN_GAMEPAD_DISCONNECTED) { stick=vertical=0; padBurn=false; }
        if (e.kind==KITTYIN_GAMEPAD_BUTTON && e.control==0) {
            padBurn=e.value && G.state==GS_PLAYING;
            if (e.value && !e.initial && (!padBurn || G.demo)) game_handle_key(KEY_ENTER);
        }
        if (e.kind==KITTYIN_GAMEPAD_BUTTON && e.control==1 && e.value && !e.initial)
            game_handle_key(KEY_ESC);
        if (e.kind==KITTYIN_GAMEPAD_AXIS && e.control<=1) {
            int dir=e.value < -12000 ? -1 : e.value>12000 ? 1 : 0;
            int *axis=e.control ? &vertical : &stick;
            if (dir && dir!=*axis && G.state!=GS_PLAYING && !e.initial)
                game_handle_key(e.control ? (dir<0 ? KEY_UP : KEY_DOWN) : (dir<0 ? KEY_LEFT : KEY_RIGHT));
            *axis=dir;
        }
    }
    *up=mouseBurn || padBurn;
    *left=mouseSide<0 || stick<0;
    *right=mouseSide>0 || stick>0;
}

/* embed-live-draw STATE W H: paint the agent and shell panes of a running
 * sandbox Kilix from their cell maps, with the game's own code, and check
 * that each picture is the pane's size and shows text. Used by
 * tests/test-embed-live.py; prints one line per pane. */
#include <stdio.h>
#include <stdlib.h>
#include <time.h>

#include "kilix_embed.h"

static int ink(const uint32_t *px, int w, int h)
{
    int n = 0;
    uint32_t bg = px[(size_t)w * (size_t)h - 1] & 0x00ffffffu;
    for (size_t i = 0; i < (size_t)w * (size_t)h; i++)
        if ((px[i] & 0x00ffffffu) != bg) n++;
    return n;
}

int main(int argc, char **argv)
{
    kilix_embed k;
    int w, h, bad = 0;
    if (argc != 4) {
        fprintf(stderr, "usage: embed-live-draw STATE W H\n");
        return 2;
    }
    w = atoi(argv[2]);
    h = atoi(argv[3]);
    kilix_embed_init(&k);
    snprintf(k.state, sizeof k.state, "%s", argv[1]);
    kilix_embed_set_sizes(&k, w, h, w / 2, h / 2);
    for (int i = 0; i < 50 && !(kilix_embed_cells_active(&k, 0) && kilix_embed_cells_active(&k, 1)); i++) {
        kilix_embed_poll_frames(&k);
        nanosleep(&(struct timespec){0, 100000000}, NULL);
    }
    kilix_embed_poll_frames(&k);
    for (int pane = 0; pane < 2; pane++) {
        const uint32_t *px = pane ? k.shell_px : k.agent_px;
        int pw = pane ? k.shell_w : k.agent_w, ph = pane ? k.shell_h : k.agent_h;
        int want_w = pane ? w / 2 : w, want_h = pane ? h / 2 : h;
        int lit = px && pw > 0 && ph > 0 ? ink(px, pw, ph) : 0;
        int ok = kilix_embed_cells_active(&k, pane) && pw == want_w && ph == want_h && lit > 0;
        printf("%s %s: cells=%d %dx%d ink=%d\n", ok ? "ok" : "FAIL", pane ? "shell" : "agent",
               kilix_embed_cells_active(&k, pane), pw, ph, lit);
        bad += !ok;
    }
    kilix_embed_stop(&k);
    return bad ? 1 : 0;
}

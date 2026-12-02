/* kilix_embed.h - the private sandbox Kilix: one process, two panes.
 * Clicks, keys, and frames go through its bridge. Spawn-false tests never
 * start it.
 *
 * When the sandbox engine has embedded windows, each pane is one, and the
 * bridge names its cell map in kx/frames/<pane>.embed. The game maps that
 * file read-only and draws the cells itself with kilix-embed-pane. An older
 * engine leaves no such file, and the panes stay screenshots
 * (kx/frames/<pane>.ppm). */
#ifndef PUZZLLM_KILIX_EMBED_H
#define PUZZLLM_KILIX_EMBED_H

#include "keys.h"
#include "pty.h"
#include "kep_draw.h"
#include "kep_source.h"

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>
#include <sys/types.h>
#include <time.h>

/* One pane drawn from its engine cell map. */
typedef struct kilix_embed_cells {
    kep_map *map;
    char rel[64];               /* rt/embed/N.kepm under kx, from the bridge */
    struct timespec desc_mt;    /* the descriptor file as last read */
    off_t desc_bytes;
    ino_t desc_ino;
    bool desc_seen;
    kep_grid grid;
    bool have_grid, fresh;
    kep_draw_state draw;
    uint8_t *clean;             /* rows zero bytes: nothing changed */
    int clean_rows, drawn_cols, drawn_rows, blink_on;
} kilix_embed_cells;

typedef struct kilix_embed {
    pty_proc proc;
    int bridge;                 /* -1 when not connected; never 0 */
    char state[2048];
    char pending[32768];
    size_t pending_len;
    uint32_t *agent_px, *shell_px;
    int agent_w, agent_h, shell_w, shell_h;
    struct timespec agent_mt, shell_mt;
    off_t agent_bytes, shell_bytes;
    int resize_w[2], resize_h[2];
    bool resize_sent;
    kilix_embed_cells cells[2];
    kep_renderer font;
    int font_state;             /* 0 not tried, 1 open, -1 unavailable */
    char error[160];
} kilix_embed;

void kilix_embed_init(kilix_embed *k);
void kilix_embed_stop(kilix_embed *k);
bool kilix_embed_running(const kilix_embed *k);
/* argv is puzzllm-kilix session [prompt]. env is NULL-terminated additions. */
bool kilix_embed_start(kilix_embed *k, const char *state,
                       char *const argv[], char *const env[]);
void kilix_embed_poll(kilix_embed *k);
/* The pictures alone: cell maps, then screenshots. kilix_embed_poll calls it;
 * tests call it with no process. */
void kilix_embed_poll_frames(kilix_embed *k);
bool kilix_embed_command(kilix_embed *k, const char *line);
void kilix_embed_focus(kilix_embed *k, int pane);
void kilix_embed_close_agent(kilix_embed *k);
void kilix_embed_click(kilix_embed *k, int pane, int lx, int ly,
                       int rw, int rh, int phase, int button);
void kilix_embed_scroll(kilix_embed *k, int pane, int rows, int lx, int ly,
                        int rw, int rh);
void kilix_embed_type(kilix_embed *k, int pane, const char *text, size_t len);
void kilix_embed_key(kilix_embed *k, int pane, const key_event *ev);
void kilix_embed_set_sizes(kilix_embed *k, int aw, int ah, int sw, int sh);
/* Whether a pane is drawn from an engine cell map rather than screenshots. */
bool kilix_embed_cells_active(const kilix_embed *k, int pane);
/* Check one descriptor line and return the map name inside kx/rt/embed, or
 * NULL. Only "rt/embed/NAME.kepm" is accepted, NAME being up to 48 digits,
 * lowercase hex digits and dashes that starts with a digit. */
const char *kilix_embed_map_name(const char *line, char *rel, size_t cap);
/* Replace *px with one P6 frame. 8-bit and 16-bit samples both load. */
bool kilix_embed_load_ppm(const char *path, uint32_t **px, int *w, int *h);

#endif

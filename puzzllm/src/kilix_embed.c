/* kilix_embed.c - bridge client for the private sandbox Kilix. */
#define _GNU_SOURCE
#include "kilix_embed.h"

#include <ctype.h>
#include <errno.h>
#include <fcntl.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/socket.h>
#include <sys/stat.h>
#include <sys/un.h>
#include <unistd.h>

void kilix_embed_init(kilix_embed *k)
{
    memset(k, 0, sizeof *k);
    pty_init(&k->proc);
    k->bridge = -1;
}

static void cells_close(kilix_embed_cells *c)
{
    kep_map_close(c->map);
    free(c->clean);
    memset(c, 0, sizeof *c);
}

static void free_frames(kilix_embed *k)
{
    cells_close(&k->cells[0]);
    cells_close(&k->cells[1]);
    free(k->agent_px);
    free(k->shell_px);
    k->agent_px = k->shell_px = NULL;
    k->agent_w = k->agent_h = k->shell_w = k->shell_h = 0;
    k->agent_bytes = k->shell_bytes = 0;
    memset(&k->agent_mt, 0, sizeof k->agent_mt);
    memset(&k->shell_mt, 0, sizeof k->shell_mt);
}

void kilix_embed_stop(kilix_embed *k)
{
    if (k->bridge >= 0) close(k->bridge);
    k->bridge = -1;
    k->pending_len = 0;
    pty_stop(&k->proc);
    pty_init(&k->proc);
    free_frames(k);
    if (k->font_state == 1) kep_system_close(&k->font);
    memset(&k->font, 0, sizeof k->font);
    k->font_state = 0;
    k->resize_sent = false;
    k->error[0] = 0;
}

bool kilix_embed_running(const kilix_embed *k)
{
    return k->proc.pid > 0 && !k->proc.exited;
}

bool kilix_embed_start(kilix_embed *k, const char *state,
                       char *const argv[], char *const env[])
{
    if (k->proc.pid > 0 && !k->proc.exited) return true;
    if (k->proc.pid > 0) kilix_embed_stop(k);
    if (!state || snprintf(k->state, sizeof k->state, "%s", state) >= (int)sizeof k->state)
        return false;
    k->bridge = -1;
    k->pending_len = 0;
    k->resize_sent = false;
    k->error[0] = 0;
    return pty_spawn(&k->proc, argv, env, 80, 24);
}

static bool write_all(kilix_embed *k, const void *buf, size_t len)
{
    const char *p = buf;
    while (len) {
        ssize_t n = write(k->bridge, p, len);
        if (n < 0) {
            if (errno == EINTR) continue;
            close(k->bridge);
            k->bridge = -1;
            return false;
        }
        p += n;
        len -= (size_t)n;
    }
    return true;
}

static bool write_line(kilix_embed *k, const char *line)
{
    size_t n = strlen(line);
    return write_all(k, line, n) && write_all(k, "\n", 1);
}

static bool flush_pending(kilix_embed *k)
{
    if (!k->pending_len || k->bridge < 0) return k->pending_len == 0;
    if (!write_all(k, k->pending, k->pending_len) || !write_all(k, "\n", 1))
        return false;
    k->pending_len = 0;
    return true;
}

static bool queue_line(kilix_embed *k, const char *line)
{
    size_t n = strlen(line);
    size_t extra = k->pending_len ? 1 : 0;
    if (k->pending_len + extra + n >= sizeof k->pending) return false;
    if (extra) k->pending[k->pending_len++] = '\n';
    memcpy(k->pending + k->pending_len, line, n);
    k->pending_len += n;
    k->pending[k->pending_len] = 0;
    return true;
}

bool kilix_embed_command(kilix_embed *k, const char *line)
{
    if (!line || !line[0]) return false;
    if (k->bridge >= 0 && flush_pending(k) && write_line(k, line)) return true;
    return queue_line(k, line);
}

static const char *pane_name(int pane)
{
    return pane ? "shell" : "agent";
}

void kilix_embed_focus(kilix_embed *k, int pane)
{
    char line[32];
    snprintf(line, sizeof line, "focus %s", pane_name(pane));
    kilix_embed_command(k, line);
}

void kilix_embed_close_agent(kilix_embed *k)
{
    kilix_embed_command(k, "close-agent");
}

static void map_point(const kilix_embed *k, int pane, int lx, int ly,
                      int rw, int rh, int *x, int *y)
{
    int fw = pane ? k->shell_w : k->agent_w;
    int fh = pane ? k->shell_h : k->agent_h;
    if (fw <= 0) fw = rw > 0 ? rw : 1;
    if (fh <= 0) fh = rh > 0 ? rh : 1;
    if (rw <= 0) rw = fw;
    if (rh <= 0) rh = fh;
    if (lx < 0) lx = 0;
    if (ly < 0) ly = 0;
    *x = lx * fw / rw;
    *y = ly * fh / rh;
    if (*x < 0) *x = 0;
    if (*y < 0) *y = 0;
    if (*x >= fw) *x = fw - 1;
    if (*y >= fh) *y = fh - 1;
}

void kilix_embed_click(kilix_embed *k, int pane, int lx, int ly,
                       int rw, int rh, int phase, int button)
{
    int x, y;
    char line[80];
    map_point(k, pane, lx, ly, rw, rh, &x, &y);
    if (button < 1) button = 1;
    snprintf(line, sizeof line, "click %s %d,%d,%d,%d", pane_name(pane), x, y, phase, button);
    kilix_embed_command(k, line);
}

void kilix_embed_scroll(kilix_embed *k, int pane, int rows, int lx, int ly,
                        int rw, int rh)
{
    int x, y;
    char line[80];
    if (!rows) return;
    map_point(k, pane, lx, ly, rw, rh, &x, &y);
    snprintf(line, sizeof line, "scroll %s %d %d,%d", pane_name(pane), rows, x, y);
    kilix_embed_command(k, line);
}

static char b64_char(int v)
{
    static const char tab[] =
        "ABCDEFGHIJKLMNOPQRSTUVWXYZabcdefghijklmnopqrstuvwxyz0123456789+/";
    return tab[v & 63];
}

void kilix_embed_type(kilix_embed *k, int pane, const char *text, size_t len)
{
    char prefix[32];
    size_t prefix_len, out_len, i, o;
    char *line;
    int n;
    if (!text || !len) return;
    n = snprintf(prefix, sizeof prefix, "type %s ", pane_name(pane));
    if (n <= 0 || (size_t)n >= sizeof prefix) return;
    prefix_len = (size_t)n;
    out_len = 4 * ((len + 2) / 3);
    if (prefix_len + out_len + 1 >= sizeof k->pending) {
        len = ((sizeof k->pending - prefix_len - 8) / 4) * 3;
        out_len = 4 * ((len + 2) / 3);
    }
    line = malloc(prefix_len + out_len + 1);
    if (!line) return;
    memcpy(line, prefix, prefix_len);
    o = prefix_len;
    for (i = 0; i < len; i += 3) {
        unsigned b0 = (unsigned char)text[i];
        unsigned b1 = i + 1 < len ? (unsigned char)text[i + 1] : 0;
        unsigned b2 = i + 2 < len ? (unsigned char)text[i + 2] : 0;
        unsigned triple = (b0 << 16) | (b1 << 8) | b2;
        line[o++] = b64_char((int)(triple >> 18));
        line[o++] = b64_char((int)(triple >> 12));
        line[o++] = i + 1 < len ? b64_char((int)(triple >> 6)) : '=';
        line[o++] = i + 2 < len ? b64_char((int)triple) : '=';
    }
    line[o] = 0;
    kilix_embed_command(k, line);
    free(line);
}

static bool key_ok(const char *s)
{
    if (!s || !s[0]) return false;
    for (; *s; s++) {
        unsigned char c = (unsigned char)*s;
        if ((c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z') ||
            (c >= '0' && c <= '9') || c == '+' || c == '_' || c == '-')
            continue;
        return false;
    }
    return true;
}

static const char *functional_name(uint32_t key, char *buf, size_t cap)
{
    const char *name = NULL;
    switch (key) {
    case KEY_ESCAPE: name = "Escape"; break;
    case KEY_ENTER: name = "Return"; break;
    case KEY_TAB: name = "Tab"; break;
    case KEY_BACKSPACE: name = "BackSpace"; break;
    case KEY_INSERT: name = "Insert"; break;
    case KEY_DELETE: name = "Delete"; break;
    case KEY_LEFT: name = "Left"; break;
    case KEY_RIGHT: name = "Right"; break;
    case KEY_UP: name = "Up"; break;
    case KEY_DOWN: name = "Down"; break;
    case KEY_PAGE_UP: name = "Prior"; break;
    case KEY_PAGE_DOWN: name = "Next"; break;
    case KEY_HOME: name = "Home"; break;
    case KEY_END: name = "End"; break;
    default:
        if (key >= KEY_F1 && key <= KEY_F12) {
            snprintf(buf, cap, "F%d", (int)(key - KEY_F1) + 1);
            return buf;
        }
        break;
    }
    return name;
}

void kilix_embed_key(kilix_embed *k, int pane, const key_event *ev)
{
    char token[32], chord[80], line[112];
    const char *name;
    size_t used = 0;
    bool chorded;
    if (!ev || ev->action == 3 || (ev->action != 1 && ev->action != 2)) return;
    chorded = (ev->mods & (MOD_CTRL | MOD_ALT | MOD_SUPER)) != 0;
    if (!chorded && ev->text_len > 0) {
        char text[64];
        size_t n = 0;
        int i;
        for (i = 0; i < ev->text_len && n + 4 < sizeof text; i++)
            n += keys_utf8(ev->text[i], text + n);
        if (n) kilix_embed_type(k, pane, text, n);
        return;
    }
    name = functional_name(ev->key, token, sizeof token);
    if (!name && ev->key >= 32 && ev->key < 127) {
        unsigned char ch = (unsigned char)ev->key;
        if (ch >= 'A' && ch <= 'Z') ch = (unsigned char)(ch - 'A' + 'a');
        token[0] = (char)ch;
        token[1] = 0;
        name = token;
    }
    if (!name) return;
    chord[0] = 0;
    if (ev->mods & MOD_CTRL) used += (size_t)snprintf(chord + used, sizeof chord - used, "ctrl+");
    if (ev->mods & MOD_ALT) used += (size_t)snprintf(chord + used, sizeof chord - used, "alt+");
    if (ev->mods & MOD_SHIFT) used += (size_t)snprintf(chord + used, sizeof chord - used, "shift+");
    if (ev->mods & MOD_SUPER) used += (size_t)snprintf(chord + used, sizeof chord - used, "super+");
    snprintf(chord + used, sizeof chord - used, "%s", name);
    if (!key_ok(chord)) return;
    snprintf(line, sizeof line, "key %s %s", pane_name(pane), chord);
    kilix_embed_command(k, line);
}

void kilix_embed_set_sizes(kilix_embed *k, int aw, int ah, int sw, int sh)
{
    if (aw < 1) aw = 1;
    if (ah < 1) ah = 1;
    if (sw < 1) sw = 1;
    if (sh < 1) sh = 1;
    k->resize_w[0] = aw;
    k->resize_h[0] = ah;
    k->resize_w[1] = sw;
    k->resize_h[1] = sh;
    k->resize_sent = false;
}

static void try_connect(kilix_embed *k)
{
    char path[4096];
    struct sockaddr_un addr;
    int fd, n;
    if (k->bridge >= 0) return;
    n = snprintf(path, sizeof path, "%s/kx/bridge.sock", k->state);
    if (n <= 0 || (size_t)n >= sizeof path || (size_t)n >= sizeof addr.sun_path) return;
    fd = socket(AF_UNIX, SOCK_STREAM | SOCK_CLOEXEC, 0);
    if (fd < 0) return;
    memset(&addr, 0, sizeof addr);
    addr.sun_family = AF_UNIX;
    memcpy(addr.sun_path, path, (size_t)n + 1);
    if (connect(fd, (struct sockaddr *)&addr, sizeof addr) != 0) {
        close(fd);
        return;
    }
    k->bridge = fd;
}

static int ppm_token(FILE *f, char *tok, size_t cap)
{
    int c;
    size_t n = 0;
    do {
        c = fgetc(f);
        if (c == '#') {
            while (c != EOF && c != '\n') c = fgetc(f);
        }
    } while (c == ' ' || c == '\t' || c == '\r' || c == '\n');
    if (c == EOF) return 0;
    while (c != EOF && c != ' ' && c != '\t' && c != '\r' && c != '\n' && c != '#') {
        if (n + 1 < cap) tok[n++] = (char)c;
        c = fgetc(f);
    }
    tok[n] = 0;
    return n > 0;
}

static bool decode_ppm(FILE *f, uint32_t **px, int *w, int *h)
{
    char tok[64];
    int width, height, maxval, count, i, depth;
    unsigned char *raw;
    uint32_t *next;
    size_t bytes, got;
    if (!ppm_token(f, tok, sizeof tok) || strcmp(tok, "P6") != 0 ||
        !ppm_token(f, tok, sizeof tok))
        return false;
    width = atoi(tok);
    if (!ppm_token(f, tok, sizeof tok)) return false;
    height = atoi(tok);
    if (!ppm_token(f, tok, sizeof tok)) return false;
    maxval = atoi(tok);
    /* ImageMagick's import writes 16-bit samples (maxval 65535) from this
     * display. The high byte is the 8-bit channel. */
    if (maxval == 255) depth = 1;
    else if (maxval == 65535) depth = 2;
    else return false;
    if (width < 1 || height < 1 || width > 2048 || height > 1280) return false;
    count = width * height;
    bytes = (size_t)count * 3u * (size_t)depth;
    raw = malloc(bytes);
    next = malloc((size_t)count * sizeof *next);
    if (!raw || !next) {
        free(raw);
        free(next);
        return false;
    }
    got = fread(raw, 1, bytes, f);
    if (got != bytes) {
        free(raw);
        free(next);
        return false;
    }
    for (i = 0; i < count; i++) {
        size_t o = (size_t)i * 3u * (size_t)depth;
        unsigned r = raw[o];
        unsigned g = raw[o + (size_t)depth];
        unsigned b = raw[o + 2u * (size_t)depth];
        next[i] = 0xff000000u | (r << 16) | (g << 8) | b;
    }
    free(raw);
    free(*px);
    *px = next;
    *w = width;
    *h = height;
    return true;
}

bool kilix_embed_load_ppm(const char *path, uint32_t **px, int *w, int *h)
{
    FILE *f;
    bool ok;
    if (!path || !px || !w || !h) return false;
    f = fopen(path, "rb");
    if (!f) return false;
    ok = decode_ppm(f, px, w, h);
    fclose(f);
    return ok;
}

static bool load_ppm(const char *path, uint32_t **px, int *w, int *h,
                     struct timespec *stamp, off_t *bytes)
{
    struct stat st;
    FILE *f;
    if (stat(path, &st) != 0 || st.st_size < 16) return false;
    if (*px && stamp->tv_sec == st.st_mtim.tv_sec && stamp->tv_nsec == st.st_mtim.tv_nsec &&
        *bytes == st.st_size)
        return true;
    f = fopen(path, "rb");
    if (!f) return false;
    if (!decode_ppm(f, px, w, h)) {
        fclose(f);
        return false;
    }
    fclose(f);
    *stamp = st.st_mtim;
    *bytes = st.st_size;
    return true;
}

static void read_error(kilix_embed *k)
{
    char path[4096];
    FILE *f;
    if (k->error[0]) return;
    if (snprintf(path, sizeof path, "%s/kx/error", k->state) >= (int)sizeof path) return;
    f = fopen(path, "r");
    if (!f) return;
    if (fgets(k->error, sizeof k->error, f)) {
        size_t n = strlen(k->error);
        if (n && k->error[n - 1] == '\n') k->error[n - 1] = 0;
    }
    fclose(f);
}

/* ---- Panes drawn from engine cell maps ---- */

static bool open_font(kilix_embed *k)
{
    const char *env;
    int px = 14;
    if (k->font_state) return k->font_state == 1;
    env = getenv("PUZZLLM_PANE_FONT_PX");
    if (env && *env) {
        int v = atoi(env);
        if (v >= 6 && v <= 48) px = v;
    }
    k->font_state = kep_system_renderer(&k->font, NULL, px) == 0 ? 1 : -1;
    return k->font_state == 1;
}

bool kilix_embed_cells_active(const kilix_embed *k, int pane)
{
    return k->cells[pane ? 1 : 0].map != NULL;
}

const char *kilix_embed_map_name(const char *line, char *rel, size_t cap)
{
    static const char prefix[] = "rt/embed/";
    const char *name, *p;
    size_t n, digits = 0;
    if (!line || !rel || !cap) return NULL;
    n = strcspn(line, "\r\n");
    if (n >= cap || strncmp(line, prefix, sizeof prefix - 1)) return NULL;
    /* The engine names maps PID-WINDOW-HEX.kepm. No slash and no dot can
     * reach the name, so it stays inside rt/embed. */
    name = line + sizeof prefix - 1;
    for (p = name; p < line + n && (isdigit((unsigned char)*p) || (*p >= 'a' && *p <= 'f') || *p == '-'); p++)
        digits++;
    if (!digits || digits > 48 || !isdigit((unsigned char)*name) || (size_t)(line + n - p) != 5 ||
        strncmp(p, ".kepm", 5))
        return NULL;
    memcpy(rel, line, n);
    rel[n] = 0;
    return rel + sizeof prefix - 1;
}

/* Open kx/rt/embed/NAME without following a link at any step: the sandbox
 * can write every directory under kx. Only a regular file is opened, and a
 * FIFO is refused before open() could block on it. */
static kep_map *open_map(const kilix_embed *k, const char *name)
{
    char path[4096];
    struct stat st;
    kep_map *map = NULL;
    int kx, rt = -1, dir = -1;
    if (snprintf(path, sizeof path, "%s/kx", k->state) >= (int)sizeof path) return NULL;
    kx = open(path, O_RDONLY | O_DIRECTORY | O_NOFOLLOW | O_CLOEXEC);
    if (kx < 0) return NULL;
    rt = openat(kx, "rt", O_RDONLY | O_DIRECTORY | O_NOFOLLOW | O_CLOEXEC);
    if (rt >= 0) dir = openat(rt, "embed", O_RDONLY | O_DIRECTORY | O_NOFOLLOW | O_CLOEXEC);
    if (dir >= 0 && fstatat(dir, name, &st, AT_SYMLINK_NOFOLLOW) == 0 && S_ISREG(st.st_mode) &&
        snprintf(path, sizeof path, "/proc/self/fd/%d/%s", dir, name) < (int)sizeof path)
        map = kep_map_open(path, NULL);
    if (dir >= 0) close(dir);
    if (rt >= 0) close(rt);
    close(kx);
    return map;
}

/* Reread kx/frames/<pane>.embed when it changed. Returns false when the
 * pane has no descriptor (an older engine, or the window is gone). */
static bool read_descriptor(kilix_embed *k, int pane, bool *changed)
{
    kilix_embed_cells *c = &k->cells[pane];
    char path[4096], line[96], rel[64];
    struct stat st;
    ssize_t n;
    int fd;
    *changed = false;
    if (snprintf(path, sizeof path, "%s/kx/frames/%s.embed", k->state, pane_name(pane)) >= (int)sizeof path)
        return false;
    fd = open(path, O_RDONLY | O_NOFOLLOW | O_NONBLOCK | O_CLOEXEC);
    if (fd < 0) return false;
    if (fstat(fd, &st) != 0 || !S_ISREG(st.st_mode) || st.st_size < 1 || st.st_size >= (off_t)sizeof line) {
        close(fd);
        return false;
    }
    if (c->desc_seen && c->desc_ino == st.st_ino && c->desc_bytes == st.st_size &&
        c->desc_mt.tv_sec == st.st_mtim.tv_sec && c->desc_mt.tv_nsec == st.st_mtim.tv_nsec) {
        close(fd);
        return c->rel[0] != 0;
    }
    n = read(fd, line, sizeof line - 1);
    close(fd);
    if (n <= 0) return false;
    line[n] = 0;
    c->desc_seen = true;
    c->desc_ino = st.st_ino;
    c->desc_bytes = st.st_size;
    c->desc_mt = st.st_mtim;
    if (!kilix_embed_map_name(line, rel, sizeof rel)) {
        c->rel[0] = 0;
        return false;
    }
    if (!c->map || strcmp(rel, c->rel)) {
        snprintf(c->rel, sizeof c->rel, "%s", rel);
        *changed = true;
    }
    return true;
}

static uint32_t *pane_pixels(kilix_embed *k, int pane, int **w, int **h)
{
    *w = pane ? &k->shell_w : &k->agent_w;
    *h = pane ? &k->shell_h : &k->agent_h;
    return pane ? k->shell_px : k->agent_px;
}

static void drop_cells(kilix_embed *k, int pane)
{
    int *w, *h;
    uint32_t *px = pane_pixels(k, pane, &w, &h);
    if (!k->cells[pane].map) return;
    cells_close(&k->cells[pane]);
    free(px);
    if (pane) k->shell_px = NULL;
    else k->agent_px = NULL;
    *w = *h = 0;
}

static void fill(uint32_t *px, size_t count, uint32_t color)
{
    for (size_t i = 0; i < count; i++) px[i] = color;
}

static void cells_poll(kilix_embed *k, int pane)
{
    kilix_embed_cells *c = &k->cells[pane];
    struct timespec now;
    bool changed, repaint = false;
    int rc, blink_on, *w, *h, tw = k->resize_w[pane], th = k->resize_h[pane];
    uint32_t *px;
    if (!read_descriptor(k, pane, &changed)) {
        drop_cells(k, pane);
        return;
    }
    /* No map yet: try again, as the map may appear after its name. */
    if (changed || !c->map) {
        char rel[64];
        kep_map *map;
        snprintf(rel, sizeof rel, "%s", c->rel);
        drop_cells(k, pane);
        if (!open_font(k)) {
            snprintf(k->error, sizeof k->error, "No system font for the sandbox panes");
            return;
        }
        map = open_map(k, rel + 9);
        snprintf(c->rel, sizeof c->rel, "%s", rel);   /* drop_cells may have cleared it */
        if (!map) return;
        c->map = map;
        /* A stale screenshot must not replace these pixels later. */
        if (pane) { memset(&k->shell_mt, 0, sizeof k->shell_mt); k->shell_bytes = 0; }
        else { memset(&k->agent_mt, 0, sizeof k->agent_mt); k->agent_bytes = 0; }
    }
    rc = kep_map_read(c->map, &c->grid, 0);
    if (rc == KEP_OK) {
        c->have_grid = true;
        c->fresh = true;
    }
    if (!c->have_grid || tw < 1 || th < 1) return;
    clock_gettime(CLOCK_MONOTONIC, &now);
    blink_on = (int)((now.tv_sec * 1000 + now.tv_nsec / 1000000) / 500 % 2 == 0);
    px = pane_pixels(k, pane, &w, &h);
    if (!px || *w != tw || *h != th) {
        uint32_t *next = realloc(px, (size_t)tw * (size_t)th * sizeof *next);
        if (!next) return;
        px = next;
        if (pane) k->shell_px = px;
        else k->agent_px = px;
        *w = tw;
        *h = th;
        repaint = true;
    }
    if (c->fresh && (c->grid.cols != c->drawn_cols || c->grid.rows != c->drawn_rows)) repaint = true;
    if (repaint) {
        /* Margins and space a shrinking grid leaves are the caller's. */
        fill(px, (size_t)tw * (size_t)th, 0xff000000u | c->grid.default_bg);
        memset(&c->draw, 0, sizeof c->draw);
    }
    if (!repaint && !c->fresh && blink_on == c->blink_on) return;
    if (kep_draw(&c->draw, &k->font, (kep_surface){px, tw, th, tw}, &c->grid, blink_on, NULL, NULL) != 0)
        return;
    c->blink_on = blink_on;
    c->drawn_cols = c->grid.cols;
    c->drawn_rows = c->grid.rows;
    if (c->fresh) {
        /* Later blink-only draws must not repaint this frame's rows again. */
        if (c->clean_rows < c->grid.rows) {
            uint8_t *clean = realloc(c->clean, (size_t)c->grid.rows);
            if (!clean) return;
            c->clean = clean;
            c->clean_rows = c->grid.rows;
        }
        memset(c->clean, 0, (size_t)c->clean_rows);
        c->grid.dirty_rows = c->clean;
        c->fresh = false;
    }
}

void kilix_embed_poll(kilix_embed *k)
{
    char buf[4096];
    if (k->proc.pid <= 0) return;
    while (pty_read(&k->proc, buf, sizeof buf) > 0) {}
    if (pty_poll_exit(&k->proc)) {
        read_error(k);
        if (k->bridge >= 0) close(k->bridge);
        k->bridge = -1;
        return;
    }
    try_connect(k);
    if (k->bridge >= 0) flush_pending(k);
    if (k->bridge >= 0 && !k->resize_sent) {
        char line[96];
        snprintf(line, sizeof line, "resize agent %d %d", k->resize_w[0], k->resize_h[0]);
        kilix_embed_command(k, line);
        snprintf(line, sizeof line, "resize shell %d %d", k->resize_w[1], k->resize_h[1]);
        kilix_embed_command(k, line);
        /* For embedded windows: the grid this game's pane font fits, and
         * that font's cell, so the bridge can size the window and map
         * pointer pixels to cells. An older bridge ignores these lines. */
        if (open_font(k)) {
            for (int pane = 0; pane < 2; pane++) {
                int cols = 0, rows = 0;
                kep_draw_fit(&k->font, k->resize_w[pane], k->resize_h[pane], &cols, &rows);
                snprintf(line, sizeof line, "cells %s %d %d %d %d", pane_name(pane),
                         cols < 2 ? 2 : cols, rows < 1 ? 1 : rows, k->font.cell_width, k->font.cell_height);
                kilix_embed_command(k, line);
            }
        }
        k->resize_sent = true;
    }
    kilix_embed_poll_frames(k);
}

void kilix_embed_poll_frames(kilix_embed *k)
{
    char path[4096];
    for (int pane = 0; pane < 2; pane++) {
        cells_poll(k, pane);
        if (kilix_embed_cells_active(k, pane)) continue;
        if (snprintf(path, sizeof path, "%s/kx/frames/%s.ppm", k->state, pane_name(pane)) >= (int)sizeof path)
            continue;
        if (pane) load_ppm(path, &k->shell_px, &k->shell_w, &k->shell_h, &k->shell_mt, &k->shell_bytes);
        else load_ppm(path, &k->agent_px, &k->agent_w, &k->agent_h, &k->agent_mt, &k->agent_bytes);
    }
}

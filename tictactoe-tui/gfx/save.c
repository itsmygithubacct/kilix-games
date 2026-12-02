/* Settings, statistics and the unfinished match, kept as kilix-state records
 * under $XDG_DATA_HOME/tictactoe-gfx/ (written by the interactive game only). */
#include "gfx.h"
#include "kilix_state.h"

#include <stdio.h>
#include <string.h>

#define SETTINGS_VERSION 1u
#define STATS_VERSION 1u
#define MATCH_VERSION 1u

void settings_default(Settings *s)
{
    memset(s, 0, sizeof *s);
    s->master = 8;
    s->sfx = 8;
    s->music = 5;
    s->anim = ANIM_NORMAL;
    s->particles = FX_FULL;
    s->shake = true;
    s->hints = true;
    s->variant = VAR_CLASSIC;
    s->mode = MODE_CPU;
    s->opponent = OPP_WREN;
    s->opponent2 = OPP_FENNEL;
    s->you = YOU_ALTERNATE;
}

bool settings_valid(const Settings *s)
{
    return s->master >= 0 && s->master <= 10 && s->sfx >= 0 && s->sfx <= 10 &&
           s->music >= 0 && s->music <= 10 && s->anim >= 0 && s->anim < ANIM_COUNT &&
           s->particles >= 0 && s->particles < FX_COUNT &&
           s->variant >= 0 && s->variant < VAR_COUNT &&
           s->mode >= 0 && s->mode < MODE_COUNT &&
           s->opponent >= 0 && s->opponent < OPP_COUNT &&
           s->opponent2 >= 0 && s->opponent2 < OPP_COUNT &&
           s->you >= 0 && s->you < YOU_COUNT;
}

int stats_lanterns(const Stats *st)
{
    int n = 0;
    for (int v = 0; v < VAR_COUNT; v++)
        for (int o = 0; o < OPP_COUNT; o++)
            n += st->win[v][o] > 0;
    return n;
}

/* ---------- packing ---------- */

size_t settings_pack(const Settings *s, uint8_t *out, size_t cap)
{
    if (cap < 13) return 0;
    out[0] = SETTINGS_VERSION;
    out[1] = (uint8_t)s->master;
    out[2] = (uint8_t)s->sfx;
    out[3] = (uint8_t)s->music;
    out[4] = (uint8_t)s->anim;
    out[5] = (uint8_t)s->particles;
    out[6] = s->shake;
    out[7] = s->hints;
    out[8] = (uint8_t)s->variant;
    out[9] = (uint8_t)s->mode;
    out[10] = (uint8_t)s->opponent;
    out[11] = (uint8_t)s->opponent2;
    out[12] = (uint8_t)s->you;
    return 13;
}

bool settings_unpack(Settings *s, const uint8_t *in, size_t n)
{
    if (n != 13 || in[0] != SETTINGS_VERSION || in[6] > 1 || in[7] > 1) return false;
    Settings t;
    t.master = in[1];
    t.sfx = in[2];
    t.music = in[3];
    t.anim = in[4];
    t.particles = in[5];
    t.shake = in[6];
    t.hints = in[7];
    t.variant = in[8];
    t.mode = in[9];
    t.opponent = in[10];
    t.opponent2 = in[11];
    t.you = in[12];
    if (!settings_valid(&t)) return false;
    *s = t;
    return true;
}

static void put16(uint8_t **p, unsigned v)
{
    (*p)[0] = (uint8_t)(v & 0xffu);
    (*p)[1] = (uint8_t)(v >> 8);
    *p += 2;
}

static uint16_t get16(const uint8_t **p)
{
    uint16_t v = (uint16_t)((*p)[0] | (*p)[1] << 8);
    *p += 2;
    return v;
}

#define STATS_BYTES (1 + 2 * (3 * VAR_COUNT * OPP_COUNT + VAR_COUNT + 3))

size_t stats_pack(const Stats *st, uint8_t *out, size_t cap)
{
    if (cap < STATS_BYTES) return 0;
    uint8_t *p = out;
    *p++ = STATS_VERSION;
    for (int v = 0; v < VAR_COUNT; v++)
        for (int o = 0; o < OPP_COUNT; o++) {
            put16(&p, st->win[v][o]);
            put16(&p, st->draw[v][o]);
            put16(&p, st->loss[v][o]);
        }
    for (int v = 0; v < VAR_COUNT; v++) put16(&p, st->hotseat[v]);
    put16(&p, st->watched);
    put16(&p, st->streak);
    put16(&p, st->best_streak);
    return (size_t)(p - out);
}

bool stats_unpack(Stats *st, const uint8_t *in, size_t n)
{
    if (n != STATS_BYTES || in[0] != STATS_VERSION) return false;
    Stats t;
    const uint8_t *p = in + 1;
    for (int v = 0; v < VAR_COUNT; v++)
        for (int o = 0; o < OPP_COUNT; o++) {
            t.win[v][o] = get16(&p);
            t.draw[v][o] = get16(&p);
            t.loss[v][o] = get16(&p);
        }
    for (int v = 0; v < VAR_COUNT; v++) t.hotseat[v] = get16(&p);
    t.watched = get16(&p);
    t.streak = get16(&p);
    t.best_streak = get16(&p);
    if (t.streak > t.best_streak) return false;
    *st = t;
    return true;
}

/* ---------- the store ---------- */

static bool store_open(kilixstate_store *store, const char *file)
{
    kilixstate_options options;
    kilixstate_options_init(&options);
    options.app_id = "tictactoe-gfx";
    options.filename = file;
    options.max_payload = 512u;
    return kilixstate_store_init(store, &options) == KILIXSTATE_OK;
}

static void store_save(const char *file, const uint8_t *data, size_t n)
{
    kilixstate_store store;
    if (!store_open(&store, file)) return;
    kilixstate_result r = kilixstate_save(&store, data, n);
    if (r != KILIXSTATE_OK)
        fprintf(stderr, "tictactoe-gfx: %s not saved: %s\n", file,
                kilixstate_result_name(r));
    kilixstate_store_close(&store);
}

static size_t store_load(const char *file, uint8_t *data, size_t cap)
{
    kilixstate_store store;
    size_t n = 0;
    if (!store_open(&store, file)) return 0;
    if (kilixstate_load(&store, data, cap, &n) != KILIXSTATE_OK) n = 0;
    kilixstate_store_close(&store);
    return n;
}

void save_settings(const Settings *s)
{
    uint8_t buf[32];
    size_t n = settings_pack(s, buf, sizeof buf);
    if (n) store_save("settings.state", buf, n);
}

bool load_settings(Settings *s)
{
    uint8_t buf[32];
    size_t n = store_load("settings.state", buf, sizeof buf);
    return n && settings_unpack(s, buf, n);
}

void save_stats(const Stats *st)
{
    uint8_t buf[STATS_BYTES];
    size_t n = stats_pack(st, buf, sizeof buf);
    if (n) store_save("stats.state", buf, n);
}

bool load_stats(Stats *st)
{
    uint8_t buf[STATS_BYTES + 8];
    size_t n = store_load("stats.state", buf, sizeof buf);
    return n && stats_unpack(st, buf, n);
}

/* The unfinished match: setup, score and the current round's moves. A
 * finished round is not saved; the next launch offers to continue the
 * match from a fresh round instead. */
void save_match(const App *a)
{
    uint8_t buf[128];
    if (!a->match_live || a->mode == MODE_WATCH) {
        clear_match();
        return;
    }
    uint8_t *p = buf;
    *p++ = MATCH_VERSION;
    *p++ = (uint8_t)a->variant;
    *p++ = (uint8_t)a->mode;
    *p++ = (uint8_t)(a->kind[0] + 1);
    *p++ = (uint8_t)(a->kind[1] + 1);
    *p++ = (uint8_t)a->set.you;
    put16(&p, (unsigned)a->score[0]);
    put16(&p, (unsigned)a->score[1]);
    put16(&p, (unsigned)a->draws);
    put16(&p, (unsigned)a->round);
    int moves = a->round_over ? 0 : a->pos.moves;
    *p++ = (uint8_t)moves;
    memcpy(p, a->pos.hist, (size_t)moves);
    p += moves;
    store_save("match.state", buf, (size_t)(p - buf));
}

bool load_match(App *a)
{
    uint8_t buf[128];
    size_t n = store_load("match.state", buf, sizeof buf);
    if (n < 15 || buf[0] != MATCH_VERSION) return false;
    const uint8_t *p = buf + 1;
    int variant = *p++, mode = *p++, k0 = *p++ - 1, k1 = *p++ - 1, you = *p++;
    int s0 = get16(&p), s1 = get16(&p), draws = get16(&p), round = get16(&p);
    int moves = *p++;
    if (variant >= VAR_COUNT || mode >= MODE_WATCH || you >= YOU_COUNT ||
        k0 < -1 || k0 >= OPP_COUNT || k1 < -1 || k1 >= OPP_COUNT ||
        moves > POS_MAX_CELLS || n != 15 + (size_t)moves)
        return false;
    app_restore_match(a, variant, mode, k0, k1, you, s0, s1, draws, round, p, moves);
    return a->match_live;
}

void clear_match(void)
{
    uint8_t zero = 0;
    store_save("match.state", &zero, 1);
}

/* save.c - settings, statistics and the game in progress, in one crash-safe
 * kilix-state file under $XDG_DATA_HOME/kilix-solitaire/ (or
 * $KILIX_SOLITAIRE_DATA when set to an absolute directory). */
#include "app.h"

#include "kilix_state.h"

#include <stdlib.h>
#include <string.h>

#define SAVE_MAGIC "KXSOL\x01\x00"
enum { SAVE_VERSION = 1 };

typedef struct SaveBlob {
    char magic[8];
    uint32_t version;
    uint32_t game_size;
    uint32_t variants;
    Settings set;
    VStats stats[V_COUNT];
    uint8_t has_game;
    uint8_t counted;
    uint8_t pad[2];
    uint32_t elapsed_ms;
    Game g;
} SaveBlob;

void save_defaults(App *a)
{
    memset(&a->set, 0, sizeof a->set);
    a->set.volume = 7;
    a->set.back = 0;
    a->set.table = 0;
    a->set.anim = ANIM_NORMAL;
    a->set.auto_play = 1;
    a->set.four_color = 0;
    a->set.show_timer = 1;
    a->set.last_variant = V_KLONDIKE1;
    memset(a->stats, 0, sizeof a->stats);
}

static bool open_store(kilixstate_store *store)
{
    kilixstate_options o;
    kilixstate_options_init(&o);
    o.app_id = "kilix-solitaire";
    o.filename = "save.dat";
    o.max_payload = 64u * 1024u;
    const char *dir = getenv("KILIX_SOLITAIRE_DATA");
    if (dir && dir[0] == '/') o.base_directory = dir;
    return kilixstate_store_init(store, &o) == KILIXSTATE_OK;
}

static bool saving_enabled(const App *a)
{
    return !a->headless || getenv("KILIX_SOLITAIRE_DATA");
}

bool save_load(App *a)
{
    kilixstate_store store;
    if (!saving_enabled(a) || !open_store(&store)) return false;
    SaveBlob *b = calloc(1, sizeof *b);
    size_t size = 0;
    bool ok = b && kilixstate_load(&store, b, sizeof *b, &size) == KILIXSTATE_OK &&
              size == sizeof *b && memcmp(b->magic, SAVE_MAGIC, 8) == 0 &&
              b->version == SAVE_VERSION && b->game_size == sizeof(Game) &&
              b->variants == V_COUNT;
    kilixstate_store_close(&store);
    if (ok) {
        a->set = b->set;
        if (a->set.volume > 10) a->set.volume = 7;
        if (a->set.back >= BACK_COUNT) a->set.back = 0;
        if (a->set.table >= TABLE_COUNT) a->set.table = 0;
        if (a->set.anim >= ANIM_COUNT) a->set.anim = ANIM_NORMAL;
        if (a->set.last_variant >= V_COUNT) a->set.last_variant = 0;
        memcpy(a->stats, b->stats, sizeof a->stats);
        char why[96];
        if (b->has_game && b->g.variant < V_COUNT && game_check(&b->g, why, sizeof why) &&
            !game_won(&b->g)) {
            a->g = b->g;
            a->counted = b->counted != 0;
            a->elapsed = b->elapsed_ms / 1000.0;
            a->has_saved_game = true;
        }
    }
    free(b);
    return ok;
}

bool save_write(App *a)
{
    kilixstate_store store;
    if (!saving_enabled(a) || !open_store(&store)) return false;
    SaveBlob *b = calloc(1, sizeof *b);
    if (!b) {
        kilixstate_store_close(&store);
        return false;
    }
    memcpy(b->magic, SAVE_MAGIC, 8);
    b->version = SAVE_VERSION;
    b->game_size = sizeof(Game);
    b->variants = V_COUNT;
    b->set = a->set;
    memcpy(b->stats, a->stats, sizeof a->stats);
    if (a->demo) {
        if (a->stash_live && !game_won(&a->stash_g)) {
            b->has_game = 1;
            b->counted = a->stash_counted;
            b->elapsed_ms = (uint32_t)(a->stash_elapsed * 1000.0);
            b->g = a->stash_g;
        }
    } else if (a->game_live && !game_won(&a->g)) {
        b->has_game = 1;
        b->counted = a->counted;
        b->elapsed_ms = (uint32_t)(a->elapsed * 1000.0);
        b->g = a->g;
    }
    bool ok = kilixstate_save(&store, b, sizeof *b) == KILIXSTATE_OK;
    kilixstate_store_close(&store);
    free(b);
    return ok;
}

/*
 * Persistence: the ranch record, the Hall of Embers and settings.
 *
 * Everything lives in $XDG_DATA_HOME/kilix-rancher (falling back to
 * ~/.local/share/kilix-rancher) through the kit's crash-safe state store.
 * KILIX_RANCHER_DATA moves that directory; KILIX_RANCHER_SAVE points the
 * ranch record (only) at an exact file.  A ranch from 0.1.x, kept in
 * ~/.kilix-rancher.save, is read when no new record exists yet and is
 * rewritten in the new place at the next save.
 */
#define _POSIX_C_SOURCE 200809L

#include "kilix.h"
#include "kilix_state.h"

#include <stdlib.h>
#include <string.h>

#define APP_ID "kilix-rancher"
#define RANCH_FILE "ranch.save"
#define HALL_FILE "hall.dat"
#define SETTINGS_FILE "settings.dat"
#define SAVE_MONEY_MAX 99999999
#define SAVE_WEEKS_MAX 10000000

/* ---- format 0.1.x (version 2 and 3), read-only ------------------------- */
typedef struct {
    uint32_t version;
    uint32_t checksum;
    uint32_t rng;
    int32_t total_weeks;
    int32_t money;
    char name[24];
    int32_t stats[STAT_COUNT];
    int32_t fatigue;
    int32_t stress;
    int32_t bond;
    int32_t form;
    int32_t age_weeks;
    int32_t rank;
    int32_t rank_wins;
    int32_t total_wins;
    int32_t total_losses;
    uint32_t personality_seed;
    uint32_t sound_on;
    uint32_t reserved[4];
} SaveV3;

static const unsigned char MAGIC_V3[8] = {'K','I','L','I','X','S','V','2'};

/* ---- format 1.x (version 4) -------------------------------------------- */
typedef struct {
    uint32_t version;
    uint32_t checksum;
    uint32_t rng;
    int32_t total_weeks;
    int32_t money;
    int32_t bank;
    int32_t rent_paid_weeks;
    int32_t difficulty;
    uint32_t moves_known;
    uint32_t beaten;
    int32_t drill_xp[DRILL_COUNT];
    int32_t trophies[SEASON_COUNT];
    int32_t last_happening_week;
    uint32_t flags;
    char name[24];
    int32_t stats[STAT_COUNT];
    int32_t fatigue;
    int32_t stress;
    int32_t bond;
    int32_t form;
    int32_t hunger;
    int32_t age_weeks;
    int32_t lifespan;
    int32_t vigor;
    int32_t rank;
    int32_t rank_wins;
    int32_t total_wins;
    int32_t total_losses;
    int32_t cups_won;
    int32_t generation;
    uint32_t personality_seed;
    uint32_t reserved[8];
} SaveV4;

static const unsigned char MAGIC_V4[8] = {'K','I','L','I','X','S','V','4'};
#define SAVE_V4 4u
#define FLAG_SOUND 1u
#define FLAG_CHAMPION 2u

#define RANCH_PAYLOAD_MAX (8 + sizeof(SaveV4))

static uint32_t hash_bytes(const void *data, size_t size)
{
    const unsigned char *bytes = (const unsigned char *)data;
    uint32_t hash = 2166136261u;
    for (size_t i = 0; i < size; ++i) {
        hash ^= bytes[i];
        hash *= 16777619u;
    }
    return hash;
}

static bool open_store(kilixstate_store *store, const char *filename,
                       const char *absolute, size_t max_payload,
                       kilixstate_format format)
{
    kilixstate_options options;
    kilixstate_options_init(&options);
    options.max_payload = max_payload;
    options.format = format;
    if (absolute && absolute[0]) {
        options.absolute_path = absolute;
    } else {
        options.app_id = APP_ID;
        options.filename = filename;
        if (G.data_dir[0])
            options.base_directory = G.data_dir;
    }
    return kilixstate_store_init(store, &options) == KILIXSTATE_OK;
}

static bool open_ranch(kilixstate_store *store)
{
    return open_store(store, RANCH_FILE, G.save_override ? G.save_path : NULL,
                      RANCH_PAYLOAD_MAX, KILIXSTATE_FORMAT_RAW);
}

static bool legacy_path(char *out, size_t size)
{
    const char *home = getenv("HOME");
    if (G.save_override || G.data_dir[0] || !home || !home[0])
        return false;
    snprintf(out, size, "%s/.kilix-rancher.save", home);
    return out[0] == '/';
}

static bool store_has(kilixstate_store *store)
{
    size_t required = 0u;
    kilixstate_result result = kilixstate_load(store, NULL, 0u, &required);
    return result != KILIXSTATE_NOT_FOUND;
}

void save_paths_init(bool fresh)
{
    const char *data = getenv("KILIX_RANCHER_DATA");
    const char *save = getenv("KILIX_RANCHER_SAVE");
    G.data_dir[0] = '\0';
    G.save_path[0] = '\0';
    G.save_override = false;
    if (data && data[0] == '/')
        snprintf(G.data_dir, sizeof G.data_dir, "%s", data);
    if (save && save[0]) {
        snprintf(G.save_path, sizeof G.save_path, "%s", save);
        G.save_override = true;
    }
    G.save_exists = fresh ? false : game_save_exists();
}

bool game_save_exists(void)
{
    kilixstate_store store;
    bool found = false;
    if (open_ranch(&store)) {
        found = store_has(&store);
        kilixstate_store_close(&store);
    }
    if (!found) {
        char path[600];
        if (legacy_path(path, sizeof path)) {
            if (open_store(&store, NULL, path, RANCH_PAYLOAD_MAX,
                           KILIXSTATE_FORMAT_RAW)) {
                found = store_has(&store);
                kilixstate_store_close(&store);
            }
        }
    }
    return found;
}

static void fill_v4(SaveV4 *save)
{
    memset(save, 0, sizeof *save);
    save->version = SAVE_V4;
    save->rng = G.rng ? G.rng : 0x6d2b79f5u;
    save->total_weeks = G.total_weeks;
    save->money = G.money;
    save->bank = G.bank;
    save->rent_paid_weeks = G.rent_paid_weeks;
    save->difficulty = G.difficulty;
    save->moves_known = G.moves_known;
    save->beaten = G.beaten;
    for (int i = 0; i < DRILL_COUNT; i++) save->drill_xp[i] = G.drill_xp[i];
    for (int i = 0; i < SEASON_COUNT; i++) save->trophies[i] = G.trophies[i];
    save->last_happening_week = G.last_happening_week;
    save->flags = (G.sound_on ? FLAG_SOUND : 0u) |
                  (G.champion_seen ? FLAG_CHAMPION : 0u);
    memcpy(save->name, G.kilix.name, sizeof save->name);
    save->name[sizeof save->name - 1] = '\0';
    {
        size_t n = strlen(save->name);
        memset(save->name + n, 0, sizeof save->name - n);
    }
    for (int i = 0; i < STAT_COUNT; i++) save->stats[i] = G.kilix.stats.value[i];
    save->fatigue = G.kilix.fatigue;
    save->stress = G.kilix.stress;
    save->bond = G.kilix.bond;
    save->form = G.kilix.form;
    save->hunger = G.kilix.hunger;
    save->age_weeks = G.kilix.age_weeks;
    save->lifespan = G.kilix.lifespan;
    save->vigor = G.kilix.vigor;
    save->rank = G.kilix.rank;
    save->rank_wins = G.kilix.rank_wins;
    save->total_wins = G.kilix.total_wins;
    save->total_losses = G.kilix.total_losses;
    save->cups_won = G.kilix.cups_won;
    save->generation = G.kilix.generation;
    save->personality_seed = G.kilix.personality_seed;
    save->checksum = 0;
    save->checksum = hash_bytes(save, sizeof *save);
}

uint32_t persistent_digest(void)
{
    SaveV4 save;
    fill_v4(&save);
    return save.checksum;
}

static bool in_range(int32_t value, int32_t low, int32_t high)
{
    return value >= low && value <= high;
}

static bool canonical_name(const char *name)
{
    size_t n = 0;
    while (n < 24 && name[n] != '\0') {
        unsigned char c = (unsigned char)name[n];
        if (c < 0x20 || c > 0x7e)
            return false;
        ++n;
    }
    if (n == 0 || n >= 24)
        return false;
    for (size_t j = n; j < 24; ++j)
        if (name[j] != '\0')
            return false;
    return true;
}

static bool valid_v4(const SaveV4 *save)
{
    SaveV4 copy = *save;
    uint32_t expected = copy.checksum;
    copy.checksum = 0;
    if (save->version != SAVE_V4 || expected != hash_bytes(&copy, sizeof copy))
        return false;
    if (save->rng == 0 || !in_range(save->total_weeks, 0, SAVE_WEEKS_MAX)
        || !in_range(save->money, 0, SAVE_MONEY_MAX)
        || !in_range(save->bank, 0, SAVE_MONEY_MAX)
        || !in_range(save->rent_paid_weeks, 0, SAVE_WEEKS_MAX + 64)
        || !in_range(save->difficulty, 0, DIFF_COUNT - 1)
        || (save->moves_known & 1u) == 0
        || save->moves_known >= (1u << MOVE_COUNT)
        || save->beaten >= (1u << OPPONENT_COUNT)
        || !canonical_name(save->name))
        return false;
    for (int i = 0; i < DRILL_COUNT; i++)
        if (!in_range(save->drill_xp[i], 0, 100000)) return false;
    for (int i = 0; i < SEASON_COUNT; i++)
        if (!in_range(save->trophies[i], 0, RANK_COUNT)) return false;
    for (int i = 0; i < STAT_COUNT; i++)
        if (!in_range(save->stats[i], 1, 999)) return false;
    if (!in_range(save->fatigue, 0, 100) || !in_range(save->stress, 0, 100)
        || !in_range(save->bond, 0, 100) || !in_range(save->form, 0, 100)
        || !in_range(save->hunger, 0, 100)
        || !in_range(save->age_weeks, 0, SAVE_WEEKS_MAX)
        || !in_range(save->lifespan, 1, SAVE_WEEKS_MAX)
        || !in_range(save->vigor, 0, 1000)
        || !in_range(save->rank, 0, RANK_COUNT - 1)
        || !in_range(save->rank_wins, 0, SAVE_WEEKS_MAX)
        || !in_range(save->total_wins, 0, SAVE_WEEKS_MAX)
        || !in_range(save->total_losses, 0, SAVE_WEEKS_MAX)
        || !in_range(save->cups_won, 0, SAVE_WEEKS_MAX)
        || !in_range(save->generation, 1, 100000)
        || save->personality_seed == 0)
        return false;
    return true;
}

static bool valid_v3(const SaveV3 *save)
{
    SaveV3 copy = *save;
    uint32_t expected = copy.checksum;
    copy.checksum = 0;
    if ((save->version != 3u && save->version != 2u)
        || expected != hash_bytes(&copy, sizeof copy))
        return false;
    if (save->rng == 0 || !in_range(save->total_weeks, 0, SAVE_WEEKS_MAX)
        || !in_range(save->money, 0, SAVE_MONEY_MAX)
        || !canonical_name(save->name))
        return false;
    if (save->version == 2u) {
        for (int i = 0; i < 4; ++i)
            if (save->reserved[i] != 0u) return false;
    } else if (save->reserved[0] > 100 || (save->reserved[1] & 1u) == 0
               || save->reserved[1] >= 16u
               || (int32_t)save->reserved[2] < 0
               || (int32_t)save->reserved[2] > SAVE_WEEKS_MAX + MONTH_WEEKS
               || (int32_t)save->reserved[3] < 0
               || (int32_t)save->reserved[3] > SAVE_MONEY_MAX) {
        return false;
    }
    for (int i = 0; i < STAT_COUNT; ++i)
        if (!in_range(save->stats[i], 1, 999)) return false;
    if (!in_range(save->fatigue, 0, 100) || !in_range(save->stress, 0, 100)
        || !in_range(save->bond, 0, 100) || !in_range(save->form, 0, 100)
        || save->age_weeks != save->total_weeks
        || !in_range(save->rank, 0, RANK_COUNT - 1)
        || save->personality_seed == 0 || save->sound_on > 1u)
        return false;
    return true;
}

/* Build the loaded state into a scratch copy so a bad record never
 * half-mutates the live ranch. */
static void loaded_base(GameState *loaded)
{
    memset(loaded, 0, sizeof *loaded);
    loaded->W = G.W;
    loaded->H = G.H;
    loaded->headless = G.headless;
    loaded->screen = SCREEN_RANCH;
    loaded->previous_screen = SCREEN_TITLE;
    loaded->settings = G.settings;
    loaded->hall = G.hall;
    loaded->save_exists = true;
    loaded->battle.opponent = -1;
    loaded->last_hall_rank = -1;
    loaded->mouse_x = loaded->mouse_y = -1;
    memcpy(loaded->save_path, G.save_path, sizeof loaded->save_path);
    memcpy(loaded->data_dir, G.data_dir, sizeof loaded->data_dir);
    loaded->save_override = G.save_override;
}

static void apply_v4(GameState *loaded, const SaveV4 *save)
{
    loaded->rng = save->rng;
    loaded->total_weeks = save->total_weeks;
    loaded->money = save->money;
    loaded->bank = save->bank;
    loaded->rent_paid_weeks = save->rent_paid_weeks;
    loaded->difficulty = save->difficulty;
    loaded->moves_known = save->moves_known;
    loaded->beaten = save->beaten;
    for (int i = 0; i < DRILL_COUNT; i++) loaded->drill_xp[i] = save->drill_xp[i];
    for (int i = 0; i < SEASON_COUNT; i++) loaded->trophies[i] = save->trophies[i];
    loaded->last_happening_week = save->last_happening_week;
    loaded->sound_on = (save->flags & FLAG_SOUND) != 0;
    loaded->champion_seen = (save->flags & FLAG_CHAMPION) != 0;
    Monster *k = &loaded->kilix;
    memcpy(k->name, save->name, sizeof k->name);
    k->name[sizeof k->name - 1] = '\0';
    for (int i = 0; i < STAT_COUNT; i++) k->stats.value[i] = save->stats[i];
    k->fatigue = save->fatigue;
    k->stress = save->stress;
    k->bond = save->bond;
    k->form = save->form;
    k->hunger = save->hunger;
    k->age_weeks = save->age_weeks;
    k->lifespan = save->lifespan;
    k->vigor = save->vigor;
    k->rank = save->rank;
    k->rank_wins = save->rank_wins;
    k->total_wins = save->total_wins;
    k->total_losses = save->total_losses;
    k->cups_won = save->cups_won;
    k->generation = save->generation;
    k->personality_seed = save->personality_seed;
}

/* A 0.1.x ranch: the leagues had one rival each, so every rival of a
 * cleared league counts as beaten; the new systems start at their defaults
 * with a lifespan that leaves the veteran at least two more years. */
static void apply_v3(GameState *loaded, const SaveV3 *save)
{
    loaded->rng = save->rng;
    loaded->total_weeks = save->total_weeks;
    loaded->money = save->money;
    loaded->sound_on = save->sound_on != 0;
    loaded->difficulty = DIFF_STANDARD;
    Monster *k = &loaded->kilix;
    memcpy(k->name, save->name, sizeof k->name);
    k->name[sizeof k->name - 1] = '\0';
    for (int i = 0; i < STAT_COUNT; i++) k->stats.value[i] = save->stats[i];
    k->fatigue = save->fatigue;
    k->stress = save->stress;
    k->bond = save->bond;
    k->form = save->form;
    k->age_weeks = save->age_weeks;
    k->rank = save->rank;
    k->rank_wins = 0;
    k->total_wins = save->total_wins;
    k->total_losses = save->total_losses;
    k->generation = 1;
    k->personality_seed = save->personality_seed;
    k->lifespan = save->age_weeks + 2 * WEEKS_PER_YEAR;
    if (k->lifespan < 168) k->lifespan = 168;
    for (int r = 0; r < save->rank && r < RANK_COUNT; r++)
        for (int s = 0; s < RIVALS_PER_LEAGUE; s++)
            loaded->beaten |= 1u << rival_index(r, s);
    loaded->champion_seen = save->rank >= RANK_COUNT - 1;
    if (save->version == 2u) {
        k->hunger = 20;
        loaded->moves_known = 1u;
        loaded->bank = 0;
        loaded->rent_paid_weeks =
            (save->total_weeks / MONTH_WEEKS + 1) * MONTH_WEEKS;
    } else {
        k->hunger = (int)save->reserved[0];
        loaded->moves_known = save->reserved[1] | 1u;
        loaded->rent_paid_weeks = (int)save->reserved[2];
        loaded->bank = (int)save->reserved[3];
    }
}

bool game_save(void)
{
    SaveV4 save;
    unsigned char payload[8 + sizeof save];
    kilixstate_store store;
    bool ok;

    if (G.demo_active || !G.kilix.name[0])
        return false;
    /* Headless runs (tests) only ever write inside an explicit directory. */
    if (G.headless && !G.data_dir[0] && !G.save_override)
        return false;
    normalize_game();
    fill_v4(&save);
    memcpy(payload, MAGIC_V4, 8);
    memcpy(payload + 8, &save, sizeof save);
    if (!open_ranch(&store)) {
        G.save_failed = true;
        return false;
    }
    ok = kilixstate_save(&store, payload, sizeof payload) == KILIXSTATE_OK;
    kilixstate_store_close(&store);
    G.save_failed = !ok;
    if (ok) {
        G.save_exists = true;
        G.autosave_flash = 1.2f;
    }
    return ok;
}

static bool load_payload(kilixstate_store *store, unsigned char *payload,
                         size_t capacity, size_t *size)
{
    *size = 0;
    return kilixstate_load(store, payload, capacity, size) == KILIXSTATE_OK;
}

static bool parse_ranch(const unsigned char *payload, size_t size,
                        GameState *loaded)
{
    if (size == 8 + sizeof(SaveV4) && memcmp(payload, MAGIC_V4, 8) == 0) {
        SaveV4 save;
        memcpy(&save, payload + 8, sizeof save);
        if (!valid_v4(&save))
            return false;
        apply_v4(loaded, &save);
        return true;
    }
    if (size == 8 + sizeof(SaveV3) && memcmp(payload, MAGIC_V3, 8) == 0) {
        SaveV3 save;
        memcpy(&save, payload + 8, sizeof save);
        if (!valid_v3(&save))
            return false;
        apply_v3(loaded, &save);
        return true;
    }
    return false;
}

bool game_load(void)
{
    unsigned char payload[RANCH_PAYLOAD_MAX];
    size_t size = 0;
    kilixstate_store store;
    bool have = false;
    GameState *loaded = malloc(sizeof *loaded);

    if (!loaded)
        return false;
    if (open_ranch(&store)) {
        have = load_payload(&store, payload, sizeof payload, &size);
        kilixstate_store_close(&store);
    }
    if (!have) {
        char path[600];
        if (legacy_path(path, sizeof path) &&
            open_store(&store, NULL, path, RANCH_PAYLOAD_MAX,
                       KILIXSTATE_FORMAT_RAW)) {
            have = load_payload(&store, payload, sizeof payload, &size);
            kilixstate_store_close(&store);
        }
    }
    loaded_base(loaded);
    if (!have || !parse_ranch(payload, size, loaded)) {
        free(loaded);
        return false;
    }
    G = *loaded;
    free(loaded);
    normalize_game();
    sound_set_volume(G.sound_on ? G.settings.volume : 0);
    return true;
}

bool game_delete_save(void)
{
    kilixstate_store store;
    kilixstate_result result;

    if (!open_ranch(&store))
        return false;
    result = kilixstate_remove(&store);
    kilixstate_store_close(&store);
    if (result != KILIXSTATE_OK && result != KILIXSTATE_NOT_FOUND)
        return false;
    char path[600];
    if (legacy_path(path, sizeof path) &&
        open_store(&store, NULL, path, RANCH_PAYLOAD_MAX,
                   KILIXSTATE_FORMAT_RAW)) {
        (void)kilixstate_remove(&store);
        kilixstate_store_close(&store);
    }
    G.save_exists = false;
    return true;
}

/* ---- settings ---------------------------------------------------------- */

typedef struct {
    char magic[8];
    int32_t volume;
    int32_t shake;
    int32_t flashes;
    int32_t hints;
    int32_t difficulty;
    int32_t reserved[3];
} SettingsRecord;

static const char SETTINGS_MAGIC[8] = {'K','X','S','E','T','0','0','1'};

bool settings_load(void)
{
    kilixstate_store store;
    SettingsRecord record;
    size_t size = 0;
    bool ok = false;

    if (!open_store(&store, SETTINGS_FILE, NULL, sizeof record,
                    KILIXSTATE_FORMAT_CRC32))
        return false;
    if (kilixstate_load(&store, &record, sizeof record, &size) == KILIXSTATE_OK
        && size == sizeof record
        && memcmp(record.magic, SETTINGS_MAGIC, 8) == 0
        && in_range(record.volume, 0, 10)
        && in_range(record.shake, 0, 1) && in_range(record.flashes, 0, 1)
        && in_range(record.hints, 0, 1)
        && in_range(record.difficulty, 0, DIFF_COUNT - 1)) {
        G.settings.volume = record.volume;
        G.settings.shake = record.shake != 0;
        G.settings.flashes = record.flashes != 0;
        G.settings.hints = record.hints != 0;
        G.settings.difficulty = record.difficulty;
        ok = true;
    }
    kilixstate_store_close(&store);
    return ok;
}

bool settings_save(void)
{
    kilixstate_store store;
    SettingsRecord record;
    bool ok;

    if (G.headless && !G.data_dir[0])
        return false;
    memset(&record, 0, sizeof record);
    memcpy(record.magic, SETTINGS_MAGIC, 8);
    record.volume = clampi(G.settings.volume, 0, 10);
    record.shake = G.settings.shake;
    record.flashes = G.settings.flashes;
    record.hints = G.settings.hints;
    record.difficulty = clampi(G.settings.difficulty, 0, DIFF_COUNT - 1);
    if (!open_store(&store, SETTINGS_FILE, NULL, sizeof record,
                    KILIXSTATE_FORMAT_CRC32))
        return false;
    ok = kilixstate_save(&store, &record, sizeof record) == KILIXSTATE_OK;
    kilixstate_store_close(&store);
    return ok;
}

/* ---- Hall of Embers ---------------------------------------------------- */

typedef struct {
    char name[24];
    int32_t generation, weeks, rank, wins, losses, cups, rating, score;
    int32_t difficulty, cause;
} HallRecordEntry;

typedef struct {
    char magic[8];
    int32_t count;
    HallRecordEntry entries[HALL_SIZE];
} HallRecord;

static const char HALL_MAGIC[8] = {'K','X','H','A','L','L','0','1'};

bool hall_load(void)
{
    kilixstate_store store;
    HallRecord *record = calloc(1, sizeof *record);
    size_t size = 0;
    bool ok = false;

    if (!record)
        return false;
    if (!open_store(&store, HALL_FILE, NULL, sizeof *record,
                    KILIXSTATE_FORMAT_CRC32)) {
        free(record);
        return false;
    }
    if (kilixstate_load(&store, record, sizeof *record, &size) == KILIXSTATE_OK
        && size == sizeof *record
        && memcmp(record->magic, HALL_MAGIC, 8) == 0
        && in_range(record->count, 0, HALL_SIZE)) {
        Hall hall;
        memset(&hall, 0, sizeof hall);
        ok = true;
        for (int i = 0; i < record->count && ok; i++) {
            const HallRecordEntry *in = &record->entries[i];
            HallEntry *out = &hall.entries[i];
            if (!canonical_name(in->name) || !in_range(in->rank, 0, RANK_COUNT - 1)
                || !in_range(in->difficulty, 0, DIFF_COUNT - 1)
                || !in_range(in->cause, 0, 1) || in->score < 0) {
                ok = false;
                break;
            }
            memcpy(out->name, in->name, sizeof out->name);
            out->generation = in->generation;
            out->weeks = in->weeks;
            out->rank = in->rank;
            out->wins = in->wins;
            out->losses = in->losses;
            out->cups = in->cups;
            out->rating = in->rating;
            out->score = in->score;
            out->difficulty = in->difficulty;
            out->cause = in->cause;
        }
        if (ok) {
            hall.count = record->count;
            G.hall = hall;
        }
    }
    kilixstate_store_close(&store);
    free(record);
    return ok;
}

bool hall_save(void)
{
    kilixstate_store store;
    HallRecord *record;
    bool ok;

    if (G.demo_active || (G.headless && !G.data_dir[0]))
        return false;
    record = calloc(1, sizeof *record);
    if (!record)
        return false;
    memcpy(record->magic, HALL_MAGIC, 8);
    record->count = clampi(G.hall.count, 0, HALL_SIZE);
    for (int i = 0; i < record->count; i++) {
        const HallEntry *in = &G.hall.entries[i];
        HallRecordEntry *out = &record->entries[i];
        memcpy(out->name, in->name, sizeof out->name);
        out->name[sizeof out->name - 1] = '\0';
        {
            size_t n = strlen(out->name);
            memset(out->name + n, 0, sizeof out->name - n);
        }
        out->generation = in->generation;
        out->weeks = in->weeks;
        out->rank = in->rank;
        out->wins = in->wins;
        out->losses = in->losses;
        out->cups = in->cups;
        out->rating = in->rating;
        out->score = in->score;
        out->difficulty = in->difficulty;
        out->cause = in->cause;
    }
    if (!open_store(&store, HALL_FILE, NULL, sizeof *record,
                    KILIXSTATE_FORMAT_CRC32)) {
        free(record);
        return false;
    }
    ok = kilixstate_save(&store, record, sizeof *record) == KILIXSTATE_OK;
    kilixstate_store_close(&store);
    free(record);
    return ok;
}

/* Self-test fixture: write the current ranch in the 0.1.x layout (version 2
 * or 3) so the migration path is exercised end to end. */
bool save_write_legacy_fixture(unsigned version)
{
    SaveV3 save;
    unsigned char payload[8 + sizeof save];
    kilixstate_store store;

    memset(&save, 0, sizeof save);
    save.version = version;
    save.rng = G.rng ? G.rng : 1u;
    save.total_weeks = G.total_weeks;
    save.money = G.money;
    memcpy(save.name, G.kilix.name, sizeof save.name);
    save.name[sizeof save.name - 1] = '\0';
    {
        size_t n = strlen(save.name);
        memset(save.name + n, 0, sizeof save.name - n);
    }
    for (int i = 0; i < STAT_COUNT; i++) save.stats[i] = G.kilix.stats.value[i];
    save.fatigue = G.kilix.fatigue;
    save.stress = G.kilix.stress;
    save.bond = G.kilix.bond;
    save.form = G.kilix.form;
    save.age_weeks = G.kilix.age_weeks;
    save.rank = G.kilix.rank;
    save.rank_wins = G.kilix.rank_wins;
    save.total_wins = G.kilix.total_wins;
    save.total_losses = G.kilix.total_losses;
    save.personality_seed = G.kilix.personality_seed;
    save.sound_on = G.sound_on ? 1u : 0u;
    if (version >= 3u) {
        save.reserved[0] = (uint32_t)G.kilix.hunger;
        save.reserved[1] = G.moves_known;
        save.reserved[2] = (uint32_t)G.rent_paid_weeks;
        save.reserved[3] = (uint32_t)G.bank;
    }
    save.checksum = 0;
    save.checksum = hash_bytes(&save, sizeof save);
    memcpy(payload, MAGIC_V3, 8);
    memcpy(payload + 8, &save, sizeof save);
    if (!open_ranch(&store))
        return false;
    bool ok = kilixstate_save(&store, payload, sizeof payload) == KILIXSTATE_OK;
    kilixstate_store_close(&store);
    return ok;
}

/* save.c - kilix-state persistence. Contract: src/save.h. */
#include "save.h"

#include "kilix_state.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>

enum {
    SETTINGS_VERSION = 1,
    SETTINGS_SIZE = 8,
    PROGRESS_VERSION = 1,
    PROGRESS_CAPACITY = 512
};

/* ---- defaults ---- */

void settings_defaults(Settings *s)
{
    memset(s, 0, sizeof *s);
    s->master = 8;
    s->sfx = 8;
    s->music = 5;
    s->shake = true;
    s->show_timer = true;
    s->attract = true;
    s->quick_size = 5;
    s->quick_wiring = QUICK_PLUS;
    s->quick_difficulty = DIFF_NORMAL;
}

void progress_defaults(Progress *p)
{
    memset(p, 0, sizeof *p);
}

/* ---- byte layout helpers ---- */

typedef struct Writer {
    uint8_t *out;
    size_t size;
    size_t at;
    bool ok;
} Writer;

typedef struct Reader {
    const uint8_t *in;
    size_t size;
    size_t at;
    bool ok;
} Reader;

static void put8(Writer *w, unsigned v)
{
    if (w->at + 1u > w->size) {
        w->ok = false;
        return;
    }
    w->out[w->at++] = (uint8_t)v;
}

static void put16(Writer *w, unsigned v)
{
    put8(w, v & 0xffu);
    put8(w, (v >> 8) & 0xffu);
}

static void put32(Writer *w, uint32_t v)
{
    put16(w, v & 0xffffu);
    put16(w, (v >> 16) & 0xffffu);
}

static unsigned get8(Reader *r)
{
    if (r->at + 1u > r->size) {
        r->ok = false;
        return 0u;
    }
    return r->in[r->at++];
}

static unsigned get16(Reader *r)
{
    unsigned lo = get8(r);
    return lo | (get8(r) << 8);
}

static uint32_t get32(Reader *r)
{
    uint32_t lo = get16(r);
    return lo | ((uint32_t)get16(r) << 16);
}

/* ---- settings ---- */

size_t settings_encode(const Settings *s, uint8_t *out, size_t size)
{
    Writer w = {out, size, 0u, true};
    unsigned flags = (s->muted ? 1u : 0u) | (s->reduced_motion ? 2u : 0u) |
                     (s->shake ? 4u : 0u) | (s->show_timer ? 8u : 0u) |
                     (s->attract ? 16u : 0u);
    put8(&w, SETTINGS_VERSION);
    put8(&w, s->master);
    put8(&w, s->sfx);
    put8(&w, s->music);
    put8(&w, flags);
    put8(&w, s->quick_size);
    put8(&w, s->quick_wiring);
    put8(&w, s->quick_difficulty);
    return w.ok ? w.at : 0u;
}

bool settings_decode(Settings *s, const uint8_t *in, size_t size)
{
    Reader r = {in, size, 0u, true};
    Settings v;
    unsigned flags;
    if (size != SETTINGS_SIZE || get8(&r) != SETTINGS_VERSION) return false;
    memset(&v, 0, sizeof v);
    v.master = (uint8_t)get8(&r);
    v.sfx = (uint8_t)get8(&r);
    v.music = (uint8_t)get8(&r);
    flags = get8(&r);
    v.quick_size = (uint8_t)get8(&r);
    v.quick_wiring = (uint8_t)get8(&r);
    v.quick_difficulty = (uint8_t)get8(&r);
    if (!r.ok || v.master > VOLUME_STEPS || v.sfx > VOLUME_STEPS ||
        v.music > VOLUME_STEPS || flags > 31u || v.quick_size < 3 ||
        v.quick_size > 7 || v.quick_wiring >= QUICK_WIRING_COUNT ||
        v.quick_difficulty >= DIFF_COUNT)
        return false;
    v.muted = (flags & 1u) != 0u;
    v.reduced_motion = (flags & 2u) != 0u;
    v.shake = (flags & 4u) != 0u;
    v.show_timer = (flags & 8u) != 0u;
    v.attract = (flags & 16u) != 0u;
    *s = v;
    return true;
}

/* ---- progress ---- */

size_t progress_encode(const Progress *p, uint8_t *out, size_t size)
{
    Writer w = {out, size, 0u, true};
    put8(&w, PROGRESS_VERSION);
    put8(&w, LEVEL_COUNT);
    for (int i = 0; i < LEVEL_COUNT; i++) put8(&w, p->stars[i]);
    for (int i = 0; i < LEVEL_COUNT; i++) put16(&w, p->best_moves[i]);
    for (int s = 0; s < 5; s++)
        for (int k = 0; k < QUICK_WIRING_COUNT; k++)
            put16(&w, p->quick_best[s][k]);
    put32(&w, p->solved_total);
    put32(&w, p->presses_total);
    put32(&w, p->perfect_total);
    put32(&w, p->hints_total);
    put32(&w, p->play_seconds);
    put32(&w, p->daily_last);
    put16(&w, p->daily_best_moves);
    put16(&w, p->daily_streak);
    put16(&w, p->daily_best_streak);
    put32(&w, p->rush_runs);
    for (int i = 0; i < RUSH_TABLE; i++) {
        put32(&w, p->rush[i].score);
        put16(&w, p->rush[i].solved);
        put32(&w, p->rush[i].date);
    }
    return w.ok ? w.at : 0u;
}

bool progress_decode(Progress *p, const uint8_t *in, size_t size)
{
    Reader r = {in, size, 0u, true};
    Progress v;
    if (get8(&r) != PROGRESS_VERSION || get8(&r) != LEVEL_COUNT) return false;
    progress_defaults(&v);
    for (int i = 0; i < LEVEL_COUNT; i++) {
        v.stars[i] = (uint8_t)get8(&r);
        if (v.stars[i] > 3u) return false;
    }
    for (int i = 0; i < LEVEL_COUNT; i++)
        v.best_moves[i] = (uint16_t)get16(&r);
    for (int s = 0; s < 5; s++)
        for (int k = 0; k < QUICK_WIRING_COUNT; k++)
            v.quick_best[s][k] = (uint16_t)get16(&r);
    v.solved_total = get32(&r);
    v.presses_total = get32(&r);
    v.perfect_total = get32(&r);
    v.hints_total = get32(&r);
    v.play_seconds = get32(&r);
    v.daily_last = get32(&r);
    v.daily_best_moves = (uint16_t)get16(&r);
    v.daily_streak = (uint16_t)get16(&r);
    v.daily_best_streak = (uint16_t)get16(&r);
    v.rush_runs = get32(&r);
    for (int i = 0; i < RUSH_TABLE; i++) {
        v.rush[i].score = get32(&r);
        v.rush[i].solved = (uint16_t)get16(&r);
        v.rush[i].date = get32(&r);
    }
    if (!r.ok || r.at != size) return false;
    *p = v;
    return true;
}

/* ---- storage ---- */

static bool open_store(kilixstate_store *store, const char *directory,
                       const char *filename)
{
    kilixstate_options options;
    const char *env = getenv("KILIX_LIGHTS_DATA_DIR");
    kilixstate_options_init(&options);
    options.app_id = "kilix-lights";
    options.filename = filename;
    options.max_payload = PROGRESS_CAPACITY;
    if (directory == NULL && env != NULL && env[0] == '/') directory = env;
    if (directory != NULL) options.base_directory = directory;
    return kilixstate_store_init(store, &options) == KILIXSTATE_OK;
}

static SaveLoad load_bytes(const char *directory, const char *filename,
                           uint8_t *payload, size_t capacity, size_t *size)
{
    kilixstate_store store;
    kilixstate_result result;
    if (!open_store(&store, directory, filename)) return SAVE_UNREADABLE;
    result = kilixstate_load(&store, payload, capacity, size);
    kilixstate_store_close(&store);
    if (result == KILIXSTATE_NOT_FOUND) return SAVE_MISSING;
    return result == KILIXSTATE_OK ? SAVE_LOADED : SAVE_UNREADABLE;
}

static bool store_bytes(const char *directory, const char *filename,
                        const uint8_t *payload, size_t size)
{
    kilixstate_store store;
    kilixstate_result result;
    if (size == 0u || !open_store(&store, directory, filename)) return false;
    result = kilixstate_save(&store, payload, size);
    kilixstate_store_close(&store);
    return result == KILIXSTATE_OK;
}

SaveLoad save_load_settings(Settings *settings, const char *directory)
{
    uint8_t payload[PROGRESS_CAPACITY];
    size_t size = 0u;
    SaveLoad status;
    settings_defaults(settings);
    status = load_bytes(directory, "settings.state", payload, sizeof payload,
                        &size);
    if (status == SAVE_LOADED && !settings_decode(settings, payload, size)) {
        settings_defaults(settings);
        status = SAVE_UNREADABLE;
    }
    return status;
}

bool save_store_settings(const Settings *settings, const char *directory)
{
    uint8_t payload[PROGRESS_CAPACITY];
    return store_bytes(directory, "settings.state", payload,
                       settings_encode(settings, payload, sizeof payload));
}

SaveLoad save_load_progress(Progress *progress, const char *directory)
{
    uint8_t payload[PROGRESS_CAPACITY];
    size_t size = 0u;
    SaveLoad status;
    progress_defaults(progress);
    status = load_bytes(directory, "progress.state", payload, sizeof payload,
                        &size);
    if (status == SAVE_LOADED && !progress_decode(progress, payload, size)) {
        progress_defaults(progress);
        status = SAVE_UNREADABLE;
    }
    return status;
}

bool save_store_progress(const Progress *progress, const char *directory)
{
    uint8_t payload[PROGRESS_CAPACITY];
    return store_bytes(directory, "progress.state", payload,
                       progress_encode(progress, payload, sizeof payload));
}

/* ---- progress rules ---- */

int progress_chapter_solved(const Progress *p, int chapter)
{
    int count = 0;
    for (int i = 0; i < LEVELS_PER_CHAPTER; i++)
        if (p->stars[chapter * LEVELS_PER_CHAPTER + i] > 0u) count++;
    return count;
}

int progress_chapter_stars(const Progress *p, int chapter)
{
    int count = 0;
    for (int i = 0; i < LEVELS_PER_CHAPTER; i++)
        count += p->stars[chapter * LEVELS_PER_CHAPTER + i];
    return count;
}

int progress_total_stars(const Progress *p)
{
    int count = 0;
    for (int c = 0; c < CHAPTER_COUNT; c++)
        count += progress_chapter_stars(p, c);
    return count;
}

bool progress_chapter_unlocked(const Progress *p, int chapter)
{
    if (chapter <= 0) return true;
    if (chapter >= CHAPTER_COUNT) return false;
    return progress_chapter_solved(p, chapter - 1) >= CHAPTER_UNLOCK_SOLVES;
}

bool progress_level_unlocked(const Progress *p, int level)
{
    int chapter = level / LEVELS_PER_CHAPTER;
    int index = level % LEVELS_PER_CHAPTER;
    if (level < 0 || level >= LEVEL_COUNT) return false;
    if (!progress_chapter_unlocked(p, chapter)) return false;
    /* One level may be skipped: the next two unsolved levels are open. */
    return index <= progress_chapter_solved(p, chapter) + 1;
}

bool progress_record_level(Progress *p, int level, int moves, int stars)
{
    bool improved = false;
    if (level < 0 || level >= LEVEL_COUNT) return false;
    stars = iclampi(stars, 1, 3);
    moves = iclampi(moves, 1, 65535);
    if (stars > p->stars[level]) {
        p->stars[level] = (uint8_t)stars;
        improved = true;
    }
    if (p->best_moves[level] == 0u || moves < p->best_moves[level]) {
        p->best_moves[level] = (uint16_t)moves;
        improved = true;
    }
    return improved;
}

void progress_record_daily(Progress *p, uint32_t day, int moves)
{
    int32_t today = levels_day_number(day);
    int32_t last = levels_day_number(p->daily_last);
    moves = iclampi(moves, 1, 65535);
    if (today < 0) return;
    /* A solve dated before the last recorded one (the clock moved back, or
     * the move from local to UTC dates) must not reset the streak. */
    if (last >= 0 && today < last) return;
    if (p->daily_last == day) {
        if (p->daily_best_moves == 0u || moves < p->daily_best_moves)
            p->daily_best_moves = (uint16_t)moves;
        return;
    }
    p->daily_streak = (uint16_t)(last >= 0 && today - last == 1 ?
                                 imini(p->daily_streak + 1, 65535) : 1);
    if (p->daily_streak > p->daily_best_streak)
        p->daily_best_streak = p->daily_streak;
    p->daily_last = day;
    p->daily_best_moves = (uint16_t)moves;
}

int progress_record_rush(Progress *p, uint32_t score, int solved,
                         uint32_t day)
{
    int rank = -1;
    p->rush_runs++;
    if (score == 0u) return -1;
    for (int i = 0; i < RUSH_TABLE; i++)
        if (score > p->rush[i].score) {
            rank = i;
            break;
        }
    if (rank < 0) return -1;
    memmove(&p->rush[rank + 1], &p->rush[rank],
            (size_t)(RUSH_TABLE - 1 - rank) * sizeof p->rush[0]);
    p->rush[rank].score = score;
    p->rush[rank].solved = (uint16_t)iclampi(solved, 0, 65535);
    p->rush[rank].date = day;
    return rank;
}

/* ---- self-test ---- */

static bool progress_equal(const Progress *a, const Progress *b)
{
    for (int i = 0; i < RUSH_TABLE; i++)
        if (a->rush[i].score != b->rush[i].score ||
            a->rush[i].solved != b->rush[i].solved ||
            a->rush[i].date != b->rush[i].date)
            return false;
    return memcmp(a->stars, b->stars, sizeof a->stars) == 0 &&
           memcmp(a->best_moves, b->best_moves, sizeof a->best_moves) == 0 &&
           memcmp(a->quick_best, b->quick_best, sizeof a->quick_best) == 0 &&
           a->solved_total == b->solved_total &&
           a->presses_total == b->presses_total &&
           a->perfect_total == b->perfect_total &&
           a->hints_total == b->hints_total &&
           a->play_seconds == b->play_seconds &&
           a->daily_last == b->daily_last &&
           a->daily_best_moves == b->daily_best_moves &&
           a->daily_streak == b->daily_streak &&
           a->daily_best_streak == b->daily_best_streak &&
           a->rush_runs == b->rush_runs;
}

bool save_selftest(void)
{
    char directory[] = "/tmp/kilix-lights-save-XXXXXX";
    const char *tmp = getenv("TMPDIR");
    char path[512];
    Settings s;
    Settings s2;
    Progress p;
    Progress p2;
    uint8_t bytes[PROGRESS_CAPACITY];
    size_t n;
    bool ok = true;

    /* Round trips and rejection of malformed payloads. */
    settings_defaults(&s);
    s.master = 3;
    s.muted = true;
    s.quick_size = 7;
    s.quick_wiring = QUICK_DIMMER;
    n = settings_encode(&s, bytes, sizeof bytes);
    if (n != SETTINGS_SIZE || !settings_decode(&s2, bytes, n) ||
        memcmp(&s, &s2, sizeof s) != 0)
        return false;
    bytes[1] = 99u;
    if (settings_decode(&s2, bytes, n)) return false;

    progress_defaults(&p);
    if (!progress_level_unlocked(&p, 0) || !progress_level_unlocked(&p, 1) ||
        progress_level_unlocked(&p, 2) || progress_chapter_unlocked(&p, 1))
        return false;
    for (int i = 0; i < CHAPTER_UNLOCK_SOLVES; i++)
        if (!progress_record_level(&p, i, 5, 3)) return false;
    if (!progress_chapter_unlocked(&p, 1) || progress_chapter_unlocked(&p, 2) ||
        progress_total_stars(&p) != 18 || progress_record_level(&p, 0, 9, 1))
        return false;
    progress_record_daily(&p, 20261130u, 9);
    progress_record_daily(&p, 20261201u, 8);
    progress_record_daily(&p, 20261201u, 6);
    if (p.daily_streak != 2 || p.daily_best_moves != 6) return false;
    progress_record_daily(&p, 20261205u, 7);
    if (p.daily_streak != 1 || p.daily_best_streak != 2) return false;
    /* An older day never rewinds the record or resets the streak. */
    progress_record_daily(&p, 20261206u, 5);
    progress_record_daily(&p, 20261205u, 3);
    if (p.daily_streak != 2 || p.daily_last != 20261206u ||
        p.daily_best_moves != 5)
        return false;
    /* Month and year boundaries count as consecutive days. */
    progress_record_daily(&p, 20261231u, 4);
    progress_record_daily(&p, 20270101u, 4);
    if (p.daily_streak != 2 || p.daily_best_streak != 2) return false;
    if (progress_record_rush(&p, 100u, 3, 20261201u) != 0 ||
        progress_record_rush(&p, 300u, 5, 20261201u) != 0 ||
        progress_record_rush(&p, 200u, 4, 20261201u) != 1 ||
        p.rush[2].score != 100u || p.rush_runs != 3u)
        return false;
    p.presses_total = 123456u;
    n = progress_encode(&p, bytes, sizeof bytes);
    if (n == 0u || !progress_decode(&p2, bytes, n) ||
        !progress_equal(&p, &p2) ||
        progress_decode(&p2, bytes, n - 1u))
        return false;

    /* Storage in a private temporary directory. */
    if (tmp != NULL && tmp[0] == '/' &&
        (size_t)snprintf(path, sizeof path, "%s/kilix-lights-save-XXXXXX",
                         tmp) < sizeof path &&
        mkdtemp(path) != NULL) {
        /* use TMPDIR */
    } else if (mkdtemp(directory) != NULL) {
        snprintf(path, sizeof path, "%s", directory);
    } else {
        return false;
    }
    if (save_load_progress(&p2, path) != SAVE_MISSING) ok = false;
    if (ok && (!save_store_settings(&s, path) ||
               save_load_settings(&s2, path) != SAVE_LOADED ||
               memcmp(&s, &s2, sizeof s) != 0))
        ok = false;
    if (ok && (!save_store_progress(&p, path) ||
               save_load_progress(&p2, path) != SAVE_LOADED ||
               !progress_equal(&p, &p2)))
        ok = false;
    /* A file from a newer version reads as unreadable, never as empty. */
    bytes[0] = 0xffu;
    if (ok && (!store_bytes(path, "settings.state", bytes, SETTINGS_SIZE) ||
               save_load_settings(&s2, path) != SAVE_UNREADABLE ||
               s2.master != 8u))
        ok = false;
    {
        /* Clean up: <path>/kilix-lights/{settings,progress}.state */
        char file[640];
        snprintf(file, sizeof file, "%s/kilix-lights/settings.state", path);
        (void)unlink(file);
        snprintf(file, sizeof file, "%s/kilix-lights/progress.state", path);
        (void)unlink(file);
        snprintf(file, sizeof file, "%s/kilix-lights", path);
        (void)rmdir(file);
        (void)rmdir(path);
    }
    return ok;
}

/* save.h - persisted settings, campaign progress, stats and high scores.
 *
 * Two kilix-state records live under $XDG_DATA_HOME/kilix-lights/ (or
 * $KILIX_LIGHTS_DATA_DIR when set to an absolute path): settings.state and
 * progress.state. Payloads are explicit little-endian byte layouts with a
 * version byte; kilix-state adds the CRC, atomic replace and 0600 mode.
 * Only the interactive game writes them; headless tests use a temporary
 * directory.
 */
#ifndef KILIX_LIGHTS_SAVE_H
#define KILIX_LIGHTS_SAVE_H

#include "levels.h"

enum { RUSH_TABLE = 5, VOLUME_STEPS = 10 };

typedef struct Settings {
    uint8_t master;          /* 0..VOLUME_STEPS */
    uint8_t sfx;
    uint8_t music;
    bool muted;
    bool reduced_motion;
    bool shake;
    bool show_timer;
    bool attract;
    uint8_t quick_size;      /* 3..7 */
    uint8_t quick_wiring;    /* QuickWiring */
    uint8_t quick_difficulty;
} Settings;

typedef struct RushScore {
    uint32_t score;
    uint16_t solved;
    uint32_t date;           /* YYYYMMDD */
} RushScore;

typedef struct Progress {
    uint8_t stars[LEVEL_COUNT];        /* 0 = not solved yet */
    uint16_t best_moves[LEVEL_COUNT];  /* 0 = none */
    uint16_t quick_best[5][QUICK_WIRING_COUNT]; /* fewest moves over par+1 */
    uint32_t solved_total;
    uint32_t presses_total;
    uint32_t perfect_total;            /* solved at par without hints */
    uint32_t hints_total;
    uint32_t play_seconds;
    uint32_t daily_last;               /* YYYYMMDD of the last daily solve */
    uint16_t daily_best_moves;         /* for daily_last */
    uint16_t daily_streak;
    uint16_t daily_best_streak;
    uint32_t rush_runs;
    RushScore rush[RUSH_TABLE];        /* best first */
} Progress;

void settings_defaults(Settings *settings);
void progress_defaults(Progress *progress);

/* Serialisation (exposed for tests). Return bytes written / success. */
size_t settings_encode(const Settings *settings, uint8_t *out, size_t size);
bool settings_decode(Settings *settings, const uint8_t *in, size_t size);
size_t progress_encode(const Progress *progress, uint8_t *out, size_t size);
bool progress_decode(Progress *progress, const uint8_t *in, size_t size);

/* Storage. `directory` NULL = default location. A load that does not return
 * SAVE_LOADED leaves defaults in memory. SAVE_UNREADABLE means a file exists
 * but cannot be used (corrupt, or from a newer version): callers must not
 * overwrite it. Stores return false on any failure. */
typedef enum SaveLoad {
    SAVE_LOADED = 0,
    SAVE_MISSING,
    SAVE_UNREADABLE
} SaveLoad;

SaveLoad save_load_settings(Settings *settings, const char *directory);
bool save_store_settings(const Settings *settings, const char *directory);
SaveLoad save_load_progress(Progress *progress, const char *directory);
bool save_store_progress(const Progress *progress, const char *directory);

/* Progress rules shared by the game and the tests. */
int progress_chapter_solved(const Progress *progress, int chapter);
int progress_chapter_stars(const Progress *progress, int chapter);
int progress_total_stars(const Progress *progress);
bool progress_chapter_unlocked(const Progress *progress, int chapter);
bool progress_level_unlocked(const Progress *progress, int level);
/* Record a campaign solve; returns true when it improved the record. */
bool progress_record_level(Progress *progress, int level, int moves,
                           int stars);
/* Record a daily solve; streak continues from the previous calendar day.
 * A day older than the last recorded one is ignored. */
void progress_record_daily(Progress *progress, uint32_t yyyymmdd, int moves);
/* Insert a rush result; returns its rank (0-based) or -1 if off the table. */
int progress_record_rush(Progress *progress, uint32_t score, int solved,
                         uint32_t yyyymmdd);

bool save_selftest(void);

#endif

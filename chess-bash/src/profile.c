/*
 * Settings and records, kept between runs in the user's data directory
 * ($XDG_DATA_HOME, else ~/.local/share) through kilix-state: written to a
 * temporary file, synced and renamed, with a CRC32 envelope.  The payload is
 * a versioned little-endian record; anything unreadable falls back to the
 * defaults rather than stopping the game.
 */
#include "chess_bash.h"
#include "kilix_state.h"
#include "kilix_state_codec.h"

#include <stdlib.h>
#include <string.h>

#define PROFILE_MAGIC 0x43425031u   /* "CBP1" */
#define PROFILE_VERSION 1u
#define PROFILE_BYTES 512u

void profile_defaults(Profile *p)
{
    memset(p, 0, sizeof *p);
    p->music_vol = 7;
    p->sfx_vol = 8;
    p->fast_anim = false;
    p->show_legal = true;
    p->show_coords = true;
    p->shake = true;
    p->particles = true;
    p->hints = true;
    p->difficulty = 2;
    p->board_theme = 0;
    p->mode = MODE_HUMAN_AI;
    p->human_white = true;
    p->clock_kind = 0;
    p->campaign_unlocked = 1;
}

static bool disabled(void)
{
    const char *off = getenv("CHESS_BASH_NO_PROFILE");
    return off && *off && *off != '0';
}

static bool store_open(kilixstate_store *store)
{
    kilixstate_options options;
    const char *root = getenv("CHESS_BASH_DATA_HOME");
    kilixstate_options_init(&options);
    options.app_id = "chess-bash";
    options.filename = "profile.v1";
    options.base_directory = root && *root ? root : NULL;
    options.max_payload = PROFILE_BYTES;
    options.format = KILIXSTATE_FORMAT_CRC32;
    return kilixstate_store_init(store, &options) == KILIXSTATE_OK;
}

static uint8_t flags_of(const Profile *p)
{
    return (uint8_t)((p->fast_anim ? 1 : 0) | (p->show_legal ? 2 : 0) |
                     (p->show_coords ? 4 : 0) | (p->shake ? 8 : 0) |
                     (p->particles ? 16 : 0) | (p->hints ? 32 : 0) |
                     (p->human_white ? 64 : 0));
}

size_t profile_encode(const Profile *p, uint8_t *out, size_t cap)
{
    kilixstate_writer w;
    kilixstate_writer_init(&w, out, cap);
    kilixstate_write_u32(&w, PROFILE_MAGIC);
    kilixstate_write_u32(&w, PROFILE_VERSION);
    kilixstate_write_u8(&w, (uint8_t)p->music_vol);
    kilixstate_write_u8(&w, (uint8_t)p->sfx_vol);
    kilixstate_write_u8(&w, flags_of(p));
    kilixstate_write_u8(&w, (uint8_t)p->difficulty);
    kilixstate_write_u8(&w, (uint8_t)p->board_theme);
    kilixstate_write_u8(&w, (uint8_t)p->mode);
    kilixstate_write_u8(&w, (uint8_t)p->clock_kind);
    kilixstate_write_u8(&w, 0);
    kilixstate_write_u32(&w, p->games);
    kilixstate_write_u32(&w, p->wins);
    kilixstate_write_u32(&w, p->losses);
    kilixstate_write_u32(&w, p->draws);
    for (int i = 0; i < AI_LEVELS; i++) {
        kilixstate_write_u32(&w, p->level_wins[i]);
        kilixstate_write_u32(&w, p->level_losses[i]);
        kilixstate_write_u32(&w, p->level_draws[i]);
    }
    kilixstate_write_u32(&w, p->streak);
    kilixstate_write_u32(&w, p->best_streak);
    kilixstate_write_u32(&w, p->captures);
    kilixstate_write_u32(&w, p->fastest_mate);
    kilixstate_write_u32(&w, p->campaign_unlocked);
    kilixstate_write_u32(&w, p->campaign_cleared);
    kilixstate_write_u64(&w, p->puzzles_solved);
    kilixstate_write_u32(&w, p->demo_seen);
    if (kilixstate_writer_result(&w) != KILIXSTATE_CODEC_OK) return 0;
    return kilixstate_writer_size(&w);
}

bool profile_decode(Profile *out, const uint8_t *in, size_t len)
{
    Profile p;
    profile_defaults(&p);
    kilixstate_reader r;
    kilixstate_reader_init(&r, in, len);
    uint32_t magic = 0, version = 0;
    uint8_t mv, sv, flags, diff, theme, mode, clock, pad;
    if (!kilixstate_read_u32(&r, &magic) || magic != PROFILE_MAGIC ||
        !kilixstate_read_u32(&r, &version) || version != PROFILE_VERSION)
        return false;
    bool ok = kilixstate_read_u8(&r, &mv) && kilixstate_read_u8(&r, &sv) &&
              kilixstate_read_u8(&r, &flags) && kilixstate_read_u8(&r, &diff) &&
              kilixstate_read_u8(&r, &theme) && kilixstate_read_u8(&r, &mode) &&
              kilixstate_read_u8(&r, &clock) && kilixstate_read_u8(&r, &pad) &&
              kilixstate_read_u32(&r, &p.games) && kilixstate_read_u32(&r, &p.wins) &&
              kilixstate_read_u32(&r, &p.losses) && kilixstate_read_u32(&r, &p.draws);
    for (int i = 0; ok && i < AI_LEVELS; i++)
        ok = kilixstate_read_u32(&r, &p.level_wins[i]) &&
             kilixstate_read_u32(&r, &p.level_losses[i]) &&
             kilixstate_read_u32(&r, &p.level_draws[i]);
    ok = ok && kilixstate_read_u32(&r, &p.streak) &&
         kilixstate_read_u32(&r, &p.best_streak) &&
         kilixstate_read_u32(&r, &p.captures) &&
         kilixstate_read_u32(&r, &p.fastest_mate) &&
         kilixstate_read_u32(&r, &p.campaign_unlocked) &&
         kilixstate_read_u32(&r, &p.campaign_cleared) &&
         kilixstate_read_u64(&r, &p.puzzles_solved) &&
         kilixstate_read_u32(&r, &p.demo_seen) &&
         kilixstate_reader_require_finished(&r);
    if (!ok || mv > 10 || sv > 10 || diff >= AI_LEVELS ||
        theme >= BOARD_THEME_COUNT || mode >= MODE_COUNT || clock >= CLOCK_KINDS ||
        p.campaign_unlocked < 1 || p.campaign_unlocked > CAMPAIGN_STAGES ||
        (p.campaign_cleared >> CAMPAIGN_STAGES) != 0)
        return false;
    p.music_vol = mv;
    p.sfx_vol = sv;
    p.fast_anim = flags & 1;
    p.show_legal = (flags & 2) != 0;
    p.show_coords = (flags & 4) != 0;
    p.shake = (flags & 8) != 0;
    p.particles = (flags & 16) != 0;
    p.hints = (flags & 32) != 0;
    p.human_white = (flags & 64) != 0;
    p.difficulty = diff;
    p.board_theme = theme;
    p.mode = mode;
    p.clock_kind = clock;
    *out = p;
    return true;
}

bool profile_load(Profile *p)
{
    profile_defaults(p);
    if (disabled()) return false;
    kilixstate_store store;
    if (!store_open(&store)) return false;
    uint8_t bytes[PROFILE_BYTES];
    size_t size = 0;
    kilixstate_result r = kilixstate_load(&store, bytes, sizeof bytes, &size);
    kilixstate_store_close(&store);
    if (r != KILIXSTATE_OK) return false;
    Profile loaded;
    if (!profile_decode(&loaded, bytes, size)) return false;
    *p = loaded;
    return true;
}

bool profile_save(const Profile *p)
{
    if (disabled()) return false;
    uint8_t bytes[PROFILE_BYTES];
    size_t n = profile_encode(p, bytes, sizeof bytes);
    if (!n) return false;
    kilixstate_store store;
    if (!store_open(&store)) return false;
    bool ok = kilixstate_save(&store, bytes, n) == KILIXSTATE_OK;
    kilixstate_store_close(&store);
    return ok;
}

const char *profile_path_hint(void)
{
    static char path[512];
    kilixstate_store store;
    if (disabled() || !store_open(&store)) return "(not saved)";
    if (kilixstate_store_path(&store, path, sizeof path) != KILIXSTATE_OK)
        snprintf(path, sizeof path, "(unknown)");
    kilixstate_store_close(&store);
    return path;
}

/* outcome: 1 the player won, 0 draw, -1 the player lost */
void profile_record_game(Profile *p, int level, int outcome, bool counts,
                         int player_moves, bool by_mate)
{
    if (!counts) return;
    if (level < 0) level = 0;
    if (level >= AI_LEVELS) level = AI_LEVELS - 1;
    p->games++;
    if (outcome > 0) {
        p->wins++;
        p->level_wins[level]++;
        p->streak++;
        if (p->streak > p->best_streak) p->best_streak = p->streak;
        if (by_mate && player_moves > 0 &&
            (p->fastest_mate == 0 || (uint32_t)player_moves < p->fastest_mate))
            p->fastest_mate = (uint32_t)player_moves;
    } else if (outcome < 0) {
        p->losses++;
        p->level_losses[level]++;
        p->streak = 0;
    } else {
        p->draws++;
        p->level_draws[level]++;
    }
}

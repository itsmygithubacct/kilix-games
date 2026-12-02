/* Settings, lifetime stats and the per-mode high-score tables, kept in the
 * user's data directory through kilix-state (one checksummed file, written
 * atomically). The payload is versioned plain text, so an older or newer
 * build reads what it understands and ignores the rest. */
#include "kitty_brokeout.h"
#include "kilix_state.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>

#define PROFILE_MAGIC "kilix-brokeout-profile 1"
#define PROFILE_CAPACITY 8192u

void profile_defaults(Settings *s, Records *r)
{
    if (s) {
        memset(s, 0, sizeof *s);
        s->volume = 8;
        s->muted = false;
        s->difficulty = DIFF_NORMAL;
        s->shake = true;
        s->fullParticles = true;
        s->mouse = true;
        s->backdrop = BACKDROP_AUTO;
        s->player = PLAYER_YOU;
        s->mode = MODE_CAMPAIGN;
    }
    if (r) {
        memset(r, 0, sizeof *r);
        r->campaignReached = 1;
    }
}

static int clampi(int v, int lo, int hi)
{
    return v < lo ? lo : v > hi ? hi : v;
}

size_t profile_encode(const Settings *s, const Records *r, char *out, size_t cap)
{
    size_t n = 0;
#define PUT(...) do { \
    int k = snprintf(out + n, cap > n ? cap - n : 0, __VA_ARGS__); \
    if (k < 0 || (size_t)k >= (cap > n ? cap - n : 0)) return 0; \
    n += (size_t)k; \
} while (0)
    PUT("%s\n", PROFILE_MAGIC);
    PUT("volume %d\nmuted %d\ndifficulty %d\nshake %d\nparticles %d\nmouse %d\n",
        s->volume, s->muted ? 1 : 0, s->difficulty, s->shake ? 1 : 0,
        s->fullParticles ? 1 : 0, s->mouse ? 1 : 0);
    PUT("backdrop %d\nplayer %d\nmode %d\n", s->backdrop, s->player, s->mode);
    PUT("games %u\nbricks %u\nlevels %u\ncapsules %u\nbestcombo %u\nseconds %u\nvictories %u\n",
        r->games, r->bricks, r->levels, r->capsules, r->bestCombo, r->seconds, r->victories);
    PUT("campaign %d\n", r->campaignReached);
    for (int m = 0; m < MODE_COUNT; m++)
        for (int i = 0; i < RECORDS_PER_MODE; i++) {
            const Record *e = &r->top[m][i];
            if (e->score <= 0) continue;
            PUT("record %d %d %d %d %u\n", m, e->score, e->level, e->difficulty, e->day);
        }
#undef PUT
    return n;
}

bool profile_decode(const char *text, size_t len, Settings *s, Records *r)
{
    char buf[PROFILE_CAPACITY + 1];
    if (!text || len == 0 || len > PROFILE_CAPACITY) return false;
    memcpy(buf, text, len);
    buf[len] = '\0';
    size_t magic = strlen(PROFILE_MAGIC);
    if (strncmp(buf, PROFILE_MAGIC, magic) != 0 || (buf[magic] != '\n' && buf[magic] != '\0'))
        return false;

    Settings ns;
    Records nr;
    profile_defaults(&ns, &nr);
    char *save = NULL;
    for (char *line = strtok_r(buf, "\n", &save); line; line = strtok_r(NULL, "\n", &save)) {
        char key[24];
        long long a = 0, b = 0, c = 0, d = 0, e = 0;
        int got = sscanf(line, "%23s %lld %lld %lld %lld %lld", key, &a, &b, &c, &d, &e);
        if (got < 2) continue;
        unsigned ua = a < 0 ? 0u : a > 0x7fffffffLL ? 0x7fffffffu : (unsigned)a;
        if (!strcmp(key, "volume")) ns.volume = clampi((int)a, 0, 10);
        else if (!strcmp(key, "muted")) ns.muted = a != 0;
        else if (!strcmp(key, "difficulty")) ns.difficulty = clampi((int)a, 0, DIFF_COUNT - 1);
        else if (!strcmp(key, "shake")) ns.shake = a != 0;
        else if (!strcmp(key, "particles")) ns.fullParticles = a != 0;
        else if (!strcmp(key, "mouse")) ns.mouse = a != 0;
        else if (!strcmp(key, "backdrop")) ns.backdrop = clampi((int)a, 0, BACKDROP_COUNT - 1);
        else if (!strcmp(key, "player")) ns.player = clampi((int)a, 0, PLAYER_COUNT - 1);
        else if (!strcmp(key, "mode")) ns.mode = clampi((int)a, 0, MODE_COUNT - 1);
        else if (!strcmp(key, "games")) nr.games = ua;
        else if (!strcmp(key, "bricks")) nr.bricks = ua;
        else if (!strcmp(key, "levels")) nr.levels = ua;
        else if (!strcmp(key, "capsules")) nr.capsules = ua;
        else if (!strcmp(key, "bestcombo")) nr.bestCombo = ua;
        else if (!strcmp(key, "seconds")) nr.seconds = ua;
        else if (!strcmp(key, "victories")) nr.victories = ua;
        else if (!strcmp(key, "campaign")) nr.campaignReached = clampi((int)a, 1, CAMPAIGN_LEVELS);
        else if (!strcmp(key, "record") && got == 6) {
            if (a < 0 || a >= MODE_COUNT || b <= 0 || b > 0x7fffffffLL) continue;
            (void)records_insert(&nr, (int)a, (int)b, clampi((int)c, 1, 9999),
                                 clampi((int)d, 0, DIFF_COUNT - 1),
                                 e < 0 || e > 0xffffffffLL ? 0u : (uint32_t)e);
        }
    }
    *s = ns;
    *r = nr;
    return true;
}

int records_insert(Records *r, int mode, int score, int level, int difficulty, uint32_t day)
{
    if (!r || mode < 0 || mode >= MODE_COUNT || score <= 0) return -1;
    Record *t = r->top[mode];
    int at = RECORDS_PER_MODE;
    for (int i = 0; i < RECORDS_PER_MODE; i++)
        if (score > t[i].score) { at = i; break; }
    if (at >= RECORDS_PER_MODE) return -1;
    memmove(&t[at + 1], &t[at], sizeof t[0] * (size_t)(RECORDS_PER_MODE - 1 - at));
    t[at] = (Record){ .score = score, .level = level, .difficulty = difficulty, .day = day };
    return at;
}

uint32_t profile_today(void)
{
    time_t now = time(NULL);
    return now > 0 ? (uint32_t)(now / 86400) : 0u;
}

static bool store_open(kilixstate_store *store, const char *file, size_t cap)
{
    kilixstate_options options;
    kilixstate_options_init(&options);
    options.app_id = "kitty-brokeout";
    options.filename = file;
    options.max_payload = cap;
    return kilixstate_store_init(store, &options) == KILIXSTATE_OK;
}

void profile_load(void)
{
    profile_defaults(&G.settings, &G.records);
    kilixstate_store store;
    if (!store_open(&store, "profile", PROFILE_CAPACITY)) return;
    char text[PROFILE_CAPACITY];
    size_t size = 0;
    if (kilixstate_load(&store, text, sizeof text, &size) == KILIXSTATE_OK)
        (void)profile_decode(text, size, &G.settings, &G.records);
    kilixstate_store_close(&store);
}

void profile_save(void)
{
    if (G.headless) return;
    char text[PROFILE_CAPACITY];
    size_t n = profile_encode(&G.settings, &G.records, text, sizeof text);
    if (n == 0) return;
    kilixstate_store store;
    if (!store_open(&store, "profile", PROFILE_CAPACITY)) return;
    (void)kilixstate_save(&store, text, n);
    kilixstate_store_close(&store);
}

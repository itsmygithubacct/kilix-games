/* Settings and progress in one checksummed kilix-state file:
 *   ${KILIX_JPAK_DATA_HOME:-${XDG_DATA_HOME:-~/.local/share}}/kilix-jpak/profile
 * The payload is versioned plain text, so a build reads what it understands
 * and ignores the rest. */
#include "kilix_jpak.h"
#include "kilix_state.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#define PROFILE_MAGIC "kilix-jpak-profile 2"
#define PROFILE_CAPACITY 8192u

void profile_defaults(Settings *s, Profile *p)
{
    if (s) {
        memset(s, 0, sizeof *s);
        s->volume = 7;
        s->music = true;
        s->sfx = true;
        s->difficulty = DIFF_NORMAL;
        s->shake = true;
        s->particles = true;
        s->mouse_aim = true;
    }
    if (p) memset(p, 0, sizeof *p);
}

static int clampi(long long v, int lo, int hi)
{
    return v < lo ? lo : v > hi ? hi : (int)v;
}

size_t profile_encode(const Settings *s, const Profile *p, char *out, size_t cap)
{
    size_t n = 0;
#define PUT(...) do { \
    int k = snprintf(out + n, cap > n ? cap - n : 0, __VA_ARGS__); \
    if (k < 0 || (size_t)k >= (cap > n ? cap - n : 0)) return 0; \
    n += (size_t)k; \
} while (0)
    PUT("%s\n", PROFILE_MAGIC);
    PUT("volume %d\nmusic %d\nsfx %d\ndifficulty %d\nshake %d\nparticles %d\nmouseaim %d\n",
        s->volume, s->music, s->sfx, s->difficulty, s->shake, s->particles, s->mouse_aim);
    PUT("highscore %d\nclears %d\ndeaths %d\nbolts %d\nbosses %d\nvictories %d\nseconds %d\nunlocked %d\n",
        p->high_score, p->total_clears, p->total_deaths, p->total_bolts, p->bosses,
        p->victories, p->play_seconds, p->unlocked);
    for (int i = 0; i < LEVEL_COUNT; i++) {
        const LevelRecord *r = &p->level[i];
        if (!r->cleared && !r->relics && !r->secrets) continue;
        PUT("level %d %d %d %d %d %d\n", i, r->cleared, r->relics, r->secrets,
            r->best_time_ms, r->best_bolts);
    }
#undef PUT
    return n;
}

bool profile_decode(const char *text, size_t len, Settings *s, Profile *p)
{
    static char buf[PROFILE_CAPACITY + 1];
    if (!text || len == 0 || len > PROFILE_CAPACITY) return false;
    memcpy(buf, text, len);
    buf[len] = '\0';
    size_t magic = strlen(PROFILE_MAGIC);
    if (strncmp(buf, PROFILE_MAGIC, magic) != 0 || (buf[magic] != '\n' && buf[magic] != '\0'))
        return false;
    Settings ns;
    Profile np;
    profile_defaults(&ns, &np);
    char *save = NULL;
    for (char *line = strtok_r(buf, "\n", &save); line; line = strtok_r(NULL, "\n", &save)) {
        char key[24];
        long long a = 0, b = 0, c = 0, d = 0, e = 0, f = 0;
        int got = sscanf(line, "%23s %lld %lld %lld %lld %lld %lld", key, &a, &b, &c, &d, &e, &f);
        if (got < 2) continue;
        if (!strcmp(key, "volume")) ns.volume = clampi(a, 0, 10);
        else if (!strcmp(key, "music")) ns.music = a != 0;
        else if (!strcmp(key, "sfx")) ns.sfx = a != 0;
        else if (!strcmp(key, "difficulty")) ns.difficulty = clampi(a, 0, DIFF_COUNT - 1);
        else if (!strcmp(key, "shake")) ns.shake = a != 0;
        else if (!strcmp(key, "particles")) ns.particles = a != 0;
        else if (!strcmp(key, "mouseaim")) ns.mouse_aim = a != 0;
        else if (!strcmp(key, "highscore")) np.high_score = clampi(a, 0, 999999999);
        else if (!strcmp(key, "clears")) np.total_clears = clampi(a, 0, 999999999);
        else if (!strcmp(key, "deaths")) np.total_deaths = clampi(a, 0, 999999999);
        else if (!strcmp(key, "bolts")) np.total_bolts = clampi(a, 0, 999999999);
        else if (!strcmp(key, "bosses")) np.bosses = clampi(a, 0, 999999999);
        else if (!strcmp(key, "victories")) np.victories = clampi(a, 0, 999999999);
        else if (!strcmp(key, "seconds")) np.play_seconds = clampi(a, 0, 999999999);
        else if (!strcmp(key, "unlocked")) np.unlocked = clampi(a, 0, LEVEL_COUNT - 1);
        else if (!strcmp(key, "level") && got == 7) {
            if (a < 0 || a >= LEVEL_COUNT) continue;
            LevelRecord *r = &np.level[a];
            r->cleared = b != 0;
            r->relics = (uint8_t)clampi(c, 0, 7);
            r->secrets = (uint8_t)clampi(d, 0, 255);
            r->best_time_ms = clampi(e, 0, 99 * 60 * 1000);
            r->best_bolts = clampi(f, 0, 9999);
        }
    }
    if (np.unlocked >= 0 && level_is_secret(np.unlocked)) np.unlocked--;
    *s = ns;
    *p = np;
    return true;
}

static bool store_open(kilixstate_store *store)
{
    kilixstate_options options;
    kilixstate_options_init(&options);
    options.app_id = "kilix-jpak";
    options.filename = "profile";
    options.max_payload = PROFILE_CAPACITY;
    const char *base = getenv("KILIX_JPAK_DATA_HOME");
    if (base && *base == '/') options.base_directory = base;
    return kilixstate_store_init(store, &options) == KILIXSTATE_OK;
}

static bool profile_disabled(void)
{
    const char *off = getenv("KILIX_JPAK_NO_PROFILE");
    return G.headless || (off && *off && strcmp(off, "0") != 0);
}

void profile_load(void)
{
    profile_defaults(&G.settings, &G.profile);
    if (profile_disabled()) return;
    kilixstate_store store;
    if (!store_open(&store)) return;
    static char text[PROFILE_CAPACITY];
    size_t size = 0;
    if (kilixstate_load(&store, text, sizeof text, &size) == KILIXSTATE_OK)
        (void)profile_decode(text, size, &G.settings, &G.profile);
    kilixstate_store_close(&store);
}

void profile_save(void)
{
    if (profile_disabled() || G.demo) return;
    static char text[PROFILE_CAPACITY];
    size_t n = profile_encode(&G.settings, &G.profile, text, sizeof text);
    if (n == 0) return;
    kilixstate_store store;
    if (!store_open(&store)) return;
    (void)kilixstate_save(&store, text, n);
    kilixstate_store_close(&store);
}

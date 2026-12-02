/* Settings, the skirmish setup, lifetime records and the campaign, kept in
 * one checksummed file through kilix-state:
 * $XDG_DATA_HOME/bashed-earth/profile (normally ~/.local/share/...).
 * The payload is versioned plain text, so an older or newer build reads
 * what it understands and ignores the rest. A pre-2.0 options file
 * ($XDG_CONFIG_HOME/bashed-earth.conf) is read once, when no profile exists
 * yet; it is never written again. Headless runs touch neither. */
#include "bashed_earth.h"
#include "kilix_state.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#define PROFILE_MAGIC "bashed-earth-profile 1"
#define PROFILE_CAPACITY 8192u

void profile_defaults(Settings *s, Records *r)
{
    if (s) {
        memset(s, 0, sizeof *s);
        s->volume = 8;
        s->music = 5;
        s->muted = false;
        s->cpuLevel = DIFF_NORMAL;
        s->shake = true;
        s->fullParticles = true;
        s->backdrop = BACKDROP_AUTO;
        s->mouse = true;
        s->aimGuide = true;
        s->fastAI = false;
        s->seat[0] = SEAT_HUMAN;
        s->seat[1] = SEAT_RANDOM;
        s->seat[2] = SEAT_OFF;
        s->seat[3] = SEAT_OFF;
        s->terrain = 0;
        s->wind = SET_RANDOM;
        s->precip = SET_RANDOM;
        s->storms = 2;
        s->damage = 10;
        s->wallBounce = true;
        s->series = 5;
    }
    if (r) {
        memset(r, 0, sizeof *r);
        r->campaignReached = 1;
    }
}

static int clampi(int v, int lo, int hi) { return v < lo ? lo : v > hi ? hi : v; }

size_t profile_encode(const Settings *s, const Records *r, char *out, size_t cap)
{
    size_t n = 0;
#define PUT(...) do { \
    int k = snprintf(out + n, cap > n ? cap - n : 0, __VA_ARGS__); \
    if (k < 0 || (size_t)k >= (cap > n ? cap - n : 0)) return 0; \
    n += (size_t)k; \
} while (0)
    PUT("%s\n", PROFILE_MAGIC);
    PUT("volume %d\nmusic %d\nmuted %d\ncpu %d\nshake %d\nparticles %d\nbackdrop %d\n",
        s->volume, s->music, s->muted ? 1 : 0, s->cpuLevel, s->shake ? 1 : 0,
        s->fullParticles ? 1 : 0, s->backdrop);
    PUT("mouse %d\naimguide %d\nfastai %d\n", s->mouse ? 1 : 0, s->aimGuide ? 1 : 0, s->fastAI ? 1 : 0);
    PUT("seats %d %d %d %d\n", s->seat[0], s->seat[1], s->seat[2], s->seat[3]);
    PUT("terrain %d\nwind %d\nprecip %d\nstorms %d\ndamage %d\nwallbounce %d\nseries %d\n",
        s->terrain, s->wind, s->precip, s->storms, s->damage, s->wallBounce ? 1 : 0, s->series);
    PUT("matches %u\nwins %u\nkills %u\nshots %u\nhits %u\ndamage_dealt %u\nbesthit %u\n",
        r->matches, r->wins, r->kills, r->shots, r->hits, r->damage, r->bestHit);
    PUT("serieswins %u\nseconds %u\ncampaignwins %u\nreached %d\ndone %d\n",
        r->seriesWins, r->seconds, r->campaignWins, r->campaignReached, r->campaignDone ? 1 : 0);
    PUT("stars");
    for (int b = 0; b < CAMPAIGN_BATTLES; b++) PUT(" %d", r->stars[b]);
    PUT("\n");
    if (r->campaignActive) {
        PUT("camp_wallet %d\n", r->campWallet);
        PUT("camp_upgrades");
        for (int u = 0; u < UPG_COUNT; u++) PUT(" %d", r->campUpgrades[u]);
        PUT("\n");
        for (int w = 0; w < WEAPON_COUNT; w++)
            if (r->campAmmo[w] > 0) PUT("camp_ammo %d %d\n", w, r->campAmmo[w]);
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
        long long v[12] = { 0 };
        int got = sscanf(line, "%23s %lld %lld %lld %lld %lld %lld %lld %lld %lld %lld %lld %lld",
                         key, &v[0], &v[1], &v[2], &v[3], &v[4], &v[5], &v[6], &v[7], &v[8],
                         &v[9], &v[10], &v[11]);
        if (got < 2) continue;
        long long a = v[0];
        unsigned ua = a < 0 ? 0u : a > 0x7fffffffLL ? 0x7fffffffu : (unsigned)a;
        int ia = (int)(a < -1000000000LL ? -1000000000LL : a > 1000000000LL ? 1000000000LL : a);
        if (!strcmp(key, "volume")) ns.volume = clampi(ia, 0, 10);
        else if (!strcmp(key, "music")) ns.music = clampi(ia, 0, 10);
        else if (!strcmp(key, "muted")) ns.muted = a != 0;
        else if (!strcmp(key, "cpu")) ns.cpuLevel = clampi(ia, 0, DIFF_COUNT - 1);
        else if (!strcmp(key, "shake")) ns.shake = a != 0;
        else if (!strcmp(key, "particles")) ns.fullParticles = a != 0;
        else if (!strcmp(key, "backdrop")) ns.backdrop = clampi(ia, 0, BACKDROP_COUNT - 1);
        else if (!strcmp(key, "mouse")) ns.mouse = a != 0;
        else if (!strcmp(key, "aimguide")) ns.aimGuide = a != 0;
        else if (!strcmp(key, "fastai")) ns.fastAI = a != 0;
        else if (!strcmp(key, "seats") && got == 5) {
            for (int i = 0; i < MAX_PLAYERS; i++)
                ns.seat[i] = clampi((int)(v[i] < -1 ? -1 : v[i] > 100 ? 100 : v[i]), SEAT_OFF, SEAT_VALUES - 2);
            if (ns.seat[0] == SEAT_OFF) ns.seat[0] = SEAT_HUMAN;
        }
        else if (!strcmp(key, "terrain")) ns.terrain = clampi(ia, 0, BIOME_COUNT);
        else if (!strcmp(key, "wind")) ns.wind = clampi(ia, 0, SET_STRONG);
        else if (!strcmp(key, "precip")) ns.precip = clampi(ia, 0, SET_STRONG);
        else if (!strcmp(key, "storms")) ns.storms = clampi(ia, 0, 2);
        else if (!strcmp(key, "damage")) ns.damage = clampi(ia, 5, 20);
        else if (!strcmp(key, "wallbounce")) ns.wallBounce = a != 0;
        else if (!strcmp(key, "series")) ns.series = clampi(ia, 0, 10);
        else if (!strcmp(key, "matches")) nr.matches = ua;
        else if (!strcmp(key, "wins")) nr.wins = ua;
        else if (!strcmp(key, "kills")) nr.kills = ua;
        else if (!strcmp(key, "shots")) nr.shots = ua;
        else if (!strcmp(key, "hits")) nr.hits = ua;
        else if (!strcmp(key, "damage_dealt")) nr.damage = ua;
        else if (!strcmp(key, "besthit")) nr.bestHit = ua;
        else if (!strcmp(key, "serieswins")) nr.seriesWins = ua;
        else if (!strcmp(key, "seconds")) nr.seconds = ua;
        else if (!strcmp(key, "campaignwins")) nr.campaignWins = ua;
        else if (!strcmp(key, "reached")) nr.campaignReached = clampi(ia, 1, CAMPAIGN_BATTLES);
        else if (!strcmp(key, "done")) nr.campaignDone = a != 0;
        else if (!strcmp(key, "stars")) {
            for (int b = 0; b < CAMPAIGN_BATTLES && b < got - 1; b++)
                nr.stars[b] = (uint8_t)clampi((int)(v[b] < 0 ? 0 : v[b] > 3 ? 3 : v[b]), 0, 3);
        }
        else if (!strcmp(key, "camp_wallet")) {
            nr.campaignActive = true;
            nr.campWallet = clampi(ia, 0, 100000000);
        }
        else if (!strcmp(key, "camp_upgrades")) {
            for (int u = 0; u < UPG_COUNT && u < got - 1; u++)
                nr.campUpgrades[u] = clampi((int)(v[u] < 0 ? 0 : v[u] > 9 ? 9 : v[u]), 0, UPG_MAX_LEVEL);
        }
        else if (!strcmp(key, "camp_ammo") && got >= 3) {
            if (a < 0 || a >= WEAPON_COUNT) continue;
            if (WEAPONS[a].unlimited || WEAPONS[a].hidden) continue;
            nr.campAmmo[a] = clampi((int)(v[1] < 0 ? 0 : v[1] > 999 ? 999 : v[1]), 0, 999);
        }
    }
    *s = ns;
    *r = nr;
    return true;
}

/* ---------- the pre-2.0 options file (read once) ---------- */
static void legacy_path(char *buf, size_t n)
{
    const char *xdg = getenv("XDG_CONFIG_HOME");
    if (xdg && *xdg) { snprintf(buf, n, "%s/bashed-earth.conf", xdg); return; }
    const char *home = getenv("HOME");
    snprintf(buf, n, "%s/.config/bashed-earth.conf", home ? home : ".");
}

static void import_legacy(Settings *s)
{
    char path[512];
    legacy_path(path, sizeof path);
    FILE *f = fopen(path, "r");
    if (!f) return;
    char key[64];
    float val;
    while (fscanf(f, "%63[^=]=%f\n", key, &val) == 2) {
        if (!(val > -1000 && val < 1000)) continue;
        int iv = (int)val;
        if (!strcmp(key, "terrain")) s->terrain = clampi(iv, 0, 3);
        else if (!strcmp(key, "wind")) s->wind = clampi(iv, 0, SET_STRONG);
        else if (!strcmp(key, "precip")) s->precip = clampi(iv, 0, SET_STRONG);
        else if (!strcmp(key, "damage")) s->damage = clampi((int)(val * 10 + 0.5f), 5, 20);
        else if (!strcmp(key, "wallBounce")) s->wallBounce = val != 0;
        else if (!strcmp(key, "sound")) s->muted = val == 0;
        else if (!strcmp(key, "p1")) s->seat[0] = iv >= 1 ? SEAT_CPU + STRAT_NEURAL : SEAT_HUMAN;
        else if (key[0] == 'p' && key[1] >= '2' && key[1] <= '4' && !key[2]) {
            int p = key[1] - '1';
            s->seat[p] = iv < 0 ? SEAT_OFF : iv == 0 ? SEAT_RANDOM
                       : SEAT_CPU + clampi(iv - 1, 0, STRAT_COUNT - 1);
        }
    }
    fclose(f);
}

static bool store_open(kilixstate_store *store)
{
    kilixstate_options options;
    kilixstate_options_init(&options);
    options.app_id = "bashed-earth";
    options.filename = "profile";
    options.max_payload = PROFILE_CAPACITY;
    return kilixstate_store_init(store, &options) == KILIXSTATE_OK;
}

void profile_load(void)
{
    profile_defaults(&G.settings, &G.records);
    if (G.headless) return;
    kilixstate_store store;
    bool loaded = false;
    if (store_open(&store)) {
        char text[PROFILE_CAPACITY];
        size_t size = 0;
        if (kilixstate_load(&store, text, sizeof text, &size) == KILIXSTATE_OK)
            loaded = profile_decode(text, size, &G.settings, &G.records);
        kilixstate_store_close(&store);
    }
    if (!loaded) import_legacy(&G.settings);
}

void profile_save(void)
{
    if (G.headless) return;
    char text[PROFILE_CAPACITY];
    size_t n = profile_encode(&G.settings, &G.records, text, sizeof text);
    if (n == 0) return;
    kilixstate_store store;
    if (!store_open(&store)) return;
    (void)kilixstate_save(&store, text, n);
    kilixstate_store_close(&store);
    G.profileDirty = false;
}

void profile_apply_settings(void)
{
    G.soundOn = !G.settings.muted;
    sound_set_enabled(G.soundOn);
    sound_set_volume(G.settings.volume, G.settings.music);
}

void options_load(void) { profile_load(); }
void options_save(void) { profile_save(); }

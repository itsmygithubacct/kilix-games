/* --unit-test: the rules tables, the economy, every weapon and world, the
 * campaign and the saved profile, all headless. */
#include "bashed_earth.h"
#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

static int failures, passes;

#define EXPECT(condition, label) do { \
    if (!(condition)) { printf("FAIL: %s\n", label); failures++; } \
    else { printf("PASS: %s\n", label); passes++; } \
} while (0)

static void fresh(unsigned seed)
{
    memset(&G, 0, sizeof G);
    profile_defaults(&G.settings, &G.records);
    srand(seed);
    frand_seed(seed * 2654435761u + 1);
    G.headless = true;
    G.W = 1000;
    G.H = 640;
    G.damageMultiplier = 1.0f;
    G.wallBounce = true;
    G.gravity = GRAVITY;
    G.pEnabled[0] = G.pEnabled[1] = true;
    G.pStrategy[0] = G.pStrategy[1] = G.pStrategy[2] = G.pStrategy[3] = -1;
}

/* Play to the end of the match; false if it never ends. */
static bool finish_match(long limit)
{
    for (long t = 0; t < limit && G.gameState != GS_GAMEOVER; t++) {
        game_tick();
        for (int i = 0; i < G.numPlayers; i++)
            if (isnan(G.tanks[i].x) || isnan(G.tanks[i].y) || G.tanks[i].hp < 0 ||
                G.tanks[i].hp > G.tanks[i].maxHp)
                return false;
    }
    return G.gameState == GS_GAMEOVER;
}

static void test_tables(void)
{
    bool fire = true, unique = true;
    for (int i = 0; i < FIREABLE_COUNT; i++) {
        fire &= weapon_is_fireable(FIREABLE[i]) && !WEAPONS[FIREABLE[i]].isItem && !WEAPONS[FIREABLE[i]].hidden;
        for (int j = 0; j < i; j++) unique &= FIREABLE[i] != FIREABLE[j];
    }
    EXPECT(fire && unique, "the weapon cycle holds each fireable weapon once");
    bool listed = true;
    for (int w = 0; w < WEAPON_COUNT; w++) {
        if (WEAPONS[w].hidden || WEAPONS[w].unlimited) continue;
        int seen = 0;
        for (int i = 0; i < STORE_ITEMS; i++) seen += STORE_ORDER[i] == w;
        listed &= seen == 1 && WEAPONS[w].cost > 0;
    }
    EXPECT(listed, "the shop lists every buyable weapon and item once, with a price");
    bool named = true;
    for (int w = 0; w < WEAPON_COUNT; w++)
        named &= WEAPONS[w].name && WEAPONS[w].name[0] && WEAPONS[w].icon >= 0 && WEAPONS[w].icon < 32;
    EXPECT(named, "every weapon has a name and an icon cell");
    bool neural = true;
    for (int i = 0; i < NEURAL_WEAPON_COUNT; i++) neural &= NEURAL_WEAPONS[i] < W_TRACER;
    EXPECT(neural, "the neural gunner's weapons keep their pre-2.0 indices");
    bool upg = true;
    for (int u = 0; u < UPG_COUNT; u++)
        for (int l = 0; l < UPG_MAX_LEVEL; l++)
            upg &= UPGRADES[u].cost[l] > 0 && (l == 0 || UPGRADES[u].cost[l] > UPGRADES[u].cost[l - 1]);
    EXPECT(upg, "upgrade levels cost more as they climb");
    bool biomes = true;
    for (int b = 0; b < BIOME_COUNT; b++) biomes &= BIOMES[b].gravity > 0.2f && BIOMES[b].name;
    EXPECT(biomes && BIOMES[TERRAIN_LUNAR].windless && BIOMES[TERRAIN_LUNAR].gravity < 0.75f,
           "every world has gravity; the Moon has less and no wind");
    for (int b = 0; b < CLASSIC_BIOMES; b++) biomes &= BIOMES[b].gravity == 1.0f;
    EXPECT(biomes, "the three classic worlds keep classic gravity");
    bool battles = true;
    for (int i = 0; i < CAMPAIGN_BATTLES; i++) {
        const Battle *b = &BATTLES[i];
        battles &= b->name && b->brief && b->biome >= 0 && b->biome < BIOME_COUNT &&
                   b->foes >= 1 && b->foes <= 3 && b->parRounds > 0 && b->reward > 0 &&
                   b->commander >= 0 && b->commander < STRAT_COUNT;
        for (int f = 0; f < b->foes; f++)
            battles &= b->foeStrategy[f] >= 0 && b->foeStrategy[f] < STRAT_COUNT &&
                       b->foeLevel[f] >= 0 && b->foeLevel[f] < DIFF_COUNT;
    }
    EXPECT(battles, "every campaign battle is well formed");
    bool all = true;
    for (int b = 0; b < BIOME_COUNT; b++) {
        bool seen = false;
        for (int i = 0; i < CAMPAIGN_BATTLES; i++) seen |= BATTLES[i].biome == b;
        all &= seen;
    }
    EXPECT(all, "the campaign visits all six worlds");
}

static void test_economy(void)
{
    fresh(5);
    game_reset_to_start();
    G.headless = false;
    G.pHuman[0] = true;
    G.pStrategy[1] = STRAT_BALANCED;
    game_start_from_menu();
    EXPECT(G.gameState == GS_STORE && G.storePlayer == 0, "a human seat shops first");
    int money = game_money_left(0);
    EXPECT(game_store_buy(0, W_MISSILE) && game_money_left(0) == money - WEAPONS[W_MISSILE].cost,
           "buying spends the price");
    EXPECT(!game_store_buy(0, W_NORMAL) && !game_store_buy(0, W_TRACER) && !game_store_buy(0, W_BOMBLET),
           "unlimited and hidden weapons are not for sale");
    EXPECT(game_store_refund(0, W_MISSILE) && game_money_left(0) == money && !game_store_refund(0, W_MISSILE),
           "a refund returns the price, once");
    G.wallets[0] = 1000000;
    for (int l = 0; l < UPG_MAX_LEVEL; l++) game_buy_upgrade(0, UPG_ARMOR);
    EXPECT(G.upgrades[0][UPG_ARMOR] == UPG_MAX_LEVEL && game_upgrade_cost(0, UPG_ARMOR) < 0 &&
           !game_buy_upgrade(0, UPG_ARMOR), "upgrades stop at their top level");
    EXPECT(game_damage_taken_scale(0) < game_damage_taken_scale(1) && game_damage_taken_scale(1) == 1.0f,
           "armour plate reduces the damage a tank takes");
    G.wallets[0] = 0;
    EXPECT(!game_store_buy(0, W_NUKE), "a buy you cannot afford is refused");
    game_store_reset();
    EXPECT(G.upgrades[0][UPG_ARMOR] == 0, "Z puts the shop back as it was");
}

/* Each fireable weapon, fired by a CPU tank, resolves and passes the turn. */
/* a shell the wind pins against a bouncing wall still comes down. Sky
 * Strike bombs fall with almost no sideways speed, so one dropped at the
 * wall into a gale used to bounce there for ever and hang the match. */
static void test_wall_pinned(void)
{
    static const int ws[] = { W_SKYSTRIKE, W_CLUSTER, W_NORMAL, W_MIRV };
    bool all = true;
    char label[96];
    for (int k = 0; k < (int)(sizeof ws / sizeof ws[0]); k++)
        for (int shot = 0; shot < 6; shot++) {
            int w = ws[k];
            fresh(700 + (unsigned)(k * 10 + shot));
            G.terrainSetting = TERRAIN_GRASS + 1;
            game_reset_to_start();
            game_start_from_menu();
            for (int t = 0; t < 200 && G.gameState != GS_PLAYING; t++) game_tick();
            G.pendingAIStart = G.pendingAIFire = 0;
            G.wallBounce = true;
            Tank *me = &G.tanks[G.currentPlayer];
            bool left = me->x < G.W / 2;
            me->x = left ? 26.0f : (float)G.W - 26;  /* parked beside the wall */
            me->y = terrain_get_height(me->x);
            G.wind = left ? -10 : 10;                  /* blowing into it */
            G.ammo[G.currentPlayer][w] = 3;
            game_select_weapon(w);
            int lean = 90 + shot * 12;                 /* 90..150 degrees toward the wall */
            me->angle = left ? lean : 180 - lean;
            me->power = 18 + shot * 6;
            game_fire();
            long t = 0;
            while (t < 60L * 120 && (G.gameState == GS_ANIMATING || G.gameState == GS_TURN_ENDING)) { game_tick(); t++; }
            bool ok = G.gameState != GS_ANIMATING;
            if (!ok) {
                snprintf(label, sizeof label, "a %s fired at %d degrees into the wall comes down",
                         WEAPONS[w].name, (int)me->angle);
                EXPECT(false, label);
            }
            all &= ok;
        }
    EXPECT(all, "shells and bombs pinned against a wall by the wind come down");
}

static void test_weapons(void)
{
    bool all = true;
    char label[96];
    for (int i = 0; i < FIREABLE_COUNT; i++) {
        int w = FIREABLE[i];
        fresh(100 + (unsigned)i);
        G.terrainSetting = TERRAIN_GRASS + 1;
        game_reset_to_start();
        game_start_from_menu();
        for (int t = 0; t < 200 && G.gameState != GS_PLAYING; t++) game_tick();
        G.pendingAIStart = G.pendingAIFire = 0;
        Tank *me = &G.tanks[G.currentPlayer];
        G.ammo[G.currentPlayer][w] = 3;
        game_select_weapon(w);
        me->angle = me->x < G.W / 2 ? 55 : 125;
        me->power = 55;
        int shooter = G.currentPlayer;
        game_fire();
        long t = 0;
        while (t < 60L * 60 && (G.gameState == GS_ANIMATING || G.gameState == GS_TURN_ENDING)) { game_tick(); t++; }
        bool ok = G.gameState == GS_PLAYING || G.gameState == GS_GAMEOVER;
        ok &= G.gameState == GS_GAMEOVER || G.currentPlayer != shooter || G.numPlayers == 1;
        if (!ok) {
            snprintf(label, sizeof label, "the %s resolves and the turn passes", WEAPONS[w].name);
            EXPECT(false, label);
        }
        all &= ok;
    }
    EXPECT(all, "every fireable weapon resolves and the turn passes");

    /* the Lance is instant and hits along its line */
    fresh(77);
    G.terrainSetting = TERRAIN_SAND + 1;
    game_reset_to_start();
    game_start_from_menu();
    for (int t = 0; t < 200 && G.gameState != GS_PLAYING; t++) game_tick();
    G.pendingAIStart = G.pendingAIFire = 0;
    int me = G.currentPlayer, foe = me == 0 ? 1 : 0;
    Tank *a = &G.tanks[me], *b = &G.tanks[foe];
    b->x = a->x + 120 < G.W - 20 ? a->x + 120 : a->x - 120;
    b->y = a->y;
    float dx = b->x - a->x, dy = (a->y - TANK_HEIGHT / 2.0f) - (b->y - TANK_HEIGHT / 2.0f);
    a->angle = atan2f(dy, dx) * 180.0f / (float)M_PI;
    if (a->angle < 0) a->angle += 360;
    G.ammo[me][W_LANCE] = 1;
    game_select_weapon(W_LANCE);
    int hp = b->hp;
    game_fire();
    for (int t = 0; t < 30; t++) game_tick();
    EXPECT(b->hp < hp, "the Lance hits a tank in its line at once");

    /* Repair Kit and Fuel */
    fresh(78);
    game_reset_to_start();
    game_start_from_menu();
    for (int t = 0; t < 200 && G.gameState != GS_PLAYING; t++) game_tick();
    G.pendingAIStart = G.pendingAIFire = 0;
    me = G.currentPlayer;
    G.tanks[me].isAI = false;
    G.tanks[me].hp = 40;
    G.ammo[me][W_REPAIR] = 2;
    EXPECT(game_use_repair() && G.tanks[me].hp == 40 + REPAIR_HP && G.ammo[me][W_REPAIR] == 1,
           "a Repair Kit restores armour");
    EXPECT(!game_use_repair(), "only once a turn");
    G.ammo[me][W_FUEL] = 0;
    G.tanks[me].fuel = 0;
    EXPECT(!game_drive(1), "no Fuel, no driving");
    G.ammo[me][W_FUEL] = 1;
    float x0 = G.tanks[me].x;
    int moved = 0;
    int dir = G.tanks[me].x < G.W / 2 ? 1 : -1;
    for (int i = 0; i < 400; i++) moved += game_drive(dir);
    EXPECT(moved > 0 && moved <= FUEL_PER_CAN && G.tanks[me].x != x0 && G.ammo[me][W_FUEL] == 0,
           "a Fuel can drives a limited way");
}

static void test_terrain(void)
{
    fresh(9);
    G.W = 0;
    G.gameState = GS_STORE;
    game_launch();
    EXPECT(G.gameState == GS_START && G.screen == SCR_TITLE,
           "invalid terrain size returns to the title");

    fresh(9);
    G.terrainSetting = TERRAIN_GRASS + 1;
    game_reset_to_start();
    game_start_from_menu();
    const uint8_t *live = terrain_grid();
    uint32_t version = terrain_revision();
    float sample = 0;
    EXPECT(live && !terrain_generate(1, 1, NULL) &&
           !terrain_generate(TERRAIN_MAX_DIMENSION + 1, 1, &sample) &&
           !terrain_generate(1, 0, &sample) &&
           terrain_grid() == live && terrain_revision() == version,
           "rejected terrain leaves the live grid untouched");
    float x = (float)G.W / 2, ground = terrain_get_height(x);
    terrain_remove_radius(x, ground + 20, 30);
    terrain_add_material(x, ground + 10, 12, M_WATER);
    int water = terrain_count_material(x, ground + 10, 14, M_WATER);
    terrain_freeze(x, ground + 10, 20);
    EXPECT(water > 0 && terrain_count_material(x, ground + 10, 14, M_WATER) == 0 &&
           terrain_count_material(x, ground + 10, 20, M_ICE) > 0, "Frost turns water to ice");
    terrain_remove_radius(x, ground + 20, 30);
    terrain_add_material(x - 6, ground + 14, 7, M_LAVA);
    terrain_add_material(x + 6, ground + 14, 7, M_WATER);
    for (int i = 0; i < 120; i++) terrain_update();
    float rx[8], ry[8];
    int reactions = terrain_take_reactions(rx, ry, 8);
    EXPECT(terrain_count_material(x, ground + 14, 26, M_OBSIDIAN) > 0 && reactions > 0,
           "lava meeting water sets into obsidian");
    int hard = terrain_count_material(x, ground + 40, 6, M_ROCK);
    (void)hard;
    terrain_remove_radius(x, ground + 60, 12);
    terrain_add_material(x, ground + 60, 10, M_ROCK);
    int rock = terrain_count_material(x, ground + 60, 10, M_ROCK);
    terrain_remove_radius(x + 30, ground + 60, 30);
    EXPECT(terrain_count_material(x, ground + 60, 10, M_ROCK) > rock / 3, "hard rock survives the edge of a blast");
}

static void test_worlds(void)
{
    bool all = true;
    char label[96];
    for (int b = 0; b < BIOME_COUNT; b++) {
        fresh(300 + (unsigned)b);
        G.terrainSetting = b + 1;
        G.precipSetting = SET_MEDIUM;
        G.stormSetting = 1;
        G.pEnabled[2] = true;
        game_reset_to_start();
        game_start_from_menu();
        bool ok = G.terrainType == b && fabsf(G.gravity - GRAVITY * BIOMES[b].gravity) < 1e-6f;
        ok &= !BIOMES[b].windless || (G.wind == 0 && !G.storm);
        ok &= finish_match(60L * 60 * 30);
        if (!ok) {
            printf("  state=%d frame=%d round=%d hp:", G.gameState, G.frameCount, G.roundCount);
            for (int i = 0; i < G.numPlayers; i++)
                printf(" %d/%d@%.0f,%.0f", G.tanks[i].hp, G.tanks[i].maxHp, G.tanks[i].x, G.tanks[i].y);
            printf("\n");
        }
        snprintf(label, sizeof label, "a three-tank match on %s plays to the end", BIOMES[b].name);
        EXPECT(ok, label);
        all &= ok;
    }
    (void)all;
}

static void test_difficulty(void)
{
    /* the same duel, CPU skill applied to seat 1 only: Expert should do
     * better than Easy over a handful of fixed seeds */
    int wins[2] = { 0, 0 };
    static const int LEVELS[2] = { DIFF_EASY, DIFF_EXPERT };
    for (int l = 0; l < 2; l++)
        for (int k = 0; k < 6; k++) {
            fresh(500 + (unsigned)k);
            G.pStrategy[0] = STRAT_BALANCED;
            G.pStrategy[1] = STRAT_BALANCED;
            G.terrainSetting = TERRAIN_GRASS + 1;
            game_reset_to_start();
            game_start_from_menu();
            G.seatLevel[0] = DIFF_NORMAL;
            G.seatLevel[1] = LEVELS[l];
            if (finish_match(60L * 60 * 30) && G.lastWinnerId == 1) wins[l]++;
        }
    char label[96];
    snprintf(label, sizeof label, "Expert beats Normal more often than Easy does (%d vs %d of 6)", wins[1], wins[0]);
    EXPECT(wins[1] > wins[0], label);
}

static void test_campaign(void)
{
    fresh(11);
    campaign_new();
    EXPECT(G.records.campaignActive && G.records.campWallet > 0 && G.records.campaignReached == 1,
           "a new campaign opens the first battle with a war chest");
    EXPECT(campaign_stars(0, false, 100, 100, 1) == 0 && campaign_stars(0, true, 10, 100, 99) == 1 &&
           campaign_stars(0, true, 60, 100, 99) == 2 && campaign_stars(0, true, 60, 100, 1) == 3,
           "stars: the win, half armour, and par");
    campaign_start_battle(0);
    EXPECT(G.mode == MODE_CAMPAIGN && G.numPlayers == 1 + BATTLES[0].foes &&
           G.terrainType == BATTLES[0].biome, "a battle seats its foes on its world");
    EXPECT(G.gameState == GS_PLAYING || G.gameState == GS_ANIMATING || G.gameState == GS_STORE,
           "and opens the shop (headless: launches)");
    int wallet = G.records.campWallet;
    /* lose: nothing is kept */
    G.lastWinnerId = 1;
    campaign_battle_over();
    EXPECT(G.records.campaignReached == 1 && G.records.campWallet == wallet && G.records.stars[0] == 0,
           "a lost battle changes nothing, so a retry is fair");
    /* win */
    G.lastWinnerId = 0;
    G.tanks[0].hp = G.tanks[0].maxHp;
    G.roundCount = 0;
    G.wallets[0] = 1234;
    G.ammo[0][W_MISSILE] = 4;
    G.upgrades[0][UPG_GYRO] = 2;
    campaign_battle_over();
    EXPECT(G.records.campaignReached == 2 && G.records.stars[0] == 3 &&
           G.records.campWallet == 1234 + BATTLES[0].reward && G.records.campAmmo[W_MISSILE] == 4 &&
           G.records.campUpgrades[UPG_GYRO] == 2, "a won battle unlocks the next and keeps cash, ammo and upgrades");
    campaign_start_battle(1);
    EXPECT(G.upgrades[0][UPG_GYRO] == 2 && (G.ammo[0][W_MISSILE] >= 4 || G.purchases[0][W_MISSILE] >= 4 ||
                                            G.carry[0][W_MISSILE] == 4),
           "the next battle starts with them");
}

/* the whole campaign, played headless by CPUs in both chairs, ends. It
 * was about 40% of --unit-test's time, so it is its own mode
 * (--campaign-test, run by make test-slow) and make test skips it */
static void test_campaign_sweep(void)
{
    char label[96];
    for (int b = 0; b < CAMPAIGN_BATTLES; b++) {
        fresh(700 + (unsigned)b);
        campaign_new();
        campaign_start_battle(b);
        bool ends = finish_match(60L * 60 * 40);
        snprintf(label, sizeof label, "campaign battle %d (%s) plays to the end", b + 1, BATTLES[b].name);
        EXPECT(ends, label);
    }
}

int campaign_test(void)
{
    setvbuf(stdout, NULL, _IONBF, 0);
    test_campaign_sweep();
    printf("%s: %d passed, %d failed\n", failures ? "FAIL" : "PASS", passes, failures);
    return failures ? 1 : 0;
}

static void test_profile(void)
{
    Settings s, s2;
    Records r, r2;
    profile_defaults(&s, &r);
    s.volume = 3; s.music = 7; s.muted = true; s.cpuLevel = DIFF_EXPERT; s.shake = false;
    s.backdrop = BACKDROP_PLAIN; s.seat[1] = SEAT_CPU + STRAT_NEURAL; s.seat[3] = SEAT_HUMAN;
    s.terrain = 5; s.series = 7; s.damage = 15;
    r.matches = 12; r.wins = 7; r.kills = 30; r.bestHit = 88; r.campaignReached = 4;
    r.stars[0] = 3; r.stars[2] = 1; r.campaignActive = true; r.campWallet = 4321;
    r.campAmmo[W_SEEKER] = 2; r.campUpgrades[UPG_TREADS] = 1;
    char text[8192];
    size_t n = profile_encode(&s, &r, text, sizeof text);
    EXPECT(n > 0 && profile_decode(text, n, &s2, &r2), "the profile encodes and decodes");
    EXPECT(s2.volume == 3 && s2.music == 7 && s2.muted && s2.cpuLevel == DIFF_EXPERT && !s2.shake &&
           s2.backdrop == BACKDROP_PLAIN && s2.seat[1] == SEAT_CPU + STRAT_NEURAL && s2.seat[3] == SEAT_HUMAN &&
           s2.terrain == 5 && s2.series == 7 && s2.damage == 15, "settings survive the round trip");
    EXPECT(r2.matches == 12 && r2.wins == 7 && r2.kills == 30 && r2.bestHit == 88 && r2.campaignReached == 4 &&
           r2.stars[0] == 3 && r2.stars[2] == 1 && r2.campaignActive && r2.campWallet == 4321 &&
           r2.campAmmo[W_SEEKER] == 2 && r2.campUpgrades[UPG_TREADS] == 1, "records and the campaign survive it");
    EXPECT(!profile_decode("hello", 5, &s2, &r2), "a foreign file is refused");
    const char *hostile = "bashed-earth-profile 1\nvolume 99\ncpu -4\nseats 9 -9 50 1\nstars 7 7\n"
                          "camp_ammo 999 5\ncamp_ammo 25 3\ncamp_wallet -50\nreached 400\nbogus line here\n";
    EXPECT(profile_decode(hostile, strlen(hostile), &s2, &r2) && s2.volume == 10 && s2.cpuLevel == 0 &&
           s2.seat[0] >= SEAT_HUMAN && s2.seat[1] == SEAT_OFF && r2.stars[0] == 3 &&
           r2.campAmmo[W_BOMBLET] == 0 && r2.campWallet == 0 && r2.campaignReached == CAMPAIGN_BATTLES,
           "out-of-range values are clamped, unknown lines ignored");
    char small[16];
    EXPECT(profile_encode(&s, &r, small, sizeof small) == 0, "encoding into too small a buffer fails cleanly");
}

static void test_determinism(void)
{
    int winners[2], ticks[2];
    for (int k = 0; k < 2; k++) {
        fresh(4242);
        G.pEnabled[2] = true;
        G.randomBiomes = BIOME_COUNT;
        G.stormSetting = 2;
        game_reset_to_start();
        game_start_from_menu();
        int t = 0;
        while (t < 60 * 60 * 30 && G.gameState != GS_GAMEOVER) { game_tick(); t++; }
        winners[k] = G.lastWinnerId;
        ticks[k] = t;
    }
    EXPECT(winners[0] == winners[1] && ticks[0] == ticks[1], "the same seed plays the same match");
}

/* nothing loose hangs in the air once the weather stops: no grain, and no
 * sliver of hard stone left floating by a blast for grains to pile on */
static void test_settling(void)
{
    bool all = true;
    char label[96];
    for (int b = 0; b < BIOME_COUNT; b++) {
        fresh(900 + (unsigned)b);
        G.terrainSetting = b + 1;
        G.precipSetting = SET_STRONG;
        game_reset_to_start();
        game_start_from_menu();
        for (int t = 0; t < 1500; t++) game_tick();     /* shells, storms and all */
        G.precipBudget = 0;
        for (int t = 0; t < 900; t++) { G.pendingAIStart = G.pendingAIFire = 0; game_tick(); }
        int gw, gh, floating = 0;
        terrain_size(&gw, &gh);
        const uint8_t *g = terrain_grid();
        for (int y = 0; y + 1 < gh; y++)
            for (int x = 0; x < gw; x++) {
                uint8_t c = g[y * gw + x];
                if ((c == M_ASH || c == M_SNOW || c == M_SAND_LIGHT || c == M_REGOLITH || c == M_OBSIDIAN) &&
                    g[(y + 1) * gw + x] == 0)
                    floating++;
            }
        snprintf(label, sizeof label, "loose grains settle on %s (%d left hanging)", BIOMES[b].name, floating);
        EXPECT(floating == 0, label);
        all &= floating == 0;
    }
    (void)all;
}

int unit_test(void)
{
    setvbuf(stdout, NULL, _IONBF, 0);
    const char *only = getenv("BASHED_EARTH_UNIT");   /* run one group while debugging */
#define RUN(fn) do { if (!only || strstr(#fn, only)) fn(); } while (0)
    RUN(test_tables);
    RUN(test_economy);
    RUN(test_weapons);
    RUN(test_terrain);
    RUN(test_worlds);
    RUN(test_settling);
    RUN(test_wall_pinned);
    RUN(test_difficulty);
    RUN(test_campaign);
    RUN(test_profile);
    RUN(test_determinism);
#undef RUN
    printf("%s: %d passed, %d failed\n", failures ? "FAIL" : "PASS", passes, failures);
    return failures ? 1 : 0;
}

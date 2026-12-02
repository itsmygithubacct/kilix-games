/* The campaign: twelve battles across the six biomes. Your tank keeps its
 * cash, ammunition and upgrades from battle to battle; losing a battle
 * restores what you had before it, so a retry is always fair. Each battle
 * awards up to three stars: the win, finishing with half your armour, and
 * winning within the battle's par rounds. */
#include "bashed_earth.h"
#include <stdio.h>
#include <string.h>

#define S(x) STRAT_##x
#define D(x) DIFF_##x

const Battle BATTLES[CAMPAIGN_BATTLES] = {
    { "Green Valley",
      "Major Moss runs the valley drills. Land a few shells on his practice tank.",
      TERRAIN_GRASS, 1, { S(BALANCED) }, { D(EASY) }, SET_LIGHT, SET_NONE, false,
      0, 3500, 3000, 6, S(BALANCED) },
    { "Lakeside Rumble",
      "Two crews dug in by the lakes, and the rain is coming. Bring a Raft.",
      TERRAIN_GRASS, 2, { S(DEFENSIVE), S(TRICKSTER) }, { D(EASY), D(EASY) },
      SET_LIGHT, SET_MEDIUM, false, 0, 5000, 3500, 8, S(DEFENSIVE) },
    { "Dune Sea",
      "Captain Kestrel waits behind the dunes. Sand slides into every crater.",
      TERRAIN_SAND, 1, { S(TACTICAL) }, { D(NORMAL) }, SET_MEDIUM, SET_NONE, false,
      0, 7000, 4000, 7, S(TACTICAL) },
    { "Glass Flats",
      "Open desert, howling wind. Marshal Brannoc likes it loud.",
      TERRAIN_SAND, 2, { S(AGGRESSIVE), S(BALANCED) }, { D(NORMAL), D(NORMAL) },
      SET_STRONG, SET_NONE, false, 0, 8000, 4500, 9, S(AGGRESSIVE) },
    { "Frostbite Ridge",
      "Snow on ice. Cut the ice loose and the whole ridge comes down.",
      TERRAIN_ICE, 2, { S(DEFENSIVE), S(TACTICAL) }, { D(NORMAL), D(NORMAL) },
      SET_MEDIUM, SET_MEDIUM, false, 0, 9000, 5000, 9, S(DEFENSIVE) },
    { "Aurora Station",
      "Three crews and a thunderstorm under the northern lights.",
      TERRAIN_ICE, 3, { S(TRICKSTER), S(BALANCED), S(AGGRESSIVE) },
      { D(NORMAL), D(NORMAL), D(NORMAL) }, SET_MEDIUM, SET_LIGHT, true,
      0, 9000, 6000, 12, S(TRICKSTER) },
    { "Red Spires",
      "Sandstone mesas banded with hard rock. Kestrel's best gunners hold the high ground.",
      TERRAIN_CANYON, 2, { S(TACTICAL), S(BALANCED) }, { D(HARD), D(HARD) },
      SET_MEDIUM, SET_NONE, false, 0, 10000, 6000, 9, S(TACTICAL) },
    { "Thunder Gorge",
      "Lightning loves the tall spires. So does Brannoc.",
      TERRAIN_CANYON, 2, { S(AGGRESSIVE), S(TRICKSTER) }, { D(HARD), D(HARD) },
      SET_MEDIUM, SET_LIGHT, true, 0, 11000, 6500, 9, S(AGGRESSIVE) },
    { "Ash Fields",
      "Ash falls on basalt and the lava pools glow. Do not park in them.",
      TERRAIN_VOLCANIC, 2, { S(DEFENSIVE), S(BALANCED) }, { D(HARD), D(HARD) },
      SET_LIGHT, SET_MEDIUM, false, 1, 12000, 7000, 10, S(DEFENSIVE) },
    { "The Caldera",
      "Three armoured crews on the rim of a live volcano, under a storm.",
      TERRAIN_VOLCANIC, 3, { S(AGGRESSIVE), S(TACTICAL), S(TRICKSTER) },
      { D(HARD), D(HARD), D(HARD) }, SET_MEDIUM, SET_LIGHT, true, 1, 12000, 8000, 12,
      S(AGGRESSIVE) },
    { "Sea of Quiet",
      "Half gravity and no air. Shells fly twice as far; aim low.",
      TERRAIN_LUNAR, 2, { S(TACTICAL), S(BALANCED) }, { D(EXPERT), D(EXPERT) },
      SET_NONE, SET_NONE, false, 2, 14000, 9000, 10, S(BALANCED) },
    { "Last Light",
      "Unit SYNAPSE commands the far side of the Moon. End this.",
      TERRAIN_LUNAR, 3, { S(NEURAL), S(AGGRESSIVE), S(TACTICAL) },
      { D(EXPERT), D(EXPERT), D(EXPERT) }, SET_NONE, SET_NONE, false, 2, 16000, 15000, 12,
      S(NEURAL) },
};

#undef S
#undef D

void campaign_new(void)
{
    Records *r = &G.records;
    r->campaignActive = true;
    r->campWallet = 8000;
    memset(r->campAmmo, 0, sizeof r->campAmmo);
    memset(r->campUpgrades, 0, sizeof r->campUpgrades);
    if (r->campaignReached < 1) r->campaignReached = 1;
}

void campaign_start_battle(int b)
{
    if (b < 0 || b >= CAMPAIGN_BATTLES) return;
    const Battle *bt = &BATTLES[b];
    if (!G.records.campaignActive) campaign_new();

    G.mode = MODE_CAMPAIGN;
    G.campaignBattle = b;
    for (int i = 0; i < MAX_PLAYERS; i++) {
        G.pEnabled[i] = i <= bt->foes;
        G.pHuman[i] = i == 0;
        G.pStrategy[i] = i > 0 && i <= bt->foes ? bt->foeStrategy[i - 1] : -1;
    }
    G.terrainSetting = bt->biome + 1;
    G.windSetting = bt->wind;
    G.precipSetting = bt->precip;
    G.stormSetting = bt->storm ? 1 : 0;
    G.damageMultiplier = 1.0f;
    G.wallBounce = true;
    G.seriesLength = 1;
    if (!game_build_seats()) return;

    for (int i = 0; i < G.numPlayers; i++) {
        memset(G.carry[i], 0, sizeof G.carry[i]);
        memset(G.upgrades[i], 0, sizeof G.upgrades[i]);
        G.carry[i][W_NORMAL] = 999;
        G.matchWins[i] = 0;
        if (i == 0) {
            G.wallets[i] = G.records.campWallet;
            for (int w = 0; w < WEAPON_COUNT; w++)
                if (!WEAPONS[w].unlimited && !WEAPONS[w].hidden)
                    G.carry[i][w] = G.records.campAmmo[w] < 0 ? 0 : G.records.campAmmo[w];
            for (int u = 0; u < UPG_COUNT; u++)
                G.upgrades[i][u] = G.records.campUpgrades[u] < 0 ? 0
                                 : G.records.campUpgrades[u] > UPG_MAX_LEVEL ? UPG_MAX_LEVEL
                                 : G.records.campUpgrades[u];
        } else {
            G.wallets[i] = bt->foeBudget;
            G.seatLevel[i] = bt->foeLevel[i - 1];
            G.upgrades[i][UPG_ARMOR] = bt->foeArmor;
        }
    }
    /* the briefing's commander leads the first foe */
    if (G.numPlayers > 1 && bt->commander == G.tanks[1].strategy) {
        const char *c = AI_STRATEGIES[bt->commander].commander;
        const char *space = strrchr(c, ' ');
        snprintf(G.tanks[1].name, sizeof G.tanks[1].name, "%s", space ? space + 1 : c);
    }
    G.matchNumber = 1;
    G.lastWinnerId = -1;
    G.seriesOver = false;
    G.terrainType = bt->biome;
    G.screen = SCR_NONE;
    game_open_store();
}

int campaign_stars(int battle, bool won, int hpLeft, int maxHp, int rounds)
{
    if (!won || battle < 0 || battle >= CAMPAIGN_BATTLES) return 0;
    int stars = 1;
    if (maxHp > 0 && hpLeft * 2 >= maxHp) stars++;
    if (rounds <= BATTLES[battle].parRounds) stars++;
    return stars;
}

void campaign_battle_over(void)
{
    int b = G.campaignBattle;
    if (b < 0 || b >= CAMPAIGN_BATTLES || G.numPlayers < 1) return;
    Records *r = &G.records;
    bool won = G.lastWinnerId == 0;
    if (!won) return;                    /* a retry starts from the old save */
    int stars = campaign_stars(b, true, G.tanks[0].hp, G.tanks[0].maxHp, G.roundCount + 1);
    if (stars > r->stars[b]) r->stars[b] = (uint8_t)stars;
    if (r->campaignReached < b + 2) r->campaignReached = b + 2 > CAMPAIGN_BATTLES ? CAMPAIGN_BATTLES : b + 2;
    if (b == CAMPAIGN_BATTLES - 1) r->campaignDone = true;
    r->campWallet = G.wallets[0] + BATTLES[b].reward;
    for (int w = 0; w < WEAPON_COUNT; w++)
        r->campAmmo[w] = WEAPONS[w].unlimited || WEAPONS[w].hidden ? 0 : G.ammo[0][w];
    for (int u = 0; u < UPG_COUNT; u++) r->campUpgrades[u] = G.upgrades[0][u];
    r->campaignWins++;
    G.profileDirty = true;
}

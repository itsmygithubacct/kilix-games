/* Weapon, upgrade, biome, AI and colour data tables. */
#include "bashed_earth.h"

const Weapon WEAPONS[WEAPON_COUNT] = {
    [W_NORMAL]  = { "Pea Shell",    30, 30,    0, 0xffffff, .unlimited = true, .icon = 0,
                    .blurb = "free, never runs out",
                    .about = "The trusty standard round. Small blast, endless supply." },
    [W_MISSILE] = { "Shell",        42, 40,  250, 0xcccccc, .icon = 1, .blurb = "42 dmg",
                    .about = "A proper high-explosive shell. The workhorse." },
    [W_BIG]     = { "Heavy Shell",  60, 55,  500, 0xff8800, .icon = 2, .blurb = "60 dmg, wide",
                    .about = "Thick casing, big charge, a crater to match." },
    [W_NUKE]    = { "Sunburst",     96, 90, 2000, 0xff3030, .icon = 3, .blurb = "96 dmg, huge blast",
                    .about = "Turns a hillside into a valley. Stand well back." },
    [W_TRIPLE]  = { "Tri-Shot",     24, 28,  600, 0x88ccff, .spread = 12, .icon = 4,
                    .blurb = "3x24 dmg spread",
                    .about = "Three shells fanned apart: hard to miss with." },
    [W_BOUNCY]  = { "Skipper",      36, 32,  400, 0xff44ff, .bounces = 4, .icon = 5,
                    .blurb = "36 dmg, bounces 4x",
                    .about = "Skips off the ground up to four times before it pops." },
    [W_ROLLER]  = { "Rumbler",      50, 40,  700, 0x4ade80, .roller = true, .icon = 6,
                    .blurb = "50 dmg, rolls downhill",
                    .about = "Lands, then rolls downhill into whoever is dug in below." },
    [W_DRILL]   = { "Auger",        48, 22,  800, 0x9a9a9a, .drillDepth = 70, .icon = 7,
                    .blurb = "48 dmg, tunnels deep",
                    .about = "Bores deep into the ground, then detonates underneath." },
    [W_DIGGER]  = { "Burrower",     12, 15,  350, 0xa0522d, .digger = true, .icon = 8,
                    .blurb = "digs a wide tunnel",
                    .about = "Carves a wide tunnel. Dig yourself out, or a foe out of cover." },
    [W_NAPALM]  = { "Firegel",      18, 35, 1200, 0xff6600, .fire = true, .icon = 9,
                    .blurb = "18 dmg + burning fire",
                    .about = "Splashes burning gel that creeps downhill. Water puts it out." },
    [W_DIRT]    = { "Mound",         0, 45,  300, 0x5a8f3c, .addTerrain = true, .icon = 10,
                    .blurb = "adds terrain",
                    .about = "Drops a ball of earth: a wall for you, a grave for them." },
    [W_MIRV]    = { "Splitter",     30, 30, 1500, 0xff00ff, .mirv = true, .icon = 11,
                    .blurb = "splits in 3 at apex",
                    .about = "Splits into three warheads at the top of its arc." },
    [W_RAFT]    = { "Raft",          0,  0,  800, 0x8b5a2b, .isRaft = true, .isItem = true, .icon = 12,
                    .blurb = "float on water",
                    .about = "Deploys by itself when your tank sinks in water." },
    [W_PARACHUTE]={ "Chute",         0,  0,  600, 0xe85d3d, .isParachute = true, .isItem = true,
                    .icon = 13, .blurb = "negates fall damage",
                    .about = "Opens by itself when your tank falls. No fall damage." },
    [W_SHIELD]  = { "Shield",        0,  0, 2000, 0x4488ff, .isShield = true, .isItem = true,
                    .icon = 14, .blurb = "blocks one hit",
                    .about = "An energy bubble that swallows one hit or one hard landing." },
    [W_TRACER]  = { "Tracer",        0,  0,    0, 0x9ae6ff, .unlimited = true, .icon = 15,
                    .blurb = "free, no damage, shows its path",
                    .about = "A harmless marker round. Its whole flight path stays on screen." },
    [W_CLUSTER] = { "Cluster",      20, 22,  900, 0xffd166, .icon = 16,
                    .blurb = "bursts into 6 bomblets",
                    .about = "Bursts on impact and throws six bomblets across the area." },
    [W_SEEKER]  = { "Seeker",       40, 32, 1100, 0x5eead4, .icon = 17,
                    .blurb = "40 dmg, homes after apex",
                    .about = "After the top of its arc it steers toward the nearest foe." },
    [W_LANCE]   = { "Lance",        45, 18, 1400, 0xff4dd2, .icon = 18,
                    .blurb = "45 dmg straight beam",
                    .about = "A beam along the barrel: no arc, no wind. Cuts through hills." },
    [W_TREMOR]  = { "Tremor",       22, 110, 1000, 0xc08552, .icon = 19,
                    .blurb = "quake: cracks the ground",
                    .about = "Shakes the ground apart. Hills slump, tanks tumble and fall." },
    [W_SKYSTRIKE]={ "Sky Strike",   30, 26, 1800, 0xfacc15, .icon = 20,
                    .blurb = "5 bombs from above",
                    .about = "A flare shell. Where it lands, five bombs fall from the sky." },
    [W_FROST]   = { "Frost",        20, 60,  600, 0xbfe9ff, .icon = 21,
                    .blurb = "freezes water and lava",
                    .about = "Freezes water to ice and lava to stone, and crusts the ground." },
    [W_WARP]    = { "Warp",          0,  0,  900, 0xa78bfa, .icon = 22,
                    .blurb = "teleports you to impact",
                    .about = "Your tank reappears wherever this shell lands." },
    [W_FUEL]    = { "Fuel",          0,  0,  300, 0xf97316, .isItem = true, .icon = 23,
                    .blurb = "drive with A / D",
                    .about = "One can drives your tank about five tank-lengths. Drive with A / D." },
    [W_REPAIR]  = { "Repair Kit",    0,  0, 1200, 0x22c55e, .isItem = true, .icon = 24,
                    .blurb = "+35 HP, press R",
                    .about = "Patch up 35 HP on your turn. Using it does not end the turn." },
    [W_BOMBLET] = { "Bomblet",      18, 20,    0, 0xffd166, .hidden = true, .icon = 16,
                    .blurb = "", .about = "" },
};

/* Fireable weapons in the Tab-cycle order; the first twelve are the
 * neural gunner's. */
const int FIREABLE[FIREABLE_COUNT] = {
    W_NORMAL, W_MISSILE, W_BIG, W_TRIPLE, W_BOUNCY, W_ROLLER, W_DIGGER, W_DRILL,
    W_NAPALM, W_DIRT, W_MIRV, W_NUKE,
    W_TRACER, W_CLUSTER, W_SEEKER, W_LANCE, W_TREMOR, W_SKYSTRIKE, W_FROST, W_WARP,
};

bool weapon_is_fireable(int w)
{
    return w >= 0 && w < WEAPON_COUNT && !WEAPONS[w].isItem && !WEAPONS[w].hidden;
}

const Upgrade UPGRADES[UPG_COUNT] = {
    [UPG_ARMOR]  = { "Armor Plate",   "Each level takes 8% off every hit you suffer.",
                     { 1500, 3000, 5000 }, 0x94a3b8 },
    [UPG_GYRO]   = { "Gyro Sight",    "Each level lengthens the aiming guide.",
                     { 800, 1600, 3000 }, 0x5eead4 },
    [UPG_TREADS] = { "Heavy Treads",  "Fuel goes 50% further per level; climb steeper slopes.",
                     { 700, 1400, 2500 }, 0xf97316 },
    [UPG_SHOCKS] = { "Shock Springs", "Each level takes 30% off fall damage.",
                     { 600, 1200, 2000 }, 0xfacc15 },
};

const char *const DIFF_NAMES[DIFF_COUNT] = {
    [DIFF_EASY] = "Easy", [DIFF_NORMAL] = "Normal", [DIFF_HARD] = "Hard", [DIFF_EXPERT] = "Expert" };
const int DIFF_ORDER[DIFF_COUNT] = { DIFF_EASY, DIFF_NORMAL, DIFF_HARD, DIFF_EXPERT };

/* buy[]: desired stock per weapon. priority[]: firing order, -1 terminated.
 * The shopping loop walks weapons by index, so the pre-2.0 lists still fill
 * the first budget; the newer weapons come with later, richer budgets. */
const AIStrategy AI_STRATEGIES[STRAT_COUNT] = {
    [STRAT_AGGRESSIVE] = { "Aggressive", 0.75f,
        .buy = { [W_NUKE]=2, [W_MIRV]=3, [W_BIG]=8, [W_MISSILE]=15,
                 [W_CLUSTER]=3, [W_SKYSTRIKE]=2 },
        .priority = { W_NUKE, W_SKYSTRIKE, W_MIRV, W_CLUSTER, W_BIG, W_MISSILE, W_TRIPLE,
                      W_NORMAL, -1 },
        .commander = "Marshal Brannoc", .motto = "Bigger booms solve most problems." },
    [STRAT_DEFENSIVE] = { "Defensive", 0.60f,
        .buy = { [W_DIRT]=10, [W_DIGGER]=8, [W_BIG]=5, [W_MISSILE]=10, [W_FROST]=3, [W_REPAIR]=1 },
        .priority = { W_DIRT, W_BIG, W_MISSILE, W_NAPALM, W_DRILL, W_FROST, W_NORMAL, -1 },
        .commander = "Warden Ostra", .motto = "Dig in. Let them come to you." },
    [STRAT_TACTICAL] = { "Tactical", 0.80f,
        .buy = { [W_DRILL]=5, [W_DIGGER]=8, [W_NAPALM]=5, [W_ROLLER]=4,
                 [W_TRIPLE]=8, [W_BOUNCY]=6, [W_MISSILE]=12, [W_SEEKER]=3, [W_LANCE]=2 },
        .priority = { W_LANCE, W_DRILL, W_SEEKER, W_ROLLER, W_DIGGER, W_NAPALM, W_TRIPLE,
                      W_BOUNCY, W_MISSILE, W_NORMAL, -1 },
        .commander = "Captain Kestrel", .motto = "Every shell has a job." },
    [STRAT_BALANCED] = { "Balanced", 0.70f,
        .buy = { [W_NUKE]=1, [W_BIG]=6, [W_TRIPLE]=5, [W_ROLLER]=2,
                 [W_MISSILE]=12, [W_DIRT]=3, [W_DRILL]=3, [W_CLUSTER]=2, [W_SEEKER]=2 },
        .priority = { W_NUKE, W_BIG, W_ROLLER, W_SEEKER, W_CLUSTER, W_TRIPLE, W_MISSILE,
                      W_DRILL, W_NORMAL, -1 },
        .commander = "Major Moss", .motto = "Steady hands, full magazines." },
    [STRAT_TRICKSTER] = { "Trickster", 0.55f,
        .buy = { [W_BOUNCY]=10, [W_ROLLER]=6, [W_DIRT]=8, [W_DIGGER]=6,
                 [W_NAPALM]=4, [W_MIRV]=2, [W_TREMOR]=3, [W_WARP]=2 },
        .priority = { W_TREMOR, W_ROLLER, W_BOUNCY, W_DIRT, W_DIGGER, W_MIRV,
                      W_NAPALM, W_NORMAL, -1 },
        .commander = "Lieutenant Pip", .motto = "Nobody expects the bouncing one." },
    /* Shops like Balanced (without Mound); the policy picks weapon and aim.
     * Priority and accuracy only matter if the policy cannot load, when it
     * plays as Balanced. */
    [STRAT_NEURAL] = { "Neural", 0.70f,
        .buy = { [W_NUKE]=1, [W_BIG]=6, [W_TRIPLE]=5, [W_ROLLER]=2,
                 [W_MISSILE]=12, [W_DRILL]=3 },
        .priority = { W_NUKE, W_BIG, W_ROLLER, W_TRIPLE, W_MISSILE,
                      W_DRILL, W_NORMAL, -1 },
        .commander = "Unit SYNAPSE", .motto = "Trajectory computed. Regret not found." },
};

const char *AI_TAUNTS[10] = {
    "Hold still, this won't take long!",
    "My shells have your name on them!",
    "Duck and cover, neighbour!",
    "Incoming!",
    "Special delivery!",
    "I can see your treads from here!",
    "Lining it up...",
    "This one's going to sting!",
    "Fire in the hole!",
    "Hope you packed a shovel!",
};

const char *AI_DEATH_MESSAGES[10] = {
    "Should have stayed in the garage...",
    "My treads! My beautiful treads!",
    "Medic!",
    "So close...",
    "Tell the motor pool I tried!",
    "Not the paint job!",
    "That was a lucky shot!",
    "I'll be scrap by morning...",
    "Everything is going dark...",
    "Avenge me!",
};

const char *AI_NAMES[STRAT_COUNT][7] = {
    [STRAT_AGGRESSIVE] = { "Blaze", "Havoc", "Fury", "Ruin", "Ravager", "Scorch", "Inferno" },
    [STRAT_DEFENSIVE]  = { "Bunker", "Bastion", "Moat", "Turtle", "Bulwark", "Fortress", "Rampart" },
    [STRAT_TACTICAL]   = { "Ghost", "Viper", "Sniper", "Fox", "Hawk", "Spectre", "Cipher" },
    [STRAT_BALANCED]   = { "Atlas", "Titan", "Nomad", "Rex", "Storm", "Bolt", "Tank" },
    [STRAT_TRICKSTER]  = { "Jinx", "Chaos", "Prank", "Rascal", "Mayhem", "Jester", "Wildcard" },
    [STRAT_NEURAL]     = { "Synapse", "Axon", "Neuron", "Cortex", "Dendrite", "Relay", "Tensor" },
};

const uint32_t TANK_COLORS[MAX_PLAYERS] = { 0xef4444, 0x3b82f6, 0x22c55e, 0xf59e0b };

const uint32_t MATERIAL_COLORS[M_COUNT] = {
    [M_EMPTY]      = 0x000000,
    [M_SAND_LIGHT] = 0xe8d28a,
    [M_SAND_MID]   = 0xd4b870,
    [M_SAND_DEEP]  = 0xa08a50,
    [M_GRASS]      = 0x5a8f3c,
    [M_DIRT]       = 0x6b4226,
    [M_DIRT_DEEP]  = 0x3d2817,
    [M_SNOW]       = 0xf0f8ff,
    [M_ICE]        = 0x9fd8e8,
    [M_WATER]      = 0x3a78c8,
    [M_RAFT_MAT]   = 0x8b5a2b,
    [M_LAVA]       = 0xff5a1f,
    [M_BASALT]     = 0x3b3434,
    [M_ASH]        = 0x6e6866,
    [M_OBSIDIAN]   = 0x1f1a2e,
    [M_REGOLITH]   = 0xb9b7b0,
    [M_MOONROCK]   = 0x77756f,
    [M_CANYON_A]   = 0xc8643c,
    [M_CANYON_B]   = 0xe09a5a,
    [M_ROCK]       = 0x7a4a3a,
};

const Biome BIOMES[BIOME_COUNT] = {
    [TERRAIN_GRASS]    = { "Meadow", "Rolling green hills with lakes and summer rain.",
                           1.0f, false, 0x1d2b4a, 0x6d8fb0, 0x9fb7c9 },
    [TERRAIN_SAND]     = { "Desert", "Loose dunes that slide into every crater.",
                           1.0f, false, 0x3a2a3d, 0xd59a5e, 0xe6b98a },
    [TERRAIN_ICE]      = { "Tundra", "Snow over ice. Cut the ice loose and it shatters.",
                           1.0f, false, 0x070b1e, 0x24406b, 0x5f7fa6 },
    [TERRAIN_VOLCANIC] = { "Volcano", "Ash and basalt over lakes of lava. Lava burns.",
                           1.0f, false, 0x150808, 0x5a1c12, 0x8a3a22 },
    [TERRAIN_LUNAR]    = { "Moon", "Half gravity, no air: no wind, no weather.",
                           0.5f, true, 0x000000, 0x101018, 0x26263a },
    [TERRAIN_CANYON]   = { "Canyon", "Red sandstone mesas banded with hard rock.",
                           1.0f, false, 0x2b1530, 0xe0794a, 0xf2a46b },
};

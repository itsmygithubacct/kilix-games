/* The campaign: 24 designed levels in three zones, and the builder that turns
 * a layout into bricks for the current playfield.
 *
 * Layout legend, 13 columns per row:
 *   .  empty            1 2 3  ordinary brick that takes 1-3 hits
 *   M  metal (only a fire ball breaks it)
 *   X  explosive        S  speed (overdrive)       G  gold (always drops a capsule)
 * The drift string has one character per row: '.' still, '>' or '<' the
 * whole row swings sideways, starting right or left.
 */
#include "kitty_brokeout.h"
#include <math.h>
#include <string.h>

#define PI 3.14159265358979323846f

static const char *const ZONE_NAMES[CAMPAIGN_ZONES] = {
    "OUTER BELT", "GLASS NEBULA", "CORE FOUNDRY"
};

static const LevelDef LEVELS[CAMPAIGN_LEVELS] = {
    /* ---- zone 1: OUTER BELT ---- */
    { "FIRST LIGHT", {
        "1111111111111",
        "1111111111111",
        "2222222222222",
        "1111111111111",
        "111111G111111", NULL }, "....." },
    { "TWIN MOONS", {
        "..222...222..",
        ".21112.21112.",
        ".21G12.21G12.",
        ".21112.21112.",
        "..222...222..", NULL }, "....." },
    { "SKYWARD", {
        "1...........1",
        "21.........12",
        "321.......123",
        ".321.....123.",
        "..321...123..",
        "...321G123...",
        "....32123....",
        ".....323.....",
        "......3......", NULL }, "........." },
    { "DRIFTERS", {
        "..111111111..",
        ".............",
        "...2222222...",
        ".............",
        "1111111111111",
        "22222G2222222", NULL }, ">.<..." },
    { "SPEED TRAP", {
        "SSSSSSSSSSSSS",
        "1111111111111",
        "2222222222222",
        "11S1111111S11",
        "2222222G22222", NULL }, "....." },
    { "BLAST CHAMBER", {
        "2222222222222",
        "2X222X2X222X2",
        "2222222222222",
        "1111111111111",
        "1X111XGX111X1",
        "1111111111111", NULL }, "......" },
    { "IRON GATE", {
        "M..MMMMMMM..M",
        "M..3333333..M",
        "M..32G2G23..M",
        "M..3333333..M",
        "M...........M",
        "2222222222222",
        "1111111111111", NULL }, "......." },
    { "BELT GUARDIAN", {
        "..MMM...MMM..",
        ".............",
        "3333333333333",
        "3X2222G2222X3",
        "3333333333333",
        "..MMMMMMMMM..",
        "1111111111111", NULL }, ">....<." },

    /* ---- zone 2: GLASS NEBULA ---- */
    { "PRISM", {
        "......3......",
        ".....323.....",
        "....32123....",
        "...321G123...",
        "..321...123..",
        ".321.....123.",
        "3333333333333", NULL }, "......." },
    { "CHECKERBOARD", {
        "3.3.3.3.3.3.3",
        ".2.2.2.2.2.2.",
        "1.1.1.1.1.1.1",
        ".2.2.2G2.2.2.",
        "3.3.3.3.3.3.3",
        ".X.........X.", NULL }, "......" },
    { "SHARDS", {
        "...2222222...",
        ".33.......33.",
        "...1111111...",
        ".33.......33.",
        "...222G222...",
        "S...........S", NULL }, ">.<.>." },
    { "LATTICE", {
        "M3M3M3M3M3M3M",
        "3.3.3.3.3.3.3",
        "M2M2M2G2M2M2M",
        "2.2.2.2.2.2.2",
        "M1M1M1M1M1M1M",
        "1111111111111", NULL }, "......" },
    { "HEARTBEAT", {
        "..33.....33..",
        ".3223...3223.",
        "322223.322223",
        "3222223222223",
        "3222222G22223",
        ".32222222223.",
        "..322222223..",
        "...3222223...",
        "....32223....",
        ".....323.....",
        "......3......", NULL }, "..........." },
    { "CROSSFIRE", {
        "333333X333333",
        "3...........3",
        "3.222.X.222.3",
        "3.2G2XXX2G2.3",
        "3.222.X.222.3",
        "3...........3",
        "333333X333333", NULL }, "......." },
    { "TIDES", {
        "..222222222..",
        "...3333333...",
        "..222222222..",
        "...333G333...",
        ".............",
        "S11111111111S", NULL }, "><><.." },
    { "NEBULA HEART", {
        ".MMMMMMMMMMM.",
        ".M333333333M.",
        ".M3X22G22X3M.",
        ".M333333333M.",
        ".M.........M.",
        "...MMMMMMM...",
        "2222222222222",
        "1111111111111", NULL }, ".....>.." },

    /* ---- zone 3: CORE FOUNDRY ---- */
    { "FURNACE", {
        "XXXXXXXXXXXXX",
        "3333333333333",
        "3333333333333",
        "2222222222222",
        "222222G222222",
        "1111111111111", NULL }, "......" },
    { "PISTONS", {
        "3.3.3.3.3.3.3",
        "3.3.3.3.3.3.3",
        "M.M.MGM.M.M.M",
        "3.3.3.3.3.3.3",
        "2.2.2.2.2.2.2",
        "2222222222222", NULL }, "......" },
    { "CONVEYOR", {
        "..333333333..",
        "..X3333333X..",
        "..333333333..",
        "..222222222..",
        "..222G22222..",
        "..111111111..", NULL }, "><><><" },
    { "BUNKER", {
        "MMMMMMMMMMMMM",
        "M33333333333M",
        "M3X3333333X3M",
        "M33333G33333M",
        "MMMMMM.MMMMMM",
        ".............",
        "2222222222222",
        "SSSSSSSSSSSSS", NULL }, "........" },
    { "TWIN FORGES", {
        "333...M...333",
        "3X3...M...3X3",
        "333...M...333",
        "......M......",
        "222...M...222",
        "2G2...M...2G2",
        "222...M...222",
        "1111111111111", NULL }, "........" },
    { "ZIGZAG", {
        "3333.........",
        "..3333.......",
        "....3333.....",
        "......3333...",
        "........3333.",
        "......3G33...",
        "....3333.....",
        "..3333.......",
        "3333.........",
        "2222222222222", NULL }, ".........." },
    { "GAUNTLET", {
        "3333333333333",
        "3X333333333X3",
        "333333G333333",
        "....MMMMM....",
        "2222222222222",
        "....MMMMM....",
        "2222222222222",
        "S11111111111S", NULL }, "...>.<.." },
    { "THE CORE", {
        "..MMMMMMMMM..",
        ".M333333333M.",
        "M33XGGGGGX33M",
        ".M333333333M.",
        "..MMMM.MMMM..",
        ".............",
        "..222222222..",
        "...SSSSSSS...",
        "1111111111111", NULL }, "......><." },
};

const LevelDef *levels_get(int level)
{
    if (level < 1 || level > CAMPAIGN_LEVELS) return NULL;
    return &LEVELS[level - 1];
}

const char *game_zone_name(int zone)
{
    if (zone < 0 || zone >= CAMPAIGN_ZONES) return "";
    return ZONE_NAMES[zone];
}

int game_zone_of_level(int level)
{
    if (level < 1) level = 1;
    int z = (level - 1) / LEVELS_PER_ZONE;
    return z >= CAMPAIGN_ZONES ? CAMPAIGN_ZONES - 1 : z;
}

static int row_count(const LevelDef *def)
{
    int n = 0;
    while (n < LEVEL_ROWS && def->rows[n]) n++;
    return n;
}

int levels_build(const LevelDef *def)
{
    memset(G.bricks, 0, sizeof G.bricks);
    G.numBricks = 0;
    if (!def) return 0;

    int rows = row_count(def);
    float s = G.scale;
    float gap = fmaxf(2.0f, 3.0f * s);
    float side = 24.0f * s;
    float bw = floorf((G.playW - side * 2.0f - gap * (LEVEL_COLS - 1)) / LEVEL_COLS);
    float bh = fmaxf(9.0f, floorf(16.0f * s));
    float startX = G.playX + (G.playW - (bw * LEVEL_COLS + gap * (LEVEL_COLS - 1))) * 0.5f;
    float startY = G.playY + 58.0f * s;
    size_t driftLen = def->drift ? strlen(def->drift) : 0;

    for (int row = 0; row < rows; row++) {
        const char *line = def->rows[row];
        size_t len = strlen(line);
        int left = 0, right = 0;
        while (left < (int)len && line[left] == '.') left++;
        while (right < (int)len && line[len - 1 - right] == '.') right++;
        char drift = (size_t)row < driftLen ? def->drift[row] : '.';
        float amp = 0.0f;
        if (drift == '<' || drift == '>') {
            int spare = left < right ? left : right;
            amp = spare * (bw + gap) + side * 0.6f;
        }
        for (int col = 0; col < LEVEL_COLS && col < (int)len; col++) {
            char c = line[col];
            if (c == '.' || c == ' ') continue;
            if (G.numBricks >= MAX_BRICKS) return G.numBricks;
            int type = BRICK_NORMAL, hits = 1;
            switch (c) {
            case '1': hits = 1; break;
            case '2': hits = 2; break;
            case '3': hits = 3; break;
            case 'M': type = BRICK_METAL; break;
            case 'X': type = BRICK_EXPLOSIVE; break;
            case 'S': type = BRICK_SPEED; break;
            case 'G': type = BRICK_GOLD; hits = 2; break;
            default: continue;
            }
            float x = startX + col * (bw + gap);
            G.bricks[G.numBricks++] = (Brick){
                .alive = true,
                .type = type,
                .hits = type == BRICK_METAL ? 99 : hits,
                .maxHits = type == BRICK_METAL ? 1 : hits,
                .x = x, .y = startY + row * (bh + gap), .w = bw, .h = bh,
                .homeX = x,
                .driftAmp = amp,
                .driftSpeed = amp > 0.0f ? 0.55f + 0.02f * (float)G.level : 0.0f,
                .driftPhase = drift == '<' ? PI : 0.0f,
                .spawnDelay = row * 0.045f + col * 0.012f,
                .tint = row % 6,
            };
        }
    }
    return G.numBricks;
}

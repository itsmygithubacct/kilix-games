/* Content tables: gifts, drills, care items, moves, rivals, happenings. */
#include "kilix.h"

const char *STAT_NAMES[STAT_COUNT] = {
    "Heart", "Claw", "Flame", "Guard", "Agility", "Focus"
};

const char *RANK_NAMES[RANK_COUNT] = {
    "Kindling", "Ember", "Flame", "Blaze", "Wildfire", "Crown"
};

const char *SEASON_NAMES[SEASON_COUNT] = {
    "Bloomtide", "Highsun", "Harvestglow", "Frostfall"
};

const char *DIFFICULTY_NAMES[DIFF_COUNT] = { "Cozy", "Standard", "Fierce" };

const char *LIFE_STAGE_NAMES[4] = { "Kit", "Prime", "Seasoned", "Elder" };

const char *STYLE_NAMES[4] = { "Brawler", "Kiter", "Wall", "Trickster" };

const DrillInfo DRILLS[DRILL_COUNT] = {
    {
        "Hearthstone Hike", "Heart + Flame",
        "Carry warm hearthstones up the long hill without losing heart.",
        STAT_LIFE, STAT_INTELLECT, 5, 9, 16, 5, 84, 5
    },
    {
        "Pawstone Press", "Claw + Guard",
        "Bat smooth stone weights across the yard, then brace to catch them.",
        STAT_POWER, STAT_DEFENSE, 5, 10, 20, 7, 78, 1
    },
    {
        "Lantern Lesson", "Flame + Focus",
        "Stoke the paper lanterns to a blaze with fast bursts of whisker-fire.",
        STAT_INTELLECT, STAT_SKILL, 5, 9, 17, 6, 81, 2
    },
    {
        "Cinder Shelter", "Guard + Heart",
        "Hold a padded shelter steady through a shower of harmless cinders.",
        STAT_DEFENSE, STAT_LIFE, 5, 9, 19, 6, 80, 5
    },
    {
        "Firefly Dash", "Agility + Focus",
        "Chase clockwork fireflies through gates before their lights go dark.",
        STAT_SPEED, STAT_SKILL, 5, 10, 21, 8, 77, 4
    },
    {
        "Bell-and-Ember", "Focus + Agility",
        "Watch the embers' colours, then ring the bells back in the same order.",
        STAT_SKILL, STAT_SPEED, 5, 9, 18, 7, 82, 3
    }
};

const ItemInfo ITEMS[ITEM_COUNT] = {
    {
        "Hearth Stew", "A filling root-and-fish stew that restores a tired Kilix.",
        90, -10, -5, 4, 8, 55
    },
    {
        "Moonmint Brush", "A cool grooming session that eases worry and builds trust.",
        70, -4, -18, 7, 4, 0
    },
    {
        "Coolleaf Tonic", "A ranch remedy for heavy paws and an overheated flame.",
        130, -25, -9, 2, 10, 18
    },
    {
        "Starcoal Treat", "A rare sparkling morsel that brightens form and friendship.",
        180, 2, -12, 10, 15, 35
    }
};

const MoveInfo MOVES[MOVE_COUNT] = {
    {
        "Coal Claw", "A quick close-range swipe with a glowing paw.",
        14, 22, 92, 0.0f, 32.0f, STAT_POWER, 0, MOVE_FX_NONE
    },
    {
        "Ember Pounce", "A springing tackle that crosses a short gap and knocks the rival back.",
        22, 31, 85, 18.0f, 56.0f, STAT_POWER, 500, MOVE_FX_PUSH
    },
    {
        "Whisker Flare", "A curved tongue of fire cast across the arena.",
        28, 40, 78, 42.0f, 80.0f, STAT_INTELLECT, 1100, MOVE_FX_NONE
    },
    {
        "Little Sunrise", "Kilix gathers its courage into one far-flying spark.",
        40, 54, 70, 66.0f, 100.0f, STAT_INTELLECT, 2000, MOVE_FX_STAGGER
    },
    {
        "Cinder Feint", "A flicker of false fire that steals the rival's Will.",
        18, 14, 96, 0.0f, 48.0f, STAT_SPEED, 700, MOVE_FX_DRAIN
    },
    {
        "Hearth Roar", "A warm roar from any range: mends a little Heart and powers up the next hit.",
        30, 0, 100, 0.0f, 100.0f, STAT_LIFE, 1500, MOVE_FX_POWERUP
    }
};

#define RM(n, c, p, a, lo, hi, s, fx) {n, c, p, a, lo, hi, s, fx}

const OpponentInfo OPPONENTS[OPPONENT_COUNT] = {
    /* ---- Kindling League ------------------------------------------------ */
    {
        "Tuftle", "Puffquill", "the Downy Drifter",
        "rivals/tuftle.png", "rivals/tuftle_atlas.png", 304, 0xffe9d27au, 0xfffff4c8u,
        0, false, {{30, 24, 30, 26, 32, 26}}, 6, 260, STYLE_KITER,
        { RM("Seed Puff", 20, 18, 85, 50, 95, STAT_INTELLECT, MOVE_FX_NONE),
          RM("Quill Roll", 16, 20, 88, 0, 35, STAT_POWER, MOVE_FX_NONE),
          RM("Fluff Up", 22, 0, 100, 0, 100, STAT_LIFE, MOVE_FX_POWERUP) },
        "Tuftle puffs itself up to twice its size!"
    },
    {
        "Bramblit", "Acornet", "the Capstone Kid",
        "rivals/bramblit.png", "rivals/bramblit_atlas.png", 304, 0xff8a5a32u, 0xff9fc06au,
        0, false, {{34, 30, 24, 36, 26, 28}}, 6, 300, STYLE_WALL,
        { RM("Cap Bonk", 15, 22, 90, 0, 30, STAT_POWER, MOVE_FX_NONE),
          RM("Twig Snap", 18, 22, 86, 20, 55, STAT_POWER, MOVE_FX_STAGGER),
          RM("Acorn Toss", 22, 24, 80, 35, 75, STAT_POWER, MOVE_FX_NONE) },
        "Bramblit tucks into its acorn cap and peeks out."
    },
    {
        "Pip", "Mossnub", "the Dewy-Tusked",
        "opponents/mossnub.ppm", "opponents/mossnub_atlas.ppm", 309,
        0xff70a46bu, 0xffd8f0a1u,
        0, true, {{40, 35, 30, 34, 42, 34}}, 7, 450, STYLE_BRAWLER,
        { RM("Tusk Nudge", 16, 22, 90, 0, 30, STAT_POWER, MOVE_FX_NONE),
          RM("Moss Charge", 22, 28, 84, 15, 55, STAT_POWER, MOVE_FX_PUSH),
          RM("Dew Spritz", 24, 26, 80, 40, 80, STAT_INTELLECT, MOVE_FX_NONE) },
        "Pip paws the sand. The Kindling warden is ready."
    },
    /* ---- Ember League --------------------------------------------------- */
    {
        "Splosh", "Lilyhop", "the Puddle Prince",
        "rivals/splosh.png", "rivals/splosh_atlas.png", 304, 0xff4fa7a0u, 0xffc9a6e6u,
        1, false, {{46, 44, 50, 42, 52, 46}}, 8, 420, STYLE_TRICKSTER,
        { RM("Lily Slap", 16, 26, 90, 0, 32, STAT_POWER, MOVE_FX_NONE),
          RM("Croak Feint", 18, 14, 95, 0, 50, STAT_SPEED, MOVE_FX_DRAIN),
          RM("Bubble Burst", 26, 32, 80, 40, 85, STAT_INTELLECT, MOVE_FX_NONE) },
        "Splosh croaks a royal croak."
    },
    {
        "Cobblin", "Pebbledill", "the Rolling Stone",
        "rivals/cobblin.png", "rivals/cobblin_atlas.png", 304, 0xff7d8488u, 0xffd9c39au,
        1, false, {{54, 50, 38, 60, 40, 44}}, 8, 460, STYLE_WALL,
        { RM("Plate Bash", 18, 30, 88, 0, 28, STAT_POWER, MOVE_FX_NONE),
          RM("Pebble Roll", 24, 34, 82, 10, 60, STAT_POWER, MOVE_FX_PUSH),
          RM("Grit Spit", 26, 28, 78, 45, 90, STAT_POWER, MOVE_FX_NONE) },
        "Cobblin curls into a ball, then slowly uncurls."
    },
    {
        "Plip", "Dewdrop", "the Wobbly",
        "opponents/dewdrop.ppm", "opponents/dewdrop_atlas.ppm", 309,
        0xffa37c5bu, 0xffead09au,
        1, true, {{55, 57, 42, 61, 43, 50}}, 8, 700, STYLE_BRAWLER,
        { RM("Wobble Slam", 18, 32, 88, 0, 34, STAT_POWER, MOVE_FX_STAGGER),
          RM("Belly Bounce", 22, 30, 84, 15, 55, STAT_POWER, MOVE_FX_NONE),
          RM("Drip Shot", 26, 34, 80, 40, 85, STAT_INTELLECT, MOVE_FX_NONE) },
        "Plip wobbles in a way that is somehow menacing."
    },
    /* ---- Flame League --------------------------------------------------- */
    {
        "Zephie", "Gustferret", "the Ribbon Gale",
        "rivals/zephie.png", "rivals/zephie_atlas.png", 304, 0xff7fb7e0u, 0xffff8a70u,
        2, false, {{60, 58, 64, 54, 74, 62}}, 9, 640, STYLE_KITER,
        { RM("Ribbon Whip", 22, 34, 86, 20, 60, STAT_SPEED, MOVE_FX_NONE),
          RM("Gale Lash", 26, 38, 82, 45, 95, STAT_INTELLECT, MOVE_FX_PUSH),
          RM("Tailwind", 20, 0, 100, 0, 100, STAT_SPEED, MOVE_FX_POWERUP) },
        "Zephie's ribbon tail snaps in the breeze."
    },
    {
        "Prickle", "Spineback", "the Desert Bloom",
        "rivals/prickle.png", "rivals/prickle_atlas.png", 304, 0xff8fb07au, 0xffd9734au,
        2, false, {{70, 66, 58, 72, 52, 60}}, 9, 680, STYLE_WALL,
        { RM("Needle Hug", 20, 38, 88, 0, 30, STAT_POWER, MOVE_FX_STAGGER),
          RM("Bloom Burst", 24, 34, 84, 20, 65, STAT_INTELLECT, MOVE_FX_NONE),
          RM("Spine Volley", 28, 40, 80, 45, 90, STAT_POWER, MOVE_FX_NONE) },
        "Prickle's flower turns to face you."
    },
    {
        "Nim", "Mistwing", "the Vanishing",
        "opponents/mistwing.ppm", "opponents/mistwing_atlas.ppm", 309,
        0xff7aa9c9u, 0xffd5efffu,
        2, true, {{68, 62, 72, 57, 83, 78}}, 9, 1050, STYLE_TRICKSTER,
        { RM("Mist Veil", 18, 16, 96, 0, 60, STAT_SPEED, MOVE_FX_DRAIN),
          RM("Wing Cut", 24, 38, 86, 15, 55, STAT_POWER, MOVE_FX_NONE),
          RM("Fog Beam", 30, 46, 80, 50, 100, STAT_INTELLECT, MOVE_FX_NONE) },
        "Nim flickers, half there and half not."
    },
    /* ---- Blaze League --------------------------------------------------- */
    {
        "Gloam", "Lanternhorn", "the Lamplit Wanderer",
        "rivals/lanternhorn.png", "rivals/lanternhorn_atlas.png", 304, 0xff6e4a78u, 0xffffc25au,
        3, false, {{88, 90, 78, 84, 70, 76}}, 10, 900, STYLE_BRAWLER,
        { RM("Lantern Ram", 22, 46, 86, 0, 40, STAT_POWER, MOVE_FX_STAGGER),
          RM("Wool Charge", 26, 44, 84, 15, 60, STAT_POWER, MOVE_FX_PUSH),
          RM("Glow Pulse", 28, 44, 82, 35, 80, STAT_INTELLECT, MOVE_FX_NONE) },
        "Gloam's lanterns brighten one by one."
    },
    {
        "Coralie", "Reefclaw", "the Tidepool Queen",
        "rivals/reefclaw.png", "rivals/reefclaw_atlas.png", 304, 0xffef8f7au, 0xffa8e8d4u,
        3, false, {{84, 82, 80, 96, 66, 80}}, 10, 960, STYLE_WALL,
        { RM("Pincer Pinch", 20, 46, 90, 0, 30, STAT_POWER, MOVE_FX_NONE),
          RM("Shell Shove", 24, 40, 86, 10, 50, STAT_POWER, MOVE_FX_PUSH),
          RM("Brine Jet", 30, 48, 80, 45, 95, STAT_INTELLECT, MOVE_FX_NONE) },
        "Coralie clacks her claws like castanets."
    },
    {
        "Cairnox", "Stonecalf", "the Noon Wall",
        "opponents/stonecalf.ppm", "opponents/stonecalf_atlas.ppm", 309,
        0xffd99a45u, 0xffffe09au,
        3, true, {{91, 89, 98, 86, 91, 92}}, 10, 1500, STYLE_WALL,
        { RM("Boulder Butt", 24, 52, 86, 0, 35, STAT_POWER, MOVE_FX_STAGGER),
          RM("Quake Stomp", 28, 46, 84, 0, 60, STAT_POWER, MOVE_FX_PUSH),
          RM("Sunstone Flare", 32, 56, 80, 40, 90, STAT_INTELLECT, MOVE_FX_NONE) },
        "Cairnox plants its hooves. It will not be moved."
    },
    /* ---- Wildfire League ------------------------------------------------ */
    {
        "Voltwhisk", "Stormtail", "the Crackling Acrobat",
        "rivals/stormtail.png", "rivals/stormtail_atlas.png", 304, 0xff4b4f9eu, 0xfffff06au,
        4, false, {{104, 108, 116, 98, 128, 112}}, 11, 1300, STYLE_TRICKSTER,
        { RM("Static Snap", 20, 50, 90, 0, 40, STAT_SPEED, MOVE_FX_DRAIN),
          RM("Cloud Spin", 26, 54, 86, 15, 60, STAT_POWER, MOVE_FX_NONE),
          RM("Bolt Arc", 32, 62, 80, 40, 95, STAT_INTELLECT, MOVE_FX_STAGGER) },
        "Voltwhisk's tail crackles. Your fur stands on end."
    },
    {
        "Frostine", "Rimeowl", "the Silent Snowfall",
        "rivals/rimeowl.png", "rivals/rimeowl_atlas.png", 304, 0xffa9d6f0u, 0xfff4fbffu,
        4, false, {{110, 100, 124, 106, 118, 124}}, 11, 1400, STYLE_KITER,
        { RM("Talon Glide", 22, 52, 88, 0, 40, STAT_POWER, MOVE_FX_NONE),
          RM("Frost Hoot", 26, 52, 86, 25, 70, STAT_INTELLECT, MOVE_FX_STAGGER),
          RM("Icicle Rain", 32, 64, 80, 50, 100, STAT_INTELLECT, MOVE_FX_NONE) },
        "Frostine blinks once. The air turns crisp."
    },
    {
        "Lunabelle", "Moonmoth", "the Last Gleam",
        "opponents/moonmoth.ppm", "opponents/moonmoth_atlas.ppm", 309,
        0xff55485fu, 0xffdf6c44u,
        4, true, {{119, 127, 114, 121, 132, 118}}, 11, 2200, STYLE_KITER,
        { RM("Wingbeat", 24, 60, 88, 0, 45, STAT_POWER, MOVE_FX_PUSH),
          RM("Moondust", 24, 50, 92, 30, 80, STAT_INTELLECT, MOVE_FX_DRAIN),
          RM("Gleam Lance", 34, 72, 80, 55, 100, STAT_INTELLECT, MOVE_FX_NONE) },
        "Lunabelle's wings scatter silver dust."
    },
    /* ---- Crown League --------------------------------------------------- */
    {
        "Obsidra", "Glasswyrm", "the Prism Coil",
        "rivals/glasswyrm.png", "rivals/glasswyrm_atlas.png", 304, 0xff2c2433u, 0xffd06ae0u,
        5, false, {{140, 142, 152, 138, 150, 148}}, 12, 2000, STYLE_TRICKSTER,
        { RM("Prism Bite", 24, 66, 90, 0, 40, STAT_POWER, MOVE_FX_NONE),
          RM("Mirror Feint", 22, 30, 96, 0, 60, STAT_SPEED, MOVE_FX_DRAIN),
          RM("Shard Storm", 36, 80, 80, 45, 100, STAT_INTELLECT, MOVE_FX_STAGGER) },
        "Obsidra coils, and a hundred little rainbows dance."
    },
    {
        "Aurelion", "Dawnram", "the First Light",
        "rivals/dawnram.png", "rivals/dawnram_atlas.png", 304, 0xfff0e2c4u, 0xfff2b84au,
        5, false, {{150, 160, 140, 150, 138, 146}}, 12, 2200, STYLE_BRAWLER,
        { RM("Horn Spiral", 26, 76, 88, 0, 35, STAT_POWER, MOVE_FX_STAGGER),
          RM("Sunrise Charge", 30, 82, 84, 10, 60, STAT_POWER, MOVE_FX_PUSH),
          RM("Halo Burst", 34, 78, 82, 40, 90, STAT_INTELLECT, MOVE_FX_NONE) },
        "Aurelion lowers its horns. Its mane blazes gold."
    },
    {
        "Umbraze", "Duskcub", "Keeper of the Crown",
        "opponents/duskcub.ppm", "opponents/duskcub_atlas.ppm", 309,
        0xffd85b38u, 0xffffd76au,
        5, true, {{158, 162, 174, 154, 166, 171}}, 13, 3500, STYLE_BRAWLER,
        { RM("Dusk Fang", 24, 74, 90, 0, 36, STAT_POWER, MOVE_FX_NONE),
          RM("Shadow Pounce", 30, 82, 86, 15, 60, STAT_POWER, MOVE_FX_STAGGER),
          RM("Ember Eclipse", 38, 92, 80, 40, 100, STAT_INTELLECT, MOVE_FX_NONE) },
        "Umbraze rises. The Crown has never been lost."
    }
};

const HappeningInfo HAPPENINGS[HAPPENING_COUNT] = {
    { "A Wandering Merchant",
      "A tinker's cart rattles up the lane with a Starcoal Treat at half price.",
      { "Buy it (90 G)", "Wave goodbye" }, -1 },
    { "Thunder Over the Ridge",
      "A storm rolls across the valley all night long.",
      { NULL, NULL }, -1 },
    { "A Glint in the Grass",
      "Something shiny was buried by the fence post.",
      { NULL, NULL }, -1 },
    { "A Sparring Visitor",
      "A travelling trainer offers a friendly spar in the yard.",
      { "Spar (+gifts, tiring)", "Politely decline" }, -1 },
    { "A Very Shiny Pebble",
      "The Kilix proudly drops a perfectly round pebble at your feet.",
      { NULL, NULL }, -1 },
    { "Starwatch Night",
      "Clear skies. The two of you count falling stars until late.",
      { NULL, NULL }, -1 },
    { "Leaky Barn Roof",
      "Rain found a hole above the hay loft.",
      { "Repair it (150 G)", "Let it drip" }, -1 },
    { "A Fan Letter",
      "A child from the valley drew your Kilix winning a match.",
      { NULL, NULL }, -1 },
    { "Bloomtide Picnic",
      "Wildflowers everywhere. A lazy picnic by the trough.",
      { NULL, NULL }, SEASON_BLOOM },
    { "Highsun Heatwave",
      "The yard shimmers. Even the hens are panting.",
      { "Splash in the trough", "Train through the heat" }, SEASON_SUN },
    { "Harvest Feast",
      "Neighbours bring baskets of roasted roots and sweet apples.",
      { NULL, NULL }, SEASON_HARVEST },
    { "First Frost",
      "Frost on the fences. The Kilix's tail flame keeps the barn toasty.",
      { NULL, NULL }, SEASON_FROST },
    { "Lantern Festival",
      "Paper lanterns drift over the valley tonight.",
      { "Watch the lanterns", "Busk for coins" }, -1 },
    { "A Rival Drops By",
      "An old league rival wanders in to share some training tips.",
      { NULL, NULL }, -1 }
};

int rival_index(int league, int slot)
{
    league = clampi(league, 0, RANK_COUNT - 1);
    slot = clampi(slot, 0, RIVALS_PER_LEAGUE - 1);
    return league * RIVALS_PER_LEAGUE + slot;
}

int rent_amount(void)
{
    static const int rent[DIFF_COUNT] = { 700, 1000, 1300 };
    return rent[clampi(G.difficulty, 0, DIFF_COUNT - 1)];
}

int hunger_per_week(void)
{
    static const int hunger[DIFF_COUNT] = { 11, 14, 16 };
    return hunger[clampi(G.difficulty, 0, DIFF_COUNT - 1)];
}

float difficulty_rival_scale(void)
{
    static const float scale[DIFF_COUNT] = { 0.90f, 1.0f, 1.12f };
    return scale[clampi(G.difficulty, 0, DIFF_COUNT - 1)];
}

int opponent_rating(int index)
{
    index = clampi(index, 0, OPPONENT_COUNT - 1);
    int total = 0;
    for (int i = 0; i < STAT_COUNT; i++)
        total += OPPONENTS[index].stats.value[i];
    return (int)((float)(total / STAT_COUNT) * difficulty_rival_scale() + 0.5f);
}

/*
 * Campaign generals and tactics puzzles.
 *
 * The puzzles were harvested from Chess Bash's own engine playing itself
 * (`--puzzle-gen`), then kept only when the exact solver in ai.c proves the
 * mate and that exactly one first move achieves it (`--puzzle-test`).
 */
#include "chess_bash.h"

static const General generals[CAMPAIGN_STAGES] = {
    { "Sir Bramble", "the Hedge Knight", 0, 0,
      "Mind the hedges, young one. Shall we?",
      "Well fought! The courtyard is yours.",
      "Prune your plans and try again." },
    { "Lady Quartz", "the Marble Strategist", 1, 1,
      "Every move is a facet. Show me yours.",
      "Flawless... almost. I yield.",
      "Cracked under pressure, I see." },
    { "The Dune Marshal", "Warden of the Ruins", 2, 2,
      "The sands swallow careless armies.",
      "The dunes shift in your favour.",
      "Another army lost to the sand." },
    { "Abbess Rime", "of the Ice Cathedral", 3, 3,
      "Silence. Think before you move.",
      "Your fire melts my resolve.",
      "Cold logic prevails." },
    { "Forgemaster Cinder", "Lord of the Forge", 4, 4,
      "I hammer kings flat for breakfast!",
      "Tempered... and found stronger.",
      "Back to the anvil with you!" },
    { "The Star Regent", "Keeper of the Last Board", 5, 5,
      "I have watched this game for a thousand years.",
      "A new star rises. The realm is yours.",
      "The stars foretold this." },
};

const General *campaign_general(int stage)
{
    if (stage < 0 || stage >= CAMPAIGN_STAGES) return NULL;
    return &generals[stage];
}

static const Puzzle puzzles[] = {
#include "puzzles.inc"
};

int puzzle_count(void)
{
    int n = (int)(sizeof puzzles / sizeof puzzles[0]);
    return n > PUZZLE_MAX ? PUZZLE_MAX : n;
}

const Puzzle *puzzle_get(int index)
{
    if (index < 0 || index >= puzzle_count()) return NULL;
    return &puzzles[index];
}

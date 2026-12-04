#define _POSIX_C_SOURCE 200809L

#include "kilix.h"

#include <ctype.h>
#include <limits.h>
#include <math.h>
#include <stdlib.h>
#include <string.h>

/*
 * The core of the rules: state, screens, the weekly calendar and its
 * follow-up flow, the ranch economy and input.  Battles live in battle.c,
 * drills in minigame.c, life/legacy/happenings in life.c, persistence in
 * save.c.
 */

GameState G;

#define ATTRACT_IDLE_SECONDS 22.0f

static bool suppress_autosave;
static GameState demo_backup;

bool game_autosave_suppressed(void) { return suppress_autosave; }
void game_set_autosave_suppressed(bool suppressed) { suppress_autosave = suppressed; }

static void autosave(void)
{
    if (!suppress_autosave && !G.demo_active)
        game_save();
}

/* Cues requested by the rules, counted even when headless so the selftest
 * can prove each event fires its cue. */
static int sound_counts[SFX_COUNT];

int game_sound_count(SoundId sound)
{
    return (int)sound >= 0 && sound < SFX_COUNT ? sound_counts[sound] : 0;
}

void play_sound(SoundId sound)
{
    if (!G.sound_on || G.demo_active || (int)sound < 0 || sound >= SFX_COUNT)
        return;
    sound_counts[sound]++;
    if (!G.headless)
        sound_play(sound);
}

int wrap_index(int value, int count)
{
    if (count <= 0)
        return 0;
    value %= count;
    if (value < 0)
        value += count;
    return value;
}

bool is_confirm_key(int key)
{
    return key == KEY_ENTER || key == '\r' || key == '\n' || key == ' ';
}

bool is_enter_key(int key)
{
    return key == KEY_ENTER || key == '\r' || key == '\n';
}

int lower_key(int key)
{
    if (key >= 0 && key <= UCHAR_MAX)
        return tolower((unsigned char)key);
    return key;
}

void copy_text(char *out, size_t out_size, const char *text)
{
    if (!out || out_size == 0)
        return;
    snprintf(out, out_size, "%s", text ? text : "");
    out[out_size - 1] = '\0';
}

static void clean_name(char out[24], const char *name)
{
    size_t used = 0;
    bool pending_space = false;
    const unsigned char *p = (const unsigned char *)(name ? name : "");

    memset(out, 0, 24);
    while (*p && isspace(*p))
        ++p;
    while (*p && used < 23) {
        if (isspace(*p)) {
            pending_space = used > 0;
        } else if (isprint(*p)) {
            if (pending_space && used < 23)
                out[used++] = ' ';
            pending_space = false;
            if (used < 23)
                out[used++] = (char)*p;
        }
        ++p;
    }
    if (used == 0)
        memcpy(out, "Ember", 6);
}

void change_screen(Screen screen)
{
    if (G.screen != (int)screen) {
        G.previous_screen = G.screen;
        G.toast[0] = '\0';
        G.toast_timer = 0.0f;
    }
    G.screen = screen;
    G.screen_time = 0.0f;
    G.paused = false;
    G.confirm_quit = false;

    switch (screen) {
    case SCREEN_TITLE:
        G.title_cursor = clampi(G.title_cursor, 0, 4);
        G.idle_time = 0.0f;
        break;
    case SCREEN_TRAINING:
        G.drill_cursor = clampi(G.drill_cursor, 0, DRILL_COUNT - 1);
        break;
    case SCREEN_CARE:
        G.care_cursor = clampi(G.care_cursor, 0, ITEM_COUNT - 1);
        break;
    case SCREEN_ARENA:
        G.arena_cursor = clampi(G.arena_cursor, 0, OPPONENT_COUNT);
        break;
    case SCREEN_ACADEMY:
        G.academy_cursor = clampi(G.academy_cursor, 0, STAT_COUNT - 1);
        break;
    case SCREEN_DOJO:
        G.dojo_cursor = clampi(G.dojo_cursor, 0, MOVE_COUNT - 1);
        break;
    case SCREEN_BANK:
        G.bank_cursor = clampi(G.bank_cursor, 0, BANK_ACTIONS - 1);
        break;
    default:
        break;
    }
}

void game_show_toast(const char *message)
{
    copy_text(G.toast, sizeof(G.toast), message);
    G.toast_timer = 3.0f;
}

static void normalize_monster(Monster *monster)
{
    monster->name[sizeof(monster->name) - 1] = '\0';
    if (!monster->name[0])
        copy_text(monster->name, sizeof(monster->name), "Ember");
    for (int i = 0; i < STAT_COUNT; ++i)
        monster->stats.value[i] = clampi(monster->stats.value[i], 1, 999);
    monster->fatigue = clampi(monster->fatigue, 0, 100);
    monster->stress = clampi(monster->stress, 0, 100);
    monster->bond = clampi(monster->bond, 0, 100);
    monster->form = clampi(monster->form, 0, 100);
    monster->hunger = clampi(monster->hunger, 0, 100);
    monster->age_weeks = clampi(monster->age_weeks, 0, 10000000);
    monster->lifespan = clampi(monster->lifespan, 1, 10000000);
    monster->vigor = clampi(monster->vigor, 0, 1000);
    monster->rank = clampi(monster->rank, 0, RANK_COUNT - 1);
    monster->rank_wins = clampi(monster->rank_wins, 0, 10000000);
    monster->total_wins = clampi(monster->total_wins, 0, 10000000);
    monster->total_losses = clampi(monster->total_losses, 0, 10000000);
    monster->cups_won = clampi(monster->cups_won, 0, 10000000);
    monster->generation = clampi(monster->generation, 1, 100000);
    if (monster->personality_seed == 0)
        monster->personality_seed = 0x51f15e5du;
}

void normalize_game(void)
{
    normalize_monster(&G.kilix);
    G.total_weeks = clampi(G.total_weeks, 0, 10000000);
    G.money = clampi(G.money, 0, 99999999);
    G.bank = clampi(G.bank, 0, 99999999);
    G.difficulty = clampi(G.difficulty, 0, DIFF_COUNT - 1);
    G.moves_known |= 1u;
    G.moves_known &= (1u << MOVE_COUNT) - 1u;
    G.beaten &= (1u << OPPONENT_COUNT) - 1u;
    for (int i = 0; i < DRILL_COUNT; i++)
        G.drill_xp[i] = clampi(G.drill_xp[i], 0, 100000);
    for (int i = 0; i < SEASON_COUNT; i++)
        G.trophies[i] = clampi(G.trophies[i], 0, RANK_COUNT);
    if (G.rng == 0)
        G.rng = 0x6d2b79f5u;
}

static void default_settings(Settings *settings)
{
    settings->volume = 8;
    settings->shake = true;
    settings->flashes = true;
    settings->hints = true;
    settings->difficulty = DIFF_STANDARD;
}

void game_init(unsigned seed, bool fresh)
{
    memset(&G, 0, sizeof(G));
    G.W = 960;
    G.H = 540;
    G.screen = SCREEN_TITLE;
    G.previous_screen = SCREEN_TITLE;
    G.return_screen = SCREEN_TITLE;
    G.rng = seed ? seed : 0x6d2b79f5u;
    G.sound_on = true;
    G.first_visit = true;
    G.battle.opponent = -1;
    memset(sound_counts, 0, sizeof sound_counts);
    G.last_hall_rank = -1;
    G.mouse_x = G.mouse_y = -1;
    default_settings(&G.settings);
    save_paths_init(fresh);
    if (!fresh) {
        (void)settings_load();
        (void)hall_load();
    }
    G.naming_difficulty = G.settings.difficulty;
}

static Monster fresh_kilix(const char *name)
{
    Monster monster;
    memset(&monster, 0, sizeof(monster));
    clean_name(monster.name, name);
    monster.stats.value[STAT_LIFE] = 48;
    monster.stats.value[STAT_POWER] = 43;
    monster.stats.value[STAT_INTELLECT] = 52;
    monster.stats.value[STAT_DEFENSE] = 39;
    monster.stats.value[STAT_SPEED] = 47;
    monster.stats.value[STAT_SKILL] = 44;
    monster.fatigue = 8;
    monster.stress = 5;
    monster.bond = 45;
    monster.form = 72;
    monster.hunger = 20;
    monster.generation = 1;
    monster.lifespan = 160 + rng_range(0, 32);
    unsigned personality = rng_next();
    monster.personality_seed = personality ? personality : 0x51f15e5du;
    return monster;
}

void game_new_ranch(const char *name)
{
    G.kilix = fresh_kilix(name);
    G.total_weeks = 0;
    G.money = 1200;
    G.bank = 0;
    G.moves_known = 1u;
    G.beaten = 0;
    G.difficulty = clampi(G.naming_difficulty, 0, DIFF_COUNT - 1);
    G.rent_paid_weeks = MONTH_WEEKS;
    memset(G.drill_xp, 0, sizeof G.drill_xp);
    memset(G.trophies, 0, sizeof G.trophies);
    G.last_happening_week = 0;
    G.pending_promotion = G.pending_happening = false;
    G.pending_retirement = G.pending_move = false;
    G.cup_notice_shown = false;
    G.champion_seen = false;
    memset(&G.event, 0, sizeof(G.event));
    memset(&G.battle, 0, sizeof(G.battle));
    G.battle.opponent = -1;
    G.first_visit = true;
    G.drill_cursor = G.care_cursor = G.arena_cursor = 0;
    G.journal_page = 0;
    G.cursor = 0;
    change_screen(SCREEN_RANCH);
    game_show_toast("A little fire-kitten has arrived at your ranch.");
    autosave();
}

Season game_season(void)
{
    int week = clampi(G.total_weeks, 0, INT_MAX) % WEEKS_PER_YEAR;
    return (Season)(week / WEEKS_PER_SEASON);
}

const char *game_season_name(void)
{
    return SEASON_NAMES[(int)game_season()];
}

int game_year(void)
{
    return G.total_weeks / WEEKS_PER_YEAR + 1;
}

int game_week_of_year(void)
{
    return G.total_weeks % WEEKS_PER_YEAR + 1;
}

bool game_cup_week(void)
{
    return G.total_weeks % WEEKS_PER_SEASON == WEEKS_PER_SEASON - 1;
}

int game_overall_rating(void)
{
    int total = 0;
    for (int i = 0; i < STAT_COUNT; ++i)
        total += G.kilix.stats.value[i];
    return total / STAT_COUNT;
}

const char *game_condition(void)
{
    if (G.kilix.hunger >= HUNGER_STARVE) return "Starving";
    if (G.kilix.fatigue >= 88) return "Exhausted";
    if (G.kilix.stress >= 85) return "Overwhelmed";
    if (G.kilix.form <= 24) return "Flame-faint";
    if (G.kilix.fatigue >= 65) return "Tired";
    if (G.kilix.stress >= 60) return "Restless";
    if (G.kilix.hunger >= HUNGER_WARN) return "Peckish";
    if (G.kilix.form >= 88 && G.kilix.bond >= 75) return "Radiant";
    if (G.kilix.form >= 72) return "Bright-eyed";
    return "Steady";
}

bool game_rival_beaten(int index)
{
    return index >= 0 && index < OPPONENT_COUNT && (G.beaten >> index) & 1u;
}

int game_league_wins(int league)
{
    int wins = 0;
    for (int s = 0; s < RIVALS_PER_LEAGUE; s++)
        wins += game_rival_beaten(rival_index(league, s)) ? 1 : 0;
    return wins;
}

bool game_league_cleared(int league)
{
    return game_league_wins(league) == RIVALS_PER_LEAGUE;
}

/* A league's challengers open with the league; its warden opens once both
 * challengers have fallen.  Every lower league stays open for rematches. */
bool game_rival_unlocked(int index)
{
    if (index < 0 || index >= OPPONENT_COUNT)
        return false;
    const OpponentInfo *rival = &OPPONENTS[index];
    if (rival->league < G.kilix.rank)
        return true;
    if (rival->league > G.kilix.rank)
        return false;
    if (!rival->warden)
        return true;
    for (int s = 0; s < RIVALS_PER_LEAGUE; s++) {
        int other = rival_index(rival->league, s);
        if (!OPPONENTS[other].warden && !game_rival_beaten(other))
            return false;
    }
    return true;
}

void game_advance_week(void)
{
    if (G.total_weeks >= 10000000)
        return;

    ++G.total_weeks;
    G.cup_notice_shown = false;

    G.kilix.stress += 1;
    if (G.kilix.fatigue >= 82)
        G.kilix.form -= 5;
    else if (G.kilix.stress >= 75)
        G.kilix.form -= 4;
    else if (G.kilix.fatigue <= 30 && G.kilix.stress <= 35)
        G.kilix.form += 1;

    G.kilix.hunger += hunger_per_week();
    if (G.kilix.hunger >= HUNGER_STARVE) {
        for (int s = 0; s < STAT_COUNT; ++s)
            G.kilix.stats.value[s] -= 1;
        G.kilix.form -= 6;
        G.kilix.bond -= 3;
    } else if (G.kilix.hunger >= HUNGER_WARN) {
        G.kilix.form -= 2;
    }

    if (G.total_weeks % WEEKS_PER_SEASON == 0)
        G.kilix.bond += 1;
    if (G.total_weeks % WEEKS_PER_YEAR == 0)
        G.kilix.form += 3;

    life_week();
    normalize_game();
    if (life_roll_happening())
        G.pending_happening = true;
    autosave();
}

void begin_event(EventKind kind, const char *title, const char *detail)
{
    memset(&G.event, 0, sizeof(G.event));
    G.event.kind = kind;
    G.event.duration = 1.6f;
    copy_text(G.event.title, sizeof(G.event.title), title);
    copy_text(G.event.detail, sizeof(G.event.detail), detail);
    change_screen(SCREEN_EVENT);
}

/* ---- drills and the economy -------------------------------------------- */

int drill_level(int drill)
{
    int xp = G.drill_xp[clampi(drill, 0, DRILL_COUNT - 1)];
    /* 3, 7, 12, 18 sessions to reach levels 2..5 */
    if (xp >= 18) return 5;
    if (xp >= 12) return 4;
    if (xp >= 7) return 3;
    if (xp >= 3) return 2;
    return 1;
}

static int drill_chance(const DrillInfo *drill)
{
    int chance = drill->success;
    chance += G.kilix.stats.value[STAT_SKILL] / 35;
    chance += G.kilix.bond / 18;
    chance += (G.kilix.form - 50) / 9;
    chance -= G.kilix.fatigue / 4;
    chance -= G.kilix.stress / 5;
    return clampi(chance, 12, 96);
}

float game_drill_condition(int drill_index)
{
    const DrillInfo *drill = &DRILLS[clampi(drill_index, 0, DRILL_COUNT - 1)];
    return clampf((float)drill_chance(drill) / (float)drill->success, 0.5f, 1.15f);
}

void resolve_drill(int index, float quality, bool use_rng)
{
    const DrillInfo *drill = &DRILLS[index];
    int primary_gain, secondary_gain, gain_roll;
    bool success, great;
    int level = drill_level(index);
    char detail[256];

    if (use_rng) {
        int success_roll = rng_range(1, 100);
        gain_roll = rng_range(drill->min_gain, drill->max_gain);
        int great_roll = rng_range(1, 100);
        success = success_roll <= drill_chance(drill);
        great = success && great_roll <= clampi(5 + G.kilix.bond / 5, 5, 30);
    } else {
        quality = clampf(clampf(quality, 0.0f, 1.0f) *
                         game_drill_condition(index), 0.0f, 1.0f);
        success = quality >= 0.30f;
        great = quality >= 0.82f;
        gain_roll = drill->min_gain +
            (int)lroundf((float)(drill->max_gain - drill->min_gain) * quality);
    }

    float growth = life_growth(&G.kilix);
    if (success) {
        primary_gain = (int)lroundf((float)(gain_roll + (great ? 3 : 0) + level - 1)
                                    * growth);
        secondary_gain = (int)lroundf((float)clampi((gain_roll + 1) / 2 + (great ? 1 : 0), 2, 7)
                                      * growth);
        if (primary_gain < 1) primary_gain = 1;
        G.kilix.bond += great ? 3 : 1;
        G.kilix.form += great ? 3 : 1;
    } else {
        primary_gain = 1;
        secondary_gain = 0;
        G.kilix.stress += 4;
        G.kilix.form -= 3;
    }

    G.kilix.stats.value[drill->primary] += primary_gain;
    G.kilix.stats.value[drill->secondary] += secondary_gain;
    G.kilix.fatigue += drill->fatigue;
    G.kilix.stress += drill->stress;
    int old_level = level;
    G.drill_xp[index] += great ? 2 : 1;
    int new_level = drill_level(index);

    /* A great session may inspire the move this drill is about. */
    int move = drill->inspires;
    if (great && move > 0 && move < MOVE_COUNT &&
        !(G.moves_known & (1u << move)) && rng_range(1, 100) <= 30) {
        G.pending_move = true;
        G.pending_move_index = move;
    }
    normalize_game();
    game_advance_week();

    if (great)
        snprintf(detail, sizeof(detail),
                 "A brilliant run! %s +%d and %s +%d. The two of you found a new rhythm.",
                 STAT_NAMES[drill->primary], primary_gain,
                 STAT_NAMES[drill->secondary], secondary_gain);
    else if (success)
        snprintf(detail, sizeof(detail), "%s +%d and %s +%d. A good week's work.",
                 STAT_NAMES[drill->primary], primary_gain,
                 STAT_NAMES[drill->secondary], secondary_gain);
    else
        snprintf(detail, sizeof(detail),
                 "The lesson did not click this week, but %s still grew by %d.",
                 STAT_NAMES[drill->primary], primary_gain);
    if (new_level > old_level) {
        size_t used = strlen(detail);
        snprintf(detail + used, sizeof detail - used,
                 " Drill mastery rose to level %d!", new_level);
    }

    begin_event(EVENT_TRAIN, drill->name, detail);
    G.event.index = index;
    G.event.success = success;
    G.event.great = great;
    G.event.primary = drill->primary;
    G.event.secondary = drill->secondary;
    G.event.gain_primary = primary_gain;
    G.event.gain_secondary = secondary_gain;
    play_sound(great ? SFX_WIN : SFX_TRAIN);
}

void perform_drill(int index)
{
    if (index < 0 || index >= DRILL_COUNT) {
        game_show_toast("That drill is not in the ranch ledger.");
        return;
    }
    if (G.headless || suppress_autosave)
        resolve_drill(index, 0.0f, true);
    else
        enter_drill(index);
}

void perform_rest(void)
{
    int old_fatigue = G.kilix.fatigue;
    int old_stress = G.kilix.stress;
    char detail[256];

    G.kilix.fatigue -= 36;
    G.kilix.stress -= 23;
    G.kilix.form += 8;
    G.kilix.bond += 2;
    normalize_game();
    game_advance_week();
    snprintf(detail, sizeof(detail),
             "%s curled beside the warm stove. Fatigue %d to %d; stress %d to %d.",
             G.kilix.name, old_fatigue, G.kilix.fatigue,
             old_stress, G.kilix.stress);
    begin_event(EVENT_REST, "A Long Catnap", detail);
    G.event.success = true;
    play_sound(SFX_CONFIRM);
}

void use_care_item(int index)
{
    char detail[256];

    if (index < 0 || index >= ITEM_COUNT) {
        game_show_toast("That care item is not available.");
        return;
    }
    const ItemInfo *item = &ITEMS[index];
    if (G.money < item->cost) {
        game_show_toast("Not enough ranch funds for that care item.");
        play_sound(SFX_MOVE);
        return;
    }
    G.money -= item->cost;
    G.kilix.fatigue += item->fatigue;
    G.kilix.stress += item->stress;
    G.kilix.bond += item->bond;
    G.kilix.form += item->form;
    G.kilix.hunger -= item->satiety;
    normalize_game();
    game_advance_week();
    if (item->satiety > 0)
        snprintf(detail, sizeof(detail),
                 "%s devoured the %s. Hunger -%d, bond %+d, form %+d.",
                 G.kilix.name, item->name, item->satiety, item->bond, item->form);
    else
        snprintf(detail, sizeof(detail),
                 "%s enjoyed the %s. Bond %+d, form %+d, stress %+d.",
                 G.kilix.name, item->name, item->bond, item->form, item->stress);
    begin_event(EVENT_FEED, item->name, detail);
    G.event.index = index;
    G.event.success = true;
    G.event.money_delta = -item->cost;
    play_sound(SFX_CONFIRM);
}

void learn_move(int index)
{
    char toast[160];

    if (index < 0 || index >= MOVE_COUNT) {
        game_show_toast("That move is not on the dojo's list.");
        return;
    }
    if (G.moves_known & (1u << index)) {
        game_show_toast("Your Kilix already knows that move.");
        play_sound(SFX_MOVE);
        return;
    }
    if (G.money < MOVES[index].price) {
        game_show_toast("Not enough gold to learn that move.");
        play_sound(SFX_MOVE);
        return;
    }
    G.money -= MOVES[index].price;
    G.moves_known |= (1u << index);
    normalize_game();
    autosave();
    snprintf(toast, sizeof(toast), "%s learned %s!", G.kilix.name,
             MOVES[index].name);
    game_show_toast(toast);
    play_sound(SFX_WIN);
}

static void academy_begin(int stat)
{
    if (stat < 0 || stat >= STAT_COUNT)
        return;
    if (G.money < ACADEMY_COST) {
        game_show_toast("Not enough gold for a coaching session.");
        play_sound(SFX_MOVE);
        return;
    }
    G.money -= ACADEMY_COST;
    G.academy_choice = stat;
    G.academy_phase = 1;
    G.academy_clock = 0.0f;
    play_sound(SFX_TRAIN);
}

static void academy_finish(void)
{
    int stat = clampi(G.academy_choice, 0, STAT_COUNT - 1);
    char detail[256];
    int gain = (int)lroundf((float)ACADEMY_GAIN * life_growth(&G.kilix));

    G.academy_phase = 0;
    G.kilix.stats.value[stat] += gain;
    G.kilix.fatigue += 10;
    normalize_game();
    game_advance_week();
    snprintf(detail, sizeof(detail),
             "A focused coaching session pays off. %s %+d, fatigue +10.",
             STAT_NAMES[stat], gain);
    begin_event(EVENT_TRAIN, "Coaching Session", detail);
    G.event.index = -1 - stat;
    G.event.primary = (StatKind)stat;
    G.event.gain_primary = gain;
    G.event.money_delta = -ACADEMY_COST;
    G.event.success = true;
    play_sound(SFX_WIN);
}

void bank_move(int amount)
{
    if (amount > 0) {
        int m = amount > G.money ? G.money : amount;
        if (m > 99999999 - G.bank)
            m = 99999999 - G.bank;
        if (m <= 0) {
            game_show_toast("No gold in the coffers to deposit.");
            play_sound(SFX_MOVE);
            return;
        }
        G.money -= m;
        G.bank += m;
    } else if (amount < 0) {
        int w = -amount > G.bank ? G.bank : -amount;
        if (w > 99999999 - G.money)
            w = 99999999 - G.money;
        if (w <= 0) {
            game_show_toast("The rent vault is empty.");
            play_sound(SFX_MOVE);
            return;
        }
        G.bank -= w;
        G.money += w;
    } else {
        return;
    }
    normalize_game();
    autosave();
    play_sound(SFX_CONFIRM);
}

static void bank_action(int which)
{
    switch (which) {
    case 0: bank_move(100); break;
    case 1: bank_move(500); break;
    case 2: bank_move(G.money > 0 ? G.money : 1); break;
    case 3: bank_move(-100); break;
    case 4: bank_move(-500); break;
    case 5: bank_move(G.bank > 0 ? -G.bank : -1); break;
    default: break;
    }
}

void game_go_ranch(void)
{
    change_screen(SCREEN_RANCH);
    G.first_visit = false;
}

/* ---- rent and the week's follow-up flow ------------------------------ */

typedef enum { RENT_NOT_DUE, RENT_PAID, RENT_EVICTED } RentResult;

static RentResult try_collect_rent(void)
{
    int rent = rent_amount();
    if (G.total_weeks < G.rent_paid_weeks)
        return RENT_NOT_DUE;
    if (G.bank + G.money >= rent) {
        int from_bank = G.bank >= rent ? rent : G.bank;
        G.bank -= from_bank;
        G.money -= (rent - from_bank);
        G.rent_paid_weeks += MONTH_WEEKS;
        return RENT_PAID;
    }
    return RENT_EVICTED;
}

int game_try_collect_rent(void) { return (int)try_collect_rent(); }

static bool present_rent_event(void)
{
    char detail[256];
    RentResult result = try_collect_rent();

    if (result == RENT_NOT_DUE)
        return false;
    if (result == RENT_PAID) {
        snprintf(detail, sizeof(detail),
                 "The ranch collector calls. Rent of %d G is paid up front for "
                 "the coming month. Vault holds %d G, coffers %d G.",
                 rent_amount(), G.bank, G.money);
        begin_event(EVENT_RENT, "Rent Collected", detail);
        G.event.money_delta = -rent_amount();
        G.event.success = true;
        play_sound(SFX_CONFIRM);
        autosave();
    } else {
        snprintf(detail, sizeof(detail),
                 "Rent of %d G came due and the coffers ran dry. %s and you "
                 "must leave the ranch. Their story joins the Hall of Embers.",
                 rent_amount(), G.kilix.name);
        life_retire(1);
        begin_event(EVENT_EVICTION, "Eviction Notice", detail);
        play_sound(SFX_LOSE);
    }
    return true;
}

static void present_move_learned(void)
{
    char detail[256];
    int move = clampi(G.pending_move_index, 0, MOVE_COUNT - 1);
    G.pending_move = false;
    G.moves_known |= 1u << move;
    snprintf(detail, sizeof detail,
             "Something clicked during training: %s worked out %s all on "
             "its own. It is ready for the arena.",
             G.kilix.name, MOVES[move].name);
    begin_event(EVENT_MOVE_LEARNED, "A New Move!", detail);
    G.event.index = move;
    G.event.success = true;
    play_sound(SFX_WIN);
    autosave();
}

void continue_week_flow(void)
{
    if (G.pending_promotion) {
        char detail[256];
        G.pending_promotion = false;
        if (G.kilix.rank >= RANK_COUNT - 1 && game_league_cleared(RANK_COUNT - 1)
            && !G.champion_seen) {
            G.champion_seen = true;
            autosave();
            change_screen(SCREEN_CHAMPION);
            play_sound(SFX_WIN);
            return;
        }
        snprintf(detail, sizeof(detail),
                 "%s has advanced to the %s League! Three new rivals are waiting.",
                 G.kilix.name, RANK_NAMES[G.kilix.rank]);
        begin_event(EVENT_RANK_UP, "League Promotion", detail);
        G.event.index = G.kilix.rank;
        G.event.success = true;
        play_sound(SFX_WIN);
        return;
    }
    if (G.pending_move) {
        present_move_learned();
        return;
    }
    if (G.pending_retirement) {
        char detail[256];
        G.pending_retirement = false;
        snprintf(detail, sizeof detail,
                 "After %d weeks of training, matches and naps, %s is ready to "
                 "rest by the hearth for good. A young kit with the same spark "
                 "is waiting to carry on the legacy.",
                 G.kilix.age_weeks, G.kilix.name);
        life_retire(0);
        begin_event(EVENT_RETIREMENT, "A Well-Earned Rest", detail);
        G.event.success = true;
        play_sound(G.last_hall_rank >= 0 ? SFX_HALL_ENTRY : SFX_WIN);
        return;
    }
    if (present_rent_event())
        return;
    if (game_cup_week() && !G.cup_notice_shown) {
        char detail[256];
        G.cup_notice_shown = true;
        snprintf(detail, sizeof detail,
                 "The %s Cup is held this week: three bouts in a row with no "
                 "full rest between. Enter it from the Festival Arena for a "
                 "trophy and a fat purse.", game_season_name());
        begin_event(EVENT_CUP_NOTICE, "Festival Cup Week", detail);
        G.event.success = true;
        play_sound(SFX_CONFIRM);
        return;
    }
    if (G.pending_happening) {
        G.pending_happening = false;
        life_present_happening();
        return;
    }
    game_go_ranch();
}

static void dismiss_event(void)
{
    if (G.screen_time < 0.12f)
        return;
    EventState old_event = G.event;
    switch (old_event.kind) {
    case EVENT_EVICTION:
        game_delete_save();
        G.save_exists = false;
        memset(&G.event, 0, sizeof(G.event));
        G.return_screen = SCREEN_TITLE;
        change_screen(SCREEN_HALL);
        return;
    case EVENT_RETIREMENT:
        G.legacy_naming = true;
        G.name_input[0] = '\0';
        G.name_len = 0;
        change_screen(SCREEN_NAMING);
        return;
    case EVENT_HAPPENING:
        if (old_event.choice_count > 0) {
            life_resolve_happening(old_event.choice);
            return;
        }
        break;
    case EVENT_CUP_RESULT:
        break;
    default:
        break;
    }
    continue_week_flow();
}

/* ---- pause menu -------------------------------------------------------- */


int game_pause_items(int out[8])
{
    int n = 0;
    out[n++] = PAUSE_RESUME;
    out[n++] = PAUSE_SETTINGS;
    out[n++] = PAUSE_HELP;
    if (G.screen == SCREEN_BATTLE) {
        if (!G.battle.demo)
            out[n++] = PAUSE_FORFEIT;
    } else if (G.screen == SCREEN_DRILL) {
        out[n++] = PAUSE_ABANDON;
    } else {
        out[n++] = PAUSE_HALL;
        out[n++] = PAUSE_SAVE;
        out[n++] = PAUSE_TITLE;
    }
    out[n++] = PAUSE_QUIT;
    return n;
}

const char *game_pause_label(int id)
{
    switch (id) {
    case PAUSE_RESUME: return "Resume";
    case PAUSE_SETTINGS: return "Settings";
    case PAUSE_HELP: return "Controls";
    case PAUSE_HALL: return "Hall of Embers";
    case PAUSE_SAVE: return "Save Ranch";
    case PAUSE_FORFEIT: return "Forfeit Match";
    case PAUSE_ABANDON: return "End Drill Early";
    case PAUSE_TITLE: return "Save & Title Screen";
    case PAUSE_QUIT: return "Save & Quit Game";
    default: return "";
    }
}

static bool pausable_screen(void)
{
    switch (G.screen) {
    case SCREEN_RANCH: case SCREEN_TRAINING: case SCREEN_CARE:
    case SCREEN_ARENA: case SCREEN_ACADEMY: case SCREEN_DOJO:
    case SCREEN_BANK: case SCREEN_JOURNAL:
        return true;
    case SCREEN_BATTLE:
        return G.battle.phase == BATTLE_ACTIVE ||
               G.battle.phase == BATTLE_COUNTDOWN;
    case SCREEN_DRILL:
        return G.minigame.phase == 1;
    default:
        return false;
    }
}

void game_open_pause(void)
{
    if (!pausable_screen())
        return;
    G.paused = true;
    G.pause_cursor = 0;
    G.confirm_quit = false;
    play_sound(SFX_MOVE);
}

static void open_overlay(Screen screen)
{
    int from = G.screen;
    bool from_play = from == SCREEN_BATTLE || from == SCREEN_DRILL;
    G.return_screen = from;
    if (from_play) {
        /* Keep the fight or drill intact underneath; only the screen id
         * changes, so returning resumes exactly where it paused. */
        G.previous_screen = from;
        G.screen = screen;
        G.screen_time = 0.0f;
        G.paused = false;
    } else {
        change_screen(screen);
    }
}

void game_open_settings(void) { G.settings_cursor = 0; open_overlay(SCREEN_SETTINGS); }
void game_open_help(void) { open_overlay(SCREEN_HELP); }
void game_open_hall(void) { open_overlay(SCREEN_HALL); }

static void close_overlay(void)
{
    int back = G.return_screen;
    if (back == SCREEN_BATTLE || back == SCREEN_DRILL) {
        G.screen = back;
        G.screen_time = 1.0f;
        G.paused = true;
        return;
    }
    if (back < 0 || back >= SCREEN_COUNT || back == SCREEN_SETTINGS ||
        back == SCREEN_HELP || back == SCREEN_HALL)
        back = SCREEN_TITLE;
    if (back == SCREEN_TITLE)
        G.save_exists = game_save_exists();
    change_screen((Screen)back);
}

static void pause_activate(int id)
{
    switch (id) {
    case PAUSE_RESUME:
        G.paused = false;
        break;
    case PAUSE_SETTINGS:
        game_open_settings();
        break;
    case PAUSE_HELP:
        game_open_help();
        break;
    case PAUSE_HALL:
        game_open_hall();
        break;
    case PAUSE_SAVE:
        G.paused = false;
        if (G.demo_active) break;
        game_show_toast(game_save() ? "Ranch record saved."
                                    : "The ranch record could not be saved.");
        break;
    case PAUSE_FORFEIT:
        G.paused = false;
        forfeit_battle();
        break;
    case PAUSE_ABANDON:
        G.paused = false;
        minigame_key(KEY_TAB);   /* minigame.c: end early, bank what was played */
        break;
    case PAUSE_TITLE:
        autosave();
        G.save_exists = game_save_exists();
        change_screen(SCREEN_TITLE);
        break;
    case PAUSE_QUIT:
        if (!G.confirm_quit) {
            G.confirm_quit = true;
            play_sound(SFX_MOVE);
            return;
        }
        if (G.screen != SCREEN_BATTLE && G.screen != SCREEN_DRILL)
            autosave();
        G.quit = true;
        break;
    default:
        break;
    }
    play_sound(SFX_CONFIRM);
}

static void handle_pause_key(int key)
{
    int items[8];
    int n = game_pause_items(items);
    int lower = lower_key(key);
    G.pause_cursor = clampi(G.pause_cursor, 0, n - 1);
    if (key == KEY_ESC || key == KEY_PAUSE) {
        G.paused = false;
        G.confirm_quit = false;
        return;
    }
    if (key == KEY_UP || lower == 'w') {
        G.pause_cursor = wrap_index(G.pause_cursor - 1, n);
        G.confirm_quit = false;
        play_sound(SFX_MOVE);
    } else if (key == KEY_DOWN || lower == 's') {
        G.pause_cursor = wrap_index(G.pause_cursor + 1, n);
        G.confirm_quit = false;
        play_sound(SFX_MOVE);
    } else if (is_confirm_key(key)) {
        pause_activate(items[G.pause_cursor]);
    }
}

/* ---- screen input ------------------------------------------------------ */


static void open_journal(void)
{
    G.journal_page = clampi(G.journal_page, 0, JOURNAL_PAGES - 1);
    G.return_screen = G.screen;
    change_screen(SCREEN_JOURNAL);
}

static void handle_title_key(int key)
{
    int lower = lower_key(key);

    if (key == KEY_UP || lower == 'w') {
        G.title_cursor = wrap_index(G.title_cursor - 1, TITLE_ROWS);
        play_sound(SFX_MOVE);
        return;
    }
    if (key == KEY_DOWN || lower == 's') {
        G.title_cursor = wrap_index(G.title_cursor + 1, TITLE_ROWS);
        play_sound(SFX_MOVE);
        return;
    }
    if (lower == 'c') {
        change_screen(SCREEN_CREDITS);
        return;
    }
    if (lower == 'j') {
        open_journal();
        return;
    }
    if (!is_confirm_key(key))
        return;

    play_sound(SFX_CONFIRM);
    switch (G.title_cursor) {
    case TITLE_CONTINUE:
        if (!G.save_exists) {
            game_show_toast("No ranch record yet - start a new ranch.");
        } else if (game_load()) {
            game_go_ranch();
            game_show_toast("Welcome back to Hearthside Ranch.");
        } else {
            game_show_toast("That ranch record is damaged or unreadable.");
        }
        break;
    case TITLE_NEW:
        G.name_input[0] = '\0';
        G.name_len = 0;
        G.pending_overwrite = false;
        G.legacy_naming = false;
        G.naming_difficulty = G.settings.difficulty;
        change_screen(SCREEN_NAMING);
        break;
    case TITLE_HALL:
        game_open_hall();
        break;
    case TITLE_SETTINGS:
        game_open_settings();
        break;
    case TITLE_QUIT:
        G.quit = true;
        break;
    default:
        break;
    }
}

static void handle_naming_key(int key)
{
    if (key == KEY_ESC) {
        if (G.legacy_naming) {
            game_show_toast("Give the new kit a name to carry the legacy on.");
            return;
        }
        G.pending_overwrite = false;
        change_screen(SCREEN_TITLE);
        return;
    }
    if (!G.legacy_naming && (key == KEY_LEFT || key == KEY_RIGHT || key == KEY_TAB)) {
        G.naming_difficulty = wrap_index(G.naming_difficulty +
                                         (key == KEY_LEFT ? -1 : 1), DIFF_COUNT);
        G.pending_overwrite = false;
        play_sound(SFX_MOVE);
        return;
    }
    if (key == KEY_BACKSPACE || key == '\b' || key == 127) {
        if (G.name_len > 0) {
            --G.name_len;
            G.name_input[G.name_len] = '\0';
        }
        G.pending_overwrite = false;
        return;
    }
    if (is_enter_key(key)) {
        if (G.legacy_naming) {
            life_begin_heir(G.name_len > 0 ? G.name_input : "Spark");
            play_sound(SFX_WIN);
            return;
        }
        if (G.save_exists && !G.pending_overwrite) {
            G.pending_overwrite = true;
            game_show_toast("This replaces your saved ranch. Press Enter again "
                            "to confirm, Esc to cancel.");
            play_sound(SFX_MOVE);
            return;
        }
        G.pending_overwrite = false;
        if (G.naming_difficulty != G.settings.difficulty) {
            G.settings.difficulty = G.naming_difficulty;
            (void)settings_save();
        }
        game_new_ranch(G.name_len > 0 ? G.name_input : "Ember");
        play_sound(SFX_CONFIRM);
        return;
    }
    if (key >= 32 && key <= 126 && G.name_len < 16) {
        G.name_input[G.name_len++] = (char)key;
        G.name_input[G.name_len] = '\0';
        G.pending_overwrite = false;
    }
}


static void activate_ranch_row(int row)
{
    switch (row) {
    case RANCH_DRILLS:
        change_screen(SCREEN_TRAINING);
        break;
    case RANCH_ACADEMY:
        G.academy_phase = 0;
        change_screen(SCREEN_ACADEMY);
        break;
    case RANCH_DOJO:
        G.dojo_cursor = 1;
        for (int i = 1; i < MOVE_COUNT; i++)
            if (!(G.moves_known & (1u << i))) { G.dojo_cursor = i; break; }
        change_screen(SCREEN_DOJO);
        break;
    case RANCH_BANK:
        change_screen(SCREEN_BANK);
        break;
    case RANCH_CATNAP:
        perform_rest();
        break;
    case RANCH_CARE:
        change_screen(SCREEN_CARE);
        break;
    case RANCH_ARENA:
        G.arena_cursor = game_cup_week() ? OPPONENT_COUNT
                                         : rival_index(G.kilix.rank, 0);
        for (int s = 0; s < RIVALS_PER_LEAGUE && !game_cup_week(); s++) {
            int r = rival_index(G.kilix.rank, s);
            if (game_rival_unlocked(r) && !game_rival_beaten(r)) {
                G.arena_cursor = r;
                break;
            }
        }
        change_screen(SCREEN_ARENA);
        break;
    case RANCH_JOURNAL:
        open_journal();
        break;
    default:
        break;
    }
}

static void handle_ranch_key(int key)
{
    int lower = lower_key(key);

    if (key == KEY_ESC) {
        game_open_pause();
        return;
    }
    if (key == KEY_UP || lower == 'w') {
        G.cursor = wrap_index(G.cursor - 1, RANCH_ROWS);
        G.first_visit = false;
        play_sound(SFX_MOVE);
        return;
    }
    if (key == KEY_DOWN || lower == 's') {
        G.cursor = wrap_index(G.cursor + 1, RANCH_ROWS);
        G.first_visit = false;
        play_sound(SFX_MOVE);
        return;
    }
    if (lower == 'v') {
        game_show_toast(game_save() ? "Ranch record saved."
                                    : "The ranch record could not be saved.");
        return;
    }
    if (lower == 'h') {
        game_open_hall();
        return;
    }
    if (lower == 'd') G.cursor = RANCH_DRILLS;
    else if (lower == 't') G.cursor = RANCH_ACADEMY;
    else if (lower == 'o') G.cursor = RANCH_DOJO;
    else if (lower == 'b') G.cursor = RANCH_BANK;
    else if (lower == 'r') G.cursor = RANCH_CATNAP;
    else if (lower == 'c') G.cursor = RANCH_CARE;
    else if (lower == 'a') G.cursor = RANCH_ARENA;
    else if (lower == 'j') G.cursor = RANCH_JOURNAL;
    else if (!is_confirm_key(key))
        return;

    G.first_visit = false;
    play_sound(SFX_CONFIRM);
    activate_ranch_row(G.cursor);
}

/* Generic vertical list: returns true when the key confirmed a row. */
static bool list_key(int key, int *cursor, int count)
{
    int lower = lower_key(key);
    if (key == KEY_UP || lower == 'w') {
        *cursor = wrap_index(*cursor - 1, count);
        play_sound(SFX_MOVE);
    } else if (key == KEY_DOWN || lower == 's') {
        *cursor = wrap_index(*cursor + 1, count);
        play_sound(SFX_MOVE);
    } else if (is_confirm_key(key)) {
        return true;
    }
    return false;
}

static void handle_training_key(int key)
{
    if (key == KEY_ESC) { game_go_ranch(); return; }
    if (list_key(key, &G.drill_cursor, DRILL_COUNT))
        perform_drill(G.drill_cursor);
}

static void handle_care_key(int key)
{
    if (key == KEY_ESC) { game_go_ranch(); return; }
    if (list_key(key, &G.care_cursor, ITEM_COUNT))
        use_care_item(G.care_cursor);
}

static void handle_academy_key(int key)
{
    if (G.academy_phase != 0)
        return;
    if (key == KEY_ESC) { game_go_ranch(); return; }
    if (list_key(key, &G.academy_cursor, STAT_COUNT))
        academy_begin(G.academy_cursor);
}

static void handle_dojo_key(int key)
{
    if (key == KEY_ESC) { game_go_ranch(); return; }
    if (list_key(key, &G.dojo_cursor, MOVE_COUNT))
        learn_move(G.dojo_cursor);
}

static void handle_bank_key(int key)
{
    if (key == KEY_ESC) { game_go_ranch(); return; }
    if (list_key(key, &G.bank_cursor, BANK_ACTIONS))
        bank_action(G.bank_cursor);
}

/* The arena list: index OPPONENT_COUNT is the season cup row (cup weeks). */
static void handle_arena_key(int key)
{
    int lower = lower_key(key);
    int rows = OPPONENT_COUNT + 1;

    if (key == KEY_ESC) { game_go_ranch(); return; }
    if (key == KEY_UP || lower == 'w' || key == KEY_DOWN || lower == 's') {
        int step = (key == KEY_UP || lower == 'w') ? -1 : 1;
        int c = G.arena_cursor;
        for (int tries = 0; tries < rows; tries++) {
            c = wrap_index(c + step, rows);
            if (c == OPPONENT_COUNT ? game_cup_week()
                                    : OPPONENTS[c].league <= G.kilix.rank)
                break;
        }
        G.arena_cursor = c;
        play_sound(SFX_MOVE);
        return;
    }
    if (key == KEY_LEFT || lower == 'a' || key == KEY_RIGHT || lower == 'd') {
        /* Jump a whole league. */
        int step = (key == KEY_LEFT || lower == 'a') ? -1 : 1;
        int league = G.arena_cursor >= OPPONENT_COUNT ? G.kilix.rank
                     : OPPONENTS[G.arena_cursor].league;
        league = clampi(league + step, 0, G.kilix.rank);
        G.arena_cursor = rival_index(league, 0);
        play_sound(SFX_MOVE);
        return;
    }
    if (is_confirm_key(key)) {
        if (G.arena_cursor == OPPONENT_COUNT)
            game_start_cup();
        else
            game_start_battle(G.arena_cursor);
    }
}

static void handle_journal_key(int key)
{
    int lower = lower_key(key);
    if (key == KEY_ESC) {
        int back = G.return_screen;
        if (back == SCREEN_TITLE || back == SCREEN_CHAMPION)
            change_screen((Screen)back);
        else
            game_go_ranch();
        return;
    }
    if (key == KEY_LEFT || key == KEY_UP || lower == 'a' || lower == 'w') {
        G.journal_page = wrap_index(G.journal_page - 1, JOURNAL_PAGES);
        play_sound(SFX_MOVE);
    } else if (key == KEY_RIGHT || key == KEY_DOWN || lower == 'd' ||
               lower == 's' || is_confirm_key(key)) {
        G.journal_page = wrap_index(G.journal_page + 1, JOURNAL_PAGES);
        play_sound(SFX_MOVE);
    }
}


static void settings_adjust(int row, int dir)
{
    switch (row) {
    case SET_VOLUME:
        G.settings.volume = clampi(G.settings.volume + dir, 0, 10);
        if (G.settings.volume > 0) G.sound_on = true;
        break;
    case SET_SOUND: G.sound_on = !G.sound_on; break;
    case SET_SHAKE: G.settings.shake = !G.settings.shake; break;
    case SET_FLASHES: G.settings.flashes = !G.settings.flashes; break;
    case SET_HINTS: G.settings.hints = !G.settings.hints; break;
    case SET_DIFFICULTY:
        G.settings.difficulty = wrap_index(G.settings.difficulty + dir, DIFF_COUNT);
        break;
    default:
        return;
    }
    sound_set_volume(G.sound_on ? G.settings.volume : 0);
    (void)settings_save();
    play_sound(SFX_MOVE);
}

static void handle_settings_key(int key)
{
    int lower = lower_key(key);
    if (key == KEY_ESC) {
        if (G.kilix.name[0] && G.save_exists && G.return_screen != SCREEN_TITLE
            && G.return_screen != SCREEN_BATTLE && G.return_screen != SCREEN_DRILL)
            autosave();
        close_overlay();
        return;
    }
    if (key == KEY_LEFT || lower == 'a') {
        settings_adjust(G.settings_cursor, -1);
        return;
    }
    if (key == KEY_RIGHT || lower == 'd') {
        settings_adjust(G.settings_cursor, 1);
        return;
    }
    if (list_key(key, &G.settings_cursor, SET_ROWS)) {
        if (G.settings_cursor == SET_BACK)
            handle_settings_key(KEY_ESC);
        else
            settings_adjust(G.settings_cursor, 1);
    }
}

static void handle_event_key(int key)
{
    int lower = lower_key(key);
    if (G.event.choice_count > 0) {
        if (key == KEY_LEFT || key == KEY_UP || lower == 'a' || lower == 'w') {
            G.event.choice = wrap_index(G.event.choice - 1, G.event.choice_count);
            play_sound(SFX_MOVE);
            return;
        }
        if (key == KEY_RIGHT || key == KEY_DOWN || lower == 'd' || lower == 's') {
            G.event.choice = wrap_index(G.event.choice + 1, G.event.choice_count);
            play_sound(SFX_MOVE);
            return;
        }
        if (key == '1' || key == '2') {
            G.event.choice = clampi(key - '1', 0, G.event.choice_count - 1);
            dismiss_event();
            return;
        }
        if (key == KEY_ESC) {
            G.event.choice = G.event.choice_count - 1;
            dismiss_event();
            return;
        }
    }
    if (is_confirm_key(key) || key == KEY_ESC)
        dismiss_event();
}

void game_handle_key(int key)
{
    int lower = lower_key(key);

    G.idle_time = 0.0f;
    if (G.demo_active) {
        game_stop_demo();
        return;
    }
    if (G.screen != SCREEN_NAMING) {
        if (lower == 'p') key = KEY_PAUSE;
        else if (key == '?') key = KEY_HELP;
    }
    if (G.paused) {
        handle_pause_key(key);
        return;
    }
    if (lower == 'm' && G.screen != SCREEN_NAMING) {
        G.sound_on = !G.sound_on;
        sound_set_volume(G.sound_on ? G.settings.volume : 0);
        game_show_toast(G.sound_on ? "Sound is on." : "Sound is off.");
        if (G.sound_on)
            play_sound(SFX_CONFIRM);
        (void)settings_save();
        bool live = G.screen == SCREEN_BATTLE || G.screen == SCREEN_DRILL;
        if (G.save_exists && G.kilix.name[0] && !live)
            autosave();
        return;
    }
    if (key == KEY_HELP && G.screen != SCREEN_NAMING && G.screen != SCREEN_HELP) {
        game_open_help();
        return;
    }
    if (key == KEY_PAUSE && G.screen != SCREEN_NAMING) {
        game_open_pause();
        return;
    }
    if (lower == 'q' && (G.screen == SCREEN_TITLE || G.screen == SCREEN_RANCH
                         || G.screen == SCREEN_CHAMPION)) {
        G.quit = true;
        return;
    }

    switch ((Screen)G.screen) {
    case SCREEN_TITLE: handle_title_key(key); break;
    case SCREEN_NAMING: handle_naming_key(key); break;
    case SCREEN_RANCH: handle_ranch_key(key); break;
    case SCREEN_TRAINING: handle_training_key(key); break;
    case SCREEN_CARE: handle_care_key(key); break;
    case SCREEN_ARENA: handle_arena_key(key); break;
    case SCREEN_BATTLE: battle_key(key); break;
    case SCREEN_DRILL: minigame_key(key); break;
    case SCREEN_ACADEMY: handle_academy_key(key); break;
    case SCREEN_DOJO: handle_dojo_key(key); break;
    case SCREEN_BANK: handle_bank_key(key); break;
    case SCREEN_EVENT: handle_event_key(key); break;
    case SCREEN_JOURNAL: handle_journal_key(key); break;
    case SCREEN_SETTINGS: handle_settings_key(key); break;
    case SCREEN_HELP:
    case SCREEN_HALL:
        if (is_confirm_key(key) || key == KEY_ESC)
            close_overlay();
        break;
    case SCREEN_CREDITS:
        if (is_confirm_key(key) || key == KEY_ESC)
            change_screen(SCREEN_TITLE);
        break;
    case SCREEN_CHAMPION:
        if (lower == 'j') {
            open_journal();
        } else if (is_confirm_key(key) || key == KEY_ESC) {
            if (G.screen_time > 0.4f)
                continue_week_flow();
        }
        break;
    default:
        change_screen(SCREEN_TITLE);
        break;
    }
}

/* ---- pointer ----------------------------------------------------------- */

static int *screen_cursor(int *count)
{
    if (G.paused) {
        int items[8];
        *count = game_pause_items(items);
        return &G.pause_cursor;
    }
    switch (G.screen) {
    case SCREEN_TITLE: *count = TITLE_ROWS; return &G.title_cursor;
    case SCREEN_RANCH: *count = RANCH_ROWS; return &G.cursor;
    case SCREEN_TRAINING: *count = DRILL_COUNT; return &G.drill_cursor;
    case SCREEN_CARE: *count = ITEM_COUNT; return &G.care_cursor;
    case SCREEN_ARENA: *count = OPPONENT_COUNT + 1; return &G.arena_cursor;
    case SCREEN_ACADEMY: *count = STAT_COUNT; return &G.academy_cursor;
    case SCREEN_DOJO: *count = MOVE_COUNT; return &G.dojo_cursor;
    case SCREEN_BANK: *count = BANK_ACTIONS; return &G.bank_cursor;
    case SCREEN_SETTINGS: *count = SET_ROWS; return &G.settings_cursor;
    case SCREEN_JOURNAL: *count = JOURNAL_PAGES; return &G.journal_page;
    case SCREEN_EVENT: *count = G.event.choice_count; return &G.event.choice;
    case SCREEN_BATTLE: *count = MOVE_COUNT; return &G.battle.selected_move;
    default: *count = 0; return NULL;
    }
}

void game_pointer(int hotspot_id, bool click)
{
    if (hotspot_id <= 0)
        return;
    if (click)
        G.idle_time = 0.0f;
    if (G.demo_active) {
        if (click) game_stop_demo();
        return;
    }
    if (hotspot_id & 0x20000) {
        if (click)
            game_handle_key(hotspot_id & 0xFFFF);
        return;
    }
    if (!(hotspot_id & 0x10000))
        return;
    int index = hotspot_id & 0xFFFF;
    int count = 0;
    int *cursor = screen_cursor(&count);
    if (!cursor || index < 0 || index >= count)
        return;
    if (G.screen == SCREEN_ARENA && !G.paused &&
        (index == OPPONENT_COUNT ? !game_cup_week()
                                 : OPPONENTS[index].league > G.kilix.rank))
        return;
    if (*cursor != index) {
        *cursor = index;
        if (!click)
            play_sound(SFX_MOVE);
        G.confirm_quit = false;
    }
    if (click) {
        if (G.screen == SCREEN_JOURNAL && !G.paused)
            return;                       /* selecting a page is enough */
        game_handle_key(KEY_ENTER);
    }
}

/* ---- attract mode ------------------------------------------------------ */

void game_start_demo(void)
{
    if (G.demo_active || G.headless)
        return;
    static unsigned demo_count;
    demo_backup = G;
    G.demo_active = true;
    /* Vary each exhibition without touching the saved RNG: the whole state,
     * RNG included, is restored when it ends. */
    G.rng ^= 0x9e3779b9u * ++demo_count;
    if (!G.rng) G.rng = 1u;
    int league = rng_range(0, RANK_COUNT - 1);
    int rival = rival_index(league, rng_range(0, RIVALS_PER_LEAGUE - 1));
    Monster demo;
    memset(&demo, 0, sizeof demo);
    copy_text(demo.name, sizeof demo.name, "Ember");
    for (int i = 0; i < STAT_COUNT; i++)
        demo.stats.value[i] = clampi(OPPONENTS[rival].stats.value[i] + 8, 1, 999);
    demo.bond = 80;
    demo.form = 85;
    demo.rank = league;
    demo.generation = 1;
    demo.lifespan = 200;
    demo.personality_seed = 7;
    G.kilix = demo;
    G.moves_known = (1u << MOVE_COUNT) - 1u;
    G.difficulty = DIFF_STANDARD;
    game_start_battle(rival);
    G.battle.demo = true;
    G.battle.autopilot = true;
    G.battle.phase = BATTLE_COUNTDOWN;
    G.battle.countdown = 2.4f;
}

void game_stop_demo(void)
{
    if (!G.demo_active)
        return;
    float now = G.time;
    float ambient = G.ambient_phase;
    G = demo_backup;
    G.time = now;
    G.ambient_phase = ambient;
    G.demo_active = false;
    G.idle_time = 0.0f;
    change_screen(SCREEN_TITLE);
}

/* ---- tick -------------------------------------------------------------- */

static void tick_step(float dt)
{
    G.time += dt;
    G.screen_time += dt;
    G.ambient_phase += dt * 0.22f;
    if (G.ambient_phase > 4096.0f)
        G.ambient_phase -= 4096.0f;
    G.toast_timer = clampf(G.toast_timer - dt, 0.0f, 30.0f);
    G.autosave_flash = clampf(G.autosave_flash - dt, 0.0f, 30.0f);

    if (G.screen == SCREEN_TITLE && !G.demo_active) {
        G.idle_time += dt;
        if (G.idle_time >= ATTRACT_IDLE_SECONDS && !G.headless)
            game_start_demo();
    }
    if (G.paused)
        return;
    if (G.screen == SCREEN_EVENT)
        G.event.timer = clampf(G.event.timer + dt, 0.0f, G.event.duration);
    else if (G.screen == SCREEN_BATTLE)
        battle_tick(dt);
    else if (G.screen == SCREEN_DRILL)
        minigame_tick(dt);
    else if (G.screen == SCREEN_ACADEMY && G.academy_phase == 1) {
        G.academy_clock += dt;
        if (G.academy_clock >= ACADEMY_ANIM)
            academy_finish();
    }
}

void game_tick(float dt)
{
    float remaining;

    if (!isfinite(dt) || dt <= 0.0f)
        return;
    remaining = clampf(dt, 0.0f, 0.25f);
    while (remaining > 0.0f) {
        float step = remaining > TICK_DT ? TICK_DT : remaining;
        tick_step(step);
        remaining -= step;
        if (remaining < 0.000001f)
            remaining = 0.0f;
    }
}

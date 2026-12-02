/*
 * A Kilix's life: stages, lifespan wear, retirement into the Hall of
 * Embers, the next generation's inheritance, and weekly happenings.
 */
#include "kilix.h"

#include <math.h>
#include <string.h>

LifeStage life_stage(const Monster *monster)
{
    int life = monster->lifespan > 0 ? monster->lifespan : 1;
    float f = (float)monster->age_weeks / (float)life;
    if (f < 0.15f) return LIFE_KIT;
    if (f < 0.65f) return LIFE_PRIME;
    if (f < 0.85f) return LIFE_SEASONED;
    return LIFE_ELDER;
}

float life_growth(const Monster *monster)
{
    static const float growth[4] = { 1.0f, 1.2f, 0.9f, 0.6f };
    return growth[life_stage(monster)];
}

/* One week of a life: age, wear from overwork and hunger, a longer life from
 * steady good care, and the slow fade of an elder's gifts. */
void life_week(void)
{
    Monster *k = &G.kilix;
    k->age_weeks++;
    if (k->fatigue >= 85 || k->stress >= 85)
        k->lifespan--;
    if (k->hunger >= HUNGER_STARVE)
        k->lifespan--;
    if (k->form >= 80 && k->bond >= 70 && k->fatigue < 60) {
        k->vigor++;
        if (k->vigor >= 4) {
            k->vigor = 0;
            k->lifespan++;
        }
    }
    if (k->lifespan < k->age_weeks)
        k->lifespan = k->age_weeks;
    if (life_stage(k) == LIFE_ELDER && k->age_weeks % 6 == 0)
        for (int s = 0; s < STAT_COUNT; s++)
            k->stats.value[s] -= 1;
    if (k->age_weeks >= k->lifespan)
        G.pending_retirement = true;
}

int legend_score(const Monster *monster)
{
    int rating = 0;
    for (int i = 0; i < STAT_COUNT; i++)
        rating += monster->stats.value[i];
    rating /= STAT_COUNT;
    int score = monster->rank * 1000 + monster->total_wins * 40 +
                monster->cups_won * 600 + rating * 5;
    if (monster->rank == RANK_COUNT - 1 && G.champion_seen)
        score += 2000;
    static const int diff_bonus[DIFF_COUNT] = { 80, 100, 125 };
    return score * diff_bonus[clampi(G.difficulty, 0, DIFF_COUNT - 1)] / 100;
}

int hall_insert(Hall *hall, const HallEntry *entry)
{
    int at = hall->count;
    while (at > 0 && hall->entries[at - 1].score < entry->score)
        at--;
    if (at >= HALL_SIZE)
        return -1;
    int last = hall->count < HALL_SIZE ? hall->count : HALL_SIZE - 1;
    for (int i = last; i > at; i--)
        hall->entries[i] = hall->entries[i - 1];
    hall->entries[at] = *entry;
    if (hall->count < HALL_SIZE)
        hall->count++;
    return at;
}

void life_retire(int cause)
{
    HallEntry entry;
    memset(&entry, 0, sizeof entry);
    copy_text(entry.name, sizeof entry.name, G.kilix.name);
    entry.generation = G.kilix.generation;
    entry.weeks = G.kilix.age_weeks;
    entry.rank = G.kilix.rank;
    entry.wins = G.kilix.total_wins;
    entry.losses = G.kilix.total_losses;
    entry.cups = G.kilix.cups_won;
    entry.rating = game_overall_rating();
    entry.score = legend_score(&G.kilix);
    entry.difficulty = G.difficulty;
    entry.cause = cause;
    G.heir_parent = G.kilix;
    G.last_hall_rank = G.demo_active ? -1 : hall_insert(&G.hall, &entry);
    (void)hall_save();
}

/* The heir: a new kit that keeps a share of the parent's growth, one of its
 * learned moves and a head start on trust.  The ranch, its money, trophies
 * and drill mastery carry on; the leagues start over. */
void life_begin_heir(const char *name)
{
    static const int base[STAT_COUNT] = { 48, 43, 52, 39, 47, 44 };
    const Monster *parent = &G.heir_parent;
    Monster kit;
    memset(&kit, 0, sizeof kit);
    copy_text(kit.name, sizeof kit.name, name);
    for (int s = 0; s < STAT_COUNT; s++) {
        int above = parent->stats.value[s] - base[s];
        kit.stats.value[s] = base[s] + (above > 0 ? above * 15 / 100 : 0);
    }
    kit.fatigue = 8;
    kit.stress = 5;
    kit.bond = 55;
    kit.form = 75;
    kit.hunger = 20;
    kit.generation = parent->generation + 1;
    kit.lifespan = 160 + rng_range(0, 32) + clampi(parent->cups_won, 0, 8);
    unsigned personality = rng_next();
    kit.personality_seed = personality ? personality : 0x51f15e5du;

    uint32_t inherited = 1u;
    int learned[MOVE_COUNT];
    int n = 0;
    for (int i = 1; i < MOVE_COUNT; i++)
        if (G.moves_known & (1u << i))
            learned[n++] = i;
    if (n > 0)
        inherited |= 1u << learned[rng_range(0, n - 1)];

    G.kilix = kit;
    G.moves_known = inherited;
    G.beaten = 0;
    G.champion_seen = false;
    G.legacy_naming = false;
    G.pending_retirement = false;
    normalize_game();
    if (!game_autosave_suppressed())
        game_save();
    char toast[160];
    snprintf(toast, sizeof toast, "%s, generation %d, joins the ranch.",
             G.kilix.name, G.kilix.generation);
    continue_week_flow();
    game_show_toast(toast);
}

/* ---- weekly happenings ------------------------------------------------- */

static bool happening_eligible(int index)
{
    const HappeningInfo *h = &HAPPENINGS[index];
    if (h->season >= 0 && h->season != (int)game_season())
        return false;
    switch (index) {
    case 0: return G.money >= 90;              /* merchant */
    case 6: return true;                       /* roof */
    case 7: return G.kilix.total_wins >= 2;    /* fan letter */
    case 13: return G.kilix.rank >= 1;         /* old rival */
    default: return true;
    }
}

bool life_roll_happening(void)
{
    if (G.total_weeks - G.last_happening_week < 2)
        return false;
    if (rng_range(1, 100) > 22)
        return false;
    int pool[HAPPENING_COUNT];
    int n = 0;
    for (int i = 0; i < HAPPENING_COUNT; i++)
        if (happening_eligible(i))
            pool[n++] = i;
    if (n == 0)
        return false;
    G.happening = pool[rng_range(0, n - 1)];
    G.last_happening_week = G.total_weeks;
    return true;
}

static void add_stat(int stat, int amount)
{
    G.kilix.stats.value[stat] += amount;
}

/* Effects of happenings without a choice, applied when they appear. */
static void apply_plain(int index, char *out, size_t size)
{
    Monster *k = &G.kilix;
    switch (index) {
    case 1:
        if (k->bond >= 60) {
            k->bond += 3;
            snprintf(out, size, "%s curled up against you through every "
                     "thunderclap. Bond +3.", k->name);
        } else {
            k->stress += 8;
            snprintf(out, size, "%s hid under the hay all night. Stress +8.",
                     k->name);
        }
        break;
    case 2: {
        int coins = rng_range(60, 180);
        G.money += coins;
        snprintf(out, size, "%s dug up a little pouch of %d G!", k->name, coins);
        G.event.money_delta = coins;
        break;
    }
    case 4:
        k->bond += 4;
        snprintf(out, size, "It is clearly a priceless treasure. Bond +4.");
        break;
    case 5:
        add_stat(STAT_SKILL, 2);
        k->stress -= 6;
        snprintf(out, size, "Focus +2, stress -6.");
        break;
    case 7:
        k->form += 5;
        k->bond += 2;
        snprintf(out, size, "%s will not stop admiring it. Form +5, bond +2.",
                 k->name);
        break;
    case 8:
        k->form += 6;
        k->stress -= 8;
        snprintf(out, size, "Form +6, stress -8.");
        break;
    case 10:
        k->hunger -= 35;
        k->bond += 3;
        snprintf(out, size, "Hunger -35, bond +3.");
        break;
    case 11:
        k->bond += 5;
        k->stress -= 4;
        snprintf(out, size, "Everyone gathers round the little flame. Bond +5.");
        break;
    case 13:
        add_stat(STAT_POWER, 2);
        add_stat(STAT_DEFENSE, 2);
        snprintf(out, size, "Claw +2, Guard +2.");
        break;
    default:
        out[0] = '\0';
        break;
    }
}

void life_present_happening(void)
{
    int index = clampi(G.happening, 0, HAPPENING_COUNT - 1);
    const HappeningInfo *h = &HAPPENINGS[index];
    char detail[256];
    char effect[160];

    memset(&G.event, 0, sizeof G.event);
    if (h->choice[0]) {
        snprintf(detail, sizeof detail, "%s", h->text);
        begin_event(EVENT_HAPPENING, h->title, detail);
        G.event.choice_count = 2;
        copy_text(G.event.choice_label[0], sizeof G.event.choice_label[0], h->choice[0]);
        copy_text(G.event.choice_label[1], sizeof G.event.choice_label[1], h->choice[1]);
    } else {
        EventState saved;
        memset(&saved, 0, sizeof saved);
        G.event = saved;
        apply_plain(index, effect, sizeof effect);
        int money = G.event.money_delta;
        normalize_game();
        snprintf(detail, sizeof detail, "%s %s", h->text, effect);
        begin_event(EVENT_HAPPENING, h->title, detail);
        G.event.money_delta = money;
    }
    G.event.index = index;
    G.event.success = true;
    play_sound(SFX_CONFIRM);
}

void life_resolve_happening(int choice)
{
    int index = clampi(G.event.index, 0, HAPPENING_COUNT - 1);
    Monster *k = &G.kilix;
    char detail[256];
    int money = 0;

    detail[0] = '\0';
    switch (index) {
    case 0:
        if (choice == 0 && G.money >= 90) {
            G.money -= 90;
            money = -90;
            k->bond += 10;
            k->form += 15;
            k->stress -= 12;
            snprintf(detail, sizeof detail, "%s savoured every sparkling crumb. "
                     "Bond +10, form +15.", k->name);
        } else {
            snprintf(detail, sizeof detail, "The cart rattles off over the hill.");
        }
        break;
    case 3:
        if (choice == 0) {
            int a = rng_range(0, STAT_COUNT - 1);
            int b = (a + rng_range(1, STAT_COUNT - 1)) % STAT_COUNT;
            add_stat(a, 3);
            add_stat(b, 3);
            k->fatigue += 10;
            snprintf(detail, sizeof detail, "A lively bout! %s +3, %s +3, "
                     "fatigue +10.", STAT_NAMES[a], STAT_NAMES[b]);
        } else {
            snprintf(detail, sizeof detail, "The trainer tips their hat and "
                     "wanders on.");
        }
        break;
    case 6:
        if (choice == 0 && G.money >= 150) {
            G.money -= 150;
            money = -150;
            snprintf(detail, sizeof detail, "Patched and dry. The barn smells "
                     "of fresh pine.");
        } else {
            k->stress += 8;
            k->form -= 4;
            snprintf(detail, sizeof detail, "Drip. Drip. Drip. Stress +8, "
                     "form -4.");
        }
        break;
    case 9:
        if (choice == 0) {
            k->stress -= 6;
            k->fatigue -= 6;
            snprintf(detail, sizeof detail, "Splashes everywhere. Stress -6, "
                     "fatigue -6.");
        } else {
            add_stat(STAT_LIFE, 4);
            k->fatigue += 14;
            snprintf(detail, sizeof detail, "Tough going, but Heart +4. "
                     "Fatigue +14.");
        }
        break;
    case 12:
        if (choice == 0) {
            k->stress -= 10;
            snprintf(detail, sizeof detail, "The sky fills with drifting "
                     "lights. Stress -10.");
        } else {
            G.money += 120;
            money = 120;
            k->fatigue += 8;
            snprintf(detail, sizeof detail, "The crowd loves a fire-kitten "
                     "juggling sparks. +120 G, fatigue +8.");
        }
        break;
    default:
        break;
    }
    normalize_game();
    if (!game_autosave_suppressed())
        game_save();
    begin_event(EVENT_HAPPENING, HAPPENINGS[index].title, detail);
    G.event.index = index;
    G.event.success = true;
    G.event.money_delta = money;
    play_sound(SFX_CONFIRM);
}

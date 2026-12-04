/*
 * Deterministic self-test of the rules: run by `make test` through
 * `--selftest <seed> <weeks>`.  Everything runs headless inside a private
 * temporary data directory and restores the global state afterwards.
 */
#define _POSIX_C_SOURCE 200809L

#include "kilix.h"

#include <errno.h>
#include <math.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>
#include <unistd.h>

static int failures;
static char test_dir[400];

#define CHECK(condition, message) \
    do { \
        if (!(condition)) { \
            fprintf(stderr, "game selftest: %s (line %d)\n", (message), __LINE__); \
            ++failures; \
        } \
    } while (0)

static void test_init(unsigned seed)
{
    game_init(seed, true);
    G.headless = true;
    copy_text(G.data_dir, sizeof G.data_dir, test_dir);
    G.save_override = false;
    G.save_path[0] = '\0';
    G.save_exists = false;
    memset(&G.hall, 0, sizeof G.hall);
    G.settings.difficulty = DIFF_STANDARD;
    G.naming_difficulty = DIFF_STANDARD;
}

static bool state_invariants(void)
{
    if (G.screen < 0 || G.screen >= SCREEN_COUNT || G.rng == 0 ||
        G.total_weeks < 0 || G.money < 0 || G.money > 99999999 ||
        G.bank < 0 || G.kilix.age_weeks > G.total_weeks ||
        G.kilix.rank < 0 || G.kilix.rank >= RANK_COUNT ||
        !memchr(G.kilix.name, '\0', sizeof G.kilix.name) ||
        G.kilix.generation < 1 || G.kilix.lifespan < 1)
        return false;
    for (int i = 0; i < STAT_COUNT; ++i)
        if (G.kilix.stats.value[i] < 1 || G.kilix.stats.value[i] > 999)
            return false;
    if (G.kilix.fatigue < 0 || G.kilix.fatigue > 100 || G.kilix.stress < 0 ||
        G.kilix.stress > 100 || G.kilix.bond < 0 || G.kilix.bond > 100 ||
        G.kilix.form < 0 || G.kilix.form > 100 || G.kilix.hunger < 0 ||
        G.kilix.hunger > 100)
        return false;
    if (!isfinite(G.time) || !isfinite(G.screen_time) || !isfinite(G.toast_timer))
        return false;
    if (G.screen == SCREEN_BATTLE) {
        const BattleState *b = &G.battle;
        if (b->opponent < 0 || b->opponent >= OPPONENT_COUNT ||
            b->selected_move < 0 || b->selected_move >= MOVE_COUNT ||
            !isfinite(b->player_hp) || !isfinite(b->enemy_hp) ||
            b->player_hp < 0.0f || b->player_hp > b->player_max_hp + 0.01f ||
            b->enemy_hp < 0.0f || b->enemy_hp > b->enemy_max_hp + 0.01f ||
            b->player_guts < 0.0f || b->player_guts > 100.0f ||
            b->enemy_guts < 0.0f || b->enemy_guts > 100.0f ||
            b->distance < 0.0f || b->distance > 1.0f || b->timer < 0.0f ||
            b->enemy_pending < -1 || b->enemy_pending >= RIVAL_MOVE_COUNT)
            return false;
    }
    return true;
}

static uint32_t scripted_growth(unsigned seed, int weeks)
{
    test_init(seed);
    game_new_ranch("Test Kilix");
    for (int i = 0; i < weeks; ++i) {
        int before = G.total_weeks;
        if (G.kilix.fatigue >= 72 || G.kilix.stress >= 72)
            perform_rest();
        else if (G.kilix.hunger >= 60 && G.money >= ITEMS[0].cost)
            use_care_item(0);
        else if (i % 9 == 8 && G.money >= ITEMS[i % ITEM_COUNT].cost)
            use_care_item(i % ITEM_COUNT);
        else
            perform_drill(i % DRILL_COUNT);
        if (G.total_weeks != before + 1 || !state_invariants()) {
            ++failures;
            fprintf(stderr, "game selftest: scripted week %d broke an invariant\n", i);
            break;
        }
        if (G.pending_retirement) {
            life_retire(0);
            life_begin_heir("Heir");
        }
        G.pending_happening = false;
        G.pending_move = false;
        game_go_ranch();
    }
    return persistent_digest();
}

static void strong_kilix(int value)
{
    for (int i = 0; i < STAT_COUNT; ++i)
        G.kilix.stats.value[i] = value;
    G.kilix.form = 100;
    G.kilix.bond = 100;
    G.kilix.fatigue = 0;
    G.kilix.stress = 0;
}

/* Fight the current battle to the end without settling it. */
static int fight_out(bool autopilot, int max_frames)
{
    G.battle.phase = BATTLE_ACTIVE;
    G.battle.autopilot = autopilot;
    for (int f = 0; f < max_frames && G.battle.phase != BATTLE_FINISHED; f++) {
        game_tick(TICK_DT);
        if (!state_invariants()) {
            ++failures;
            fprintf(stderr, "game selftest: battle invariant broke at frame %d\n", f);
            break;
        }
    }
    return G.battle.phase == BATTLE_FINISHED ? G.battle.winner : -9;
}

static FxKind last_fx(void)
{
    return G.battle.fx[(G.battle.fx_head - 1u) % FX_QUEUE].kind;
}

/* Prepare an active fight against `opponent` with the rival about to strike
 * with move `move`. */
static void arm_strike(int opponent, int move, float distance)
{
    G.screen = SCREEN_ARENA;
    game_start_battle(opponent);
    BattleState *b = &G.battle;
    b->phase = BATTLE_ACTIVE;
    b->distance = distance;
    b->enemy_pending = move;
    b->enemy_windup_total = 0.5f;
    b->enemy_windup = 0.001f;
    b->hitstop = 0.0f;
    b->player_guts = 100.0f;
    b->enemy_cooldown = 0.0f;
}

static float drive_minigame(int drill, bool skilled)
{
    enter_drill(drill);
    MinigameState *m = &G.minigame;
    m->phase = 1;
    m->clock = 0.0f;
    m->round = 0;
    m->quality = 0.0f;
    mg_begin_round(m);
    const float dt = 1.0f / 60.0f;
    int guard = 0;
    while (m->phase == 1 && guard++ < 200000) {
        switch (m->type) {
        case MG_TIMING: {
            float mk = triangle_wave(m->clock * m->marker_vel);
            if (skilled ? fabsf(mk - m->target) < 0.02f : m->clock > 0.05f)
                minigame_key(KEY_ENTER);
            else
                minigame_tick(dt);
            break;
        }
        case MG_REACTION:
            if (skilled) {
                if (m->cue_live) minigame_key(KEY_ENTER); else minigame_tick(dt);
            } else {
                if (!m->cue_live && m->clock > 0.1f) minigame_key(KEY_ENTER);
                else minigame_tick(dt);
            }
            break;
        case MG_MEMORY:
            if (m->showing) minigame_tick(dt);
            else minigame_key('1' + (skilled ? m->seq[m->seq_pos]
                                             : ((m->seq[m->seq_pos] + 1) & 3)));
            break;
        case MG_MASH:
            if (skilled) minigame_key(KEY_ENTER);
            minigame_tick(dt);
            break;
        case MG_HOLD:
            if (skilled && fabsf(m->marker - m->target) > 0.03f)
                minigame_key(m->marker > m->target ? KEY_LEFT : KEY_RIGHT);
            minigame_tick(dt);
            break;
        case MG_RHYTHM: {
            float beat = RHY_FIRST + (float)m->round * RHY_PERIOD;
            if (skilled && m->cue_live && fabsf(m->clock - beat) < 0.03f)
                minigame_key(KEY_ENTER);
            else
                minigame_tick(dt);
            break;
        }
        default:
            minigame_tick(dt);
            break;
        }
    }
    return m->phase == 2 ? m->quality : -1.0f;
}

static void dismiss(void)
{
    game_tick(0.15f);
    game_handle_key(KEY_ENTER);
}

/* ---- sections -------------------------------------------------------------- */

static void test_determinism(unsigned seed, int weeks)
{
    uint32_t a = scripted_growth(seed, weeks);
    int total = G.total_weeks;
    uint32_t b = scripted_growth(seed, weeks);
    CHECK(a == b, "identical seeds and choices must produce identical growth");
    CHECK(total == weeks && G.total_weeks == weeks, "scripted calendar lost or duplicated a week");
    CHECK(game_year() == weeks / WEEKS_PER_YEAR + 1, "year calculation is incorrect");
    CHECK(game_week_of_year() == weeks % WEEKS_PER_YEAR + 1, "week-of-year calculation is incorrect");
}

static void test_calendar(unsigned seed)
{
    test_init(seed);
    game_new_ranch("Cal");
    G.total_weeks = 11;
    CHECK(game_season() == SEASON_BLOOM && game_week_of_year() == 12, "last Bloomtide week");
    CHECK(game_cup_week(), "the last week of a season is cup week");
    game_advance_week();
    CHECK(game_season() == SEASON_SUN && game_week_of_year() == 13, "Highsun boundary");
    CHECK(!game_cup_week(), "the first week of a season is not cup week");
    G.total_weeks = 47;
    CHECK(game_year() == 1 && game_week_of_year() == 48, "last ranch-year week");
    game_advance_week();
    CHECK(game_year() == 2 && game_week_of_year() == 1 && game_season() == SEASON_BLOOM,
          "ranch-year rollover");
}

static void test_flow(unsigned seed)
{
    test_init(seed);
    G.title_cursor = TITLE_NEW;
    game_handle_key(KEY_ENTER);
    CHECK(G.screen == SCREEN_NAMING, "title did not open naming");
    game_handle_key(KEY_RIGHT);
    CHECK(G.naming_difficulty == DIFF_FIERCE, "right arrow did not pick the next difficulty");
    game_handle_key(KEY_LEFT);
    game_handle_key(KEY_LEFT);
    CHECK(G.naming_difficulty == DIFF_COZY, "left arrow did not pick the previous difficulty");
    game_handle_key('A');
    game_handle_key('s');
    game_handle_key('h');
    game_handle_key(KEY_BACKSPACE);
    game_handle_key('h');
    game_handle_key(KEY_ENTER);
    CHECK(G.screen == SCREEN_RANCH && strcmp(G.kilix.name, "Ash") == 0,
          "naming did not create the requested Kilix");
    CHECK(G.difficulty == DIFF_COZY && rent_amount() == 700 && hunger_per_week() == 11,
          "the chosen difficulty must shape rent and hunger");
    CHECK(G.kilix.generation == 1 && G.kilix.lifespan >= 160, "a new Kilix needs a lifespan");

    G.cursor = RANCH_CATNAP;
    int before = G.total_weeks;
    game_handle_key(KEY_ENTER);
    CHECK(G.screen == SCREEN_EVENT && G.total_weeks == before + 1, "catnap must take one week");
    game_handle_key(KEY_ENTER);
    CHECK(G.screen == SCREEN_EVENT, "a fresh event must ignore a held key");
    dismiss();
    CHECK(G.screen == SCREEN_RANCH && G.total_weeks == before + 1, "event did not return cleanly");

    G.cursor = RANCH_CARE;
    game_handle_key(KEY_ENTER);
    G.money = 0;
    before = G.total_weeks;
    game_handle_key(KEY_ENTER);
    CHECK(G.screen == SCREEN_CARE && G.total_weeks == before, "unaffordable care spent a week");
    game_handle_key(KEY_ESC);
    CHECK(G.screen == SCREEN_RANCH, "Esc from care must return to the ranch");

    /* Shortcut keys select rows. */
    game_handle_key('j');
    CHECK(G.screen == SCREEN_JOURNAL, "J must open the field guide");
    game_handle_key(KEY_DOWN);
    CHECK(G.journal_page == 1, "Down must turn the guide's page");
    game_handle_key(KEY_ESC);
    CHECK(G.screen == SCREEN_RANCH, "Esc must close the guide");
}

static void test_leagues(unsigned seed)
{
    test_init(seed);
    game_new_ranch("League");
    G.rent_paid_weeks = 1000;
    CHECK(game_rival_unlocked(rival_index(0, 0)) && game_rival_unlocked(rival_index(0, 1)),
          "a league's challengers open with it");
    CHECK(!game_rival_unlocked(rival_index(0, 2)), "a warden waits for both challengers");
    CHECK(!game_rival_unlocked(rival_index(1, 0)), "a higher league stays locked");
    int before = G.total_weeks;
    G.screen = SCREEN_ARENA;
    game_start_battle(rival_index(0, 2));
    CHECK(G.screen == SCREEN_ARENA && G.total_weeks == before, "a locked warden started a match");

    strong_kilix(500);
    G.money = 1200;
    /* Esc on the ready card backs out for free. */
    G.arena_cursor = 0;
    game_handle_key(KEY_ENTER);
    CHECK(G.screen == SCREEN_BATTLE && G.battle.phase == BATTLE_READY, "arena did not open the ready card");
    game_handle_key(KEY_ESC);
    CHECK(G.screen == SCREEN_ARENA && G.total_weeks == before, "Esc on the ready card must be free");

    for (int s = 0; s < RIVALS_PER_LEAGUE; s++) {
        int idx = rival_index(0, s);
        int money = G.money, wins = G.kilix.total_wins;
        G.screen = SCREEN_ARENA;
        game_start_battle(idx);
        CHECK(G.screen == SCREEN_BATTLE, "an open rival did not start");
        game_tick(0.3f);
        game_handle_key(KEY_ENTER);
        CHECK(G.battle.phase == BATTLE_COUNTDOWN, "Enter on the ready card starts the countdown");
        for (int f = 0; f < 300 && G.battle.phase == BATTLE_COUNTDOWN; f++)
            game_tick(TICK_DT);
        CHECK(G.battle.phase == BATTLE_ACTIVE, "the countdown must ring the bell");
        int winner = fight_out(true, 60 * 90);
        CHECK(winner == 1, "a strong Kilix must beat a Kindling rival");
        for (int f = 0; f < 60; f++) game_tick(TICK_DT);
        game_handle_key(KEY_ENTER);
        CHECK(G.screen == SCREEN_EVENT && G.event.kind == EVENT_BATTLE_RESULT,
              "battle did not settle into a result");
        CHECK(G.kilix.total_wins == wins + 1 && G.money == money + OPPONENTS[idx].prize,
              "battle accounting must happen exactly once");
        CHECK(game_rival_beaten(idx), "a win must mark the rival beaten");
        for (int f = 0; f < 120; f++) game_tick(TICK_DT);
        CHECK(G.kilix.total_wins == wins + 1, "a settled battle was counted twice");
        if (s < RIVALS_PER_LEAGUE - 1) {
            CHECK(G.kilix.rank == 0, "promotion came before the warden fell");
            dismiss();
            CHECK(G.screen == SCREEN_RANCH || G.screen == SCREEN_EVENT, "result did not move on");
            while (G.screen == SCREEN_EVENT) dismiss();
        }
    }
    CHECK(G.kilix.rank == 1, "beating all three rivals must promote");
    dismiss();
    CHECK(G.screen == SCREEN_EVENT && G.event.kind == EVENT_RANK_UP, "promotion event is missing");
    dismiss();
    while (G.screen == SCREEN_EVENT) dismiss();
    CHECK(G.screen == SCREEN_RANCH, "promotion did not return to the ranch");

    /* A rematch in a cleared league pays half and never promotes. */
    int money = G.money, weeks = G.total_weeks;
    G.screen = SCREEN_ARENA;
    game_start_battle(0);
    G.battle.phase = BATTLE_FINISHED;
    G.battle.winner = 1;
    settle_battle();
    CHECK(G.money == money + OPPONENTS[0].prize / 2, "a rematch pays half the purse");
    CHECK(G.kilix.rank == 1 && G.total_weeks == weeks + 1, "a rematch spends a week, no promotion");
}

static void test_battle_mechanics(unsigned seed)
{
    test_init(seed);
    game_new_ranch("Fighter");
    G.rent_paid_weeks = 1000;
    strong_kilix(120);
    G.moves_known = (1u << MOVE_COUNT) - 1u;

    /* Range: a move that cannot reach does nothing. */
    G.screen = SCREEN_ARENA;
    game_start_battle(0);
    G.battle.phase = BATTLE_ACTIVE;
    G.battle.distance = 0.95f;
    G.battle.player_guts = 100.0f;
    float hp = G.battle.enemy_hp;
    game_use_move(0);
    CHECK(G.battle.enemy_hp == hp && G.battle.player_guts == 100.0f,
          "an out-of-range move must not fire or spend Will");

    /* Dodge: out of the wind-up's band when it lands. */
    const RivalMove *close = &OPPONENTS[0].moves[0];
    arm_strike(0, 0, clampf((close->max_range + 15.0f) / 100.0f, 0.0f, 1.0f));
    hp = G.battle.player_hp;
    battle_tick(TICK_DT);
    CHECK(last_fx() == FX_DODGE && G.battle.player_hp == hp, "stepping out of reach must dodge");

    /* Parry: a fresh brace turns the blow and staggers the rival. */
    float mid = (close->min_range + close->max_range) * 0.005f;
    bool parried = false;
    int parry_cues = game_sound_count(SFX_PARRY);
    for (int t = 0; t < 40 && !parried; t++) {
        arm_strike(0, 0, mid);
        hp = G.battle.player_hp;
        battle_guard();
        battle_tick(TICK_DT);
        if (last_fx() == FX_MISS) continue;
        parried = last_fx() == FX_PARRY;
        CHECK(parried && G.battle.player_hp == hp && G.battle.enemy_stagger > 0.0f &&
              G.battle.parries == 1, "an early brace must parry");
        break;
    }
    CHECK(parried, "no parry happened in 40 tries");
    CHECK(game_sound_count(SFX_PARRY) == parry_cues + 1, "a parry must ring its own cue");

    /* A late brace still cuts the damage well below an open hit. */
    int open_damage = -1, braced_damage = -1;
    for (int t = 0; t < 80 && (open_damage < 0 || braced_damage < 0); t++) {
        bool brace = open_damage >= 0;
        arm_strike(0, 0, mid);
        G.rng = 12345u;                      /* same rolls for both cases */
        hp = G.battle.player_hp;
        if (brace) {
            battle_guard();
            G.battle.guard_age = PARRY_WINDOW + 0.05f;
        }
        battle_tick(TICK_DT);
        if (last_fx() == FX_MISS) continue;
        int taken = (int)(hp - G.battle.player_hp + 0.5f);
        if (brace) braced_damage = taken; else open_damage = taken;
    }
    CHECK(open_damage > 0 && braced_damage >= 0 && braced_damage * 2 < open_damage,
          "a late brace must at least halve a blow");

    /* Counter: a heavy hit during the wind-up breaks it. */
    bool countered = false;
    int stagger_cues = game_sound_count(SFX_STAGGER);
    for (int t = 0; t < 40 && !countered; t++) {
        arm_strike(0, 0, 0.20f);
        G.battle.enemy_windup = 0.4f;
        G.battle.player_cooldown = 0.0f;
        game_use_move(0);
        if (G.battle.hits_landed == 0) continue;
        countered = last_fx() == FX_COUNTER || G.battle.enemy_windup <= 0.0f;
        CHECK(countered && G.battle.enemy_pending == -1, "a heavy hit must break a wind-up");
    }
    CHECK(countered, "no counter happened in 40 tries");
    CHECK(game_sound_count(SFX_STAGGER) == stagger_cues + 1,
          "a broken wind-up must play the stagger cue");

    /* Hearth Roar powers the next landed hit; Cinder Feint drains Will. */
    G.screen = SCREEN_ARENA;
    game_start_battle(0);
    G.battle.phase = BATTLE_ACTIVE;
    G.battle.distance = 0.5f;
    G.battle.player_guts = 100.0f;
    game_use_move(5);
    CHECK(G.battle.power_up && last_fx() == FX_POWERUP, "Hearth Roar must power up");
    bool drained = false;
    for (int t = 0; t < 40 && !drained; t++) {
        G.battle.phase = BATTLE_ACTIVE;
        G.battle.distance = 0.2f;
        G.battle.player_guts = 100.0f;
        G.battle.player_cooldown = 0.0f;
        G.battle.enemy_guts = 60.0f;
        G.battle.enemy_hp = G.battle.enemy_max_hp;
        game_use_move(4);
        drained = G.battle.enemy_guts < 60.0f;
    }
    CHECK(drained, "Cinder Feint must drain the rival's Will");

    /* Bond: a distrustful Kilix sulks sometimes, a devoted one never. */
    int sulks = 0;
    G.kilix.bond = 0;
    for (int t = 0; t < 200; t++) {
        G.battle.phase = BATTLE_ACTIVE;
        G.battle.sulk = 0.0f;
        G.battle.player_cooldown = 0.0f;
        G.battle.player_guts = 100.0f;
        G.battle.distance = 0.2f;
        G.battle.enemy_hp = G.battle.enemy_max_hp;
        game_use_move(0);
        if (G.battle.sulk > 0.0f) sulks++;
    }
    CHECK(sulks > 20 && sulks < 60, "a bond-0 Kilix should sulk about a quarter of the time");
    G.kilix.bond = 100;
    sulks = 0;
    for (int t = 0; t < 200; t++) {
        G.battle.phase = BATTLE_ACTIVE;
        G.battle.sulk = 0.0f;
        G.battle.player_cooldown = 0.0f;
        G.battle.player_guts = 100.0f;
        G.battle.distance = 0.2f;
        G.battle.enemy_hp = G.battle.enemy_max_hp;
        game_use_move(0);
        if (G.battle.sulk > 0.0f) sulks++;
    }
    CHECK(sulks == 0, "a devoted Kilix must never sulk");

    /* The battle clock ends a fight on Heart percentage. */
    G.screen = SCREEN_ARENA;
    game_start_battle(0);
    G.battle.phase = BATTLE_ACTIVE;
    G.battle.timer = 0.01f;
    G.battle.enemy_hp = G.battle.enemy_max_hp * 0.5f;
    G.battle.enemy_cooldown = 10.0f;
    battle_tick(TICK_DT);
    CHECK(G.battle.phase == BATTLE_FINISHED && G.battle.winner == 1,
          "time must go to the fighter with more Heart left");
}

static void test_ai(unsigned seed)
{
    test_init(seed);
    game_new_ranch("AI");
    G.rent_paid_weeks = 100000;
    G.moves_known = (1u << MOVE_COUNT) - 1u;
    G.kilix.rank = RANK_COUNT - 1;
    G.beaten = (1u << OPPONENT_COUNT) - 1u;

    /* A Kilix well above a rival beats every one of them on auto-battle. */
    for (int r = 0; r < OPPONENT_COUNT; r++) {
        strong_kilix(clampi(OPPONENTS[r].stats.value[0] + 160, 1, 999));
        G.screen = SCREEN_ARENA;
        game_start_battle(r);
        int winner = fight_out(true, 60 * 80);
        if (winner != 1)
            fprintf(stderr, "game selftest: lost to %s on auto\n", OPPONENTS[r].name);
        CHECK(winner == 1, "a much stronger Kilix must beat every rival");
    }
    /* A fresh kit loses to the Crown warden. */
    strong_kilix(48);
    G.screen = SCREEN_ARENA;
    game_start_battle(OPPONENT_COUNT - 1);
    CHECK(fight_out(true, 60 * 80) == -1, "a fresh kit must lose to the Crown warden");

    /* Kiters hold the gap open; brawlers close it. */
    float kite = 0.0f, brawl = 0.0f;
    int kiter = -1, brawler = -1;
    for (int r = 0; r < OPPONENT_COUNT; r++) {
        if (OPPONENTS[r].style == STYLE_KITER && kiter < 0) kiter = r;
        if (OPPONENTS[r].style == STYLE_BRAWLER && brawler < 0) brawler = r;
    }
    CHECK(kiter >= 0 && brawler >= 0, "the roster needs a kiter and a brawler");
    strong_kilix(400);
    for (int pass = 0; pass < 2; pass++) {
        int r = pass == 0 ? kiter : brawler;
        G.screen = SCREEN_ARENA;
        game_start_battle(r);
        G.battle.phase = BATTLE_ACTIVE;
        G.battle.distance = 0.5f;
        float sum = 0.0f;
        for (int f = 0; f < 600; f++) {
            game_tick(TICK_DT);
            G.battle.player_hp = G.battle.player_max_hp;
            sum += G.battle.distance;
        }
        if (pass == 0) kite = sum / 600.0f; else brawl = sum / 600.0f;
    }
    if (!(kite > brawl + 0.15f)) fprintf(stderr, "kite %.3f brawl %.3f\n", kite, brawl);
    CHECK(kite > brawl + 0.15f, "a kiter must keep more distance than a brawler");

    /* Same seed, same fight. */
    unsigned digest[2];
    for (int pass = 0; pass < 2; pass++) {
        test_init(seed);
        game_new_ranch("Det");
        G.moves_known = (1u << MOVE_COUNT) - 1u;
        strong_kilix(200);
        G.screen = SCREEN_ARENA;
        game_start_battle(1);
        fight_out(true, 60 * 70);
        digest[pass] = (unsigned)(G.battle.player_hp * 100.0f) * 31u +
                       (unsigned)(G.battle.enemy_hp * 100.0f) + G.battle.fx_head * 7u;
    }
    CHECK(digest[0] == digest[1], "battles must be deterministic for a seed");

    /* Difficulty scales rivals and the ledger. */
    G.difficulty = DIFF_COZY;
    float cozy = difficulty_rival_scale();
    int cozy_rent = rent_amount();
    G.difficulty = DIFF_FIERCE;
    CHECK(difficulty_rival_scale() > cozy && rent_amount() > cozy_rent &&
          hunger_per_week() > 11, "Fierce must be harder than Cozy");
}

static void test_cups(unsigned seed)
{
    test_init(seed);
    game_new_ranch("Cup");
    G.rent_paid_weeks = 100000;
    G.moves_known = (1u << MOVE_COUNT) - 1u;
    G.total_weeks = 5;
    G.screen = SCREEN_ARENA;
    game_start_cup();
    CHECK(G.screen == SCREEN_ARENA, "the cup must refuse outside cup week");

    G.total_weeks = WEEKS_PER_SEASON - 1;
    strong_kilix(400);
    int money = G.money, weeks = G.total_weeks;
    game_start_cup();
    CHECK(G.screen == SCREEN_BATTLE && G.battle.cup && G.battle.cup_bout == 0, "cup did not start");
    for (int bout = 0; bout < CUP_BOUTS; bout++) {
        CHECK(G.battle.cup_bout == bout, "cup bouts out of order");
        CHECK(G.battle.opponent == rival_index(G.kilix.rank, bout), "cup faced the wrong rival");
        CHECK(fight_out(true, 60 * 80) == 1, "a strong Kilix must win each cup bout");
        if (bout > 0)
            CHECK(G.total_weeks == weeks, "cup bouts must share one week");
        for (int f = 0; f < 60; f++) game_tick(TICK_DT);
        settle_battle();
    }
    CHECK(G.screen == SCREEN_EVENT && G.event.kind == EVENT_CUP_RESULT && G.event.success,
          "a swept cup must end in a cup result");
    CHECK(game_sound_count(SFX_CUP_WIN) == 1, "a swept cup must play the cup fanfare once");
    CHECK(G.total_weeks == weeks + 1, "a cup must cost exactly one week");
    CHECK(G.trophies[SEASON_BLOOM] == 1 && G.kilix.cups_won == 1 && G.money > money,
          "a swept cup awards a trophy, a cup and a purse");

    /* Losing the first bout ends the cup with no trophy. */
    G.total_weeks = 2 * WEEKS_PER_SEASON - 1;
    weeks = G.total_weeks;
    G.screen = SCREEN_ARENA;
    game_start_cup();
    G.battle.phase = BATTLE_FINISHED;
    G.battle.winner = -1;
    settle_battle();
    CHECK(G.event.kind == EVENT_CUP_RESULT && !G.event.success && G.trophies[SEASON_SUN] == 0,
          "an early cup loss gives no trophy");
    CHECK(game_sound_count(SFX_CUP_WIN) == 1, "a lost cup must not play the cup fanfare");
    CHECK(G.total_weeks == weeks + 1, "a lost cup still costs one week");
}

static void test_life(unsigned seed)
{
    test_init(seed);
    game_new_ranch("Elder");
    Monster m = G.kilix;
    m.lifespan = 100;
    m.age_weeks = 10;  CHECK(life_stage(&m) == LIFE_KIT, "kit stage");
    m.age_weeks = 40;  CHECK(life_stage(&m) == LIFE_PRIME, "prime stage");
    m.age_weeks = 70;  CHECK(life_stage(&m) == LIFE_SEASONED, "seasoned stage");
    m.age_weeks = 90;  CHECK(life_stage(&m) == LIFE_ELDER, "elder stage");
    m.age_weeks = 40;
    float prime = life_growth(&m);
    m.age_weeks = 90;
    CHECK(prime > life_growth(&m), "a prime Kilix must grow faster than an elder");

    /* Good care stretches a life; overwork shortens it. */
    G.kilix.form = 95; G.kilix.bond = 90; G.kilix.fatigue = 10;
    int life = G.kilix.lifespan;
    for (int i = 0; i < 8; i++) { G.kilix.form = 95; G.kilix.bond = 90; G.kilix.fatigue = 10; life_week(); }
    CHECK(G.kilix.lifespan > life, "steady good care must lengthen a life");
    life = G.kilix.lifespan;
    G.kilix.fatigue = 95;
    life_week();
    CHECK(G.kilix.lifespan < life, "overwork must shorten a life");

    /* Retirement: the flow presents it, the hall records it, the heir inherits. */
    G.rent_paid_weeks = 100000;
    G.money = 5000;
    G.kilix.rank = 2;
    G.kilix.total_wins = 9;
    G.kilix.stats.value[STAT_POWER] = 343;
    G.moves_known = 1u | (1u << 3);
    G.beaten = 0x3Fu;
    G.kilix.age_weeks = G.kilix.lifespan - 1;
    G.total_weeks = G.kilix.age_weeks;
    perform_rest();
    CHECK(G.pending_retirement, "reaching the lifespan must flag retirement");
    dismiss();
    CHECK(G.screen == SCREEN_EVENT && G.event.kind == EVENT_RETIREMENT, "retirement event missing");
    CHECK(G.hall.count == 1 && G.last_hall_rank == 0 && strcmp(G.hall.entries[0].name, "Elder") == 0,
          "a retiree must enter the Hall of Embers");
    CHECK(game_sound_count(SFX_HALL_ENTRY) == 1, "entering the Hall must play its chime");
    dismiss();
    CHECK(G.screen == SCREEN_NAMING && G.legacy_naming, "retirement must lead to naming the heir");
    game_handle_key(KEY_ESC);
    CHECK(G.screen == SCREEN_NAMING, "the heir cannot be skipped");
    game_handle_key('K');
    game_handle_key('i');
    game_handle_key('t');
    game_handle_key(KEY_ENTER);
    CHECK(strcmp(G.kilix.name, "Kit") == 0 && G.kilix.generation == 2, "the heir must be generation 2");
    CHECK(G.kilix.age_weeks == 0 && G.kilix.rank == 0 && G.beaten == 0,
          "the heir starts young in the first league");
    CHECK(G.kilix.stats.value[STAT_POWER] ==
          43 + (G.heir_parent.stats.value[STAT_POWER] - 43) * 15 / 100,
          "the heir inherits 15% of its parent's growth");
    CHECK((G.moves_known & 1u) && (G.moves_known & (1u << 3)), "the heir inherits a learned move");
    CHECK(G.money == 5000 || G.screen == SCREEN_EVENT, "the ranch keeps its gold");

    /* Hall ordering and capacity. */
    Hall hall;
    memset(&hall, 0, sizeof hall);
    for (int i = 0; i < HALL_SIZE + 4; i++) {
        HallEntry e;
        memset(&e, 0, sizeof e);
        snprintf(e.name, sizeof e.name, "K%d", i);
        e.generation = 1;
        e.score = (i * 37) % 23 * 100;
        (void)hall_insert(&hall, &e);
    }
    CHECK(hall.count == HALL_SIZE, "the hall holds ten legends");
    bool sorted = true;
    for (int i = 1; i < hall.count; i++)
        if (hall.entries[i - 1].score < hall.entries[i].score) sorted = false;
    CHECK(sorted, "the hall must stay sorted by score");
    HallEntry low;
    memset(&low, 0, sizeof low);
    copy_text(low.name, sizeof low.name, "Low");
    low.generation = 1;
    low.score = -1;
    CHECK(hall_insert(&hall, &low) == -1, "a full hall rejects a lower score");

    /* Hall and settings persist. */
    G.hall = hall;
    CHECK(hall_save(), "hall did not save");
    memset(&G.hall, 0, sizeof G.hall);
    CHECK(hall_load() && G.hall.count == HALL_SIZE &&
          G.hall.entries[0].score == hall.entries[0].score, "hall did not round-trip");
    G.settings.volume = 3;
    G.settings.shake = false;
    G.settings.difficulty = DIFF_FIERCE;
    CHECK(settings_save(), "settings did not save");
    G.settings.volume = 9;
    G.settings.shake = true;
    G.settings.difficulty = DIFF_COZY;
    CHECK(settings_load() && G.settings.volume == 3 && !G.settings.shake &&
          G.settings.difficulty == DIFF_FIERCE, "settings did not round-trip");
}

static void test_happenings(unsigned seed)
{
    test_init(seed);
    game_new_ranch("Happy");
    G.rent_paid_weeks = 100000;
    int count = 0;
    int last = -100;
    bool spaced = true;
    for (int w = 0; w < 400; w++) {
        G.total_weeks = w;
        if (life_roll_happening()) {
            if (w - last < 2) spaced = false;
            last = w;
            count++;
            const HappeningInfo *h = &HAPPENINGS[G.happening];
            if (h->season >= 0 && h->season != (int)game_season()) spaced = false;
        }
    }
    CHECK(count > 30 && count < 160, "happenings should come now and then");
    CHECK(spaced, "happenings must be spaced and in season");

    /* The merchant: buying costs 90 G and lifts bond; with no gold, nothing. */
    G.happening = 0;
    G.money = 500;
    G.kilix.bond = 50;
    life_present_happening();
    CHECK(G.event.choice_count == 2, "the merchant offers a choice");
    G.event.choice = 0;
    game_tick(0.2f);
    game_handle_key(KEY_ENTER);
    CHECK(G.money == 410 && G.kilix.bond == 60, "buying from the merchant");
    dismiss();
    G.happening = 0;
    G.money = 10;
    life_present_happening();
    game_tick(0.2f);
    game_handle_key('1');
    CHECK(G.money == 10, "a broke ranch cannot buy from the merchant");

    /* A plain happening applies its effect when it appears. */
    G.happening = 2;
    G.money = 100;
    life_present_happening();
    CHECK(G.money > 100 && G.event.money_delta == G.money - 100, "the buried pouch pays out");
}

static void test_drills(unsigned seed)
{
    test_init(seed);
    game_new_ranch("Drill");
    G.rent_paid_weeks = 100000;
    G.drill_xp[0] = 0;  CHECK(drill_level(0) == 1, "mastery 1");
    G.drill_xp[0] = 3;  CHECK(drill_level(0) == 2, "mastery 2");
    G.drill_xp[0] = 18; CHECK(drill_level(0) == 5, "mastery 5");

    int gains[2];
    for (int pass = 0; pass < 2; pass++) {
        test_init(seed);
        game_new_ranch("Drill");
        G.rent_paid_weeks = 100000;
        G.drill_xp[1] = pass ? 18 : 0;
        int before = G.kilix.stats.value[DRILLS[1].primary];
        resolve_drill(1, 0.7f, false);
        gains[pass] = G.kilix.stats.value[DRILLS[1].primary] - before;
    }
    CHECK(gains[1] > gains[0], "mastery must raise drill gains");

    for (int d = 0; d < DRILL_COUNT; d++) {
        float skilled = drive_minigame(d, true);
        float sloppy = drive_minigame(d, false);
        CHECK(skilled >= 0.0f && sloppy >= 0.0f, "a drill mini-game failed to terminate");
        CHECK(skilled > sloppy + 0.15f, "skilled drill play must clearly beat sloppy play");
        CHECK(skilled >= 0.5f, "a well-played drill should score at least half");
    }

    /* A brilliant session can teach the drill's move. */
    bool learned = false;
    for (int t = 0; t < 200 && !learned; t++) {
        test_init(seed + (unsigned)t);
        game_new_ranch("Muse");
        G.rent_paid_weeks = 100000;
        G.moves_known = 1u;
        resolve_drill(0, 1.0f, false);
        if (G.pending_move) {
            int move = G.pending_move_index;
            dismiss();
            CHECK(G.screen == SCREEN_EVENT && G.event.kind == EVENT_MOVE_LEARNED,
                  "an inspired move must be announced");
            CHECK(G.moves_known & (1u << move), "an inspired move must be learned");
            learned = true;
        }
    }
    CHECK(learned, "brilliant drills never taught a move");

    /* Drill Esc: free in the countdown, pause when live, banked on the result. */
    test_init(seed);
    game_new_ranch("Esc");
    G.rent_paid_weeks = 100000;
    enter_drill(0);
    int weeks = G.total_weeks;
    game_handle_key(KEY_ESC);
    CHECK(G.total_weeks == weeks && G.screen == SCREEN_TRAINING, "countdown Esc must be free");
    enter_drill(0);
    G.minigame.phase = 1;
    G.minigame.rounds = 3;
    game_handle_key(KEY_ESC);
    CHECK(G.paused && G.screen == SCREEN_DRILL && G.total_weeks == weeks,
          "Esc in a live drill must pause, not forfeit");
    int items[8];
    int n = game_pause_items(items);
    int abandon = -1;
    for (int i = 0; i < n; i++) if (items[i] == PAUSE_ABANDON) abandon = i;
    CHECK(abandon >= 0, "the drill pause menu offers ending early");
    G.pause_cursor = abandon;
    game_handle_key(KEY_ENTER);
    CHECK(G.total_weeks == weeks + 1 && G.screen == SCREEN_EVENT,
          "ending a drill early still spends its week");
    dismiss();
    enter_drill(0);
    G.minigame.phase = 2;
    G.minigame.quality = 0.9f;
    G.kilix.fatigue = G.kilix.stress = 20;
    weeks = G.total_weeks;
    int stat = G.kilix.stats.value[DRILLS[0].primary];
    game_handle_key(KEY_ESC);
    CHECK(G.total_weeks == weeks + 1 && G.kilix.stats.value[DRILLS[0].primary] > stat,
          "Esc on a drill result must bank the session");
}

static void test_economy(unsigned seed)
{
    test_init(seed);
    game_new_ranch("Coin");
    G.bank = 0;
    G.total_weeks = 3; G.rent_paid_weeks = 4; G.money = 1500;
    CHECK(game_try_collect_rent() == 0 && G.money == 1500, "rent charged early");
    G.total_weeks = 4;
    CHECK(game_try_collect_rent() == 1 && G.money == 500 && G.rent_paid_weeks == 8,
          "rent must be collected up front");
    CHECK(game_try_collect_rent() == 0, "rent must not double-charge");
    G.total_weeks = 8; G.money = 200;
    CHECK(game_try_collect_rent() == 2 && G.rent_paid_weeks == 8 && G.money == 200,
          "an unpayable rent must evict without touching the ledger");

    G.money = 1000; G.bank = 0;
    bank_move(600);
    CHECK(G.bank == 600 && G.money == 400, "deposit");
    bank_move(-250);
    CHECK(G.bank == 350 && G.money == 650, "withdrawal");
    bank_move(9999);
    CHECK(G.bank == 1000 && G.money == 0, "deposits cap at the coffers");
    G.bank = 700; G.money = 500; G.total_weeks = 20; G.rent_paid_weeks = 20;
    CHECK(game_try_collect_rent() == 1 && G.bank == 0 && G.money == 200, "rent drains the vault first");
    G.money = 99999999; G.bank = 500;
    long total = (long)G.money + (long)G.bank;
    bank_move(G.money);
    CHECK((long)G.money + (long)G.bank == total, "a capped transfer must conserve gold");

    G.rent_paid_weeks = 100000;
    G.kilix.hunger = 82;
    G.kilix.stats.value[STAT_LIFE] = 60;
    game_advance_week();
    CHECK(G.kilix.hunger > 82 && G.kilix.stats.value[STAT_LIFE] < 60, "starving costs stats");
    G.money = 2000; G.kilix.hunger = 90;
    use_care_item(0);
    CHECK(G.kilix.hunger < 90, "food must reduce hunger");

    G.moves_known = 1u; G.money = 2000;
    int weeks = G.total_weeks;
    learn_move(1);
    CHECK((G.moves_known & 2u) && G.money == 2000 - MOVES[1].price && G.total_weeks == weeks,
          "learning a move costs gold and no week");
    G.money = 0;
    learn_move(2);
    CHECK(!(G.moves_known & 4u), "an unaffordable move must not be learned");

    /* Forfeit through the pause menu at an unpayable rent still evicts. */
    G.screen = SCREEN_ARENA;
    game_start_battle(0);
    G.battle.phase = BATTLE_ACTIVE;
    G.total_weeks = 12; G.rent_paid_weeks = 12; G.money = 0; G.bank = 0;
    game_handle_key(KEY_ESC);
    CHECK(G.paused, "Esc in a live battle must pause");
    int items[8];
    int n = game_pause_items(items);
    for (int i = 0; i < n; i++) if (items[i] == PAUSE_FORFEIT) G.pause_cursor = i;
    game_handle_key(KEY_ENTER);
    CHECK(G.screen == SCREEN_EVENT && G.event.kind == EVENT_BATTLE_RESULT, "forfeit result");
    dismiss();
    CHECK(G.screen == SCREEN_EVENT && G.event.kind == EVENT_EVICTION,
          "a forfeit at an unpayable rent must still evict");
    dismiss();
    CHECK(G.screen == SCREEN_HALL && G.hall.count >= 1 && G.hall.entries[0].cause == 1,
          "an eviction ends in the hall");

    /* The champion screen hands over to the week flow (rent included). */
    test_init(seed);
    game_new_ranch("Crown");
    G.screen = SCREEN_CHAMPION;
    G.screen_time = 1.0f;
    G.kilix.rank = RANK_COUNT - 1;
    G.total_weeks = 24; G.rent_paid_weeks = 24; G.money = 0; G.bank = 0;
    game_handle_key(KEY_ENTER);
    CHECK(G.screen == SCREEN_EVENT && G.event.kind == EVENT_EVICTION,
          "champion exit must still collect rent");
}

static void test_saves(unsigned seed)
{
    test_init(seed);
    game_new_ranch("Saver");
    G.difficulty = DIFF_FIERCE;
    G.trophies[2] = 3;
    G.drill_xp[4] = 7;
    G.beaten = 0x15u;
    G.kilix.generation = 3;
    G.kilix.cups_won = 2;
    CHECK(game_save(), "could not save into the private data directory");
    CHECK(game_save_exists(), "a saved ranch must be found");
    uint32_t digest = persistent_digest();
    G.money = 1;
    G.kilix.stats.value[0] = 1;
    G.trophies[2] = 0;
    CHECK(game_load(), "a valid save did not load");
    CHECK(persistent_digest() == digest && G.difficulty == DIFF_FIERCE &&
          G.trophies[2] == 3 && G.kilix.generation == 3, "save round-trip changed the ranch");

    char path[600];
    snprintf(path, sizeof path, "%s/kilix-rancher/ranch.save", test_dir);
    FILE *bad = fopen(path, "wb");
    CHECK(bad != NULL, "could not find the ranch file to corrupt");
    if (bad) {
        fwrite("bad", 1, 3, bad);
        fclose(bad);
        uint32_t before = persistent_digest();
        CHECK(!game_load(), "a truncated save was accepted");
        CHECK(persistent_digest() == before, "a failed load mutated the ranch");
    }

    /* 0.1.x saves migrate. */
    test_init(seed);
    game_new_ranch("Old");
    G.kilix.rank = 2;
    G.kilix.age_weeks = G.total_weeks = 60;
    G.kilix.hunger = 33;
    G.moves_known = 3u;
    G.rent_paid_weeks = 64;
    G.bank = 250;
    CHECK(save_write_legacy_fixture(3u), "could not write a v3 fixture");
    G.money = 0;
    CHECK(game_load(), "a version-3 ranch must load");
    CHECK(G.kilix.rank == 2 && game_league_cleared(0) && game_league_cleared(1) &&
          !game_league_cleared(2) && G.kilix.hunger == 33 && G.moves_known == 3u &&
          G.bank == 250 && G.rent_paid_weeks == 64 && G.kilix.lifespan >= 156 &&
          G.kilix.generation == 1 && G.difficulty == DIFF_STANDARD,
          "v3 migration must keep progress and seed the new systems");
    G.total_weeks = G.kilix.age_weeks = 9;
    CHECK(save_write_legacy_fixture(2u), "could not write a v2 fixture");
    CHECK(game_load(), "a version-2 ranch must load");
    CHECK(G.moves_known == 1u && G.bank == 0 && G.kilix.hunger == 20 &&
          G.rent_paid_weeks == 12, "v2 migration applies the economy defaults");

    /* A failed save raises the sticky warning; a good one clears it. */
    char good[512];
    copy_text(good, sizeof good, G.data_dir);
    char blocker[600];
    snprintf(blocker, sizeof blocker, "%s/blocker", test_dir);
    FILE *block = fopen(blocker, "wb");
    if (block) fclose(block);
    snprintf(G.save_path, sizeof G.save_path, "%s/blocker/ranch.save", test_dir);
    G.save_override = true;
    CHECK(!game_save() && G.save_failed, "a failed save must raise the warning");
    G.save_override = false;
    CHECK(game_save() && !G.save_failed, "a good save clears the warning");
    CHECK(game_delete_save() && !game_save_exists(), "deleting the save");
    CHECK(game_delete_save(), "deleting a missing save is fine");
}

static void test_menus(unsigned seed)
{
    test_init(seed);
    game_new_ranch("Menu");
    G.rent_paid_weeks = 100000;

    /* Pause menus differ by context; quitting needs a second press. */
    G.screen = SCREEN_RANCH;
    game_handle_key(KEY_PAUSE);
    CHECK(G.paused, "P must pause the ranch");
    int items[8];
    int n = game_pause_items(items);
    bool has_save = false, has_forfeit = false;
    for (int i = 0; i < n; i++) {
        if (items[i] == PAUSE_SAVE) has_save = true;
        if (items[i] == PAUSE_FORFEIT) has_forfeit = true;
    }
    CHECK(has_save && !has_forfeit, "the ranch pause menu offers saving, not forfeiting");
    G.pause_cursor = n - 1;
    game_handle_key(KEY_ENTER);
    CHECK(!G.quit && G.confirm_quit, "quit must ask twice");
    game_handle_key(KEY_UP);
    CHECK(!G.confirm_quit, "moving away cancels the quit");
    game_handle_key(KEY_ESC);
    CHECK(!G.paused, "Esc resumes");

    /* Settings open over the ranch and come back. */
    G.paused = true;
    G.pause_cursor = 1;
    game_handle_key(KEY_ENTER);
    CHECK(G.screen == SCREEN_SETTINGS, "settings did not open from pause");
    G.settings_cursor = SET_VOLUME;
    int vol = G.settings.volume;
    game_handle_key(KEY_LEFT);
    CHECK(G.settings.volume == vol - 1, "Left lowers the volume");
    game_handle_key(KEY_ESC);
    CHECK(G.screen == SCREEN_RANCH, "settings must return to the ranch");

    /* Pause over a battle keeps the fight frozen and intact. */
    G.screen = SCREEN_ARENA;
    game_start_battle(0);
    G.battle.phase = BATTLE_ACTIVE;
    float timer = G.battle.timer;
    game_handle_key(KEY_ESC);
    for (int f = 0; f < 120; f++) game_tick(TICK_DT);
    CHECK(G.paused && G.battle.timer == timer, "a paused battle must not run");
    G.pause_cursor = 2;   /* Controls */
    game_handle_key(KEY_ENTER);
    CHECK(G.screen == SCREEN_HELP, "Controls opens over the battle");
    game_handle_key(KEY_ESC);
    CHECK(G.screen == SCREEN_BATTLE && G.paused && G.battle.phase == BATTLE_ACTIVE,
          "closing help returns to the paused battle");
    game_handle_key(KEY_ESC);
    CHECK(!G.paused, "Esc resumes the battle");

    /* Pointer: hovering selects a row, clicking confirms it. */
    game_go_ranch();
    game_pointer(HOT_MENU(RANCH_CATNAP), false);
    CHECK(G.cursor == RANCH_CATNAP && G.screen == SCREEN_RANCH, "hover must only select");
    int weeks = G.total_weeks;
    game_pointer(HOT_MENU(RANCH_CATNAP), true);
    CHECK(G.screen == SCREEN_EVENT && G.total_weeks == weeks + 1, "click must confirm");
    game_tick(0.2f);
    game_pointer(HOT_KEY(KEY_ENTER), true);
    CHECK(G.screen == SCREEN_RANCH, "a clicked keycap sends its key");
    game_pointer(HOT_MENU(99), true);
    CHECK(G.screen == SCREEN_RANCH, "an out-of-range hotspot is ignored");

    /* Arena rows above the current league ignore the pointer. */
    G.screen = SCREEN_ARENA;
    G.arena_cursor = 0;
    game_pointer(HOT_MENU(rival_index(3, 0)), false);
    CHECK(G.arena_cursor == 0, "a locked league row must not take the cursor");
}

static void test_demo(unsigned seed)
{
    test_init(seed);
    G.headless = false;                 /* the demo refuses headless runs */
    G.sound_on = false;
    G.screen = SCREEN_TITLE;
    uint32_t before = persistent_digest();
    int hall = G.hall.count;
    int cues = 0;
    for (int i = 0; i < SFX_COUNT; i++) cues += game_sound_count((SoundId)i);
    for (int f = 0; f < 60 * 30 && !G.demo_active; f++)
        game_tick(TICK_DT);
    CHECK(G.demo_active && G.screen == SCREEN_BATTLE && G.battle.demo,
          "an idle title screen must start the exhibition");
    int frames = 0;
    while (G.demo_active && frames++ < 60 * 120)
        game_tick(TICK_DT);
    CHECK(!G.demo_active && G.screen == SCREEN_TITLE, "the exhibition must end by itself");
    CHECK(persistent_digest() == before && G.hall.count == hall && !game_save_exists(),
          "the exhibition must leave no trace");
    int after = 0;
    for (int i = 0; i < SFX_COUNT; i++) after += game_sound_count((SoundId)i);
    CHECK(after == cues, "the exhibition must stay silent");
    for (int f = 0; f < 60 * 30 && !G.demo_active; f++)
        game_tick(TICK_DT);
    game_handle_key('x');
    CHECK(!G.demo_active && G.screen == SCREEN_TITLE, "any key must end the exhibition");
    G.headless = true;
}

int game_selftest(unsigned seed, int weeks)
{
    GameState *original = malloc(sizeof *original);
    bool old_suppression = game_autosave_suppressed();
    if (!original) return 1;
    *original = G;
    failures = 0;
    if (weeks < 0) weeks = 0;
    if (weeks > 20000) weeks = 20000;
    if (seed == 0) seed = 0x13579bdfu;

    const char *tmpbase = getenv("TMPDIR");
    if (!tmpbase || !*tmpbase) tmpbase = "/tmp";
    snprintf(test_dir, sizeof test_dir, "%s/kilix-rancher-selftest-XXXXXX", tmpbase);
    if (!mkdtemp(test_dir)) {
        fprintf(stderr, "game selftest: could not create a private temp directory: %s\n",
                strerror(errno));
        free(original);
        return 1;
    }
    game_set_autosave_suppressed(true);

    test_determinism(seed, weeks);
    test_calendar(seed);
    test_flow(seed);
    test_leagues(seed);
    test_battle_mechanics(seed);
    test_ai(seed);
    test_cups(seed);
    test_life(seed);
    test_happenings(seed);
    test_drills(seed);
    test_economy(seed);
    test_saves(seed);
    test_menus(seed);
    test_demo(seed);

    /* Remove the private data directory's known files. */
    static const char *const files[] = {
        "kilix-rancher/ranch.save", "kilix-rancher/ranch.save.tmp",
        "kilix-rancher/hall.dat", "kilix-rancher/hall.dat.tmp",
        "kilix-rancher/settings.dat", "kilix-rancher/settings.dat.tmp",
        "kilix-rancher/.lock", "ranch.save", "blocker",
    };
    for (size_t i = 0; i < sizeof files / sizeof files[0]; i++) {
        char path[640];
        snprintf(path, sizeof path, "%s/%s", test_dir, files[i]);
        remove(path);
    }
    char sub[640];
    snprintf(sub, sizeof sub, "%s/kilix-rancher", test_dir);
    if (rmdir(sub) != 0 && errno != ENOENT)
        fprintf(stderr, "game selftest: note: %s was not empty\n", sub);
    rmdir(test_dir);

    game_set_autosave_suppressed(old_suppression);
    G = *original;
    free(original);
    if (failures == 0)
        printf("PASS: game selftest seed=%u weeks=%d\n", seed, weeks);
    else
        fprintf(stderr, "FAIL: game selftest seed=%u weeks=%d failures=%d\n", seed, weeks,
                failures);
    return failures;
}

/*
 * Real-time arena battles.
 *
 * Both fighters spend Will (regenerating in real time) on moves that only
 * reach inside their range band; the distance between them is the main
 * tactical variable.  The Kilix strikes instantly.  Rivals telegraph every
 * strike with a wind-up, which the player can answer by stepping out of
 * range (a dodge), bracing with Guard (a parry if timed early), or hitting
 * first hard enough to break the wind-up (a counter).
 */
#include "kilix.h"

#include <math.h>
#include <string.h>

static BattleState *B(void) { return &G.battle; }

static const OpponentInfo *rival(void)
{
    return &OPPONENTS[clampi(G.battle.opponent, 0, OPPONENT_COUNT - 1)];
}

static int rival_stat(int stat)
{
    float v = (float)rival()->stats.value[stat] * G.battle.rival_scale;
    return clampi((int)(v + 0.5f), 1, 999);
}

void battle_fx(FxKind kind, int target, int amount)
{
    BattleState *b = B();
    FxEvent *e = &b->fx[b->fx_head % FX_QUEUE];
    e->kind = kind;
    e->target = target;
    e->amount = amount;
    b->fx_head++;
}

static void callout(const char *text)
{
    copy_text(G.battle.callout, sizeof G.battle.callout, text);
    G.battle.callout_timer = 1.6f;
}

bool move_in_range(float min_range, float max_range, float distance)
{
    const float slop = 0.0001f;
    float range = distance * 100.0f;
    return range + slop >= min_range && range - slop <= max_range;
}

float player_will_rate(void)
{
    float rate = 5.4f;
    rate += (float)G.kilix.stats.value[STAT_SKILL] * 0.022f;
    rate += (float)G.kilix.bond * 0.012f;
    rate += (float)(G.kilix.form - 50) * 0.012f;
    rate -= (float)G.kilix.fatigue * 0.016f;
    rate -= (float)G.kilix.stress * 0.012f;
    return clampf(rate, 3.0f, 14.0f);
}

static float max_hp(int life, int defense)
{
    return 115.0f + (float)life * 2.8f + (float)defense * 0.45f;
}

static void battle_begin(int opponent, bool cup, int bout)
{
    BattleState *b = B();
    int cup_purse = cup ? b->cup_purse : 0;
    bool autopilot = b->autopilot && cup && bout > 0;

    memset(b, 0, sizeof *b);
    b->phase = BATTLE_READY;
    b->opponent = opponent;
    b->cup = cup;
    b->cup_bout = bout;
    b->cup_purse = cup_purse;
    b->autopilot = autopilot;
    b->rival_scale = difficulty_rival_scale() * (cup ? 1.05f : 1.0f);
    b->timer = BATTLE_SECONDS;
    b->intro_timer = 1.0f;
    b->player_max_hp = max_hp(G.kilix.stats.value[STAT_LIFE],
                              G.kilix.stats.value[STAT_DEFENSE]);
    b->enemy_max_hp = max_hp(rival_stat(STAT_LIFE), rival_stat(STAT_DEFENSE));
    b->player_hp = b->player_max_hp;
    b->enemy_hp = b->enemy_max_hp;
    b->player_guts = 48.0f;
    b->enemy_guts = 42.0f;
    int speed_difference = G.kilix.stats.value[STAT_SPEED] - rival_stat(STAT_SPEED);
    b->distance = clampf(0.50f - (float)speed_difference * 0.001f, 0.34f, 0.66f);
    b->enemy_pending = -1;
    b->player_anim_move = -1;
    b->enemy_anim_move = -1;
    b->selected_move = 0;
    callout(rival()->taunt);
    b->callout_timer = 99.0f;
    change_screen(SCREEN_BATTLE);
    play_sound(SFX_CONFIRM);
}

void game_start_battle(int opponent)
{
    if (opponent < 0 || opponent >= OPPONENT_COUNT) {
        game_show_toast("No rival is registered in that arena slot.");
        return;
    }
    if (!G.demo_active && !game_rival_unlocked(opponent)) {
        if (OPPONENTS[opponent].league > G.kilix.rank)
            game_show_toast("Win your current league before challenging that rival.");
        else
            game_show_toast("Beat this league's two challengers to face its warden.");
        play_sound(SFX_MOVE);
        return;
    }
    battle_begin(opponent, false, 0);
}

static int cup_opponent(int bout)
{
    return rival_index(G.kilix.rank, clampi(bout, 0, RIVALS_PER_LEAGUE - 1));
}

void game_start_cup(void)
{
    if (!game_cup_week()) {
        game_show_toast("The festival cup is held on the last week of each season.");
        play_sound(SFX_MOVE);
        return;
    }
    G.battle.cup_purse = 0;
    battle_begin(cup_opponent(0), true, 0);
}

/* ---- accuracy and damage ----------------------------------------------- */

static void move_shape(bool player, int index, float *lo, float *hi,
                       int *accuracy, int *power, StatKind *scaling,
                       MoveEffect *effect, int *cost)
{
    if (player) {
        const MoveInfo *m = &MOVES[clampi(index, 0, MOVE_COUNT - 1)];
        *lo = m->min_range; *hi = m->max_range; *accuracy = m->accuracy;
        *power = m->power; *scaling = m->scaling; *effect = m->effect;
        *cost = m->cost;
    } else {
        const RivalMove *m = &rival()->moves[clampi(index, 0, RIVAL_MOVE_COUNT - 1)];
        *lo = m->min_range; *hi = m->max_range; *accuracy = m->accuracy;
        *power = m->power; *scaling = m->scaling; *effect = m->effect;
        *cost = m->cost;
    }
}

int battle_accuracy(bool player, int move_index)
{
    float lo, hi;
    int accuracy, power, cost;
    StatKind scaling;
    MoveEffect effect;
    move_shape(player, move_index, &lo, &hi, &accuracy, &power, &scaling,
               &effect, &cost);
    int focus = player ? G.kilix.stats.value[STAT_SKILL] : rival_stat(STAT_SKILL);
    int agility = player ? rival_stat(STAT_SPEED) : G.kilix.stats.value[STAT_SPEED];
    float middle = (lo + hi) * 0.5f;
    float half_width = (hi - lo) * 0.5f;
    float edge = 0.0f;
    float range = G.battle.distance * 100.0f;
    if (half_width > 0.001f)
        edge = fabsf(range - middle) / half_width;
    accuracy += (focus - agility) / 7;
    accuracy += 5 - (int)(edge * 8.0f);
    if (player) {
        accuracy += (G.kilix.form - 50) / 10;
        accuracy -= G.kilix.stress / 20;
        if (G.battle.enemy_stagger > 0.0f) accuracy += 15;
        if (G.battle.enemy_windup > 0.0f) accuracy += 8;
    } else if (G.battle.player_stagger > 0.0f) {
        accuracy += 15;
    }
    return clampi(accuracy, 7, 97);
}

int battle_damage(bool player, int move_index, int variance)
{
    float lo, hi;
    int accuracy, power, cost;
    StatKind scaling;
    MoveEffect effect;
    move_shape(player, move_index, &lo, &hi, &accuracy, &power, &scaling,
               &effect, &cost);
    int scale_stat = player ? G.kilix.stats.value[scaling] : rival_stat(scaling);
    int guard = player ? rival_stat(STAT_DEFENSE) : G.kilix.stats.value[STAT_DEFENSE];
    float raw = (float)power + (float)scale_stat * 0.39f - (float)guard * 0.17f;
    if (player) {
        raw *= 0.82f + (float)G.kilix.form * 0.0036f;
        raw *= 1.0f - (float)G.kilix.fatigue * 0.0023f;
    }
    raw *= (float)variance / 100.0f;
    return clampi((int)(raw + 0.5f), 2, 9999);
}

static int crit_chance(void)
{
    return clampi(5 + G.kilix.bond / 25 + G.kilix.stats.value[STAT_SKILL] / 60, 5, 25);
}

/* ---- finishing --------------------------------------------------------- */

static void finish_battle(int winner, const char *text)
{
    BattleState *b = B();
    if (b->phase == BATTLE_FINISHED)
        return;
    b->phase = BATTLE_FINISHED;
    b->winner = clampi(winner, -1, 1);
    b->enemy_windup = 0.0f;
    b->player_guard = 0.0f;
    b->intro_timer = 0.0f;
    if (text) {
        callout(text);
        b->callout_timer = 99.0f;
    }
    if (winner > 0)
        play_sound(SFX_WIN);
    else if (winner < 0)
        play_sound(SFX_LOSE);
}

static void finish_on_time(void)
{
    BattleState *b = B();
    float player_ratio = b->player_hp / b->player_max_hp;
    float enemy_ratio = b->enemy_hp / b->enemy_max_hp;
    if (player_ratio > enemy_ratio + 0.005f)
        finish_battle(1, "Time! The judges favour your Kilix.");
    else if (enemy_ratio > player_ratio + 0.005f)
        finish_battle(-1, "Time! The judges favour the rival.");
    else
        finish_battle(0, "Time! The match ends in a draw.");
}

static void check_knockout(void)
{
    BattleState *b = B();
    if (b->phase != BATTLE_ACTIVE)
        return;
    if (b->enemy_hp <= 0.0f) {
        b->slowmo = 1.0f;
        battle_fx(FX_KO, 1, 0);
        char text[96];
        snprintf(text, sizeof text, "%s is down! Victory!", rival()->name);
        finish_battle(1, text);
    } else if (b->player_hp <= 0.0f) {
        b->slowmo = 1.0f;
        battle_fx(FX_KO, 0, 0);
        char text[96];
        snprintf(text, sizeof text, "%s is down...", G.kilix.name);
        finish_battle(-1, text);
    }
}

/* ---- the Kilix's actions ----------------------------------------------- */

static void player_strike(int index)
{
    BattleState *b = B();
    const MoveInfo *move = &MOVES[index];
    char text[96];

    b->player_guts = clampf(b->player_guts - (float)move->cost, 0.0f, 100.0f);
    b->player_cooldown = 0.42f + (float)move->cost * 0.006f;
    b->player_anim = 0.36f;
    b->player_anim_move = index;
    b->player_guard = 0.0f;

    if (move->effect == MOVE_FX_POWERUP) {
        b->power_up = true;
        b->player_hp = clampf(b->player_hp + b->player_max_hp * 0.06f, 0.0f,
                              b->player_max_hp);
        b->player_anim_hit = false;
        battle_fx(FX_POWERUP, 0, 0);
        snprintf(text, sizeof text, "%s! The next hit will blaze.", move->name);
        callout(text);
        play_sound(SFX_TRAIN);
        return;
    }

    int roll = rng_range(1, 100);
    int variance = rng_range(88, 112);
    int crit_roll = rng_range(1, 100);
    bool hit = roll <= battle_accuracy(true, index);
    b->player_anim_hit = hit;
    if (!hit) {
        battle_fx(FX_MISS, 1, 0);
        snprintf(text, sizeof text, "%s missed!", move->name);
        callout(text);
        play_sound(SFX_MOVE);
        return;
    }

    float damage = (float)battle_damage(true, index, variance);
    bool crit = crit_roll <= crit_chance();
    if (crit) damage *= 1.6f;
    if (b->power_up) { damage *= 1.5f; b->power_up = false; }
    bool guarded = b->enemy_guard > 0.0f;
    if (guarded) damage *= 0.5f;
    int dealt = clampi((int)(damage + 0.5f), 1, 9999);

    b->enemy_hp = clampf(b->enemy_hp - (float)dealt, 0.0f, b->enemy_max_hp);
    b->last_damage = dealt;
    b->hits_landed++;
    b->hurt_enemy = 0.32f;
    b->hitstop = clampf(0.045f + (float)dealt / b->enemy_max_hp * 0.35f,
                        0.045f, 0.14f);
    b->shake = clampf((float)dealt / 120.0f, 0.10f, 0.40f);
    b->flash = crit ? 0.28f : 0.16f;

    if (crit) {
        b->crits++;
        battle_fx(FX_CRIT, 1, dealt);
        snprintf(text, sizeof text, "BLAZE! %s for %d!", move->name, dealt);
    } else if (guarded) {
        battle_fx(FX_GUARD, 1, dealt);
        snprintf(text, sizeof text, "%s braced. %d damage.", rival()->name, dealt);
    } else {
        battle_fx(FX_HIT, 1, dealt);
        snprintf(text, sizeof text, "%s! %d damage!", move->name, dealt);
    }
    callout(text);
    play_sound(SFX_HIT);

    if (move->effect == MOVE_FX_DRAIN) {
        float stolen = b->enemy_guts < 18.0f ? b->enemy_guts : 18.0f;
        b->enemy_guts -= stolen;
        b->player_guts = clampf(b->player_guts + stolen * 0.5f, 0.0f, 100.0f);
        battle_fx(FX_DRAIN, 1, (int)stolen);
    } else if (move->effect == MOVE_FX_PUSH) {
        b->distance = clampf(b->distance + 0.12f, 0.0f, 1.0f);
    }
    bool staggers = move->effect == MOVE_FX_STAGGER || crit;
    if (b->enemy_windup > 0.0f &&
        (staggers || (float)dealt >= b->enemy_max_hp * 0.06f)) {
        b->enemy_windup = 0.0f;
        b->enemy_pending = -1;
        b->enemy_stagger = 0.7f;
        b->enemy_cooldown = 0.3f;
        battle_fx(FX_COUNTER, 1, dealt);
        snprintf(text, sizeof text, "COUNTER! %s's wind-up is broken!", rival()->name);
        callout(text);
        play_sound(SFX_STAGGER);
    } else if (staggers) {
        b->enemy_stagger = 0.6f;
        battle_fx(FX_STAGGER, 1, 0);
        play_sound(SFX_STAGGER);
    }
    check_knockout();
}

void game_use_move(int move_index)
{
    BattleState *b = B();
    char text[96];

    if (G.screen != SCREEN_BATTLE || b->phase != BATTLE_ACTIVE)
        return;
    if (move_index < 0 || move_index >= MOVE_COUNT)
        return;
    b->selected_move = move_index;
    const MoveInfo *move = &MOVES[move_index];
    if (!(G.moves_known & (1u << move_index))) {
        if (!b->autopilot) {
            game_show_toast("Your Kilix has not learned that move. Visit the Dojo.");
            play_sound(SFX_MOVE);
        }
        return;
    }
    if (b->player_cooldown > 0.0f || b->player_stagger > 0.0f || b->sulk > 0.0f)
        return;
    if (b->player_guts + 0.001f < (float)move->cost) {
        if (!b->autopilot) game_show_toast("Not enough Will yet.");
        return;
    }
    if (!move_in_range(move->min_range, move->max_range, b->distance)) {
        if (!b->autopilot) game_show_toast("That move cannot reach from here.");
        return;
    }
    /* A Kilix that does not trust its keeper yet sometimes sulks. */
    if (!b->demo && G.kilix.bond < 45) {
        int chance = (45 - G.kilix.bond) * 6 / 10;
        if (rng_range(1, 100) <= chance) {
            b->sulk = 0.7f;
            b->player_cooldown = 0.7f;
            battle_fx(FX_SULK, 0, 0);
            snprintf(text, sizeof text, "%s ignores you and sulks!", G.kilix.name);
            callout(text);
            play_sound(SFX_MOVE);
            return;
        }
    }
    player_strike(move_index);
}

void battle_guard(void)
{
    BattleState *b = B();
    if (b->phase != BATTLE_ACTIVE || b->player_guard > 0.0f ||
        b->guard_cooldown > 0.0f || b->player_stagger > 0.0f)
        return;
    if (b->player_guts < GUARD_COST) {
        if (!b->autopilot) game_show_toast("Not enough Will to brace.");
        return;
    }
    b->player_guts -= GUARD_COST;
    b->player_guard = GUARD_TIME;
    b->guard_age = 0.0f;
    b->guard_cooldown = GUARD_TIME + GUARD_COOLDOWN;
}

/* ---- rival actions ------------------------------------------------------ */

static void enemy_strike(int index)
{
    BattleState *b = B();
    const RivalMove *move = &rival()->moves[index];
    char text[96];

    b->enemy_anim = 0.38f;
    b->enemy_anim_move = index;
    b->enemy_cooldown = clampf(0.95f - (float)rival_stat(STAT_SPEED) * 0.0015f,
                               0.45f, 0.90f);

    if (move->effect == MOVE_FX_POWERUP) {
        b->enemy_anim_hit = false;
        b->enemy_hp = clampf(b->enemy_hp + b->enemy_max_hp * 0.06f, 0.0f,
                             b->enemy_max_hp);
        b->enemy_power_up = true;
        battle_fx(FX_POWERUP, 1, 0);
        snprintf(text, sizeof text, "%s uses %s!", rival()->name, move->name);
        callout(text);
        return;
    }

    if (!move_in_range(move->min_range - 3.0f, move->max_range + 3.0f, b->distance)) {
        b->enemy_anim_hit = false;
        battle_fx(FX_DODGE, 0, 0);
        snprintf(text, sizeof text, "%s slipped out of reach!", G.kilix.name);
        callout(text);
        play_sound(SFX_MOVE);
        return;
    }
    int roll = rng_range(1, 100);
    int variance = rng_range(88, 112);
    bool hit = roll <= battle_accuracy(false, index);
    b->enemy_anim_hit = hit;
    if (!hit) {
        battle_fx(FX_MISS, 0, 0);
        snprintf(text, sizeof text, "%s's %s missed!", rival()->name, move->name);
        callout(text);
        play_sound(SFX_MOVE);
        return;
    }
    if (b->player_guard > 0.0f && b->guard_age <= PARRY_WINDOW) {
        b->enemy_stagger = 1.0f;
        b->player_guts = clampf(b->player_guts + 10.0f, 0.0f, 100.0f);
        b->parries++;
        b->hitstop = 0.12f;
        b->flash = 0.22f;
        b->enemy_anim_hit = false;
        b->player_guard = 0.0f;
        b->guard_cooldown = 0.0f;
        battle_fx(FX_PARRY, 0, 0);
        snprintf(text, sizeof text, "PARRY! %s is thrown off balance!", rival()->name);
        callout(text);
        play_sound(SFX_PARRY);
        return;
    }
    float damage = (float)battle_damage(false, index, variance);
    if (b->enemy_power_up) { damage *= 1.5f; b->enemy_power_up = false; }
    bool guarded = b->player_guard > 0.0f;
    if (guarded) damage *= 0.35f;
    int dealt = clampi((int)(damage + 0.5f), 1, 9999);
    b->player_hp = clampf(b->player_hp - (float)dealt, 0.0f, b->player_max_hp);
    b->last_damage = dealt;
    b->hits_taken++;
    b->hurt_player = 0.32f;
    b->hitstop = clampf(0.045f + (float)dealt / b->player_max_hp * 0.35f,
                        0.045f, 0.14f);
    b->shake = clampf((float)dealt / 120.0f, 0.10f, 0.40f) * (guarded ? 0.5f : 1.0f);
    b->flash = 0.12f;
    if (guarded) {
        battle_fx(FX_GUARD, 0, dealt);
        snprintf(text, sizeof text, "Braced! Only %d damage.", dealt);
    } else {
        battle_fx(FX_HIT, 0, dealt);
        snprintf(text, sizeof text, "%s's %s! %d damage!", rival()->name,
                 move->name, dealt);
    }
    callout(text);
    play_sound(SFX_HIT);
    if (move->effect == MOVE_FX_DRAIN) {
        float stolen = b->player_guts < 18.0f ? b->player_guts : 18.0f;
        b->player_guts -= stolen;
        b->enemy_guts = clampf(b->enemy_guts + stolen * 0.5f, 0.0f, 100.0f);
        battle_fx(FX_DRAIN, 0, (int)stolen);
    } else if (move->effect == MOVE_FX_PUSH && !guarded) {
        b->distance = clampf(b->distance + 0.12f, 0.0f, 1.0f);
    } else if (move->effect == MOVE_FX_STAGGER && !guarded) {
        b->player_stagger = 0.55f;
        b->move_timer = 0.0f;
        battle_fx(FX_STAGGER, 0, 0);
        play_sound(SFX_STAGGER);
    }
    check_knockout();
}

static float rival_windup_time(void)
{
    float t = clampf(0.82f - (float)rival_stat(STAT_SPEED) * 0.0016f, 0.42f, 0.82f);
    switch (rival()->style) {
    case STYLE_BRAWLER: t *= 0.88f; break;
    case STYLE_WALL: t *= 1.12f; break;
    default: break;
    }
    return clampf(t, 0.38f, 0.92f);
}

/* Score each rival move for the current moment; -1 if none is usable. */
static int rival_choose(bool *in_range_out)
{
    BattleState *b = B();
    const OpponentInfo *r = rival();
    int best = -1;
    float best_score = -1e9f;
    *in_range_out = false;
    for (int i = 0; i < RIVAL_MOVE_COUNT; i++) {
        const RivalMove *m = &r->moves[i];
        bool reach = move_in_range(m->min_range, m->max_range, b->distance);
        float score = (float)m->power;
        if (m->effect == MOVE_FX_POWERUP) {
            if (b->enemy_power_up) continue;
            score = b->distance > 0.55f ? 45.0f : 10.0f;
        }
        if (reach) score += 40.0f;
        switch (r->style) {
        case STYLE_KITER: if (m->max_range >= 70.0f) score += 30.0f; break;
        case STYLE_BRAWLER: if (m->min_range <= 0.5f) score += 25.0f; break;
        case STYLE_TRICKSTER:
            if (m->effect == MOVE_FX_DRAIN && b->player_guts > 40.0f) score += 35.0f;
            break;
        case STYLE_WALL: if (m->effect == MOVE_FX_STAGGER) score += 15.0f; break;
        }
        if (b->enemy_guts + 0.001f < (float)m->cost) score -= 60.0f;
        if (score > best_score) {
            best_score = score;
            best = i;
        }
    }
    if (best >= 0)
        *in_range_out = move_in_range(r->moves[best].min_range,
                                      r->moves[best].max_range, b->distance);
    return best;
}

static void enemy_think(float dt)
{
    BattleState *b = B();
    const OpponentInfo *r = rival();
    char text[96];

    if (b->enemy_stagger > 0.0f)
        return;
    if (b->enemy_windup > 0.0f) {
        b->enemy_windup -= dt;
        if (b->enemy_windup <= 0.0f) {
            int move = clampi(b->enemy_pending, 0, RIVAL_MOVE_COUNT - 1);
            b->enemy_windup = 0.0f;
            b->enemy_pending = -1;
            enemy_strike(move);
        }
        return;
    }
    /* Between strikes every style drifts toward the gap it likes: kiters
     * back off, brawlers crowd in.  The Kilix has to chase or hold ground. */
    {
        static const float preferred[4] = { 0.10f, 0.80f, 0.32f, 0.50f };
        float want = preferred[clampi((int)r->style, 0, 3)];
        float pace = clampf(0.10f + (float)rival_stat(STAT_SPEED) * 0.0008f, 0.10f, 0.26f);
        if (b->enemy_cooldown > 0.0f || b->enemy_guts < 30.0f) {
            if (b->distance < want - 0.02f) b->distance += pace * dt;
            else if (b->distance > want + 0.02f) b->distance -= pace * dt;
            b->distance = clampf(b->distance, 0.0f, 1.0f);
        }
    }
    if (b->enemy_cooldown > 0.0f)
        return;

    /* Walls brace when the Kilix is close and loaded with Will. */
    if (r->style == STYLE_WALL && b->enemy_guard <= 0.0f && b->distance < 0.45f &&
        b->player_guts >= 30.0f && rng_range(1, 1000) <= 12) {
        b->enemy_guard = 0.9f;
        b->enemy_cooldown = 0.9f;
        return;
    }

    bool in_range;
    int move = rival_choose(&in_range);
    if (move < 0)
        return;
    const RivalMove *m = &r->moves[move];
    if (in_range && b->enemy_guts + 0.001f >= (float)m->cost) {
        b->enemy_guts -= (float)m->cost;
        b->enemy_windup_total = rival_windup_time();
        b->enemy_windup = b->enemy_windup_total;
        b->enemy_pending = move;
        b->enemy_guard = 0.0f;
        battle_fx(FX_WINDUP, 1, move);
        snprintf(text, sizeof text, "%s winds up %s!", r->name, m->name);
        callout(text);
        return;
    }
    /* Close toward (or, for kiters, back away to) the chosen move's band. */
    float target = (m->min_range + m->max_range) * 0.005f;
    float pace = clampf(0.16f + (float)rival_stat(STAT_SPEED) * 0.0012f, 0.18f, 0.42f);
    if (b->distance < target - 0.015f)
        b->distance += pace * dt;
    else if (b->distance > target + 0.015f)
        b->distance -= pace * dt;
    b->distance = clampf(b->distance, 0.0f, 1.0f);
}

/* Auto-battle: the Kilix fights on its own, bracing against wind-ups. */
static void player_think(float dt)
{
    BattleState *b = B();
    if (b->player_stagger > 0.0f || b->sulk > 0.0f)
        return;
    if (b->enemy_windup > 0.0f && b->enemy_windup < 0.16f && b->enemy_pending >= 0) {
        const RivalMove *m = &rival()->moves[b->enemy_pending];
        if (move_in_range(m->min_range - 3.0f, m->max_range + 3.0f, b->distance)) {
            battle_guard();
            if (b->player_guard > 0.0f) return;
        }
    }
    if (b->player_cooldown > 0.0f)
        return;
    int best = -1, fallback = -1;
    for (int i = MOVE_COUNT - 1; i >= 0; --i) {
        if (!(G.moves_known & (1u << i)) || MOVES[i].effect == MOVE_FX_POWERUP)
            continue;
        if (fallback < 0) fallback = i;
        if (b->player_guts + 0.001f < (float)MOVES[i].cost)
            continue;
        if (move_in_range(MOVES[i].min_range, MOVES[i].max_range, b->distance)) {
            best = i;
            break;
        }
    }
    if (best >= 0) {
        b->selected_move = best;
        game_use_move(best);
        return;
    }
    int aim = fallback >= 0 ? fallback : 0;
    for (int i = MOVE_COUNT - 1; i >= 0; --i)
        if ((G.moves_known & (1u << i)) && MOVES[i].effect != MOVE_FX_POWERUP &&
            b->player_guts + 0.001f >= (float)MOVES[i].cost * 0.7f) { aim = i; break; }
    b->selected_move = aim;
    float target = (MOVES[aim].min_range + MOVES[aim].max_range) * 0.005f;
    if (b->distance < target - 0.02f) { b->move_dir = 1; b->move_timer = dt * 2.0f; }
    else if (b->distance > target + 0.02f) { b->move_dir = -1; b->move_timer = dt * 2.0f; }
}

/* ---- tick and input ---------------------------------------------------- */

static float decay(float value, float dt)
{
    return value > dt ? value - dt : 0.0f;
}

void battle_tick(float dt)
{
    BattleState *b = B();

    if (b->opponent < 0 || b->opponent >= OPPONENT_COUNT) {
        game_go_ranch();
        game_show_toast("The arena match could not be restored.");
        return;
    }
    b->shake = decay(b->shake, dt);
    b->flash = decay(b->flash, dt);
    b->hurt_player = decay(b->hurt_player, dt);
    b->hurt_enemy = decay(b->hurt_enemy, dt);
    if (b->callout_timer < 50.0f)
        b->callout_timer = decay(b->callout_timer, dt);

    if (b->phase == BATTLE_FINISHED)
        b->intro_timer += dt;            /* the result banner runs in real time */
    if (b->hitstop > 0.0f) {
        b->hitstop = decay(b->hitstop, dt);
        return;
    }
    if (b->slowmo > 0.0f) {
        b->slowmo = decay(b->slowmo, dt);
        dt *= 0.3f;
    }
    b->player_anim = decay(b->player_anim, dt);
    b->enemy_anim = decay(b->enemy_anim, dt);

    switch (b->phase) {
    case BATTLE_READY:
        b->intro_timer = decay(b->intro_timer, dt);
        return;
    case BATTLE_COUNTDOWN:
        b->countdown = decay(b->countdown, dt);
        if (b->countdown <= 0.0f) {
            b->phase = BATTLE_ACTIVE;
            callout("FIGHT!");
            b->callout_timer = 0.9f;
            play_sound(SFX_CONFIRM);
        }
        return;
    case BATTLE_FINISHED:
        if (b->demo && b->intro_timer > 3.0f)
            game_stop_demo();
        return;
    case BATTLE_ACTIVE:
        break;
    }

    b->timer = clampf(b->timer - dt, 0.0f, BATTLE_SECONDS);
    if (b->player_guard <= 0.0f)
        b->player_guts = clampf(b->player_guts + player_will_rate() * dt, 0.0f, 100.0f);
    b->enemy_guts = clampf(b->enemy_guts + (float)rival()->guts_rate * dt, 0.0f, 100.0f);
    b->player_cooldown = decay(b->player_cooldown, dt);
    b->enemy_cooldown = decay(b->enemy_cooldown, dt);
    b->guard_cooldown = decay(b->guard_cooldown, dt);
    if (b->player_guard > 0.0f) {
        b->player_guard = decay(b->player_guard, dt);
        b->guard_age += dt;
    }
    b->enemy_guard = decay(b->enemy_guard, dt);
    b->player_stagger = decay(b->player_stagger, dt);
    b->enemy_stagger = decay(b->enemy_stagger, dt);
    b->sulk = decay(b->sulk, dt);

    if (b->autopilot)
        player_think(dt);
    if (b->move_timer > 0.0f && b->player_stagger <= 0.0f) {
        float speed = clampf(0.55f + (float)G.kilix.stats.value[STAT_SPEED] * 0.0008f,
                             0.55f, 0.95f);
        float step = b->move_timer < dt ? b->move_timer : dt;
        b->distance = clampf(b->distance + (float)b->move_dir * speed * step,
                             0.0f, 1.0f);
        b->move_timer = decay(b->move_timer, dt);
    }
    enemy_think(dt);
    if (b->phase == BATTLE_ACTIVE && b->timer <= 0.0f)
        finish_on_time();
}

void battle_key(int key)
{
    BattleState *b = B();
    int lower = lower_key(key);

    if (key == KEY_ESC) {
        if (b->phase == BATTLE_FINISHED)
            settle_battle();
        else if (b->phase == BATTLE_READY)
            cancel_battle();
        else
            game_open_pause();
        return;
    }
    if (lower == 'v') {
        b->autopilot = !b->autopilot;
        game_show_toast(b->autopilot ? "Auto-battle on: your Kilix fights on its own."
                                     : "Auto-battle off: you have the reins.");
        play_sound(SFX_MOVE);
        return;
    }
    if (b->phase == BATTLE_READY) {
        if (is_confirm_key(key) && G.screen_time > 0.2f) {
            b->phase = BATTLE_COUNTDOWN;
            b->countdown = 2.1f;
            b->callout_timer = 0.0f;
            play_sound(SFX_CONFIRM);
        }
        return;
    }
    if (b->phase == BATTLE_FINISHED) {
        if (is_confirm_key(key) && b->intro_timer > 0.5f)
            settle_battle();
        return;
    }
    if (key >= '1' && key <= '0' + MOVE_COUNT) {
        game_use_move(key - '1');
        return;
    }
    if (lower == 'g' || lower == 'x' || key == KEY_TAB) {
        battle_guard();
        return;
    }
    if (key == KEY_UP || lower == 'w') {
        b->selected_move = wrap_index(b->selected_move - 1, MOVE_COUNT);
        play_sound(SFX_MOVE);
        return;
    }
    if (key == KEY_DOWN || lower == 's') {
        b->selected_move = wrap_index(b->selected_move + 1, MOVE_COUNT);
        play_sound(SFX_MOVE);
        return;
    }
    if ((key == KEY_LEFT || lower == 'a') && b->phase == BATTLE_ACTIVE) {
        b->move_dir = 1;                 /* step back: farther apart */
        b->move_timer = clampf(b->move_timer + 0.16f, 0.0f, 0.22f);
        return;
    }
    if ((key == KEY_RIGHT || lower == 'd') && b->phase == BATTLE_ACTIVE) {
        b->move_dir = -1;                /* step in: closer together */
        b->move_timer = clampf(b->move_timer + 0.16f, 0.0f, 0.22f);
        return;
    }
    if (is_confirm_key(key))
        game_use_move(b->selected_move);
}

/* ---- settlement -------------------------------------------------------- */

static int league_purse(int opponent)
{
    const OpponentInfo *r = &OPPONENTS[opponent];
    bool crown_defense = r->league == RANK_COUNT - 1 && G.kilix.rank == RANK_COUNT - 1;
    if (!game_rival_beaten(opponent) || crown_defense)
        return r->prize;
    return r->prize / 2;
}

static int warden_prize(int league)
{
    return OPPONENTS[rival_index(league, RIVALS_PER_LEAGUE - 1)].prize;
}

static void cup_end(bool won, const char *text)
{
    BattleState *b = B();
    int season = (int)game_season();
    int tier = G.kilix.rank;
    char title[64];
    char detail[256];

    if (won) {
        b->cup_purse += warden_prize(tier) * 3 / 2;
        if (G.trophies[season] < tier + 1)
            G.trophies[season] = tier + 1;
        G.kilix.cups_won++;
        G.kilix.bond += 6;
        G.kilix.form += 8;
        snprintf(title, sizeof title, "%s Cup Champion!", SEASON_NAMES[season]);
        snprintf(detail, sizeof detail,
                 "%s swept all three bouts of the %s League %s Cup! A trophy "
                 "joins the ranch shelf and the purse is %d G.",
                 G.kilix.name, RANK_NAMES[tier], SEASON_NAMES[season], b->cup_purse);
    } else {
        G.kilix.stress += 8;
        G.kilix.form -= 4;
        snprintf(title, sizeof title, "%s Cup", SEASON_NAMES[season]);
        snprintf(detail, sizeof detail, "%s Purse so far: %d G.", text, b->cup_purse);
    }
    int purse = b->cup_purse;
    G.money = clampi(G.money + purse, 0, 99999999);
    G.kilix.fatigue += 24;
    normalize_game();
    game_advance_week();
    begin_event(EVENT_CUP_RESULT, title, detail);
    G.event.index = b->opponent;
    G.event.success = won;
    G.event.great = won;
    G.event.money_delta = purse;
    play_sound(won ? SFX_CUP_WIN : SFX_LOSE);
}

static void cup_after_bout(void)
{
    BattleState *b = B();
    char text[160];
    if (b->winner <= 0) {
        G.kilix.total_losses++;
        snprintf(text, sizeof text, "%s was eliminated by %s in bout %d of %d.",
                 G.kilix.name, rival()->name, b->cup_bout + 1, CUP_BOUTS);
        cup_end(false, text);
        return;
    }
    G.kilix.total_wins++;
    if (b->cup_bout >= CUP_BOUTS - 1) {
        cup_end(true, NULL);
        return;
    }
    b->cup_purse += warden_prize(G.kilix.rank) / 4;
    float carry = b->player_hp / b->player_max_hp + 0.35f;
    int next = b->cup_bout + 1;
    bool autopilot = b->autopilot;
    battle_begin(cup_opponent(next), true, next);
    b->autopilot = autopilot;
    b->player_hp = clampf(carry, 0.1f, 1.0f) * b->player_max_hp;
    snprintf(text, sizeof text, "Bout %d of %d: %s", next + 1, CUP_BOUTS,
             rival()->taunt);
    callout(text);
    b->callout_timer = 99.0f;
}

void settle_battle(void)
{
    BattleState *b = B();
    char title[64];
    char detail[256];
    int prize = 0;

    if (G.screen != SCREEN_BATTLE || b->phase != BATTLE_FINISHED)
        return;
    if (b->demo) {
        game_stop_demo();
        return;
    }
    if (b->cup) {
        cup_after_bout();
        return;
    }
    const OpponentInfo *r = rival();
    int league = r->league;

    if (b->winner > 0) {
        bool exhibition = game_rival_beaten(b->opponent) &&
                          !(league == RANK_COUNT - 1 && G.kilix.rank == RANK_COUNT - 1);
        prize = league_purse(b->opponent);
        ++G.kilix.total_wins;
        G.money = clampi(G.money + prize, 0, 99999999);
        G.kilix.fatigue += 18;
        G.kilix.stress -= 5;
        G.kilix.bond += exhibition ? 2 : 6;
        G.kilix.form += exhibition ? 3 : 8;
        G.beaten |= 1u << b->opponent;
        if (league == G.kilix.rank) {
            G.kilix.rank_wins = game_league_wins(league);
            if (game_league_cleared(league)) {
                if (G.kilix.rank < RANK_COUNT - 1) {
                    ++G.kilix.rank;
                    G.kilix.rank_wins = game_league_wins(G.kilix.rank);
                    G.pending_promotion = true;
                } else if (!G.champion_seen) {
                    G.pending_promotion = true;
                }
            }
        }
        if (exhibition) {
            snprintf(title, sizeof title, "%s Rematch", RANK_NAMES[league]);
            snprintf(detail, sizeof detail,
                     "%s bested %s again and earned a %d G purse.",
                     G.kilix.name, r->name, prize);
        } else {
            snprintf(title, sizeof title, "%s Victory", RANK_NAMES[league]);
            snprintf(detail, sizeof detail, "%s defeated %s and earned %d G.%s",
                     G.kilix.name, r->name, prize,
                     G.pending_promotion ? " The whole league has fallen!" :
                     r->warden ? "" : " One step closer to the warden.");
        }
    } else if (b->winner < 0) {
        ++G.kilix.total_losses;
        G.kilix.fatigue += 20;
        G.kilix.stress += 12;
        G.kilix.form -= 7;
        snprintf(title, sizeof title, "%s Defeat", RANK_NAMES[league]);
        snprintf(detail, sizeof detail,
                 "%s lost to %s, but every match leaves a lesson for next time.",
                 G.kilix.name, r->name);
    } else {
        G.kilix.fatigue += 18;
        G.kilix.stress += 4;
        snprintf(title, sizeof title, "%s Draw", RANK_NAMES[league]);
        snprintf(detail, sizeof detail,
                 "%s and %s were still even when the arena bell rang.",
                 G.kilix.name, r->name);
    }
    normalize_game();
    game_advance_week();
    begin_event(EVENT_BATTLE_RESULT, title, detail);
    G.event.index = b->opponent;
    G.event.success = b->winner > 0;
    G.event.great = G.pending_promotion;
    G.event.money_delta = prize;
}

void forfeit_battle(void)
{
    BattleState *b = B();
    if (G.screen != SCREEN_BATTLE && G.return_screen != SCREEN_BATTLE)
        return;
    G.screen = SCREEN_BATTLE;
    if (b->demo) {
        game_stop_demo();
        return;
    }
    if (b->cup) {
        G.kilix.total_losses++;
        cup_end(false, "You withdrew from the cup.");
        return;
    }
    ++G.kilix.total_losses;
    G.kilix.fatigue += 10;
    G.kilix.stress += 10;
    G.kilix.form -= 5;
    normalize_game();
    game_advance_week();
    begin_event(EVENT_BATTLE_RESULT, "Match Forfeited",
                "You threw in the towel. Your Kilix trots back to the ranch, a "
                "little deflated.");
    G.event.index = b->opponent;
    G.event.success = false;
    play_sound(SFX_LOSE);
}

void cancel_battle(void)
{
    BattleState *b = B();
    if (G.screen != SCREEN_BATTLE)
        return;
    if (b->cup && b->cup_bout > 0) {
        /* Later bouts are already part of a cup week: leaving keeps the purse. */
        cup_end(false, "You withdrew between bouts.");
        return;
    }
    int opponent = b->opponent;
    bool cup = b->cup;
    memset(b, 0, sizeof *b);
    b->opponent = -1;
    G.arena_cursor = cup ? OPPONENT_COUNT : clampi(opponent, 0, OPPONENT_COUNT - 1);
    change_screen(SCREEN_ARENA);
    game_show_toast("You stepped back from the arena. No match was recorded.");
    play_sound(SFX_MOVE);
}

/* The CPU players: shopping, targeting and aiming, at four skill levels.
 *
 * Normal is the pre-2.0 AI exactly (the neural gunner's regression duels
 * are played against it): a bisection on the barrel angle at three powers
 * with a personality-sized aiming error. Easy misses by a lot more and
 * sometimes grabs the wrong weapon. Hard aims tighter and corrects from
 * where its last shell at the same target landed. Expert searches the whole
 * angle range with the game's own flight rule (walls, tanks and all),
 * barely errs, corrects, and patches itself up. */
#include "bashed_earth.h"
#include <math.h>
#include <stdlib.h>
#include <string.h>

static int level_of(int player)
{
    int l = G.seatLevel[player];
    return l >= 0 && l < DIFF_COUNT ? l : DIFF_NORMAL;
}

float ai_think_ms(void)
{
    return G.settings.fastAI ? 450 : 1000;
}

void ai_buy_weapons(int player)
{
    const AIStrategy *strategy = &AI_STRATEGIES[G.tanks[player].strategy >= 0
        ? G.tanks[player].strategy : STRAT_BALANCED];
    /* purchases already primed with carry-over by the store flow */
    int *purchases = G.purchases[player];
    int moneyLeft = G.wallets[player];
    int level = level_of(player);

    /* richer CPUs above Easy armour up first (never on a first budget) */
    int armorCap = level == DIFF_EASY ? 0 : level == DIFF_NORMAL ? 1 : level == DIFF_HARD ? 2 : 3;
    while (G.upgrades[player][UPG_ARMOR] < armorCap) {
        int cost = game_upgrade_cost(player, UPG_ARMOR);
        if (cost < 0 || moneyLeft < 9000 + cost) break;
        G.upgrades[player][UPG_ARMOR]++;
        G.wallets[player] -= cost;
        moneyLeft -= cost;
    }

    /* recompute money after carry (carry costs nothing) */
    if (G.terrainType == TERRAIN_GRASS && frandf() < 0.6f &&
        moneyLeft >= WEAPONS[W_RAFT].cost && purchases[W_RAFT] < 1) {
        purchases[W_RAFT]++;
        moneyLeft -= WEAPONS[W_RAFT].cost;
    }
    if (frandf() < 0.4f && moneyLeft >= WEAPONS[W_PARACHUTE].cost &&
        purchases[W_PARACHUTE] < 1) {
        purchases[W_PARACHUTE]++;
        moneyLeft -= WEAPONS[W_PARACHUTE].cost;
    }
    if (moneyLeft >= 4000 && frandf() < 0.25f && purchases[W_SHIELD] < 1) {
        purchases[W_SHIELD]++;
        moneyLeft -= WEAPONS[W_SHIELD].cost;
    }

    for (int w = 0; w < WEAPON_COUNT; w++) {
        if (w == W_NORMAL || strategy->buy[w] == 0) continue;
        if (WEAPONS[w].isRaft || WEAPONS[w].isParachute || WEAPONS[w].isShield) continue;
        int maxAffordable = WEAPONS[w].cost > 0 ? moneyLeft / WEAPONS[w].cost : 0;
        int toBuy = strategy->buy[w] < maxAffordable ? strategy->buy[w] : maxAffordable;
        if (toBuy > 0) {
            purchases[w] += toBuy;
            moneyLeft -= toBuy * WEAPONS[w].cost;
        }
    }
    int extraMissiles = moneyLeft / WEAPONS[W_MISSILE].cost;
    if (extraMissiles > 0) purchases[W_MISSILE] += extraMissiles;
}

/* The pre-2.0 flight rule the Normal AI aims with: 200 steps, no walls. */
static bool predict_landing(float lx, float ly, float angleDeg, float power,
                            float *outX, float *outY)
{
    float g = G.gravity > 0 ? G.gravity : GRAVITY;
    float aRad = angleDeg * (float)M_PI / 180;
    float vx = cosf(aRad) * power * 0.15f;
    float vy = -sinf(aRad) * power * 0.15f;
    float sx = lx, sy = ly;
    for (int step = 0; step < 200; step++) {
        vy += g;
        vx += G.wind * 0.01f;
        sx += vx;
        sy += vy;
        if (sx < 0 || sx > G.W || sy > G.H) return false;
        if (terrain_is_ground(sx, sy)) { *outX = sx; *outY = sy; return true; }
    }
    return false;
}

/* Every AI's target, classic and neural alike: the weakest living opponent,
 * the lowest seat on ties. -1 if nobody is left. */
int ai_pick_target(int shooter)
{
    int best = -1;
    for (int i = 0; i < G.numPlayers; i++) {
        const Tank *t = &G.tanks[i];
        if (i == shooter || t->hp <= 0) continue;
        if (best < 0 || t->hp < G.tanks[best].hp) best = i;
    }
    return best;
}

/* Expert: scan barrel angles with the real flight rule and keep the shot
 * whose first contact lands nearest the target. */
static bool expert_solve(const Tank *tank, float tx, float ty, float *angle, float *power)
{
    int dir = tx > tank->x ? 1 : -1;
    float best = 1e9f;
    bool found = false;
    for (float a = 12; a <= 84; a += 3) {
        float actual = dir > 0 ? a : 180 - a;
        float rad = actual * (float)M_PI / 180;
        float lx = tank->x + cosf(rad) * BARREL_LENGTH;
        float ly = tank->y - TANK_HEIGHT / 2.0f - sinf(rad) * BARREL_LENGTH;
        float lo = 10, hi = tank->maxPower;
        for (int it = 0; it < 14; it++) {
            float mid = (lo + hi) / 2, ox, oy;
            bool landed = game_predict_landing(lx, ly, actual, mid, true, tank->id, &ox, &oy);
            float d = landed ? hypotf(ox - tx, (oy - ty) * 0.6f) : 1e8f;
            if (d < best) { best = d; *angle = actual; *power = mid; found = true; }
            if (!landed) { hi = mid; continue; }
            /* short of the target: more power; past it: less */
            if ((ox - tx) * (float)dir < 0) lo = mid; else hi = mid;
        }
        if (best < 6) break;
    }
    return found;
}

static void use_items(Tank *tank)
{
    int level = level_of(tank->id);
    if (level == DIFF_EASY) return;
    int threshold = level == DIFF_EXPERT ? 55 : 40;
    if (tank->hp < threshold && G.ammo[tank->id][W_REPAIR] > 0) (void)game_use_repair();
}

void ai_do_turn(void)
{
    if (G.gameState != GS_PLAYING) return;
    Tank *tank = &G.tanks[G.currentPlayer];
    int targetSeat = ai_pick_target(G.currentPlayer);
    if (targetSeat < 0) return;
    Tank *target = &G.tanks[targetSeat];
    G.shotTarget = targetSeat;
    int level = level_of(G.currentPlayer);

    if (frandf() < 0.3f)
        add_damage_text(tank->x, tank->y - 60, AI_TAUNTS[rand() % 10], 0xff88ff);
    use_items(tank);
    if (tank->strategy == STRAT_NEURAL && neural_do_turn()) return;

    float dist = fabsf(target->x - tank->x);
    const int *ammo = G.ammo[G.currentPlayer];
    /* Neural without a usable policy falls back to Balanced's aim */
    int strat = tank->strategy >= 0 && tank->strategy < STRAT_CLASSIC_COUNT
              ? tank->strategy : STRAT_BALANCED;
    const AIStrategy *strategy = &AI_STRATEGIES[strat];

    int selected = W_NORMAL;
    for (int i = 0; strategy->priority[i] != -1; i++) {
        int w = strategy->priority[i];
        if (w != W_NORMAL && ammo[w] <= 0) continue;
        if (w == W_NUKE && dist < 200) continue;
        if (w == W_MIRV && dist < 150) continue;
        if (w == W_DIRT && tank->y > target->y - 50) continue;
        if (w == W_BOUNCY && dist > 400) continue;
        if (w == W_DRILL && dist > 300) continue;
        if (w == W_ROLLER && target->y < tank->y - 40) continue; /* can't roll uphill */
        if (w == W_SKYSTRIKE && dist < 140) continue;
        if (w == W_TREMOR && dist < 160) continue;
        if (w == W_FROST && !(G.terrainType == TERRAIN_VOLCANIC || target->shield > 0)) continue;
        if (w == W_LANCE && level == DIFF_EASY) continue;
        selected = w;
        break;
    }
    if (target->hp < 30 &&
        (selected == W_NUKE || selected == W_MIRV || selected == W_BIG || selected == W_SKYSTRIKE)) {
        const int cheap[3] = { W_MISSILE, W_TRIPLE, W_NORMAL };
        for (int i = 0; i < 3; i++)
            if (cheap[i] == W_NORMAL || ammo[cheap[i]] > 0) { selected = cheap[i]; break; }
    }
    if (level == DIFF_EASY && frandf() < 0.3f) selected = W_NORMAL;
    game_select_weapon(selected);

    float accuracy = strategy->accuracy + frandf() * 0.15f;
    float errorFactor = (1 - accuracy) * 0.5f;
    if (level == DIFF_EASY) errorFactor *= 2.6f;
    else if (level == DIFF_HARD) errorFactor *= 0.45f;
    else if (level == DIFF_EXPERT) errorFactor *= 0.12f;

    float barrelX = target->x;
    float barrelY = target->y - TANK_HEIGHT / 2.0f;
    /* Hard and Expert walk their aim in from where the last shell fell */
    if (level >= DIFF_HARD && G.aiMissValid[G.currentPlayer][targetSeat]) {
        float k = level == DIFF_EXPERT ? 0.9f : 0.7f;
        barrelX -= G.aiMissX[G.currentPlayer][targetSeat] * k;
    }

    /* the Lance needs no arc: point the barrel straight at the target */
    if (selected == W_LANCE) {
        float ang = atan2f(-(barrelY - (tank->y - TANK_HEIGHT / 2.0f)), target->x - tank->x) * 180 / (float)M_PI;
        if (ang < 0) ang += 360;
        tank->angle = clampf(ang + (frandf() - 0.5f) * 6 * errorFactor, 5, 175);
        tank->power = clampf(tank->maxPower, 10, tank->maxPower);
        G.pendingAIFire = ai_think_ms() * 0.5f;
        return;
    }

    float bestAngle, bestPower;
    if (level == DIFF_EXPERT) {
        bestAngle = target->x > tank->x ? 45 : 135;
        bestPower = 60;
        (void)expert_solve(tank, barrelX, barrelY, &bestAngle, &bestPower);
    } else {
        float angleRad = tank->angle * (float)M_PI / 180;
        float launchX = tank->x + cosf(angleRad) * BARREL_LENGTH;
        float launchY = tank->y - TANK_HEIGHT / 2.0f - sinf(angleRad) * BARREL_LENGTH;
        float dx = barrelX - launchX, dy = barrelY - launchY;
        float rawDist = sqrtf(dx * dx + dy * dy);

        float aimPower = clampf(rawDist / 6 + 20, 30, tank->maxPower);
        int direction = dx > 0 ? 1 : -1;
        float lowBound = direction > 0 ? 5 : 95;
        float highBound = direction > 0 ? 85 : 175;

        bestAngle = direction > 0 ? 45 : 135;
        bestPower = aimPower;

        for (int pw = 0; pw < 3; pw++) {
            float pwr = aimPower + (pw - 1) * 15;
            float clampedPwr = clampf(pwr, 25, 100);
            float lo = lowBound, hi = highBound;
            bool hit = false;
            for (int iter = 0; iter < 12; iter++) {
                float mid = (lo + hi) / 2;
                float lx1, ly1;
                if (!predict_landing(launchX, launchY, mid, clampedPwr, &lx1, &ly1)) break;
                if (fabsf(lx1 - barrelX) < 20 && fabsf(ly1 - barrelY) < 80) {
                    bestAngle = mid;
                    bestPower = clampedPwr;
                    hit = true;
                    break;
                }
                float lx2, ly2;
                if (!predict_landing(launchX, launchY, mid + 1, clampedPwr, &lx2, &ly2)) break;
                bool goingRight = lx2 > lx1;
                if (goingRight == (direction > 0)) {
                    if (lx1 < barrelX) lo = mid; else hi = mid;
                } else {
                    if (lx1 > barrelX) hi = mid; else lo = mid;
                }
            }
            if (hit) break;
        }
    }

    tank->angle = clampf(bestAngle + (frandf() - 0.5f) * 20 * errorFactor, 5, 175);
    tank->power = clampf(bestPower, 10, tank->maxPower);
    if (level == DIFF_EASY) tank->power = clampf(tank->power * (0.9f + frandf() * 0.2f), 10, tank->maxPower);
    G.pendingAIFire = G.settings.fastAI ? 250 : 500;
}

/* Game simulation: tanks, projectiles, flames, explosions, weather, the
 * economy and the match flow. Input routing and menus live in ui.c; this
 * file (with ai.c, terrain.c, neural.c, campaign.c and config.c) is what the
 * neural lab links. Cosmetic effects draw from fxrandf(), never from the
 * simulation's frandf()/rand() streams, so a seed replays the same match
 * whatever the renderer does. */
#include "bashed_earth.h"
#include <stdlib.h>
#include <string.h>
#include <stdio.h>
#include <math.h>

GameState G;
const char *g_phase = "init";   /* selftest watchdog marker */
void (*game_on_match_over)(void);
void (*game_on_match_start)(void);

/* fast inline xorshift32 - the automaton rolls this millions of times per
 * second, so libc rand() is too slow for it */
static uint32_t xs_state = 0x9e3779b9u;
void frand_seed(uint32_t s) { xs_state = s ? s : 0x9e3779b9u; }
uint32_t frand_state(void) { return xs_state; }
float frandf(void)
{
    xs_state ^= xs_state << 13;
    xs_state ^= xs_state >> 17;
    xs_state ^= xs_state << 5;
    return (xs_state >> 8) * (1.0f / 16777216.0f);
}
float clampf(float v, float lo, float hi) { return v < lo ? lo : v > hi ? hi : v; }

static uint32_t fx_state = 0x2545f491u;
float fxrandf(void)
{
    fx_state ^= fx_state << 13;
    fx_state ^= fx_state >> 17;
    fx_state ^= fx_state << 5;
    return (fx_state >> 8) * (1.0f / 16777216.0f);
}
static float fxs(void) { return fxrandf() - 0.5f; }   /* -0.5..0.5 */

static bool fx_enabled(void) { return !G.headless; }
static int particle_budget(void)
{
    return G.settings.fullParticles || G.headless ? MAX_PARTICLES : MAX_PARTICLES / 3;
}

/* ---------- entity pools ---------- */
static void push_particle(float x, float y, float vx, float vy, float life,
                          float decay, uint32_t color, float size, int type)
{
    int cap = particle_budget();
    for (int i = 0; i < cap; i++) {
        if (!G.particles[i].active) {
            G.particles[i] = (Particle){ true, x, y, vx, vy, life, decay, size, color, type };
            return;
        }
    }
}

static void push_debris(float x, float y, float vx, float vy, float life,
                        uint8_t r, uint8_t g, uint8_t b, float size)
{
    for (int i = 0; i < MAX_DEBRIS; i++) {
        if (!G.debris[i].active) {
            G.debris[i] = (Debris){ true, x, y, vx, vy, life, size,
                                    fxrandf() * 6.283f, fxs() * 0.3f, r, g, b };
            return;
        }
    }
}

static void push_damage_num(float x, float y, int value, uint32_t color)
{
    for (int i = 0; i < MAX_DAMAGE_NUMS; i++) {
        if (!G.damageNums[i].active) {
            DamageNumber *d = &G.damageNums[i];
            d->active = true;
            d->x = x; d->y = y;
            d->vy = -1.2f; d->life = 1.2f;
            d->color = color;
            d->isText = false;
            d->scale = value >= 40 ? 2.0f : 1.4f;
            snprintf(d->text, sizeof d->text, "-%d", value);
            return;
        }
    }
}

void add_damage_text(float x, float y, const char *text, uint32_t color)
{
    for (int i = 0; i < MAX_DAMAGE_NUMS; i++) {
        if (!G.damageNums[i].active) {
            DamageNumber *d = &G.damageNums[i];
            d->active = true;
            d->x = x; d->y = y;
            d->vy = -0.4f; d->life = 1.8f;
            d->color = color;
            d->isText = true;
            d->scale = 1;
            snprintf(d->text, sizeof d->text, "%s", text);
            return;
        }
    }
}

void game_feed(const char *text, uint32_t color)
{
    memmove(&G.feed[1], &G.feed[0], sizeof G.feed[0] * (MAX_FEED - 1));
    snprintf(G.feed[0].text, sizeof G.feed[0].text, "%s", text);
    G.feed[0].color = color;
    G.feed[0].life = 6.0f;
}

void game_set_banner(const char *text, uint32_t color, float ms)
{
    snprintf(G.banner, sizeof G.banner, "%s", text);
    G.bannerColor = color;
    G.bannerTime = ms;
}

static Projectile *push_projectile(void)
{
    for (int i = 0; i < MAX_PROJECTILES; i++)
        if (!G.projectiles[i].active) {
            memset(&G.projectiles[i], 0, sizeof(Projectile));
            G.projectiles[i].active = true;
            G.projectiles[i].owner = G.currentPlayer;
            return &G.projectiles[i];
        }
    return NULL;
}

static int live_projectiles(void)
{
    int n = 0;
    for (int i = 0; i < MAX_PROJECTILES; i++) n += G.projectiles[i].active;
    return n;
}

static int live_flames(void)
{
    int n = 0;
    for (int i = 0; i < MAX_FLAMES; i++) n += G.flames[i].active;
    return n;
}

static void clear_effects(void)
{
    memset(G.projectiles, 0, sizeof G.projectiles);
    memset(G.particles, 0, sizeof G.particles);
    memset(G.debris, 0, sizeof G.debris);
    memset(G.shockwaves, 0, sizeof G.shockwaves);
    memset(G.markers, 0, sizeof G.markers);
    memset(G.damageNums, 0, sizeof G.damageNums);
    memset(G.flames, 0, sizeof G.flames);
    memset(G.blasts, 0, sizeof G.blasts);
    memset(G.beams, 0, sizeof G.beams);
    memset(G.bolts, 0, sizeof G.bolts);
    memset(G.feed, 0, sizeof G.feed);
    G.hasLastShot = false;
    G.traceN = 0;
    G.hitStop = G.slowMo = G.bannerTime = G.lightFlash = 0;
    G.showWeaponPicker = false;
}

bool game_any_human(void)
{
    for (int i = 0; i < G.numPlayers; i++) if (!G.tanks[i].isAI) return true;
    return false;
}

bool game_human_turn(void)
{
    return G.gameState == GS_PLAYING && G.currentPlayer < G.numPlayers &&
           !G.tanks[G.currentPlayer].isAI && G.tanks[G.currentPlayer].hp > 0;
}

/* ---------- terrain interaction ---------- */
static void check_tanks_falling(void)
{
    for (int i = 0; i < G.numPlayers; i++) {
        Tank *t = &G.tanks[i];
        if (t->hp <= 0) continue;
        float surf = terrain_get_height(t->x);
        if (t->y < surf - TANK_HEIGHT * 2 && !t->falling) {
            t->falling = true;
            t->onGround = false;
        }
    }
}

static void steam_puffs(float x, float y, int count, float spread)
{
    if (!fx_enabled()) return;
    for (int i = 0; i < count; i++) {
        float a = fxrandf() * 6.283f, r = fxrandf() * spread;
        push_particle(x + cosf(a) * r, y + sinf(a) * r, fxs() * 0.6f, -1 - fxrandf() * 1.8f,
                      1, 0.008f + fxrandf() * 0.008f, 0xdfeef8, 4 + fxrandf() * 6, P_STEAM);
    }
}

static void explode_terrain(float x, float y, float radius, int weaponType)
{
    if (weaponType == W_DIRT) {
        terrain_add_radius(x, y, radius);
    } else if (weaponType == W_FROST) {
        if (terrain_freeze(x, y, radius) > 0) sound_play_at(SFX_FREEZE, 0.7f, 1, x);
    } else {
        terrain_remove_radius(x, y, radius);
        if (G.terrainType == TERRAIN_ICE) terrain_check_ice_stability();
        float vapR = radius * 1.6f;
        int cleared = terrain_vaporize_liquid(x, y, vapR);
        if (cleared > 0) {
            int steamCount = 6 + cleared / 8;
            if (steamCount > 40) steamCount = 40;
            steam_puffs(x, y, steamCount, vapR * 0.8f);
        }
    }
    check_tanks_falling();
}

/* ---------- damage, credit and cash ---------- */
float game_damage_taken_scale(int player)
{
    if (player < 0 || player >= MAX_PLAYERS) return 1;
    return 1.0f - 0.08f * (float)G.upgrades[player][UPG_ARMOR];
}

static void kill_tank(Tank *tank, int attacker)
{
    if (tank->dead) return;
    tank->dead = true;
    if (tank->isAI)
        add_damage_text(tank->x, tank->y - 50, AI_DEATH_MESSAGES[rand() % 10], 0xffff00);
    sound_play_at(SFX_DEATH, 1, 1, tank->x);
    char line[64];
    if (attacker >= 0 && attacker != tank->id && attacker < G.numPlayers) {
        G.kills[attacker]++;
        G.wallets[attacker] += 1000;
        G.earned[attacker] += 1000;
        snprintf(line, sizeof line, "%s destroyed %s", G.tanks[attacker].name, tank->name);
    } else {
        snprintf(line, sizeof line, "%s is destroyed", tank->name);
    }
    game_feed(line, tank->color);
    if (!G.headless) {
        G.slowMo = fmaxf(G.slowMo, 900);
        G.hitStop = fmaxf(G.hitStop, 90);
    }
    create_explosion(tank->x, tank->y, 45, 0, W_NORMAL);
}

/* hp loss with its side effects: max power, popup, credit, cash */
static void hurt_tank(Tank *tank, int dmg, int attacker, uint32_t popColor)
{
    if (dmg <= 0 || tank->hp <= 0) return;
    if (dmg > tank->hp) dmg = tank->hp;
    tank->hp -= dmg;
    tank->hitFlash = 1;
    push_damage_num(tank->x, tank->y - 30, dmg, popColor);
    tank->maxPower = fmaxf(10, tank->maxPower - dmg / 4.0f);
    tank->power = fminf(tank->power, tank->maxPower);
    if (attacker >= 0 && attacker < G.numPlayers && attacker != tank->id) {
        G.damageDealt[attacker] += dmg;
        if (dmg > G.bestHit[attacker]) G.bestHit[attacker] = dmg;
        G.wallets[attacker] += dmg * 20;
        G.earned[attacker] += dmg * 20;
        G.shotHit = true;
    }
    if (tank->hp == 0) kill_tank(tank, attacker);
}

/* ---------- explosion ---------- */
static const uint32_t FIRE_COLORS[3] = { 0xff6b6b, 0xffa502, 0xffdd59 };
static const uint32_t SMOKE_COLORS[3] = { 0x888888, 0x666666, 0x444444 };

static void push_blast(float x, float y, float radius, int kind)
{
    for (int i = 0; i < MAX_BLASTS; i++)
        if (!G.blasts[i].active) {
            G.blasts[i] = (Blast){ true, x, y, radius, 0, radius >= 80 ? 1.6f : 0.75f + radius / 160,
                                   kind, (uint32_t)(fxrandf() * 4294967040.0f) };
            return;
        }
}

/* Debris and dust take the colours of what the blast actually dug up. */
static void explosion_fx(float x, float y, float radius, int weaponType)
{
    if (!fx_enabled()) return;
    const Weapon *weapon = &WEAPONS[weaponType];
    bool frost = weaponType == W_FROST, dirt = weaponType == W_DIRT;
    push_blast(x, y, radius, frost ? 1 : dirt ? 2 : weaponType == W_NUKE ? 3 : 0);

    uint32_t groundCols[8];
    int ng = 0;
    for (int k = 0; k < 24 && ng < 8; k++) {
        float a = fxrandf() * 6.283f, r = fxrandf() * radius;
        uint8_t m = terrain_material(x + cosf(a) * r, y + sinf(a) * r);
        if (m && m != M_WATER && m != M_LAVA) groundCols[ng++] = MATERIAL_COLORS[m];
    }
    if (!ng) groundCols[ng++] = 0x6b4226;

    if (!frost && !dirt) {
        int fireCount = (int)(radius * 0.8f);
        for (int i = 0; i < fireCount; i++) {
            float angle = 6.283f * i / fireCount + fxs() * 0.5f;
            float speed = 1 + fxrandf() * 4;
            push_particle(x, y, cosf(angle) * speed, sinf(angle) * speed - 2,
                          1, 0.015f + fxrandf() * 0.015f,
                          FIRE_COLORS[(int)(fxrandf() * 3) % 3], 3 + fxrandf() * 5, P_FIRE);
        }
        int smokeCount = (int)(radius * 0.6f);
        for (int i = 0; i < smokeCount; i++) {
            float angle = fxrandf() * 6.283f, speed = 0.4f + fxrandf() * 1.6f;
            push_particle(x + cosf(angle) * radius * 0.3f, y + sinf(angle) * radius * 0.3f,
                          cosf(angle) * speed, sinf(angle) * speed - 1 - fxrandf(),
                          1, 0.004f + fxrandf() * 0.005f,
                          SMOKE_COLORS[(int)(fxrandf() * 3) % 3], 6 + fxrandf() * radius * 0.25f, P_SMOKE);
        }
        int embers = 12 + (int)(radius * 0.4f);
        for (int i = 0; i < embers; i++) {
            float angle = fxrandf() * 6.283f, speed = 3 + fxrandf() * 7;
            push_particle(x, y, cosf(angle) * speed, sinf(angle) * speed - 2,
                          1, 0.012f + fxrandf() * 0.02f, fxrandf() < 0.5f ? 0xffe08a : 0xff9a3c,
                          1 + fxrandf() * 1.5f, P_EMBER);
        }
    } else if (frost) {
        for (int i = 0; i < 60; i++) {
            float angle = fxrandf() * 6.283f, speed = 1 + fxrandf() * 4;
            push_particle(x, y, cosf(angle) * speed, sinf(angle) * speed - 1,
                          1, 0.015f + fxrandf() * 0.02f, fxrandf() < 0.5f ? 0xe6f7ff : 0x9fd8ff,
                          1.5f + fxrandf() * 2.5f, P_SNOWFLAKE);
        }
    }
    int chunks = dirt ? 12 : 14 + (int)(radius * 0.25f);
    for (int i = 0; i < chunks; i++) {
        float angle = -3.1416f * fxrandf(), speed = 2 + fxrandf() * (dirt ? 3 : 7);
        uint32_t c = groundCols[(int)(fxrandf() * (float)ng) % ng];
        push_debris(x, y, cosf(angle) * speed, sinf(angle) * speed - 2, 1 + fxrandf(),
                    (uint8_t)(c >> 16), (uint8_t)(c >> 8), (uint8_t)c, 2 + fxrandf() * 4);
    }
    /* a dust wave rolling out along the ground */
    for (int i = 0; i < (int)(radius * 0.5f); i++) {
        float side = fxrandf() < 0.5f ? -1.0f : 1.0f;
        float gx = x + side * fxrandf() * radius * 0.6f;
        push_particle(gx, terrain_get_height(gx) - 2, side * (1.5f + fxrandf() * 3), -0.3f - fxrandf() * 0.6f,
                      1, 0.012f + fxrandf() * 0.01f, groundCols[(int)(fxrandf() * (float)ng) % ng],
                      3 + fxrandf() * 4, P_DUST);
    }
    for (int i = 0; i < MAX_SHOCKWAVES; i++)
        if (!G.shockwaves[i].active) {
            G.shockwaves[i] = (Shockwave){ true, x, y, 0, radius * 2, 1 };
            break;
        }
    for (int i = 0; i < MAX_MARKERS; i++)
        if (!G.markers[i].active) {
            G.markers[i] = (ImpactMarker){ true, x, y, radius * 0.7f, 3 };
            break;
        }
    if (!dirt && !frost) {
        G.scorch[G.scorchCount % MAX_SCORCH] = (Scorch){ x, y, radius * 1.15f };
        G.scorchCount++;
    }

    float shake = radius / 15;
    if (!G.settings.shake) shake *= 0.25f;
    G.cameraShake = fminf(G.cameraShake + shake, 15);
    float a = fxrandf() * 6.283f;
    G.shakeDirX = cosf(a);
    G.shakeDirY = sinf(a);
    if (radius > 50) G.screenFlash = fminf(G.screenFlash + 0.5f, 1);
    if (radius >= 55) G.hitStop = fmaxf(G.hitStop, weaponType == W_NUKE ? 160 : 70);
    (void)weapon;
}

void create_explosion(float x, float y, float radius, float damage, int weaponType)
{
    const Weapon *weapon = &WEAPONS[weaponType];
    int attacker = G.currentPlayer;

    if (weaponType == W_DIRT)
        sound_play_at(SFX_DIRT, 0.8f, 1, x);
    else if (weaponType == W_NUKE)
        sound_play_at(SFX_NUKE, 1, 1, x);
    else if (weaponType != W_FROST)
        sound_play_at(radius >= 50 ? SFX_EXPL_BIG : SFX_EXPL_SMALL,
                      clampf(0.4f + radius / 90.0f, 0, 1), 1.15f - radius / 300.0f, x);

    explode_terrain(x, y, radius, weaponType);
    explosion_fx(x, y, radius, weaponType);

    /* fire weapons scatter burning globs */
    if (weapon->fire) {
        int spawned = 0;
        for (int i = 0; i < MAX_FLAMES && spawned < 26; i++) {
            if (G.flames[i].active) continue;
            G.flames[i] = (Flame){ true,
                x + (frandf() - 0.5f) * radius * 1.4f,
                y - frandf() * radius * 0.5f,
                (frandf() - 0.5f) * 4, -1 - frandf() * 2.5f,
                2.2f + frandf() * 1.3f, false };
            spawned++;
        }
    }

    /* damage tanks */
    for (int ti = 0; ti < G.numPlayers; ti++) {
        Tank *tank = &G.tanks[ti];
        if (tank->hp <= 0) continue;
        float dx = tank->x - x;
        float dy = (tank->y - TANK_HEIGHT / 2.0f) - y;
        float dist = sqrtf(dx * dx + dy * dy);
        if (dist >= radius + TANK_WIDTH) continue;

        float dmgFactor = 1 - dist / (radius + TANK_WIDTH);
        float raw = damage * dmgFactor * dmgFactor * G.damageMultiplier;
        if (G.upgrades[ti][UPG_ARMOR] > 0) raw *= game_damage_taken_scale(ti);
        int actualDmg = (int)raw;
        if (actualDmg <= 0) continue;

        if (tank->shield > 0) {
            tank->shield--;
            G.ammo[tank->id][W_SHIELD] = tank->shield;
            add_damage_text(tank->x, tank->y - 40, "[BLOCKED]", 0x4488ff);
            sound_play_at(SFX_SHIELD, 0.8f, 1, tank->x);
            continue;
        }

        if (actualDmg >= 40 && attacker != ti && !G.headless)
            add_damage_text(tank->x, tank->y - 58, actualDmg >= 70 ? "DEVASTATING!" : "DIRECT HIT!", 0xffd166);
        hurt_tank(tank, actualDmg, attacker, 0xff6666);

        float knockback = dmgFactor * 3;
        if (dist > 0) {
            tank->vx += (dx / dist) * knockback;
            tank->vy -= knockback;
        }
        tank->falling = true;
    }
}

/* ---------- tanks ---------- */
static void spawn_tanks(void)
{
    float spacing = (float)G.W / (G.numPlayers + 1);
    for (int i = 0; i < G.numPlayers; i++) {
        Tank *t = &G.tanks[i];
        float x = spacing * (i + 1) + (frandf() - 0.5f) * spacing * 0.3f;
        x = clampf(x, 50, G.W - 50);
        float surfY = terrain_get_height(x);
        t->id = i;
        t->x = x;
        t->y = surfY - TANK_HEIGHT / 2.0f;
        t->vx = t->vy = 0;
        t->hp = t->maxHp = MAX_HP;
        t->shield = 0;
        t->angle = x < G.W / 2.0f ? 45 : 135;
        t->power = 50;
        t->maxPower = 100;
        t->groundAngle = terrain_get_slope(x);
        t->color = TANK_COLORS[i];
        t->falling = false;
        t->dead = false;
        t->onGround = true;
        t->parachuteActive = t->fallShielded = false;
        t->buriedTimer = 0;
        t->selectedWeapon = W_NORMAL;
        t->fuel = 0;
        t->lavaTimer = 0;
        t->recoil = t->hitFlash = 0;
    }
}

static void check_buried_tanks(void)
{
    for (int ti = 0; ti < G.numPlayers; ti++) {
        Tank *tank = &G.tanks[ti];
        if (tank->hp <= 0) continue;
        int covered = 0, total = 0, lava = 0;
        for (int dx = -TANK_WIDTH / 2; dx <= TANK_WIDTH / 2; dx += 3)
            for (int dy = -TANK_HEIGHT; dy <= 0; dy += 3) {
                total++;
                if (terrain_is_ground(tank->x + dx, tank->y + dy)) covered++;
            }
        if (G.terrainType == TERRAIN_VOLCANIC)
            for (int dx = -TANK_WIDTH / 2; dx <= TANK_WIDTH / 2; dx += 4)
                for (int dy = 0; dy <= TANK_HEIGHT / 2 + 3; dy += 3)
                    lava += terrain_material(tank->x + dx, tank->y + dy) == M_LAVA;
        if (lava > 0) {
            if (++tank->lavaTimer >= 3) {
                tank->lavaTimer = 0;
                int dmg = (int)(4 * G.damageMultiplier);
                add_damage_text(tank->x, tank->y - 50, "LAVA!", 0xff7a2f);
                sound_play_at(SFX_HISS, 0.5f, 1.2f, tank->x);
                if (fx_enabled())
                    for (int k = 0; k < 6; k++)
                        push_particle(tank->x + fxs() * 20, tank->y, fxs(), -1 - fxrandf(),
                                      1, 0.03f, 0xff9a3c, 2, P_EMBER);
                hurt_tank(tank, dmg, -1, 0xff7a2f);
                if (tank->hp <= 0) continue;
            }
        } else {
            tank->lavaTimer = 0;
        }
        if ((float)covered / total > 0.6f) {
            tank->buriedTimer++;
            if (tank->buriedTimer > 30) {
                int buriedDmg = (int)(5 * G.damageMultiplier);
                tank->buriedTimer = 0;
                char msg[32];
                snprintf(msg, sizeof msg, "BURIED! -%d", buriedDmg);
                add_damage_text(tank->x, tank->y - 50, msg, 0x8b4513);
                sound_play_at(SFX_DIRT, 0.5f, 1.2f, tank->x);
                if (buriedDmg > tank->hp) buriedDmg = tank->hp;
                tank->hp -= buriedDmg;
                tank->maxPower = fmaxf(10, tank->maxPower - buriedDmg / 4.0f);
                tank->power = fminf(tank->power, tank->maxPower);
                if (tank->hp <= 0) kill_tank(tank, -1);
            }
        } else {
            tank->buriedTimer = 0;
        }
    }
}

static void update_tanks(void)
{
    float g = G.gravity > 0 ? G.gravity : GRAVITY;
    for (int ti = 0; ti < G.numPlayers; ti++) {
        Tank *tank = &G.tanks[ti];
        tank->recoil *= 0.85f;
        tank->hitFlash = tank->hitFlash > 0.02f ? tank->hitFlash * 0.9f : 0;
        if (tank->hp <= 0) continue;

        if (fabsf(tank->vx) > 0.1f || fabsf(tank->vy) > 0.1f || tank->falling) {
            /* auto-deploy parachute on the first frame of a real fall */
            if (!tank->parachuteActive && !tank->fallShielded && tank->vy > 1.5f) {
                if (G.ammo[tank->id][W_PARACHUTE] > 0) {
                    G.ammo[tank->id][W_PARACHUTE]--;
                    tank->parachuteActive = true;
                    add_damage_text(tank->x, tank->y - 60, "CHUTE!", 0xe85d3d);
                }
            }

            tank->x += tank->vx;
            tank->y += tank->vy;
            if (tank->parachuteActive) {
                tank->vy = fminf(tank->vy, 1.2f);
                tank->vx *= 0.92f;
            } else {
                tank->vy += g;
                tank->vx *= 0.95f;
            }
            tank->falling = true;

            float surfY = terrain_get_height(tank->x);
            if (tank->y >= surfY - TANK_HEIGHT / 2.0f) {
                float fallDist = (surfY - TANK_HEIGHT / 2.0f) - (tank->y - tank->vy);
                tank->y = surfY - TANK_HEIGHT / 2.0f;
                tank->groundAngle = terrain_get_slope(tank->x);

                if (fallDist > 20 && !tank->parachuteActive && tank->shield > 0) {
                    tank->shield--;
                    G.ammo[tank->id][W_SHIELD] = tank->shield;
                    add_damage_text(tank->x, tank->y - 40, "[BLOCKED]", 0x4488ff);
                    sound_play_at(SFX_SHIELD, 0.7f, 1, tank->x);
                    tank->fallShielded = true;
                }
                if (fallDist > 20 && !tank->parachuteActive && !tank->fallShielded) {
                    float raw = ((fallDist - 20) / 3) * 2.5f * G.damageMultiplier;
                    int shocks = G.upgrades[ti][UPG_SHOCKS];
                    if (shocks > 0) raw *= 1.0f - 0.3f * (float)shocks;
                    int dmg = (int)raw;
                    if (dmg > 0) {
                        if (fx_enabled())
                            for (int k = 0; k < 10; k++)
                                push_particle(tank->x + fxs() * 24, tank->y + 4, fxs() * 3, -fxrandf() * 1.2f,
                                              1, 0.03f, 0x9a8a70, 3 + fxrandf() * 3, P_DUST);
                        hurt_tank(tank, dmg, G.currentPlayer, 0xff6666);
                    }
                    if (dmg > 5 && tank->hp > 0) create_explosion(tank->x, tank->y, 20, 0, W_NORMAL);
                }

                tank->vx = tank->vy = 0;
                tank->falling = false;
                tank->onGround = true;
                tank->parachuteActive = false;
                tank->fallShielded = false;
            }
            tank->x = clampf(tank->x, TANK_WIDTH / 2.0f, G.W - TANK_WIDTH / 2.0f);
        }

        if (!tank->falling) {
            float surfY = terrain_get_height(tank->x);
            tank->groundAngle = terrain_get_slope(tank->x);
            if (tank->y < surfY - TANK_HEIGHT * 2) {
                tank->falling = true;
                tank->onGround = false;
            } else if (fabsf(tank->groundAngle) > 0.4f) {
                tank->x += sinf(tank->groundAngle) * 0.5f;
                tank->y = surfY - TANK_HEIGHT / 2.0f;
            } else {
                tank->y = surfY - TANK_HEIGHT / 2.0f;
            }
        }
    }
}

static float footprint_top(float x)
{
    float top = 1e9f;
    for (int k = -TANK_WIDTH / 2; k <= TANK_WIDTH / 2; k += 2) {
        float h = terrain_get_height(clampf(x + (float)k, 0, (float)G.W - 1));
        if (h < top) top = h;
    }
    return top;
}

/* Drive the current human's tank one pixel. Uses fuel (opening a new can
 * when the last runs dry); refuses slopes too steep for the treads. */
bool game_drive(int dir)
{
    if (!game_human_turn() || (dir != 1 && dir != -1)) return false;
    int p = G.currentPlayer;
    Tank *t = &G.tanks[p];
    if (t->falling) return false;
    if (t->fuel <= 0) {
        if (G.ammo[p][W_FUEL] <= 0) return false;
        G.ammo[p][W_FUEL]--;
        t->fuel = FUEL_PER_CAN + FUEL_PER_CAN * G.upgrades[p][UPG_TREADS] / 2;
    }
    float nx = t->x + (float)dir;
    if (nx < TANK_WIDTH / 2.0f || nx > G.W - TANK_WIDTH / 2.0f) return false;
    /* the treads span the tank, so judge the slope by the highest ground
     * under the whole footprint, not the pixel-rough surface */
    float climb = footprint_top(t->x) - footprint_top(nx);
    float maxClimb = 4.0f + 2.0f * (float)G.upgrades[p][UPG_TREADS];
    if (climb > maxClimb) return false;
    t->x = nx;
    if (terrain_get_height(nx) - (t->y + TANK_HEIGHT / 2.0f) < TANK_HEIGHT)
        t->y = terrain_get_height(nx) - TANK_HEIGHT / 2.0f;
    else t->falling = true;
    t->fuel--;
    t->driveAnim += (float)dir;
    if (fx_enabled() && fxrandf() < 0.3f)
        push_particle(t->x - dir * 12, t->y + 5, -dir * 0.5f, -0.4f, 1, 0.04f, 0x8a7a60, 2.5f, P_DUST);
    return true;
}

bool game_use_repair(void)
{
    if (G.gameState != GS_PLAYING) return false;
    int p = G.currentPlayer;
    Tank *t = &G.tanks[p];
    if (G.repairedThisTurn || G.ammo[p][W_REPAIR] <= 0 || t->hp >= t->maxHp) return false;
    G.ammo[p][W_REPAIR]--;
    G.repairedThisTurn = true;
    int gain = REPAIR_HP;
    if (t->hp + gain > t->maxHp) gain = t->maxHp - t->hp;
    t->hp += gain;
    t->maxPower = fminf(100, t->maxPower + gain / 4.0f);
    char msg[24];
    snprintf(msg, sizeof msg, "+%d HP", gain);
    add_damage_text(t->x, t->y - 40, msg, 0x22c55e);
    sound_play_at(SFX_REPAIR, 0.8f, 1, t->x);
    if (fx_enabled())
        for (int k = 0; k < 14; k++)
            push_particle(t->x + fxs() * 24, t->y + fxs() * 10, fxs() * 0.6f, -0.8f - fxrandf(),
                          1, 0.025f, 0x86efac, 1.5f + fxrandf() * 1.5f, P_SPARK);
    return true;
}

/* ---------- weapons / firing ---------- */
int game_player_ammo(int player, int w)
{
    if (w < 0 || w >= WEAPON_COUNT) return 0;
    if (WEAPONS[w].unlimited) return 999;
    return G.ammo[player][w];
}

void game_select_weapon(int w)
{
    if (!weapon_is_fireable(w)) return;
    if (WEAPONS[w].unlimited || game_player_ammo(G.currentPlayer, w) > 0) {
        G.currentWeapon = w;
        G.tanks[G.currentPlayer].selectedWeapon = w;
    }
}

static void muzzle_fx(float x, float y, float angleRad, uint32_t color)
{
    if (!fx_enabled()) return;
    for (int i = 0; i < 10; i++) {
        float a = angleRad + fxs() * 0.6f, s = 1 + fxrandf() * 3;
        push_particle(x, y, cosf(a) * s, -sinf(a) * s, 1, 0.08f + fxrandf() * 0.05f,
                      i < 4 ? 0xfff3c4 : color, 2 + fxrandf() * 2, P_FIRE);
    }
    for (int i = 0; i < 5; i++)
        push_particle(x, y, fxs(), -0.5f - fxrandf() * 0.5f, 1, 0.02f, 0x777777, 4 + fxrandf() * 4, P_SMOKE);
}

static void push_beam(float x0, float y0, float x1, float y1, uint32_t color)
{
    for (int i = 0; i < MAX_BEAMS; i++)
        if (!G.beams[i].active) {
            G.beams[i] = (Beam){ true, x0, y0, x1, y1, 1, color };
            return;
        }
}

/* The Lance: an instant beam along the barrel. It cuts through up to 400 px
 * of ground and stops at the first tank, which takes the full blast. */
static void fire_lance(float x, float y, float angleRad)
{
    const Weapon *w = &WEAPONS[W_LANCE];
    float dx = cosf(angleRad), dy = -sinf(angleRad);
    float cx = x, cy = y;
    int cut = 0;
    bool hitTank = false;
    sound_play_at(SFX_BEAM, 0.9f, 1, x);
    for (int step = 0; step < 450; step++) {
        cx += dx * 2;
        cy += dy * 2;
        if (cx < 0 || cx >= G.W || cy < -50 || cy >= G.H) break;
        for (int ti = 0; ti < G.numPlayers; ti++) {
            Tank *t = &G.tanks[ti];
            if (t->hp <= 0 || ti == G.currentPlayer) continue;
            float ex = cx - t->x, ey = cy - (t->y - TANK_HEIGHT / 2.0f);
            if (ex * ex + ey * ey < 14 * 14) hitTank = true;
        }
        if (hitTank) break;
        if (terrain_is_ground(cx, cy)) {
            if ((step & 1) == 0) terrain_remove_radius(cx, cy, 5);
            if (++cut > 200) break;
        }
    }
    push_beam(x, y, cx, cy, w->color);
    if (fx_enabled())
        for (int i = 0; i < 30; i++) {
            float t = fxrandf();
            push_particle(x + (cx - x) * t, y + (cy - y) * t, fxs() * 1.5f, fxs() * 1.5f,
                          1, 0.04f, 0xffb3f0, 1.5f, P_SPARK);
        }
    G.firstImpactX = cx;
    G.firstImpactY = cy;
    G.firstImpactSet = true;
    create_explosion(cx, cy, w->blastRadius, w->damage, W_LANCE);
}

void game_fire(void)
{
    if (G.gameState != GS_PLAYING) return;
    if (!WEAPONS[G.currentWeapon].unlimited &&
        game_player_ammo(G.currentPlayer, G.currentWeapon) <= 0) {
        game_select_weapon(W_NORMAL);
        return;
    }

    Tank *tank = &G.tanks[G.currentPlayer];
    const Weapon *weapon = &WEAPONS[G.currentWeapon];

    if (!weapon->unlimited && G.ammo[G.currentPlayer][G.currentWeapon] > 0)
        G.ammo[G.currentPlayer][G.currentWeapon]--;

    G.gameState = GS_ANIMATING;
    G.showWeaponPicker = false;
    G.shotHit = false;
    G.firstImpactSet = false;
    G.shotsFired[G.currentPlayer] += G.currentWeapon != W_TRACER;

    float angleRad = tank->angle * (float)M_PI / 180;
    float firePower = tank->power;
    float vx = cosf(angleRad) * firePower * 0.15f;
    float vy = -sinf(angleRad) * firePower * 0.15f;
    float barrelX = tank->x + cosf(angleRad) * BARREL_LENGTH;
    float barrelY = tank->y - TANK_HEIGHT / 2.0f - sinf(angleRad) * BARREL_LENGTH;

    G.hasLastShot = true;
    G.lastShotX = barrelX; G.lastShotY = barrelY;
    G.lastShotAngle = tank->angle; G.lastShotPower = firePower;
    G.lastShotColor = weapon->color;
    tank->recoil = 1;
    muzzle_fx(barrelX, barrelY, angleRad, weapon->color);
    if (G.currentWeapon == W_TRACER) G.traceN = 0;

    if (G.currentWeapon == W_LANCE) {
        fire_lance(barrelX, barrelY, angleRad);
        return;
    }

    sound_play_at(SFX_FIRE, 0.85f, 0.85f + 0.3f * firePower / 100, tank->x);

    if (G.currentWeapon == W_TRIPLE) {
        for (int i = -1; i <= 1; i++) {
            Projectile *p = push_projectile();
            if (!p) break;
            p->x = barrelX; p->y = barrelY;
            p->vx = vx + i * weapon->spread * 0.05f; p->vy = vy;
            p->weapon = G.currentWeapon;
            p->radius = weapon->blastRadius;
        }
    } else {
        Projectile *p = push_projectile();
        if (p) {
            p->x = barrelX; p->y = barrelY;
            p->vx = vx; p->vy = vy;
            p->weapon = G.currentWeapon;
            p->radius = weapon->blastRadius;
        }
    }
}

/* ---------- weather ---------- */
static void change_wind(void)
{
    float maxWind = WIND_MAX;
    switch (G.windSetting) {
    case SET_NONE:   G.wind = 0; return;
    case SET_LIGHT:  maxWind = 5; break;
    case SET_MEDIUM: maxWind = 10; break;
    case SET_STRONG: maxWind = 20; break;
    default: break;
    }
    G.wind = (frandf() - 0.5f) * 2 * maxWind;
    if (BIOMES[G.terrainType].windless) G.wind = 0;
}

static void change_precip(void)
{
    if (!G.precipMaterial) { G.precipRate = 0; G.precipBudget = 0; return; }
    float max; int budget;
    switch (G.precipSetting) {
    case SET_NONE:   max = 0;       budget = 0;    break;
    case SET_LIGHT:  max = 0.0015f; budget = 1500; break;
    case SET_MEDIUM: max = 0.004f;  budget = 4000; break;
    case SET_STRONG: max = 0.009f;  budget = 8000; break;
    default:         max = 0.006f;  budget = 5000; break;
    }
    G.precipRate = max <= 0 ? 0 : frandf() * max;
    G.precipBudget = budget;
}

/* Lightning picks a spot near a living tank (storms favour the exposed)
 * and strikes there a moment after the turn begins. */
static void queue_lightning(void)
{
    int alive[MAX_PLAYERS], n = 0;
    for (int i = 0; i < G.numPlayers; i++) if (G.tanks[i].hp > 0) alive[n++] = i;
    if (!n) return;
    const Tank *t = &G.tanks[alive[rand() % n]];
    G.strikeX = clampf(t->x + (frandf() - 0.5f) * 160, 10, (float)G.W - 10);
    G.pendingStrike = 900;
    G.lightFlash = fmaxf(G.lightFlash, 0.25f);
}

static void lightning_strike(void)
{
    float x = G.strikeX, y = terrain_get_height(x);
    for (int i = 0; i < MAX_BOLTS; i++)
        if (!G.bolts[i].active) {
            G.bolts[i] = (Bolt){ true, x, y, 1, (uint32_t)(fxrandf() * 4294967040.0f) };
            break;
        }
    G.lightFlash = 1;
    sound_play_at(SFX_THUNDER, 1, 1, x);
    int keep = G.currentPlayer;
    G.currentPlayer = -1;                    /* nobody's kill */
    create_explosion(x, y, 26, 25, W_MISSILE);
    G.currentPlayer = keep;
    game_feed("Lightning strike!", 0xfacc15);
}

/* ---------- turn flow ---------- */
static int alive_count(int *lastAlive)
{
    int n = 0;
    for (int i = 0; i < G.numPlayers; i++)
        if (G.tanks[i].hp > 0) { n++; if (lastAlive) *lastAlive = i; }
    return n;
}

/* Match over. With no human at the table the next match starts by itself
 * after AUTOPLAY_MS, so a watched game keeps playing; any key stops that. */
static void enter_gameover(void)
{
    G.gameState = GS_GAMEOVER;
    G.pendingAIStart = G.pendingAIFire = G.pendingNextTurn = 0;
    G.pendingStrike = 0;
    G.gameoverCursor = GAMEOVER_NEXT;
    G.showWeaponPicker = false;
    bool human = game_any_human();
    G.seriesOver = G.mode == MODE_CAMPAIGN ||
                   (G.mode == MODE_SKIRMISH && G.seriesLength > 0 && G.matchNumber >= G.seriesLength);
    G.autoplayTimer = human || (G.seriesOver && G.mode != MODE_DEMO) ? 0 : AUTOPLAY_MS;
    if (G.mode == MODE_CAMPAIGN) campaign_battle_over();
    if (game_on_match_over) game_on_match_over();
}

static void announce_turn(void)
{
    const Tank *t = &G.tanks[G.currentPlayer];
    char text[64];
    if (!t->isAI && !strcmp(t->name, "You")) snprintf(text, sizeof text, "YOUR TURN");
    else if (!t->isAI) snprintf(text, sizeof text, "%s, YOUR TURN", t->name);
    else snprintf(text, sizeof text, "%s", t->name);
    game_set_banner(text, t->color, 1300);
    if (!t->isAI) sound_play(SFX_TURN, 0.5f, 1);
}

static void next_turn(void)
{
    int lastAlive = -1;
    if (alive_count(&lastAlive) <= 1) {
        G.lastWinnerId = lastAlive;
        if (lastAlive >= 0) G.matchWins[lastAlive]++;
        sound_play(lastAlive >= 0 && !G.tanks[lastAlive].isAI ? SFX_WIN
                   : game_any_human() ? SFX_LOSE : SFX_WIN, 0.9f, 1);
        enter_gameover();
        return;
    }

    /* Stalemate breaker: if no tank has taken damage for 60 consecutive
     * turns (both sides dug in / out of useful ammo), end the match in
     * favour of the healthiest tank rather than looping forever. */
    int totalHp = 0;
    for (int i = 0; i < G.numPlayers; i++) totalHp += G.tanks[i].hp;
    if (totalHp < G.lastTotalHp) G.staleTurns = 0;
    else G.staleTurns++;
    G.lastTotalHp = totalHp;
    if (G.staleTurns > 60) {
        int best = -1;
        for (int i = 0; i < G.numPlayers; i++)
            if (G.tanks[i].hp > 0 && (best < 0 || G.tanks[i].hp > G.tanks[best].hp))
                best = i;
        G.lastWinnerId = best;
        if (best >= 0) {
            G.matchWins[best]++;
            add_damage_text(G.tanks[best].x, G.tanks[best].y - 60,
                            "STALEMATE!", 0xf59e0b);
        }
        sound_play(SFX_WIN, 0.9f, 1);
        enter_gameover();
        return;
    }

    do {
        G.currentPlayer = (G.currentPlayer + 1) % G.numPlayers;
    } while (G.tanks[G.currentPlayer].hp <= 0);

    if (G.currentPlayer == 0) {
        G.roundCount++;
        change_wind();
        change_precip();
    }

    G.gameState = GS_PLAYING;
    G.repairedThisTurn = false;

    Tank *tank = &G.tanks[G.currentPlayer];
    int restored = tank->selectedWeapon;
    if (!weapon_is_fireable(restored) ||
        (!WEAPONS[restored].unlimited && game_player_ammo(G.currentPlayer, restored) <= 0))
        restored = W_NORMAL;
    G.currentWeapon = restored;
    tank->selectedWeapon = restored;

    /* auto-deploy raft when submerged */
    if (G.ammo[tank->id][W_RAFT] > 0) {
        float waterTop = terrain_get_water_top(tank->x);
        float solidTop = terrain_get_height(tank->x);
        if (waterTop >= 0 && (solidTop - waterTop) >= TANK_HEIGHT) {
            if (terrain_place_raft(tank->x, TANK_WIDTH * 1.5f)) {
                G.ammo[tank->id][W_RAFT]--;
                add_damage_text(tank->x, tank->y - 60, "RAFT DEPLOYED", 0x88ddff);
                sound_play_at(SFX_SPLASH, 0.6f, 0.8f, tank->x);
                tank->falling = true;
            }
        }
    }

    if (!tank->isAI) {
        if (tank->x < G.W / 2.0f && tank->angle > 120) tank->angle = 120;
        else if (tank->x > G.W / 2.0f && tank->angle < 60) tank->angle = 60;
    }

    if (G.storm && --G.lightningTurn <= 0) {
        G.lightningTurn = 2 + rand() % 3;
        queue_lightning();
    }

    announce_turn();
    G.pendingAIStart = tank->isAI ? ai_think_ms() : 0;
}

/* ---------- projectiles ---------- */
static void record_impact(float x, float y)
{
    if (G.firstImpactSet) return;
    G.firstImpactSet = true;
    G.firstImpactX = x;
    G.firstImpactY = y;
}

/* What a shell does when it goes off (or lands, for the special ones). */
static void detonate(Projectile *p, float x, float y)
{
    const Weapon *weapon = &WEAPONS[p->weapon];
    record_impact(x, y);
    p->active = false;
    switch (p->weapon) {
    case W_TRACER:
        for (int i = 0; i < MAX_MARKERS; i++)
            if (!G.markers[i].active) {
                G.markers[i] = (ImpactMarker){ true, x, y, 14, 6 };
                break;
            }
        sound_play_at(SFX_BOUNCE, 0.4f, 0.6f, x);
        return;
    case W_WARP: {
        Tank *t = &G.tanks[p->owner];
        if (t->hp <= 0) return;
        if (fx_enabled())
            for (int i = 0; i < 40; i++) {
                float a = fxrandf() * 6.283f, s = 1 + fxrandf() * 3;
                push_particle(t->x, t->y - 6, cosf(a) * s, sinf(a) * s, 1, 0.03f, 0xc4b5fd, 2, P_SPARK);
                push_particle(x, y - 6, cosf(a) * s * 0.5f, sinf(a) * s * 0.5f, 1, 0.025f, 0xa78bfa, 2, P_SPARK);
            }
        t->x = clampf(x, TANK_WIDTH / 2.0f, G.W - TANK_WIDTH / 2.0f);
        t->y = fminf(y, terrain_get_height(t->x)) - TANK_HEIGHT / 2.0f - 2;
        t->vx = t->vy = 0;
        t->falling = true;
        t->onGround = false;
        sound_play_at(SFX_WARP, 0.9f, 1, x);
        return;
    }
    case W_CLUSTER:
        create_explosion(x, y, p->radius, weapon->damage, p->weapon);
        sound_play_at(SFX_POP, 0.7f, 1, x);
        for (int i = 0; i < 6; i++) {
            Projectile *b = push_projectile();
            if (!b) break;
            b->owner = p->owner;
            b->x = x;
            b->y = y - 6;
            b->vx = (float)(i - 2.5f) * 1.1f + (frandf() - 0.5f) * 0.6f;
            b->vy = -3.5f - frandf() * 2.5f;
            b->weapon = W_BOMBLET;
            b->radius = WEAPONS[W_BOMBLET].blastRadius;
            b->age = 30;
        }
        return;
    case W_SKYSTRIKE:
        if (!p->mirvSplit) {
            /* the flare: a puff, then the bombs start falling */
            for (int i = 0; i < MAX_MARKERS; i++)
                if (!G.markers[i].active) {
                    G.markers[i] = (ImpactMarker){ true, x, y, 40, 3 };
                    break;
                }
            sound_play_at(SFX_WHISTLE, 0.8f, 1, x);
            for (int i = 0; i < 5; i++) {
                Projectile *b = push_projectile();
                if (!b) break;
                b->owner = p->owner;
                b->x = clampf(x + (float)(i - 2) * 32 - G.wind * 3, 2, (float)G.W - 3);
                b->y = -30;
                b->vx = G.wind * 0.05f;
                b->vy = 3;
                b->weapon = W_SKYSTRIKE;
                b->mirvSplit = true;
                b->radius = weapon->blastRadius;
                b->delay = 36 + (float)i * 9;
                b->age = 30;
            }
            return;
        }
        break;
    case W_TREMOR: {
        create_explosion(x, y, 26, weapon->damage, p->weapon);
        int cracked = terrain_quake(x, y, weapon->blastRadius);
        sound_play_at(SFX_QUAKE, 1, 1, x);
        G.cameraShake = fminf(G.cameraShake + (G.settings.shake || G.headless ? 14 : 4), 18);
        for (int ti = 0; ti < G.numPlayers; ti++) {
            Tank *t = &G.tanks[ti];
            if (t->hp <= 0) continue;
            float d = fabsf(t->x - x);
            if (d < weapon->blastRadius) {
                int dmg = (int)(12 * (1 - d / weapon->blastRadius) * G.damageMultiplier *
                                game_damage_taken_scale(ti));
                if (dmg > 0 && t->shield <= 0) hurt_tank(t, dmg, G.currentPlayer, 0xc08552);
                t->falling = true;
            }
        }
        if (fx_enabled() && cracked)
            for (int i = 0; i < 40; i++) {
                float gx = x + fxs() * weapon->blastRadius * 2;
                push_particle(gx, terrain_get_height(gx), fxs() * 1.5f, -fxrandf() * 2,
                              1, 0.015f, 0x8a7a60, 3 + fxrandf() * 4, P_DUST);
            }
        check_tanks_falling();
        return;
    }
    default:
        break;
    }
    create_explosion(x, y, p->radius, weapon->damage, p->weapon);
}

static void steer_seeker(Projectile *p)
{
    if (p->vy <= 0 && !p->homing) return;
    int best = -1;
    float bestD = 1e9f;
    for (int i = 0; i < G.numPlayers; i++) {
        const Tank *t = &G.tanks[i];
        if (t->hp <= 0 || i == p->owner) continue;
        float dx = t->x - p->x, dy = (t->y - 6) - p->y, d = dx * dx + dy * dy;
        if (d < bestD) { bestD = d; best = i; }
    }
    if (best < 0) return;
    p->homing = true;
    const Tank *t = &G.tanks[best];
    float want = atan2f((t->y - 6) - p->y, t->x - p->x);
    float have = atan2f(p->vy, p->vx);
    float diff = want - have;
    while (diff > 3.14159f) diff -= 6.28318f;
    while (diff < -3.14159f) diff += 6.28318f;
    float turn = clampf(diff, -0.045f, 0.045f);
    float speed = sqrtf(p->vx * p->vx + p->vy * p->vy);
    if (speed < 4) speed = 4;
    if (speed > 9) speed = 9;
    have += turn;
    p->vx = cosf(have) * speed;
    p->vy = sinf(have) * speed;
}

static void update_projectiles(void)
{
    float g = G.gravity > 0 ? G.gravity : GRAVITY;
    for (int pi = 0; pi < MAX_PROJECTILES; pi++) {
        Projectile *p = &G.projectiles[pi];
        if (!p->active) continue;
        const Weapon *weapon = &WEAPONS[p->weapon];

        if (p->delay > 0) { p->delay -= 1; continue; }

        if (!p->rolling) {
            if (p->weapon == W_SEEKER) steer_seeker(p);
            if (!p->homing) {
                p->vy += g;
                p->vx += G.wind * 0.01f;
            }
            if (terrain_is_liquid(p->x, p->y)) {
                if (!p->inLiquid) {
                    p->inLiquid = true;
                    sound_play_at(SFX_SPLASH, 0.65f, 1, p->x);
                    if (fx_enabled())
                        for (int s = 0; s < 10; s++)
                            push_particle(p->x, p->y, fxs() * 3, -fxrandf() * 2 - 1, 0.7f, 0.05f,
                                          terrain_material(p->x, p->y) == M_LAVA ? 0xff9a3c : 0x88bbee,
                                          1.5f + fxrandf() * 1.5f, P_SPARK);
                }
                p->vx *= 0.82f;
                p->vy = p->vy * 0.82f + 0.05f;
            } else {
                p->inLiquid = false;
            }
            p->x += p->vx;
            p->y += p->vy;
        }
        p->age++;

        if (fx_enabled() && fxrandf() < 0.6f)
            push_particle(p->x, p->y, fxs() * 0.5f, fxs() * 0.5f, 0.5f, 0.05f,
                          weapon->color, 1 + fxrandf() * 2, P_TRAIL);
        if (p->weapon == W_TRACER && G.traceN < 240 && (p->age & 1))
            { G.traceX[G.traceN] = p->x; G.traceY[G.traceN] = p->y; G.traceN++; }

        /* bouncy */
        if (p->weapon == W_BOUNCY && p->bounces < weapon->bounces) {
            if (terrain_is_ground(p->x, p->y + 3)) {
                p->vy = -p->vy * 0.6f;
                p->vx *= 0.8f;
                p->y -= 5;
                p->bounces++;
                sound_play_at(SFX_BOUNCE, 0.7f, 1 + p->bounces * 0.08f, p->x);
                if (fx_enabled())
                    for (int j = 0; j < 5; j++)
                        push_particle(p->x, p->y, fxs() * 4, -fxrandf() * 3, 0.5f, 0.05f, 0xff88ff, 2, P_SPARK);
                continue;
            }
        }

        /* roller */
        if (p->weapon == W_ROLLER) {
            if (!p->rolling) {
                if (terrain_is_ground(p->x, p->y + 3)) {
                    p->rolling = true;
                    p->rvx = clampf(p->vx, -4, 4);
                    if (p->rvx == 0) p->rvx = frandf() < 0.5f ? -0.5f : 0.5f;
                    p->vy = 0;
                    p->y = terrain_get_height(p->x) - 3;
                }
            } else {
                if (terrain_is_liquid(p->x, p->y + 4)) {
                    detonate(p, p->x, p->y);
                    continue;
                }
                float slope = terrain_get_slope(p->x);
                p->rvx = (p->rvx + sinf(slope) * 0.3f) * 0.985f;
                float prevY = p->y;
                p->x += p->rvx;
                float gh = terrain_get_height(p->x);
                if (gh < prevY - 12) {         /* wall too steep - rebound */
                    p->x -= p->rvx;
                    p->rvx = -p->rvx * 0.5f;
                }
                p->y = terrain_get_height(p->x) - 3;
                if (p->x < 2) { p->x = 2; p->rvx = fabsf(p->rvx) * 0.8f; }
                if (p->x > G.W - 2) { p->x = G.W - 2; p->rvx = -fabsf(p->rvx) * 0.8f; }
                p->stall = fabsf(p->rvx) < 0.3f ? p->stall + 1 : 0;
                if (p->stall > 25 || p->age > 600) {
                    detonate(p, p->x, p->y);
                    continue;
                }
            }
        }

        /* MIRV split at apex */
        if (p->weapon == W_MIRV && !p->mirvSplit && p->vy > 0) {
            p->mirvSplit = true;
            sound_play_at(SFX_MIRV, 0.7f, 1, p->x);
            for (int j = -1; j <= 1; j++) {
                Projectile *np = push_projectile();
                if (!np) break;
                np->owner = p->owner;
                np->x = p->x; np->y = p->y;
                np->vx = p->vx + j * 2; np->vy = p->vy * 0.8f;
                np->weapon = W_NORMAL;
                np->radius = WEAPONS[W_NORMAL].blastRadius;
                np->age = p->age;
            }
            p->active = false;
            continue;
        }

        /* drill: tunnels */
        if (p->weapon == W_DRILL && terrain_is_ground(p->x, p->y)) {
            terrain_remove_radius(p->x, p->y, 8);
            p->drillDepth++;
            if (p->drillDepth == 1) sound_play_at(SFX_DRILL, 0.7f, 1, p->x);
            if (fx_enabled() && fxrandf() < 0.5f)
                push_particle(p->x, p->y, fxs() * 3, -fxrandf() * 3, 1, 0.05f, 0x9a8a70, 2, P_DUST);
            if (p->drillDepth > weapon->drillDepth) detonate(p, p->x, p->y);
            continue;
        }
        /* digger: wider, shorter */
        if (p->weapon == W_DIGGER && terrain_is_ground(p->x, p->y)) {
            terrain_remove_radius(p->x, p->y, 14);
            p->digDepth++;
            if (p->digDepth == 1) sound_play_at(SFX_DRILL, 0.7f, 0.72f, p->x);
            if (p->digDepth > 15) detonate(p, p->x, p->y);
            continue;
        }

        /* side-wall bounce */
        if (!p->rolling && G.wallBounce && (p->x < 0 || p->x >= G.W)) {
            p->vx = -p->vx * 0.8f;
            p->x = p->x < 0 ? 0 : G.W - 1;
            /* a shell the wind keeps pressing into the wall rings once */
            if (fabsf(p->vx) > 0.5f) sound_play_at(SFX_BOUNCE, 0.45f, 0.8f, p->x);
            /* and falls on through the floor and ground checks below */
        }
        /* nothing flies for ever: a minute of flight is a dud */
        if (p->age > 3600) { p->active = false; continue; }

        /* out of bounds */
        int px = (int)p->x, py = (int)p->y;
        if (px < 0 || px >= G.W || py > G.H || py < -100) {
            float ey = py < G.H - 5 ? p->y : G.H - 5;
            if (py > G.H) ey = G.H - 5;
            detonate(p, p->x, ey);
            continue;
        }
        /* terrain hit */
        if (py >= 0 && py < G.H && p->weapon != W_ROLLER) {
            if (terrain_is_ground(p->x, p->y)) {
                detonate(p, p->x, p->y);
                continue;
            }
        }
        /* tank hit */
        for (int ti = 0; ti < G.numPlayers; ti++) {
            Tank *tank = &G.tanks[ti];
            if (tank->hp <= 0) continue;
            if (tank->id == G.currentPlayer && p->age < 20) continue;
            float dx = p->x - tank->x;
            float dy = p->y - (tank->y - TANK_HEIGHT / 2.0f);
            if (sqrtf(dx * dx + dy * dy) < TANK_WIDTH / 2.0f) {
                detonate(p, p->x, p->y);
                break;
            }
        }
    }

    if (live_projectiles() == 0 && live_flames() == 0 && G.gameState == GS_ANIMATING) {
        G.gameState = GS_TURN_ENDING;
        G.pendingNextTurn = G.settings.fastAI && G.tanks[G.currentPlayer].isAI ? 600 : 1000;
        int me = G.currentPlayer;
        if (G.shotHit) G.shotsHit[me]++;
        /* the AI remembers where this shot landed relative to its target */
        if (G.firstImpactSet && G.shotTarget >= 0 && G.shotTarget < G.numPlayers &&
            me >= 0 && me < G.numPlayers) {
            G.aiMissX[me][G.shotTarget] = G.firstImpactX - G.tanks[G.shotTarget].x;
            G.aiMissY[me][G.shotTarget] = G.firstImpactY - G.tanks[G.shotTarget].y;
            G.aiMissValid[me][G.shotTarget] = true;
        }
    }
}

/* ---------- flames ---------- */
static void update_flames(void)
{
    float g = G.gravity > 0 ? G.gravity : GRAVITY;
    for (int i = 0; i < MAX_FLAMES; i++) {
        Flame *f = &G.flames[i];
        if (!f->active) continue;
        f->life -= 0.016f;
        if (f->life <= 0) { f->active = false; continue; }
        if (!f->settled) {
            f->vy += g * 0.6f;
            f->x += f->vx;
            f->y += f->vy;
            if (f->y > G.H || f->x < 0 || f->x >= G.W) { f->active = false; continue; }
            float gh = terrain_get_height(f->x);
            if (f->y >= gh - 2) { f->y = gh - 2; f->settled = true; }
        } else {
            float slope = terrain_get_slope(f->x);
            f->x += sinf(slope) * 1.1f;
            if (f->x < 0 || f->x >= G.W) { f->active = false; continue; }
            f->y = terrain_get_height(f->x) - 2;
        }
        if (terrain_is_liquid(f->x, f->y + 1) && terrain_material(f->x, f->y + 1) != M_LAVA) {
            if (fx_enabled())
                push_particle(f->x, f->y, fxs() * 0.4f, -1.5f, 0.8f, 0.02f, 0xdfeef8, 4, P_STEAM);
            f->active = false;
            continue;
        }
        if (fx_enabled() && fxrandf() < 0.4f)
            push_particle(f->x + fxs() * 6, f->y, fxs() * 0.6f + G.wind * 0.02f,
                          -0.5f - fxrandf() * 1.2f, 0.6f, 0.04f,
                          FIRE_COLORS[(int)(fxrandf() * 3) % 3], 2 + fxrandf() * 3, P_FIRE);
    }

    if (live_flames() > 0 && (G.frameCount % 20) == 0) {
        for (int ti = 0; ti < G.numPlayers; ti++) {
            Tank *tank = &G.tanks[ti];
            if (tank->hp <= 0 || tank->shield > 0) continue;
            int near = 0;
            for (int i = 0; i < MAX_FLAMES; i++) {
                Flame *f = &G.flames[i];
                if (f->active && fabsf(f->x - tank->x) < 20 &&
                    fabsf(f->y - tank->y) < 24)
                    near++;
            }
            if (!near) continue;
            int burn = near < 4 ? near : 4;
            hurt_tank(tank, burn, G.currentPlayer, 0xffa502);
        }
    }
}

/* ---------- lightweight effect updates (cosmetic) ---------- */
static void update_effects(void)
{
    float g = G.gravity > 0 ? G.gravity : GRAVITY;
    for (int i = 0; i < MAX_PARTICLES; i++) {
        Particle *p = &G.particles[i];
        if (!p->active) continue;
        p->x += p->vx;
        p->y += p->vy;
        switch (p->type) {
        case P_FIRE: p->vy -= 0.05f; p->vx *= 0.98f; break;
        case P_SMOKE: p->vy -= 0.02f; p->vy *= 0.985f; p->vx = p->vx * 0.97f + G.wind * 0.004f;
                      p->size *= 1.012f; break;
        case P_STEAM: p->vy -= 0.02f; p->vx += G.wind * 0.004f; p->size *= 1.01f; break;
        case P_SPARK: p->vy += g; break;
        case P_EMBER: p->vy += g * 0.5f; p->vx = p->vx * 0.99f + G.wind * 0.002f; break;
        case P_DUST: p->vx *= 0.94f; p->vy -= 0.01f; p->size *= 1.01f; break;
        case P_SNOWFLAKE: p->vy += g * 0.2f; p->vx *= 0.96f; break;
        default: break;
        }
        p->life -= p->decay;
        if (p->life <= 0) p->active = false;
    }
    for (int i = 0; i < MAX_DEBRIS; i++) {
        Debris *d = &G.debris[i];
        if (!d->active) continue;
        d->vy += g;
        d->vx *= 0.99f;
        d->x += d->vx;
        d->y += d->vy;
        d->rot += d->rotSpeed;
        d->life -= 0.01f;
        if (terrain_is_ground(d->x, d->y)) {           /* chunks skid and settle */
            d->y -= d->vy;
            d->vy *= -0.3f;
            d->vx *= 0.6f;
            d->life -= 0.03f;
        }
        if (d->life <= 0 || d->y > G.H) d->active = false;
    }
    for (int i = 0; i < MAX_SHOCKWAVES; i++) {
        Shockwave *s = &G.shockwaves[i];
        if (!s->active) continue;
        s->radius += 5;
        s->alpha -= 0.05f;
        if (s->alpha <= 0) s->active = false;
    }
    for (int i = 0; i < MAX_MARKERS; i++) {
        ImpactMarker *m = &G.markers[i];
        if (!m->active) continue;
        m->life -= 0.016f;
        if (m->life <= 0) m->active = false;
    }
    for (int i = 0; i < MAX_DAMAGE_NUMS; i++) {
        DamageNumber *d = &G.damageNums[i];
        if (!d->active) continue;
        d->y += d->vy;
        d->vy *= 0.96f;
        d->life -= 0.016f;
        if (d->life <= 0) d->active = false;
    }
    for (int i = 0; i < MAX_BLASTS; i++) {
        Blast *b = &G.blasts[i];
        if (!b->active) continue;
        b->age += 1.0f / 60;
        if (b->age >= b->life) b->active = false;
    }
    for (int i = 0; i < MAX_BEAMS; i++) {
        Beam *b = &G.beams[i];
        if (b->active && (b->life -= 0.03f) <= 0) b->active = false;
    }
    for (int i = 0; i < MAX_BOLTS; i++) {
        Bolt *b = &G.bolts[i];
        if (b->active && (b->life -= 0.035f) <= 0) b->active = false;
    }
    for (int i = 0; i < MAX_FEED; i++) if (G.feed[i].life > 0) G.feed[i].life -= 1.0f / 60;
    if (G.bannerTime > 0) G.bannerTime -= TICK_MS;
    G.lightFlash = G.lightFlash > 0.01f ? G.lightFlash * 0.9f : 0;

    /* steam where lava met water */
    float rx[8], ry[8];
    int n = terrain_take_reactions(rx, ry, 8);
    for (int i = 0; i < n; i++) {
        steam_puffs(rx[i], ry[i], 3, 4);
        if (i == 0) sound_play_at(SFX_HISS, 0.35f, 1, rx[i]);
    }
    /* lava glows and spits */
    if (fx_enabled() && G.terrainType == TERRAIN_VOLCANIC && (G.frameCount % 6) == 0) {
        float x = fxrandf() * (float)G.W;
        float wt = terrain_get_water_top(x);
        if (wt >= 0 && terrain_material(x, wt) == M_LAVA)
            push_particle(x, wt - 1, fxs() * 0.8f, -1 - fxrandf() * 2, 1, 0.02f, 0xffb347, 1.5f, P_EMBER);
    }
    /* wounded tanks smoke */
    if (fx_enabled() && (G.frameCount % 5) == 0)
        for (int i = 0; i < G.numPlayers; i++) {
            const Tank *t = &G.tanks[i];
            if (t->hp > 0 && t->hp < 40)
                push_particle(t->x + fxs() * 8, t->y - 10, fxs() * 0.3f + G.wind * 0.02f, -0.6f,
                              1, 0.012f, t->hp < 20 ? 0x333333 : 0x666666, 3 + fxrandf() * 3, P_SMOKE);
        }
}

/* ---------- prediction (AI and aim guide) ---------- */
bool game_predict_landing(float lx, float ly, float angleDeg, float power,
                          bool stopAtTanks, int shooter, float *outX, float *outY)
{
    float g = G.gravity > 0 ? G.gravity : GRAVITY;
    float aRad = angleDeg * (float)M_PI / 180;
    float vx = cosf(aRad) * power * 0.15f;
    float vy = -sinf(aRad) * power * 0.15f;
    float sx = lx, sy = ly;
    for (int step = 0; step < 600; step++) {
        vy += g;
        vx += G.wind * 0.01f;
        sx += vx;
        sy += vy;
        if (G.wallBounce && (sx < 0 || sx >= G.W)) { vx = -vx * 0.8f; sx = sx < 0 ? 0 : G.W - 1; }
        if (sx < 0 || sx > G.W || sy > G.H) return false;
        if (terrain_is_ground(sx, sy)) { *outX = sx; *outY = sy; return true; }
        if (stopAtTanks)
            for (int i = 0; i < G.numPlayers; i++) {
                const Tank *t = &G.tanks[i];
                if (t->hp <= 0 || (i == shooter && step < 20)) continue;
                float dx = sx - t->x, dy = sy - (t->y - TANK_HEIGHT / 2.0f);
                if (dx * dx + dy * dy < (TANK_WIDTH / 2.0f) * (TANK_WIDTH / 2.0f)) {
                    *outX = sx; *outY = sy;
                    return true;
                }
            }
    }
    return false;
}

/* ---------- store / economy ---------- */
int game_money_left(int player)
{
    int spent = 0;
    for (int w = 0; w < WEAPON_COUNT; w++) {
        if (WEAPONS[w].cost <= 0) continue;
        int added = G.purchases[player][w] - G.carry[player][w];
        if (added > 0) spent += added * WEAPONS[w].cost;
    }
    int left = G.wallets[player] - spent;
    return left > 0 ? left : 0;
}

bool game_store_buy(int player, int w)
{
    if (w < 0 || w >= WEAPON_COUNT || WEAPONS[w].hidden || WEAPONS[w].unlimited) return false;
    if (game_money_left(player) < WEAPONS[w].cost || G.purchases[player][w] >= 99) return false;
    G.purchases[player][w]++;
    return true;
}

bool game_store_refund(int player, int w)
{
    if (w < 0 || w >= WEAPON_COUNT || G.purchases[player][w] <= G.carry[player][w]) return false;
    G.purchases[player][w]--;
    return true;
}

int game_upgrade_cost(int player, int u)
{
    if (u < 0 || u >= UPG_COUNT) return -1;
    int lvl = G.upgrades[player][u];
    return lvl >= UPG_MAX_LEVEL ? -1 : UPGRADES[u].cost[lvl];
}

/* Upgrades are paid from the wallet at once (refundable while the shop is
 * open: see ui.c). */
bool game_buy_upgrade(int player, int u)
{
    int cost = game_upgrade_cost(player, u);
    if (cost < 0 || game_money_left(player) < cost) return false;
    G.upgrades[player][u]++;
    G.wallets[player] -= cost;
    G.upgSpent[player] += cost;
    return true;
}

/* which items appear in the store, in display order */
const int STORE_ORDER[] = { W_MISSILE, W_BIG, W_NUKE, W_TRIPLE, W_BOUNCY,
    W_ROLLER, W_DRILL, W_DIGGER, W_NAPALM, W_DIRT, W_MIRV,
    W_CLUSTER, W_SEEKER, W_LANCE, W_TREMOR, W_SKYSTRIKE, W_FROST, W_WARP,
    W_RAFT, W_PARACHUTE, W_SHIELD, W_FUEL, W_REPAIR };
const int STORE_ITEMS = (int)(sizeof STORE_ORDER / sizeof STORE_ORDER[0]);

static int roll_biome(void)
{
    if (G.terrainSetting > 0 && G.terrainSetting <= BIOME_COUNT) return G.terrainSetting - 1;
    int pool = G.randomBiomes > 0 && G.randomBiomes <= BIOME_COUNT ? G.randomBiomes : CLASSIC_BIOMES;
    return rand() % pool;
}

static bool terrain_roll_and_generate(void)
{
    if (G.W <= 0 || G.H <= 0 || G.W > TERRAIN_MAX_DIMENSION ||
        G.H > TERRAIN_MAX_DIMENSION) return false;
    float *surface = malloc(sizeof(float) * (size_t)G.W);
    if (!surface) return false;
    G.terrainType = roll_biome();
    float baseHeight = G.H * 0.65f;
    float phase = frandf() * 1000.0f;
    for (int x = 0; x < G.W; x++) {
        float y = baseHeight;
        y += sinf((x + phase) * 0.003f) * 80;
        y += sinf((x + phase) * 0.01f) * 30;
        y += sinf((x + phase) * 0.02f) * 15;
        y += sinf((x + phase) * 0.05f) * 5;
        y += (frandf() - 0.5f) * 10;
        surface[x] = clampf(y, G.H * 0.3f, (float)(G.H - 20));
    }
    if (G.terrainType == TERRAIN_CANYON) {
        /* mesas: flatten the hills into terraces with steep walls. Smooth
         * first, or the per-column jitter straddling a step edge leaves a
         * comb of one-pixel spires. */
        float *smooth = malloc(sizeof(float) * G.W);
        if (smooth) {
            for (int x = 0; x < G.W; x++) {
                float sum = 0;
                int n = 0;
                for (int k = -8; k <= 8; k++)
                    if (x + k >= 0 && x + k < G.W) { sum += surface[x + k]; n++; }
                smooth[x] = sum / (float)n;
            }
            free(surface);
            surface = smooth;
        }
        for (int x = 0; x < G.W; x++) {
            float step = 44.0f;
            float y = surface[x];
            float q = floorf(y / step) * step;
            float frac = (y - q) / step;
            float s = frac < 0.8f ? 0 : (frac - 0.8f) / 0.2f;
            surface[x] = clampf(q + s * step, G.H * 0.28f, (float)(G.H - 20));
        }
    } else if (G.terrainType == TERRAIN_LUNAR) {
        /* craters: bowls with raised rims */
        int craters = 3 + (int)(frandf() * 4);
        for (int c = 0; c < craters; c++) {
            float cx = frandf() * G.W, r = 30 + frandf() * 70;
            for (int x = (int)(cx - r * 1.4f); x <= (int)(cx + r * 1.4f); x++) {
                if (x < 0 || x >= G.W) continue;
                float d = fabsf(x - cx) / r;
                if (d < 1) surface[x] += (1 - d * d) * r * 0.45f;
                else surface[x] -= (1.4f - d) / 0.4f * r * 0.08f;
                surface[x] = clampf(surface[x], G.H * 0.3f, (float)(G.H - 20));
            }
        }
    } else if (G.terrainType == TERRAIN_VOLCANIC) {
        /* a central cone */
        float cx = G.W * (0.35f + frandf() * 0.3f), r = G.W * 0.18f;
        for (int x = 0; x < G.W; x++) {
            float d = fabsf(x - cx) / r;
            if (d < 1) surface[x] -= (1 - d) * 90;
            surface[x] = clampf(surface[x], G.H * 0.25f, (float)(G.H - 20));
        }
    }
    bool ready = terrain_generate(G.W, G.H, surface);
    free(surface);
    return ready;
}

static void apply_biome_rules(void)
{
    G.gravity = GRAVITY * BIOMES[G.terrainType].gravity;
    if (BIOMES[G.terrainType].windless) {
        G.wind = 0;
        G.precipMaterial = 0;
        G.precipRate = 0;
        G.precipBudget = 0;
    }
}

void game_launch(void)
{
    if (!terrain_roll_and_generate()) {
        game_reset_to_start();
        return;
    }

    /* lock wallets at post-shopping value; leftover carries forward */
    for (int i = 0; i < G.numPlayers; i++) {
        G.wallets[i] = game_money_left(i);
        G.upgSpent[i] = 0;
    }

    spawn_tanks();

    for (int i = 0; i < G.numPlayers; i++) {
        memcpy(G.ammo[i], G.purchases[i], sizeof G.ammo[i]);
        G.tanks[i].shield = G.ammo[i][W_SHIELD];
        G.earned[i] = G.kills[i] = G.damageDealt[i] = G.shotsFired[i] = G.shotsHit[i] = G.bestHit[i] = 0;
    }

    change_wind();
    change_precip();
    apply_biome_rules();
    G.storm = G.stormSetting == 1 || (G.stormSetting == 2 && (rand() % 3) == 0);
    if (BIOMES[G.terrainType].windless) G.storm = false;
    G.lightningTurn = 2 + (G.storm ? rand() % 3 : 0);
    G.pendingStrike = 0;
    G.currentPlayer = 0;
    G.roundCount = 0;
    G.currentWeapon = W_NORMAL;
    G.staleTurns = 0;
    G.lastTotalHp = G.numPlayers * MAX_HP;
    memset(G.aiMissValid, 0, sizeof G.aiMissValid);
    G.shotTarget = -1;
    G.repairedThisTurn = false;
    clear_effects();
    G.gameState = GS_PLAYING;
    G.pendingNextTurn = G.pendingAIFire = 0;
    G.pendingAIStart = G.tanks[0].isAI ? ai_think_ms() : 0;
    announce_turn();
    if (game_on_match_start) game_on_match_start();
}

void game_store_confirm(void)
{
    /* advance past current (human) shopper; batch AI buys; launch at end */
    G.storePlayer++;
    while (G.storePlayer < G.numPlayers) {
        if (G.tanks[G.storePlayer].isAI) {
            ai_buy_weapons(G.storePlayer);
            G.storePlayer++;
        } else {
            G.storeCursor = 0;
            G.storeTab = TAB_WEAPONS;
            return;   /* next human shops */
        }
    }
    game_launch();
}

void game_store_reset(void)
{
    int p = G.storePlayer;
    memcpy(G.purchases[p], G.carry[p], sizeof G.purchases[p]);
    for (int u = 0; u < UPG_COUNT; u++) G.upgrades[p][u] = G.upgBase[p][u];
    G.wallets[p] += G.upgSpent[p];
    G.upgSpent[p] = 0;
}

void game_open_store(void)
{
    G.gameState = GS_STORE;
    G.storePlayer = 0;
    G.storeCursor = 0;
    G.storeTab = TAB_WEAPONS;
    /* prime purchases with carry-over */
    for (int i = 0; i < G.numPlayers; i++) {
        memcpy(G.purchases[i], G.carry[i], sizeof G.purchases[i]);
        memcpy(G.upgBase[i], G.upgrades[i], sizeof G.upgBase[i]);
        G.upgSpent[i] = 0;
    }
    /* AIs ahead of the first human shop at once; all-AI tables launch */
    while (G.storePlayer < G.numPlayers && G.tanks[G.storePlayer].isAI) {
        ai_buy_weapons(G.storePlayer);
        G.storePlayer++;
    }
    if (G.storePlayer >= G.numPlayers) game_launch();
}
static void enter_store(void) { game_open_store(); }

/* Seats become tanks. Headless runs make every seat a CPU. */
bool game_build_seats(void)
{
    static bool usedName[STRAT_COUNT][7];
    memset(usedName, 0, sizeof usedName);

    G.numPlayers = 0;
    int humans = 0;
    for (int i = 0; i < MAX_PLAYERS; i++) if (G.pEnabled[i] || i == 0) humans += G.pHuman[i];
    for (int i = 0; i < MAX_PLAYERS; i++) {
        if (i > 0 && !G.pEnabled[i]) continue;
        Tank *t = &G.tanks[G.numPlayers];
        memset(t, 0, sizeof *t);
        t->id = G.numPlayers;
        t->isAI = !G.pHuman[i] || G.headless;
        if (t->isAI) {
            int strat = G.pStrategy[i] >= 0 ? G.pStrategy[i] : rand() % STRAT_CLASSIC_COUNT;
            t->strategy = strat;
            int pick = rand() % 7, tries = 0;
            while (usedName[strat][pick] && tries++ < 7) pick = (pick + 1) % 7;
            usedName[strat][pick] = true;
            snprintf(t->name, sizeof t->name, "%s", AI_NAMES[strat][pick]);
        } else {
            t->strategy = -1;
            if (humans > 1) snprintf(t->name, sizeof t->name, "Player %d", i + 1);
            else snprintf(t->name, sizeof t->name, "You");
        }
        G.seatLevel[G.numPlayers] = G.cpuLevel;
        G.numPlayers++;
    }
    return G.numPlayers >= 2;
}

void game_start_from_menu(void)
{
    if (!game_build_seats()) return;   /* need at least one opponent */
    if (G.gravity <= 0) G.gravity = GRAVITY;

    for (int i = 0; i < G.numPlayers; i++) {
        G.wallets[i] = STARTING_MONEY;
        memset(G.carry[i], 0, sizeof G.carry[i]);
        memset(G.upgrades[i], 0, sizeof G.upgrades[i]);
        G.carry[i][W_NORMAL] = 999;
        G.matchWins[i] = 0;
    }
    G.matchNumber = 1;
    G.lastWinnerId = -1;
    G.seriesOver = false;
    if (G.mode != MODE_DEMO) G.mode = MODE_SKIRMISH;

    /* terrain type must be rolled before the store so AI raft-buying can
     * see whether there's water; generation itself waits until launch */
    if (G.terrainSetting == 0) G.terrainType = rand() % (G.randomBiomes > 0 && G.randomBiomes <= BIOME_COUNT
                                                         ? G.randomBiomes : CLASSIC_BIOMES);
    else G.terrainType = G.terrainSetting - 1;
    G.screen = SCR_NONE;

    enter_store();
}

void game_next_round(void)
{
    G.pendingNextTurn = G.pendingAIStart = G.pendingAIFire = 0;
    G.autoplayTimer = 0;
    clear_effects();
    if (G.seriesOver && G.mode == MODE_SKIRMISH) {
        /* a new series with the same seats */
        game_start_from_menu();
        return;
    }
    for (int i = 0; i < G.numPlayers; i++) {
        G.wallets[i] += STARTING_MONEY;
        if (i == G.lastWinnerId) G.wallets[i] += 2000;
        /* carry surviving ammo into the next match */
        memcpy(G.carry[i], G.ammo[i], sizeof G.carry[i]);
        G.carry[i][W_NORMAL] = 999;
    }
    G.matchNumber++;
    G.currentPlayer = 0;
    G.roundCount = 0;
    if (G.terrainSetting == 0) G.terrainType = rand() % (G.randomBiomes > 0 && G.randomBiomes <= BIOME_COUNT
                                                         ? G.randomBiomes : CLASSIC_BIOMES);
    else G.terrainType = G.terrainSetting - 1;
    enter_store();
}

void game_reset_to_start(void)
{
    memset(&G.tanks, 0, sizeof G.tanks);
    clear_effects();
    G.gameState = GS_START;
    G.autoplayTimer = 0;
    G.pendingNextTurn = G.pendingAIStart = G.pendingAIFire = 0;
    G.pendingStrike = 0;
    G.startCursor = 0;
    G.numPlayers = 0;
    G.pEnabled[0] = true;
    if (!G.pEnabled[1] && !G.pEnabled[2] && !G.pEnabled[3])
        G.pEnabled[1] = true;
    if (G.mode == MODE_DEMO) G.mode = MODE_SKIRMISH;
    G.screen = SCR_TITLE;
}

/* ---------- master tick (one 60 Hz logic frame) ---------- */
void game_tick(void)
{
    if (G.gameState == GS_START || G.gameState == GS_STORE || G.gameState == GS_PAUSED) return;
    if (G.gameState == GS_GAMEOVER && G.autoplayTimer > 0 &&
        (G.autoplayTimer -= TICK_MS) <= 0) {
        game_next_round();
        return;
    }

    /* presentation time: frozen frames on big hits, half speed on kills */
    if (!G.headless) {
        if (G.hitStop > 0) { G.hitStop -= TICK_MS; return; }
        if (G.slowMo > 0) {
            G.slowMo -= TICK_MS;
            static bool skip;
            skip = !skip;
            if (skip) return;
        }
    }

    G.frameCount++;

    if (G.pendingNextTurn > 0) {
        G.pendingNextTurn -= TICK_MS;
        if (G.pendingNextTurn <= 0) {
            G.pendingNextTurn = 0;
            if (G.gameState == GS_TURN_ENDING) next_turn();
        }
    }
    if (G.pendingStrike > 0 && G.gameState != GS_GAMEOVER) {
        G.pendingStrike -= TICK_MS;
        if (G.pendingStrike <= 0) {
            G.pendingStrike = 0;
            lightning_strike();
            if (G.gameState == GS_PLAYING && G.tanks[G.currentPlayer].hp <= 0) {
                G.gameState = GS_TURN_ENDING;
                G.pendingNextTurn = 900;
                G.pendingAIStart = G.pendingAIFire = 0;
            }
        }
    }
    if (G.pendingAIStart > 0) {
        G.pendingAIStart -= TICK_MS;
        if (G.pendingAIStart <= 0) {
            G.pendingAIStart = 0;
            Tank *t = &G.tanks[G.currentPlayer];
            if (G.gameState == GS_PLAYING && t->isAI && t->hp > 0) ai_do_turn();
        }
    }
    if (G.pendingAIFire > 0) {
        G.pendingAIFire -= TICK_MS;
        if (G.pendingAIFire <= 0) {
            G.pendingAIFire = 0;
            Tank *t = &G.tanks[G.currentPlayer];
            if (G.gameState == GS_PLAYING && t->isAI && t->hp > 0) game_fire();
        }
    }

    if (G.gameState != GS_GAMEOVER) {
        g_phase = "precip";  terrain_tick_precipitation();
        g_phase = "terrain"; terrain_update();
        g_phase = "proj";    update_projectiles();
        g_phase = "flames";  update_flames();
        g_phase = "tanks";   update_tanks();
        g_phase = "buried";
        if ((G.frameCount % 10) == 0) check_buried_tanks();
        /* a tank that died on its own turn (lava, burial, lightning) passes
         * the turn, and a lone survivor ends the match */
        if (G.gameState == GS_PLAYING && G.pendingNextTurn <= 0 &&
            (G.tanks[G.currentPlayer].hp <= 0 || alive_count(NULL) <= 1)) {
            G.gameState = GS_TURN_ENDING;
            G.pendingNextTurn = 900;
            G.pendingAIStart = G.pendingAIFire = 0;
        }
    }
    else {
        g_phase = "terrain";
        terrain_update();                  /* loose ground settles behind the menu */
    }
    g_phase = "effects";
    update_effects();
    g_phase = "idle";

    G.cameraShake = G.cameraShake > 0.5f ? G.cameraShake * 0.9f : 0;
    G.screenFlash = G.screenFlash > 0.01f ? G.screenFlash * 0.9f : 0;
}

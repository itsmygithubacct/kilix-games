/* Game state, physics, collisions, levels, capsules, run flow and the
 * neural-player contract. Menus and key handling live in ui.c.
 *
 * The ball, paddle and procedural-level code is the simulation the neural
 * player was trained on (tools/neural): ENDLESS on NORMAL plays it as it was,
 * and the extras (new capsules, campaign layouts, difficulty) sit around it.
 * Cosmetic randomness comes from G.fxRng so a particle setting never changes
 * how a game plays out. */
#include "kitty_brokeout.h"
#include "kilix_state.h"
#include <limits.h>
#include <stdarg.h>
#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#define PI 3.14159265358979323846f

GameState G;

const char *POWERUP_NAMES[PU_COUNT] = {
    "WIDE", "SLOW", "MULTI", "SHIELD", "LASER", "CATCH", "FIRE", "LIFE", "SHRINK", "FAST"
};

const char *PLAYER_NAMES[PLAYER_COUNT] = { "YOU", "NEURAL", "AUTOPILOT" };
const char *MODE_NAMES[MODE_COUNT] = { "CAMPAIGN", "ENDLESS", "RUSH" };
const char *DIFF_NAMES[DIFF_COUNT] = { "EASY", "NORMAL", "HARD" };

static float vlen(float x, float y) { return sqrtf(x * x + y * y); }

float clampf(float v, float lo, float hi)
{
    if (v < lo) return lo;
    if (v > hi) return hi;
    return v;
}

void frand_seed(uint32_t seed)
{
    G.rng = seed ? seed : 0x8f7011edu;
    G.fxRng = (seed ^ 0x9e3779b9u) ? (seed ^ 0x9e3779b9u) : 0x1234567u;
}

static float xorshift(uint32_t *s)
{
    *s ^= *s << 13;
    *s ^= *s >> 17;
    *s ^= *s << 5;
    return (*s >> 8) * (1.0f / 16777216.0f);
}

float frandf(void) { return xorshift(&G.rng); }
float fxrandf(void) { return xorshift(&G.fxRng); }

static float fxr(float lo, float hi) { return lo + (hi - lo) * fxrandf(); }

/* ---------- difficulty ---------- */

static float diff_speed(void)
{
    static const float k[DIFF_COUNT] = { 0.86f, 1.0f, 1.14f };
    return k[G.difficulty >= 0 && G.difficulty < DIFF_COUNT ? G.difficulty : DIFF_NORMAL];
}

static int diff_lives(void)
{
    static const int k[DIFF_COUNT] = { 5, 3, 2 };
    return k[G.difficulty >= 0 && G.difficulty < DIFF_COUNT ? G.difficulty : DIFF_NORMAL];
}

static float diff_drop(void)
{
    static const float k[DIFF_COUNT] = { 1.3f, 1.0f, 0.85f };
    return k[G.difficulty >= 0 && G.difficulty < DIFF_COUNT ? G.difficulty : DIFF_NORMAL];
}

static float diff_bad_share(void)
{
    static const float k[DIFF_COUNT] = { 0.0f, 0.10f, 0.20f };
    return k[G.difficulty >= 0 && G.difficulty < DIFF_COUNT ? G.difficulty : DIFF_NORMAL];
}

bool game_capsule_is_bad(int type) { return type == PU_SHRINK || type == PU_FAST; }

/* ---------- legacy best score (pre-profile file, kept in step) ---------- */

static bool high_score_store_init(kilixstate_store *store)
{
    kilixstate_options options;

    kilixstate_options_init(&options);
    options.app_id = "kitty-brokeout";
    options.filename = "highscore";
    options.max_payload = 4u;
    return kilixstate_store_init(store, &options) == KILIXSTATE_OK;
}

static uint32_t read_le32(const unsigned char bytes[4])
{
    return (uint32_t)bytes[0] | (uint32_t)bytes[1] << 8 |
           (uint32_t)bytes[2] << 16 | (uint32_t)bytes[3] << 24;
}

static void write_le32(unsigned char bytes[4], uint32_t value)
{
    bytes[0] = (unsigned char)value;
    bytes[1] = (unsigned char)(value >> 8);
    bytes[2] = (unsigned char)(value >> 16);
    bytes[3] = (unsigned char)(value >> 24);
}

static void load_high_score(void)
{
    kilixstate_store store;
    unsigned char payload[4];
    size_t payload_size = 0u;
    kilixstate_result result;

    if (!high_score_store_init(&store)) return;
    result = kilixstate_load(&store, payload, sizeof payload, &payload_size);
    if (result == KILIXSTATE_OK && payload_size == sizeof payload &&
        read_le32(payload) <= (uint32_t)INT_MAX) {
        G.highScore = (int)read_le32(payload);
    } else if (result == KILIXSTATE_CORRUPT) {
        /* One-time upgrade from the original decimal text file. */
        char path[KILIXSTATE_PATH_CAPACITY];
        int score = 0;
        if (kilixstate_store_path(&store, path, sizeof path) == KILIXSTATE_OK) {
            FILE *file = fopen(path, "r");
            if (file != NULL) {
                if (fscanf(file, "%d", &score) == 1 && score > 0) {
                    G.highScore = score;
                    write_le32(payload, (uint32_t)score);
                    (void)kilixstate_save(&store, payload, sizeof payload);
                }
                (void)fclose(file);
            }
        }
    }
    G.savedHighScore = G.highScore;
    kilixstate_store_close(&store);
}

static void save_high_score(void)
{
    if (G.headless || G.highScore <= G.savedHighScore) return;
    kilixstate_store store;
    unsigned char payload[4];

    if (!high_score_store_init(&store)) return;
    write_le32(payload, (uint32_t)G.highScore);
    if (kilixstate_save(&store, payload, sizeof payload) == KILIXSTATE_OK)
        G.savedHighScore = G.highScore;
    kilixstate_store_close(&store);
}

static bool run_counts(void)
{
    return !G.demo && !G.assisted && G.controller == PLAYER_YOU;
}

static void update_high_score(void)
{
    if (run_counts() && G.score > G.highScore)
        G.highScore = G.score;
}

/* ---------- layout ---------- */

static void layout_playfield(void)
{
    float sx = G.W / 1000.0f;
    float sy = G.H / 640.0f;
    G.scale = clampf(fminf(sx, sy), 0.62f, 1.72f);
    float s = G.scale;

    G.playX = floorf(30.0f * s);
    G.playY = floorf(48.0f * s);
    G.playW = G.W - G.playX * 2.0f;
    G.playH = G.H - G.playY - 42.0f * s;
    if (G.playW < 560.0f) G.playW = G.W - G.playX * 2.0f;
    if (G.playH < 330.0f) G.playH = G.H - G.playY - 24.0f * s;
}

/* ---------- particles and popups (cosmetic) ---------- */

static void add_particle(float x, float y, float vx, float vy,
                         float life, float size, uint32_t color, int kind)
{
    for (int i = 0; i < MAX_PARTICLES; i++) {
        Particle *p = &G.particles[i];
        if (!p->active) {
            *p = (Particle){
                .active = true, .x = x, .y = y, .vx = vx, .vy = vy,
                .life = life, .maxLife = life, .size = size,
                .color = color, .kind = kind,
                .angle = fxr(0.0f, PI), .spin = fxr(-9.0f, 9.0f)
            };
            return;
        }
    }
}

static bool fx_on(void) { return !G.headless || G.renderTest; }

static int particle_budget(int count)
{
    if (!fx_on()) return 0;
    return G.settings.fullParticles ? count : (count + 2) / 3;
}

static void burst(float x, float y, uint32_t color, int count, float power)
{
    count = particle_budget(count);
    for (int i = 0; i < count; i++) {
        float a = fxr(0.0f, PI * 2.0f);
        float sp = fxr(power * 0.18f, power);
        float sz = fxr(1.5f, 4.5f) * G.scale;
        add_particle(x + fxr(-3, 3) * G.scale, y + fxr(-3, 3) * G.scale,
                     cosf(a) * sp, sinf(a) * sp,
                     fxr(0.22f, 0.82f), sz, color, 0);
    }
}

static void shatter(const Brick *b, uint32_t color)
{
    int n = particle_budget(10);
    for (int i = 0; i < n; i++) {
        float px = b->x + fxr(0.1f, 0.9f) * b->w;
        float py = b->y + fxr(0.1f, 0.9f) * b->h;
        float a = fxr(-PI * 0.9f, -PI * 0.1f);
        float sp = fxr(60.0f, 210.0f) * G.scale;
        add_particle(px, py, cosf(a) * sp, sinf(a) * sp * 0.7f,
                     fxr(0.45f, 1.0f), fxr(3.0f, 7.0f) * G.scale, color, 1);
    }
}

static void ring_fx(float x, float y, uint32_t color, float size)
{
    if (!fx_on()) return;
    add_particle(x, y, 0, 0, 0.45f, size, color, 3);
}

static void popup(float x, float y, uint32_t color, int big, const char *fmt, ...)
    __attribute__((format(printf, 5, 6)));

static void popup(float x, float y, uint32_t color, int big, const char *fmt, ...)
{
    if (!fx_on()) return;
    Popup *slot = &G.popups[0];
    for (int i = 0; i < MAX_POPUPS; i++) {
        if (!G.popups[i].active) { slot = &G.popups[i]; break; }
        if (G.popups[i].life < slot->life) slot = &G.popups[i];
    }
    va_list ap;
    va_start(ap, fmt);
    vsnprintf(slot->text, sizeof slot->text, fmt, ap);
    va_end(ap);
    slot->active = true;
    slot->x = x;
    slot->y = y;
    slot->color = color;
    slot->big = big;
    slot->life = slot->maxLife = big ? 1.4f : 0.9f;
}

static void shake(float amount)
{
    if (G.cameraShake < amount) G.cameraShake = amount;
}

/* ---------- run state ---------- */

static void clear_dynamic(void)
{
    memset(G.balls, 0, sizeof G.balls);
    memset(G.powerups, 0, sizeof G.powerups);
    memset(G.particles, 0, sizeof G.particles);
    memset(G.shots, 0, sizeof G.shots);
    memset(G.popups, 0, sizeof G.popups);
    G.combo = 0;
    G.comboTimer = 0.0f;
    G.stateTimer = 0.0f;
    G.levelTimer = 0.0f;
    G.launchAngle = 0.0f;
    G.speedBoostTimer = 0.0f;
    G.fireTimer = 0.0f;
    G.slowTimer = 0.0f;
    G.screenFlash = 0.0f;
    G.cameraShake = 0.0f;
    G.hitStop = 0.0f;
    G.slowMo = 0.0f;
    G.introTimer = 1.1f;
    G.lostThisLevel = false;
    G.levelCombo = 0;
}

static void set_paddle_width(float width)
{
    float cx = G.paddle.x + G.paddle.w * 0.5f;
    G.paddle.w = width;
    G.paddle.x = clampf(cx - G.paddle.w * 0.5f, G.playX + 8 * G.scale,
                       G.playX + G.playW - G.paddle.w - 8 * G.scale);
}

static void reset_paddle(void)
{
    float s = G.scale;
    memset(&G.paddle, 0, sizeof G.paddle);
    G.paddle.baseW = 116.0f * s;
    G.paddle.w = G.paddle.baseW;
    G.paddle.h = 11.0f * s;
    G.paddle.x = G.playX + (G.playW - G.paddle.w) * 0.5f;
    G.paddle.y = G.playY + G.playH - 32.0f * s;
}

float game_ball_speed_target(void)
{
    float s = G.scale;
    float base = (292.0f + G.level * 18.0f + fminf(G.levelTimer * 4.2f, 120.0f)) * s;
    if (G.speedBoostTimer > 0.0f) base *= 1.23f;
    base *= diff_speed();
    if (G.slowTimer > 0.0f) base *= 0.78f;
    return fminf(base, 610.0f * s * diff_speed());
}

static void seed_ball_trail(Ball *b)
{
    for (int i = 0; i < 10; i++) {
        b->trailX[i] = b->x;
        b->trailY[i] = b->y;
    }
    b->trailHead = 0;
}

static void place_attached(Ball *b)
{
    b->x = clampf(G.paddle.x + G.paddle.w * 0.5f + b->catchOffset,
                  G.paddle.x + b->radius, G.paddle.x + G.paddle.w - b->radius);
    b->y = G.paddle.y - b->radius - 2.0f * G.scale;
}

static void attach_new_ball(void)
{
    memset(G.balls, 0, sizeof G.balls);
    Ball *b = &G.balls[0];
    G.launchAngle = 0.0f;
    b->active = true;
    b->attached = true;
    b->radius = fmaxf(3.5f, 5.2f * G.scale);
    b->speed = game_ball_speed_target();
    place_attached(b);
    seed_ball_trail(b);
}

static void launch_ball(Ball *b)
{
    if (!b || !b->active || !b->attached) return;
    float angle = clampf(G.launchAngle, -0.82f, 0.82f);
    float speed = game_ball_speed_target();
    b->attached = false;
    b->catchOffset = 0.0f;
    b->catchTimer = 0.0f;
    b->speed = speed;
    b->vx = sinf(angle) * speed;
    b->vy = -cosf(angle) * speed;
    sound_play(SND_LAUNCH, 0.55f, 0.95f + fxrandf() * 0.1f);
}

static bool has_attached_ball(void)
{
    for (int i = 0; i < MAX_BALLS; i++)
        if (G.balls[i].active && G.balls[i].attached)
            return true;
    return false;
}

static void nudge_launch_aim(float delta)
{
    if (!has_attached_ball()) return;
    G.launchAngle = clampf(G.launchAngle + delta, -0.82f, 0.82f);
}

uint32_t game_brick_color(const Brick *b)
{
    static const uint32_t palette[4][6] = {
        { 0xf87171, 0xfb923c, 0xfacc15, 0x4ade80, 0x60a5fa, 0xc084fc },   /* title, endless */
        { 0x60a5fa, 0x38bdf8, 0x4ade80, 0xfacc15, 0xfb923c, 0xf87171 },   /* outer belt */
        { 0xf472b6, 0xc084fc, 0x818cf8, 0x60a5fa, 0x2dd4bf, 0xa3e635 },   /* glass nebula */
        { 0xfde047, 0xfb923c, 0xf87171, 0xe11d48, 0xf97316, 0xfca5a5 },   /* core foundry */
    };
    if (b->type == BRICK_METAL) return 0xaab2c2;
    if (b->type == BRICK_EXPLOSIVE) return 0xd946ef;
    if (b->type == BRICK_SPEED) return 0x22d3ee;
    if (b->type == BRICK_GOLD) return 0xfbbf24;
    int z = game_zone_for_render();
    int set = G.mode == MODE_CAMPAIGN && z >= 0 ? z + 1 : 0;
    return palette[set][(b->tint % 6 + 6) % 6];
}

static uint32_t brick_color(const Brick *b) { return game_brick_color(b); }

static int roll_capsule(void)
{
    float r = frandf();
    float bad = diff_bad_share();
    if (r < bad) return r < bad * 0.5f ? PU_SHRINK : PU_FAST;
    r = (r - bad) / (1.0f - bad);
    static const struct { int type; float upto; } table[] = {
        { PU_WIDE, 0.19f }, { PU_SLOW, 0.31f }, { PU_MULTI, 0.48f }, { PU_SHIELD, 0.60f },
        { PU_LASER, 0.73f }, { PU_CATCH, 0.83f }, { PU_FIRE, 0.93f }, { PU_LIFE, 0.955f },
        { PU_WIDE, 1.01f }
    };
    for (size_t i = 0; i < sizeof table / sizeof table[0]; i++)
        if (r < table[i].upto) return table[i].type;
    return PU_WIDE;
}

static void spawn_powerup(float x, float y, int forced)
{
    int type = forced >= 0 ? forced : roll_capsule();
    for (int i = 0; i < MAX_POWERUPS; i++) {
        Powerup *p = &G.powerups[i];
        if (!p->active) {
            *p = (Powerup){
                .active = true, .type = type, .x = x, .y = y,
                .vy = (92.0f + 9.0f * fminf((float)G.level, 12.0f)) * G.scale,
                .phase = fxrandf() * PI * 2.0f
            };
            return;
        }
    }
}

/* The procedural generator: ENDLESS levels and RUSH waves. */
static void create_procedural_level(void)
{
    memset(G.bricks, 0, sizeof G.bricks);
    G.numBricks = 0;

    int cols = G.playW > 1180.0f ? 14 : 12;
    int rows = 5 + G.level;
    if (rows > 11) rows = 11;
    float s = G.scale;
    float gap = fmaxf(2.0f, 3.0f * s);
    float side = 24.0f * s;
    float bw = floorf((G.playW - side * 2.0f - gap * (cols - 1)) / cols);
    float bh = fmaxf(9.0f, floorf(16.0f * s));
    float startX = G.playX + (G.playW - (bw * cols + gap * (cols - 1))) * 0.5f;
    float startY = G.playY + 58.0f * s;

    for (int row = 0; row < rows; row++) {
        for (int col = 0; col < cols; col++) {
            if (G.numBricks >= MAX_BRICKS) return;
            float pattern = sinf((col + 1) * 1.7f + G.level * 0.43f) +
                            cosf((row + 2) * 1.23f);
            if (G.level >= 5 && row > 1 && ((col + row + G.level) % 11 == 0) &&
                pattern > 0.4f) {
                continue;
            }

            int type = BRICK_NORMAL;
            float r = frandf();
            if (G.level >= 4 && r < 0.070f) type = BRICK_METAL;
            else if (G.level >= 3 && r < 0.145f) type = BRICK_EXPLOSIVE;
            else if (G.level >= 2 && r < 0.215f) type = BRICK_SPEED;
            else if (G.level >= 2 && r < 0.232f) type = BRICK_GOLD;

            int hits = 1;
            if (type == BRICK_NORMAL) {
                hits = row < 2 ? 1 : row < 5 ? 2 : 3;
                if (hits > G.level) hits = G.level;
                if (hits < 1) hits = 1;
            } else if (type == BRICK_GOLD) {
                hits = 2;
            }

            float x = startX + col * (bw + gap);
            G.bricks[G.numBricks++] = (Brick){
                .alive = true,
                .type = type,
                .hits = type == BRICK_METAL ? 99 : hits,
                .maxHits = type == BRICK_METAL ? 1 : hits,
                .x = x,
                .y = startY + row * (bh + gap),
                .w = bw,
                .h = bh,
                .homeX = x,
                .pulse = fxrandf() * 0.5f,
                .spawnDelay = row * 0.045f + col * 0.012f,
                .tint = row % 6,
            };
        }
    }
}

static void create_level(void)
{
    memset(G.powerups, 0, sizeof G.powerups);
    if (G.mode == MODE_CAMPAIGN && levels_get(G.level))
        (void)levels_build(levels_get(G.level));
    else
        create_procedural_level();
}

int game_zone_for_render(void)
{
    if (G.state == GS_TITLE && !G.demo) return -1;
    if (G.mode == MODE_CAMPAIGN) return game_zone_of_level(G.level);
    if (G.mode == MODE_RUSH) return 2;
    return ((G.level - 1) / 3) % CAMPAIGN_ZONES;
}

int game_remaining_breakable_bricks(void)
{
    int n = 0;
    for (int i = 0; i < G.numBricks; i++)
        if (G.bricks[i].alive && G.bricks[i].type != BRICK_METAL) n++;
    return n;
}

int game_active_ball_count(void)
{
    int n = 0;
    for (int i = 0; i < MAX_BALLS; i++)
        if (G.balls[i].active) n++;
    return n;
}

static void normalize_ball(Ball *b, float target)
{
    float speed = vlen(b->vx, b->vy);
    if (speed < 1.0f) {
        b->vx = 0.0f;
        b->vy = -target;
        b->speed = target;
        return;
    }
    float k = target / speed;
    b->vx *= k;
    b->vy *= k;
    b->speed = target;
}

static bool circle_rect(float cx, float cy, float r,
                        float x, float y, float w, float h)
{
    float qx = clampf(cx, x, x + w);
    float qy = clampf(cy, y, y + h);
    float dx = cx - qx;
    float dy = cy - qy;
    return dx * dx + dy * dy <= r * r;
}

static void reflect_from_rect(Ball *b, float px, float py, const Brick *br)
{
    float r = b->radius;
    if (py <= br->y - r) {
        b->y = br->y - r - 0.2f;
        b->vy = -fabsf(b->vy);
        return;
    }
    if (py >= br->y + br->h + r) {
        b->y = br->y + br->h + r + 0.2f;
        b->vy = fabsf(b->vy);
        return;
    }
    if (px <= br->x - r) {
        b->x = br->x - r - 0.2f;
        b->vx = -fabsf(b->vx);
        return;
    }
    if (px >= br->x + br->w + r) {
        b->x = br->x + br->w + r + 0.2f;
        b->vx = fabsf(b->vx);
        return;
    }

    float left = fabsf((b->x + r) - br->x);
    float right = fabsf((br->x + br->w) - (b->x - r));
    float top = fabsf((b->y + r) - br->y);
    float bottom = fabsf((br->y + br->h) - (b->y - r));
    float m = left;
    int side = 0;
    if (right < m) { m = right; side = 1; }
    if (top < m) { m = top; side = 2; }
    if (bottom < m) side = 3;

    if (side == 0) { b->x = br->x - r - 0.2f; b->vx = -fabsf(b->vx); }
    else if (side == 1) { b->x = br->x + br->w + r + 0.2f; b->vx = fabsf(b->vx); }
    else if (side == 2) { b->y = br->y - r - 0.2f; b->vy = -fabsf(b->vy); }
    else { b->y = br->y + br->h + r + 0.2f; b->vy = fabsf(b->vy); }
}

static void compute_tally(void)
{
    Tally *t = &G.tally;
    memset(t, 0, sizeof *t);
    t->bricks = 500 + G.level * 120;
    float par = 45.0f + 6.0f * (float)G.level;
    t->timeBonus = G.levelTimer < par ? (int)((par - G.levelTimer) * 20.0f) : 0;
    t->livesBonus = G.mode == MODE_RUSH ? 0 : G.lives * 75;
    t->perfect = !G.lostThisLevel;
    t->perfectBonus = t->perfect ? 1000 + 100 * G.level : 0;
    t->total = t->bricks + t->timeBonus + t->livesBonus + t->perfectBonus;
}

static void record_finished_run(bool finished);

static void complete_level_if_needed(void)
{
    if (G.state == GS_PLAYING && game_remaining_breakable_bricks() == 0) {
        G.state = GS_LEVEL_CLEAR;
        G.stateTimer = 0.0f;
        compute_tally();
        G.score += G.tally.total;
        if (G.mode == MODE_RUSH) G.rushTime += 20.0f;
        update_high_score();
        save_high_score();
        G.screenFlash = fmaxf(G.screenFlash, 0.9f);
        shake(9.0f * G.scale);
        G.slowMo = 0.75f;
        if (run_counts()) {
            G.records.levels++;
            if (G.mode == MODE_CAMPAIGN && G.level + 1 > G.records.campaignReached &&
                G.level < CAMPAIGN_LEVELS)
                G.records.campaignReached = G.level + 1;
        }
        sound_play(SND_CLEAR, 0.8f, 1.0f);
        for (int i = 0; i < 6; i++)
            ring_fx(G.playX + G.playW * (0.15f + 0.14f * i), G.playY + G.playH * 0.35f,
                    0xfde68a, 40.0f * G.scale);
    }
}

static void hit_brick_at(float hx, float hy, int index, bool fire);

static void explode_at(float x, float y, float radius, int sourceIndex)
{
    G.screenFlash = fmaxf(G.screenFlash, 0.78f);
    shake(10.0f * G.scale);
    G.hitStop = fmaxf(G.hitStop, 0.05f);
    burst(x, y, 0xf0abfc, 58, 235.0f * G.scale);
    ring_fx(x, y, 0xf0abfc, radius);
    sound_play(SND_EXPLODE, 0.75f, 0.9f + fxrandf() * 0.16f);

    float r2 = radius * radius;
    int chained = 0;
    for (int i = 0; i < G.numBricks; i++) {
        Brick *b = &G.bricks[i];
        if (!b->alive || i == sourceIndex) continue;
        float cx = b->x + b->w * 0.5f;
        float cy = b->y + b->h * 0.5f;
        float dx = cx - x;
        float dy = cy - y;
        if (dx * dx + dy * dy > r2) continue;
        if (b->type == BRICK_METAL) {
            b->pulse = 1.0f;
            burst(cx, cy, 0xcbd5e1, 8, 110.0f * G.scale);
            continue;
        }
        b->alive = false;
        G.score += 18 + G.level * 4;
        G.runBricks++;
        chained++;
        shatter(b, brick_color(b));
        burst(cx, cy, brick_color(b), 15, 170.0f * G.scale);
        if (b->type == BRICK_GOLD) spawn_powerup(cx, cy, -1);
        else if (frandf() < 0.08f * diff_drop()) spawn_powerup(cx, cy, -1);
    }
    if (chained >= 3) popup(x, y, 0xf0abfc, 1, "CHAIN x%d", chained);
}

/* A ball, laser or blast struck brick `index` at (hx, hy). */
static void hit_brick_at(float hx, float hy, int index, bool fire)
{
    Brick *b = &G.bricks[index];
    b->pulse = 1.0f;

    if (b->type == BRICK_METAL && !fire) {
        sound_play(SND_METAL, 0.45f, 0.92f + fxrandf() * 0.18f);
        burst(hx, hy, 0xcbd5e1, 8, 115.0f * G.scale);
        return;
    }

    G.combo++;
    G.comboTimer = 2.1f;
    if (G.combo > G.levelCombo) G.levelCombo = G.combo;
    if ((uint32_t)G.combo > G.runBestCombo) G.runBestCombo = (uint32_t)G.combo;
    G.score += 8 + G.level * 3 + G.combo * 2;
    b->hits = fire ? 0 : b->hits - 1;
    sound_play(SND_BRICK, 0.48f, 0.86f + 0.04f * fminf((float)G.combo, 14.0f));
    if (G.combo >= 5 && G.combo % 5 == 0) {
        G.score += G.combo * 25;
        popup(hx, hy - 10 * G.scale, 0xf9a8d4, 1, "COMBO x%d  +%d", G.combo, G.combo * 25);
    }

    if (b->type == BRICK_SPEED) {
        G.speedBoostTimer = 4.0f;
        G.screenFlash = fmaxf(G.screenFlash, 0.25f);
        spawn_powerup(b->x + b->w * 0.5f, b->y + b->h * 0.5f, PU_SLOW);
    }

    if (b->hits > 0) {
        burst(hx, hy, brick_color(b), 6, 90.0f * G.scale);
        return;
    }

    b->alive = false;
    G.runBricks++;
    float cx = b->x + b->w * 0.5f;
    float cy = b->y + b->h * 0.5f;
    int points = 22 + G.level * 7 + G.combo * 4;
    if (b->type == BRICK_GOLD) points += 250;
    G.score += points;
    shatter(b, brick_color(b));
    burst(cx, cy, brick_color(b), b->type == BRICK_EXPLOSIVE ? 26 : 16,
          b->type == BRICK_EXPLOSIVE ? 220.0f * G.scale : 145.0f * G.scale);

    if (b->type == BRICK_EXPLOSIVE) {
        explode_at(cx, cy, b->w * 1.85f, index);
    } else if (b->type == BRICK_GOLD) {
        popup(cx, cy, 0xfde68a, 0, "+%d", points);
        ring_fx(cx, cy, 0xfde68a, b->w * 0.7f);
        spawn_powerup(cx, cy, -1);
    } else if (frandf() < (0.105f + fminf(G.level, 8) * 0.006f) * diff_drop()) {
        spawn_powerup(cx, cy, -1);
    }

    complete_level_if_needed();
}

static void collide_paddle(Ball *b)
{
    Paddle *p = &G.paddle;
    if (b->vy <= 0.0f) return;
    if (!circle_rect(b->x, b->y, b->radius, p->x, p->y, p->w, p->h)) return;

    b->y = p->y - b->radius - 0.3f;
    float hit = (b->x - (p->x + p->w * 0.5f)) / (p->w * 0.5f);
    hit = clampf(hit, -1.0f, 1.0f);
    float angle = hit * 1.12f;
    float speed = fmaxf(game_ball_speed_target() * 1.015f, vlen(b->vx, b->vy));
    b->vx = sinf(angle) * speed + p->moveAxis * 42.0f * G.scale;
    b->vy = -cosf(angle) * speed;
    normalize_ball(b, fminf(speed + 6.0f * G.scale, game_ball_speed_target() * 1.12f));
    G.combo = 0;
    G.comboTimer = 0.0f;
    p->squash = 1.0f;
    b->squash = 1.0f;
    sound_play(SND_PADDLE, 0.55f, 0.88f + fabsf(hit) * 0.22f);
    burst(b->x, p->y, 0x86efac, 7, 70.0f * G.scale);

    if (p->catchTimer > 0.0f) {
        b->attached = true;
        b->catchOffset = b->x - (p->x + p->w * 0.5f);
        b->catchTimer = 2.5f;
        b->vx = b->vy = 0.0f;
        G.launchAngle = clampf(hit * 0.9f, -0.82f, 0.82f);
        place_attached(b);
        seed_ball_trail(b);
    }
}

static bool collide_bricks(Ball *b, float px, float py)
{
    bool fire = G.fireTimer > 0.0f;
    for (int i = 0; i < G.numBricks; i++) {
        Brick *br = &G.bricks[i];
        if (!br->alive) continue;
        if (!circle_rect(b->x, b->y, b->radius, br->x, br->y, br->w, br->h))
            continue;
        /* A fire ball ploughs through ordinary bricks and only bounces off
           metal, which it breaks on the way. */
        if (!fire || br->type == BRICK_METAL) {
            reflect_from_rect(b, px, py, br);
            normalize_ball(b, game_ball_speed_target());
            b->squash = 1.0f;
        }
        hit_brick_at(b->x, b->y, i, fire);
        return true;
    }
    return false;
}

static void tick_ball(Ball *b)
{
    if (!b->active) return;

    b->trailHead = (b->trailHead + 1) % 10;
    b->trailX[b->trailHead] = b->x;
    b->trailY[b->trailHead] = b->y;
    if (b->squash > 0.0f) b->squash = fmaxf(0.0f, b->squash - TICK_DT * 6.0f);

    if (b->attached) {
        place_attached(b);
        seed_ball_trail(b);
        if (b->catchTimer > 0.0f) {
            b->catchTimer -= TICK_DT;
            if (b->catchTimer <= 0.0f) launch_ball(b);
        }
        return;
    }

    float speed = fmaxf(vlen(b->vx, b->vy), 1.0f);
    int steps = (int)ceilf((speed * TICK_DT) / fmaxf(2.0f, b->radius * 0.55f));
    if (steps < 1) steps = 1;
    if (steps > 14) steps = 14;
    float dt = TICK_DT / steps;

    for (int step = 0; step < steps && b->active && !b->attached; step++) {
        float px = b->x;
        float py = b->y;
        b->x += b->vx * dt;
        b->y += b->vy * dt;

        if (b->x - b->radius < G.playX) {
            b->x = G.playX + b->radius;
            b->vx = fabsf(b->vx);
            sound_play(SND_PADDLE, 0.25f, 0.74f);
        } else if (b->x + b->radius > G.playX + G.playW) {
            b->x = G.playX + G.playW - b->radius;
            b->vx = -fabsf(b->vx);
            sound_play(SND_PADDLE, 0.25f, 0.78f);
        }
        if (b->y - b->radius < G.playY) {
            b->y = G.playY + b->radius;
            b->vy = fabsf(b->vy);
            sound_play(SND_PADDLE, 0.25f, 0.82f);
        }

        float bottom = G.playY + G.playH;
        if (G.paddle.shieldTimer > 0.0f && b->vy > 0.0f &&
            b->y + b->radius >= bottom - 6.0f * G.scale) {
            b->y = bottom - 6.0f * G.scale - b->radius;
            b->vy = -fabsf(b->vy);
            G.paddle.shieldTimer *= 0.68f;
            shake(4.0f * G.scale);
            burst(b->x, bottom - 6.0f * G.scale, 0xc4b5fd, 10, 120.0f * G.scale);
            sound_play(SND_POWERUP, 0.35f, 0.62f);
        }

        collide_paddle(b);
        if (b->attached) break;
        collide_bricks(b, px, py);

        if (b->y - b->radius > bottom + 54.0f * G.scale) {
            b->active = false;
            sound_play(SND_LOSE, 0.45f, 0.9f);
        }
    }

    if (G.fireTimer > 0.0f && fx_on() && (G.frameCount & 1))
        add_particle(b->x + fxr(-2, 2) * G.scale, b->y + fxr(-2, 2) * G.scale,
                     fxr(-20, 20) * G.scale, fxr(-40, 10) * G.scale,
                     fxr(0.2f, 0.45f), fxr(2.0f, 4.0f) * G.scale,
                     fxrandf() < 0.5f ? 0xfb923c : 0xfde047, 2);
}

static void lose_life(void)
{
    if (G.state != GS_PLAYING) return;
    G.combo = 0;
    G.comboTimer = 0.0f;
    G.stateTimer = 0.0f;
    G.lostThisLevel = true;
    G.fireTimer = 0.0f;
    G.paddle.laserTimer = G.paddle.catchTimer = 0.0f;
    shake(5.0f * G.scale);
    G.screenFlash = fmaxf(G.screenFlash, 0.3f);
    if (G.mode == MODE_RUSH) {
        G.rushTime -= RUSH_PENALTY;
        popup(G.playX + G.playW * 0.5f, G.paddle.y - 40 * G.scale, 0xf87171, 1,
              "-%d SECONDS", (int)RUSH_PENALTY);
        if (G.rushTime <= 0.0f) {
            G.rushTime = 0.0f;
            G.state = GS_GAMEOVER;
            G.overRow = OVER_AGAIN;
            record_finished_run(true);
            return;
        }
        G.state = GS_BALL_LOST;
        attach_new_ball();
        return;
    }
    G.lives--;
    if (G.lives <= 0) {
        G.state = GS_GAMEOVER;
        G.overRow = OVER_AGAIN;
        update_high_score();
        save_high_score();
        record_finished_run(true);
    } else {
        G.state = GS_BALL_LOST;
        attach_new_ball();
    }
}

static void fire_laser(void)
{
    Paddle *p = &G.paddle;
    if (p->laserTimer <= 0.0f || p->laserCooldown > 0.0f) return;
    float xs[2] = { p->x + 6.0f * G.scale, p->x + p->w - 6.0f * G.scale };
    int fired = 0;
    for (int k = 0; k < 2; k++)
        for (int i = 0; i < MAX_SHOTS; i++)
            if (!G.shots[i].active) {
                G.shots[i] = (Shot){ .active = true, .x = xs[k], .y = p->y - 2.0f * G.scale };
                fired++;
                break;
            }
    if (fired) {
        p->laserCooldown = 0.30f;
        sound_play(SND_LASER, 0.35f, 0.95f + fxrandf() * 0.1f);
    }
}

static void tick_shots(void)
{
    for (int i = 0; i < MAX_SHOTS; i++) {
        Shot *s = &G.shots[i];
        if (!s->active) continue;
        float prev = s->y;
        s->y -= 900.0f * G.scale * TICK_DT;
        if (s->y < G.playY) { s->active = false; continue; }
        for (int k = 0; k < G.numBricks; k++) {
            Brick *b = &G.bricks[k];
            if (!b->alive || s->x < b->x || s->x > b->x + b->w) continue;
            if (s->y > b->y + b->h || prev < b->y) continue;
            s->active = false;
            burst(s->x, b->y + b->h, 0xfca5a5, 4, 80.0f * G.scale);
            hit_brick_at(s->x, b->y + b->h, k, false);
            break;
        }
    }
}

static void add_life(void)
{
    if (G.mode == MODE_RUSH) {
        G.rushTime += 15.0f;
        popup(G.paddle.x + G.paddle.w * 0.5f, G.paddle.y - 30 * G.scale, 0xfde68a, 1, "+15 SECONDS");
        return;
    }
    if (G.lives < 9) G.lives++;
    popup(G.paddle.x + G.paddle.w * 0.5f, G.paddle.y - 30 * G.scale, 0xfde68a, 1, "1UP");
    sound_play(SND_LIFE, 0.6f, 1.0f);
}

void game_apply_powerup(int type)
{
    float s = G.scale;
    Paddle *p = &G.paddle;
    G.score += 55 + G.level * 5;
    G.runCapsules++;
    G.screenFlash = fmaxf(G.screenFlash, 0.22f);
    if (game_capsule_is_bad(type)) sound_play(SND_BAD, 0.6f, 1.0f);
    else sound_play(SND_POWERUP, 0.62f, 0.9f + (float)(type % 4) * 0.08f);

    if (type == PU_WIDE) {
        p->shrinkTimer = 0.0f;
        set_paddle_width(168.0f * s);
        p->wideTimer = 11.5f;
    } else if (type == PU_SHRINK) {
        p->wideTimer = 0.0f;
        set_paddle_width(78.0f * s);
        p->shrinkTimer = 9.0f;
    } else if (type == PU_SLOW) {
        G.speedBoostTimer = 0.0f;
        G.slowTimer = 8.0f;
        for (int i = 0; i < MAX_BALLS; i++) {
            Ball *b = &G.balls[i];
            if (b->active && !b->attached) {
                b->vx *= 0.72f;
                b->vy *= 0.72f;
                normalize_ball(b, fmaxf(220.0f * s, vlen(b->vx, b->vy)));
            }
        }
    } else if (type == PU_FAST) {
        G.slowTimer = 0.0f;
        G.speedBoostTimer = 8.0f;
    } else if (type == PU_MULTI) {
        int source = -1;
        for (int i = 0; i < MAX_BALLS; i++) {
            if (G.balls[i].active && !G.balls[i].attached) { source = i; break; }
        }
        if (source < 0)
            for (int i = 0; i < MAX_BALLS; i++)
                if (G.balls[i].active) { source = i; break; }
        if (source >= 0 && G.balls[source].attached) launch_ball(&G.balls[source]);
        int made = 0;
        for (int i = 0; i < MAX_BALLS && made < 2 && source >= 0; i++) {
            if (G.balls[i].active) continue;
            Ball nb = G.balls[source];
            float speed = game_ball_speed_target() * (0.96f + made * 0.08f);
            float a = atan2f(nb.vy, nb.vx) + (made == 0 ? -0.48f : 0.48f);
            nb.vx = cosf(a) * speed;
            nb.vy = sinf(a) * speed;
            nb.attached = false;
            nb.catchOffset = nb.catchTimer = 0.0f;
            seed_ball_trail(&nb);
            G.balls[i] = nb;
            made++;
        }
    } else if (type == PU_SHIELD) {
        p->shieldTimer = 12.0f;
    } else if (type == PU_LASER) {
        p->laserTimer = 10.0f;
        p->catchTimer = 0.0f;
    } else if (type == PU_CATCH) {
        p->catchTimer = 12.0f;
        p->laserTimer = 0.0f;
    } else if (type == PU_FIRE) {
        G.fireTimer = 7.0f;
    } else if (type == PU_LIFE) {
        add_life();
    }
}

static void tick_powerups(void)
{
    Paddle *p = &G.paddle;
    for (int i = 0; i < MAX_POWERUPS; i++) {
        Powerup *u = &G.powerups[i];
        if (!u->active) continue;
        u->phase += TICK_DT * 5.0f;
        u->y += u->vy * TICK_DT;
        float w = 38.0f * G.scale;
        float h = 16.0f * G.scale;
        if (u->x + w * 0.5f >= p->x && u->x - w * 0.5f <= p->x + p->w &&
            u->y + h * 0.5f >= p->y && u->y - h * 0.5f <= p->y + p->h + 8 * G.scale) {
            game_apply_powerup(u->type);
            burst(u->x, u->y, game_capsule_is_bad(u->type) ? 0xf87171 : 0xffffff, 18,
                  120.0f * G.scale);
            popup(u->x, u->y - 18 * G.scale,
                  game_capsule_is_bad(u->type) ? 0xf87171 : 0xe0f2fe, 0, "%s",
                  POWERUP_NAMES[u->type]);
            u->active = false;
        } else if (u->y > G.playY + G.playH + 38.0f * G.scale) {
            u->active = false;
        }
    }
}

static void tick_particles(void)
{
    for (int i = 0; i < MAX_PARTICLES; i++) {
        Particle *p = &G.particles[i];
        if (!p->active) continue;
        p->life -= TICK_DT;
        if (p->life <= 0.0f) {
            p->active = false;
            continue;
        }
        p->x += p->vx * TICK_DT;
        p->y += p->vy * TICK_DT;
        p->angle += p->spin * TICK_DT;
        if (p->kind == 2) {
            p->vy -= 30.0f * G.scale * TICK_DT;
        } else if (p->kind == 1) {
            p->vx *= 0.985f;
            p->vy += 520.0f * G.scale * TICK_DT;
        } else {
            p->vx *= 0.992f;
            p->vy = p->vy * 0.992f + 68.0f * G.scale * TICK_DT;
        }
    }
    for (int i = 0; i < MAX_POPUPS; i++) {
        Popup *u = &G.popups[i];
        if (!u->active) continue;
        u->life -= TICK_DT;
        u->y -= 34.0f * G.scale * TICK_DT;
        if (u->life <= 0.0f) u->active = false;
    }
}

/* ---------- records ---------- */

static void commit_run_stats(void)
{
    if (!run_counts()) return;
    G.records.bricks += G.runBricks;
    G.records.capsules += G.runCapsules;
    G.records.seconds += (uint32_t)G.runSeconds;
    if (G.runBestCombo > G.records.bestCombo) G.records.bestCombo = G.runBestCombo;
    G.runBricks = G.runCapsules = G.runBestCombo = 0;
    G.runSeconds = 0.0f;
}

/* The run ended: with a result (game over, time up, victory) when finished,
   or abandoned from the pause menu. */
static void record_finished_run(bool finished)
{
    G.newRecord = false;
    G.recordRank = -1;
    if (run_counts()) {
        G.records.games++;
        if (finished) {
            G.recordRank = records_insert(&G.records, G.mode, G.score, G.level,
                                          G.difficulty, profile_today());
            G.newRecord = G.recordRank == 0;
        }
        commit_run_stats();
        profile_save();
    }
}

void game_abandon_run(void)
{
    if (G.state == GS_PAUSED || G.state == GS_PLAYING || G.state == GS_BALL_LOST ||
        G.state == GS_LEVEL_CLEAR) {
        if (!G.demo) record_finished_run(false);
    }
}

/* ---------- flow ---------- */

static void begin_level(void)
{
    clear_dynamic();
    reset_paddle();
    create_level();
    attach_new_ball();
}

void game_reset_to_title(void)
{
    G.state = GS_TITLE;
    G.demo = false;
    G.idleTimer = 0.0f;
    G.stateTimer = 0.0f;
    G.mode = MODE_ENDLESS;
    G.difficulty = G.settings.difficulty;
    G.level = 1;
    G.lives = 3;
    G.score = 0;
    G.displayScore = 0.0f;
    clear_dynamic();
    reset_paddle();
    memset(G.bricks, 0, sizeof G.bricks);
    G.numBricks = 0;
    attach_new_ball();
}

void game_start_run(void)
{
    layout_playfield();
    G.state = GS_PLAYING;
    if (G.player < 0 || G.player >= PLAYER_COUNT) G.player = PLAYER_YOU;
    G.controller = G.player;
    G.assisted = G.controller != PLAYER_YOU;
    G.mode = G.settings.mode;
    G.difficulty = G.settings.difficulty;
    G.score = 0;
    G.displayScore = 0.0f;
    G.level = 1;
    if (G.mode == MODE_CAMPAIGN) {
        int zone = G.startZone;
        int reachedZone = game_zone_of_level(G.records.campaignReached);
        if (zone < 0 || zone > reachedZone) zone = 0;
        G.level = 1 + zone * LEVELS_PER_ZONE;
    }
    G.lives = diff_lives();
    G.rushTime = RUSH_SECONDS;
    G.runBricks = G.runCapsules = G.runBestCombo = 0;
    G.runSeconds = 0.0f;
    G.newRecord = false;
    G.recordRank = -1;
    begin_level();
}

/* The neural lab and the player test: the procedural run on NORMAL, the
   simulation the network was trained in, regardless of saved settings. */
void game_start_level(int level)
{
    G.settings.mode = MODE_ENDLESS;
    G.settings.difficulty = DIFF_NORMAL;
    game_start_run();
    G.level = level < 1 ? 1 : level;
    begin_level();
}

static void next_level(void)
{
    if (G.mode == MODE_CAMPAIGN && G.level >= CAMPAIGN_LEVELS) {
        G.state = GS_VICTORY;
        G.stateTimer = 0.0f;
        G.overRow = OVER_AGAIN;
        if (run_counts()) G.records.victories++;
        update_high_score();
        save_high_score();
        record_finished_run(true);
        return;
    }
    G.level++;
    G.state = GS_PLAYING;
    begin_level();
}

void game_advance_level(void) { next_level(); }

void game_start_demo(void)
{
    int savedPlayer = G.player;
    Settings saved = G.settings;
    G.settings.mode = MODE_ENDLESS;
    G.settings.difficulty = DIFF_NORMAL;
    G.player = player_neural_ready() ? PLAYER_NEURAL : PLAYER_AUTOPILOT;
    game_start_run();
    G.level = 1 + (int)(fxrandf() * 6.0f);
    begin_level();
    G.player = savedPlayer;
    G.settings = saved;
    G.demo = true;
}

void game_stop_demo(void)
{
    if (!G.demo) return;
    game_reset_to_title();
}

void game_init(int w, int h, uint32_t seed)
{
    memset(&G, 0, sizeof G);
    G.W = w;
    G.H = h;
    frand_seed(seed);
    layout_playfield();
    profile_load();
    load_high_score();
    /* A best score from before the profile existed was an ENDLESS run. */
    if (G.highScore > 0 && G.records.top[MODE_ENDLESS][0].score == 0)
        (void)records_insert(&G.records, MODE_ENDLESS, G.highScore, 1, DIFF_NORMAL, 0u);
    G.soundEnabled = !G.settings.muted;
    G.player = G.settings.player;
    G.recordRank = -1;

    G.numStars = MAX_STARS;
    for (int i = 0; i < G.numStars; i++) {
        G.stars[i] = (Star){
            .x = fxrandf() * G.W,
            .y = fxrandf() * G.H,
            .brightness = (uint8_t)(70 + fxrandf() * 170),
            .phase = fxrandf() * PI * 2.0f,
            .speed = 0.7f + fxrandf() * 2.4f,
            .size = fxrandf() > 0.82f ? 2 : 1
        };
    }

    game_reset_to_title();
}

void game_resize(int w, int h)
{
    if (w <= 0 || h <= 0 || (w == G.W && h == G.H)) return;
    float ox = G.playX, oy = G.playY, ow = G.playW, oh = G.playH, os = G.scale;
    float oW = (float)G.W, oH = (float)G.H;
    G.W = w;
    G.H = h;
    layout_playfield();
    float kx = G.playW / ow, ky = G.playH / oh, ks = G.scale / os;
#define MX(v) (G.playX + ((v) - ox) * kx)
#define MY(v) (G.playY + ((v) - oy) * ky)
    for (int i = 0; i < G.numBricks; i++) {
        Brick *b = &G.bricks[i];
        b->x = MX(b->x);
        b->homeX = MX(b->homeX);
        b->w *= kx;
        b->driftAmp *= kx;
        b->y = G.playY + (b->y - oy) * ks;
        b->h *= ks;
    }
    Paddle *p = &G.paddle;
    float pc = MX(p->x + p->w * 0.5f);
    p->w *= ks;
    p->h *= ks;
    p->baseW = 116.0f * G.scale;
    p->x = clampf(pc - p->w * 0.5f, G.playX + 8 * G.scale,
                  G.playX + G.playW - p->w - 8 * G.scale);
    p->y = G.playY + G.playH - 32.0f * G.scale;
    float lowest = G.playY;
    for (int i = 0; i < G.numBricks; i++)
        if (G.bricks[i].alive && G.bricks[i].y + G.bricks[i].h > lowest)
            lowest = G.bricks[i].y + G.bricks[i].h;
    for (int i = 0; i < MAX_BALLS; i++) {
        Ball *b = &G.balls[i];
        if (!b->active) continue;
        b->radius = fmaxf(3.5f, 5.2f * G.scale);
        b->vx *= ks;
        b->vy *= ks;
        b->speed *= ks;
        b->catchOffset *= ks;
        if (b->attached) {
            place_attached(b);
        } else {
            b->x = clampf(MX(b->x), G.playX + b->radius, G.playX + G.playW - b->radius);
            b->y = MY(b->y);
            if (b->y - b->radius < lowest && b->y > G.playY) {
                for (int k = 0; k < G.numBricks; k++) {
                    const Brick *br = &G.bricks[k];
                    if (br->alive && circle_rect(b->x, b->y, b->radius, br->x, br->y, br->w, br->h)) {
                        b->y = lowest + b->radius + 1.0f;
                        b->vy = fabsf(b->vy);
                        break;
                    }
                }
            }
        }
        seed_ball_trail(b);
    }
    for (int i = 0; i < MAX_POWERUPS; i++) {
        Powerup *u = &G.powerups[i];
        if (!u->active) continue;
        u->x = MX(u->x);
        u->y = MY(u->y);
        u->vy *= ks;
    }
    for (int i = 0; i < MAX_SHOTS; i++)
        if (G.shots[i].active) {
            G.shots[i].x = MX(G.shots[i].x);
            G.shots[i].y = MY(G.shots[i].y);
        }
    for (int i = 0; i < MAX_PARTICLES; i++)
        if (G.particles[i].active) {
            G.particles[i].x = MX(G.particles[i].x);
            G.particles[i].y = MY(G.particles[i].y);
        }
    for (int i = 0; i < MAX_POPUPS; i++)
        if (G.popups[i].active) {
            G.popups[i].x = MX(G.popups[i].x);
            G.popups[i].y = MY(G.popups[i].y);
        }
    for (int i = 0; i < G.numStars; i++) {
        G.stars[i].x *= (float)w / oW;
        G.stars[i].y *= (float)h / oH;
    }
    G.mouseX *= (float)w / oW;
    G.mouseY *= (float)h / oH;
#undef MX
#undef MY
}

void game_shutdown(void)
{
    update_high_score();
    save_high_score();
}

static void tick_bricks(void)
{
    for (int i = 0; i < G.numBricks; i++) {
        Brick *b = &G.bricks[i];
        if (b->pulse > 0.0f) b->pulse = fmaxf(0.0f, b->pulse - TICK_DT * 2.8f);
        if (b->alive && b->driftAmp > 0.0f && G.state == GS_PLAYING)
            b->x = b->homeX + sinf(G.levelTimer * b->driftSpeed + b->driftPhase) * b->driftAmp;
    }
}

static void tick_paddle_effects(void)
{
    Paddle *p = &G.paddle;
    if (p->wideTimer > 0.0f) {
        p->wideTimer -= TICK_DT;
        if (p->wideTimer <= 0.0f) set_paddle_width(p->baseW);
    }
    if (p->shrinkTimer > 0.0f) {
        p->shrinkTimer -= TICK_DT;
        if (p->shrinkTimer <= 0.0f) set_paddle_width(p->baseW);
    }
    if (p->shieldTimer > 0.0f) p->shieldTimer = fmaxf(0.0f, p->shieldTimer - TICK_DT);
    if (p->laserTimer > 0.0f) p->laserTimer = fmaxf(0.0f, p->laserTimer - TICK_DT);
    if (p->catchTimer > 0.0f) {
        p->catchTimer = fmaxf(0.0f, p->catchTimer - TICK_DT);
        if (p->catchTimer <= 0.0f)
            for (int i = 0; i < MAX_BALLS; i++)
                if (G.balls[i].active && G.balls[i].attached && G.balls[i].catchTimer > 0.0f)
                    launch_ball(&G.balls[i]);
    }
    if (p->laserCooldown > 0.0f) p->laserCooldown -= TICK_DT;
    if (p->squash > 0.0f) p->squash = fmaxf(0.0f, p->squash - TICK_DT * 5.0f);
    if (G.fireTimer > 0.0f) G.fireTimer = fmaxf(0.0f, G.fireTimer - TICK_DT);
    if (G.slowTimer > 0.0f) G.slowTimer = fmaxf(0.0f, G.slowTimer - TICK_DT);
}

static void move_paddle(void)
{
    float paddleAxis = 0.0f;
    bool mouseDrive = G.controller == PLAYER_YOU && G.settings.mouse && G.mouseSeen &&
                      G.mouseIdle < 1e8f && !(G.heldControls && (G.heldLeft || G.heldRight));
    if (mouseDrive) {
        float pc = G.paddle.x + G.paddle.w * 0.5f;
        float maxStep = 1500.0f * G.scale * TICK_DT;
        float step = clampf(G.mouseX - pc, -maxStep, maxStep);
        G.paddle.x += step;
        G.paddle.moveAxis = clampf(step / (610.0f * G.scale * TICK_DT), -1.0f, 1.0f);
        if (fabsf(step) < 0.5f) G.paddle.moveAxis = 0.0f;
    } else {
        if (G.heldControls) {
            paddleAxis = (G.heldRight ? 1.0f : 0.0f) -
                         (G.heldLeft ? 1.0f : 0.0f);
            G.paddle.moveAxis = paddleAxis;
            G.paddle.intentTimer = 0.0f;
        } else if (G.paddle.intentTimer > 0.0f) {
            paddleAxis = G.paddle.moveAxis;
            G.paddle.intentTimer -= TICK_DT;
        } else {
            G.paddle.moveAxis = 0.0f;
        }
        G.paddle.x += paddleAxis * 610.0f * G.scale * TICK_DT;
    }
    G.paddle.x = clampf(G.paddle.x, G.playX + 8.0f * G.scale,
                        G.playX + G.playW - G.paddle.w - 8.0f * G.scale);
}

bool game_fire_held;

void game_tick(void)
{
    G.frameCount++;
    if (G.screenFlash > 0.0f) G.screenFlash = fmaxf(0.0f, G.screenFlash - TICK_DT * 1.9f);
    if (G.cameraShake > 0.0f) G.cameraShake = fmaxf(0.0f, G.cameraShake - 34.0f * TICK_DT);
    if (G.mouseIdle < 1e8f) G.mouseIdle += TICK_DT;
    tick_particles();

    /* Hit-stop: a few frozen frames sell an explosion. Interactive only, so
       headless games (tests, the neural lab) play out identically. */
    if (G.hitStop > 0.0f) {
        G.hitStop -= TICK_DT;
        if (!G.headless) return;
    }

    /* A pause freezes every state delay (the ball-lost wait, a computer
       player's level-clear wait): Resume continues where it stopped. */
    if (G.state != GS_PAUSED) G.stateTimer += TICK_DT;
    if (G.introTimer > 0.0f && G.state != GS_PAUSED)
        G.introTimer = fmaxf(0.0f, G.introTimer - TICK_DT);
    if (G.slowMo > 0.0f) G.slowMo = fmaxf(0.0f, G.slowMo - TICK_DT);
    if (G.state != GS_PAUSED) {
        float d = (float)G.score - G.displayScore;
        G.displayScore = fabsf(d) < 1.0f ? (float)G.score : G.displayScore + d * 0.18f;
    }

    tick_bricks();

    if (G.state == GS_PLAYING) {
        G.levelTimer += TICK_DT;
        G.runSeconds += TICK_DT;
        if (G.speedBoostTimer > 0.0f) G.speedBoostTimer = fmaxf(0.0f, G.speedBoostTimer - TICK_DT);
        if (G.comboTimer > 0.0f) {
            G.comboTimer -= TICK_DT;
            if (G.comboTimer <= 0.0f) G.combo = 0;
        }
        if (G.mode == MODE_RUSH) {
            G.rushTime -= TICK_DT;
            if (G.rushTime <= 0.0f) {
                G.rushTime = 0.0f;
                G.state = GS_GAMEOVER;
                G.overRow = OVER_AGAIN;
                update_high_score();
                save_high_score();
                record_finished_run(true);
                sound_play(SND_CLEAR, 0.6f, 0.7f);
                return;
            }
        }

        move_paddle();
        tick_paddle_effects();
        if (G.paddle.laserTimer > 0.0f && (G.controller != PLAYER_YOU || game_fire_held) &&
            !has_attached_ball())
            fire_laser();

        for (int i = 0; i < MAX_BALLS; i++)
            tick_ball(&G.balls[i]);
        tick_shots();
        tick_powerups();
        update_high_score();

        if (game_active_ball_count() == 0)
            lose_life();
        complete_level_if_needed();
    } else if (G.state == GS_LEVEL_CLEAR) {
        /* a computer player and a rush move on by themselves; you press Enter */
        if ((G.controller != PLAYER_YOU && G.stateTimer > 2.2f) ||
            (G.mode == MODE_RUSH && G.stateTimer > 1.6f))
            next_level();
    } else if (G.state == GS_BALL_LOST) {
        tick_powerups();
        if (G.stateTimer > 0.90f) {
            G.state = GS_PLAYING;
            G.stateTimer = 0.0f;
        }
    } else if (G.state == GS_TITLE) {
        G.idleTimer += TICK_DT;
        if (!G.headless && G.idleTimer > 14.0f) game_start_demo();
        else if ((G.frameCount % 11) == 0 && fxrandf() < 0.18f) {
            float x = fxr(G.playX + 80 * G.scale, G.playX + G.playW - 80 * G.scale);
            burst(x, G.playY + fxr(80, 180) * G.scale, 0x38bdf8, 2, 35.0f * G.scale);
        }
    }

    if (G.demo && (G.state == GS_GAMEOVER || G.state == GS_VICTORY || G.runSeconds > 75.0f))
        game_stop_demo();
}

void game_move_intent(float axis)
{
    G.paddle.moveAxis = axis;
    G.paddle.intentTimer = 0.135f;
    G.mouseIdle = 1e9f;                 /* the keyboard takes the paddle */
    if (G.state == GS_PLAYING) {
        nudge_launch_aim(axis * 0.075f);
        for (int i = 0; i < MAX_BALLS; i++)
            if (G.balls[i].active && G.balls[i].attached)
                place_attached(&G.balls[i]);
    }
}

void game_set_held_controls(bool available, bool left, bool right)
{
    G.heldControls = available;
    G.heldLeft = available && left;
    G.heldRight = available && right;
    if (available) {
        G.paddle.moveAxis = (G.heldRight ? 1.0f : 0.0f) -
                            (G.heldLeft ? 1.0f : 0.0f);
        G.paddle.intentTimer = 0.0f;
        if (left || right) G.mouseIdle = 1e9f;
    }
}

void game_aim(float delta) { nudge_launch_aim(delta); }

void game_center_aim(void) { G.launchAngle = 0.0f; }

static void launch_all_attached(void)
{
    for (int i = 0; i < MAX_BALLS; i++)
        if (G.balls[i].active && G.balls[i].attached)
            launch_ball(&G.balls[i]);
}

/* Space, Up, click: launch a resting ball, else fire the laser. */
void game_action_press(void)
{
    if (has_attached_ball()) launch_all_attached();
    else fire_laser();
}

void game_autopilot_tick(void)
{
    if (G.state == GS_TITLE) {
        game_start_run();
        return;
    }
    if (G.state == GS_LEVEL_CLEAR) {
        next_level();
        return;
    }
    if (G.state == GS_GAMEOVER || G.state == GS_VICTORY) {
        game_start_run();
        return;
    }

    if (G.state != GS_PLAYING && G.state != GS_BALL_LOST) return;

    Ball *target = NULL;
    for (int i = 0; i < MAX_BALLS; i++) {
        if (!G.balls[i].active) continue;
        if (!target || G.balls[i].y > target->y) target = &G.balls[i];
    }
    float tx = target ? target->x : (G.playX + G.playW * 0.5f);
    float pc = G.paddle.x + G.paddle.w * 0.5f;
    if (tx < pc - 8.0f * G.scale) game_move_intent(-1.0f);
    else if (tx > pc + 8.0f * G.scale) game_move_intent(1.0f);
    if (target && target->attached) launch_ball(target);
}

/* Where a ball moving at (vx, vy) from (x, y) crosses height `ty`, bouncing off
   the side walls (bricks ignored), and in how many seconds; -1 if not heading
   down. */
static float predict_x(const Ball *b, float ty, float *seconds)
{
    *seconds = -1.0f;
    if (b->attached || b->vy <= 1.0f) return b->x;
    float t = (ty - b->y) / b->vy;
    if (t < 0.0f) t = 0.0f;
    *seconds = t;
    float lo = G.playX + b->radius, span = G.playW - 2.0f * b->radius;
    if (span <= 1.0f) return b->x;
    float u = fmodf(b->x + b->vx * t - lo, 2.0f * span);
    if (u < 0.0f) u += 2.0f * span;
    return lo + (u > span ? 2.0f * span - u : u);
}

/* Everything relative to the playfield: x as -1..1 across it, y as 0..1 down
   it, speeds over the level's target speed. The two most urgent balls come
   first (descending, soonest to arrive), then the remaining bricks as eight
   column bins plus their extent, then the nearest capsule and the timers. */
void game_policy_features(float out[POLICY_FEATURES])
{
    float s = G.scale > 0.0f ? G.scale : 1.0f;
    float hw = G.playW * 0.5f, cx0 = G.playX + hw;
    float speed = fmaxf(game_ball_speed_target(), 1.0f);
    const Paddle *p = &G.paddle;
    float pc = p->x + p->w * 0.5f;
    int i = 0;
    out[i++] = (pc - cx0) / hw;
    out[i++] = p->w / G.playW;

    /* rank balls: descending ones by arrival time, then the rest by height */
    int order[MAX_BALLS], n = 0;
    float key[MAX_BALLS];
    for (int b = 0; b < MAX_BALLS; b++) {
        const Ball *ball = &G.balls[b];
        if (!ball->active) continue;
        float t;
        (void)predict_x(ball, p->y, &t);
        key[n] = t >= 0.0f ? t : 100.0f + (G.playY + G.playH - ball->y) / G.playH;
        order[n++] = b;
    }
    for (int a = 1; a < n; a++)
        for (int b = a; b > 0 && key[b] < key[b - 1]; b--) {
            float tk = key[b]; key[b] = key[b - 1]; key[b - 1] = tk;
            int to = order[b]; order[b] = order[b - 1]; order[b - 1] = to;
        }
    for (int slot = 0; slot < 2; slot++) {
        if (slot < n) {
            const Ball *b = &G.balls[order[slot]];
            float t;
            float px = predict_x(b, p->y, &t);
            out[i++] = 1.0f;
            out[i++] = (b->x - cx0) / hw;
            out[i++] = (b->y - G.playY) / G.playH;
            out[i++] = b->vx / speed;
            out[i++] = b->vy / speed;
            out[i++] = (px - pc) / hw;
            out[i++] = t >= 0.0f ? fminf(t, 3.0f) / 3.0f : 1.0f;
            out[i++] = b->attached ? 1.0f : 0.0f;
        } else {
            for (int k = 0; k < 8; k++) out[i++] = 0.0f;
        }
    }

    float bins[8] = { 0 }, total = 0.0f, lowest = G.playY, sumx = 0.0f;
    for (int b = 0; b < G.numBricks; b++) {
        const Brick *br = &G.bricks[b];
        if (!br->alive || br->type == BRICK_METAL) continue;
        float bx = br->x + br->w * 0.5f;
        int bin = (int)((bx - G.playX) / G.playW * 8.0f);
        if (bin < 0) bin = 0;
        if (bin > 7) bin = 7;
        float weight = (float)br->hits;
        bins[bin] += weight;
        total += weight;
        sumx += bx * weight;
        if (br->y + br->h > lowest) lowest = br->y + br->h;
    }
    for (int b = 0; b < 8; b++) out[i++] = total > 0.0f ? bins[b] / total : 0.0f;
    out[i++] = total > 0.0f ? (sumx / total - cx0) / hw : 0.0f;
    out[i++] = (lowest - G.playY) / G.playH;
    out[i++] = fminf(total / 120.0f, 1.5f);

    const Powerup *near = NULL;
    for (int u = 0; u < MAX_POWERUPS; u++) {
        const Powerup *pu = &G.powerups[u];
        if (pu->active && (!near || pu->y > near->y)) near = pu;
    }
    /* The network knows the four original capsules; later ones read as the
       last of them. */
    int nearType = near ? (near->type < PU_SHIELD ? near->type : PU_SHIELD) : 0;
    out[i++] = near ? 1.0f : 0.0f;
    out[i++] = near ? (near->x - pc) / hw : 0.0f;
    out[i++] = near ? (near->y - G.playY) / G.playH : 0.0f;
    out[i++] = near ? (float)nearType / (float)PU_SHIELD : 0.0f;
    out[i++] = G.paddle.wideTimer > 0.0f ? 1.0f : 0.0f;
    out[i++] = G.paddle.shieldTimer > 0.0f ? 1.0f : 0.0f;
    out[i++] = G.speedBoostTimer > 0.0f ? 1.0f : 0.0f;
    out[i++] = (float)(n > 2 ? n - 2 : 0) / 3.0f;
    out[i++] = speed / s / 610.0f;
    if (i != POLICY_FEATURES) abort();       /* the contract and this list must agree */
}

float game_action_offset(int action)
{
    if (action < 0 || action >= POLICY_ACTIONS) action = POLICY_ACTIONS / 2;
    return NEURAL_MAX_OFFSET * (2.0f * (float)action / (float)(POLICY_ACTIONS - 1) - 1.0f);
}

/* Moves the paddle so the most urgent ball meets it at the chosen strike
   point. With no ball falling toward the paddle it waits under the ball. */
void game_apply_action(int action)
{
    const Paddle *p = &G.paddle;
    float pc = p->x + p->w * 0.5f, target = pc;
    const Ball *urgent = NULL;
    float soonest = 1e9f;
    for (int i = 0; i < MAX_BALLS; i++) {
        const Ball *b = &G.balls[i];
        if (!b->active) continue;
        float t;
        float x = predict_x(b, p->y, &t);
        float k = t >= 0.0f ? t : 100.0f + (G.playY + G.playH - b->y) / G.playH;
        if (k < soonest) { soonest = k; urgent = b; target = x; }
    }
    if (urgent && !urgent->attached && urgent->vy > 1.0f)
        target -= game_action_offset(action) * p->w * 0.5f;
    float dead = 3.0f * G.scale;
    game_set_held_controls(true, target < pc - dead, target > pc + dead);
    if (G.state == GS_PLAYING && G.stateTimer >= NEURAL_LAUNCH_DELAY)
        launch_all_attached();
}

void game_force_level_clear(void)
{
    if (G.state == GS_TITLE) game_start_run();
    for (int i = 0; i < G.numBricks; i++)
        if (G.bricks[i].type != BRICK_METAL)
            G.bricks[i].alive = false;
    G.state = GS_LEVEL_CLEAR;
    G.stateTimer = 0.0f;
    compute_tally();
    G.score += 1234;
}

void game_force_gameover(void)
{
    G.state = GS_GAMEOVER;
    G.lives = 0;
    G.stateTimer = 0.0f;
    update_high_score();
    save_high_score();
}

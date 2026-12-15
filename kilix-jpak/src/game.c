/* Game flow: menus, the play loop, Kilix's life cycle, scoring, progress,
 * camera and effects.  Physics lives in physics.c, enemies and pickups in
 * entities.c and bosses in boss.c. */
#include "kilix_jpak.h"

#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

GameState G;

#define LATCH_TIME .30f
#define SHOOT_COOLDOWN .20f
#define HURT_IFRAMES 1.25f
#define DEMO_SECONDS 45.0f
#define IDLE_TO_DEMO 16.0f

float clampf(float value, float low, float high)
{
    return value < low ? low : value > high ? high : value;
}

static uint32_t xorshift(uint32_t *s)
{
    uint32_t x = *s ? *s : 0x9e3779b9u;
    x ^= x << 13; x ^= x >> 17; x ^= x << 5;
    *s = x;
    return x;
}

/* Simulation randomness: reproducible from the seed. */
float frand(void)
{
    return (xorshift(&G.rng) >> 8) * (1.0f / 16777216.0f);
}

/* Cosmetic randomness (particles, shake) never feeds back into play. */
float fxrand(void)
{
    return (xorshift(&G.fx_rng) >> 8) * (1.0f / 16777216.0f);
}

int game_difficulty_hearts(void)
{
    static const int hearts[DIFF_COUNT] = {5, 3, 2};
    return hearts[G.settings.difficulty < 0 || G.settings.difficulty >= DIFF_COUNT
                  ? DIFF_NORMAL : G.settings.difficulty];
}

static int difficulty_lives(void)
{
    static const int lives[DIFF_COUNT] = {5, 3, 2};
    return lives[G.settings.difficulty < 0 || G.settings.difficulty >= DIFF_COUNT
                 ? DIFF_NORMAL : G.settings.difficulty];
}

void game_apply_settings(void)
{
    sound_set_volume(G.settings.volume / 10.0f, G.settings.sfx, G.settings.music);
}

void game_set_view(int width, int height)
{
    G.W = width; G.H = height;
    int scale = (int)lroundf((float)height / 250.0f);
    if (scale < 1) scale = 1;
    while (scale > 1 && width / scale < 300) scale--;
    G.pixel_scale = scale;
    G.view_w = width / scale;
    G.view_h = height / scale;
    if (G.view_w > 640) G.view_w = 640;
    if (G.view_h > 400) G.view_h = 400;
}

void game_init(int width, int height, uint32_t seed)
{
    memset(&G, 0, sizeof G);
    G.rng = seed ? seed : 1u;
    G.fx_rng = seed * 2654435761u + 17u;
    if (!G.fx_rng) G.fx_rng = 7u;
    game_set_view(width, height);
    profile_load();
    G.state = GS_TITLE;
    G.hover = -1;
    G.checkpoint_ent = -1;
    G.lives = difficulty_lives();
    game_apply_settings();
}

void game_shutdown(void)
{
    if (G.profile_dirty) profile_save();
    sound_jet(false, 0);
    bot_shutdown();
}

bool game_level_unlocked(int index)
{
    if (index < 0 || index >= LEVEL_COUNT) return false;
    if (level_is_secret(index)) {
        int world = index / LEVELS_PER_WORLD;
        int found = 0;
        for (int k = 0; k < 3; k++) {
            uint8_t m = G.profile.level[world * LEVELS_PER_WORLD + k].relics;
            for (int b = 0; b < RELICS_PER_LEVEL; b++) if (m & (1u << b)) found++;
        }
        return found >= 9;
    }
    return index <= G.profile.unlocked;
}

/* ------------------------------------------------------------ effects */

void game_spawn_particles(float x, float y, int count, int kind,
                          uint32_t color, float speed, float life)
{
    if (G.headless) return;
    if (!G.settings.particles) count = (count + 2) / 3;
    for (int n = 0; n < count; n++) {
        Particle *p = NULL;
        for (int i = 0; i < MAX_PARTICLES; i++)
            if (!G.parts[i].active) { p = &G.parts[i]; break; }
        if (!p) return;
        float a = fxrand() * 6.2831853f;
        float s = speed * (.35f + .65f * fxrand());
        memset(p, 0, sizeof *p);
        p->active = true;
        p->x = x; p->y = y;
        p->vx = cosf(a) * s;
        p->vy = sinf(a) * s;
        p->life = p->max_life = life * (.6f + .4f * fxrand());
        p->kind = kind;
        p->color = color;
        p->size = kind == PART_SMOKE ? 2.5f + fxrand() * 2.5f
                : kind == PART_DEBRIS ? 1.5f + fxrand() * 1.5f
                : kind == PART_GLOW ? 1.5f + fxrand()
                : 1.0f + fxrand();
        p->gravity = kind == PART_DEBRIS ? 500.0f
                   : kind == PART_DUST ? 60.0f
                   : kind == PART_SPARK ? 240.0f
                   : kind == PART_SMOKE ? -30.0f
                   : kind == PART_BUBBLE ? -40.0f : 0.0f;
    }
}

static void particles_step(float dt)
{
    for (int i = 0; i < MAX_PARTICLES; i++) {
        Particle *p = &G.parts[i];
        if (!p->active) continue;
        p->life -= dt;
        if (p->life <= 0) { p->active = false; continue; }
        p->vy += p->gravity * dt;
        float drag = p->kind == PART_SMOKE ? 2.5f : p->kind == PART_FLAME ? 4.0f : .8f;
        p->vx -= p->vx * drag * dt;
        p->vy -= p->vy * (p->kind == PART_DEBRIS ? .2f : drag) * dt;
        p->x += p->vx * dt;
        p->y += p->vy * dt;
    }
    for (int i = 0; i < MAX_POPUPS; i++) {
        Popup *u = &G.popups[i];
        if (!u->active) continue;
        u->life -= dt;
        u->y -= 22 * dt;
        if (u->life <= 0) u->active = false;
    }
}

void game_popup(float x, float y, const char *text, uint32_t color)
{
    if (G.headless) return;
    Popup *best = &G.popups[0];
    for (int i = 0; i < MAX_POPUPS; i++) {
        if (!G.popups[i].active) { best = &G.popups[i]; break; }
        if (G.popups[i].life < best->life) best = &G.popups[i];
    }
    best->active = true;
    best->x = x; best->y = y;
    best->life = 1.0f;
    best->color = color;
    snprintf(best->text, sizeof best->text, "%s", text);
}

void game_shake(float amount)
{
    if (!G.settings.shake) amount *= .25f;
    if (amount > G.cam.shake) G.cam.shake = amount;
}

void game_add_score(int points, float x, float y)
{
    G.score += points;
    if (points >= 100) {
        char text[16];
        snprintf(text, sizeof text, "%d", points);
        game_popup(x, y, text, points >= 500 ? 0xfde047 : 0xf8fafc);
    }
}

static void banner(const char *text, float seconds)
{
    snprintf(G.banner, sizeof G.banner, "%s", text);
    G.banner_timer = seconds;
}

/* ------------------------------------------------------------ flow */

static void set_state(int state)
{
    G.prev_state = G.state;
    G.state = state;
    G.state_timer = 0;
    G.menu_anim = 0;
    G.hover = -1;
    G.transition = G.headless ? 0.0f : 1.0f;
    if (state != GS_PLAY) sound_jet(false, 0);
}

void game_goto(int state)
{
    if (state == GS_TITLE) {
        G.demo = false;
        G.idle_timer = 0;
        sound_music(0);
    } else if (state == GS_MAP) {
        sound_music(0);
        if (G.prev_state != GS_SETTINGS) {
            int sel = G.level_index;
            if (sel < 0 || sel >= LEVEL_COUNT) sel = 0;
            G.map_world = sel / LEVELS_PER_WORLD;
            G.map_sel = sel % LEVELS_PER_WORLD;
        }
    }
    set_state(state);
}

static void place_player_at(float x, float y)
{
    phys_player_reset(&G.player, x, y);
    G.cam.look = 0;
}

static void snap_camera(void)
{
    const Player *p = &G.player;
    float lw = (float)(G.level.w * TILE), lh = (float)(G.level.h * TILE);
    G.cam.x = p->x + PW * .5f - G.view_w * .5f;
    G.cam.y = p->y + PH * .5f - G.view_h * .55f;
    if (lw <= G.view_w) G.cam.x = (lw - G.view_w) * .5f;
    else G.cam.x = clampf(G.cam.x, 0, lw - G.view_w);
    if (lh <= G.view_h) G.cam.y = (lh - G.view_h) * .5f;
    else G.cam.y = clampf(G.cam.y, 0, lh - G.view_h);
}

void game_start_level(int index)
{
    char error[160];
    if (!level_parse(index, &G.level, error, sizeof error)) {
        fprintf(stderr, "kilix-jpak: %s\n", error);
        G.quit = true;
        return;
    }
    G.level_index = index;
    phys_tiles_reset(&G.level, &G.ts);
    memset(G.shots, 0, sizeof G.shots);
    memset(G.parts, 0, sizeof G.parts);
    memset(G.popups, 0, sizeof G.popups);
    memset(&G.boss, 0, sizeof G.boss);
    G.max_hearts = game_difficulty_hearts();
    G.hearts = G.max_hearts;
    G.bolts_level = G.relics_level = G.secrets_level = G.kills_level = 0;
    G.relic_mask = G.secret_mask = 0;
    G.deaths_level = 0;
    G.level_time = 0;
    G.shoot_cd = G.hurt_timer = G.dead_timer = G.hitstop = 0;
    G.dead = false;
    G.exit_open = G.level.kind != LK_BOSS;
    G.level_done = false;
    G.exit_timer = 0;
    G.banner_timer = 0;
    G.flash = 0;
    G.run_score_at_level_start = G.score;
    G.checkpoint_x = (float)(G.level.spawn_x * TILE + (TILE - PW) / 2);
    G.checkpoint_y = (float)((G.level.spawn_y + 1) * TILE - PH);
    G.checkpoint_ent = -1;
    place_player_at(G.checkpoint_x, G.checkpoint_y);
    ents_spawn_all();
    snap_camera();
    G.cam.shake = 0;
    render_level_changed();
    sound_music(G.level.kind == LK_BOSS ? 5 : G.level.world + 1);
    set_state(GS_INTRO);
}

static void respawn_at_checkpoint(void)
{
    place_player_at(G.checkpoint_x, G.checkpoint_y);
    G.dead = false;
    G.hurt_timer = 1.0f;
    G.shoot_cd = 0;
    /* hostile shots are cleared so a respawn is never an ambush */
    for (int i = 0; i < MAX_SHOTS; i++) if (G.shots[i].hostile) G.shots[i].active = false;
    snap_camera();
    G.transition = G.headless ? 0.0f : .6f;
    game_spawn_particles(G.player.x + PW / 2, G.player.y + PH / 2, 18,
                         PART_GLOW, 0x67e8f9, 70, .6f);
}

void game_kill_player(const char *why)
{
    (void)why;
    if (G.dead || G.state != GS_PLAY) return;
    G.dead = true;
    G.dead_timer = 1.5f;
    G.hearts = 0;
    G.deaths_level++;
    G.profile.total_deaths++;
    G.player.vx = 0;
    G.player.vy = -180;
    sound_play(SFX_HURT, .9f, .8f);
    sound_jet(false, 0);
    game_shake(7);
    G.hitstop = .12f;
    game_spawn_particles(G.player.x + PW / 2, G.player.y + PH / 2, 30,
                         PART_SPARK, 0xfb923c, 160, .8f);
}

void game_hurt(const char *why)
{
    if (G.dead || G.hurt_timer > 0 || G.state != GS_PLAY) return;
    G.hearts--;
    if (G.hearts <= 0) { game_kill_player(why); return; }
    G.hurt_timer = HURT_IFRAMES;
    G.player.vy = -230;
    G.player.vx = (float)-G.player.facing * 140;
    G.player.grounded = false;
    G.player.jet_ready = false;
    sound_play(SFX_HURT, .8f, 1.0f);
    game_shake(4);
    G.hitstop = .06f;
    G.flash = .25f;
    G.flash_color = 0xef4444;
    game_spawn_particles(G.player.x + PW / 2, G.player.y + PH / 2, 12,
                         PART_SPARK, 0xfde68a, 120, .5f);
}

/* Falling out of the world or into plasma: one heart, back to the beacon. */
static void fall_out(void)
{
    if (G.dead) return;
    if (G.hearts <= 1) { game_kill_player("fell"); return; }
    G.hearts--;
    G.deaths_level++;
    sound_play(SFX_HURT, .8f, .7f);
    game_shake(3);
    respawn_at_checkpoint();
}

static void record_level_result(void)
{
    if (G.practice || G.demo || G.headless) return;
    LevelRecord *r = &G.profile.level[G.level_index];
    r->cleared = true;
    r->relics |= G.relic_mask;
    r->secrets |= G.secret_mask;
    int ms = (int)(G.level_time * 1000.0f);
    G.new_record = r->best_time_ms == 0 || ms < r->best_time_ms;
    if (G.new_record) r->best_time_ms = ms;
    if (G.bolts_level > r->best_bolts) r->best_bolts = G.bolts_level;
    G.profile.total_clears++;
    if (G.level.kind == LK_BOSS) G.profile.bosses++;
    int next = level_campaign_next(G.level_index);
    if (!level_is_secret(G.level_index) && next > G.profile.unlocked)
        G.profile.unlocked = next;
    if (G.score > G.profile.high_score) G.profile.high_score = G.score;
    G.profile_dirty = true;
    profile_save();
    G.profile_dirty = false;
}

static void finish_level(void)
{
    if (G.level_done) return;
    G.level_done = true;
    sound_jet(false, 0);
    sound_play(SFX_EXIT, .8f, 1.0f);
    /* time bonus: par of 6 s per screen of level width */
    float par = (float)(G.level.w * TILE) / 320.0f * 9.0f + 20.0f;
    if (G.level.kind == LK_BOSS) par = 90.0f;
    int time_bonus = (int)((par - G.level_time) * 20.0f);
    if (time_bonus < 0) time_bonus = 0;
    G.clear_bonus_time = time_bonus;
    G.clear_bonus_relics = G.relics_level == RELICS_PER_LEVEL ? 2000 : 0;
    G.clear_bonus_bolts = G.level.bolt_total > 0 && G.bolts_level == G.level.bolt_total ? 1000 : 0;
    G.score += 1000 + time_bonus + G.clear_bonus_relics + G.clear_bonus_bolts;
    G.profile.total_bolts += G.bolts_level;
    record_level_result();
    set_state(GS_RESULTS);
    sound_play(SFX_CLEAR, .8f, 1.0f);
}

void game_force_clear(void)
{
    if (G.state == GS_INTRO) set_state(GS_PLAY);
    finish_level();
}

static void begin_next_after_results(void)
{
    if (G.demo) { game_goto(GS_TITLE); return; }
    if (G.practice || level_is_secret(G.level_index)) { game_goto(GS_MAP); return; }
    int next = level_campaign_next(G.level_index);
    if (next < 0) {
        G.profile.victories++;
        G.profile_dirty = true;
        if (!G.headless) profile_save();
        set_state(GS_VICTORY);
        sound_music(6);
        sound_play(SFX_VICTORY, .9f, 1.0f);
        return;
    }
    game_start_level(next);
}

/* The attract demo cycles through a few showcase stages. */
static int demo_level(void)
{
    static const int pool[] = {0, 5, 10, 1, 15, 11};
    int n = (int)(sizeof pool / sizeof pool[0]);
    return pool[((G.demo_next % n) + n) % n];
}

void game_start_demo(void)
{
    G.demo = true;
    G.practice = false;
    G.score = 0;
    G.lives = 3;
    bot_reset();
    game_start_level(demo_level());
    G.demo_next++;
    sound_music(-1);
}

static void new_run(int index)
{
    G.score = 0;
    G.lives = difficulty_lives();
    G.bolts = 0;
    G.demo = false;
    game_start_level(index);
}

/* ------------------------------------------------------------ input */

void game_set_held(bool available, bool left, bool right, bool up, bool down,
                   bool jump, bool shoot)
{
    G.held_controls = available;
    G.k_left = left; G.k_right = right; G.k_up = up; G.k_down = down;
    G.k_jump = jump; G.k_shoot = shoot;
}

void game_set_pad(bool left, bool right, bool up, bool down, bool jump,
                  bool shoot)
{
    G.pad_left = left; G.pad_right = right; G.pad_up = up; G.pad_down = down;
    G.pad_jump = jump; G.pad_shoot = shoot;
}

static void latch_key(int key)
{
    if (G.held_controls) return;
    switch (key) {
    case KEY_LEFT: case 'a': G.l_left = LATCH_TIME; G.l_right = 0; break;
    case KEY_RIGHT: case 'd': G.l_right = LATCH_TIME; G.l_left = 0; break;
    case KEY_UP: case 'w': G.l_up = LATCH_TIME; break;
    case KEY_DOWN: case 's': G.l_down = LATCH_TIME; break;
    case ' ': case 'z': case 'k': G.l_jump = LATCH_TIME; break;
    case 'x': case 'j': G.l_shoot = LATCH_TIME; break;
    default: break;
    }
}

static void build_input(float dt)
{
    Input *in = &G.in;
    if (G.scripted) return;
    if (G.demo) { bot_think(in); return; }
    G.l_left -= dt; G.l_right -= dt; G.l_up -= dt; G.l_down -= dt;
    G.l_jump -= dt; G.l_shoot -= dt;
    bool jump = G.k_jump || G.l_jump > 0 || G.pad_jump;
    bool shoot = G.k_shoot || G.l_shoot > 0 || G.pad_shoot || G.mouse_fire;
    in->left = G.k_left || G.l_left > 0 || G.pad_left;
    in->right = G.k_right || G.l_right > 0 || G.pad_right;
    in->up = G.k_up || G.l_up > 0 || G.pad_up;
    in->down = G.k_down || G.l_down > 0 || G.pad_down;
    in->jump_pressed = jump && !G.prev_jump;
    in->shoot_pressed = shoot && !G.prev_shoot;
    in->jump = jump;
    in->shoot = shoot;
    G.prev_jump = jump;
    G.prev_shoot = shoot;
    in->aim_valid = G.settings.mouse_aim && G.mouse_seen && G.mouse_fire;
    if (in->aim_valid) {
        in->aim_x = G.cam.x + G.mouse_x;
        in->aim_y = G.cam.y + G.mouse_y;
    }
}

/* ------------------------------------------------------------ play */

static void camera_step(float dt)
{
    const Player *p = &G.player;
    Camera *c = &G.cam;
    float lw = (float)(G.level.w * TILE), lh = (float)(G.level.h * TILE);
    float look_target = (float)p->facing * G.view_w * .10f;
    if (fabsf(p->vx) < 20) look_target *= .5f;
    c->look += (look_target - c->look) * clampf(dt * 2.2f, 0, 1);
    float tx = p->x + PW * .5f - G.view_w * .5f + c->look;
    float ty = p->y + PH * .5f - G.view_h * .55f;
    const Boss *b = &G.boss;
    if (G.level.kind == LK_BOSS && b->active && !b->defeated) {
        /* frame Kilix and the guardian together, Kilix kept well inside */
        float pcx = p->x + PW * .5f, pcy = p->y + PH * .5f;
        float fx = pcx + (b->x + b->w * .5f - pcx) * .4f;
        float fy = pcy + (b->y + b->h * .5f - pcy) * .5f;
        tx = clampf(fx - G.view_w * .5f, pcx - G.view_w * .8f, pcx - G.view_w * .2f);
        ty = clampf(fy - G.view_h * .5f, pcy - G.view_h * .8f, pcy - G.view_h * .25f);
    }
    c->x += (tx - c->x) * clampf(dt * 7.0f, 0, 1);
    float dz = G.view_h * .16f;
    float off = ty - c->y;
    if (p->grounded || p->in_water) c->y += off * clampf(dt * 4.5f, 0, 1);
    else if (off > dz) c->y += (off - dz) * clampf(dt * 8.0f, 0, 1);
    else if (off < -dz) c->y += (off + dz) * clampf(dt * 8.0f, 0, 1);
    if (lw <= G.view_w) c->x = (lw - G.view_w) * .5f;
    else c->x = clampf(c->x, 0, lw - G.view_w);
    if (lh <= G.view_h) c->y = (lh - G.view_h) * .5f;
    else c->y = clampf(c->y, 0, lh - G.view_h);
    c->shake -= dt * 14.0f;
    if (c->shake < 0) c->shake = 0;
    c->shake_x = (fxrand() - .5f) * c->shake * 2;
    c->shake_y = (fxrand() - .5f) * c->shake * 2;
}

static void check_secrets(void)
{
    const Player *p = &G.player;
    int x0 = (int)floorf(p->x / TILE), x1 = (int)floorf((p->x + PW - 1) / TILE);
    int y0 = (int)floorf(p->y / TILE), y1 = (int)floorf((p->y + PH - 1) / TILE);
    for (int ty = y0; ty <= y1; ty++)
        for (int tx = x0; tx <= x1; tx++) {
            if (tx < 0 || ty < 0 || tx >= G.level.w || ty >= G.level.h) continue;
            int id = G.level.secret_id[ty][tx];
            if (!id) continue;
            uint8_t bit = (uint8_t)(1u << (id - 1));
            if (G.secret_mask & bit) continue;
            G.secret_mask |= bit;
            G.secrets_level++;
            sound_play(SFX_SECRET, .8f, 1.0f);
            game_popup(p->x + PW / 2, p->y - 6, "SECRET!", 0xc4b5fd);
            game_add_score(250, p->x, p->y - 16);
            banner("SECRET AREA FOUND", 1.6f);
        }
}

static void trigger_crumble(void)
{
    const Player *p = &G.player;
    if (!p->grounded || p->riding >= 0) return;
    int ty = (int)floorf((p->y + PH + .5f) / TILE);
    int x0 = (int)floorf(p->x / TILE), x1 = (int)floorf((p->x + PW - .01f) / TILE);
    for (int tx = x0; tx <= x1; tx++) {
        if (tx < 0 || ty < 0 || tx >= G.level.w || ty >= G.level.h) continue;
        if (G.level.t[ty][tx] == T_CRUMBLE && G.ts.state[ty][tx] == 0) {
            G.ts.state[ty][tx] = 1;
            G.ts.timer[ty][tx] = .42f;
            game_spawn_particles((float)(tx * TILE + 8), (float)(ty * TILE + 2), 4,
                                 PART_DUST, 0xa8a29e, 30, .4f);
        }
    }
}

static void fire(void)
{
    Player *p = &G.player;
    const Input *in = &G.in;
    float cx = p->x + PW * .5f, cy = p->y + 6;
    float vx = (float)p->facing, vy = 0;
    if (in->aim_valid) {
        float dx = in->aim_x - cx, dy = in->aim_y - cy;
        float len = sqrtf(dx * dx + dy * dy);
        if (len > 4) { vx = dx / len; vy = dy / len; }
        if (vx > .2f) p->facing = 1;
        else if (vx < -.2f) p->facing = -1;
    } else if (in->up && !in->left && !in->right) {
        vx = 0; vy = -1;
    } else if (in->down && !p->grounded && !in->left && !in->right) {
        vx = 0; vy = 1;
    } else if (in->up) {
        vx = (float)p->facing * .7071f; vy = -.7071f;
    }
    shot_fire(cx + vx * 7, cy + vy * 7, vx * 340, vy * 340, false, 0);
    sound_play(SFX_SHOOT, .45f, .95f + fxrand() * .1f);
    game_spawn_particles(cx + vx * 9, cy + vy * 9, 3, PART_SPARK, 0x67e8f9, 60, .15f);
    p->vx -= vx * 18;
}

static void play_step(float dt)
{
    Player *p = &G.player;
    Input *in = &G.in;
    build_input(dt);
    if (G.hitstop > 0) { G.hitstop -= dt; return; }
    G.level_time += dt;
    if (G.hurt_timer > 0) G.hurt_timer -= dt;
    if (G.banner_timer > 0) G.banner_timer -= dt;
    if (G.flash > 0) G.flash -= dt;
    phys_tiles_step(&G.level, &G.ts, dt);

    ents_step(dt);            /* moves lifts first so the player rides them */
    if (G.level.kind == LK_BOSS) boss_step(dt);

    if (G.dead) {
        G.dead_timer -= dt;
        p->vy += 900 * dt;
        p->y += p->vy * dt;
        if (G.dead_timer <= 0) {
            G.lives--;
            if (G.lives < 0) {
                G.lives = 0;
                if (G.score > G.profile.high_score && !G.practice && !G.demo) {
                    G.profile.high_score = G.score;
                    G.profile_dirty = true;
                    if (!G.headless) profile_save();
                }
                set_state(GS_GAMEOVER);
                sound_play(SFX_GAMEOVER, .8f, 1.0f);
                sound_music(-1);
                return;
            }
            G.hearts = G.max_hearts;
            respawn_at_checkpoint();
        }
        shots_step(dt);
        camera_step(dt);
        return;
    }

    PhysEvents ev;
    phys_player_step(&G.level, &G.ts, G.movers, G.mover_count, p, in, dt, &ev);

    /* juice */
    p->anim += dt * (p->grounded ? fabsf(p->vx) / 18.0f : 6.0f);
    p->squash += (0 - p->squash) * clampf(dt * 12, 0, 1);
    if (ev.jumped) {
        sound_play(SFX_JUMP, .45f, 1.0f);
        p->squash = -.25f;
        game_spawn_particles(p->x + PW / 2, p->y + PH, 5, PART_DUST, 0xd6d3d1, 40, .35f);
        if (p->in_water) game_spawn_particles(p->x + PW / 2, p->y + PH, 6, PART_BUBBLE, 0xa5f3fc, 30, .8f);
    }
    if (ev.landed && ev.land_speed > 150) {
        p->squash = clampf(ev.land_speed / 900.0f, .12f, .4f);
        sound_play(SFX_LAND, clampf(ev.land_speed / 600.0f, .15f, .5f), 1.0f);
        game_spawn_particles(p->x + PW / 2, p->y + PH, 4 + (int)(ev.land_speed / 80),
                             PART_DUST, 0xd6d3d1, 50, .4f);
        if (ev.land_speed > 380) game_shake(1.5f);
    }
    if (ev.sprung) {
        sound_play(SFX_SPRING, .6f, 1.0f);
        p->squash = -.35f;
        game_spawn_particles(p->x + PW / 2, p->y + PH, 8, PART_SPARK, 0x7dd3fc, 90, .4f);
    }
    if (ev.splashed) {
        sound_play(SFX_SPLASH, .5f, 1.0f);
        game_spawn_particles(p->x + PW / 2, p->y + PH, 12, PART_BUBBLE, 0xa5f3fc, 80, .7f);
    }
    if (p->jetting) {
        if (fxrand() < .9f)
            game_spawn_particles(p->x + (p->facing > 0 ? 1.0f : PW - 1.0f), p->y + PH - 1, 1,
                                 PART_FLAME, 0xfb923c, 30, .28f);
        for (int i = 0; i < MAX_PARTICLES; i++) {
            /* flame shoots down */
            Particle *q = &G.parts[i];
            if (q->active && q->kind == PART_FLAME && q->life > q->max_life - dt * 1.5f)
                q->vy = 110 + fxrand() * 60;
        }
        if (fxrand() < .25f)
            game_spawn_particles(p->x + PW / 2, p->y + PH + 3, 1, PART_SMOKE, 0x78716c, 20, .7f);
    }
    sound_jet(p->jetting, p->jet_ramp);
    if (p->in_water && fxrand() < .04f)
        game_spawn_particles(p->x + PW / 2, p->y + 3, 1, PART_BUBBLE, 0xa5f3fc, 10, 1.0f);

    trigger_crumble();
    check_secrets();

    /* shooting: tap or hold for auto-fire */
    if (G.shoot_cd > 0) G.shoot_cd -= dt;
    if ((in->shoot_pressed || in->shoot) && G.shoot_cd <= 0) {
        fire();
        G.shoot_cd = in->shoot_pressed ? SHOOT_COOLDOWN : SHOOT_COOLDOWN * 1.35f;
    }

    shots_step(dt);

    if (phys_rect_touches(&G.level, p->x + 2, p->y + 6, PW - 4, PH - 6, T_LIQUID)) {
        game_spawn_particles(p->x + PW / 2, p->y + PH, 20, PART_SPARK, 0xfdba74, 140, .6f);
        sound_play(SFX_SPLASH, .7f, .6f);
        fall_out();
    } else if (phys_hazard(&G.level, &G.ts, p->x + 1, p->y + 1, PW - 2, PH - 2)) {
        game_hurt("hazard");
    }
    if (p->y > (float)(G.level.h * TILE) + 32) fall_out();

    /* the exit gate */
    if (G.exit_open && !G.level_done) {
        float ex = (float)(G.level.exit_x * TILE) - 4, ey = (float)(G.level.exit_y * TILE) - 16;
        if (p->x < ex + 24 && p->x + PW > ex && p->y < ey + 32 && p->y + PH > ey) {
            G.exit_timer += dt;
            if (G.exit_timer > .05f) finish_level();
        }
    }
    camera_step(dt);
}

/* ------------------------------------------------------------ tick */

void game_tick(void)
{
    float dt = TICK_DT;
    G.ticks++;
    G.scene_time += dt;
    G.state_timer += dt;
    G.menu_anim = clampf(G.menu_anim + dt * 4.0f, 0, 1);
    if (G.transition > 0) G.transition = clampf(G.transition - dt * 2.6f, 0, 1);
    sound_tick(dt);

    switch (G.state) {
    case GS_TITLE:
        G.idle_timer += dt;
        /* plan the next demo stage while the title waits */
        if (!G.headless && G.idle_timer > 1.0f) bot_prepare(demo_level(), 3.0);
        if (G.idle_timer > IDLE_TO_DEMO && !G.headless) game_start_demo();
        break;
    case GS_INTRO:
        G.player.anim += dt * 2;
        if (G.state_timer > (G.demo ? 1.2f : 1.9f)) set_state(GS_PLAY);
        G.transition = 0;
        break;
    case GS_PLAY:
        play_step(dt);
        if (G.demo && !G.headless && (G.state_timer > DEMO_SECONDS || G.state == GS_GAMEOVER))
            game_goto(GS_TITLE);
        break;
    case GS_RESULTS:
        if (G.demo && G.state_timer > 3.0f) game_goto(GS_TITLE);
        break;
    case GS_GAMEOVER:
        if (G.demo) game_goto(GS_TITLE);
        break;
    default:
        break;
    }
    if (G.state != GS_PAUSE) particles_step(dt);
}

/* ------------------------------------------------------------ menus */

enum { TM_CONTINUE, TM_MAP, TM_SETTINGS, TM_HELP, TM_RECORDS, TM_QUIT, TM_COUNT };
enum { SET_VOLUME, SET_MUSIC, SET_SFX, SET_DIFF, SET_SHAKE, SET_PARTICLES,
       SET_MOUSE, SET_BACK, SET_COUNT };
enum { PM_RESUME, PM_RETRY, PM_SETTINGS, PM_HELP, PM_QUIT, PM_COUNT };

static int wrap(int v, int n)
{
    return ((v % n) + n) % n;
}

static void title_activate(int item)
{
    sound_play(SFX_SELECT, .5f, 1.0f);
    switch (item) {
    case TM_CONTINUE: {
        int start = G.profile.unlocked;
        if (start < 0 || start >= LEVEL_COUNT || level_is_secret(start)) start = 0;
        if (G.profile.level[start].cleared) {
            int next = level_campaign_next(start);
            if (next >= 0) start = next;
        }
        G.practice = false;
        new_run(start);
        break;
    }
    case TM_MAP: game_goto(GS_MAP); break;
    case TM_SETTINGS: G.settings_sel = 0; set_state(GS_SETTINGS); break;
    case TM_HELP: G.help_page = 0; set_state(GS_HELP); break;
    case TM_RECORDS: G.records_page = 0; set_state(GS_RECORDS); break;
    case TM_QUIT: G.quit = true; break;
    }
}

static void settings_change(int item, int delta)
{
    Settings *s = &G.settings;
    switch (item) {
    case SET_VOLUME: s->volume = (int)clampf((float)(s->volume + delta), 0, 10); break;
    case SET_MUSIC: s->music = !s->music; break;
    case SET_SFX: s->sfx = !s->sfx; break;
    case SET_DIFF: s->difficulty = wrap(s->difficulty + delta, DIFF_COUNT); break;
    case SET_SHAKE: s->shake = !s->shake; break;
    case SET_PARTICLES: s->particles = !s->particles; break;
    case SET_MOUSE: s->mouse_aim = !s->mouse_aim; break;
    default: return;
    }
    game_apply_settings();
    sound_play(SFX_MENU, .5f, 1.0f + delta * .05f);
    G.profile_dirty = true;
    if (!G.headless) { profile_save(); G.profile_dirty = false; }
}

static void settings_back(void)
{
    if (G.prev_state == GS_PAUSE) set_state(GS_PAUSE);
    else game_goto(GS_TITLE);
}

static void pause_activate(int item)
{
    sound_play(SFX_SELECT, .5f, 1.0f);
    switch (item) {
    case PM_RESUME: set_state(GS_PLAY); break;
    case PM_RETRY:
        set_state(GS_PLAY);
        if (!G.dead) {
            if (G.hearts > 1) { G.hearts--; respawn_at_checkpoint(); }
            else game_kill_player("retry");
        }
        break;
    case PM_SETTINGS: G.settings_sel = 0; set_state(GS_SETTINGS); G.prev_state = GS_PAUSE; break;
    case PM_HELP: G.help_page = 0; set_state(GS_HELP); G.prev_state = GS_PAUSE; break;
    case PM_QUIT:
        if (G.score > G.profile.high_score && !G.practice) {
            G.profile.high_score = G.score;
            G.profile_dirty = true;
            if (!G.headless) { profile_save(); G.profile_dirty = false; }
        }
        game_goto(G.practice ? GS_MAP : GS_MAP);
        break;
    }
}

static void map_activate(void)
{
    int index = G.map_world * LEVELS_PER_WORLD + G.map_sel;
    if (!game_level_unlocked(index)) {
        sound_play(SFX_HURT, .3f, 1.6f);
        return;
    }
    sound_play(SFX_SELECT, .5f, 1.0f);
    G.practice = level_is_secret(index) ? false : false;
    new_run(index);
}

void game_handle_key(int key)
{
    if (G.state == GS_TITLE) G.idle_timer = 0;
    latch_key(key);
    bool up = key == KEY_UP || key == 'w';
    bool down = key == KEY_DOWN || key == 's';
    bool left = key == KEY_LEFT || key == 'a';
    bool right = key == KEY_RIGHT || key == 'd';
    bool ok = key == KEY_ENTER || key == ' ' || key == 'z';
    bool back = key == KEY_ESC || key == 'q' || key == KEY_BACKSPACE;
    if (key == 'm' && G.state != GS_SETTINGS) {
        G.settings.sfx = !G.settings.sfx;
        G.settings.music = G.settings.sfx;
        game_apply_settings();
        banner(G.settings.sfx ? "SOUND ON" : "SOUND OFF", 1.2f);
        G.profile_dirty = true;
        return;
    }

    switch (G.state) {
    case GS_TITLE:
        if (up) { G.menu = wrap(G.menu - 1, TM_COUNT); sound_play(SFX_MENU, .4f, 1.0f); }
        else if (down) { G.menu = wrap(G.menu + 1, TM_COUNT); sound_play(SFX_MENU, .4f, 1.0f); }
        else if (ok) title_activate(G.menu);
        else if (key == 'h') title_activate(TM_HELP);
        else if (key == 'q') G.quit = true;
        else if (back) G.menu = TM_QUIT;
        break;
    case GS_MAP:
        if (left) { G.map_sel = wrap(G.map_sel - 1, LEVELS_PER_WORLD); sound_play(SFX_MENU, .4f, 1.0f); }
        else if (right) { G.map_sel = wrap(G.map_sel + 1, LEVELS_PER_WORLD); sound_play(SFX_MENU, .4f, 1.0f); }
        else if (up) { G.map_world = wrap(G.map_world - 1, WORLD_COUNT); sound_play(SFX_MENU, .4f, .9f); }
        else if (down) { G.map_world = wrap(G.map_world + 1, WORLD_COUNT); sound_play(SFX_MENU, .4f, .9f); }
        else if (key == KEY_ENTER || key == ' ' || key == 'z') map_activate();
        else if (back) game_goto(GS_TITLE);
        break;
    case GS_SETTINGS:
        if (up) { G.settings_sel = wrap(G.settings_sel - 1, SET_COUNT); sound_play(SFX_MENU, .4f, 1.0f); }
        else if (down) { G.settings_sel = wrap(G.settings_sel + 1, SET_COUNT); sound_play(SFX_MENU, .4f, 1.0f); }
        else if (left) settings_change(G.settings_sel, -1);
        else if (right) settings_change(G.settings_sel, 1);
        else if (ok) {
            if (G.settings_sel == SET_BACK) settings_back();
            else settings_change(G.settings_sel, 1);
        } else if (back) settings_back();
        break;
    case GS_HELP:
        if (left || up) { G.help_page = wrap(G.help_page - 1, 3); sound_play(SFX_MENU, .4f, 1.0f); }
        else if (right || down || ok) {
            if (ok && G.help_page == 2) {
                if (G.prev_state == GS_PAUSE) set_state(GS_PAUSE); else game_goto(GS_TITLE);
            } else { G.help_page = wrap(G.help_page + 1, 3); sound_play(SFX_MENU, .4f, 1.0f); }
        } else if (back || key == 'h') {
            if (G.prev_state == GS_PAUSE) set_state(GS_PAUSE); else game_goto(GS_TITLE);
        }
        break;
    case GS_RECORDS:
        if (left || right || up || down) { G.records_page = !G.records_page; sound_play(SFX_MENU, .4f, 1.0f); }
        else if (ok || back) game_goto(GS_TITLE);
        break;
    case GS_INTRO:
        if (G.demo) { game_goto(GS_TITLE); break; }
        if (key == KEY_ENTER) set_state(GS_PLAY);
        break;
    case GS_PLAY:
        if (G.demo) { game_goto(GS_TITLE); break; }
        if (key == 'p' || key == KEY_ESC) { G.pause_sel = 0; set_state(GS_PAUSE); sound_play(SFX_MENU, .5f, .8f); }
        else if (key == 'h') { G.help_page = 0; set_state(GS_HELP); G.prev_state = GS_PAUSE; }
        else if (key == 'r') pause_activate(PM_RETRY);
        break;
    case GS_PAUSE:
        if (up) { G.pause_sel = wrap(G.pause_sel - 1, PM_COUNT); sound_play(SFX_MENU, .4f, 1.0f); }
        else if (down) { G.pause_sel = wrap(G.pause_sel + 1, PM_COUNT); sound_play(SFX_MENU, .4f, 1.0f); }
        else if (key == KEY_ENTER || key == ' ' || key == 'z') pause_activate(G.pause_sel);
        else if (key == 'p' || key == KEY_ESC) pause_activate(PM_RESUME);
        else if (key == 'q') pause_activate(PM_QUIT);
        break;
    case GS_RESULTS:
        if (G.demo) { game_goto(GS_TITLE); break; }
        if ((ok || key == KEY_ESC) && G.state_timer > .6f) begin_next_after_results();
        break;
    case GS_GAMEOVER:
        if (G.state_timer < .8f) break;
        if (ok) {
            /* continue: same stage, fresh lives, half the score */
            G.score /= 2;
            G.lives = difficulty_lives();
            game_start_level(G.level_index);
        } else if (back) game_goto(GS_MAP);
        break;
    case GS_VICTORY:
        if ((ok || back) && G.state_timer > 2.0f) game_goto(GS_TITLE);
        break;
    default:
        break;
    }
}

/* Hotspot ids are published by the UI renderer: menu items use 0..31,
 * settings arrows 100 + 2*item (+1 for the right arrow), map nodes 200+. */
void game_handle_mouse(float x, float y, int button, int action, int wheel)
{
    G.mouse_x = x; G.mouse_y = y;
    G.mouse_seen = true;
    if (G.state == GS_TITLE) G.idle_timer = 0;
    int hit = -1;
    for (int i = 0; i < G.hotspot_count; i++) {
        const Hotspot *h = &G.hotspots[i];
        if (x >= h->x && x < h->x + h->w && y >= h->y && y < h->y + h->h) { hit = h->id; break; }
    }
    if (G.state == GS_PLAY) {
        if (button == 1 && action == 1) G.mouse_fire = true;
        if (button == 1 && action == 2) G.mouse_fire = false;
        if (G.demo && action == 1) game_goto(GS_TITLE);
        return;
    }
    G.mouse_fire = false;
    if (hit != G.hover && hit >= 0 && action == 3) {
        if (G.state == GS_TITLE && hit < TM_COUNT) G.menu = hit;
        else if (G.state == GS_SETTINGS && hit < SET_COUNT) G.settings_sel = hit;
        else if (G.state == GS_PAUSE && hit < PM_COUNT) G.pause_sel = hit;
        else if (G.state == GS_MAP && hit >= 200) {
            G.map_world = (hit - 200) / LEVELS_PER_WORLD;
            G.map_sel = (hit - 200) % LEVELS_PER_WORLD;
        }
    }
    G.hover = hit;
    if (wheel && G.state == GS_SETTINGS) settings_change(G.settings_sel, wheel < 0 ? 1 : -1);
    if (button != 1 || action != 1) return;
    switch (G.state) {
    case GS_TITLE:
        if (hit >= 0 && hit < TM_COUNT) { G.menu = hit; title_activate(hit); }
        break;
    case GS_SETTINGS:
        if (hit >= 100 && hit < 100 + SET_COUNT * 2) {
            int item = (hit - 100) / 2;
            G.settings_sel = item;
            settings_change(item, (hit & 1) ? 1 : -1);
        } else if (hit == SET_BACK) settings_back();
        else if (hit >= 0 && hit < SET_COUNT) { G.settings_sel = hit; settings_change(hit, 1); }
        break;
    case GS_PAUSE:
        if (hit >= 0 && hit < PM_COUNT) pause_activate(hit);
        break;
    case GS_MAP:
        if (hit >= 200 && hit < 200 + LEVEL_COUNT) {
            G.map_world = (hit - 200) / LEVELS_PER_WORLD;
            G.map_sel = (hit - 200) % LEVELS_PER_WORLD;
            map_activate();
        } else if (hit == 99) game_goto(GS_TITLE);
        break;
    case GS_HELP:
        if (hit == 98) G.help_page = wrap(G.help_page - 1, 3);
        else if (hit == 97) G.help_page = wrap(G.help_page + 1, 3);
        else game_handle_key(KEY_ESC);
        break;
    case GS_RESULTS: case GS_GAMEOVER: case GS_VICTORY: case GS_RECORDS:
        game_handle_key(KEY_ENTER);
        break;
    case GS_INTRO:
        game_handle_key(KEY_ENTER);
        break;
    default:
        break;
    }
}

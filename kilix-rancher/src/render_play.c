/* The arena battle and the drill mini-games: the two screens that play. */
#include "render.h"

#include <math.h>
#include <string.h>

#define GROUND 404.0f
#define RULER_X 190.0f
#define RULER_W 580.0f
#define RULER_Y 418.0f

static float fighter_gap(void)
{
    return 220.0f + clampf(G.battle.distance, 0.0f, 1.0f) * 390.0f;
}

static float kilix_x(void) { return 480.0f - fighter_gap() * 0.5f; }
static float rival_x(void) { return 480.0f + fighter_gap() * 0.5f; }

/* ---- presentation cues ------------------------------------------------------ */

static unsigned fx_seen;

static void consume_fx(void)
{
    const BattleState *b = &G.battle;
    if (b->fx_head < fx_seen) {          /* a new battle began */
        fx_seen = 0;
        particles_clear();
    }
    if (b->fx_head - fx_seen > FX_QUEUE) fx_seen = b->fx_head - FX_QUEUE;
    for (; fx_seen < b->fx_head; fx_seen++) {
        const FxEvent *e = &b->fx[fx_seen % FX_QUEUE];
        float x = e->target ? rival_x() : kilix_x();
        float y = GROUND - 120.0f;
        char buf[24];
        switch (e->kind) {
        case FX_HIT:
            snprintf(buf, sizeof buf, "%d", e->amount);
            floater_spawn(x, y - 40, buf, e->target ? GOLD : CORAL, 40);
            particles_burst(P_SPARK, x, y, 16, 340, 0.45f, 3.0f, ORANGE);
            particles_burst(P_EMBER, x, y, 6, 120, 0.8f, 3.0f, GOLD);
            break;
        case FX_CRIT:
            snprintf(buf, sizeof buf, "%d!", e->amount);
            floater_spawn(x, y - 50, buf, 0xFFE36A, 58);
            particles_burst(P_SPARK, x, y, 28, 460, 0.55f, 4.0f, 0xFFE36A);
            particles_spawn(P_RING, x, y, 0, 0, 0.45f, 20, GOLD);
            break;
        case FX_GUARD:
            snprintf(buf, sizeof buf, "%d", e->amount);
            floater_spawn(x, y - 40, buf, SKY, 32);
            particles_burst(P_SPARK, x + (e->target ? -50.0f : 50.0f), y, 10, 220, 0.35f, 2.5f, SKY);
            break;
        case FX_PARRY:
            floater_spawn(x + 30, y - 60, "Parry!", SKY, 40);
            particles_spawn(P_RING, x + 50, y, 0, 0, 0.5f, 26, SKY);
            particles_burst(P_SPARK, x + 50, y, 22, 380, 0.5f, 3.0f, 0xDDF4FF);
            break;
        case FX_COUNTER:
            floater_spawn(x, y - 70, "Counter!", 0xFFE36A, 40);
            particles_spawn(P_RING, x, y, 0, 0, 0.5f, 30, ORANGE);
            break;
        case FX_MISS:
            floater_spawn(x, y - 40, "Miss", MUTED, 30);
            break;
        case FX_DODGE:
            floater_spawn(x, y - 40, "Dodged!", MINT, 34);
            particles_burst(P_SMOKE, x, GROUND - 10, 6, 60, 0.6f, 10, 0xC8C0B0);
            break;
        case FX_SULK:
            floater_spawn(x, y - 70, "Hmph...", 0x9C8CCF, 30);
            particles_burst(P_SMOKE, x, y - 60, 5, 30, 0.9f, 12, 0x6A6070);
            break;
        case FX_POWERUP:
            floater_spawn(x, y - 70, "Power up!", ORANGE, 32);
            particles_burst(P_EMBER, x, GROUND - 60, 24, 160, 1.0f, 3.5f, ORANGE);
            break;
        case FX_DRAIN:
            snprintf(buf, sizeof buf, "-%d Will", e->amount);
            floater_spawn(x, y - 20, buf, 0xB58CE0, 26);
            break;
        case FX_KO:
            particles_burst(P_CONFETTI, 480, 200, 60, 420, 2.0f, 8, GOLD);
            particles_burst(P_CONFETTI, 480, 200, 40, 380, 2.0f, 8, CORAL);
            particles_burst(P_CONFETTI, 480, 200, 30, 360, 2.0f, 8, MINT);
            break;
        case FX_WINDUP:
            particles_spawn(P_RING, x, y, 0, 0, 0.35f, 10, CORAL);
            break;
        case FX_STAGGER:
            particles_burst(P_SPARK, x, y - 70, 8, 140, 0.5f, 2.0f, 0xFFF4B0);
            break;
        }
    }
}

/* ---- HUD -------------------------------------------------------------------- */

static void fighter_hud(float x, bool right, const char *name, const char *sub,
                        float hp, float max_hp, float will, uint32_t accent)
{
    float w = 330;
    panel_tinted(x, 58, w, 78, 0x1C3442, 0x112029, 0.95f);
    float nh = display_fit(name, 26, w - 120);
    if (right) {
        display(x + w - 16 - (float)display_width(name, nh), 64, name, CREAM, 1.0f, nh);
        text(x + 16, 70, sub, accent, 1.0f, FONT_SMALL);
    } else {
        display(x + 16, 64, name, CREAM, 1.0f, nh);
        text_right(x + w - 16, 70, sub, accent, 1.0f, FONT_SMALL);
    }
    float frac = max_hp > 0.0f ? hp / max_hp : 0.0f;
    uint32_t hp_col = frac > 0.5f ? 0x6CCF7A : frac > 0.25f ? 0xF0C040 : CORAL;
    bar(x + 16, 96, w - 32, 14, frac, hp_col, 0x0A1216, 1.0f);
    char buf[32];
    snprintf(buf, sizeof buf, "%d / %d", (int)ceilf(hp), (int)ceilf(max_hp));
    if (right)
        text_shadow(x + w - 22 - (float)text_width(buf, FONT_SMALL), 96, buf, 0xFFFFFF, 1.0f,
                    FONT_SMALL);
    else
        text_shadow(x + 22, 96, buf, 0xFFFFFF, 1.0f, FONT_SMALL);
    bar(x + 16, 116, w - 32, 8, will / 100.0f, GOLD, 0x0A1216, 1.0f);
    for (int t = 1; t < 10; t++)
        fill_rect(x + 16 + (w - 32) * (float)t / 10.0f, 116, 1, 8, 0x0A1216, 0.6f);
}

static void timer_dial(void)
{
    const BattleState *b = &G.battle;
    float cx = 480, cy = 96;
    fill_circle(cx, cy, 38, 0x0B1419, 0.92f);
    float frac = b->timer / BATTLE_SECONDS;
    int segs = 48;
    for (int i = 0; i < segs; i++) {
        if ((float)i / (float)segs > frac) break;
        float a = -1.5708f + (float)i / (float)segs * 6.2831853f;
        fill_circle(cx + cosf(a) * 33, cy + sinf(a) * 33, 2.6f,
                    frac < 0.2f ? CORAL : GOLD, 1.0f);
    }
    char buf[8];
    snprintf(buf, sizeof buf, "%d", (int)ceilf(b->timer));
    display_center(cx, cy - 18, buf, frac < 0.2f ? CORAL : CREAM, 1.0f, 34);
}

static void range_ruler(void)
{
    const BattleState *b = &G.battle;
    rounded_rect(RULER_X - 10, RULER_Y - 6, RULER_W + 20, 24, 12, 0x0B1419, 0.80f);
    rounded_rect(RULER_X, RULER_Y + 3, RULER_W, 6, 3, 0x2C3F49, 1.0f);
    int sel = clampi(b->selected_move, 0, MOVE_COUNT - 1);
    const MoveInfo *m = &MOVES[sel];
    bool reach = move_in_range(m->min_range, m->max_range, b->distance);
    if (G.moves_known & (1u << sel))
        rounded_rect(RULER_X + RULER_W * m->min_range / 100.0f, RULER_Y,
                     RULER_W * (m->max_range - m->min_range) / 100.0f, 12, 6,
                     reach ? 0x6CCF7A : 0x6F7F86, 0.75f);
    if (b->enemy_windup > 0.0f && b->enemy_pending >= 0) {
        const RivalMove *rm = &OPPONENTS[b->opponent].moves[b->enemy_pending];
        float pulse = 0.5f + 0.5f * sinf(G.time * 20.0f);
        rounded_rect(RULER_X + RULER_W * rm->min_range / 100.0f, RULER_Y - 3,
                     RULER_W * (rm->max_range - rm->min_range) / 100.0f, 18, 6,
                     CORAL, 0.35f + 0.3f * pulse);
    }
    float mx = RULER_X + RULER_W * b->distance;
    fill_triangle(mx - 8, RULER_Y - 8, mx + 8, RULER_Y - 8, mx, RULER_Y + 4, CREAM, 1.0f);
    fill_rect(mx - 1, RULER_Y - 2, 2, 16, CREAM, 1.0f);
    text_shadow(RULER_X - 4, RULER_Y - 22, "close", CREAM, 0.9f, FONT_SMALL);
    text_shadow(RULER_X + RULER_W + 4 - (float)text_width("far", FONT_SMALL), RULER_Y - 22,
                "far", CREAM, 0.9f, FONT_SMALL);
}

static void move_cards(void)
{
    const BattleState *b = &G.battle;
    float w = 150, gap = 6, x0 = (LW - (6 * w + 5 * gap)) * 0.5f, y = 444;
    for (int i = 0; i < MOVE_COUNT; i++) {
        const MoveInfo *m = &MOVES[i];
        float x = x0 + (float)i * (w + gap);
        bool known = G.moves_known & (1u << i);
        bool sel = b->selected_move == i;
        bool reach = m->effect == MOVE_FX_POWERUP ||
                     move_in_range(m->min_range, m->max_range, b->distance);
        bool afford = b->player_guts + 0.001f >= (float)m->cost;
        bool ready = known && reach && afford && b->player_cooldown <= 0.0f;
        uint32_t top = !known ? 0x141E24 : ready ? 0x2E5A3A : 0x24343E;
        if (sel) top = color_mix(top, 0x8C3A1C, 0.6f);
        fill_round_gradient(x, y, w, 58, 8, top, color_scale(top, 0.6f), 0.95f);
        if (sel)
            stroke_round(x, y, w, 58, 8, 2.0f, GOLD, 0.9f);
        hot_add(x, y, w, 58, HOT_MENU(i));
        char key[4];
        snprintf(key, sizeof key, "%d", i + 1);
        display(x + 8, y + 6, key, known ? GOLD : 0x4A5A62, 1.0f, 24);
        text(x + 28, y + 8, known ? m->name : "???", known ? CREAM : 0x4A5A62, 1.0f, FONT_SMALL);
        if (known) {
            /* Will needed, as a fill toward the cost. */
            float f = clampf(b->player_guts / (float)(m->cost > 0 ? m->cost : 1), 0.0f, 1.0f);
            bar(x + 28, y + 30, w - 40, 6, f, afford ? GOLD : 0x8A7040, 0x0A1216, 1.0f);
            char buf[32];
            snprintf(buf, sizeof buf, "%d Will", m->cost);
            text(x + 28, y + 40, buf, afford ? 0xE8D7B0 : MUTED, 1.0f, FONT_SMALL);
            if (!reach) text_right(x + w - 8, y + 40, "range", CORAL, 0.9f, FONT_SMALL);
        }
    }
}

/* ---- fighters --------------------------------------------------------------- */

static float lunge_curve(float anim)
{
    float p = 1.0f - clampf(anim / 0.36f, 0.0f, 1.0f);
    return sinf(p * 3.14159f);
}

static void draw_fighters(void)
{
    const BattleState *b = &G.battle;
    float kx = kilix_x(), rx = rival_x();
    float gap = rx - kx;

    int kpose = POSE_IDLE;
    float klunge = 0.0f;
    if (b->hurt_player > 0.0f) kpose = POSE_HURT;
    else if (b->player_anim > 0.0f) {
        kpose = POSE_ATTACK;
        klunge = lunge_curve(b->player_anim) * fminf(gap * 0.35f, 90.0f);
    } else if (b->player_guard > 0.0f) kpose = POSE_GUARD;
    else if (b->phase == BATTLE_FINISHED) kpose = b->winner > 0 ? POSE_HAPPY : b->winner < 0 ? POSE_TIRED : POSE_IDLE;

    int rpose = POSE_IDLE;
    float rlunge = 0.0f;
    if (b->hurt_enemy > 0.0f) rpose = POSE_HURT;
    else if (b->enemy_anim > 0.0f) {
        rpose = POSE_ATTACK;
        rlunge = -lunge_curve(b->enemy_anim) * fminf(gap * 0.35f, 90.0f);
    } else if (b->enemy_windup > 0.0f) {
        rpose = POSE_GUARD;
        float w = 1.0f - b->enemy_windup / (b->enemy_windup_total > 0 ? b->enemy_windup_total : 1);
        rlunge = w * 22.0f + sinf(G.time * 40.0f) * 2.0f * w;
    } else if (b->phase == BATTLE_FINISHED && b->winner > 0) rpose = POSE_TIRED;
    else if (b->enemy_guard > 0.0f) rpose = POSE_GUARD;

    /* Simultaneous attacks share the available space at close range.
     * Only the screen positions change, never the reach used by the rules. */
    if (klunge > 0 && rlunge < 0 && klunge - rlunge > gap * 0.35f) {
        float share = gap * 0.35f / (klunge - rlunge);
        klunge *= share;
        rlunge *= share;
    }

    /* Kilix */
    if (b->power_up)
        glow(kx + klunge, GROUND - 110, 110, ORANGE, 0.25f + 0.1f * sinf(G.time * 10.0f));
    if (b->phase == BATTLE_FINISHED && b->winner < 0) {
        draw_kilix(kx, GROUND, 230, false, POSE_TIRED);
    } else {
        draw_kilix(kx + klunge, GROUND, 236, false, kpose);
    }
    if (b->player_guard > 0.0f) {
        bool parry = b->guard_age <= PARRY_WINDOW;
        float sx = kx + 90;
        fill_ellipse(sx, GROUND - 100, 26, 92, parry ? 0xDDF4FF : SKY, parry ? 0.45f : 0.25f);
        ring(sx - 40, GROUND - 100, 96, parry ? 5.0f : 3.0f, parry ? 0xFFFFFF : SKY, 0.5f);
    }
    if (b->player_stagger > 0.0f || b->sulk > 0.0f) {
        for (int i = 0; i < 3; i++) {
            float a = G.time * 6.0f + (float)i * 2.094f;
            fill_circle(kx + cosf(a) * 36, GROUND - 236 + sinf(a) * 8, 5,
                        b->sulk > 0.0f ? 0x9C8CCF : 0xFFF4B0, 0.95f);
        }
    }

    /* Rival */
    const OpponentInfo *r = &OPPONENTS[clampi(b->opponent, 0, OPPONENT_COUNT - 1)];
    if (b->enemy_power_up)
        glow(rx + rlunge, GROUND - 100, 110, CORAL, 0.25f + 0.1f * sinf(G.time * 10.0f));
    float ralpha = 1.0f;
    if (b->phase == BATTLE_FINISHED && b->winner > 0)
        ralpha = clampf(1.0f - b->intro_timer * 0.6f, 0.35f, 1.0f);
    /* draw_rival adds the signed windup or lunge offset once. */
    draw_rival(b->opponent, rx, GROUND, 224, rpose, rlunge,
               0xFFFFFF, 0.0f, ralpha);
    (void)r;
    if (b->enemy_guard > 0.0f) {
        fill_ellipse(rx - 90, GROUND - 100, 24, 86, 0xC9A86A, 0.28f);
    }
    if (b->enemy_windup > 0.0f) {
        float w = 1.0f - b->enemy_windup / (b->enemy_windup_total > 0 ? b->enemy_windup_total : 1);
        float radius = 150.0f - 100.0f * w;
        ring(rx, GROUND - 110, radius, 3.0f + 4.0f * w, CORAL, 0.35f + 0.6f * w);
        float pulse = 0.7f + 0.3f * sinf(G.time * 30.0f);
        display_center(rx, GROUND - 270, "!", CORAL, pulse, 46 + 14 * w);
    }
    if (b->enemy_stagger > 0.0f) {
        for (int i = 0; i < 3; i++) {
            float a = G.time * 6.0f + (float)i * 2.094f;
            fill_circle(rx + cosf(a) * 36, GROUND - 226 + sinf(a) * 8, 5, 0xFFF4B0, 0.95f);
        }
    }
}

/* ---- phase overlays ---------------------------------------------------------- */

static void ready_card(void)
{
    const BattleState *b = &G.battle;
    const OpponentInfo *r = &OPPONENTS[clampi(b->opponent, 0, OPPONENT_COUNT - 1)];
    fill_rect(0, 0, LW, LH, 0x05090C, 0.45f);
    float x = 160, y = 70, w = 640, h = 370;
    panel(x, y, w, h, 1.0f);
    char tag[64];
    if (b->cup)
        snprintf(tag, sizeof tag, "%s Cup - Bout %d of %d", game_season_name(), b->cup_bout + 1,
                 CUP_BOUTS);
    else
        snprintf(tag, sizeof tag, "%s League%s", RANK_NAMES[r->league], r->warden ? " Warden" : "");
    draw_chip(x + 24, y + 20, tag, r->warden || b->cup ? GOLD : 0xF0C890);
    display(x + 24, y + 52, r->name, CREAM, 1.0f, display_fit(r->name, 52, 330));
    char buf[96];
    snprintf(buf, sizeof buf, "%s - %s", r->species, STYLE_NAMES[r->style]);
    text(x + 26, y + 112, buf, 0xF0C890, 1.0f, FONT_BODY);
    text_wrapped(x + 26, y + 136, 330, r->epithet, MUTED, 1.0f, FONT_SMALL, 2, 0);
    draw_bubble(x + 24, y + 176, 330, 64, x + 300, r->taunt);
    snprintf(buf, sizeof buf, "Rival rating %d   You %d", opponent_rating(b->opponent),
             game_overall_rating());
    text(x + 26, y + 270, buf, CREAM, 1.0f, FONT_BODY);
    if (b->cup && b->cup_bout > 0) {
        snprintf(buf, sizeof buf, "Heart carried over: %d / %d",
                 (int)b->player_hp, (int)b->player_max_hp);
        text(x + 26, y + 292, buf, CORAL, 1.0f, FONT_SMALL);
    }
    glow(x + 500, y + 200, 120, r->accent & 0xFFFFFFu, 0.25f);
    draw_rival(b->opponent, x + 500, y + 320, 250, POSE_IDLE, 0, 0, 0.0f, 1.0f);
    float pulse = 0.6f + 0.4f * sinf(G.time * 4.0f);
    display(x + 26, y + 316, "Enter to fight", GOLD, pulse, 30);
    hot_add(x, y, w, h, HOT_KEY(KEY_ENTER));
}

static void finish_banner(void)
{
    const BattleState *b = &G.battle;
    float t = ease_out(b->intro_timer / 0.5f);
    const char *word = b->winner > 0 ? "Victory!" : b->winner < 0 ? "Defeat" : "Draw";
    uint32_t col = b->winner > 0 ? GOLD : b->winner < 0 ? CORAL : CREAM;
    fill_rect(0, 160, LW, 150 * t, 0x05090C, 0.6f);
    display_center(480, 176, word, col, t, 74);
    char buf[96];
    snprintf(buf, sizeof buf, "Hits %d   Taken %d   Parries %d   Blazes %d",
             b->hits_landed, b->hits_taken, b->parries, b->crits);
    text_center(480, 262, buf, CREAM, t, FONT_BODY);
    if (b->intro_timer > 0.5f) {
        float pulse = 0.6f + 0.4f * sinf(G.time * 4.0f);
        text_center(480, 286, "Enter to continue", GOLD, pulse, FONT_BODY);
        hot_add(0, 160, LW, 150, HOT_KEY(KEY_ENTER));
    }
}

void draw_battle(void)
{
    const BattleState *b = &G.battle;
    draw_scene(&A.arena_bg, 0.08f);
    float slow = b->slowmo > 0.0f ? 0.2f : 0.0f;
    if (slow > 0.0f) fill_rect(0, 0, LW, LH, 0x05090C, slow);
    consume_fx();
    if (G.settings.shake && b->shake > 0.0f)
        gfx_set_shake(sinf(G.time * 91.0f) * b->shake * 16.0f,
                      cosf(G.time * 77.0f) * b->shake * 10.0f);

    draw_fighters();

    char sub[48];
    snprintf(sub, sizeof sub, "%s  Bond %d", LIFE_STAGE_NAMES[life_stage(&G.kilix)], G.kilix.bond);
    fighter_hud(16, false, G.kilix.name, sub, b->player_hp, b->player_max_hp, b->player_guts, MINT);
    const OpponentInfo *r = &OPPONENTS[clampi(b->opponent, 0, OPPONENT_COUNT - 1)];
    fighter_hud(LW - 16 - 330, true, r->name, STYLE_NAMES[r->style], b->enemy_hp,
                b->enemy_max_hp, b->enemy_guts, 0xF0C890);
    timer_dial();
    if (b->callout_timer > 0.0f && b->callout[0] && b->phase != BATTLE_READY &&
        b->phase != BATTLE_FINISHED) {
        float a = clampf(b->callout_timer * 3.0f, 0.0f, 1.0f);
        float w = (float)text_width(b->callout, FONT_BODY) + 40;
        rounded_rect(480 - w * 0.5f, 146, w, 30, 15, 0x0B1419, 0.82f * a);
        text_center(480, 153, b->callout, CREAM, a, FONT_BODY);
    }
    if (b->autopilot && !b->demo) draw_chip(16, 142, "Auto-battle", MINT);
    if (b->cup) {
        char cup[32];
        snprintf(cup, sizeof cup, "Cup bout %d/%d", b->cup_bout + 1, CUP_BOUTS);
        draw_chip_right(LW - 16, 142, cup, GOLD);
    }
    range_ruler();
    move_cards();

    if (G.settings.flashes && b->flash > 0.0f)
        fill_rect(0, 0, LW, LH, 0xFFF6E0, clampf(b->flash * 1.3f, 0.0f, 0.35f));

    switch (b->phase) {
    case BATTLE_READY:
        ready_card();
        FOOTER({"Enter", "Fight", KEY_ENTER}, {"Esc", "Back out", KEY_ESC});
        return;
    case BATTLE_COUNTDOWN: {
        int n = (int)ceilf(b->countdown / 0.7f);
        float frac = fmodf(b->countdown, 0.7f) / 0.7f;
        char buf[4];
        snprintf(buf, sizeof buf, "%d", clampi(n, 1, 3));
        display_center(480, 190 - frac * 10, buf, GOLD, clampf(frac * 2.0f, 0.0f, 1.0f),
                       90 + 50 * frac);
        break;
    }
    case BATTLE_FINISHED:
        finish_banner();
        FOOTER({"Enter", "Continue", KEY_ENTER});
        return;
    default:
        break;
    }
    if (b->callout_timer > 0.0f && !strcmp(b->callout, "FIGHT!"))
        display_center(480, 200, "Fight!", GOLD, clampf(b->callout_timer * 2, 0, 1), 80);
    FOOTER({"1-6", "Moves", 0}, {"Left/Right", "Step", 0}, {"G", "Guard", 'g'},
           {"V", "Auto", 'v'}, {"Esc", "Pause", KEY_ESC});
}

/* ---- drills ------------------------------------------------------------------- */

static const char *drill_action(MinigameType type)
{
    switch (type) {
    case MG_TIMING:   return "Stop the spark in the band";
    case MG_REACTION: return "Strike when the ember flares";
    case MG_MEMORY:   return "Watch, then repeat the sparks";
    case MG_MASH:     return "Mash to stoke the flame";
    case MG_HOLD:     return "Keep the shelter steady";
    case MG_RHYTHM:   return "Tap each beat on time";
    default:          return "";
    }
}

static const char *drill_detail(MinigameType type)
{
    switch (type) {
    case MG_TIMING:
        return "A spark sweeps the bar three times. Press Space to stop it - the closer "
               "to the middle of the green band, the bigger the gain.";
    case MG_REACTION:
        return "Three times, wait for the ember to flare, then press Space as fast as "
               "you can. Press before it flares and the round is lost.";
    case MG_MEMORY:
        return "The four sparks light up in an order. When they stop, press 1-4 to "
               "repeat it. The sequence grows each round.";
    case MG_MASH:
        return "Hammer Space for four seconds to fill the flame gauge. Held keys do not "
               "count - real presses only.";
    case MG_HOLD:
        return "The marker drifts on its own. Tap Left and Right to keep it inside the "
               "green band for as long as you can.";
    case MG_RHYTHM:
        return "Five heartbeats roll toward the bell. Tap Space as each one reaches it - "
               "the closer to the beat, the more it scores.";
    default:
        return "";
    }
}

static int drill_pose(const MinigameState *m)
{
    if (m->phase == 2) return m->quality >= 0.5f ? POSE_HAPPY : POSE_TIRED;
    if (m->feedback > 0.25f) {
        char c = m->banner[0];
        return c == 'M' || c == 'T' || c == 'K' ? POSE_TIRED : POSE_HAPPY;
    }
    if (m->type == MG_MASH && m->phase == 1) return POSE_HAPPY;
    return POSE_IDLE;
}

static void round_pips(const MinigameState *m, float cx, float y)
{
    float w = (float)m->rounds * 22.0f;
    for (int i = 0; i < m->rounds; i++)
        fill_circle(cx - w * 0.5f + 11 + (float)i * 22, y, 7,
                    i < m->round ? GOLD : i == m->round ? CREAM : 0x2C3F49, 1.0f);
}

static void game_area(const MinigameState *m)
{
    float ax = 380, aw = 560;
    float cx = ax + aw * 0.5f;
    switch (m->type) {
    case MG_TIMING: {
        float y = 260, x0 = ax + 40, w = aw - 80;
        rounded_rect(x0, y, w, 28, 14, 0x0A1216, 1.0f);
        rounded_rect(x0 + w * (m->target - m->half), y, w * m->half * 2, 28, 10, 0x3E8A50, 1.0f);
        rounded_rect(x0 + w * (m->target - m->half * 0.35f), y, w * m->half * 0.7f, 28, 8,
                     0x7AE08E, 1.0f);
        float mx = x0 + w * m->marker;
        glow(mx, y + 14, 28, ORANGE, 0.5f);
        fill_circle(mx, y + 14, 10, 0xFFE9A0, 1.0f);
        break;
    }
    case MG_REACTION: {
        float r = m->cue_live ? 90 + 10 * sinf(G.time * 30.0f) : 40 + 4 * sinf(G.time * 3.0f);
        glow(cx, 270, r * 1.6f, m->cue_live ? 0xFFE36A : ORANGE, m->cue_live ? 0.6f : 0.25f);
        fill_circle(cx, 270, r, m->cue_live ? 0xFFF2B0 : 0x8C3A1C, 1.0f);
        display_center(cx, 380, m->cue_live ? "Now!" : "Wait...", m->cue_live ? GOLD : MUTED,
                       1.0f, 44);
        break;
    }
    case MG_MEMORY: {
        static const uint32_t cols[4] = { 0xE9566B, 0xF2C443, 0x7BD18E, 0x6FA7D8 };
        int lit = -1;
        if (m->showing) {
            int slot = (int)(m->clock / MEMO_SLOT);
            if (slot < m->seq_len && fmodf(m->clock, MEMO_SLOT) < MEMO_LIT)
                lit = m->seq[slot];
        } else if (m->feedback > 0.0f && m->seq_pos > 0) {
            lit = m->seq[m->seq_pos - 1];
        }
        for (int i = 0; i < 4; i++) {
            float x = ax + 100 + (float)i * 120;
            bool on = lit == i;
            if (on) glow(x, 250, 80, cols[i], 0.6f);
            fill_circle(x, 250, 42, on ? cols[i] : color_scale(cols[i], 0.35f), 1.0f);
            char key[4];
            snprintf(key, sizeof key, "%d", i + 1);
            display_center(x, 232, key, on ? 0xFFFFFF : CREAM, 1.0f, 34);
            hot_add(x - 42, 208, 84, 84, HOT_KEY('1' + i));
        }
        display_center(cx, 340, m->showing ? "Watch..." : "Your turn", m->showing ? MUTED : GOLD,
                       1.0f, 34);
        if (!m->showing)
            for (int i = 0; i < m->seq_len; i++)
                fill_circle(cx - (float)m->seq_len * 11 + 11 + (float)i * 22, 400, 7,
                            i < m->seq_pos ? GOLD : 0x2C3F49, 1.0f);
        break;
    }
    case MG_MASH: {
        float f = clampf((float)m->taps / (float)(m->taps_target > 0 ? m->taps_target : 1), 0, 1);
        float gx = cx - 50, gy = 110, gh = 300;
        rounded_rect(gx, gy, 100, gh, 20, 0x0A1216, 1.0f);
        fill_round_gradient(gx + 6, gy + 6 + (gh - 12) * (1 - f), 88, (gh - 12) * f + 1, 14,
                            0xFFE36A, 0xE84A1E, 1.0f);
        if (A.mg_flame.ok)
            sprite_draw_center(&A.mg_flame, cx, gy - 10 + (gh) * (1 - f), 90 + 40 * f, 0, 0, 1.0f);
        bar(ax + 60, 440, aw - 120, 10, 1.0f - m->clock / 4.0f, CREAM, 0x0A1216, 1.0f);
        break;
    }
    case MG_HOLD: {
        float y = 260, x0 = ax + 40, w = aw - 80;
        rounded_rect(x0, y, w, 34, 17, 0x0A1216, 1.0f);
        bool inside = fabsf(m->marker - m->target) < m->half;
        rounded_rect(x0 + w * (m->target - m->half), y, w * m->half * 2, 34, 12,
                     inside ? 0x7AE08E : 0x3E8A50, 1.0f);
        float mx = x0 + w * m->marker;
        if (A.mg_shelter.ok)
            sprite_draw_center(&A.mg_shelter, mx, y - 30, 80, 0, 0, 1.0f);
        else
            fill_circle(mx, y + 17, 14, CREAM, 1.0f);
        fill_rect(mx - 2, y - 4, 4, 42, CREAM, 1.0f);
        bar(ax + 60, 440, aw - 120, 10, 1.0f - m->clock / 5.0f, CREAM, 0x0A1216, 1.0f);
        break;
    }
    case MG_RHYTHM: {
        float hit_x = ax + 120, lane_y = 270;
        rounded_rect(ax + 40, lane_y - 30, aw - 80, 60, 30, 0x0A1216, 0.9f);
        float beat_now = RHY_FIRST + (float)m->round * RHY_PERIOD;
        float close = 1.0f - clampf(fabsf(m->clock - beat_now) / RHY_WINDOW, 0.0f, 1.0f);
        glow(hit_x, lane_y, 50 + 30 * close, GOLD, 0.2f + 0.5f * close);
        if (A.mg_bell.ok)
            sprite_draw_center(&A.mg_bell, hit_x, lane_y, 90 + 16 * close, 0, 0, 1.0f);
        else
            ring(hit_x, lane_y, 30, 4, GOLD, 1.0f);
        for (int i = m->round; i < RHY_BEATS; i++) {
            float until = RHY_FIRST + (float)i * RHY_PERIOD - m->clock;
            float x = hit_x + until / RHY_APPROACH * 300.0f;
            if (x > ax + aw - 40 || x < ax + 40) continue;
            fill_circle(x, lane_y, 16, CORAL, 1.0f);
            fill_circle(x, lane_y, 8, 0xFFD0C0, 1.0f);
        }
        break;
    }
    default:
        break;
    }
}

void draw_drill(void)
{
    const MinigameState *m = &G.minigame;
    int di = clampi(m->drill, 0, DRILL_COUNT - 1);
    draw_scene(&A.ranch_bg, 0.45f);
    draw_header(DRILLS[di].name);
    draw_kilix(190, 470, 240, false, drill_pose(m));
    panel(370, 62, 574, 434, 1.0f);

    if (m->phase == 0) {
        display(394, 80, drill_action(m->type), GOLD, 1.0f, display_fit(drill_action(m->type), 32, 520));
        text_wrapped(394, 130, 520, drill_detail(m->type), CREAM, 1.0f, FONT_BODY, 5, 0);
        text(394, 240, "Mastery", MUTED, 1.0f, FONT_SMALL);
        draw_stars(460, 236, m->level, DRILL_MAX_LEVEL, 20);
        int n = clampi(3 - (int)(m->clock / 0.8f), 1, 3);
        float frac = fmodf(m->clock, 0.8f) / 0.8f;
        if (A.mg_num[n - 1].ok)
            sprite_draw_center(&A.mg_num[n - 1], 657, 360, 120 + 40 * (1 - frac), 0, 0,
                               1.0f - frac * 0.5f);
        else {
            char num[4];
            snprintf(num, sizeof num, "%d", n);
            display_center(657, 320, num, GOLD, 1.0f - frac * 0.5f, 100);
        }
        FOOTER({"Esc", "Call off (free)", KEY_ESC});
        return;
    }
    if (m->phase == 2) {
        display_center(657, 110, m->banner, m->quality >= 0.55f ? GOLD : CREAM, 1.0f, 56);
        bar(420, 210, 474, 22, m->quality, m->quality >= 0.55f ? 0x7AE08E : 0xF0C040,
            0x0A1216, 1.0f);
        char buf[48];
        snprintf(buf, sizeof buf, "Quality %d%%", (int)(m->quality * 100.0f + 0.5f));
        text_center(657, 244, buf, CREAM, 1.0f, FONT_BODY);
        draw_stars(560, 290, m->level, DRILL_MAX_LEVEL, 32);
        float pulse = 0.6f + 0.4f * sinf(G.time * 4.0f);
        text_center(657, 420, "Enter to see how it went", GOLD, pulse, FONT_BODY);
        hot_add(370, 62, 574, 434, HOT_KEY(KEY_ENTER));
        FOOTER({"Enter", "Finish", KEY_ENTER});
        return;
    }
    round_pips(m, 657, 92);
    if (m->streak >= 2) {
        char streak[32];
        snprintf(streak, sizeof streak, "Streak x%d", m->streak);
        draw_chip_right(930, 82, streak, GOLD);
    }
    game_area(m);
    if (m->feedback > 0.0f && m->banner[0])
        display_center(657, 140 - (0.6f - m->feedback) * 30, m->banner, GOLD,
                       clampf(m->feedback * 3, 0, 1), 40);
    switch (m->type) {
    case MG_MEMORY:
        FOOTER({"1-4", "Repeat", 0}, {"Esc", "Pause", KEY_ESC});
        break;
    case MG_HOLD:
        FOOTER({"Left", "Nudge", KEY_LEFT}, {"Right", "Nudge", KEY_RIGHT}, {"Esc", "Pause", KEY_ESC});
        break;
    case MG_MASH:
        FOOTER({"Space", "Mash!", ' '}, {"Esc", "Pause", KEY_ESC});
        break;
    default:
        FOOTER({"Space", "Act", ' '}, {"Esc", "Pause", KEY_ESC});
        break;
    }
}

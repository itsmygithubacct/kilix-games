/* The ranch hub and its sub-screens: drills, care, arena, academy, dojo,
 * bank. */
#include "render.h"

#include <math.h>
#include <string.h>

static int ranch_pose(void)
{
    if (G.kilix.fatigue >= 82 || G.kilix.stress >= 85) return POSE_TIRED;
    if (G.kilix.bond >= 75 && fmodf(G.time, 9.0f) < 1.2f) return POSE_HAPPY;
    return POSE_IDLE;
}

static void meter(float x, float y, float w, const char *label, int value,
                  uint32_t color, bool warn)
{
    char buf[32];
    text(x, y, label, warn ? CORAL : MUTED, 1.0f, FONT_SMALL);
    snprintf(buf, sizeof buf, "%d", value);
    text_right(x + w, y, buf, warn ? CORAL : CREAM, 1.0f, FONT_SMALL);
    bar(x, y + 16, w, 8, (float)value / 100.0f, warn ? CORAL : color, 0x0A1216, 1.0f);
}

static void stat_line(float x, float y, float w, int stat, int value)
{
    char buf[16];
    draw_stat_icon(stat, x + 11, y + 10, 22);
    text(x + 28, y + 2, STAT_NAMES[stat], CREAM, 1.0f, FONT_BODY);
    snprintf(buf, sizeof buf, "%d", value);
    text_right(x + w, y + 2, buf, GOLD, 1.0f, FONT_BODY);
    bar(x + 28, y + 20, w - 28, 4, (float)value / 400.0f, 0xE0A040, 0x0A1216, 0.9f);
}

static void status_panel(void)
{
    const Monster *k = &G.kilix;
    float x = 700, y = 62, w = 244;
    panel(x, y, w, 434, 1.0f);
    float nh = display_fit(k->name, 30, w - 32);
    display(x + 16, y + 12 + (30 - nh) * 0.5f, k->name, GOLD, 1.0f, nh);
    char buf[96];
    snprintf(buf, sizeof buf, "%s  -  Gen %d", LIFE_STAGE_NAMES[life_stage(k)], k->generation);
    text(x + 16, y + 48, buf, 0xF0C890, 1.0f, FONT_SMALL);
    snprintf(buf, sizeof buf, "Mood: %s", game_condition());
    text(x + 16, y + 64, buf, k->fatigue > 75 || k->hunger >= HUNGER_WARN ? CORAL : MINT,
         1.0f, FONT_SMALL);
    /* lifetime bar */
    float life = (float)k->age_weeks / (float)(k->lifespan > 0 ? k->lifespan : 1);
    rounded_rect(x + 16, y + 84, w - 32, 6, 3, 0x0A1216, 1.0f);
    rounded_rect(x + 16, y + 84, (w - 32) * clampf(life, 0.02f, 1.0f), 6, 3,
                 life > 0.85f ? CORAL : life > 0.65f ? 0xE0A040 : MINT, 1.0f);
    for (int s = 0; s < STAT_COUNT; s++)
        stat_line(x + 16, y + 100 + (float)s * 30, w - 32, s, k->stats.value[s]);
    float my = y + 288;
    meter(x + 16, my, (w - 44) * 0.5f, "Bond", k->bond, 0xE98A5C, false);
    meter(x + 28 + (w - 44) * 0.5f, my, (w - 44) * 0.5f, "Form", k->form, MINT, k->form < 30);
    meter(x + 16, my + 34, (w - 44) * 0.5f, "Fatigue", k->fatigue, 0x6CA69C, k->fatigue > 70);
    meter(x + 28 + (w - 44) * 0.5f, my + 34, (w - 44) * 0.5f, "Hunger", k->hunger, 0x6CA69C,
          k->hunger >= HUNGER_WARN);
    meter(x + 16, my + 68, (w - 44) * 0.5f, "Stress", k->stress, 0x9C8CCF, k->stress > 70);
    snprintf(buf, sizeof buf, "Rating %d", game_overall_rating());
    text(x + 28 + (w - 44) * 0.5f, my + 70, buf, CREAM, 1.0f, FONT_SMALL);
    snprintf(buf, sizeof buf, "W%d L%d", k->total_wins, k->total_losses);
    text(x + 28 + (w - 44) * 0.5f, my + 86, buf, MUTED, 1.0f, FONT_SMALL);
    int weeks_left = G.rent_paid_weeks - G.total_weeks;
    if (weeks_left < 0) weeks_left = 0;
    if (weeks_left == 0)
        snprintf(buf, sizeof buf, "Rent %d G due now", rent_amount());
    else
        snprintf(buf, sizeof buf, "Rent %d G in %d wk", rent_amount(), weeks_left);
    text(x + 16, y + 394, buf, weeks_left <= 1 ? CORAL : 0xE0B060, 1.0f, FONT_SMALL);
    snprintf(buf, sizeof buf, "Vault %d G", G.bank);
    text(x + 16, y + 411, buf, MUTED, 1.0f, FONT_SMALL);
}

static const char *ranch_message(void)
{
    const Monster *k = &G.kilix;
    if (G.toast_timer > 0.0f && G.toast[0]) return G.toast;
    if (k->hunger >= HUNGER_STARVE) return "My tummy echoes... I can't grow like this. Stew?";
    if (k->hunger >= HUNGER_WARN) return "Could we share a snack soon?";
    if (k->fatigue > 78) return "My flame feels small... maybe a catnap?";
    if (k->stress > 74) return "Can we slow down this week?";
    if (G.total_weeks - G.rent_paid_weeks >= -1 && G.bank + G.money < rent_amount())
        return "The rent collector visits soon. Do we have enough gold?";
    if (game_cup_week()) return "The Festival Cup is this week! Shall we enter?";
    if (life_stage(k) == LIFE_ELDER) return "My whiskers are grey, but my flame still burns.";
    if (k->bond > 70) return "Whatever we do, let's do it together!";
    if (k->bond < 40) return "...hmph. (Treats and brushing build trust.)";
    return "The air smells like a brand-new adventure.";
}

void draw_ranch(void)
{
    draw_scene(&A.ranch_bg, 0.02f);
    draw_weather(1.0f);
    draw_header("Hearthside Ranch");

    panel(16, 62, 250, 434, 1.0f);
    display(34, 74, "This Week", GOLD, 1.0f, 26);
    text(34, 104, "One choice moves time on.", MUTED, 1.0f, FONT_SMALL);
    static const char *labels[RANCH_ROWS] = {
        "Drills", "Academy", "Dojo", "Care Basket", "Catnap", "Bank", "Arena", "Field Guide"
    };
    static const char *keys[RANCH_ROWS] = { "D", "T", "O", "C", "R", "B", "A", "J" };
    for (int i = 0; i < RANCH_ROWS; i++) {
        const char *detail = keys[i];
        if (i == RANCH_ARENA && game_cup_week()) detail = "CUP!";
        draw_row(30, 126 + (float)i * 44, 222, 38, labels[i], detail, G.cursor == i, true,
                 HOT_MENU(i));
    }

    int pose = ranch_pose();
    draw_kilix(480, 470, 330, false, pose);
    draw_bubble(300, 72, 370, 84, 470, ranch_message());

    /* League progress under the Kilix. */
    char league[64];
    snprintf(league, sizeof league, "%s League  %d/3", RANK_NAMES[G.kilix.rank],
             game_league_wins(G.kilix.rank));
    float lw = (float)text_width(league, FONT_BODY) + 30;
    rounded_rect(480 - lw * 0.5f, 474, lw, 26, 13, 0x0E171C, 0.85f);
    text_center(480, 479, league, 0xF0C890, 1.0f, FONT_BODY);
    if (G.first_visit && G.settings.hints) {
        rounded_rect(290, 168, 380, 30, 8, 0x0E171C, 0.8f);
        text_center(480, 175, "Tip: press F1 for controls, P to pause.", MINT, 1.0f, FONT_SMALL);
    }
    status_panel();
    FOOTER({"Up/Down", "Choose", 0}, {"Enter", "Do it", KEY_ENTER}, {"H", "Hall", 'h'},
           {"V", "Save", 'v'}, {"P", "Pause", KEY_PAUSE}, {"F1", "Help", KEY_HELP});
}

/* ---- drills ---------------------------------------------------------------- */

void draw_training(void)
{
    draw_scene(&A.ranch_bg, 0.40f);
    draw_weather(0.5f);
    draw_header("Drills");
    panel(16, 62, 470, 434, 1.0f);
    for (int i = 0; i < DRILL_COUNT; i++) {
        float y = 76 + (float)i * 68;
        bool sel = G.drill_cursor == i;
        draw_row(30, y, 442, 60, "", "", sel, true, HOT_MENU(i));
        draw_stat_icon(DRILLS[i].primary, 66, y + 30, 40);
        text(96, y + 10, DRILLS[i].name, sel ? 0xFFFFFF : CREAM, 1.0f, FONT_BODY);
        text(96, y + 32, DRILLS[i].subtitle, sel ? GOLD : 0xC9A86A, 1.0f, FONT_SMALL);
        draw_stars(352, y + 12, drill_level(i), DRILL_MAX_LEVEL, 16);
        char pct[24];
        int edge = (int)lroundf((game_drill_condition(i) - 1.0f) * 100.0f);
        snprintf(pct, sizeof pct, "Edge %+d%%", edge);
        text_right(456, y + 36, pct, edge < 0 ? CORAL : edge > 0 ? MINT : MUTED, 1.0f,
                   FONT_SMALL);
    }
    int d = clampi(G.drill_cursor, 0, DRILL_COUNT - 1);
    const DrillInfo *info = &DRILLS[d];
    panel(506, 62, 438, 434, 1.0f);
    float th = display_fit(info->name, 32, 400);
    display(526, 78, info->name, GOLD, 1.0f, th);
    text_wrapped(526, 120, 400, info->description, CREAM, 1.0f, FONT_BODY, 3, 0);
    draw_kilix(640, 380, 190, false, POSE_HAPPY);
    draw_stat_icon(info->primary, 830, 250, 70);
    char buf[96];
    snprintf(buf, sizeof buf, "%s +%d-%d", STAT_NAMES[info->primary], info->min_gain,
             info->max_gain);
    text(526, 400, buf, MINT, 1.0f, FONT_BODY);
    snprintf(buf, sizeof buf, "%s +%d-%d", STAT_NAMES[info->secondary],
             (info->min_gain + 1) / 2, (info->max_gain + 1) / 2);
    text(526, 420, buf, 0xA8D8C0, 1.0f, FONT_SMALL);
    snprintf(buf, sizeof buf, "Fatigue +%d", info->fatigue);
    text(726, 400, buf, CORAL, 1.0f, FONT_BODY);
    snprintf(buf, sizeof buf, "Mastery %d/5", drill_level(d));
    text(726, 420, buf, GOLD, 1.0f, FONT_SMALL);
    if (info->inspires > 0 && !(G.moves_known & (1u << info->inspires))) {
        snprintf(buf, sizeof buf, "A brilliant run may teach %s", MOVES[info->inspires].name);
        text(526, 446, buf, 0xE8D7B0, 1.0f, FONT_SMALL);
    }
    FOOTER({"Up/Down", "Choose", 0}, {"Enter", "Train (1 week)", KEY_ENTER},
           {"Esc", "Back", KEY_ESC});
}

/* ---- care ------------------------------------------------------------------- */

void draw_care(void)
{
    draw_scene(&A.ranch_bg, 0.40f);
    draw_header("Care Basket");
    panel(16, 62, 470, 434, 1.0f);
    for (int i = 0; i < ITEM_COUNT; i++) {
        float y = 78 + (float)i * 100;
        bool sel = G.care_cursor == i;
        bool afford = G.money >= ITEMS[i].cost;
        draw_row(30, y, 442, 90, "", "", sel, afford, HOT_MENU(i));
        if (A.care[i].ok)
            sprite_draw_center(&A.care[i], 82, y + 45, 76, 0, 0.0f, afford ? 1.0f : 0.5f);
        text(132, y + 14, ITEMS[i].name, afford ? (sel ? 0xFFFFFF : CREAM) : 0x6F7F86, 1.0f,
             FONT_BODY);
        text_wrapped(132, y + 38, 250, ITEMS[i].description, MUTED, 1.0f, FONT_SMALL, 3, 0);
        char cost[24];
        snprintf(cost, sizeof cost, "%d G", ITEMS[i].cost);
        text_right(458, y + 14, cost, afford ? GOLD : CORAL, 1.0f, FONT_BODY);
    }
    const ItemInfo *it = &ITEMS[clampi(G.care_cursor, 0, ITEM_COUNT - 1)];
    panel(506, 62, 438, 434, 1.0f);
    display(526, 78, it->name, GOLD, 1.0f, display_fit(it->name, 32, 400));
    draw_kilix(725, 340, 220, false, POSE_HAPPY);
    float y = 360;
    char buf[48];
    struct { const char *label; int v; bool good_if_negative; } fx[] = {
        {"Hunger", -it->satiety, true}, {"Fatigue", it->fatigue, true},
        {"Stress", it->stress, true}, {"Bond", it->bond, false}, {"Form", it->form, false},
    };
    float x = 526;
    for (size_t i = 0; i < sizeof fx / sizeof fx[0]; i++) {
        if (fx[i].v == 0) continue;
        snprintf(buf, sizeof buf, "%s %+d", fx[i].label, fx[i].v);
        bool good = fx[i].good_if_negative ? fx[i].v < 0 : fx[i].v > 0;
        draw_chip(x, y, buf, good ? MINT : CORAL);
        x += (float)text_width(buf, FONT_SMALL) + 26;
        if (x > 860) { x = 526; y += 28; }
    }
    snprintf(buf, sizeof buf, "Hunger now %d", G.kilix.hunger);
    text(526, 446, buf, G.kilix.hunger >= HUNGER_WARN ? CORAL : MUTED, 1.0f, FONT_SMALL);
    FOOTER({"Up/Down", "Choose", 0}, {"Enter", "Give (1 week)", KEY_ENTER},
           {"Esc", "Back", KEY_ESC});
}

/* ---- arena ------------------------------------------------------------------ */

void draw_arena(void)
{
    draw_scene(&A.arena_bg, 0.12f);
    draw_header("Festival Arena");
    bool cup_row = G.arena_cursor >= OPPONENT_COUNT;
    int view = cup_row ? G.kilix.rank : OPPONENTS[clampi(G.arena_cursor, 0, OPPONENT_COUNT - 1)].league;

    /* League tabs. */
    float tx = 16;
    for (int l = 0; l < RANK_COUNT; l++) {
        float w = (928.0f - 8.0f * (RANK_COUNT - 1)) / RANK_COUNT;
        bool open = l <= G.kilix.rank;
        bool on = l == view && !cup_row;
        rounded_rect(tx, 60, w, 34, 8, on ? 0x8C3A1C : 0x0E1A21, open ? 0.92f : 0.78f);
        if (game_league_cleared(l))
            fill_circle(tx + w - 16, 77, 6, MINT, 1.0f);
        text_center(tx + w * 0.5f, 69, RANK_NAMES[l], open ? (on ? 0xFFFFFF : CREAM) : 0x8A989E,
                    1.0f, FONT_BODY);
        if (open) hot_add(tx, 60, w, 34, HOT_MENU(rival_index(l, 0)));
        tx += w + 8;
    }

    if (cup_row) {
        panel(16, 106, 928, 360, 1.0f);
        int s = (int)game_season();
        char title[64];
        snprintf(title, sizeof title, "%s Cup", SEASON_NAMES[s]);
        display(40, 124, title, GOLD, 1.0f, 44);
        text_wrapped(40, 184, 520,
                     "Three bouts against this league's rivals, back to back. Heart "
                     "carries over between bouts, so spend it wisely. Win all three "
                     "for the season's trophy and a purse worth one and a half "
                     "warden's prizes.", CREAM, 1.0f, FONT_BODY, 5, 0);
        for (int b = 0; b < CUP_BOUTS; b++)
            draw_rival(rival_index(G.kilix.rank, b), 120 + (float)b * 170, 440, 150, POSE_IDLE,
                       0, 0, 0.0f, 1.0f);
        if (A.trophy[s].ok) {
            glow(760, 280, 130, GOLD, 0.25f + 0.08f * sinf(G.time * 2.0f));
            sprite_draw_center(&A.trophy[s], 760, 280, 220, 0, 0.0f, 1.0f);
        }
        draw_row(600, 410, 320, 40, "Enter the Cup", "1 week", true, true,
                 HOT_MENU(OPPONENT_COUNT));
        FOOTER({"Up/Down", "Rivals", 0}, {"Enter", "Enter Cup", KEY_ENTER},
               {"Esc", "Back", KEY_ESC});
        return;
    }

    for (int s = 0; s < RIVALS_PER_LEAGUE; s++) {
        int idx = rival_index(view, s);
        const OpponentInfo *r = &OPPONENTS[idx];
        float x = 16 + (float)s * 312, y = 106, w = 304, h = 360;
        bool sel = G.arena_cursor == idx;
        bool unlocked = game_rival_unlocked(idx);
        bool beaten = game_rival_beaten(idx);
        uint32_t top = r->warden ? 0x3A2A3A : 0x203B4C;
        panel_tinted(x, y, w, h, sel ? color_mix(top, 0x8C3A1C, 0.6f) : top, 0x14232E, 1.0f);
        if (sel)
            stroke_round(x, y, w, h, 12, 3.0f, GOLD,
                                 0.6f + 0.3f * sinf(G.time * 5.0f));
        hot_add(x, y, w, h, HOT_MENU(idx));
        glow(x + w * 0.5f, y + 150, 90, r->accent & 0xFFFFFFu, 0.18f);
        draw_rival(idx, x + w * 0.5f, y + 230, 200, POSE_IDLE, 0, 0x1A2228,
                   unlocked ? 0.0f : 0.85f, 1.0f);
        if (!unlocked) {
            fill_rect(x + w * 0.5f - 14, y + 118, 28, 22, 0xC9A86A, 1.0f);
            ring(x + w * 0.5f, y + 118, 10, 4, 0xC9A86A, 1.0f);
        }
        float nh = display_fit(r->name, 30, w - 30);
        display(x + 16, y + 238, r->name, r->warden ? GOLD : CREAM, 1.0f, nh);
        char buf[80];
        snprintf(buf, sizeof buf, "%s - %s", r->species, STYLE_NAMES[r->style]);
        text(x + 16, y + 274, buf, 0xF0C890, 1.0f, FONT_SMALL);
        text_wrapped(x + 16, y + 292, w - 32, r->epithet, MUTED, 1.0f, FONT_SMALL, 2, 0);
        snprintf(buf, sizeof buf, "Rating %d", opponent_rating(idx));
        text(x + 16, y + 330, buf, CREAM, 1.0f, FONT_BODY);
        snprintf(buf, sizeof buf, "%d G", r->prize);
        text_right(x + w - 16, y + 330, buf, GOLD, 1.0f, FONT_BODY);
        if (r->warden) draw_chip(x + 16, y + 14, "Warden", GOLD);
        if (beaten) draw_chip_right(x + w - 14, y + 14, "Beaten", MINT);
        else if (!unlocked)
            draw_chip_right(x + w - 14, y + 14, view > G.kilix.rank ? "Locked" : "Beat 2 first",
                            MUTED);
    }
    if (game_cup_week()) {
        float pulse = 0.6f + 0.4f * sinf(G.time * 4.0f);
        rounded_rect(330, 474, 300, 28, 10, 0x8C3A1C, 0.6f + 0.3f * pulse);
        text_center(480, 480, "Festival Cup this week! (Down)", 0xFFFFFF, 1.0f, FONT_SMALL);
        hot_add(330, 474, 300, 28, HOT_MENU(OPPONENT_COUNT));
    }
    FOOTER({"Left/Right", "League", 0}, {"Up/Down", "Rival", 0},
           {"Enter", "Challenge", KEY_ENTER}, {"Esc", "Back", KEY_ESC});
}

/* ---- academy ---------------------------------------------------------------- */

void draw_academy(void)
{
    draw_scene(&A.ranch_bg, 0.45f);
    draw_header("Academy");
    if (G.academy_phase == 1) {
        float t = clampf(G.academy_clock / ACADEMY_ANIM, 0.0f, 1.0f);
        int stat = clampi(G.academy_choice, 0, STAT_COUNT - 1);
        panel(180, 70, 600, 410, 1.0f);
        char title[64];
        snprintf(title, sizeof title, "Coaching: %s", STAT_NAMES[stat]);
        display_center(480, 90, title, GOLD, 1.0f, 36);
        draw_kilix(480 + sinf(G.time * 9.0f) * 30.0f, 400, 230, (int)(G.time * 2.0f) & 1,
                   (int)(G.time * 3.0f) % 2 ? POSE_ATTACK : POSE_HAPPY);
        draw_stat_icon(stat, 300, 250, 80);
        draw_stat_icon(stat, 660, 250, 80);
        bar(260, 430, 440, 16, t, GOLD, 0x0A1216, 1.0f);
        FOOTER({"...", "Training hard", 0});
        return;
    }
    panel(16, 62, 470, 434, 1.0f);
    display(34, 74, "Private Coaching", GOLD, 1.0f, 28);
    char buf[96];
    snprintf(buf, sizeof buf, "%d G a session - one gift +%d", ACADEMY_COST, ACADEMY_GAIN);
    text(34, 108, buf, MUTED, 1.0f, FONT_SMALL);
    for (int i = 0; i < STAT_COUNT; i++) {
        float y = 132 + (float)i * 58;
        bool sel = G.academy_cursor == i;
        draw_row(30, y, 442, 50, "", "", sel, G.money >= ACADEMY_COST, HOT_MENU(i));
        draw_stat_icon(i, 66, y + 25, 34);
        text(96, y + 16, STAT_NAMES[i], sel ? 0xFFFFFF : CREAM, 1.0f, FONT_BODY);
        snprintf(buf, sizeof buf, "%d", G.kilix.stats.value[i]);
        text_right(456, y + 16, buf, GOLD, 1.0f, FONT_BODY);
    }
    panel(506, 62, 438, 434, 1.0f);
    display(526, 78, "Steady Gains", GOLD, 1.0f, 28);
    text_wrapped(526, 116, 400,
                 "Coaches drill one gift at a time. Gains are certain - no mini-game, "
                 "no luck - but the session costs gold, a week and some fatigue. "
                 "Young kits and prime Kilix gain the most.", CREAM, 1.0f, FONT_BODY, 6, 0);
    draw_kilix(725, 440, 220, false, POSE_IDLE);
    FOOTER({"Up/Down", "Choose", 0}, {"Enter", "Book (1 week)", KEY_ENTER},
           {"Esc", "Back", KEY_ESC});
}

/* ---- dojo -------------------------------------------------------------------- */

static void range_diagram(float x, float y, float w, float lo, float hi, uint32_t color)
{
    rounded_rect(x, y, w, 12, 6, 0x0A1216, 1.0f);
    rounded_rect(x + w * lo / 100.0f, y, w * (hi - lo) / 100.0f, 12, 6, color, 0.9f);
    text(x, y + 16, "close", MUTED, 1.0f, FONT_SMALL);
    text_right(x + w, y + 16, "far", MUTED, 1.0f, FONT_SMALL);
}

static const char *effect_text(MoveEffect e)
{
    switch (e) {
    case MOVE_FX_DRAIN: return "Steals Will";
    case MOVE_FX_POWERUP: return "Next hit blazes";
    case MOVE_FX_STAGGER: return "Always staggers";
    case MOVE_FX_PUSH: return "Knocks back";
    default: return "";
    }
}

void draw_dojo(void)
{
    draw_scene(&A.arena_bg, 0.45f);
    draw_header("Dojo");
    panel(16, 62, 470, 434, 1.0f);
    for (int i = 0; i < MOVE_COUNT; i++) {
        float y = 78 + (float)i * 68;
        bool sel = G.dojo_cursor == i;
        bool known = G.moves_known & (1u << i);
        draw_row(30, y, 442, 60, "", "", sel, known || G.money >= MOVES[i].price, HOT_MENU(i));
        char key[4];
        snprintf(key, sizeof key, "%d", i + 1);
        display(48, y + 14, key, known ? GOLD : MUTED, 1.0f, 30);
        text(84, y + 10, MOVES[i].name, sel ? 0xFFFFFF : CREAM, 1.0f, FONT_BODY);
        char buf[64];
        snprintf(buf, sizeof buf, "Will %d  Power %d  Aim %d%%", MOVES[i].cost, MOVES[i].power,
                 MOVES[i].accuracy);
        text(84, y + 32, buf, MUTED, 1.0f, FONT_SMALL);
        if (known) text_right(458, y + 12, "Known", MINT, 1.0f, FONT_SMALL);
        else {
            snprintf(buf, sizeof buf, "%d G", MOVES[i].price);
            text_right(458, y + 12, buf, G.money >= MOVES[i].price ? GOLD : CORAL, 1.0f, FONT_BODY);
        }
    }
    const MoveInfo *m = &MOVES[clampi(G.dojo_cursor, 0, MOVE_COUNT - 1)];
    panel(506, 62, 438, 434, 1.0f);
    display(526, 78, m->name, GOLD, 1.0f, display_fit(m->name, 32, 400));
    text_wrapped(526, 120, 400, m->description, CREAM, 1.0f, FONT_BODY, 4, 0);
    range_diagram(526, 214, 400, m->min_range, m->max_range, ORANGE);
    char buf[64];
    snprintf(buf, sizeof buf, "Scales with %s", STAT_NAMES[m->scaling]);
    draw_chip(526, 256, buf, 0xF0C890);
    if (m->effect != MOVE_FX_NONE)
        draw_chip(726, 256, effect_text(m->effect), MINT);
    draw_kilix(725, 470, 190, false, POSE_ATTACK);
    FOOTER({"Up/Down", "Choose", 0}, {"Enter", "Learn", KEY_ENTER}, {"Esc", "Back", KEY_ESC});
}

/* ---- bank ---------------------------------------------------------------------- */

void draw_bank(void)
{
    draw_scene(&A.ranch_bg, 0.50f);
    draw_header("Rent Vault");
    panel(16, 62, 470, 434, 1.0f);
    static const char *labels[BANK_ACTIONS] = {
        "Deposit 100", "Deposit 500", "Deposit all", "Withdraw 100", "Withdraw 500",
        "Withdraw all"
    };
    for (int i = 0; i < BANK_ACTIONS; i++)
        draw_row(30, 80 + (float)i * 52, 442, 44, labels[i], i < 3 ? "to vault" : "to coffers",
                 G.bank_cursor == i, true, HOT_MENU(i));
    panel(506, 62, 438, 434, 1.0f);
    display(526, 78, "Ledger", GOLD, 1.0f, 30);
    char buf[64];
    float y = 130;
    text(526, y, "Coffers", MUTED, 1.0f, FONT_BODY);
    snprintf(buf, sizeof buf, "%d G", G.money);
    display(526, y + 22, buf, GOLD, 1.0f, 34);
    text(736, y, "Vault", MUTED, 1.0f, FONT_BODY);
    snprintf(buf, sizeof buf, "%d G", G.bank);
    display(736, y + 22, buf, CREAM, 1.0f, 34);
    int weeks_left = G.rent_paid_weeks - G.total_weeks;
    if (weeks_left < 0) weeks_left = 0;
    snprintf(buf, sizeof buf, "Next rent: %d G in %d week%s", rent_amount(), weeks_left,
             weeks_left == 1 ? "" : "s");
    text(526, 220, buf, weeks_left <= 1 ? CORAL : 0xE0B060, 1.0f, FONT_BODY);
    bar(526, 246, 400, 12, (float)(G.bank + G.money) / (float)rent_amount(),
        G.bank + G.money >= rent_amount() ? MINT : CORAL, 0x0A1216, 1.0f);
    text_wrapped(526, 280, 400,
                 "The collector draws from the vault first, then the coffers. Keep "
                 "rent tucked away so a shopping spree never costs you the ranch.",
                 CREAM, 1.0f, FONT_SMALL, 4, 0);
    if (A.rent.ok)
        sprite_draw_center(&A.rent, 830, 410, 140, 0, 0.0f, 1.0f);
    FOOTER({"Up/Down", "Choose", 0}, {"Enter", "Move gold", KEY_ENTER},
           {"Esc", "Back", KEY_ESC});
}

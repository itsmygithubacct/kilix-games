/* Menus, cards and the heads-up display.  Layouts adapt to the logical view
 * size (320x200 up to 640x400) and publish mouse hotspots as they draw. */
#include "render_int.h"

#include <math.h>
#include <stdio.h>
#include <string.h>

static const uint32_t ORANGE = 0xf97316, CYAN = 0x22d3ee, GOLD = 0xfacc15,
                      INK = 0xe2e8f0, MUTED = 0x94a3b8, DIMTXT = 0x64748b;

static float ease(float t)
{
    t = clampf(t, 0, 1);
    return 1 - (1 - t) * (1 - t) * (1 - t);
}

static void fmt_time(char *buf, size_t len, int ms)
{
    if (ms <= 0) { snprintf(buf, len, "--:--.--"); return; }
    snprintf(buf, len, "%02d:%02d.%02d", ms / 60000, (ms / 1000) % 60, (ms / 10) % 100);
}

static int relic_count(uint8_t mask)
{
    int n = 0;
    for (int b = 0; b < RELICS_PER_LEVEL; b++) if (mask & (1u << b)) n++;
    return n;
}

static void menu_item(float x, float y, float w, const char *label, const char *value,
                      bool selected, bool enabled, int id, float step)
{
    if (selected) {
        float pulse = .5f + .5f * sinf(G.scene_time * 6);
        rrect(x - 4, y - 2, w + 8, 18, 3, ORANGE, .22f + pulse * .08f);
        rframe(x - 4, y - 2, w + 8, 18, 3, 1, ORANGE, .8f);
        tri(x - 10, y + 3, x - 10, y + 11, x - 5, y + 7, ORANGE, 1);
    }
    uint32_t c = !enabled ? DIMTXT : selected ? 0xffffff : INK;
    text_shadow(x + 2, y, label, c);
    if (value) text_shadow(x + w - text_width(value) - 2, y, value, selected ? GOLD : MUTED);
    /* Adjacent menu rows can be closer than the selection border. */
    float hit_h = fminf(18, step);
    hotspot(x - 4, y + 7 - hit_h / 2, w + 8, hit_h, id);
}

/* ------------------------------------------------------------ HUD */

void ui_draw_hud(void)
{
    if (G.state == GS_INTRO && G.state_timer < .3f) return;
    float W = (float)G.view_w;
    rect(0, 0, W, 19, 0x05060c, .62f);
    rect(0, 19, W, 1, 0x000000, .4f);
    /* hearts */
    float x = 4;
    for (int i = 0; i < G.max_hearts; i++) {
        bool full = i < G.hearts;
        float wob = (full && G.hearts == 1) ? sinf(G.scene_time * 12) * .8f : 0;
        draw_heart(x + i * 11, 4 + wob, full, 1.0f);
    }
    x += G.max_hearts * 11 + 4;
    /* lives */
    draw_kilix_at(x - 6, -7, 1, 0, 0, 0, .7f);
    char buf[48];
    snprintf(buf, sizeof buf, "x%d", G.lives);
    text_small(x + 10, 3, buf, INK, 1);
    x += 30;
    /* bolts toward the next life */
    draw_bolt_icon(x + 4, 10, 4);
    snprintf(buf, sizeof buf, "%02d", G.bolts % 100);
    text_small(x + 11, 3, buf, GOLD, 1);
    x += 32;
    /* relics */
    if (G.level.kind != LK_BOSS)
        for (int i = 0; i < RELICS_PER_LEVEL; i++)
            draw_relic_icon(x + 5 + i * 12, 10, 5, (G.relic_mask >> i) & 1);
    /* score and stage */
    snprintf(buf, sizeof buf, "%07d", G.score);
    text_shadow(W - text_width(buf) - 4, 1, buf, 0xffffff);
    char code[8];
    level_code(G.level_index, code, sizeof code);
    int t = (int)G.level_time;
    snprintf(buf, sizeof buf, "%s %d:%02d", code, t / 60, t % 60);
    if (W >= 380) text(W - text_width(buf) - 74, 1, buf, MUTED, 1);
    /* fuel */
    float fuel = G.player.fuel / (G.player.max_fuel > 0 ? G.player.max_fuel : 1);
    rect(4, 15, 40, 3, 0x1e293b, 1);
    rect(4, 15, 40 * fuel, 3, fuel > .35f ? CYAN : 0xef4444, 1);
    /* boss bar */
    if (G.level.kind == LK_BOSS && G.boss.active && !G.boss.defeated) {
        float bw = fminf(W - 40, 260), bx = (W - bw) / 2, by = (float)G.view_h - 16;
        float k = (float)G.boss.hp / (float)(G.boss.max_hp > 0 ? G.boss.max_hp : 1);
        text_shadow_center(W / 2, by - 15, boss_name(G.boss.type), G.boss.phase == 2 ? 0xfca5a5 : INK);
        rect(bx - 1, by - 1, bw + 2, 8, 0x000000, .8f);
        rect(bx, by, bw, 6, 0x3f0d12, 1);
        rect(bx, by, bw * k, 6, G.boss.phase == 2 ? 0xef4444 : 0xf97316, 1);
        rect(bx, by, bw * k, 2, 0xffffff, .3f);
    }
    /* banner */
    if (G.banner_timer > 0) {
        float a = clampf(G.banner_timer * 2, 0, 1);
        float by = 34;
        int w = text_width(G.banner);
        rrect(W / 2 - w / 2.0f - 10, by - 3, w + 20, 22, 4, 0x0c1020, .8f * a);
        text_center(W / 2, by, G.banner, GOLD, a);
    }
    if (G.demo) {
        if (((int)(G.scene_time * 2)) & 1)
            text_shadow_center(W / 2, (float)G.view_h - 20, "DEMO  -  PRESS ANY KEY", 0xffffff);
    } else if (G.practice) {
        text_small(4, 22, "PRACTICE", MUTED, .8f);
    }
}

/* ------------------------------------------------------------ title */

enum { TM_CONTINUE, TM_MAP, TM_SETTINGS, TM_HELP, TM_RECORDS, TM_QUIT, TM_COUNT };

static void logo(float cx, float y, int scale)
{
    float bob = sinf(G.scene_time * 1.6f) * 1.5f;
    text_big(cx, y + bob, "KILIX", ORANGE, scale);
    text_big(cx, y + bob + 15 * scale, "JPAK", CYAN, scale);
    /* jet streak under the logo */
    float w = (float)sr_text_width("KILIX", scale);
    for (int i = 0; i < 3; i++)
        rect(cx - w / 2 + i * 6, y + bob + 30 * scale + 2 + i * 3, w - i * 12, 1, ORANGE, .6f - i * .15f);
}

void ui_draw_title(void)
{
    float W = (float)G.view_w, H = (float)G.view_h;
    draw_art_cover(ART_TITLE, 1, 0);
    /* darken the right side for the menu */
    for (int i = 0; i < 24; i++)
        rect(W * .48f + i * (W * .52f / 24), 0, W * .52f / 24 + 1, H, 0x05060c, .05f + i * .022f);
    int scale = H >= 272 ? 3 : 2;
    float col = W * .74f;
    float a = ease(G.state_timer * 1.5f);
    float top = H >= 240 ? 8 : H < 200 ? 0 : 3;
    logo(col, top + (1 - a) * -30, scale);
    float my = top + 31 * scale + (H >= 240 ? 10 : 6);
    text_shadow_center(col, my - 2, "DEEP SALVAGE", 0xfde68a);
    my += H >= 240 ? 20 : 15;
    char cont[32];
    int start = G.profile.unlocked;
    bool any = G.profile.total_clears > 0 || G.profile.unlocked > 0;
    if (any) {
        int s = start;
        if (G.profile.level[s].cleared && level_campaign_next(s) >= 0) s = level_campaign_next(s);
        char code[8];
        snprintf(cont, sizeof cont, "CONTINUE %s", level_code(s, code, sizeof code));
    } else {
        snprintf(cont, sizeof cont, "NEW GAME");
    }
    const char *items[TM_COUNT] = {cont, "WORLD MAP", "SETTINGS", "HOW TO PLAY", "RECORDS", "QUIT"};
    float iw = 120;
    float step = H >= 240 ? 19 : H < 200 ? 14 : 15;
    for (int i = 0; i < TM_COUNT; i++) {
        float slide = (1 - ease(G.state_timer * 2.5f - i * .08f)) * 60;
        menu_item(col - iw / 2 + slide, my + i * step, iw, items[i], NULL, G.menu == i, true, i, step);
    }
    char best[48];
    snprintf(best, sizeof best, "BEST %07d", G.profile.high_score);
    rect(0, H - 18, W, 18, 0x05060c, .65f);
    text_small(W - text_width(best) - 6, H - 16, best, GOLD, 1);
    text_small(6, H - 16, W < 320 ? "ARROWS ENTER / MOUSE" : "ARROWS + ENTER  /  MOUSE", INK, .9f);
    if (H >= 240) text_small(W - text_width("V" KJ_VERSION) - 6, H - 32, "V" KJ_VERSION, MUTED, .8f);
}

/* ------------------------------------------------------------ map */

static Level map_level;
static int map_level_index = -1;

void ui_draw_map(void)
{
    float W = (float)G.view_w, H = (float)G.view_h;
    int sel = G.map_world * LEVELS_PER_WORLD + G.map_sel;
    draw_art_cover(ART_BG1 + G.map_world, 1, 0);
    dim(.35f);
    text_big(W / 2, 4, "WORLD MAP", 0xffffff, 1);
    float top = 26, rowh = (H - top - 74) / WORLD_COUNT;
    if (rowh > 34) rowh = 34;
    float left = 44, right = W - 22;
    if (W >= 420) left = 150;
    for (int w = 0; w < WORLD_COUNT; w++) {
        float cy = top + w * rowh + rowh / 2;
        const Palette *pal = palette_for(w);
        bool current = w == G.map_world;
        rrect(6, cy - rowh / 2 + 2, W - 12, rowh - 4, 4, current ? 0x111827 : 0x0b0f1a, current ? .85f : .6f);
        if (current) rframe(6, cy - rowh / 2 + 2, W - 12, rowh - 4, 4, 1, pal->accent, .7f);
        char label[24];
        snprintf(label, sizeof label, "%d", w + 1);
        text_shadow(14, cy - 8, label, pal->accent);
        if (W >= 420) text_small(28, cy - 6, world_name(w), current ? 0xffffff : MUTED, 1);
        float gap = (right - left) / (LEVELS_PER_WORLD - 1);
        for (int k = 0; k < LEVELS_PER_WORLD - 1; k++) {
            float x0 = left + k * gap, x1 = left + (k + 1) * gap;
            bool lit = game_level_unlocked(w * LEVELS_PER_WORLD + k + 1);
            for (float xx = x0 + 10; xx < x1 - 10; xx += 5)
                rect(xx, cy - .5f, 3, 1.5f, lit ? pal->accent : 0x3f3f46, lit ? .9f : .7f);
        }
        for (int k = 0; k < LEVELS_PER_WORLD; k++) {
            int idx = w * LEVELS_PER_WORLD + k;
            float nx = left + k * gap;
            bool unlocked = game_level_unlocked(idx);
            const LevelRecord *r = &G.profile.level[idx];
            bool selected = idx == sel;
            uint32_t fill = !unlocked ? 0x27272a : r->cleared ? 0x1f2937 : 0x0f172a;
            uint32_t edge = !unlocked ? 0x52525b : r->cleared ? GOLD : pal->accent;
            float rad = k == 3 ? 10 : 8;
            if (selected) circle(nx, cy, rad + 5 + sinf(G.scene_time * 5) * 1.5f, edge, .25f);
            circle(nx, cy, rad + 1.5f, 0x000000, .8f);
            circle(nx, cy, rad, fill, 1);
            ring(nx, cy, rad, 1.5f, edge, 1);
            const char *glyph = k == 3 ? "B" : k == 4 ? "S" : (k == 0 ? "1" : k == 1 ? "2" : "3");
            if (!unlocked) {
                rect(nx - 3, cy - 1, 6, 5, 0x71717a, 1);
                ring(nx, cy - 2, 2.5f, 1, 0x71717a, 1);
            } else {
                text_small(nx - 3, cy - 7, glyph, k == 4 ? 0xc4b5fd : 0xffffff, 1);
            }
            if (r->cleared && k != 3) {
                for (int b = 0; b < RELICS_PER_LEVEL; b++)
                    rect(nx - 5 + b * 4, cy + rad + 2, 3, 2, (r->relics >> b) & 1 ? GOLD : 0x3f3f46, 1);
            }
            if (selected) draw_kilix_at(nx - 12, cy - rad - 22 + sinf(G.scene_time * 4) * 1.5f,
                                        1, 0, 0, 0, 1);
            hotspot(nx - rad - 3, cy - rad - 3, rad * 2 + 6, rad * 2 + 6, 200 + idx);
        }
    }
    /* details */
    if (map_level_index != sel) {
        char err[96];
        if (level_parse(sel, &map_level, err, sizeof err)) map_level_index = sel;
    }
    float py = H - 70;
    panel(6, py, W - 12, 64, palette_for(G.map_world)->accent, 1);
    const LevelDef *d = level_def(sel);
    char code[8], line_buf[96];
    level_code(sel, code, sizeof code);
    bool unlocked = game_level_unlocked(sel);
    snprintf(line_buf, sizeof line_buf, "%s  %s", code, d ? d->name : "?");
    text_shadow(14, py + 5, line_buf, unlocked ? 0xffffff : MUTED);
    text_small(W - 14 - text_width(world_name(G.map_world)), py + 6,
               world_name(G.map_world), palette_for(G.map_world)->accent, 1);
    if (!unlocked) {
        text_small(14, py + 23, level_is_secret(sel) ? "FIND ALL 9 RELICS IN THIS WORLD"
                                                     : "CLEAR THE STAGE BEFORE IT TO OPEN", 0xfca5a5, 1);
    } else {
        text_small(14, py + 23, d ? d->tagline : "", 0xfde68a, 1);
        const LevelRecord *r = &G.profile.level[sel];
        char tbuf[24];
        fmt_time(tbuf, sizeof tbuf, r->best_time_ms);
        if (d && d->kind == LK_BOSS)
            snprintf(line_buf, sizeof line_buf, "BEST %s   %s", tbuf, r->cleared ? "DEFEATED" : boss_name(d->boss));
        else {
            int st = map_level_index == sel ? map_level.secret_total : 0;
            int sf = 0;
            for (int b = 0; b < 8; b++) if (r->secrets & (1u << b)) sf++;
            snprintf(line_buf, sizeof line_buf, "BEST %s  SECRETS %d/%d", tbuf, sf, st);
            for (int b = 0; b < RELICS_PER_LEVEL; b++)
                draw_relic_icon(W - 52 + b * 14, py + 47, 5.5f, (r->relics >> b) & 1);
        }
        text_small(14, py + 40, line_buf, INK, 1);
    }
    if (W >= 420) text_small(W - 8 - text_width("ENTER PLAY  ESC BACK"), 6, "ENTER PLAY  ESC BACK", MUTED, .85f);
    hotspot(0, 0, 60, 22, 99);
}

/* ------------------------------------------------------------ settings */

enum { SET_VOLUME, SET_MUSIC, SET_SFX, SET_DIFF, SET_SHAKE, SET_PARTICLES,
       SET_MOUSE, SET_BACK, SET_COUNT };

void ui_draw_settings(void)
{
    float W = (float)G.view_w, H = (float)G.view_h;
    if (G.prev_state != GS_PAUSE) { draw_art_cover(ART_BG2, 1, 0); dim(.55f); }
    text_big(W / 2, 4, "SETTINGS", 0xffffff, H < 210 ? 1 : 2);
    float pw = fminf(W - 24, 300), px = (W - pw) / 2;
    float py = H < 210 ? 32 : 44;
    float step = H >= 240 ? 20 : H < 210 ? 16 : 17;
    panel(px, py - 8, pw, step * SET_COUNT + 14, CYAN, ease(G.state_timer * 3));
    static const char *const DIFF[DIFF_COUNT] = {"EASY", "NORMAL", "HARD"};
    char vol[24];
    int v = G.settings.volume;
    snprintf(vol, sizeof vol, "%d", v);
    const char *labels[SET_COUNT] = {"VOLUME", "MUSIC", "SOUND FX", "DIFFICULTY",
                                     "SCREEN SHAKE", "PARTICLES", "MOUSE AIM", "BACK"};
    const char *values[SET_COUNT] = {
        "", G.settings.music ? "ON" : "OFF", G.settings.sfx ? "ON" : "OFF",
        DIFF[G.settings.difficulty], G.settings.shake ? "ON" : "OFF",
        G.settings.particles ? "FULL" : "LOW", G.settings.mouse_aim ? "ON" : "OFF", NULL};
    for (int i = 0; i < SET_COUNT; i++) {
        float y = py + i * step;
        bool sel = G.settings_sel == i;
        menu_item(px + 18, y, pw - 36, labels[i], i == SET_VOLUME ? NULL : values[i], sel, true, i, step);
        if (i == SET_VOLUME) {
            float bx = px + pw - 18 - 92;
            for (int k = 0; k < 10; k++)
                rect(bx + k * 9, y + 10 - k * .8f, 7, 4 + k * .8f, k < v ? (sel ? GOLD : CYAN) : 0x334155, 1);
        }
        if (i != SET_BACK) {
            float hit_h = fminf(18, step);
            hotspot(px + 2, y + 7 - hit_h / 2, 14, hit_h, 100 + i * 2);
            hotspot(px + pw - 16, y + 7 - hit_h / 2, 14, hit_h, 100 + i * 2 + 1);
            if (sel) {
                tri(px + 12, y + 2, px + 12, y + 12, px + 6, y + 7, GOLD, 1);
                tri(px + pw - 12, y + 2, px + pw - 12, y + 12, px + pw - 6, y + 7, GOLD, 1);
            }
        }
    }
    const char *tip = "";
    switch (G.settings_sel) {
    case SET_DIFF: tip = G.settings.difficulty == DIFF_EASY ? "5 HEARTS, 5 LIVES, EASIER BOSSES"
                       : G.settings.difficulty == DIFF_HARD ? "2 HEARTS, 2 LIVES, HARDER BOSSES"
                       : "3 HEARTS, 3 LIVES"; break;
    case SET_MOUSE: tip = "CLICK TO FIRE TOWARD THE POINTER"; break;
    case SET_PARTICLES: tip = "LOW TRIMS EFFECTS ON SLOW TERMINALS"; break;
    default: tip = "LEFT / RIGHT CHANGES, ESC RETURNS"; break;
    }
    text_small(W / 2 - text_width(tip) / 2.0f, H - 19, tip, MUTED, 1);
}

/* ------------------------------------------------------------ help */

static void key_row(float x, float y, const char *keys, const char *what)
{
    rrect(x, y - 1, (float)text_width(keys) + 8, 15, 3, 0x1e293b, 1);
    rframe(x, y - 1, (float)text_width(keys) + 8, 15, 3, 1, 0x475569, 1);
    text_small(x + 4, y, keys, 0xffffff, 1);
    text_small(x + text_width(keys) + 14, y, what, INK, 1);
}

void ui_draw_help(void)
{
    float W = (float)G.view_w, H = (float)G.view_h;
    if (G.prev_state != GS_PAUSE) { draw_art_cover(ART_BG3, 1, 0); dim(.6f); }
    static const char *const TITLES[3] = {"CONTROLS", "SALVAGE GUIDE", "MACHINES"};
    /* Keep all nine rows and the page controls visible at 300x187. */
    bool compact = H < 216;
    text_big(W / 2, 4, TITLES[G.help_page], 0xffffff, compact ? 1 : 2);
    float px = 10, py = compact ? 27 : 40, pw = W - 20;
    float ph = H - py - (compact ? 18 : 24);
    panel(px, py - 6, pw, ph, ORANGE, 1);
    float step = ph > 200 ? 17 : G.help_page == 0 ? 16 : 15;
    if (G.help_page == 0) {
        float x = px + 10, y = py;
        key_row(x, y, "ARROWS A/D", "RUN"); y += step;
        key_row(x, y, "SPACE Z K", "JUMP. HOLD TO JETPACK"); y += step;
        key_row(x, y, "X J", "BLASTER - HOLD TO AUTOFIRE"); y += step;
        key_row(x, y, "UP/DOWN + X", "AIM IN FLIGHT"); y += step;
        key_row(x, y, "DOWN", "DROP THROUGH LEDGES"); y += step;
        key_row(x, y, "P ESC", "PAUSE. R TO BEACON"); y += step;
        key_row(x, y, "MOUSE", "CLICK TO FIRE AT POINTER"); y += step;
        key_row(x, y, "GAMEPAD", "A JUMP, X/B FIRE, START"); y += step;
        if (W >= 400) draw_kilix_at(px + pw - 60, py + 10, -1, 7, G.scene_time * 6, 0, 2.0f);
    } else if (G.help_page == 1) {
        float x = px + 12, y = py + 2;
        draw_bolt_icon(x + 5, y + 7, 4); text_small(x + 16, y, "100 BOLTS GIVE AN EXTRA LIFE", INK, 1); y += step;
        draw_relic_icon(x + 5, y + 7, 6, true); text_small(x + 16, y, "3 RELICS/STAGE OPEN VAULTS", INK, 1); y += step;
        draw_heart(x, y + 2, true, 1); text_small(x + 16, y, "HEART CRYSTAL - HEAL 1 HEART", INK, 1); y += step;
        circle(x + 5, y + 7, 4, CYAN, 1); text_small(x + 16, y, "BEACON - CHECKPOINT, +1 HP", INK, 1); y += step;
        ring(x + 5, y + 7, 5, 2, CYAN, 1); text_small(x + 16, y, "REACH THE EXIT GATE TO CLEAR", INK, 1); y += step;
        tri(x, y + 12, x + 5, y + 2, x + 10, y + 12, 0xcbd5e1, 1); text_small(x + 16, y, "SPIKES, THORNS, LASERS HURT", INK, 1); y += step;
        rect(x, y + 4, 10, 8, 0xff7a1a, 1); text_small(x + 16, y, "MOLTEN POOLS SEND YOU BACK", INK, 1); y += step;
        rect(x, y + 4, 10, 8, 0x78716c, 1); text_small(x + 16, y, "SHOOT CRACKS. TRY FAKE WALLS.", INK, 1); y += step;
        rect(x, y + 4, 10, 8, 0x38bdf8, 1); text_small(x + 16, y, "SPRINGS, FANS, WATER MOVE YOU", INK, 1);
    } else {
        static const int kinds[8] = {E_CRAWLER, E_HOPPER, E_TURRET, E_BAT, E_SPORE, E_BEETLE, E_SENTINEL, E_DRIPPER};
        static const char *const tips[8] = {
            "CRAWLER - STOMP OR SHOOT", "HOPPER - TWO HITS", "TURRET - AIMS AT YOU",
            "GLOW BAT - SWOOPS NEAR", "SPORE POD - DON'T STOMP", "SHELL BEETLE - SHOOT ITS BACK",
            "SENTINEL - SHOOT, NEVER STOMP", "DRIP CRYSTAL - FALLS WHEN BELOW"};
        bool two = W >= 600;
        for (int i = 0; i < 8; i++) {
            float x = px + 10 + (two ? (i / 4) * (pw / 2) : 0);
            float y = py + (two ? (i % 4) * (step * 1.6f) : i * step);
            draw_enemy_icon(kinds[i], x + 8, y + 7, two ? 18 : 14);
            text_small(x + 22, y, tips[i], INK, 1);
        }
        text_small(px + 10, py + ph - 23, "BOSSES FLASH RED, THEN STRIKE", 0xfca5a5, 1);
    }
    char pg[16];
    snprintf(pg, sizeof pg, "%d / 3", G.help_page + 1);
    text_center(W / 2, H - 18, pg, MUTED, 1);
    text_small(8, H - 16, "< PREV", MUTED, 1);
    text_small(W - 52, H - 16, "NEXT >", MUTED, 1);
    hotspot(0, H - 22, 70, 22, 98);
    hotspot(W - 70, H - 22, 70, 22, 97);
}

/* ------------------------------------------------------------ records */

void ui_draw_records(void)
{
    float W = (float)G.view_w, H = (float)G.view_h;
    draw_art_cover(ART_BG4, 1, 0);
    dim(.55f);
    text_big(W / 2, 4, "RECORDS", 0xffffff, H < 210 ? 1 : 2);
    const Profile *p = &G.profile;
    float px = 12, py = H < 210 ? 31 : 44, pw = W - 24;
    panel(px, py - 8, pw, H - py - 18, GOLD, 1);
    char buf[64];
    int relics = 0, secrets = 0, clears = 0;
    for (int i = 0; i < LEVEL_COUNT; i++) {
        relics += relic_count(p->level[i].relics);
        for (int b = 0; b < 8; b++) if (p->level[i].secrets & (1u << b)) secrets++;
        if (p->level[i].cleared) clears++;
    }
    float y = py, step = H >= 240 ? 17 : 16;
    snprintf(buf, sizeof buf, "HIGH SCORE       %07d", p->high_score); text_small(px + 12, y, buf, GOLD, 1); y += step;
    snprintf(buf, sizeof buf, "STAGES CLEARED   %d / %d", clears, LEVEL_COUNT); text_small(px + 12, y, buf, INK, 1); y += step;
    snprintf(buf, sizeof buf, "RELICS FOUND     %d / %d", relics, (LEVEL_COUNT - WORLD_COUNT) * RELICS_PER_LEVEL); text_small(px + 12, y, buf, INK, 1); y += step;
    snprintf(buf, sizeof buf, "SECRET AREAS     %d", secrets); text_small(px + 12, y, buf, INK, 1); y += step;
    snprintf(buf, sizeof buf, "GUARDIANS BEATEN %d", p->bosses); text_small(px + 12, y, buf, INK, 1); y += step;
    snprintf(buf, sizeof buf, "BOLTS SALVAGED   %d", p->total_bolts); text_small(px + 12, y, buf, INK, 1); y += step;
    snprintf(buf, sizeof buf, "TUMBLES          %d", p->total_deaths); text_small(px + 12, y, buf, INK, 1); y += step;
    snprintf(buf, sizeof buf, "STATION SAVED    %d", p->victories); text_small(px + 12, y, buf, INK, 1); y += step + 4;
    for (int w = 0; w < WORLD_COUNT && y + 14 <= H - 26; w++) {
        int got = 0, total = 0;
        for (int k = 0; k < LEVELS_PER_WORLD; k++) {
            const LevelRecord *r = &p->level[w * LEVELS_PER_WORLD + k];
            total += 1 + (k == 3 ? 0 : RELICS_PER_LEVEL);
            got += (r->cleared ? 1 : 0) + (k == 3 ? 0 : relic_count(r->relics));
        }
        float bx = px + 120, bw = pw - 160;
        text_small(px + 12, y, world_name(w), palette_for(w)->accent, 1);
        rect(bx, y + 4, bw, 6, 0x1e293b, 1);
        rect(bx, y + 4, bw * got / (float)total, 6, palette_for(w)->accent, 1);
        snprintf(buf, sizeof buf, "%d%%", got * 100 / total);
        text_small(bx + bw + 6, y, buf, INK, 1);
        y += 14;
    }
    text_small(W / 2 - 50, H - 14, "ENTER OR ESC", MUTED, .9f);
}

/* ------------------------------------------------------------ cards */

void ui_draw_intro(void)
{
    float W = (float)G.view_w, H = (float)G.view_h;
    float t = G.state_timer;
    float in = ease(t * 3.0f), out = t > 1.5f ? ease((t - 1.5f) * 3) : 0;
    float a = in * (1 - out);
    float band = 64;
    float y = H * .40f - band / 2;
    rect(0, y, W, band, 0x05060c, .78f * a);
    rect(0, y, W * in, 2, ORANGE, a);
    rect(W - W * in, y + band - 2, W * in, 2, CYAN, a);
    char code[8], buf[80];
    level_code(G.level_index, code, sizeof code);
    const Palette *pal = palette_for(G.level.world);
    float slide = (1 - in) * 80 + out * -80;
    if (G.level.kind == LK_BOSS) {
        snprintf(buf, sizeof buf, "%s  GUARDIAN", code);
        text_small(W / 2 - text_width(buf) / 2.0f + slide, y + 6, buf, 0xfca5a5, a);
        text_big(W / 2 - slide, y + 22, boss_name(G.level.boss), 0xffffff, 1);
        text_small(W / 2 - text_width(boss_title(G.level.boss)) / 2.0f + slide, y + 44,
                   boss_title(G.level.boss), pal->accent, a);
    } else {
        snprintf(buf, sizeof buf, "%s  %s", world_name(G.level.world), code);
        text_small(W / 2 - text_width(buf) / 2.0f + slide, y + 6, buf, pal->accent, a);
        text_big(W / 2 - slide, y + 22, G.level.name, 0xffffff, 1);
        text_small(W / 2 - text_width(G.level.tagline) / 2.0f + slide, y + 44, G.level.tagline, 0xfde68a, a);
    }
}

enum { PM_RESUME, PM_RETRY, PM_SETTINGS, PM_HELP, PM_QUIT, PM_COUNT };

void ui_draw_pause(void)
{
    float W = (float)G.view_w, H = (float)G.view_h;
    dim(.55f);
    float pw = 170, ph = 22 + PM_COUNT * 18 + 10;
    float px = (W - pw) / 2, py = (H - ph) / 2;
    panel(px, py, pw, ph, CYAN, ease(G.state_timer * 4));
    text_center(W / 2, py + 4, "PAUSED", 0xffffff, 1);
    const char *items[PM_COUNT] = {"RESUME", "BACK TO BEACON", "SETTINGS", "HOW TO PLAY", "QUIT TO MAP"};
    for (int i = 0; i < PM_COUNT; i++)
        menu_item(px + 22, py + 26 + i * 18, pw - 44, items[i], NULL, G.pause_sel == i, true, i, 18);
}

void ui_draw_results(void)
{
    float W = (float)G.view_w, H = (float)G.view_h;
    dim(.5f * ease(G.state_timer * 3));
    float pw = fminf(W - 20, 300), ph = fminf(H - 20, 190);
    float px = (W - pw) / 2, py = (H - ph) / 2 + (1 - ease(G.state_timer * 3)) * 40;
    panel(px, py, pw, ph, GOLD, 1);
    const char *head = G.level.kind == LK_BOSS ? "GUARDIAN DOWN!" :
                       G.level.kind == LK_SECRET ? "VAULT CLEARED!" : "STAGE CLEAR!";
    text_big(W / 2, py + 6, head, GOLD, 1);
    float t = G.state_timer;
    float y = py + 30, step = ph > 170 ? 16 : 14;
    char buf[64], tb[24];
    float lx = px + 18, rx = px + pw - 18;
#define ROW(label, value, color, delay) do { \
        if (t > (delay)) { \
            text_small(lx, y, label, INK, 1); \
            text_small(rx - text_width(value), y, value, color, 1); \
        } y += step; } while (0)
    fmt_time(tb, sizeof tb, (int)(G.level_time * 1000));
    ROW("TIME", tb, G.new_record ? 0x86efac : INK, .2f);
    if (G.new_record && t > .2f && ((int)(t * 4) & 1)) text_small(lx + 46, y - step, "NEW BEST", 0x86efac, 1);
    snprintf(buf, sizeof buf, "%d / %d", G.bolts_level, G.level.bolt_total);
    ROW("BOLTS", buf, GOLD, .35f);
    if (G.level.kind != LK_BOSS) {
        if (t > .5f) {
            text_small(lx, y, "RELICS", INK, 1);
            for (int i = 0; i < RELICS_PER_LEVEL; i++) draw_relic_icon(rx - 34 + i * 13, y + 7, 5, (G.relic_mask >> i) & 1);
        }
        y += step;
        snprintf(buf, sizeof buf, "%d / %d", G.secrets_level, G.level.secret_total);
        ROW("SECRETS", buf, 0xc4b5fd, .65f);
    }
    snprintf(buf, sizeof buf, "+%d", G.clear_bonus_time);
    ROW("TIME BONUS", buf, INK, .8f);
    if (G.clear_bonus_relics) { snprintf(buf, sizeof buf, "+%d", G.clear_bonus_relics); ROW("ALL RELICS", buf, GOLD, .9f); }
    if (G.clear_bonus_bolts) { snprintf(buf, sizeof buf, "+%d", G.clear_bonus_bolts); ROW("EVERY BOLT", buf, GOLD, 1.0f); }
    snprintf(buf, sizeof buf, "%07d", G.score);
    if (t > 1.1f) {
        text_shadow(lx, py + ph - 38, "SCORE", 0xffffff);
        text_shadow(rx - text_width(buf), py + ph - 38, buf, 0xffffff);
    }
#undef ROW
    if (t > .6f && ((int)(t * 2.5f) & 1))
        text_center(W / 2, py + ph - 18, "ENTER TO CONTINUE", MUTED, 1);
    hotspot(px, py, pw, ph, 0);
}

void ui_draw_gameover(void)
{
    float W = (float)G.view_w, H = (float)G.view_h;
    dim(.65f * ease(G.state_timer * 2));
    float a = ease(G.state_timer * 2);
    text_big(W / 2, H * .30f, "GAME OVER", 0xef4444, H >= 240 ? 3 : 2);
    char buf[48];
    snprintf(buf, sizeof buf, "SCORE %07d", G.score);
    text_center(W / 2, H * .30f + 56, buf, 0xffffff, a);
    if (G.state_timer > .8f) {
        text_center(W / 2, H * .62f, "ENTER  CONTINUE (HALF SCORE)", INK, 1);
        text_center(W / 2, H * .62f + 18, "ESC  WORLD MAP", MUTED, 1);
    }
    hotspot(0, 0, W, H, 0);
}

void ui_draw_victory(void)
{
    float W = (float)G.view_w, H = (float)G.view_h;
    float t = G.state_timer;
    draw_art_cover(ART_TITLE, 1, 0);
    dim(.55f);
    /* fireworks: stateless, from time and a hash */
    for (int k = 0; k < 6; k++) {
        float period = 1.6f + k * .23f;
        float local = fmodf(t + k * .37f, period);
        int burst = (int)((t + k * .37f) / period);
        float cx = W * (.15f + .7f * fmodf(k * .37f + burst * .61f, 1.0f));
        float cy = H * (.15f + .35f * fmodf(k * .53f + burst * .29f, 1.0f));
        float r = local * 40;
        uint32_t col = (k % 3 == 0) ? ORANGE : (k % 3 == 1) ? CYAN : GOLD;
        float a = clampf(1 - local / period, 0, 1);
        for (int i = 0; i < 14; i++) {
            float ang = i * PI * 2 / 14;
            rect(cx + cosf(ang) * r, cy + sinf(ang) * r + local * local * 8, 2, 2, col, a);
        }
    }
    float ps = fminf(H * .5f, 160);
    if (!draw_portrait(W * .26f, H * .48f, ps, ease(t))) draw_kilix_at(W * .26f - 24, H * .4f, 1, 0, 0, 0, 2);
    float cx = W * .66f;
    text_big(cx, 14, "THE STATION", GOLD, 1);
    text_big(cx, 32, "IS SAFE!", GOLD, 1);
    static const char *const LINES[] = {
        "THE HOARDER'S VAULT IS OPEN",
        "AND EVERY STAR CAME HOME.",
        "",
        "KILIX JPAK: DEEP SALVAGE",
        "CODE, LEVELS AND SOUND BY",
        "THE KILIX GAMES TEAM",
        "",
        "THANK YOU FOR PLAYING!",
    };
    int n = (int)(sizeof LINES / sizeof LINES[0]);
    float step = H >= 280 ? 16 : 13;
    float y0 = 54;
    /* short views keep the story and the thanks, and drop the credits */
    bool compact = y0 + n * step > H - 40;
    for (int i = 0, row = 0; i < n; i++) {
        if (compact && i >= 2 && i <= 6) continue;
        float y = y0 + row * step;
        if (t > .4f + i * .25f) text_small(cx - text_width(LINES[i]) / 2.0f, y, LINES[i], INK, 1);
        row++;
    }
    char buf[48];
    snprintf(buf, sizeof buf, "FINAL SCORE %07d", G.score);
    if (t > 3) text_shadow_center(cx, H - 34, buf, 0xffffff);
    if (t > 2 && ((int)(t * 2) & 1)) text_center(cx, H - 16, "ENTER", MUTED, 1);
    hotspot(0, 0, W, H, 0);
}

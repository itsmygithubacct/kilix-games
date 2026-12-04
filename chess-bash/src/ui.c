/*
 * Chess Bash interface: title and menu pages, overlays, the in-game HUD,
 * the promotion chooser and the end-of-game panel.  Everything clickable
 * registers a hit rectangle as it is drawn, so the mouse always agrees with
 * what is on screen.
 */
#include "render_int.h"

#include <math.h>
#include <stdio.h>
#include <string.h>

#define C_PANEL   0x0c1222
#define C_PANEL2  0x18213a
#define C_EDGE    0xc9a44a
#define C_GOLD    0xf5c542
#define C_TEXT    0xf3ead6
#define C_MUTED   0x9aa6bd
#define C_DIM     0x5a6480
#define C_RED     0xff7a5c
#define C_BLUE    0x4fd8ff
#define C_GOOD    0x6ee7a0
#define C_BAD     0xff7b7b

static const char *const VERSION_TEXT = "v0.3.0";

/* ---------- building blocks ---------- */

static void round_rect(float x, float y, float w, float h, float r, uint32_t rgb, float a)
{
    sr_fill_round_rect(&canvas, x, y, w, h, r, rgb, a);
}

static void round_stroke(float x, float y, float w, float h, float r, float line,
                         uint32_t rgb, float a)
{
    sr_stroke_round_rect(&canvas, x, y, w, h, r, line, rgb, a);
}

static void panel(int x, int y, int w, int h)
{
    round_rect((float)x + 5, (float)y + 7, (float)w, (float)h, 12, 0x000000, 0.45f);
    round_rect((float)x, (float)y, (float)w, (float)h, 12, C_PANEL, 0.93f);
    round_rect((float)x + 3, (float)y + 3, (float)w - 6, (float)h * 0.35f, 10, C_PANEL2, 0.35f);
    round_stroke((float)x + 0.5f, (float)y + 0.5f, (float)w - 1, (float)h - 1, 12, 2.0f,
                 C_EDGE, 0.75f);
    round_stroke((float)x + 4.5f, (float)y + 4.5f, (float)w - 9, (float)h - 9, 9, 1.0f,
                 C_EDGE, 0.18f);
}

/* gold heading with small diamond ornaments */
static void heading(float cx, float y, const char *text, int scale)
{
    int tw = text_width(text, scale);
    draw_text_banner(cx, y, text, C_GOLD, 1, scale);
    float oy = y + 8.0f * scale;
    float gap = 14.0f;
    for (int side = -1; side <= 1; side += 2) {
        float ex = cx + side * (tw * 0.5f + gap);
        draw_line(ex, oy, ex + side * 46.0f, oy, 2, C_EDGE, 0.7f);
        fill_diamond(ex + side * 50.0f, oy, 9, 9, C_GOLD, 0.9f);
    }
}

static void row_highlight(int x, int y, int w, int h, float t)
{
    float pulse = 0.85f + 0.15f * sinf(t * 5.0f);
    round_rect((float)x, (float)y, (float)w, (float)h, 6, C_GOLD, 0.16f * pulse);
    round_stroke((float)x + 0.5f, (float)y + 0.5f, (float)w - 1, (float)h - 1, 6, 1.0f,
                 C_GOLD, 0.55f * pulse);
    fill_triangle((float)x + 6, (float)y + h * 0.5f - 5, (float)x + 6, (float)y + h * 0.5f + 5,
                  (float)x + 12, (float)y + h * 0.5f, C_GOLD, 0.95f);
}

static void dim_screen(float a)
{
    fill_rect(0, 0, W, H, 0x02040a, a);
}

static void vignette(float strength, uint32_t color)
{
    int steps = 10;
    for (int i = 0; i < steps; i++) {
        float a = strength * (1.0f - (float)i / steps) * 0.16f;
        int mx = (int)(W * 0.012f * i), my = (int)(H * 0.012f * i);
        int bw = (int)(W * 0.012f) + 1, bh = (int)(H * 0.012f) + 1;
        fill_rect(mx, my, W - 2 * mx, bh, color, a);
        fill_rect(mx, H - my - bh, W - 2 * mx, bh, color, a);
        fill_rect(mx, my + bh, bw, H - 2 * my - 2 * bh, color, a);
        fill_rect(W - mx - bw, my + bh, bw, H - 2 * my - 2 * bh, color, a);
    }
}

/* a small button; returns its width.  Icon < 0 draws the label only. */
static int button(int id, int x, int y, int h, const char *label, int icon,
                  bool enabled, bool focus)
{
    bool hover = G.hover_hit == id && enabled;
    bool has_icon = icon >= 0 && (icon < 8 ? icon_atlas.ok : icon2_atlas.ok);
    int tw = label && *label ? text_width(label, 1) : 0;
    int w = (has_icon ? h - 4 : 0) + tw + (tw ? 18 : 6) + (has_icon && tw ? 2 : 0);
    if (w < h) w = h;
    uint32_t fill = hover || focus ? 0x2a3554 : 0x141b2e;
    round_rect((float)x, (float)y, (float)w, (float)h, 7, fill, enabled ? 0.92f : 0.6f);
    round_stroke((float)x + 0.5f, (float)y + 0.5f, (float)w - 1, (float)h - 1, 7, 1.0f,
                 hover || focus ? C_GOLD : C_EDGE, enabled ? (hover || focus ? 0.9f : 0.45f) : 0.2f);
    int cx = x + 8;
    if (has_icon) {
        draw_icon(icon, (float)cx + (h - 8) * 0.5f - 2, (float)y + h * 0.5f, (float)(h - 6),
                  enabled ? 1.0f : 0.35f);
        cx += h - 4;
    }
    if (tw)
        draw_text((float)cx + (has_icon ? 0 : 1), (float)y + (h - 16) * 0.5f, label,
                  enabled ? (hover || focus ? C_GOLD : C_TEXT) : C_DIM, 1, 1);
    if (enabled) hit_add(id, x, y, w, h);
    return w;
}

static int button_width(const char *label, int icon, int h)
{
    bool has_icon = icon >= 0 && (icon < 8 ? icon_atlas.ok : icon2_atlas.ok);
    int tw = label && *label ? text_width(label, 1) : 0;
    int w = (has_icon ? h - 4 : 0) + tw + (tw ? 18 : 6) + (has_icon && tw ? 2 : 0);
    return w < h ? h : w;
}

static void stars(float x, float y, int count, int of, float size)
{
    for (int i = 0; i < of; i++) {
        bool lit = i < count;
        float cx = x + i * (size + 2) + size * 0.5f;
        if (icon2_atlas.ok) {
            draw_icon(ICON_STAR, cx, y + size * 0.5f, size, lit ? 1.0f : 0.18f);
        } else {
            fill_diamond(cx, y + size * 0.5f, size * 0.8f, size * 0.8f,
                         lit ? C_GOLD : C_DIM, lit ? 1.0f : 0.5f);
        }
    }
}

static void toggle_pill(float x, float y, bool on)
{
    round_rect(x, y, 44, 20, 10, on ? 0x2f7d4f : 0x2a2f40, 0.95f);
    fill_circle(on ? x + 33 : x + 11, y + 10, 7.5f, on ? 0xe8fff0 : 0x8b93a8, 1.0f);
}

static void slider(float x, float y, float w, int value, int max)
{
    round_rect(x, y + 6, w, 8, 4, 0x2a2f40, 0.95f);
    float f = (float)value / (float)max;
    if (f > 0) round_rect(x, y + 6, w * f, 8, 4, C_GOLD, 0.9f);
    fill_circle(x + w * f, y + 10, 8, 0xfff4d6, 1.0f);
    fill_circle(x + w * f, y + 10, 4, C_EDGE, 1.0f);
}

/* word-wrapped centred paragraph; returns the height used */
static int paragraph(float cx, float y, float max_w, const char *text, uint32_t col, float a)
{
    char line[160];
    int lines = 0;
    const char *p = text;
    while (*p) {
        int n = 0, last_space = -1;
        while (p[n] && p[n] != '\n') {
            if (p[n] == ' ') last_space = n;
            if (text_width("M", 1) * (n + 1) > max_w && last_space > 0) {
                n = last_space;
                break;
            }
            n++;
            if (n >= (int)sizeof line - 1) break;
        }
        memcpy(line, p, (size_t)n);
        line[n] = '\0';
        draw_text_center(cx, y + lines * 20.0f, line, col, a, 1);
        lines++;
        p += n;
        while (*p == ' ' || *p == '\n') p++;
    }
    return lines * 20;
}

static void back_button(int x, int y)
{
    button(HIT_BACK, x, y, 30, "Back", -1, true, false);
}

/* ---------- logo ---------- */

static void draw_logo(float cx, float y, int scale, float alpha)
{
    const char *t = "CHESS BASH";
    int tw = text_width(t, scale);
    float x = cx - tw * 0.5f;
    for (int d = scale; d >= 1; d--)
        draw_text(x + d * 0.5f, y + d, t, rgb_mix(0x6b2d08, 0x241004, (float)d / scale), alpha, scale);
    /* a dark outline all round, then a doubled stroke for weight */
    for (int oy = -2; oy <= 2; oy += 2)
        for (int ox = -2; ox <= 2 + scale / 2; ox += 2)
            draw_text(x + ox, y + oy, t, 0x241004, alpha, scale);
    for (int b = 0; b <= scale / 2; b++)
        draw_text(x + b, y, t, 0xffb21e, alpha, scale);
    /* bright upper half, as if lit from above */
    sr_canvas_set_clip(&canvas, 0, (int)y, W, (int)(y + 7.0f * scale));
    for (int b = 0; b <= scale / 2; b++)
        draw_text(x + b, y, t, 0xffe27a, alpha, scale);
    sr_canvas_reset_clip(&canvas);
    sr_canvas_set_clip(&canvas, 0, (int)y, W, (int)(y + 2.0f * scale));
    for (int b = 0; b <= scale / 2; b++)
        draw_text(x + b, y, t, 0xfff6d0, alpha, scale);
    sr_canvas_reset_clip(&canvas);
}

static void draw_crest(float cx, float cy, float size, float alpha)
{
    if (!crest_img.ok) return;
    draw_image(&crest_img, 0, 0, crest_img.w, crest_img.h,
               cx - size * 0.5f, cy - size * 0.5f, size, size, alpha, true);
}

/* ---------- intro ---------- */

void ui_draw_intro(void)
{
    float t = G.intro_t;
    clear_bg(0x000000, 0x02040a);

    float img_a = ease_smooth(clampf((t - 0.4f) / 1.2f, 0, 1));
    if (img_a > 0.01f && title_img.ok) {
        draw_bitmap_cover_zoom(&title_img, 1.0f + 0.05f * t);
        fill_rect(0, 0, W, H, 0x000000, 1.0f - img_a * 0.70f);
    }
    fx_draw(false);
    int scale = W >= 820 && H >= 520 ? 5 : 3;
    float crest_a = ease_smooth(clampf((t - 0.7f) / 0.8f, 0, 1));
    float crest_size = fminf(H * 0.34f, 220.0f);
    float crest_cy = H * 0.12f + crest_size * 0.5f;
    float logo_y = crest_cy + crest_size * 0.5f + 8;
    if (crest_a > 0)
        draw_crest(W * 0.5f, crest_cy - 30.0f * (1.0f - crest_a),
                   crest_size * (0.9f + 0.1f * crest_a), crest_a);

    if (t > 1.1f) {
        float tt = clampf((t - 1.1f) / 0.55f, 0, 1);
        float over = tt < 0.8f ? tt / 0.8f : 1.0f + 0.12f * sinf((tt - 0.8f) / 0.2f * 3.14159f);
        draw_logo(W * 0.5f, logo_y + (1.0f - over) * 60.0f, scale, ease_smooth(tt));
    }
    float tag_y = logo_y + 16.0f * scale + 14;
    if (t > 1.9f) {
        float a = ease_smooth(clampf((t - 1.9f) / 0.7f, 0, 1));
        const char *tag = "a battle of wits and steel";
        int tw = text_width(tag, 1) + 30;
        round_rect((W - tw) * 0.5f, tag_y - 4, (float)tw, 24, 12, 0x05070d, 0.75f * a);
        draw_text_center(W * 0.5f, tag_y, tag, 0xe2e8ff, a, 1);
    }
    if (t > 2.8f) {
        float pulse = 0.55f + 0.45f * sinf(t * 4.0f);
        int sc = W >= 820 ? 2 : 1;
        const char *msg = "press any key";
        int tw = text_width(msg, sc) + 40;
        float py = H * 0.82f;
        round_rect((W - tw) * 0.5f, py - 8, (float)tw, 16.0f * sc + 16, 10, 0x05070d, 0.7f);
        draw_text_center(W * 0.5f, py, msg, C_GOLD, pulse, sc);
    }
    float bar = (1.0f - ease_smooth(clampf(t / 1.6f, 0, 1))) * H * 0.5f
              + ease_smooth(clampf(t / 1.6f, 0, 1)) * H * 0.06f;
    fill_rect(0, 0, W, (int)bar, 0x000000, 0.92f);
    fill_rect(0, H - (int)bar, W, (int)bar, 0x000000, 0.92f);
}

/* ---------- title pages ---------- */

static void title_backdrop(float darken)
{
    float zoom = 1.04f + 0.04f * sinf(G.title_t * 0.11f);
    if (title_img.ok) draw_bitmap_cover_zoom(&title_img, zoom);
    else clear_bg(0x101827, 0x02040a);
    dim_screen(darken);
    vignette(1.0f, 0x000000);
    fx_draw(false);
}

static const char *const main_labels[MAIN_COUNT] = {
    "Quick Battle", "Campaign", "Puzzles", "Records", "Settings", "How to Play", "Quit"
};
static const int main_icons[MAIN_COUNT] = {
    ICON_SWORDS, ICON_BANNER, ICON_SCROLL, ICON_TROPHY, ICON_GEAR, ICON_BOOK, ICON_DOOR
};
static const char *const main_blurbs[MAIN_COUNT] = {
    "Any match you like: a friend, the computer, or a computer duel.",
    "Six generals, six battlefields. Defeat them all to rule the realm.",
    "Find the forced checkmate. Wrong moves are taken back.",
    "Your wins, streaks, fastest mates and progress.",
    "Volume, battle speed, hints, markers and effects.",
    "Controls, how the pieces move, and the game modes.",
    "Leave the battlefield.",
};

/* two royal guards flank the menu, breathing in their battle stances */
static void draw_guard(int side, float x, float y, float size)
{
    if (!fight_atlas.ok) return;
    float bob = sinf(G.title_t * 2.0f + side * 1.7f) * size * 0.012f;
    int row = side == SIDE_WHITE ? 0 : 4;
    fill_circle(x, y - size * 0.06f, size * 0.30f, 0x000000, 0.35f);
    draw_sprite_cell_pose(&fight_atlas, 6, 8, PT_KING, row, x, y + bob, size, 1.0f,
                          cell_flip(fight_facing, row, PT_KING, side == SIDE_WHITE ? 1 : -1, side != SIDE_WHITE),
                          0);
}

static void draw_main_page(void)
{
    bool compact = H < 520 || W < 760;
    int logo_scale = compact ? 3 : (W >= 1200 && H >= 760 ? 6 : 5);
    float logo_y = compact ? 18 : 40;
    float crest_size = 16.0f * logo_scale * 1.9f;
    if (crest_size > 150) crest_size = 150;
    float logo_w = (float)text_width("CHESS BASH", logo_scale);
    float total = crest_size + 14 + logo_w;
    float left = W * 0.5f - total * 0.5f;
    if (crest_img.ok) {
        draw_crest(left + crest_size * 0.5f, logo_y + 8.0f * logo_scale, crest_size, 1.0f);
        draw_logo(left + crest_size + 14 + logo_w * 0.5f, logo_y, logo_scale, 1.0f);
    } else {
        draw_logo(W * 0.5f, logo_y, logo_scale, 1.0f);
    }
    {
        const char *tag = "a battle of wits and steel";
        int tw = text_width(tag, 1) + 30;
        float ty = logo_y + 16.0f * logo_scale + 6;
        round_rect((W - tw) * 0.5f, ty - 4, (float)tw, 24, 12, 0x05070d, 0.7f);
        draw_text_center(W * 0.5f, ty, tag, 0xe2e8ff, 1, 1);
    }

    int row_h = compact ? 30 : 44;
    int scale = compact ? 1 : 2;
    int pw = compact ? 260 : 360;
    int ph = row_h * MAIN_COUNT + 24;
    int px = (W - pw) / 2;
    int py = (int)(logo_y + 16.0f * logo_scale + 34);
    if (py + ph > H - 46) py = H - 46 - ph;
    if (py < 4) py = 4;
    panel(px, py, pw, ph);
    for (int i = 0; i < MAIN_COUNT; i++) {
        int ry = py + 12 + i * row_h;
        bool sel = G.page_row[PAGE_MAIN] == i;
        if (sel) row_highlight(px + 10, ry, pw - 20, row_h - 4, G.title_t);
        float icon_size = (float)row_h - 10;
        draw_icon(main_icons[i], (float)px + 34 + icon_size * 0.5f - 6,
                  (float)ry + (row_h - 4) * 0.5f, icon_size, 1.0f);
        draw_text((float)px + 34 + icon_size + 8, (float)ry + (row_h - 4 - 16 * scale) * 0.5f,
                  main_labels[i], sel ? C_GOLD : C_TEXT, 1, scale);
        hit_add(HIT_MAIN + i, px + 10, ry, pw - 20, row_h - 4);
    }
    if (!compact) {
        draw_guard(SIDE_WHITE, (float)px - 90, (float)(py + ph - 10), fminf(190.0f, H * 0.28f));
        draw_guard(SIDE_BLACK, (float)(px + pw) + 90, (float)(py + ph - 10), fminf(190.0f, H * 0.28f));
    }
    int by = py + ph + 12;
    if (by + 18 < H - 26) {
        const char *blurb = main_blurbs[G.page_row[PAGE_MAIN]];
        int bw = text_width(blurb, 1) + 28;
        round_rect((W - bw) * 0.5f, (float)by - 5, (float)bw, 26, 13, 0x05070d, 0.78f);
        draw_text_center(W * 0.5f, (float)by, blurb, 0xd6dcea, 1, 1);
    }

    /* footer: a glance at progress */
    const Profile *p = &G.profile;
    int solved = 0;
    for (int i = 0; i < puzzle_count(); i++)
        if (p->puzzles_solved & (1ull << i)) solved++;
    int cleared = 0;
    for (int i = 0; i < CAMPAIGN_STAGES; i++)
        if (p->campaign_cleared & (1u << i)) cleared++;
    char foot[160];
    snprintf(foot, sizeof foot, "Record %u-%u-%u   Generals %d/%d   Puzzles %d/%d",
             p->wins, p->losses, p->draws, cleared, CAMPAIGN_STAGES, solved, puzzle_count());
    fill_rect(0, H - 26, W, 26, 0x05070d, 0.7f);
    draw_text(12, (float)H - 21, foot, C_MUTED, 1, 1);
    const char *keys = W >= 760 ? "ARROWS + ENTER or mouse   F1 help   Q quit" : "F1 help  Q quit";
    draw_text((float)(W - text_width(keys, 1) - text_width(VERSION_TEXT, 1) - 30), (float)H - 21,
              keys, C_DIM, 1, 1);
    draw_text((float)(W - text_width(VERSION_TEXT, 1) - 12), (float)H - 21, VERSION_TEXT, C_DIM, 1, 1);
}

static const char *const level_blurbs[AI_LEVELS] = {
    "Recruit: barely knows the rules. A gentle first battle.",
    "Squire: sees one move ahead and often gets distracted.",
    "Knight: plays sensibly but leaves openings.",
    "Captain: a solid club player who punishes blunders.",
    "Warlord: deep, sharp and rarely forgives a mistake.",
    "Grandmaster: the full strength of the war council.",
};

static void draw_setup_page(void)
{
    bool compact = H < 520;
    heading(W * 0.5f, compact ? 10 : 22, "QUICK BATTLE", compact ? 2 : 3);
    int pw = W >= 900 ? 760 : W - 24;
    bool preview = pw >= 700;
    int list_w = preview ? 440 : pw - 20;
    int row_h = compact ? 30 : 40;
    int ph = row_h * MENU_COUNT + 30;
    int px = (W - pw) / 2;
    int py = compact ? 46 : 80;
    if (py + ph > H - 70) ph = H - 70 - py;
    if (ph < row_h * MENU_COUNT + 10) row_h = (ph - 10) / MENU_COUNT;
    panel(px, py, pw, ph);
    char val[80];
    for (int i = 0; i < MENU_COUNT; i++) {
        int ry = py + 14 + i * row_h;
        bool enabled = !(i == MENU_SIDE && G.mode != MODE_HUMAN_AI) &&
                       !(i == MENU_DIFF && G.mode == MODE_HUMAN_HUMAN);
        bool sel = i == G.page_row[PAGE_SETUP];
        uint32_t col = !enabled ? C_DIM : sel ? C_GOLD : C_TEXT;
        int rx = px + 12, rw = list_w;
        if (sel) row_highlight(rx, ry, rw, row_h - 4, G.title_t);
        const char *label = "";
        val[0] = '\0';
        switch (i) {
        case MENU_MODE: label = "Mode"; snprintf(val, sizeof val, "%s", mode_name(G.mode)); break;
        case MENU_SIDE:
            label = "Play as";
            snprintf(val, sizeof val, "%s", G.human_white ? "Red (moves first)" : "Blue");
            break;
        case MENU_DIFF: label = "Opponent"; snprintf(val, sizeof val, "%s", ai_level_name(G.difficulty)); break;
        case MENU_BOARD: label = "Battlefield"; snprintf(val, sizeof val, "%s", board_theme_name(G.board_theme)); break;
        case MENU_CLOCK: label = "Clock"; snprintf(val, sizeof val, "%s", clock_kind_name(G.clock_kind)); break;
        case MENU_SPEED: label = "Battles"; snprintf(val, sizeof val, "%s", G.fast_anim ? "Fast" : "Full"); break;
        case MENU_START: label = "Begin battle"; break;
        }
        int ty = ry + (row_h - 4 - 16) / 2;
        if (i == MENU_START) {
            draw_text_center((float)rx + rw * 0.5f, (float)ty, sel ? "> Begin battle <" : label,
                             sel ? C_GOLD : C_GOOD, 1, 1);
            hit_add(HIT_SETUP + i, rx, ry, rw, row_h - 4);
            continue;
        }
        draw_text((float)rx + 22, (float)ty, label, col, 1, 1);
        int vw = text_width(val, 1);
        int vx = rx + rw - 30 - vw;
        if (i == MENU_DIFF && enabled) {
            stars((float)(rx + 120), (float)ty + 1, G.difficulty + 1, AI_LEVELS, 13);
        }
        draw_text((float)vx, (float)ty, val, col, 1, 1);
        if (enabled) {
            float ay = (float)ty + 8;
            fill_triangle((float)vx - 16, ay, (float)vx - 9, ay - 6, (float)vx - 9, ay + 6,
                          sel ? C_GOLD : C_DIM, 0.95f);
            fill_triangle((float)(rx + rw - 12), ay, (float)(rx + rw - 19), ay - 6,
                          (float)(rx + rw - 19), ay + 6, sel ? C_GOLD : C_DIM, 0.95f);
            hit_add(HIT_SETUP_LEFT + i, vx - 24, ry, 24, row_h - 4);
            hit_add(HIT_SETUP + i, rx, ry, vx - 24 - rx, row_h - 4);
            hit_add(HIT_SETUP + i, vx, ry, rx + rw - vx, row_h - 4);
        }
    }
    if (preview) {
        /* the chosen battlefield, framed */
        int fx = px + list_w + 28, fw = pw - list_w - 44;
        int fh = fw * 9 / 16;
        int fy = py + 18;
        if (board_bg_img.ok)
            draw_image(&board_bg_img, 0, 0, board_bg_img.w, board_bg_img.h,
                       (float)fx, (float)fy, (float)fw, (float)fh, 1.0f, false);
        round_stroke((float)fx - 1.5f, (float)fy - 1.5f, (float)fw + 3, (float)fh + 3, 4, 2, C_EDGE, 0.8f);
        draw_text_center((float)fx + fw * 0.5f, (float)(fy + fh + 8), board_theme_name(G.board_theme),
                         C_TEXT, 1, 1);
        int iy = fy + fh + 40;
        if (G.mode != MODE_HUMAN_HUMAN && iy + 60 < py + ph) {
            paragraph((float)fx + fw * 0.5f, (float)iy, (float)fw, level_blurbs[G.difficulty],
                      C_MUTED, 1);
        } else if (iy + 40 < py + ph) {
            paragraph((float)fx + fw * 0.5f, (float)iy, (float)fw,
                      "Two players share the keyboard or mouse. Red moves first.", C_MUTED, 1);
        }
    } else if (G.mode != MODE_HUMAN_HUMAN && py + ph + 8 < H - 60) {
        draw_text_center(W * 0.5f, (float)(py + ph + 8), level_blurbs[G.difficulty], C_MUTED, 1, 1);
    }
    back_button(px, H - 44);
    const char *keys = "UP/DOWN choose   LEFT/RIGHT change   ENTER start   ESC back";
    if (text_width(keys, 1) < W - 200)
        draw_text((float)(W - text_width(keys, 1) - 16), (float)H - 36, keys, C_DIM, 1, 1);
}

static void draw_campaign_page(void)
{
    bool compact = H < 560 || W < 900;
    heading(W * 0.5f, compact ? 8 : 20, "CAMPAIGN", compact ? 2 : 3);
    const Profile *p = &G.profile;
    int unlocked = (int)p->campaign_unlocked;
    int cols = W >= 580 ? 6 : 3;
    int rows = CAMPAIGN_STAGES / cols;
    int gap = 12;
    int top = compact ? 44 : 74;
    int info_h = compact ? 96 : 130;
    int avail_h = H - top - info_h - 60;
    int card_w = (W - 40 - gap * (cols - 1)) / cols;
    if (card_w > 170) card_w = 170;
    int portrait = card_w - 16;
    int card_h = portrait + 58;
    if (card_h * rows + gap * (rows - 1) > avail_h) {
        card_h = (avail_h - gap * (rows - 1)) / rows;
        portrait = card_h - 58;
        if (portrait < 40) portrait = 40;
        card_w = portrait + 16;
    }
    int total_w = cols * card_w + (cols - 1) * gap;
    int x0 = (W - total_w) / 2;
    int sel = G.page_row[PAGE_CAMPAIGN];
    for (int i = 0; i < CAMPAIGN_STAGES; i++) {
        const General *g = campaign_general(i);
        int cx = x0 + (i % cols) * (card_w + gap);
        int cy = top + (i / cols) * (card_h + gap);
        bool locked = i >= unlocked;
        bool cleared = (p->campaign_cleared >> i) & 1u;
        bool is_sel = i == sel;
        if (is_sel) cy -= 6;
        round_rect((float)cx + 4, (float)cy + 6, (float)card_w, (float)card_h, 10, 0x000000, 0.45f);
        round_rect((float)cx, (float)cy, (float)card_w, (float)card_h, 10, C_PANEL, 0.94f);
        draw_portrait(i, (float)cx + 8, (float)cy + 8, (float)portrait, 1.0f, locked);
        round_stroke((float)cx + 0.5f, (float)cy + 0.5f, (float)card_w - 1, (float)card_h - 1, 10,
                     is_sel ? 3.0f : 1.5f, is_sel ? C_GOLD : cleared ? 0x8fbf6a : C_EDGE,
                     is_sel ? 0.95f : 0.6f);
        if (locked) {
            if (icon2_atlas.ok) draw_icon(ICON_LOCK, cx + 8 + portrait * 0.5f, cy + 8 + portrait * 0.5f,
                                          portrait * 0.42f, 0.95f);
            else draw_text_center(cx + 8 + portrait * 0.5f, cy + 8 + portrait * 0.45f, "LOCKED", C_MUTED, 1, 1);
        }
        if (cleared) {
            if (icon2_atlas.ok) draw_icon(ICON_LAUREL, (float)cx + card_w - 22, (float)cy + 22, 34, 1.0f);
            else fill_circle((float)cx + card_w - 18, (float)cy + 18, 9, C_GOOD, 1);
        }
        char name[32];
        snprintf(name, sizeof name, "%s", g->name);
        if (text_width(name, 1) > card_w - 8) {
            const char *sp = strrchr(g->name, ' ');
            snprintf(name, sizeof name, "%s", sp ? sp + 1 : g->name);
        }
        draw_text_center((float)cx + card_w * 0.5f, (float)cy + portrait + 14, name,
                         locked ? C_DIM : is_sel ? C_GOLD : C_TEXT, 1, 1);
        float ss = fminf(11.0f, (card_w - 10) / (float)AI_LEVELS - 2.0f);
        stars((float)cx + card_w * 0.5f - (AI_LEVELS * (ss + 2)) * 0.5f, (float)cy + portrait + 34,
              g->level + 1, AI_LEVELS, ss);
        hit_add(HIT_CAMPAIGN + i, cx, cy, card_w, card_h);
    }
    /* the chosen general */
    const General *g = campaign_general(sel);
    int iy = top + rows * (card_h + gap) + 6;
    int iw = W - 60 < 720 ? W - 60 : 720;
    int ix = (W - iw) / 2;
    int ih = H - 56 - iy;
    if (ih > info_h) ih = info_h;
    if (ih > 50) {
        panel(ix, iy, iw, ih);
        char line[160];
        snprintf(line, sizeof line, "%s, %s", g->name, g->title);
        draw_text_center(W * 0.5f, (float)iy + 12, line, C_GOLD, 1, 1);
        snprintf(line, sizeof line, "%s   -   %s opponent", board_theme_name(g->theme),
                 ai_level_name(g->level));
        draw_text_center(W * 0.5f, (float)iy + 34, line, C_MUTED, 1, 1);
        if (ih > 80) {
            if (sel < unlocked)
                snprintf(line, sizeof line, "\"%s\"", g->greeting);
            else
                snprintf(line, sizeof line, "Defeat %s to face this general.",
                         campaign_general(sel - 1)->name);
            draw_text_center(W * 0.5f, (float)iy + 60, line, C_TEXT, 1, 1);
        }
        if (ih > 104) {
            const char *act = sel < unlocked
                ? ((p->campaign_cleared >> sel) & 1u ? "ENTER - battle again" : "ENTER - to battle!")
                : "Locked";
            draw_text_center(W * 0.5f, (float)iy + 86, act, sel < unlocked ? C_GOOD : C_DIM, 1, 1);
        }
    }
    int cleared = 0;
    for (int i = 0; i < CAMPAIGN_STAGES; i++)
        if (p->campaign_cleared & (1u << i)) cleared++;
    char prog[64];
    snprintf(prog, sizeof prog, "Generals defeated: %d of %d", cleared, CAMPAIGN_STAGES);
    back_button(12, H - 44);
    draw_text((float)(W - text_width(prog, 1) - 16), (float)H - 36, prog, C_MUTED, 1, 1);
}

/* a flat diagram of a puzzle position */
static void mini_board(const char *fen, float x, float y, float size)
{
    float sq = size / 8.0f;
    bool black_view = strstr(fen, " b ") != NULL;
    for (int r = 0; r < 8; r++)
        for (int f = 0; f < 8; f++) {
            bool light = ((f + r) & 1) != 0;
            int vf = black_view ? 7 - f : f, vr = black_view ? r : 7 - r;
            fill_rect((int)(x + vf * sq), (int)(y + vr * sq), (int)sq + 1, (int)sq + 1,
                      light ? 0xd8c1a6 : 0x6b4636, 1.0f);
        }
    int f = 0, r = 7;
    for (const char *c = fen; *c && *c != ' '; c++) {
        if (*c == '/') { r--; f = 0; continue; }
        if (*c >= '1' && *c <= '8') { f += *c - '0'; continue; }
        int t = piece_type(*c), side = piece_color(*c);
        int vf = black_view ? 7 - f : f, vr = black_view ? r : 7 - r;
        if (t >= 0 && side >= 0)
            draw_sprite_cell_pose(&piece_atlas, 6, 2, t, side, x + (vf + 0.5f) * sq,
                                  y + (vr + 0.98f) * sq, sq * 1.5f, 1.0f, false, 0);
        f++;
    }
    round_stroke(x - 1.5f, y - 1.5f, size + 3, size + 3, 3, 2, C_EDGE, 0.8f);
}

static void draw_puzzles_page(void)
{
    bool compact = H < 520;
    heading(W * 0.5f, compact ? 8 : 20, "PUZZLES", compact ? 2 : 3);
    int n = puzzle_count();
    int cols = 6;
    int rows = (n + cols - 1) / cols;
    bool diagram = W >= 820;
    int top = compact ? 44 : 74;
    int grid_w = diagram ? (int)(W * 0.52f) : W - 40;
    if (grid_w > 560) grid_w = 560;
    int tile = (grid_w - (cols - 1) * 8) / cols;
    int avail = H - top - 60;
    if (rows * (tile + 8) > avail) tile = avail / rows - 8;
    if (tile < 26) tile = 26;
    grid_w = cols * tile + (cols - 1) * 8;
    int dia = diagram ? (int)fminf(W - grid_w - 120, H - top - 150) : 0;
    if (dia > 360) dia = 360;
    int total = grid_w + (diagram ? dia + 40 : 0);
    int x0 = (W - total) / 2;
    int sel = G.page_row[PAGE_PUZZLES];
    int solved = 0;
    for (int i = 0; i < n; i++) {
        const Puzzle *pz = puzzle_get(i);
        bool done = (G.profile.puzzles_solved >> i) & 1u;
        if (done) solved++;
        int tx = x0 + (i % cols) * (tile + 8);
        int ty = top + (i / cols) * (tile + 8);
        bool is_sel = i == sel;
        uint32_t fill = pz->mate_in == 1 ? 0x1c2c24 : pz->mate_in == 2 ? 0x2a2614 : 0x2e1a1a;
        round_rect((float)tx, (float)ty, (float)tile, (float)tile, 7, fill, 0.95f);
        round_stroke((float)tx + 0.5f, (float)ty + 0.5f, (float)tile - 1, (float)tile - 1, 7,
                     is_sel ? 2.5f : 1.0f, is_sel ? C_GOLD : C_EDGE, is_sel ? 1.0f : 0.45f);
        char num[16];
        snprintf(num, sizeof num, "%d", i + 1);
        int sc = tile >= 64 ? 2 : 1;
        draw_text_center((float)tx + tile * 0.5f, (float)ty + tile * 0.5f - 8.0f * sc - (tile >= 48 ? 6 : 0),
                         num, is_sel ? C_GOLD : C_TEXT, 1, sc);
        if (tile >= 48) {
            char m[8];
            snprintf(m, sizeof m, "M%d", pz->mate_in);
            draw_text_center((float)tx + tile * 0.5f, (float)ty + tile - 22, m,
                             pz->mate_in == 1 ? C_GOOD : pz->mate_in == 2 ? C_GOLD : C_BAD, 1, 1);
        }
        if (done) {
            if (icon2_atlas.ok) draw_icon(ICON_LAUREL, (float)tx + tile - 12, (float)ty + 12, 22, 1.0f);
            else fill_circle((float)tx + tile - 9, (float)ty + 9, 5, C_GOOD, 1);
        }
        hit_add(HIT_PUZZLE + i, tx, ty, tile, tile);
    }
    if (diagram && sel >= 0 && sel < n) {
        const Puzzle *pz = puzzle_get(sel);
        int dx = x0 + grid_w + 40, dy = top;
        mini_board(pz->fen, (float)dx, (float)dy, (float)dia);
        char line[96];
        snprintf(line, sizeof line, "Puzzle %d: %s", sel + 1, pz->name);
        draw_text_center((float)dx + dia * 0.5f, (float)(dy + dia + 12), line, C_GOLD, 1, 1);
        snprintf(line, sizeof line, "%s to move and mate in %d",
                 strstr(pz->fen, " b ") ? "Blue" : "Red", pz->mate_in);
        draw_text_center((float)dx + dia * 0.5f, (float)(dy + dia + 34), line, C_TEXT, 1, 1);
        if ((G.profile.puzzles_solved >> sel) & 1u)
            draw_text_center((float)dx + dia * 0.5f, (float)(dy + dia + 56), "Solved", C_GOOD, 1, 1);
    }
    char prog[64];
    snprintf(prog, sizeof prog, "Solved %d of %d", solved, n);
    back_button(12, H - 44);
    draw_text((float)(W - text_width(prog, 1) - 16), (float)H - 36, prog, C_MUTED, 1, 1);
}

static void draw_records_page(void)
{
    bool compact = H < 520;
    heading(W * 0.5f, compact ? 8 : 20, "RECORDS", compact ? 2 : 3);
    const Profile *p = &G.profile;
    int pw = W - 40 < 720 ? W - 40 : 720;
    int px = (W - pw) / 2;
    int py = compact ? 44 : 78;
    int ph = H - py - 60;
    if (ph > 372) ph = 372;
    panel(px, py, pw, ph);
    char buf[128];
    int y = py + 18;
    int lx = px + 30, rx = px + pw / 2 + 10;
    uint32_t games_vs = p->wins + p->losses + p->draws;
    snprintf(buf, sizeof buf, "Games vs computer  %u", games_vs);
    draw_text((float)lx, (float)y, buf, C_TEXT, 1, 1);
    snprintf(buf, sizeof buf, "All games  %u", p->games);
    draw_text((float)rx, (float)y, buf, C_TEXT, 1, 1);
    y += 26;
    /* win / draw / loss bar */
    int bw = pw - 60;
    if (games_vs > 0) {
        float fw = (float)p->wins / games_vs, fd = (float)p->draws / games_vs;
        round_rect((float)lx, (float)y, (float)bw, 14, 7, 0x3a2020, 1);
        round_rect((float)lx, (float)y, bw * (fw + fd), 14, 7, 0x5b6170, 1);
        if (fw > 0) round_rect((float)lx, (float)y, bw * fw, 14, 7, 0x3f9a62, 1);
    } else {
        round_rect((float)lx, (float)y, (float)bw, 14, 7, 0x2a2f40, 1);
    }
    y += 22;
    snprintf(buf, sizeof buf, "Won %u   Drawn %u   Lost %u   (%d%%)", p->wins, p->draws, p->losses,
             games_vs ? (int)(100.0f * p->wins / games_vs + 0.5f) : 0);
    draw_text((float)lx, (float)y, buf, C_MUTED, 1, 1);
    y += 32;
    snprintf(buf, sizeof buf, "Win streak  %u", p->streak);
    draw_text((float)lx, (float)y, buf, C_TEXT, 1, 1);
    snprintf(buf, sizeof buf, "Best streak  %u", p->best_streak);
    draw_text((float)rx, (float)y, buf, C_TEXT, 1, 1);
    y += 24;
    if (p->fastest_mate) snprintf(buf, sizeof buf, "Fastest mate  %u moves", p->fastest_mate);
    else snprintf(buf, sizeof buf, "Fastest mate  -");
    draw_text((float)lx, (float)y, buf, C_TEXT, 1, 1);
    snprintf(buf, sizeof buf, "Pieces captured  %u", p->captures);
    draw_text((float)rx, (float)y, buf, C_TEXT, 1, 1);
    y += 34;
    if (y + 24 * (AI_LEVELS + 1) < py + ph - 60) {
        draw_text((float)lx, (float)y, "Opponent", C_GOLD, 1, 1);
        draw_text((float)(lx + 230), (float)y, "Won", C_GOLD, 1, 1);
        draw_text((float)(lx + 310), (float)y, "Drawn", C_GOLD, 1, 1);
        draw_text((float)(lx + 400), (float)y, "Lost", C_GOLD, 1, 1);
        y += 22;
        for (int i = 0; i < AI_LEVELS; i++) {
            stars((float)lx, (float)y + 1, i + 1, AI_LEVELS, 11);
            draw_text((float)lx + 84, (float)y, ai_level_name(i), C_TEXT, 1, 1);
            snprintf(buf, sizeof buf, "%u", p->level_wins[i]);
            draw_text((float)(lx + 230), (float)y, buf, C_TEXT, 1, 1);
            snprintf(buf, sizeof buf, "%u", p->level_draws[i]);
            draw_text((float)(lx + 310), (float)y, buf, C_TEXT, 1, 1);
            snprintf(buf, sizeof buf, "%u", p->level_losses[i]);
            draw_text((float)(lx + 400), (float)y, buf, C_TEXT, 1, 1);
            y += 22;
        }
        y += 10;
    }
    int cleared = 0, solved = 0;
    for (int i = 0; i < CAMPAIGN_STAGES; i++)
        if (p->campaign_cleared & (1u << i)) cleared++;
    for (int i = 0; i < puzzle_count(); i++)
        if (p->puzzles_solved & (1ull << i)) solved++;
    if (y + 20 < py + ph - 8) {
        snprintf(buf, sizeof buf, "Campaign  %d / %d generals", cleared, CAMPAIGN_STAGES);
        draw_text((float)lx, (float)y, buf, C_TEXT, 1, 1);
        snprintf(buf, sizeof buf, "Puzzles  %d / %d solved", solved, puzzle_count());
        draw_text((float)rx, (float)y, buf, C_TEXT, 1, 1);
    }
    back_button(12, H - 44);
    const char *path = profile_path_hint();
    if (text_width(path, 1) < W - 140)
        draw_text((float)(W - text_width(path, 1) - 16), (float)H - 36, path, C_DIM, 1, 1);
}

void ui_draw_title(void)
{
    title_backdrop(G.page == PAGE_MAIN ? 0.30f : 0.58f);
    switch (G.page) {
    case PAGE_SETUP: draw_setup_page(); break;
    case PAGE_CAMPAIGN: draw_campaign_page(); break;
    case PAGE_PUZZLES: draw_puzzles_page(); break;
    case PAGE_RECORDS: draw_records_page(); break;
    default: draw_main_page(); break;
    }
}

/* ---------- overlays ---------- */

static const char *const pause_labels[PAUSE_COUNT] = {
    "Resume", "Hint", "Take back", "Settings", "How to play", "Resign", "Leave to menu", "Quit game"
};
static const char *const pause_keys[PAUSE_COUNT] = {
    "Esc", "H", "U", "", "F1", "R R", "N N", "Q"
};

static bool pause_enabled(int row)
{
    switch (row) {
    case PAUSE_HINT:
        return G.state == GS_PLAYING && game_is_human_turn() &&
               (G.profile.hints || G.kind == KIND_PUZZLE);
    case PAUSE_UNDO: return game_can_take_back() && G.kind != KIND_PUZZLE;
    case PAUSE_RESIGN:
        return G.mode != MODE_AI_AI && G.kind != KIND_PUZZLE && G.state != GS_GAMEOVER;
    default: return true;
    }
}

static void draw_pause(void)
{
    dim_screen(0.55f);
    int row_h = H < 520 ? 28 : 36;
    int pw = 340, ph = row_h * PAUSE_COUNT + 70;
    if (ph > H - 20) { row_h = (H - 90) / PAUSE_COUNT; ph = row_h * PAUSE_COUNT + 70; }
    int px = (W - pw) / 2, py = (H - ph) / 2;
    panel(px, py, pw, ph);
    heading(W * 0.5f, (float)py + 14, "PAUSED", 2);
    for (int i = 0; i < PAUSE_COUNT; i++) {
        int ry = py + 56 + i * row_h;
        bool en = pause_enabled(i);
        bool sel = G.overlay_row == i;
        if (sel) row_highlight(px + 12, ry, pw - 24, row_h - 4, G.title_t);
        int ty = ry + (row_h - 4 - 16) / 2;
        draw_text((float)px + 32, (float)ty, pause_labels[i], !en ? C_DIM : sel ? C_GOLD : C_TEXT, 1, 1);
        if (pause_keys[i][0])
            draw_text((float)(px + pw - 28 - text_width(pause_keys[i], 1)), (float)ty, pause_keys[i],
                      C_DIM, 1, 1);
        hit_add(HIT_PAUSE + i, px + 12, ry, pw - 24, row_h - 4);
    }
}

static const char *const settings_labels[SET_COUNT] = {
    "Music volume", "Sound effects", "Battles", "Show legal moves", "Board coordinates",
    "Camera shake", "Particles", "Hints", "Done"
};

static void draw_settings(void)
{
    dim_screen(G.state == GS_TITLE ? 0.45f : 0.55f);
    int row_h = H < 520 ? 30 : 38;
    int pw = 460, ph = row_h * SET_COUNT + 76;
    if (pw > W - 20) pw = W - 20;
    if (ph > H - 20) { row_h = (H - 96) / SET_COUNT; ph = row_h * SET_COUNT + 76; }
    int px = (W - pw) / 2, py = (H - ph) / 2;
    panel(px, py, pw, ph);
    heading(W * 0.5f, (float)py + 14, "SETTINGS", 2);
    const Profile *p = &G.profile;
    for (int i = 0; i < SET_COUNT; i++) {
        int ry = py + 58 + i * row_h;
        bool sel = G.overlay_row == i;
        if (sel) row_highlight(px + 12, ry, pw - 24, row_h - 4, G.title_t);
        int ty = ry + (row_h - 4 - 16) / 2;
        if (i == SET_BACK) {
            draw_text_center(W * 0.5f, (float)ty, settings_labels[i], sel ? C_GOLD : C_GOOD, 1, 1);
            hit_add(HIT_SETTINGS + i, px + 12, ry, pw - 24, row_h - 4);
            continue;
        }
        draw_text((float)px + 32, (float)ty, settings_labels[i], sel ? C_GOLD : C_TEXT, 1, 1);
        float vx = (float)(px + pw - 180);
        switch (i) {
        case SET_MUSIC_VOL: slider(vx, (float)ty - 2, 140, p->music_vol, 10); break;
        case SET_SFX_VOL: slider(vx, (float)ty - 2, 140, p->sfx_vol, 10); break;
        case SET_BATTLES:
            draw_text(vx + 70 - text_width(G.fast_anim ? "Fast" : "Full", 1) * 0.5f, (float)ty,
                      G.fast_anim ? "Fast" : "Full", C_TEXT, 1, 1);
            break;
        case SET_LEGAL: toggle_pill(vx + 96, (float)ty - 2, p->show_legal); break;
        case SET_COORDS: toggle_pill(vx + 96, (float)ty - 2, p->show_coords); break;
        case SET_SHAKE: toggle_pill(vx + 96, (float)ty - 2, p->shake); break;
        case SET_PARTICLES: toggle_pill(vx + 96, (float)ty - 2, p->particles); break;
        case SET_HINTS: toggle_pill(vx + 96, (float)ty - 2, p->hints); break;
        default: break;
        }
        int half = (int)(vx + 70) - (px + 12);
        hit_add(HIT_SETTINGS + i, px + 12, ry, pw - 24, row_h - 4);
        if (i == SET_MUSIC_VOL || i == SET_SFX_VOL)
            hit_add(HIT_SETTINGS_LEFT + i, px + 12, ry, half, row_h - 4);
    }
}

static void draw_help(void)
{
    static const char *const titles[4] = {
        "CONTROLS", "MOUSE AND GAMEPAD", "HOW THE PIECES MOVE", "MODES AND TIPS"
    };
    static const char *const pages[4][10] = {
        { "Arrows / WASD      move the cursor",
          "Enter / Space      select a piece, then its square",
          "Esc                cancel a selection, or pause",
          "H                  ask the war council for a hint",
          "U / Backspace      take back your last move",
          "R twice            resign      N twice   leave",
          "F                  fast or full battles",
          "M                  music on or off",
          "S / Enter          skip a battle in progress",
          "P                  pause        Q        quit" },
        { "Click a piece, then click a highlighted square,",
          "or drag the piece onto its square.",
          "Click during a battle to skip it.",
          "Menus follow the pointer; the wheel scrolls.",
          "",
          "Gamepad: D-pad or stick moves the cursor,",
          "A selects, B cancels, X takes back,",
          "Y asks for a hint, Start pauses.",
          "", "" },
        { "Pawn    one step forward, two from its first square;",
          "        captures diagonally, and is crowned on the",
          "        far rank (choose queen, rook, bishop, knight)",
          "Knight  an L-shaped leap over anything in the way",
          "Bishop  any distance diagonally",
          "Rook    any distance along ranks and files",
          "Queen   rook and bishop together",
          "King    one step any way; castles with an unmoved rook",
          "",
          "Checkmate the enemy king to win. Red moves first." },
        { "Quick Battle  a friend, the computer at six strengths,",
          "              or a computer duel, with optional clocks",
          "Campaign      defeat six generals, each on a battlefield",
          "Puzzles       find the forced mate; wrong moves go back",
          "Records       wins, streaks and progress save themselves",
          "",
          "Green dots are moves, red rings are captures,",
          "the gold arrow is the council's advice.",
          "Leave the title screen idle to watch a demonstration.",
          "" },
    };
    dim_screen(G.state == GS_TITLE ? 0.5f : 0.6f);
    int pw = 640, ph = 330;
    if (pw > W - 20) pw = W - 20;
    if (ph > H - 20) ph = H - 20;
    int px = (W - pw) / 2, py = (H - ph) / 2;
    panel(px, py, pw, ph);
    int pg = G.help_page < 0 ? 0 : G.help_page > 3 ? 3 : G.help_page;
    heading(W * 0.5f, (float)py + 14, titles[pg], 2);
    int line_h = ph >= 320 ? 22 : 18;
    for (int i = 0; i < 10; i++) {
        const char *l = pages[pg][i];
        if (!l || !*l) continue;
        int y = py + 58 + i * line_h;
        if (y > py + ph - 50) break;
        draw_text((float)px + 34, (float)y, l, C_TEXT, 1, 1);
    }
    for (int i = 0; i < 4; i++)
        fill_circle(W * 0.5f - 27 + i * 18, (float)(py + ph - 22), i == pg ? 5.0f : 3.5f,
                    i == pg ? C_GOLD : C_DIM, 1);
    if (pg > 0) button(HIT_HELP_PREV, px + 14, py + ph - 38, 28, "< Prev", -1, true, false);
    if (pg < 3) {
        int w = button_width("Next >", -1, 28);
        button(HIT_HELP_NEXT, px + pw - 14 - w, py + ph - 38, 28, "Next >", -1, true, false);
    } else {
        int w = button_width("Close", -1, 28);
        button(HIT_BACK, px + pw - 14 - w, py + ph - 38, 28, "Close", -1, true, false);
    }
}

static void draw_confirm(void)
{
    dim_screen(0.6f);
    int pw = 380, ph = 140;
    int px = (W - pw) / 2, py = (H - ph) / 2;
    panel(px, py, pw, ph);
    const char *q = G.confirm_action == PAUSE_RESIGN ? "Resign this battle?" : "Leave this battle?";
    draw_text_banner(W * 0.5f, (float)py + 22, q, C_TEXT, 1, 2);
    const char *sub = G.confirm_action == PAUSE_RESIGN ? "It counts as a loss." : "The game will not be saved.";
    draw_text_center(W * 0.5f, (float)py + 62, sub, C_MUTED, 1, 1);
    int bw = button_width("Yes", -1, 32);
    int bw2 = button_width("No", -1, 32);
    int total = bw + bw2 + 30;
    int bx = (W - total) / 2;
    button(HIT_CONFIRM_YES, bx, py + ph - 46, 32, "Yes", -1, true, G.overlay_row == 0);
    button(HIT_CONFIRM_NO, bx + bw + 30, py + ph - 46, 32, "No", -1, true, G.overlay_row == 1);
}

void ui_draw_overlay(void)
{
    switch (G.overlay) {
    case OV_PAUSE: draw_pause(); break;
    case OV_SETTINGS: draw_settings(); break;
    case OV_HELP: draw_help(); break;
    case OV_CONFIRM: draw_confirm(); break;
    default: break;
    }
}

/* ---------- HUD ---------- */

/* Captured pieces stand larger where the window has room (1000x640 and up). */
static float tray_piece_size(void)
{
    return G.W >= 900 && G.H >= 600 ? 74.0f : 52.0f;
}

static void draw_captured_tray(int side, float x, float y, bool align_right, float max_span)
{
    int n = G.captured_count[side];
    if (n <= 0) return;
    float size = tray_piece_size();
    float cell = size * 0.5f;
    if (cell * n > max_span) cell = max_span / n;
    float span = cell * (n - 1) + size * 0.65f;
    round_rect(align_right ? x - span + size * 0.19f : x - size * 0.46f, y - size + 6,
               span + 16, size, 8, 0x05070d, 0.55f);
    for (int i = 0; i < n; i++) {
        char p = G.captured[side][i];
        int type = piece_type(p), col = piece_color(p);
        if (type < 0 || col < 0) continue;
        float cx = align_right ? x - i * cell : x + i * cell;
        draw_sprite_cell_pose(&piece_atlas, 6, 2, type, col, cx, y + 2, size, 0.95f, false, 0);
    }
}

static int material_balance(void)
{
    static const int v[PT_COUNT] = { 1, 3, 3, 5, 9, 0 };
    int s = 0;
    for (int i = 0; i < 64; i++) {
        int t = piece_type(G.board[i]), c = piece_color(G.board[i]);
        if (t >= 0) s += c == SIDE_WHITE ? v[t] : -v[t];
    }
    return s;
}

static void fmt_clock(float secs, char *out, size_t len)
{
    if (secs < 0) secs = 0;
    if (secs < 10.0f) snprintf(out, len, "0:%04.1f", secs);
    else {
        int s = (int)ceilf(secs);
        snprintf(out, len, "%d:%02d", s / 60, s % 60);
    }
}

static void draw_clock_box(int side, int x, int y)
{
    char buf[16];
    fmt_clock(G.clock[side], buf, sizeof buf);
    bool active = G.side == side && G.state == GS_PLAYING && G.clock_running;
    bool low = G.clock[side] < 10.0f;
    uint32_t col = side == SIDE_WHITE ? C_RED : C_BLUE;
    int w = 96;
    round_rect((float)x, (float)y, (float)w, 26, 6, active ? 0x1d2640 : 0x0d1220, 0.95f);
    round_stroke((float)x + 0.5f, (float)y + 0.5f, (float)w - 1, 25, 6, active ? 2.0f : 1.0f,
                 active ? (low ? C_BAD : col) : C_DIM,
                 active && low ? 0.6f + 0.4f * sinf(G.frame_count * 0.4f) : 0.9f);
    if (icon_atlas.ok) draw_icon(ICON_HOURGLASS, (float)x + 14, (float)y + 13, 20, active ? 1.0f : 0.5f);
    draw_text((float)x + 28, (float)y + 5, buf, low && active ? C_BAD : active ? C_TEXT : C_MUTED, 1, 1);
}

static void draw_move_list(int x, int y, int w, int h)
{
    if (G.san_count <= 0 || h < 60) return;
    {
        int offset0 = strstr(G.start_fen, " b ") ? 1 : 0;
        int rows0 = (G.san_count + offset0 + 1) / 2;
        int want = 36 + rows0 * 18;
        if (want < h) h = want;
    }
    round_rect((float)x, (float)y, (float)w, (float)h, 8, 0x05070d, 0.62f);
    draw_text((float)x + 10, (float)y + 6, "Moves", C_GOLD, 1, 1);
    int line_h = 18;
    int lines = (h - 30) / line_h;
    int start_side = strstr(G.start_fen, " b ") ? SIDE_BLACK : SIDE_WHITE;
    int offset = start_side == SIDE_BLACK ? 1 : 0;
    int total_rows = (G.san_count + offset + 1) / 2;
    int first = total_rows - lines;
    if (first < 0) first = 0;
    for (int row = first; row < total_rows; row++) {
        int ly = y + 28 + (row - first) * line_h;
        char num[12];
        snprintf(num, sizeof num, "%d.", row + 1);
        draw_text((float)x + 8, (float)ly, num, C_DIM, 1, 1);
        for (int c = 0; c < 2; c++) {
            int idx = row * 2 + c - offset;
            if (idx < 0 || idx >= G.san_count) continue;
            bool last = idx == G.san_count - 1;
            draw_text((float)x + 44 + c * ((w - 50) / 2), (float)ly, G.san[idx],
                      last ? C_GOLD : c == 0 ? 0xffc9b8 : 0xbdefff, 1, 1);
        }
    }
}

void ui_draw_hud(void)
{
    int top_h = hud_top_height();
    bool tall = top_h >= 60;
    fill_rect(0, 0, W, top_h, 0x070a12, 0.86f);
    fill_rect(0, top_h - 2, W, 2, C_EDGE, 0.35f);
    fill_rect(0, H - 48, W, 48, 0x070a12, 0.86f);
    fill_rect(0, H - 48, W, 2, C_EDGE, 0.25f);
    char buf[200];
    int main_y = tall ? 12 : 4;

    /* identity, left */
    int lx = 14;
    int status_x = 14;
    if (G.kind == KIND_CAMPAIGN && portrait_atlas.ok) {
        int ps = top_h - 12;
        draw_portrait(G.campaign_stage, (float)lx, 6, (float)ps, 1.0f, false);
        round_stroke((float)lx - 0.5f, 5.5f, (float)ps + 1, (float)ps + 1, 3, 1.5f, C_EDGE, 0.8f);
        lx += ps + 10;
        status_x = lx;
        const General *g = campaign_general(G.campaign_stage);
        snprintf(buf, sizeof buf, "vs %s", g ? g->name : "?");
    } else if (G.kind == KIND_PUZZLE) {
        snprintf(buf, sizeof buf, "Puzzle %d - mate in %d", G.puzzle_index + 1, G.puzzle_moves);
    } else if (G.kind == KIND_DEMO) {
        snprintf(buf, sizeof buf, "Demonstration");
    } else if (G.mode == MODE_HUMAN_AI) {
        snprintf(buf, sizeof buf, W < 720 ? "vs %s" : "vs Computer - %s", ai_level_name(G.difficulty));
    } else {
        snprintf(buf, sizeof buf, "%s", W < 720 ? (G.mode == MODE_HUMAN_HUMAN ? "2 Players" : "Computer Match")
                                                 : mode_name(G.mode));
    }
    draw_text((float)lx, (float)main_y, buf, C_TEXT, 1, 1);

    /* turn indicator, centre */
    int hud_side = G.anim.active ? piece_color(G.anim.attacker) : G.side;
    uint32_t side_col = hud_side == SIDE_WHITE ? C_RED : C_BLUE;
    if (G.state == GS_GAMEOVER) {
        snprintf(buf, sizeof buf, "the battle is over");
        side_col = C_MUTED;
    } else if (G.ai_thinking || G.ai_ready[0]) {
        int dots = (G.frame_count / 18) % 4;
        snprintf(buf, sizeof buf, "%s thinking%.*s", side_name(hud_side), dots, "...");
    } else if (!G.anim.active && game_side_in_check(G.side)) {
        snprintf(buf, sizeof buf, "%s - CHECK", side_name(G.side));
        side_col = C_BAD;
    } else {
        snprintf(buf, sizeof buf, "%s %s", side_name(hud_side), G.anim.active ? "acting" : "to move");
    }
    int tw = text_width(buf, 1);
    float pill_x = W * 0.5f - tw * 0.5f - 22;
    round_rect(pill_x, (float)main_y - 4, (float)tw + 44, 24, 12, 0x141b2e, 0.95f);
    fill_circle(pill_x + 13, (float)main_y + 8, 5, side_col, 1.0f);
    draw_text(pill_x + 26, (float)main_y, buf, side_col, 1, 1);

    if (G.clock[0] >= 0 && W >= 640) {
        draw_clock_box(SIDE_WHITE, (int)pill_x - 108, main_y - 5);
        draw_clock_box(SIDE_BLACK, (int)(pill_x + tw + 44) + 12, main_y - 5);
    }

    /* buttons, right */
    int bh = tall ? 30 : 26;
    int bx = W - 10;
    int by = tall ? 8 : 4;
    bool compact_btn = W < 980;
    int w = button_width(compact_btn ? "" : "Menu", ICON_SHIELD, bh);
    bx -= w;
    button(HIT_HUD_MENU, bx, by, bh, compact_btn ? (icon2_atlas.ok ? "" : "Menu") : "Menu", ICON_SHIELD,
           true, false);
    bool can_undo = game_can_take_back() && G.kind != KIND_PUZZLE && G.kind != KIND_DEMO;
    w = button_width(compact_btn ? "" : "Undo", ICON_UNDO, bh);
    if (G.kind != KIND_PUZZLE && G.mode != MODE_AI_AI) {
        bx -= w + 6;
        button(HIT_HUD_UNDO, bx, by, bh, compact_btn ? (icon2_atlas.ok ? "" : "U") : "Undo", ICON_UNDO,
               can_undo, false);
    }
    bool can_hint = G.state == GS_PLAYING && game_is_human_turn() &&
                    (G.profile.hints || G.kind == KIND_PUZZLE);
    if (G.mode != MODE_AI_AI) {
        w = button_width(compact_btn ? "" : "Hint", ICON_BULB, bh);
        bx -= w + 6;
        button(HIT_HUD_HINT, bx, by, bh, compact_btn ? (icon2_atlas.ok ? "" : "H") : "Hint", ICON_BULB,
               can_hint, false);
    }

    /* status line */
    snprintf(buf, sizeof buf, "%s", G.status);
    uint32_t st_col = game_side_in_check(G.side) && G.state != GS_GAMEOVER ? C_GOLD : C_MUTED;
    if (tall) draw_text((float)status_x, 40, buf, st_col, 1, 1);
    else if (W >= 900) draw_text((float)status_x, 24, buf, st_col, 1, 1);

    /* balance of power */
    {
        int bal = material_balance();
        float f = 0.5f + clampf((float)bal / 24.0f, -0.5f, 0.5f);
        int bw = W >= 900 ? 220 : 140;
        float bx2 = W * 0.5f - bw * 0.5f;
        float bar_y = (float)top_h + 6;
        round_rect(bx2 - 1, bar_y - 1, (float)bw + 2, 8, 4, 0x000000, 0.6f);
        round_rect(bx2, bar_y, bw * f, 6, 3, 0xd9553b, 0.95f);
        round_rect(bx2 + bw * f, bar_y, bw * (1 - f), 6, 3, 0x2fb3d6, 0.95f);
        fill_rect((int)(bx2 + bw * 0.5f), (int)bar_y - 2, 1, 10, 0xffffff, 0.5f);
        if (bal != 0) {
            snprintf(buf, sizeof buf, "%+d", bal > 0 ? bal : -bal);
            draw_text(bal > 0 ? bx2 - text_width(buf, 1) - 6 : bx2 + bw + 6, bar_y - 5, buf,
                      bal > 0 ? C_RED : C_BLUE, 1, 1);
        }
    }

    /* captured trays float in the empty corners under the top bar */
    float tray = tray_piece_size();
    draw_captured_tray(SIDE_WHITE, tray * 0.65f, top_h + tray, false, W * 0.28f);
    draw_captured_tray(SIDE_BLACK, W - tray * 0.65f, top_h + tray, true, W * 0.28f);

    if (W >= 1120) {
        int mw = 170;
        int my = top_h + (int)tray + 24;
        draw_move_list(W - mw - 12, my, mw, H - 48 - my - 12);
    }

    /* key help */
    const char *help;
    if (G.kind == KIND_DEMO) {
        help = "Demonstration - press any key or click to return";
    } else if (G.state == GS_GAMEOVER) {
        bool next = (G.kind == KIND_CAMPAIGN && G.winner_side == game_human_side() &&
                     G.campaign_stage + 1 < CAMPAIGN_STAGES) ||
                    (G.kind == KIND_PUZZLE && G.puzzle_index + 1 < puzzle_count());
        help = G.over_hidden ? "V show result   ENTER menu   R again   Q quit"
             : next ? "C next   ENTER menu   R again   V view board   Q quit"
                    : "ENTER menu   R again   V view board   U undo   Q quit";
    } else if (G.anim.active) {
        help = W >= 900 ? "S / ENTER / click   skip battle      F fast battles      P pause"
                        : "S/ENTER skip  F fast  P pause";
    } else if (G.selected >= 0) {
        help = W >= 900 ? "ARROWS target   ENTER move   ESC cancel   click or drag to move"
                        : "ARROWS  ENTER move  ESC cancel";
    } else if (G.state == GS_PLAYING && !game_is_human_turn()) {
        help = "Computer thinking   P pause   U undo   M music";
    } else if (G.kind == KIND_PUZZLE) {
        help = W >= 900 ? "ARROWS move   ENTER select   H hint   ESC pause   F1 help   click or drag"
                        : "ARROWS  ENTER  H hint  ESC pause";
    } else {
        help = W >= 900 ? "ARROWS move   ENTER select   H hint   U undo   ESC pause   F1 help"
                        : "ARROWS  ENTER  H hint  ESC pause";
    }
    if (text_width(help, 1) > W - 24) help = "ENTER ESC H U Q";
    draw_text(16, (float)H - 31, help, C_MUTED, 1, 1);

    if (G.anim.active && G.anim.caption[0]) {
        bool compact = H < 560;
        int scale = G.anim.move.capture && !compact ? 2 : 1;
        int cw = text_width(G.anim.caption, scale) + 40;
        int x = (W - cw) / 2;
        int y = compact ? H - 84 : H - (scale == 2 ? 114 : 92);
        int ch = scale == 2 ? 44 : 32;
        round_rect((float)x, (float)y, (float)cw, (float)ch, 8, 0x12080a, 0.84f);
        round_stroke((float)x + 0.5f, (float)y + 0.5f, (float)cw - 1, (float)ch - 1, 8, 1.5f,
                     piece_color(G.anim.attacker) == SIDE_WHITE ? C_RED : C_BLUE, 0.7f);
        draw_text_center(W / 2.0f, (float)y + (scale == 2 ? 10 : 8), G.anim.caption,
                         piece_color(G.anim.attacker) == SIDE_WHITE ? 0xffd0a2 : 0xa5f3fc, 1, scale);
    }

    if (G.state != GS_GAMEOVER && game_side_in_check(G.side)) {
        float pulse = G.check_flash > 0 ? 0.6f + 0.4f * sinf(G.frame_count * 0.5f) : 0.35f;
        vignette(pulse, 0x7a0a0a);
    }
    if (G.check_flash > 0.4f && G.state == GS_PLAYING) {
        float a = clampf((G.check_flash - 0.4f) / 0.6f, 0, 1);
        float s = 1.0f + 0.15f * (1.0f - a);
        draw_text_banner(W * 0.5f, top_h + 22, "CHECK!", 0xff5a4a, a, s > 1.07f ? 3 : 2);
    }
    if (G.kind == KIND_PUZZLE && G.puzzle_msg_t > 0 && G.puzzle_msg[0]) {
        float a = clampf(G.puzzle_msg_t / 0.4f, 0, 1);
        int mw = text_width(G.puzzle_msg, 2) + 40;
        if (mw > W - 20) mw = W - 20;
        int my = top_h + 24;
        round_rect((float)(W - mw) / 2, (float)my, (float)mw, 40, 10, 0x0c1222, 0.9f * a);
        round_stroke((float)(W - mw) / 2 + 0.5f, (float)my + 0.5f, (float)mw - 1, 39, 10, 1.5f, C_GOLD, 0.8f * a);
        int sc = text_width(G.puzzle_msg, 2) + 40 <= W - 20 ? 2 : 1;
        draw_text_center(W * 0.5f, (float)my + (sc == 2 ? 4 : 12), G.puzzle_msg, C_GOLD, a, sc);
    }
}

/* ---------- promotion chooser ---------- */

void ui_draw_promotion(void)
{
    static const char *promo_names[4] = { "Queen", "Rook", "Bishop", "Knight" };
    dim_screen(0.45f);
    int pw = 440, ph = 200;
    if (pw > W - 20) pw = W - 20;
    int x = (W - pw) / 2, y = (H - ph) / 2;
    panel(x, y, pw, ph);
    heading(W * 0.5f, (float)y + 12, "A PAWN IS CROWNED", 1);
    float cell = pw / 4.0f;
    int side = G.side;
    for (int i = 0; i < 4; i++) {
        float cx = x + cell * (i + 0.5f);
        float cy = (float)y + 134;
        bool sel = i == G.promo_cursor;
        if (sel) {
            round_rect(cx - cell * 0.42f, (float)y + 38, cell * 0.84f, 124, 8, 0x334155, 0.6f);
            round_stroke(cx - cell * 0.42f + 0.5f, (float)y + 38.5f, cell * 0.84f - 1, 123, 8, 1.5f, C_GOLD, 0.8f);
            fill_circle(cx, cy + 6, cell * 0.34f, C_GOLD, 0.18f + 0.06f * sinf(G.frame_count * 0.2f));
        }
        char piece = "QRBN"[i];
        if (side == SIDE_BLACK) piece = (char)(piece + 32);
        bool away = side == (game_view_flipped() ? SIDE_BLACK : SIDE_WHITE);
        draw_piece_direction_pose(piece, cx, cy, cell * 0.72f, 1.0f, away,
                                  motion_flip_for_piece(piece, away), 0);
        draw_text_center(cx, (float)y + 150, promo_names[i], sel ? C_GOLD : C_TEXT, 1, 1);
        hit_add(HIT_PROMO + i, (int)(cx - cell * 0.42f), y + 38, (int)(cell * 0.84f), 124);
    }
    draw_text_center(W * 0.5f, (float)(y + ph - 26), "LEFT/RIGHT or 1-4   ENTER or click   ESC cancel",
                     C_MUTED, 1, 1);
}

/* ---------- end of the game ---------- */

void ui_draw_gameover(void)
{
    float slide = ease_smooth(clampf(G.over_t / 0.7f, 0, 1));
    if (slide <= 0.01f || G.over_hidden) {
        if (G.over_hidden)
            button(HIT_GAMEOVER_VIEW, W - 150, hud_top_height() + 60, 30, "Show result", -1, true, false);
        return;
    }
    int human = game_human_side();
    bool human_won = G.winner_side >= 0 && G.mode == MODE_HUMAN_AI && G.winner_side == human;
    bool human_lost = G.winner_side >= 0 && G.mode == MODE_HUMAN_AI && G.winner_side != human;

    int pw = 600, ph = 214;
    if (pw > W - 20) pw = W - 20;
    if (ph > H - 60) ph = H - 60;
    int x = (W - pw) / 2;
    int y = (int)((H / 2 - ph / 2) * slide + (float)H * (1.0f - slide));
    panel(x, y, pw, ph);
    uint32_t band = G.winner_side < 0 ? 0x94a3b8 : G.winner_side == SIDE_WHITE ? C_RED : C_BLUE;
    round_rect((float)x + 12, (float)y + 8, (float)pw - 24, 4, 2, band, 0.95f);

    const char *head = G.kind == KIND_PUZZLE
        ? (G.winner_side == human ? "PUZZLE SOLVED" : "PUZZLE")
        : human_won ? "VICTORY" : human_lost ? "DEFEAT"
        : G.winner_side < 0 ? "DRAW" : G.winner_side == SIDE_WHITE ? "RED TRIUMPHS" : "BLUE TRIUMPHS";
    uint32_t head_col = human_lost ? C_BAD : G.winner_side < 0 ? C_TEXT : C_GOLD;
    int hs = text_width(head, 3) < pw - 40 ? 3 : 2;
    draw_text_banner(W / 2.0f, (float)y + 22, head, head_col, 1, hs);
    int ry = y + 22 + 16 * hs + 8;
    draw_text_center(W / 2.0f, (float)ry, G.result[0] ? G.result : "Game over", C_TEXT, 1, 1);
    ry += 24;

    char line[160] = "";
    if (G.kind == KIND_CAMPAIGN) {
        const General *g = campaign_general(G.campaign_stage);
        if (g) snprintf(line, sizeof line, "%s: \"%s\"", g->name,
                        human_won ? g->win_line : human_lost ? g->lose_line : "A stalemate of wills.");
    } else if (G.kind == KIND_PUZZLE) {
        snprintf(line, sizeof line, G.puzzle_fails ? "Solved after %d miss%s." : "Solved at the first attempt!",
                 G.puzzle_fails, G.puzzle_fails == 1 ? "" : "es");
    } else {
        int caps = G.captured_count[0] + G.captured_count[1];
        snprintf(line, sizeof line, "%d moves   %d captures", (G.ply_count + 1) / 2, caps);
    }
    if (line[0]) {
        if (text_width(line, 1) > pw - 30) line[(pw - 30) / 8 - 3] = '\0';
        draw_text_center(W / 2.0f, (float)ry, line, G.kind == KIND_CAMPAIGN ? 0xe9d8a6 : C_MUTED, 1, 1);
    }
    if (G.kind == KIND_CAMPAIGN && portrait_atlas.ok && pw >= 560) {
        draw_portrait(G.campaign_stage, (float)x + 18, (float)y + 22, 64, 1.0f, false);
        round_stroke((float)x + 17.5f, (float)y + 21.5f, 65, 65, 3, 1.5f, C_EDGE, 0.8f);
    }
    if (G.winner_side >= 0 && (human_won || G.mode == MODE_HUMAN_HUMAN) && icon2_atlas.ok && pw >= 560)
        draw_icon(ICON_LAUREL, (float)(x + pw - 52), (float)y + 52, 60, 1.0f);

    /* buttons */
    if (G.kind == KIND_DEMO) return;
    const char *labels[5];
    int ids[5], icons[5], n = 0;
    labels[n] = "Menu"; ids[n] = HIT_GAMEOVER_MENU; icons[n++] = -1;
    labels[n] = G.kind == KIND_QUICK ? "Rematch" : "Retry"; ids[n] = HIT_GAMEOVER_AGAIN; icons[n++] = -1;
    bool next = (G.kind == KIND_CAMPAIGN && human_won && G.campaign_stage + 1 < CAMPAIGN_STAGES) ||
                (G.kind == KIND_PUZZLE && G.puzzle_index + 1 < puzzle_count());
    if (next) { labels[n] = "Next (C)"; ids[n] = HIT_GAMEOVER_NEXT; icons[n++] = -1; }
    labels[n] = "View board"; ids[n] = HIT_GAMEOVER_VIEW; icons[n++] = -1;
    if (game_can_take_back() && G.kind != KIND_PUZZLE) {
        labels[n] = "Undo"; ids[n] = HIT_GAMEOVER_UNDO; icons[n++] = -1;
    }
    int total = 0;
    for (int i = 0; i < n; i++) total += button_width(labels[i], icons[i], 32) + (i ? 10 : 0);
    int bx = (W - total) / 2;
    int by = y + ph - 46;
    for (int i = 0; i < n; i++) {
        bool focus = (i == 0 && G.mouse_seen == false);
        bx += button(ids[i], bx, by, 32, labels[i], icons[i], G.over_t > 0.6f, focus) + 10;
    }
}

/* ---------- always on top ---------- */

void ui_draw_post(void)
{
    if (G.toast_t > 0 && G.toast[0]) {
        float a = clampf(G.toast_t / 0.35f, 0, 1) * clampf((3.2f - G.toast_t) / 0.25f + 0.2f, 0, 1);
        int tw = text_width(G.toast, 1) + 36;
        if (tw > W - 20) tw = W - 20;
        float y = (G.state == GS_TITLE ? 8.0f : (float)H - 92) + 6.0f * (1.0f - a);
        round_rect((W - tw) * 0.5f, y, (float)tw, 30, 15, 0x101830, 0.92f * a);
        round_stroke((W - tw) * 0.5f + 0.5f, y + 0.5f, (float)tw - 1, 29, 15, 1.5f, C_GOLD, 0.85f * a);
        draw_text_center(W * 0.5f, y + 7, G.toast, C_TEXT, a, 1);
    }
    if (G.fade_t > 0)
        dim_screen(clampf(G.fade_t / 0.45f, 0, 1));
}

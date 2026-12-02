/* Title, naming, settings, help, hall, journal, credits, champion, events
 * and the pause overlay. */
#include "render.h"

#include <math.h>
#include <string.h>

/* ---- title --------------------------------------------------------------- */

static void draw_logo(float x, float y, float scale)
{
    float bob = sinf(G.time * 1.6f) * 2.0f;
    glow(x + 150 * scale, y + 40 * scale, 150 * scale, ORANGE, 0.10f);
    display(x, y + bob, "KILIX", GOLD, 1.0f, 92 * scale);
    display(x + 6 * scale, y + 88 * scale + bob * 0.5f, "RANCHER", CREAM, 1.0f, 48 * scale);
    /* a little flame over the I */
    float fx = x + (float)display_width("KIL", 92 * scale) + 8 * scale;
    float fy = y - 6 * scale + bob;
    float flick = 0.85f + 0.15f * sinf(G.time * 11.0f);
    fill_ellipse(fx + 8 * scale, fy, 9 * scale * flick, 14 * scale, ORANGE, 0.95f);
    fill_ellipse(fx + 8 * scale, fy + 3 * scale, 5 * scale, 8 * scale * flick, 0xFFE9A0, 1.0f);
}

void draw_title(void)
{
    if (A.title_bg.ok) {
        backdrop_draw(&A.title_bg, 0.0f, 0xFFFFFF, 0.0f);
    } else {
        draw_scene(&A.ranch_bg, 0.18f);
        draw_kilix(735, 500, 420, false, POSE_IDLE);
    }
    fill_gradient(0, 0, 520, LH, 0x0B1419, 0x0B1419, 0.0f);
    for (int x = 0; x < 560; x += 8)
        fill_rect((float)x, 0, 8, LH, 0x0B1419, 0.70f * (1.0f - (float)x / 560.0f));
    draw_weather(0.7f);
    draw_logo(56, 54, 1.0f);
    text(64, 210, "Raise a fire-kitten. Win the Crown.", 0xE8CFA0, 1.0f, FONT_BODY);

    static const char *rows[TITLE_ROWS] = {
        "Continue Ranch", "New Ranch", "Hall of Embers", "Settings", "Quit"
    };
    for (int i = 0; i < TITLE_ROWS; i++) {
        bool enabled = i != TITLE_CONTINUE || G.save_exists;
        const char *detail = "";
        char info[48];
        if (i == TITLE_CONTINUE && !G.save_exists) detail = "no save yet";
        if (i == TITLE_HALL && G.hall.count > 0) {
            snprintf(info, sizeof info, "%d legends", G.hall.count);
            detail = info;
        }
        draw_row(60, 250 + (float)i * 44, 330, 36, rows[i], detail,
                 G.title_cursor == i, enabled, HOT_MENU(i));
    }
    char ver[48];
    snprintf(ver, sizeof ver, "v%s", KILIX_RANCHER_VERSION);
    text(62, 478, ver, MUTED, 0.7f, FONT_SMALL);
    FOOTER({"Up/Down", "Choose", 0}, {"Enter", "Select", KEY_ENTER},
           {"F1", "Controls", KEY_HELP}, {"C", "Credits", 'c'}, {"M", "Sound", 'm'});
}

/* ---- naming -------------------------------------------------------------- */

static const char *DIFF_TEXT[DIFF_COUNT] = {
    "Gentle rivals, cheaper rent, slower hunger. For relaxed raising.",
    "The ranch as intended: fair rivals and honest rent.",
    "Sharper rivals, steep rent, hungry kits. Legends score more.",
};

void draw_naming(void)
{
    draw_scene(&A.ranch_bg, 0.40f);
    draw_weather(0.5f);
    panel(130, 66, 700, 404, 1.0f);
    draw_kilix(300, 430, 300, false, POSE_HAPPY);

    if (G.legacy_naming) {
        display(430, 92, "A New Generation", GOLD, 1.0f, 36);
        char line[160];
        snprintf(line, sizeof line,
                 "%s's kit has the same spark in its eyes. It inherits part of "
                 "its parent's growth and one learned move. What will you call it?",
                 G.heir_parent.name);
        text_wrapped(432, 142, 370, line, CREAM, 1.0f, FONT_BODY, 5, 0);
    } else {
        display(430, 92, "A New Spark", GOLD, 1.0f, 40);
        text_wrapped(432, 142, 370,
                     "This little flame has chosen your hearth. What will you call it?",
                     CREAM, 1.0f, FONT_BODY, 3, 0);
    }
    rounded_rect(428, 222, 372, 58, 10, 0x0A1216, 0.95f);
    fill_rect(440, 270, 348, 2, ORANGE, 0.9f);
    char name[32];
    snprintf(name, sizeof name, "%s%s", G.name_input,
             fmodf(G.time, 1.0f) < 0.55f ? "_" : " ");
    if (G.name_len == 0 && fmodf(G.time, 1.0f) >= 0.55f)
        text(446, 240, G.legacy_naming ? "Spark" : "Ember", 0x5A6A70, 1.0f, FONT_LARGE);
    else
        text(446, 240, name, GOLD, 1.0f, FONT_LARGE);

    if (!G.legacy_naming) {
        text(432, 300, "Difficulty", MUTED, 1.0f, FONT_SMALL);
        float x = 432;
        for (int d = 0; d < DIFF_COUNT; d++) {
            float w = 118;
            bool on = G.naming_difficulty == d;
            rounded_rect(x, 318, w, 32, 8, on ? 0x8C3A1C : 0x0E1A21, on ? 1.0f : 0.7f);
            if (on)
                stroke_round(x, 318, w, 32, 8, 2.0f, GOLD, 0.8f);
            text_center(x + w * 0.5f, 326, DIFFICULTY_NAMES[d], on ? 0xFFFFFF : CREAM,
                        1.0f, FONT_BODY);
            x += w + 9;
        }
        text_wrapped(432, 362, 372, DIFF_TEXT[clampi(G.naming_difficulty, 0, DIFF_COUNT - 1)],
                     0xC9D6C4, 1.0f, FONT_SMALL, 2, 0);
        text(432, 410, G.pending_overwrite ? "Enter again to replace your saved ranch."
                                           : "Enter to begin.",
             G.pending_overwrite ? CORAL : MUTED, 1.0f, FONT_BODY);
        FOOTER({"Type", "Name", 0}, {"Left/Right", "Difficulty", 0},
               {"Enter", "Adopt", KEY_ENTER}, {"Esc", "Back", KEY_ESC});
    } else {
        char gen[64];
        snprintf(gen, sizeof gen, "Generation %d", G.heir_parent.generation + 1);
        draw_chip(432, 300, gen, GOLD);
        FOOTER({"Type", "Name", 0}, {"Enter", "Welcome the kit", KEY_ENTER});
    }
}

/* ---- settings ------------------------------------------------------------ */

void draw_settings(void)
{
    draw_scene(&A.ranch_bg, 0.55f);
    draw_header("Settings");
    panel(200, 78, 560, 400, 1.0f);
    static const char *labels[SET_ROWS] = {
        "Volume", "Sound", "Screen shake", "Impact flashes", "Hints",
        "New-ranch difficulty", "Back"
    };
    for (int i = 0; i < SET_ROWS; i++) {
        float y = 100 + (float)i * 50;
        bool sel = G.settings_cursor == i;
        draw_row(224, y, 512, 40, labels[i], "", sel, true, HOT_MENU(i));
        char value[32] = "";
        switch (i) {
        case SET_VOLUME: {
            float bx = 500, by = y + 14;
            for (int k = 0; k < 10; k++)
                rounded_rect(bx + (float)k * 18, by - (float)k * 0.8f, 13, 12 + (float)k * 0.8f, 3,
                             k < G.settings.volume ? GOLD : 0x2C3F49, 1.0f);
            snprintf(value, sizeof value, "%d", G.settings.volume);
            text_right(724, y + 12, value, CREAM, 1.0f, FONT_BODY);
            value[0] = '\0';
            break;
        }
        case SET_SOUND: copy_text(value, sizeof value, G.sound_on ? "On" : "Off"); break;
        case SET_SHAKE: copy_text(value, sizeof value, G.settings.shake ? "On" : "Off"); break;
        case SET_FLASHES: copy_text(value, sizeof value, G.settings.flashes ? "On" : "Off"); break;
        case SET_HINTS: copy_text(value, sizeof value, G.settings.hints ? "On" : "Off"); break;
        case SET_DIFFICULTY:
            copy_text(value, sizeof value,
                      DIFFICULTY_NAMES[clampi(G.settings.difficulty, 0, DIFF_COUNT - 1)]);
            break;
        default: break;
        }
        if (value[0]) {
            if (sel) {
                text(560, y + 12, "<", GOLD, 1.0f, FONT_BODY);
                text_right(724, y + 12, ">", GOLD, 1.0f, FONT_BODY);
            }
            text_center(642, y + 12, value, sel ? 0xFFFFFF : CREAM, 1.0f, FONT_BODY);
        }
    }
    text_center(LW / 2, 452, "Settings are saved as you change them.", MUTED, 0.8f, FONT_SMALL);
    FOOTER({"Up/Down", "Choose", 0}, {"Left/Right", "Change", 0},
           {"Esc", "Back", KEY_ESC});
}

/* ---- help ---------------------------------------------------------------- */

static void help_block(float x, float y, float key_w, const char *title,
                       const char *const *lines, int count)
{
    display(x, y, title, GOLD, 1.0f, 24);
    for (int i = 0; i < count; i++) {
        const char *tab = strchr(lines[i], '|');
        if (tab) {
            char key[32];
            size_t n = (size_t)(tab - lines[i]);
            if (n >= sizeof key) n = sizeof key - 1;
            memcpy(key, lines[i], n);
            key[n] = '\0';
            draw_keycap(x, y + 32 + (float)i * 25, key, 0);
            text(x + key_w, y + 34 + (float)i * 25, tab + 1, CREAM, 1.0f, FONT_SMALL);
        } else {
            text(x, y + 34 + (float)i * 25, lines[i], CREAM, 1.0f, FONT_SMALL);
        }
    }
}

void draw_help(void)
{
    draw_scene(&A.arena_bg, 0.62f);
    draw_header("Controls");
    panel(24, 66, 912, 430, 1.0f);
    static const char *const menus[] = {
        "Arrows/WASD|Move the cursor", "Enter/Space|Confirm", "Esc|Back / pause",
        "P|Pause menu", "F1 or ?|This screen", "M|Sound on/off",
        "J|Field guide", "H|Hall of Embers", "V|Save now (ranch)",
    };
    static const char *const battle[] = {
        "1-6|Call a move", "Up/Down|Pick a move", "Enter|Use picked move",
        "Left|Step back", "Right|Step in", "G/X/Tab|Guard (parry early)",
        "V|Auto-battle", "Esc|Pause / forfeit",
    };
    static const char *const other[] = {
        "Hover|Pick a row", "Click|Confirm / keycap", "Wheel|Scroll a list",
        "R-click|Back", "Pad A|Confirm", "Pad B|Back", "Pad X|Guard",
        "Pad Y|Auto-battle", "D-pad|Move / step", "Start|Pause",
    };
    help_block(52, 84, 112, "Ranch and menus", menus, (int)(sizeof menus / sizeof menus[0]));
    help_block(360, 84, 100, "In the arena", battle, (int)(sizeof battle / sizeof battle[0]));
    help_block(668, 84, 84, "Mouse and pad", other, (int)(sizeof other / sizeof other[0]));
    rounded_rect(52, 404, 856, 76, 10, 0x0A1216, 0.7f);
    text_wrapped(70, 414, 820,
                 "Rivals telegraph every strike: watch for the red ring. Step out of "
                 "its band to dodge, Guard just before it lands to parry, or hit them "
                 "hard during the wind-up to break it. A trusting Kilix obeys; a "
                 "neglected one may sulk.",
                 0xE8D7B0, 1.0f, FONT_SMALL, 4, 0);
    FOOTER({"Esc", "Back", KEY_ESC});
}

/* ---- hall of embers ------------------------------------------------------- */

void draw_hall(void)
{
    if (A.hall_bg.ok) draw_scene(&A.hall_bg, 0.35f);
    else draw_scene(&A.arena_bg, 0.60f);
    draw_header("Hall of Embers");
    panel(24, 66, 620, 430, 1.0f);
    text(48, 82, "Rank", MUTED, 1.0f, FONT_SMALL);
    text(100, 82, "Kilix", MUTED, 1.0f, FONT_SMALL);
    text(286, 82, "League", MUTED, 1.0f, FONT_SMALL);
    text(384, 82, "W-L", MUTED, 1.0f, FONT_SMALL);
    text(452, 82, "Cups", MUTED, 1.0f, FONT_SMALL);
    text_right(620, 82, "Legend", MUTED, 1.0f, FONT_SMALL);
    if (G.hall.count == 0)
        text_wrapped(56, 140, 560,
                     "No legends yet. When a Kilix retires (or a ranch is lost to "
                     "rent) its story is carved here, ranked by league, wins, cups "
                     "and gifts.", CREAM, 0.9f, FONT_BODY, 4, 0);
    for (int i = 0; i < G.hall.count && i < HALL_SIZE; i++) {
        const HallEntry *e = &G.hall.entries[i];
        float y = 102 + (float)i * 39;
        bool fresh = i == G.last_hall_rank;
        float pulse = 0.5f + 0.5f * sinf(G.time * 4.0f);
        rounded_rect(40, y, 588, 36, 8, fresh ? 0x8C3A1C : (i & 1) ? 0x10202A : 0x0C1A22,
                     fresh ? 0.7f + 0.3f * pulse : 0.8f);
        char buf[48];
        snprintf(buf, sizeof buf, "%d", i + 1);
        display(52, y + 5, buf, i == 0 ? GOLD : i < 3 ? 0xE0E6EA : 0xC98A5A, 1.0f, 26);
        text(100, y + 1, e->name, CREAM, 1.0f, FONT_BODY);
        snprintf(buf, sizeof buf, "Gen %d  %s  %dw", e->generation,
                 DIFFICULTY_NAMES[clampi(e->difficulty, 0, DIFF_COUNT - 1)], e->weeks);
        text(100, y + 19, buf, MUTED, 0.9f, FONT_SMALL);
        text(286, y + 10, RANK_NAMES[clampi(e->rank, 0, RANK_COUNT - 1)], 0xF0C890, 1.0f, FONT_BODY);
        snprintf(buf, sizeof buf, "%d-%d", e->wins, e->losses);
        text(384, y + 10, buf, CREAM, 1.0f, FONT_BODY);
        snprintf(buf, sizeof buf, "%d", e->cups);
        text(460, y + 10, buf, CREAM, 1.0f, FONT_BODY);
        snprintf(buf, sizeof buf, "%d", e->score);
        text_right(620, y + 10, buf, GOLD, 1.0f, FONT_BODY);
        if (e->cause == 1)
            text(510, y + 10, "evicted", CORAL, 0.8f, FONT_SMALL);
    }
    /* Trophy shelf for the current ranch. */
    panel(664, 66, 272, 430, 1.0f);
    display(684, 80, "Trophy Shelf", GOLD, 1.0f, 26);
    for (int s = 0; s < SEASON_COUNT; s++) {
        float cx = 730 + (float)(s % 2) * 140, cy = 176 + (float)(s / 2) * 150;
        int tier = G.trophies[s];
        fill_ellipse(cx, cy + 50, 52, 8, 0x000000, 0.35f);
        if (A.trophy[s].ok)
            sprite_draw_center(&A.trophy[s], cx, cy, 104, 0x30363A, tier ? 0.0f : 0.85f,
                               tier ? 1.0f : 0.55f);
        else {
            uint32_t col = tier ? GOLD : 0x3A4A52;
            fill_rect(cx - 26, cy + 30, 52, 12, col, 1.0f);
            fill_ellipse(cx, cy - 8, 30, 36, col, 1.0f);
        }
        text_center(cx, cy + 62, SEASON_NAMES[s], tier ? CREAM : MUTED, 1.0f, FONT_SMALL);
        if (tier)
            text_center(cx, cy + 78, RANK_NAMES[clampi(tier - 1, 0, RANK_COUNT - 1)],
                        GOLD, 1.0f, FONT_SMALL);
    }
    FOOTER({"Esc", "Back", KEY_ESC});
}

/* ---- journal --------------------------------------------------------------- */

static const struct { const char *title; const char *body; } PAGES[JOURNAL_PAGES] = {
    {"The Weekly Life",
     "Each choice on the ranch - a drill, a coaching session, a catnap, a treat "
     "or a match - moves the calendar one week. Twelve weeks make a season, four "
     "seasons a year. Rent comes due every four weeks; a ranch that cannot pay is lost."},
    {"Care and Rest",
     "Fatigue and stress drain both drills and battles. A catnap sheds fatigue; the "
     "care basket feeds, soothes and lifts form. A Kilix kept fed, rested and happy "
     "grows faster, fights braver and even lives longer."},
    {"The Six Gifts",
     "Heart is stamina, Claw is raw power, Flame fuels spark moves, Guard softens "
     "blows, Agility slips them, and Focus sharpens aim and speeds up Will. Every "
     "drill builds two gifts; coaching at the Academy builds one, for a fee."},
    {"Drills and Mastery",
     "Every drill is a small game of skill: time the spark, react to the flare, "
     "repeat the sequence, stoke the flame, hold steady or keep the beat. Practice "
     "raises a drill's mastery (five stars) for bigger gains, and a brilliant "
     "session can teach your Kilix a new move for free."},
    {"Reading a Rival",
     "Will refills in real time; moves only reach inside their range band, so the "
     "gap between fighters is everything. Rivals wind up before they strike - the red "
     "ring. Step out of reach to dodge, Guard right before the blow to parry, or hit "
     "hard enough mid-wind-up to break it. Hearth Roar makes the next hit blaze."},
    {"Leagues and Cups",
     "Each of the six leagues has two challengers and a warden. Beat the challengers "
     "to face the warden; beat all three to rise. On the last week of every season "
     "the Festival Cup runs three bouts back to back for a trophy and a fat purse."},
    {"Life and Legacy",
     "A Kilix grows from kit to prime, seasons, then slows as an elder. When its "
     "time comes it retires to the Hall of Embers and its kit carries on, keeping "
     "part of its parent's growth, a learned move and the ranch itself."},
    {"Trust and Temper",
     "Bond is trust. Below half, a Kilix may ignore a command in the arena and "
     "sulk for a moment; above it, it lands more Blaze criticals. Treats, brushing, "
     "good weeks and shared wins all build bond. Losses and overwork wear it down."},
    {"About the Kilix",
     "Kilix are fire-kittens born where a kind hearth meets a wild spark. The tail "
     "flame brightens with courage and dims when they need rest. No two bonds burn "
     "the same - raise with patience and let personality lead."},
};

void draw_journal(void)
{
    int sel = clampi(G.journal_page, 0, JOURNAL_PAGES - 1);
    bool book = A.journal_bg.ok;
    uint32_t ink = book ? 0x2E2016 : CREAM;
    uint32_t head = book ? 0x6A2F10 : GOLD;
    if (book) backdrop_draw(&A.journal_bg, 0.04f, 0xFFFFFF, 0.0f);
    else { draw_scene(&A.ranch_bg, 0.55f); panel(44, 49, 872, 438, 1.0f); }
    display_center(LW / 2, 22, "The Hearthkeeper's Field Guide", GOLD, 1.0f, 32);

    /* Contents on a parchment card so it reads over the page art. */
    if (book) {
        rounded_rect(112, 78, 300, 394, 14, 0x2A1A10, 0.25f);
        rounded_rect(108, 74, 300, 394, 14, 0xF4E6C6, 0.90f);
        stroke_round(108, 74, 300, 394, 14, 1.5f, 0x9A6B3A, 0.7f);
    }
    for (int i = 0; i < JOURNAL_PAGES; i++) {
        float y = 92 + (float)i * 42;
        bool on = i == sel;
        if (on)
            rounded_rect(118, y - 4, 280, 34, 8, book ? 0x8A4A22 : 0x2E4A50, 0.92f);
        text(134, y + 5, PAGES[i].title, on ? CREAM : (book ? 0x3A2616 : MUTED), 1.0f, FONT_BODY);
        hot_add(118, y - 4, 280, 34, HOT_MENU(i));
    }
    float px = book ? 512 : 440, pw = book ? 340 : 440;
    float th = display_fit(PAGES[sel].title, 34, pw);
    display(px, 92 + (34 - th) * 0.5f, PAGES[sel].title, head, 1.0f, th);
    fill_rect(px, 134, pw, 2, book ? 0x9A6B3A : ORANGE, 0.65f);
    (void)text_wrapped(px, 152, pw, PAGES[sel].body, ink, 1.0f, FONT_BODY, 14, 0);
    if (sel == JOURNAL_PAGES - 1)
        draw_kilix(660, 490, 200, false, POSE_IDLE);
    char pos[24];
    snprintf(pos, sizeof pos, "%d / %d", sel + 1, JOURNAL_PAGES);
    text_right(884, 470, pos, ink, 0.8f, FONT_SMALL);
    FOOTER({"Up/Down", "Turn page", 0}, {"Esc", "Close", KEY_ESC});
}

/* ---- credits ------------------------------------------------------------- */

void draw_credits(void)
{
    draw_scene(&A.ranch_bg, 0.55f);
    draw_weather(0.6f);
    draw_header("Credits");
    panel(140, 70, 680, 400, 1.0f);
    display_center(LW / 2, 90, "Kilix Rancher", GOLD, 1.0f, 44);
    static const char *lines[] = {
        "An original creature-raising game for graphics-capable terminals.",
        "",
        "Design, code and writing: the Kilix Games project.",
        "Built on the Kilix game SDK: soft raster, terminal session,",
        "state store and PCM mixer, all bundled as source.",
        "",
        "Illustrations and sprites were generated for this game and",
        "edited by hand; sound effects are synthesized from scratch.",
        "See assets/PROVENANCE.md for every prompt and tool.",
        "",
        "Every creature, place and name here is original.",
    };
    for (size_t i = 0; i < sizeof lines / sizeof lines[0]; i++)
        text_center(LW / 2, 152 + (float)i * 22, lines[i], CREAM, 1.0f, FONT_BODY);
    draw_kilix(800, 470, 120, true, POSE_HAPPY);
    FOOTER({"Esc", "Back", KEY_ESC});
}

/* ---- champion ---------------------------------------------------------------- */

void draw_champion(void)
{
    draw_scene(&A.arena_bg, 0.30f);
    fill_gradient(0, 0, LW, LH, 0x0A1620, 0x5A241A, 0.35f);
    for (int i = 0; i < 40; i++) {
        float x = fmodf((float)i * 97.0f + G.time * (30.0f + (float)(i % 5) * 9.0f), LW);
        float y = fmodf((float)i * 53.0f + G.time * (60.0f + (float)(i % 7) * 11.0f), LH);
        uint32_t col = (i % 3 == 0) ? GOLD : (i % 3 == 1) ? CORAL : MINT;
        fill_rect(x, y, 6, 3 + 3 * fabsf(sinf(G.time * 3.0f + (float)i)), col, 0.9f);
    }
    glow(480, 300, 230, GOLD, 0.25f);
    draw_kilix(480, 500, 380, false, POSE_HAPPY);
    panel(150, 52, 660, 168, 1.0f);
    display_center(480, 70, "Crown Champion!", GOLD, 1.0f, 56);
    char line[128];
    snprintf(line, sizeof line, "You and %s lit the Grand Hearth.", G.kilix.name);
    text_center(480, 140, line, CREAM, 1.0f, FONT_BODY);
    snprintf(line, sizeof line, "%d wins - %d weeks - generation %d", G.kilix.total_wins,
             G.total_weeks, G.kilix.generation);
    text_center(480, 166, line, 0xB7D7B8, 1.0f, FONT_BODY);
    text_center(480, 190, "Rematches, cups and the Hall still await.", MUTED, 1.0f, FONT_SMALL);
    FOOTER({"Enter", "Back to the ranch", KEY_ENTER}, {"J", "Journal", 'j'});
}

/* ---- events -------------------------------------------------------------- */

static void event_art(const EventState *e, float cx, float ground)
{
    switch (e->kind) {
    case EVENT_BATTLE_RESULT:
        draw_kilix(cx - 90, ground, 230, false, e->success ? POSE_HAPPY : POSE_TIRED);
        draw_rival(e->index, cx + 110, ground, 200, e->success ? POSE_HURT : POSE_IDLE, 0,
                   0xFFFFFF, e->success ? 0.25f : 0.0f, 1.0f);
        break;
    case EVENT_RENT:
    case EVENT_EVICTION:
        if (A.rent.ok)
            sprite_draw_center(&A.rent, cx + 70, ground - 130, 250, 0, 0.0f, 1.0f);
        draw_kilix(cx - 110, ground, 200, false,
                   e->kind == EVENT_EVICTION ? POSE_TIRED : POSE_IDLE);
        break;
    case EVENT_FEED:
        if (A.care[clampi(e->index, 0, ITEM_COUNT - 1)].ok)
            sprite_draw_center(&A.care[clampi(e->index, 0, ITEM_COUNT - 1)], cx + 110,
                               ground - 70, 130, 0, 0.0f, 1.0f);
        draw_kilix(cx - 60, ground, 270, false, POSE_HAPPY);
        break;
    case EVENT_REST:
        draw_kilix(cx, ground, 280, false, POSE_TIRED);
        for (int i = 0; i < 3; i++) {
            float t = fmodf(G.time * 0.6f + (float)i * 0.33f, 1.0f);
            display(cx + 60 + t * 40, ground - 230 - t * 70, "Z", CREAM, 1.0f - t, 22 + t * 14);
        }
        break;
    case EVENT_CUP_RESULT:
        if (e->success && A.trophy[(int)game_season()].ok) {
            glow(cx + 100, ground - 120, 110, GOLD, 0.3f);
            sprite_draw_center(&A.trophy[(int)game_season()], cx + 100, ground - 110, 170,
                               0, 0.0f, 1.0f);
        }
        draw_kilix(cx - 70, ground, 260, false, e->success ? POSE_HAPPY : POSE_TIRED);
        break;
    case EVENT_RETIREMENT:
        glow(cx, ground - 140, 160, GOLD, 0.25f);
        draw_kilix(cx, ground, 280, false, POSE_TIRED);
        break;
    default:
        draw_kilix(cx, ground, 290, false,
                   e->success || e->kind == EVENT_HAPPENING ? POSE_HAPPY : POSE_TIRED);
        break;
    }
}

static const char *event_tag(EventKind kind)
{
    switch (kind) {
    case EVENT_TRAIN: return "Training";
    case EVENT_REST: return "Rest";
    case EVENT_FEED: return "Care";
    case EVENT_BATTLE_RESULT: return "Arena";
    case EVENT_RANK_UP: return "Promotion";
    case EVENT_RENT: return "Ledger";
    case EVENT_EVICTION: return "Ledger";
    case EVENT_HAPPENING: return "This Week";
    case EVENT_RETIREMENT: return "Legacy";
    case EVENT_CUP_RESULT: return "Festival Cup";
    case EVENT_MOVE_LEARNED: return "New Move";
    case EVENT_CUP_NOTICE: return "Festival";
    default: return "";
    }
}

void draw_event(void)
{
    const EventState *e = &G.event;
    bool arena = e->kind == EVENT_BATTLE_RESULT || e->kind == EVENT_CUP_RESULT ||
                 e->kind == EVENT_RANK_UP || e->kind == EVENT_CUP_NOTICE;
    draw_scene(arena ? &A.arena_bg : &A.ranch_bg, 0.30f);
    draw_weather(0.6f);
    float appear = ease_out(G.screen_time / 0.35f);
    if ((e->great || e->kind == EVENT_RANK_UP) && e->success) {
        for (int i = 0; i < 26; i++) {
            float a = (float)i * 0.2417f + G.time * 0.25f;
            draw_line(270, 300, 270 + cosf(a) * 520, 300 + sinf(a) * 520, 10, GOLD, 0.05f);
        }
    }
    event_art(e, 270, 488);

    float px = 500, pw = 436, py = 72 + (1.0f - appear) * 30, ph = 400;
    panel(px, py, pw, ph, appear);
    draw_chip(px + 22, py + 18, event_tag(e->kind),
              e->kind == EVENT_EVICTION ? CORAL : e->success ? GOLD : MUTED);
    float th = display_fit(e->title, 36, pw - 44);
    display(px + 22, py + 48, e->title, e->kind == EVENT_EVICTION ? CORAL : GOLD, appear, th);
    int lines = text_wrapped(px + 22, py + 96, pw - 44, e->detail, CREAM, appear, FONT_BODY, 9, 0);
    float y = py + 104 + (float)lines * 19;

    if (e->kind == EVENT_TRAIN && e->gain_primary > 0) {
        char buf[32];
        float x = px + 22;
        snprintf(buf, sizeof buf, "%s +%d", STAT_NAMES[e->primary], e->gain_primary);
        draw_stat_icon(e->primary, x + 14, y + 22, 28);
        text(x + 32, y + 15, buf, MINT, 1.0f, FONT_BODY);
        if (e->gain_secondary > 0) {
            x += 190;
            snprintf(buf, sizeof buf, "%s +%d", STAT_NAMES[e->secondary], e->gain_secondary);
            draw_stat_icon(e->secondary, x + 14, y + 22, 28);
            text(x + 32, y + 15, buf, MINT, 1.0f, FONT_BODY);
        }
        y += 44;
    }
    if (e->money_delta != 0) {
        char buf[32];
        snprintf(buf, sizeof buf, "%+d G", e->money_delta);
        draw_chip(px + 22, y + 4, buf, e->money_delta > 0 ? GOLD : CORAL);
        y += 30;
    }
    if (e->kind == EVENT_MOVE_LEARNED) {
        const MoveInfo *m = &MOVES[clampi(e->index, 0, MOVE_COUNT - 1)];
        text_wrapped(px + 22, y + 6, pw - 44, m->description, 0xE8D7B0, 1.0f, FONT_SMALL, 3, 0);
    }

    bool ready = G.screen_time > 0.12f;
    if (e->choice_count > 0) {
        for (int i = 0; i < e->choice_count; i++) {
            char label[48];
            snprintf(label, sizeof label, "%d  %s", i + 1, e->choice_label[i]);
            draw_row(px + 22, py + ph - 100 + (float)i * 44, pw - 44, 36, label, "",
                     e->choice == i, true, HOT_MENU(i));
        }
        FOOTER({"Up/Down", "Choose", 0}, {"Enter", "Decide", KEY_ENTER});
    } else {
        float pulse = 0.6f + 0.4f * sinf(G.time * 4.0f);
        text_right(px + pw - 22, py + ph - 34, "Enter to continue", GOLD,
                   ready ? pulse : 0.3f, FONT_BODY);
        hot_add(px, py, pw, ph, HOT_KEY(KEY_ENTER));
        FOOTER({"Enter", "Continue", KEY_ENTER});
    }
}

/* ---- pause ----------------------------------------------------------------- */

void draw_pause(void)
{
    fill_rect(0, 0, LW, LH, 0x05090C, 0.62f);
    int items[8];
    int n = game_pause_items(items);
    float h = 110 + (float)n * 46;
    float y0 = (LH - h) * 0.5f;
    panel(320, y0, 320, h, 1.0f);
    display_center(LW / 2, y0 + 18, "Paused", GOLD, 1.0f, 40);
    for (int i = 0; i < n; i++) {
        const char *label = game_pause_label(items[i]);
        bool quit = items[i] == PAUSE_QUIT && G.confirm_quit && G.pause_cursor == i;
        draw_row(344, y0 + 76 + (float)i * 46, 272, 38,
                 quit ? "Really quit?" : label, quit ? "Enter" : "",
                 G.pause_cursor == i, true, HOT_MENU(i));
    }
    FOOTER({"Up/Down", "Choose", 0}, {"Enter", "Select", KEY_ENTER},
           {"Esc", "Resume", KEY_ESC});
}

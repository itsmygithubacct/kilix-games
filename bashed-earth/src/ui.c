/* The front end and every input path: the title and its screens, the setup,
 * the shop, the pause and game-over menus, aiming with keys, mouse and
 * gamepad, and the attract demo. The menu layout lives here too, so the
 * renderer draws exactly what the mouse hits. The simulation never calls in
 * here; this file drives it. */
#include "bashed_earth.h"
#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

const char *const SETTING_NAMES[5] = { "Random", "None", "Light", "Medium", "Strong" };
const char *const BIOME_SETTING_NAMES[BIOME_COUNT + 1] = {
    "Random", "Meadow", "Desert", "Tundra", "Volcanic", "Moon", "Canyon" };

#define DEMO_IDLE_MS 30000.0f
#define DEMO_MATCHES 3

static float holdMs[4];            /* left, right, up, down */
static float driveHold;
static int padX, padY;             /* last stick values */
static bool mouseAiming;
static bool confirmNewCampaign;

/* ---------- small helpers ---------- */
static int *cursor_of(int screen)
{
    return screen == SCR_SETUP ? &G.startCursor : &G.menuCursor[screen];
}

static void blip(void) { sound_play(SFX_MENU_MOVE, 0.5f, 1); }
static void chime(void) { sound_play(SFX_MENU_SELECT, 0.7f, 1); }
static void deny(void) { sound_play(SFX_DENY, 0.6f, 1); }

int ui_layout_scale(void)
{
    return G.W >= 900 && G.H >= 560 ? 2 : 1;
}

float ui_hold_ms(void)
{
    float m = 0;
    for (int i = 0; i < 4; i++) if (holdMs[i] > m) m = holdMs[i];
    return m;
}

static bool in_rect(Rect r, int x, int y)
{
    return x >= r.x && y >= r.y && x < r.x + r.w && y < r.y + r.h;
}

static void save_soon(void) { G.profileDirty = true; }

/* ---------- rows and labels ---------- */
int ui_rows(int screen)
{
    switch (screen) {
    case SCR_TITLE: return TITLE_ROWS;
    case SCR_SETUP: return START_ROWS;
    case SCR_SETTINGS: return SETTING_ROWS;
    case SCR_HELP: return 3;                 /* Prev, Next, Back */
    case SCR_RECORDS: return 1;              /* Back */
    case SCR_CAMPAIGN: return CAMPAIGN_BATTLES + 2;
    case SCR_BRIEFING: return 2;             /* Deploy, Back */
    default: return 0;
    }
}

/* screens whose rows are a strip of buttons along the panel's foot */
static bool button_strip(int screen)
{
    return screen == SCR_HELP || screen == SCR_RECORDS || screen == SCR_BRIEFING;
}

static int header_h(int screen)
{
    bool compact = ui_layout_scale() == 1;
    if (screen == SCR_TITLE) return 0;
    return compact ? 70 : 92;     /* the heading and its subtitle */
}

static int row_h(int screen)
{
    int rows = ui_rows(screen);
    if (rows <= 0) return 24;
    int avail = G.H - 40 - header_h(screen) - 34;
    int h = avail / rows;
    int want = screen == SCR_TITLE ? (ui_layout_scale() == 2 ? 40 : 30) : ui_layout_scale() == 2 ? 30 : 24;
    if (h > want) h = want;
    if (h < 16) h = 16;
    return h;
}

Rect ui_panel(int screen)
{
    Rect r;
    int big = ui_layout_scale() == 2;
    if (screen == SCR_TITLE) {
        r.w = big ? 340 : 260;
        r.h = TITLE_ROWS * row_h(screen) + 16;
        r.x = (G.W - r.w) / 2;
        r.y = G.H - r.h - (big ? 70 : 30);
        int minY = (int)(G.H * 0.42f);
        if (r.y < minY) r.y = minY;
        return r;
    }
    if (button_strip(screen)) {
        r.w = G.W - 40 < (big ? 920 : 760) ? G.W - 40 : (big ? 920 : 760);
        r.h = G.H - 40 < (big ? 680 : 600) ? G.H - 40 : (big ? 680 : 600);
    } else {
        int wide = screen == SCR_CAMPAIGN ? (big ? 820 : 700) : (big ? 680 : 600);
        r.w = G.W - 40 < wide ? G.W - 40 : wide;
        r.h = header_h(screen) + ui_rows(screen) * row_h(screen) + 34;
        if (r.h > G.H - 20) r.h = G.H - 20;
    }
    r.x = (G.W - r.w) / 2;
    r.y = (G.H - r.h) / 2;
    return r;
}

Rect ui_row_rect(int screen, int row)
{
    Rect p = ui_panel(screen), r = { 0, 0, 0, 0 };
    int n = ui_rows(screen);
    if (row < 0 || row >= n) return r;
    if (button_strip(screen)) {
        int gap = 12, bh = ui_layout_scale() == 2 ? 34 : 28;
        int bw = (p.w - 48 - gap * (n - 1)) / n;
        if (bw > 190) bw = 190;
        int total = bw * n + gap * (n - 1);
        r.x = p.x + (p.w - total) / 2 + row * (bw + gap);
        r.y = p.y + p.h - bh - 14;
        r.w = bw;
        r.h = bh;
        return r;
    }
    int rh = row_h(screen);
    r.x = p.x + (screen == SCR_TITLE ? 8 : 24);
    r.w = p.w - (screen == SCR_TITLE ? 16 : 48);
    r.y = p.y + header_h(screen) + (screen == SCR_TITLE ? 8 : 0) + row * rh;
    r.h = rh - 3;
    return r;
}

bool ui_row_is_button(int screen, int row)
{
    switch (screen) {
    case SCR_TITLE: case SCR_HELP: case SCR_RECORDS: case SCR_BRIEFING: case SCR_CAMPAIGN:
        return true;
    case SCR_SETUP: return row >= START_ROW;
    case SCR_SETTINGS: return row == SETTING_BACK;
    default: return false;
    }
}

const char *ui_seat_name(int seat, char *buf, size_t n)
{
    if (seat == SEAT_OFF) snprintf(buf, n, "Off");
    else if (seat == SEAT_HUMAN) snprintf(buf, n, "Human");
    else if (seat == SEAT_RANDOM) snprintf(buf, n, "CPU: Random");
    else if (seat - SEAT_CPU == STRAT_NEURAL) snprintf(buf, n, "CPU: Neural");
    else snprintf(buf, n, "CPU: %s", AI_STRATEGIES[seat - SEAT_CPU].name);
    return buf;
}

const char *ui_row_label(int screen, int row, char *buf, size_t n)
{
    static const char *const TITLE[TITLE_ROWS] = {
        "Campaign", "Skirmish & Hot-seat", "Watch a Demo", "How to Play", "Records",
        "Settings", "Quit" };
    static const char *const SETUP[START_ROWS] = {
        "Player 1", "Player 2", "Player 3", "Player 4", "World", "Wind", "Weather",
        "Thunderstorms", "Damage", "Wall bounce", "CPU skill", "Series", "START", "Back" };
    static const char *const SETTINGS[SETTING_ROWS] = {
        "Master volume", "Music", "Sound", "Screen shake", "Particles", "Backdrop",
        "Mouse aiming", "Aim guide", "CPU speed", "Back" };
    buf[0] = '\0';
    switch (screen) {
    case SCR_TITLE: snprintf(buf, n, "%s", TITLE[row]); break;
    case SCR_SETUP: snprintf(buf, n, "%s", SETUP[row]); break;
    case SCR_SETTINGS: snprintf(buf, n, "%s", SETTINGS[row]); break;
    case SCR_HELP: snprintf(buf, n, "%s", row == 0 ? "< Prev" : row == 1 ? "Next >" : "Back"); break;
    case SCR_RECORDS: snprintf(buf, n, "Back"); break;
    case SCR_BRIEFING: snprintf(buf, n, "%s", row == 0 ? "Deploy" : "Back"); break;
    case SCR_CAMPAIGN:
        if (row < CAMPAIGN_BATTLES) snprintf(buf, n, "%2d  %s", row + 1, BATTLES[row].name);
        else if (row == CAMPAIGN_BATTLES)
            snprintf(buf, n, "%s", confirmNewCampaign ? "Erase progress? Press again" : "New campaign");
        else snprintf(buf, n, "Back");
        break;
    default: break;
    }
    return buf;
}

static const char *on_off(bool v) { return v ? "On" : "Off"; }

const char *ui_row_value(int screen, int row, char *buf, size_t n)
{
    const Settings *s = &G.settings;
    buf[0] = '\0';
    if (screen == SCR_SETUP) {
        if (row < MAX_PLAYERS) return ui_seat_name(s->seat[row], buf, n);
        switch (row) {
        case SETUP_BIOME: snprintf(buf, n, "%s", BIOME_SETTING_NAMES[s->terrain]); break;
        case SETUP_WIND: snprintf(buf, n, "%s", SETTING_NAMES[s->wind]); break;
        case SETUP_PRECIP: snprintf(buf, n, "%s", SETTING_NAMES[s->precip]); break;
        case SETUP_STORMS: snprintf(buf, n, "%s", s->storms == 0 ? "Off" : s->storms == 1 ? "On" : "Sometimes"); break;
        case SETUP_DAMAGE: snprintf(buf, n, "%d.%dx", s->damage / 10, s->damage % 10); break;
        case SETUP_BOUNCE: snprintf(buf, n, "%s", on_off(s->wallBounce)); break;
        case SETUP_CPU: snprintf(buf, n, "%s", DIFF_NAMES[s->cpuLevel]); break;
        case SETUP_SERIES:
            if (s->series == 0) snprintf(buf, n, "Endless");
            else snprintf(buf, n, "%d match%s", s->series, s->series == 1 ? "" : "es");
            break;
        default: break;
        }
    } else if (screen == SCR_SETTINGS) {
        switch (row) {
        case SETTING_VOLUME: snprintf(buf, n, "%d", s->volume); break;
        case SETTING_MUSIC: snprintf(buf, n, "%d", s->music); break;
        case SETTING_SOUND: snprintf(buf, n, "%s", s->muted ? "Muted" : "On"); break;
        case SETTING_SHAKE: snprintf(buf, n, "%s", on_off(s->shake)); break;
        case SETTING_PARTICLES: snprintf(buf, n, "%s", s->fullParticles ? "Full" : "Light"); break;
        case SETTING_BACKDROP:
            snprintf(buf, n, "%s", s->backdrop == BACKDROP_AUTO ? "Auto" : s->backdrop == BACKDROP_ART ? "Painted" : "Plain");
            break;
        case SETTING_MOUSE: snprintf(buf, n, "%s", on_off(s->mouse)); break;
        case SETTING_GUIDE: snprintf(buf, n, "%s", on_off(s->aimGuide)); break;
        case SETTING_CPU_SPEED: snprintf(buf, n, "%s", s->fastAI ? "Fast" : "Normal"); break;
        default: break;
        }
    } else if (screen == SCR_CAMPAIGN && row < CAMPAIGN_BATTLES) {
        if (row >= G.records.campaignReached) snprintf(buf, n, "locked");
        else {
            int st = G.records.stars[row];
            snprintf(buf, n, "%s  %c%c%c", BIOMES[BATTLES[row].biome].name,
                     st > 0 ? '*' : '.', st > 1 ? '*' : '.', st > 2 ? '*' : '.');
        }
    }
    return buf;
}

static int wrapi(int v, int lo, int hi)
{
    int span = hi - lo + 1;
    return lo + ((v - lo) % span + span) % span;
}

void ui_change(int screen, int row, int dir)
{
    Settings *s = &G.settings;
    if (!dir) return;
    if (screen == SCR_SETUP) {
        if (row < MAX_PLAYERS) {
            int lo = row == 0 ? SEAT_HUMAN : SEAT_OFF;
            s->seat[row] = wrapi(s->seat[row] + dir, lo, SEAT_CPU + STRAT_COUNT - 1);
        } else switch (row) {
        case SETUP_BIOME: s->terrain = wrapi(s->terrain + dir, 0, BIOME_COUNT); break;
        case SETUP_WIND: s->wind = wrapi(s->wind + dir, 0, SET_STRONG); break;
        case SETUP_PRECIP: s->precip = wrapi(s->precip + dir, 0, SET_STRONG); break;
        case SETUP_STORMS: s->storms = wrapi(s->storms + dir, 0, 2); break;
        case SETUP_DAMAGE: s->damage = wrapi(s->damage / 5 + dir, 1, 4) * 5; break;
        case SETUP_BOUNCE: s->wallBounce = !s->wallBounce; break;
        case SETUP_CPU: {
            int at = 0;
            for (int i = 0; i < DIFF_COUNT; i++) if (DIFF_ORDER[i] == s->cpuLevel) at = i;
            s->cpuLevel = DIFF_ORDER[wrapi(at + dir, 0, DIFF_COUNT - 1)];
            break;
        }
        case SETUP_SERIES: {
            static const int SERIES[6] = { 1, 3, 5, 7, 10, 0 };
            int at = 2;
            for (int i = 0; i < 6; i++) if (SERIES[i] == s->series) at = i;
            s->series = SERIES[wrapi(at + dir, 0, 5)];
            break;
        }
        default: return;
        }
    } else if (screen == SCR_SETTINGS) {
        switch (row) {
        case SETTING_VOLUME: s->volume = s->volume + dir < 0 ? 0 : s->volume + dir > 10 ? 10 : s->volume + dir; break;
        case SETTING_MUSIC: s->music = s->music + dir < 0 ? 0 : s->music + dir > 10 ? 10 : s->music + dir; break;
        case SETTING_SOUND: s->muted = !s->muted; break;
        case SETTING_SHAKE: s->shake = !s->shake; break;
        case SETTING_PARTICLES: s->fullParticles = !s->fullParticles; break;
        case SETTING_BACKDROP: s->backdrop = wrapi(s->backdrop + dir, 0, BACKDROP_COUNT - 1); break;
        case SETTING_MOUSE: s->mouse = !s->mouse; break;
        case SETTING_GUIDE: s->aimGuide = !s->aimGuide; break;
        case SETTING_CPU_SPEED: s->fastAI = !s->fastAI; break;
        default: return;
        }
        profile_apply_settings();
    } else {
        return;
    }
    save_soon();
    sound_play(SFX_MENU_MOVE, 0.5f, 1.3f);
}

/* ---------- screens ---------- */
void ui_open(int screen)
{
    if (screen != G.screen) G.prevScreen = G.screen;
    G.screen = screen;
    G.hover = -1;
    confirmNewCampaign = false;
    if (screen == SCR_CAMPAIGN) {
        int reached = G.records.campaignReached;
        G.menuCursor[SCR_CAMPAIGN] = reached > 0 ? reached - 1 : 0;
        if (G.menuCursor[SCR_CAMPAIGN] >= CAMPAIGN_BATTLES) G.menuCursor[SCR_CAMPAIGN] = CAMPAIGN_BATTLES - 1;
    }
    if (screen == SCR_BRIEFING) G.menuCursor[SCR_BRIEFING] = 0;
    if (screen == SCR_HELP) G.menuCursor[SCR_HELP] = 1;      /* Next */
    if (screen == SCR_TITLE || (screen != SCR_NONE && G.gameState == GS_START)) sound_music(MUSIC_MENU);
}

void ui_back(void)
{
    if (G.gameState == GS_PAUSED) {        /* help or settings over the pause menu */
        G.screen = SCR_NONE;
        blip();
        return;
    }
    switch (G.screen) {
    case SCR_TITLE:
        G.menuCursor[SCR_TITLE] = TITLE_QUIT;   /* Esc selects Quit; never quits */
        blip();
        return;
    case SCR_BRIEFING: ui_open(SCR_CAMPAIGN); break;
    default: ui_open(SCR_TITLE); break;
    }
    blip();
}

void ui_apply_setup(void)
{
    const Settings *s = &G.settings;
    for (int i = 0; i < MAX_PLAYERS; i++) {
        int seat = s->seat[i];
        if (i == 0 && seat == SEAT_OFF) seat = SEAT_HUMAN;
        G.pEnabled[i] = seat != SEAT_OFF;
        G.pHuman[i] = seat == SEAT_HUMAN;
        G.pStrategy[i] = seat >= SEAT_CPU ? seat - SEAT_CPU : -1;
    }
    G.terrainSetting = s->terrain;
    G.windSetting = s->wind;
    G.precipSetting = s->precip;
    G.stormSetting = s->storms;
    G.damageMultiplier = (float)s->damage / 10.0f;
    G.wallBounce = s->wallBounce;
    G.cpuLevel = s->cpuLevel;
    G.seriesLength = s->series;
    G.randomBiomes = BIOME_COUNT;
}

static void start_skirmish(void)
{
    ui_apply_setup();
    G.mode = MODE_SKIRMISH;
    game_start_from_menu();
    if (G.gameState == GS_START) {
        deny();
        game_set_banner("Seat at least two tanks", 0xf87171, 1500);
    } else {
        chime();
    }
}

void ui_start_demo(void)
{
    G.mode = MODE_DEMO;
    int tanks = 2 + rand() % 2;
    for (int i = 0; i < MAX_PLAYERS; i++) {
        G.pEnabled[i] = i < tanks;
        G.pHuman[i] = false;
        G.pStrategy[i] = -1;
    }
    G.terrainSetting = 0;
    G.windSetting = SET_RANDOM;
    G.precipSetting = SET_RANDOM;
    G.stormSetting = 2;
    G.damageMultiplier = 1.0f;
    G.wallBounce = true;
    G.cpuLevel = DIFF_HARD;
    G.seriesLength = 0;
    G.randomBiomes = BIOME_COUNT;
    game_start_from_menu();
    G.idleMs = 0;
}

void ui_stop_demo(void)
{
    if (G.mode != MODE_DEMO) return;
    game_reset_to_start();
    G.mode = MODE_SKIRMISH;
    ui_open(SCR_TITLE);
    G.idleMs = 0;
}

void ui_activate(int screen, int row)
{
    switch (screen) {
    case SCR_TITLE:
        chime();
        switch (row) {
        case TITLE_CAMPAIGN: ui_open(SCR_CAMPAIGN); break;
        case TITLE_SKIRMISH: ui_open(SCR_SETUP); break;
        case TITLE_DEMO: ui_start_demo(); break;
        case TITLE_HELP: G.helpPage = 0; ui_open(SCR_HELP); break;
        case TITLE_RECORDS: ui_open(SCR_RECORDS); break;
        case TITLE_SETTINGS: ui_open(SCR_SETTINGS); break;
        case TITLE_QUIT: G.quit = true; break;
        default: break;
        }
        return;
    case SCR_SETUP:
        if (row == START_ROW) start_skirmish();
        else if (row == QUIT_ROW) ui_back();
        else ui_change(screen, row, 1);
        return;
    case SCR_SETTINGS:
        if (row == SETTING_BACK) ui_back();
        else ui_change(screen, row, 1);
        return;
    case SCR_HELP:
        if (row == 2) { ui_back(); return; }
        G.helpPage = wrapi(G.helpPage + (row == 0 ? -1 : 1), 0, HELP_PAGES - 1);
        blip();
        return;
    case SCR_RECORDS: ui_back(); return;
    case SCR_BRIEFING:
        if (row == 0) {
            chime();
            campaign_start_battle(G.briefingBattle);
        } else {
            ui_back();
        }
        return;
    case SCR_CAMPAIGN:
        if (row < CAMPAIGN_BATTLES) {
            if (row >= G.records.campaignReached) { deny(); return; }
            G.briefingBattle = row;
            chime();
            ui_open(SCR_BRIEFING);
        } else if (row == CAMPAIGN_BATTLES) {
            if (!confirmNewCampaign) { confirmNewCampaign = true; blip(); return; }
            confirmNewCampaign = false;
            memset(G.records.stars, 0, sizeof G.records.stars);
            G.records.campaignReached = 1;
            G.records.campaignDone = false;
            campaign_new();
            G.menuCursor[SCR_CAMPAIGN] = 0;
            save_soon();
            chime();
        } else {
            ui_back();
        }
        return;
    default: return;
    }
}

void ui_handle_key(int key)
{
    int s = G.screen;
    int n = ui_rows(s);
    int *cur = cursor_of(s);
    if (n > 0 && (*cur < 0 || *cur >= n)) *cur = 0;
    if (s == SCR_HELP) {
        if (key == KEY_LEFT || key == KEY_PGUP) { ui_activate(s, 0); return; }
        if (key == KEY_RIGHT || key == KEY_PGDN || key == ' ') { ui_activate(s, 1); return; }
        if (key == KEY_ESC || key == KEY_BACKSPACE || key == KEY_F1) { ui_back(); return; }
        if (key == KEY_ENTER) { ui_activate(s, *cur); return; }
        if (key == KEY_TAB) { *cur = (*cur + 1) % n; blip(); }
        return;
    }
    if (s == SCR_CAMPAIGN && key != KEY_ENTER && key != ' ') confirmNewCampaign = false;
    switch (key) {
    case KEY_UP: case KEY_SHIFT_UP: case KEY_BACKTAB:
        *cur = (*cur + n - 1) % n;
        blip();
        return;
    case KEY_DOWN: case KEY_SHIFT_DOWN: case KEY_TAB:
        *cur = (*cur + 1) % n;
        blip();
        return;
    case KEY_LEFT: case KEY_SHIFT_LEFT:
        if (button_strip(s)) { *cur = (*cur + n - 1) % n; blip(); }
        else ui_change(s, *cur, -1);
        return;
    case KEY_RIGHT: case KEY_SHIFT_RIGHT:
        if (button_strip(s)) { *cur = (*cur + 1) % n; blip(); }
        else ui_change(s, *cur, 1);
        return;
    case KEY_ESC: case KEY_BACKSPACE:
        if (s == SCR_SETUP) {                 /* Esc selects Back, as it always selected QUIT */
            if (*cur != QUIT_ROW) { *cur = QUIT_ROW; blip(); return; }
        }
        ui_back();
        return;
    case KEY_ENTER:
        ui_activate(s, *cur);
        return;
    case ' ':
        if (s == SCR_SETUP && *cur < START_ROW) ui_change(s, *cur, 1);
        else ui_activate(s, *cur);
        return;
    case 's': case 'S':
        if (s == SCR_SETUP) start_skirmish();
        return;
    case KEY_F1:
        if (s != SCR_HELP && G.gameState == GS_START) { G.helpPage = 0; ui_open(SCR_HELP); }
        return;
    default: break;
    }
}

/* ---------- in-match input ---------- */
static void open_pause(void)
{
    G.pauseFrom = G.gameState;
    G.gameState = GS_PAUSED;
    G.pauseCursor = PAUSE_RESUME;
    G.screen = SCR_NONE;
    G.showWeaponPicker = false;
    mouseAiming = false;
    sound_play(SFX_MENU_SELECT, 0.6f, 1);
}

static int fireable_index(int w)
{
    for (int i = 0; i < FIREABLE_COUNT; i++) if (FIREABLE[i] == w) return i;
    return 0;
}

static void cycle_weapon(int dir)
{
    int cur = fireable_index(G.currentWeapon);
    for (int i = 1; i <= FIREABLE_COUNT; i++) {
        int w = FIREABLE[((cur + dir * i) % FIREABLE_COUNT + FIREABLE_COUNT) % FIREABLE_COUNT];
        if (WEAPONS[w].unlimited || game_player_ammo(G.currentPlayer, w) > 0) {
            game_select_weapon(w);
            return;
        }
    }
}

static const int HOTKEYS[10] = { W_NORMAL, W_MISSILE, W_BIG, W_TRIPLE, W_BOUNCY,
                                 W_DIGGER, W_NAPALM, W_DIRT, W_MIRV, W_NUKE };

static void aim(Tank *t, float dAngle, float dPower)
{
    t->angle = clampf(t->angle + dAngle, 0, 180);
    t->power = clampf(t->power + dPower, 10, t->maxPower);
}

static void picker_key(int key)
{
    int c = G.pickerCursor;
    switch (key) {
    case KEY_LEFT: c = (c + FIREABLE_COUNT - 1) % FIREABLE_COUNT; break;
    case KEY_RIGHT: c = (c + 1) % FIREABLE_COUNT; break;
    case KEY_UP: c = (c + FIREABLE_COUNT - 5) % FIREABLE_COUNT; break;
    case KEY_DOWN: c = (c + 5) % FIREABLE_COUNT; break;
    case KEY_ENTER: case ' ': {
        int w = FIREABLE[c];
        if (WEAPONS[w].unlimited || game_player_ammo(G.currentPlayer, w) > 0) {
            game_select_weapon(w);
            G.showWeaponPicker = false;
            chime();
        } else {
            deny();
        }
        return;
    }
    case KEY_ESC: case 'w': case 'W': case KEY_TAB:
        G.showWeaponPicker = false;
        blip();
        return;
    default: return;
    }
    G.pickerCursor = c;
    blip();
}

static void handle_key_playing(int key)
{
    if (!game_human_turn()) return;
    if (G.showWeaponPicker) { picker_key(key); return; }
    Tank *tank = &G.tanks[G.currentPlayer];
    int weaponBefore = G.currentWeapon;
    switch (key) {
    case KEY_LEFT: aim(tank, 1, 0); break;
    case KEY_RIGHT: aim(tank, -1, 0); break;
    case KEY_UP: aim(tank, 0, 1); break;
    case KEY_DOWN: aim(tank, 0, -1); break;
    case KEY_SHIFT_LEFT: aim(tank, 5, 0); break;
    case KEY_SHIFT_RIGHT: aim(tank, -5, 0); break;
    case KEY_SHIFT_UP: aim(tank, 0, 5); break;
    case KEY_SHIFT_DOWN: aim(tank, 0, -5); break;
    case ' ': case KEY_ENTER: game_fire(); break;
    case KEY_TAB: case ']': case 'e': case 'E': cycle_weapon(1); break;
    case KEY_BACKTAB: case '[': case 'q': case 'Q': cycle_weapon(-1); break;
    case 'w': case 'W':
        G.showWeaponPicker = true;
        G.pickerCursor = fireable_index(G.currentWeapon);
        blip();
        break;
    case 'a': case 'A':
        if (!game_drive(-1)) deny(); else for (int i = 0; i < 3; i++) game_drive(-1);
        break;
    case 'd': case 'D':
        if (!game_drive(1)) deny(); else for (int i = 0; i < 3; i++) game_drive(1);
        break;
    case 'h': case 'H': case 'r': case 'R':
        if (!game_use_repair()) deny();
        break;
    default:
        if (key >= '0' && key <= '9') game_select_weapon(HOTKEYS[key == '0' ? 9 : key - '1']);
        break;
    }
    if (G.currentWeapon != weaponBefore) sound_play(SFX_MENU_MOVE, 0.4f, 1.4f);
}

static int store_tab_count(int tab)
{
    if (tab == TAB_UPGRADES) return UPG_COUNT;
    int n = 0;
    for (int i = 0; i < STORE_ITEMS; i++)
        if ((WEAPONS[STORE_ORDER[i]].isItem ? TAB_ITEMS : TAB_WEAPONS) == tab) n++;
    return n;
}

int ui_store_count(void) { return store_tab_count(G.storeTab); }

int ui_store_item(int index)
{
    if (G.storeTab == TAB_UPGRADES) return index >= 0 && index < UPG_COUNT ? -1 - index : W_NORMAL;
    int n = 0;
    for (int i = 0; i < STORE_ITEMS; i++) {
        int w = STORE_ORDER[i];
        if ((WEAPONS[w].isItem ? TAB_ITEMS : TAB_WEAPONS) != G.storeTab) continue;
        if (n++ == index) return w;
    }
    return W_NORMAL;
}

static void store_buy(int index)
{
    int item = ui_store_item(index), p = G.storePlayer;
    bool ok = item < 0 ? game_buy_upgrade(p, -1 - item) : game_store_buy(p, item);
    if (ok) sound_play(SFX_BUY, 0.6f, 1);
    else deny();
}

static void store_refund(int index)
{
    int item = ui_store_item(index), p = G.storePlayer;
    bool ok;
    if (item < 0) {
        int u = -1 - item;
        ok = G.upgrades[p][u] > G.upgBase[p][u];
        if (ok) {
            G.upgrades[p][u]--;
            int cost = UPGRADES[u].cost[G.upgrades[p][u]];
            G.wallets[p] += cost;
            G.upgSpent[p] -= cost;
        }
    } else {
        ok = game_store_refund(p, item);
    }
    if (ok) sound_play(SFX_MENU_MOVE, 0.5f, 0.8f);
}

static void store_tab(int dir)
{
    G.storeTab = wrapi(G.storeTab + dir, 0, TAB_COUNT - 1);
    G.storeCursor = 0;
    blip();
}

static void store_done(void)
{
    chime();
    game_store_confirm();
}

static void handle_key_store(int key)
{
    int n = ui_store_count();
    if (G.storeCursor >= n) G.storeCursor = 0;
    switch (key) {
    case KEY_UP: case KEY_SHIFT_UP: G.storeCursor = (G.storeCursor + n - 1) % n; blip(); break;
    case KEY_DOWN: case KEY_SHIFT_DOWN: G.storeCursor = (G.storeCursor + 1) % n; blip(); break;
    case KEY_RIGHT: case '+': case '=': case ' ': store_buy(G.storeCursor); break;
    case KEY_LEFT: case '-': case KEY_BACKSPACE: store_refund(G.storeCursor); break;
    case KEY_TAB: case KEY_PGDN: case ']': store_tab(1); break;
    case KEY_BACKTAB: case KEY_PGUP: case '[': store_tab(-1); break;
    case '1': case '2': case '3': G.storeTab = key - '1'; G.storeCursor = 0; blip(); break;
    case 'z': case 'Z': game_store_reset(); sound_play(SFX_MENU_MOVE, 0.5f, 0.7f); break;
    case KEY_ENTER: case 's': case 'S': store_done(); break;
    default: break;
    }
}

static void gameover_choose(int row)
{
    chime();
    if (row == GAMEOVER_NEXT) {
        if (G.mode == MODE_CAMPAIGN) {
            if (G.lastWinnerId == 0) {
                game_reset_to_start();
                ui_open(SCR_CAMPAIGN);
            } else {
                campaign_start_battle(G.campaignBattle);
            }
        } else {
            game_next_round();
        }
    } else if (row == GAMEOVER_MENU) {
        bool campaign = G.mode == MODE_CAMPAIGN;
        game_reset_to_start();
        if (campaign) ui_open(SCR_CAMPAIGN);
        else ui_open(SCR_TITLE);
    } else {
        G.quit = true;
    }
}

/* Only Enter confirms in the game-over and pause menus: Space fires in play,
 * and a late press must not choose for you. */
static void handle_key_gameover(int key)
{
    G.autoplayTimer = 0;                  /* any key: stay on this menu */
    if (key == KEY_UP || key == KEY_DOWN) {
        G.gameoverCursor = (G.gameoverCursor + GAMEOVER_ROWS + (key == KEY_UP ? -1 : 1)) % GAMEOVER_ROWS;
        blip();
        return;
    }
    if (key == KEY_ESC) { gameover_choose(GAMEOVER_MENU); return; }
    if (key == KEY_ENTER) gameover_choose(G.gameoverCursor);
}

static void pause_choose(int choice)
{
    sound_play(SFX_MENU_SELECT, 0.6f, 1);
    switch (choice) {
    case PAUSE_RESUME: G.gameState = G.pauseFrom; G.screen = SCR_NONE; break;
    case PAUSE_HELP: G.helpPage = 0; G.screen = SCR_HELP; G.menuCursor[SCR_HELP] = 1; break;
    case PAUSE_SETTINGS: G.screen = SCR_SETTINGS; G.menuCursor[SCR_SETTINGS] = 0; break;
    case PAUSE_MENU: {
        bool campaign = G.mode == MODE_CAMPAIGN;
        game_reset_to_start();
        ui_open(campaign ? SCR_CAMPAIGN : SCR_TITLE);
        break;
    }
    default: G.quit = true; break;
    }
}

static void handle_key_paused(int key)
{
    if (G.screen != SCR_NONE) { ui_handle_key(key); return; }
    if (key == KEY_UP || key == KEY_DOWN) {
        G.pauseCursor = (G.pauseCursor + PAUSE_ROWS + (key == KEY_UP ? -1 : 1)) % PAUSE_ROWS;
        blip();
        return;
    }
    int choice = key == KEY_ESC || key == 'p' || key == 'P' ? PAUSE_RESUME
               : key == KEY_ENTER ? G.pauseCursor : key == KEY_F1 ? PAUSE_HELP : -1;
    if (choice >= 0) pause_choose(choice);
}

void game_handle_key(int key)
{
    G.idleMs = 0;
    if (G.mode == MODE_DEMO && G.gameState != GS_START) {   /* any key ends the demo */
        ui_stop_demo();
        return;
    }
    if ((key == 'm' || key == 'M') && !(G.gameState == GS_START && G.screen == SCR_SETUP)) {
        G.settings.muted = !G.settings.muted;
        profile_apply_settings();
        sound_play(SFX_MENU_SELECT, 0.7f, 1);
        save_soon();
        return;
    }
    /* The game is left through a menu's Quit (or Ctrl+C); Esc or P pauses. */
    bool inMatch = G.gameState == GS_STORE || G.gameState == GS_PLAYING ||
                   G.gameState == GS_ANIMATING || G.gameState == GS_TURN_ENDING;
    if (inMatch && !(G.showWeaponPicker && key == KEY_ESC) &&
        (key == KEY_ESC || key == 'p' || key == 'P' || key == KEY_F1)) {
        open_pause();
        if (key == KEY_F1) pause_choose(PAUSE_HELP);
        return;
    }
    switch (G.gameState) {
    case GS_START: ui_handle_key(key); break;
    case GS_STORE: handle_key_store(key); break;
    case GS_PLAYING: handle_key_playing(key); break;
    case GS_GAMEOVER: handle_key_gameover(key); break;
    case GS_PAUSED: handle_key_paused(key); break;
    default: break;
    }
}

/* ---------- HUD hit areas (shared with render.c) ---------- */
int ui_hud_h(void) { return ui_layout_scale() == 2 ? 64 : 50; }

Rect ui_fire_button(void)
{
    int h = ui_hud_h();
    Rect r = { G.W - 104, G.H - h + 8, 96, h - 16 };
    return r;
}

Rect ui_weapon_button(void)
{
    int h = ui_hud_h();
    Rect r = { 8, G.H - h + 6, ui_layout_scale() == 2 ? 300 : 230, h - 12 };
    return r;
}

Rect ui_picker_cell(int index)
{
    int cols = 5, rows = (FIREABLE_COUNT + cols - 1) / cols;
    int cw = (G.W - 60) / cols, ch = ui_layout_scale() == 2 ? 64 : 48;
    if (cw > 150) cw = 150;
    int totalW = cw * cols, totalH = ch * rows;
    int x0 = (G.W - totalW) / 2, y0 = G.H - ui_hud_h() - totalH - 24;
    if (y0 < 40) y0 = 40;
    Rect r = { x0 + (index % cols) * cw, y0 + (index / cols) * ch, cw - 4, ch - 4 };
    return r;
}

Rect ui_menu_item(int count, int index, int top)
{
    int big = ui_layout_scale() == 2;
    int w = big ? 280 : 220, h = big ? 32 : 24;
    Rect r = { (G.W - w) / 2, top + index * (h + 4), w, h };
    (void)count;
    return r;
}

static Rect store_panel(void)
{
    int big = ui_layout_scale() == 2;
    Rect r;
    r.w = G.W - 24 < (big ? 920 : 780) ? G.W - 24 : (big ? 920 : 780);
    r.h = G.H - 24;
    r.x = (G.W - r.w) / 2;
    r.y = 12;
    return r;
}

Rect ui_store_tab(int tab)
{
    Rect p = store_panel();
    int big = ui_layout_scale() == 2;
    int tw = (p.w - 48) / TAB_COUNT;
    Rect r = { p.x + 24 + tab * tw, p.y + (big ? 62 : 44), tw - 6, big ? 30 : 24 };
    return r;
}

/* The list area sits between the tabs and the detail box at the foot. */
static Rect store_list(void)
{
    Rect p = store_panel(), t = ui_store_tab(0);
    int detail = ui_layout_scale() == 2 ? 96 : 74;
    Rect r = { p.x + 24, t.y + t.h + 8, p.w - 48, 0 };
    r.h = p.y + p.h - detail - r.y;
    return r;
}

Rect ui_store_row(int index)
{
    Rect a = store_list();
    int n = ui_store_count();
    int cols = 1, rh = ui_layout_scale() == 2 ? 30 : 24;
    if (n * rh > a.h) {
        cols = 2;
        int per = (n + 1) / 2;
        rh = a.h / (per > 0 ? per : 1);
        if (rh > 30) rh = 30;
    }
    int per = (n + cols - 1) / cols;
    int cw = a.w / cols;
    Rect r = { a.x + (index / per) * cw, a.y + (index % per) * rh, cw - (cols > 1 ? 6 : 0), rh - 2 };
    return r;
}

Rect ui_store_done(void)
{
    Rect p = store_panel();
    int big = ui_layout_scale() == 2;
    Rect r = { p.x + p.w - (big ? 150 : 120) - 24, p.y + 12, big ? 150 : 120, big ? 34 : 26 };
    return r;
}

/* ---------- mouse ---------- */
static int menu_row_at(int screen, int x, int y)
{
    for (int i = 0; i < ui_rows(screen); i++)
        if (in_rect(ui_row_rect(screen, i), x, y)) return i;
    return -1;
}

int ui_pause_top(void) { return G.H / 2 - (ui_layout_scale() == 2 ? 80 : 60); }

static void mouse_aim(int x, int y)
{
    Tank *t = &G.tanks[G.currentPlayer];
    float dx = (float)x - t->x, dy = (t->y - TANK_HEIGHT / 2.0f) - (float)y;
    float ang = atan2f(dy, dx) * 180.0f / (float)M_PI;
    if (ang < 0) ang = dx < 0 ? 180 : 0;
    float reach = fminf((float)G.W, (float)G.H) * 0.45f;
    t->angle = clampf(roundf(ang), 0, 180);
    t->power = clampf(roundf(sqrtf(dx * dx + dy * dy) / reach * 100.0f), 10, t->maxPower);
}

void ui_mouse(int x, int y, int button, int action, int wheel)
{
    G.pointerX = x;
    G.pointerY = y;
    G.idleMs = 0;
    if (!G.settings.mouse || (action == MOUSE_WHEEL && !wheel)) return;
    if (action == MOUSE_PRESS) G.pointerDown = true;
    if (action == MOUSE_RELEASE) G.pointerDown = false;
    bool press = action == MOUSE_PRESS && button == MOUSE_LEFT;
    bool rpress = action == MOUSE_PRESS && button == MOUSE_RIGHT;

    if (G.mode == MODE_DEMO && G.gameState != GS_START) {
        if (press || rpress) ui_stop_demo();
        return;
    }

    int screen = G.gameState == GS_START || (G.gameState == GS_PAUSED && G.screen != SCR_NONE) ? G.screen : SCR_NONE;
    if (screen != SCR_NONE) {
        int row = menu_row_at(screen, x, y);
        G.hover = row;
        if (action == MOUSE_MOVE && row >= 0 && *cursor_of(screen) != row) *cursor_of(screen) = row;
        if (action == MOUSE_WHEEL && row >= 0 && !ui_row_is_button(screen, row)) {
            ui_change(screen, row, wheel < 0 ? 1 : -1);
            return;
        }
        if (rpress) { ui_back(); return; }
        if (!press) return;
        if (row < 0) {
            if (screen == SCR_HELP) ui_activate(screen, 1);
            return;
        }
        *cursor_of(screen) = row;
        if (ui_row_is_button(screen, row)) {
            ui_activate(screen, row);
        } else {
            Rect r = ui_row_rect(screen, row);
            ui_change(screen, row, x < r.x + r.w * 2 / 3 ? -1 : 1);
        }
        return;
    }

    switch (G.gameState) {
    case GS_STORE: {
        if (action == MOUSE_WHEEL) {
            int n = ui_store_count();
            G.storeCursor = (G.storeCursor + (wheel < 0 ? n - 1 : 1)) % n;
            return;
        }
        for (int t = 0; t < TAB_COUNT; t++)
            if (press && in_rect(ui_store_tab(t), x, y)) { G.storeTab = t; G.storeCursor = 0; blip(); return; }
        if (press && in_rect(ui_store_done(), x, y)) { store_done(); return; }
        for (int i = 0; i < ui_store_count(); i++) {
            Rect r = ui_store_row(i);
            if (!in_rect(r, x, y)) continue;
            G.storeCursor = i;
            if (rpress) store_refund(i);
            else if (press) {
                if (x >= r.x + r.w - 32) store_buy(i);
                else if (x >= r.x + r.w - 64) store_refund(i);
            }
            return;
        }
        return;
    }
    case GS_PAUSED:
        for (int i = 0; i < PAUSE_ROWS; i++)
            if (in_rect(ui_menu_item(PAUSE_ROWS, i, ui_pause_top()), x, y)) {
                G.pauseCursor = i;
                if (press) pause_choose(i);
                return;
            }
        if (rpress) pause_choose(PAUSE_RESUME);
        return;
    case GS_GAMEOVER:
        for (int i = 0; i < GAMEOVER_ROWS; i++)
            if (in_rect(ui_menu_item(GAMEOVER_ROWS, i, ui_gameover_top()), x, y)) {
                if (action == MOUSE_MOVE || press) G.autoplayTimer = 0;
                G.gameoverCursor = i;
                if (press) gameover_choose(i);
                return;
            }
        return;
    case GS_PLAYING: case GS_ANIMATING: case GS_TURN_ENDING:
        break;
    default:
        return;
    }

    if (!game_human_turn()) { mouseAiming = false; return; }
    if (action == MOUSE_WHEEL) { cycle_weapon(wheel < 0 ? -1 : 1); return; }
    if (G.showWeaponPicker) {
        for (int i = 0; i < FIREABLE_COUNT; i++)
            if (in_rect(ui_picker_cell(i), x, y)) {
                G.pickerCursor = i;
                if (press) picker_key(KEY_ENTER);
                return;
            }
        if (press || rpress) { G.showWeaponPicker = false; blip(); }
        return;
    }
    if (press && in_rect(ui_fire_button(), x, y)) { game_fire(); return; }
    if (press && in_rect(ui_weapon_button(), x, y)) {
        G.showWeaponPicker = true;
        G.pickerCursor = fireable_index(G.currentWeapon);
        blip();
        return;
    }
    if (rpress) { game_fire(); return; }
    if (press && y < G.H - ui_hud_h()) { mouseAiming = true; mouse_aim(x, y); return; }
    if (action == MOUSE_MOVE && mouseAiming && G.pointerDown) { mouse_aim(x, y); return; }
    if (action == MOUSE_RELEASE) mouseAiming = false;
}

/* ---------- gamepad ---------- */
void ui_pad(unsigned pressed, unsigned held, int axisX, int axisY)
{
    (void)held;
    padX = axisX;
    padY = axisY;
    if (!pressed) return;
    G.idleMs = 0;
    if (G.mode == MODE_DEMO && G.gameState != GS_START) { ui_stop_demo(); return; }
    bool play = G.gameState == GS_PLAYING;
    if (pressed & PAD_START) {
        if (G.gameState == GS_PAUSED) game_handle_key(KEY_ESC);
        else if (G.gameState == GS_STORE) store_done();
        else if (play || G.gameState == GS_ANIMATING || G.gameState == GS_TURN_ENDING) game_handle_key('p');
        else game_handle_key(KEY_ENTER);
        return;
    }
    if (play && !G.showWeaponPicker) {
        /* the stick aims continuously in ui_tick; buttons act */
        if (pressed & PAD_A) game_handle_key(' ');
        if (pressed & PAD_RB) game_handle_key(KEY_TAB);
        if (pressed & PAD_LB) game_handle_key(KEY_BACKTAB);
        if (pressed & PAD_Y) game_handle_key('w');
        if (pressed & PAD_X) game_handle_key('h');
        return;
    }
    if (G.gameState == GS_STORE) {
        if (pressed & PAD_RB) game_handle_key(KEY_TAB);
        if (pressed & PAD_LB) game_handle_key(KEY_BACKTAB);
    }
    if (pressed & PAD_UP) game_handle_key(KEY_UP);
    if (pressed & PAD_DOWN) game_handle_key(KEY_DOWN);
    if (pressed & PAD_LEFT) game_handle_key(KEY_LEFT);
    if (pressed & PAD_RIGHT) game_handle_key(KEY_RIGHT);
    if (pressed & PAD_A) game_handle_key(G.gameState == GS_STORE ? KEY_RIGHT : KEY_ENTER);
    if (pressed & PAD_B) {
        if (G.gameState == GS_STORE) game_handle_key(KEY_LEFT);
        else if (G.showWeaponPicker) game_handle_key(KEY_ESC);
        else if (G.gameState == GS_PAUSED && G.screen == SCR_NONE) game_handle_key(KEY_ESC);
        else game_handle_key(KEY_ESC);
    }
}

/* ---------- per-frame ---------- */
void ui_tick(float ms)
{
    /* held arrows (when the terminal reports releases) and the stick aim
     * smoothly: slow for the first moments, then faster */
    static const int KEYS[4] = { KEY_LEFT, KEY_RIGHT, KEY_UP, KEY_DOWN };
    bool releases = term_has_release_events();
    for (int i = 0; i < 4; i++) {
        bool down = releases && term_key_down(KEYS[i]);
        if (i == 0 && padX < -12000) down = true;
        if (i == 1 && padX > 12000) down = true;
        if (i == 2 && padY < -12000) down = true;
        if (i == 3 && padY > 12000) down = true;
        holdMs[i] = down ? holdMs[i] + ms : 0;
    }
    if (game_human_turn() && !G.showWeaponPicker) {
        Tank *t = &G.tanks[G.currentPlayer];
        for (int i = 0; i < 4; i++) {
            if (holdMs[i] < 180) continue;
            float rate = holdMs[i] < 900 ? 24.0f : 70.0f;      /* units per second */
            float d = rate * ms / 1000.0f;
            if (i == 0) aim(t, d, 0);
            else if (i == 1) aim(t, -d, 0);
            else if (i == 2) aim(t, 0, d);
            else aim(t, 0, -d);
        }
        bool driving = releases && (term_key_down('a') || term_key_down('d'));
        if (driving) {
            driveHold += ms;
            if (driveHold > 160) {
                int steps = (int)(ms / 25.0f) + 1;
                int dir = term_key_down('a') ? -1 : 1;
                for (int k = 0; k < steps; k++) if (!game_drive(dir)) break;
            }
        } else {
            driveHold = 0;
        }
    }

    if (G.gameState == GS_PLAYING || G.gameState == GS_ANIMATING || G.gameState == GS_TURN_ENDING) {
        static float secondAcc;
        if (G.mode != MODE_DEMO) {
            secondAcc += ms;
            while (secondAcc >= 1000) { secondAcc -= 1000; G.records.seconds++; }
        }
    }

    /* the attract demo: after a quiet spell on the title, and home again */
    if (G.gameState == GS_START && G.screen == SCR_TITLE) {
        G.idleMs += ms;
        if (G.idleMs > DEMO_IDLE_MS) ui_start_demo();
    } else if (G.mode == MODE_DEMO) {
        if (G.matchNumber > DEMO_MATCHES ||
            (G.gameState == GS_GAMEOVER && G.matchNumber == DEMO_MATCHES && G.autoplayTimer < 1500))
            ui_stop_demo();
    } else {
        G.idleMs = 0;
    }
}

/* ---------- hooks ---------- */
void ui_match_start(void)
{
    sound_music(MUSIC_BATTLE);
}

void ui_match_over(void)
{
    if (G.mode == MODE_DEMO) return;
    bool humanWon = G.lastWinnerId >= 0 && !G.tanks[G.lastWinnerId].isAI;
    if (!game_any_human()) return;
    Records *r = &G.records;
    r->matches++;
    if (humanWon) r->wins++;
    for (int i = 0; i < G.numPlayers; i++) {
        if (G.tanks[i].isAI) continue;
        r->kills += (unsigned)G.kills[i];
        r->shots += (unsigned)G.shotsFired[i];
        r->hits += (unsigned)G.shotsHit[i];
        r->damage += (unsigned)G.damageDealt[i];
        if ((unsigned)G.bestHit[i] > r->bestHit) r->bestHit = (unsigned)G.bestHit[i];
    }
    if (G.mode == MODE_SKIRMISH && G.seriesOver) {
        int best = -1, bestWins = -1;
        for (int i = 0; i < G.numPlayers; i++)
            if (G.matchWins[i] > bestWins) { bestWins = G.matchWins[i]; best = i; }
        if (best >= 0 && !G.tanks[best].isAI) r->seriesWins++;
    }
    G.profileDirty = true;
}

int ui_gameover_top(void)
{
    int big = ui_layout_scale() == 2;
    int rows = G.numPlayers > 0 ? G.numPlayers : 2;
    int panelH = (big ? 250 : 190) + rows * (big ? 30 : 24) + GAMEOVER_ROWS * (big ? 36 : 28);
    int top = (G.H - panelH) / 2;
    if (top < 8) top = 8;
    return top + (big ? 230 : 170) + rows * (big ? 30 : 24);
}

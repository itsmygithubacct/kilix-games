/* Screens, menus, turns and animation state. Nothing here touches the
 * terminal: main.c feeds decoded input and elapsed time, draw.c reads the
 * state, and computer moves come back through app_ai_done(). */
#include "gfx.h"

#include <math.h>
#include <stdio.h>
#include <string.h>

/* Item ids, shared by every screen. */
enum {
    ID_RESUME, ID_PLAY, ID_STATS, ID_SETTINGS, ID_HELP, ID_QUIT,
    ID_VARIANT, ID_MODE, ID_OPP, ID_OPP2, ID_YOU, ID_START, ID_BACK,
    ID_MASTER, ID_SFX, ID_MUSIC, ID_ANIM, ID_FX, ID_SHAKE, ID_HINTS,
    ID_RESET, ID_NEXT_PAGE,
    ID_P_RESUME, ID_P_UNDO, ID_P_RESTART, ID_P_SETTINGS, ID_P_MENU, ID_P_QUIT,
    ID_R_NEXT, ID_R_VIEW, ID_R_SETUP, ID_R_MENU,
    ID_YES, ID_NO
};

#define HELP_PAGES 4
#define RESULT_DELAY 1.5
#define MARK_TIME 0.34f

static const char *const MODE_NAMES[MODE_COUNT] = { "VS COMPUTER", "HOT-SEAT", "WATCH" };
static const char *const YOU_NAMES[YOU_COUNT] = { "X (FIRST)", "O (SECOND)", "ALTERNATE" };
static const char *const ANIM_NAMES[ANIM_COUNT] = { "RELAXED", "NORMAL", "BRISK" };
static const char *const FX_NAMES[FX_COUNT] = { "OFF", "LOW", "FULL" };

static void sound(App *a, int cue, float gain, float pitch, float pan)
{
    if (a->sound) a->sound(a, cue, gain, pitch, pan);
}

float anim_speed(const App *a)
{
    static const float k[ANIM_COUNT] = { 0.72f, 1.0f, 1.55f };
    return k[a->set.anim >= 0 && a->set.anim < ANIM_COUNT ? a->set.anim : 1];
}

/* ---------- players ---------- */

int mover_slot(const App *a)
{
    return a->mark[0] == a->pos.to_move ? 0 : 1;
}

bool slot_human(const App *a, int slot)
{
    return a->kind[slot] < 0;
}

const char *slot_name(const App *a, int slot)
{
    if (a->kind[slot] >= 0) return opponent(a->kind[slot])->name;
    if (a->mode == MODE_HOTSEAT) return slot == 0 ? "PLAYER 1" : "PLAYER 2";
    return "YOU";
}

/* ---------- particles and juice ---------- */

static void spawn(App *a, float x, float y, float vx, float vy, float life,
                  float size, uint32_t color, int kind)
{
    if (a->set.particles == FX_OFF) return;
    if (a->part_count >= PARTICLE_MAX) return;
    Particle *p = &a->parts[a->part_count++];
    p->x = x;
    p->y = y;
    p->vx = vx;
    p->vy = vy;
    p->life = 0.0f;
    p->max_life = life;
    p->size = size;
    p->color = color;
    p->kind = kind;
}

static uint32_t mark_color(int mark)
{
    return mark == P_X ? 0xffb050u : 0x5fe6e0u;
}

/* Board units: 0..1 across the board's width and height. */
static void cell_center(const App *a, int cell, float *x, float *y)
{
    const Pos *p = &a->pos;
    int cx = cell % p->w, cy = cell / p->w;
    if (p->variant == VAR_ULTIMATE) {
        /* small boards are separated by gaps; close enough for particles */
        *x = ((float)cx + 0.5f) / 9.0f;
        *y = ((float)cy + 0.5f) / 9.0f;
        return;
    }
    *x = ((float)cx + 0.5f) / (float)p->w;
    *y = ((float)cy + 0.5f) / (float)p->h;
}

static void burst(App *a, int cell, uint32_t color, int count, float speed)
{
    float x, y;
    if (a->set.particles == FX_LOW) count /= 3;
    cell_center(a, cell, &x, &y);
    for (int i = 0; i < count; i++) {
        float ang = gfx_rngf(&a->rng) * 6.2831853f;
        float sp = speed * (0.35f + gfx_rngf(&a->rng));
        spawn(a, x, y, cosf(ang) * sp, sinf(ang) * sp,
              0.35f + gfx_rngf(&a->rng) * 0.45f,
              0.5f + gfx_rngf(&a->rng), color, 0);
    }
    spawn(a, x, y, 0, 0, 0.45f, 1.0f, color, 2);
}

static void win_fireworks(App *a, const WinLine *line, uint32_t color)
{
    int count = a->set.particles == FX_LOW ? 8 : 26;
    for (int i = 0; i < line->n; i++) {
        float x, y;
        if (a->pos.variant == VAR_ULTIMATE) {
            int b = line->cells[i];
            x = ((float)(b % 3) + 0.5f) / 3.0f;
            y = ((float)(b / 3) + 0.5f) / 3.0f;
        } else {
            cell_center(a, line->cells[i], &x, &y);
        }
        for (int j = 0; j < count; j++) {
            float ang = gfx_rngf(&a->rng) * 6.2831853f;
            float sp = 0.25f + gfx_rngf(&a->rng) * 0.55f;
            spawn(a, x, y, cosf(ang) * sp, sinf(ang) * sp - 0.15f,
                  0.6f + gfx_rngf(&a->rng) * 0.8f, 0.7f + gfx_rngf(&a->rng) * 0.8f,
                  j & 1 ? color : 0xfff1c8u, j % 5 == 0 ? 1 : 0);
        }
    }
}

/* ---------- AI port ---------- */

static void ai_cancel(App *a)
{
    if (a->ai.busy && a->ai_cancel) a->ai_cancel(a);
    a->ai.busy = false;
    a->ai.ready = false;
    a->ai.for_hint = false;
}

static void ai_request(App *a, int level, bool for_hint)
{
    uint32_t seed = gfx_rng(&a->rng);
    a->ai.busy = true;
    a->ai.ready = false;
    a->ai.for_hint = for_hint;
    if (a->ai_request) {
        a->ai_request(a, &a->pos, level, seed);
    } else {
        int cell = ai_choose(&a->pos, level, seed, NULL);
        app_ai_done(a, cell);
    }
}

void app_ai_done(App *a, int cell)
{
    if (!a->ai.busy) return;
    a->ai.busy = false;
    if (a->ai.for_hint) {
        a->ai.for_hint = false;
        if (cell >= 0 && pos_legal(&a->pos, cell)) {
            a->hint = cell;
            a->hint_t = 0.0;
        }
        return;
    }
    a->ai.ready = true;
    a->ai.cell = cell;
}

/* ---------- the match ---------- */

static void setup_slots(App *a)
{
    a->variant = a->set.variant;
    a->mode = a->set.mode;
    switch (a->mode) {
    case MODE_HOTSEAT:
        a->kind[0] = a->kind[1] = -1;
        break;
    case MODE_WATCH:
        a->kind[0] = a->set.opponent;
        a->kind[1] = a->set.opponent2;
        break;
    default:
        a->kind[0] = -1;
        a->kind[1] = a->set.opponent;
        break;
    }
}

static void begin_turn(App *a)
{
    a->turn_t = 0.0;
    a->hint = -1;
    a->digit_board = -1;
    if (a->pos.result || a->round_over) return;
    int s = mover_slot(a);
    if (!slot_human(a, s)) {
        const Opponent *o = opponent(a->kind[s]);
        a->cpu_wait = (double)o->think_ms / 1000.0 / anim_speed(a);
        if (a->mode == MODE_WATCH) a->cpu_wait += 0.25;
        ai_request(a, a->kind[s], false);
    }
}

static void say(App *a, int slot, int event);

void app_new_round(App *a)
{
    ai_cancel(a);
    a->round++;
    pos_init(&a->pos, a->variant);
    int you = a->mode == MODE_WATCH ? YOU_ALTERNATE : a->set.you;
    bool slot0_x = you == YOU_X || (you == YOU_ALTERNATE && (a->round & 1));
    a->mark[0] = slot0_x ? P_X : P_O;
    a->mark[1] = slot0_x ? P_O : P_X;
    for (int i = 0; i < POS_MAX_CELLS; i++) a->anim[i] = 10.0f;
    for (int i = 0; i < 9; i++) a->sub_anim[i] = 10.0f;
    a->round_over = false;
    a->over_t = 0.0;
    a->winner_slot = -1;
    a->lantern_new = false;
    a->view_board = false;
    a->say[0] = a->say[1] = NULL;
    say(a, 0, SAY_START);
    say(a, 1, SAY_START);
    a->overlay = OV_NONE;
    a->hover = -1;
    a->cursor = a->pos.variant == VAR_GRAVITY ? a->pos.w / 2
                                              : (a->pos.h / 2) * a->pos.w + a->pos.w / 2;
    a->part_count = 0;
    a->match_live = true;
    begin_turn(a);
}

void app_start_match(App *a)
{
    ai_cancel(a);
    setup_slots(a);
    a->score[0] = a->score[1] = a->draws = 0;
    a->round = 0;
    a->screen = SCR_GAME;
    a->focus = 0;
    app_new_round(a);
    a->settings_dirty = true;
}

void app_restore_match(App *a, int variant, int mode, int k0, int k1, int you,
                       int score0, int score1, int draws, int round,
                       const uint8_t *hist, int moves)
{
    a->set.variant = variant;
    a->set.mode = mode;
    a->set.you = you;
    setup_slots(a);
    a->kind[0] = k0;
    a->kind[1] = k1;
    if (mode == MODE_CPU && (k0 != -1 || k1 < 0)) return;
    if (mode == MODE_HOTSEAT && (k0 != -1 || k1 != -1)) return;
    a->score[0] = score0;
    a->score[1] = score1;
    a->draws = draws;
    a->round = round > 0 ? round - 1 : 0;
    app_new_round(a);
    ai_cancel(a);
    for (int i = 0; i < moves; i++)
        if (!pos_play(&a->pos, hist[i])) {
            pos_init(&a->pos, variant);
            break;
        }
    if (a->pos.result) pos_init(&a->pos, variant);
    a->screen = SCR_TITLE;
    a->match_live = true;
}

/* A computer player in slot `slot` speaks about `event`. */
static void say(App *a, int slot, int event)
{
    if (slot < 0 || slot > 1 || a->kind[slot] < 0) return;
    a->say[slot] = opponent_says(a->kind[slot], event, gfx_rng(&a->rng));
    a->say_t[slot] = a->time;
}

static void finish_round(App *a)
{
    a->round_over = true;
    a->over_t = 0.0;
    a->hint = -1;
    int r = a->pos.result;
    a->winner_slot = r == RES_DRAW ? -1 : (a->mark[0] == r ? 0 : 1);
    if (a->winner_slot >= 0) a->score[a->winner_slot]++;
    else a->draws++;

    if (a->mode == MODE_CPU) {
        int v = a->variant, o = a->kind[1];
        if (a->winner_slot == 0) {
            a->lantern_new = a->stats.win[v][o] == 0;
            if (a->stats.win[v][o] < 65535) a->stats.win[v][o]++;
            if (a->stats.streak < 65535) a->stats.streak++;
            if (a->stats.streak > a->stats.best_streak) a->stats.best_streak = a->stats.streak;
        } else if (a->winner_slot == 1) {
            if (a->stats.loss[v][o] < 65535) a->stats.loss[v][o]++;
            a->stats.streak = 0;
        } else if (a->stats.draw[v][o] < 65535) {
            a->stats.draw[v][o]++;
        }
    } else if (a->mode == MODE_HOTSEAT) {
        if (a->stats.hotseat[a->variant] < 65535) a->stats.hotseat[a->variant]++;
    } else if (a->stats.watched < 65535) {
        a->stats.watched++;
    }
    a->stats_dirty = true;
    for (int i = 0; i < 2; i++)
        say(a, i, a->winner_slot < 0 ? SAY_DRAW : a->winner_slot == i ? SAY_WIN : SAY_LOSE);

    WinLine line;
    if (pos_win_line(&a->pos, &line)) {
        win_fireworks(a, &line, mark_color(r));
        if (a->set.shake) a->shake = 1.0f;
        a->flash = 0.6f;
    }
    if (r == RES_DRAW) sound(a, SFX_DRAW, 0.9f, 1.0f, 0.0f);
    else if (a->mode == MODE_CPU && a->winner_slot == 1) sound(a, SFX_LOSE, 0.9f, 1.0f, 0.0f);
    else sound(a, SFX_WIN, 1.0f, 1.0f, 0.0f);
}

static void place(App *a, int cell)
{
    if (!pos_legal(&a->pos, cell)) {
        sound(a, SFX_DENY, 0.6f, 1.0f, 0.0f);
        return;
    }
    int who = a->pos.to_move;
    int board_before = a->pos.variant == VAR_ULTIMATE ? ult_board_of(cell) : -1;
    uint8_t sub_before = board_before >= 0 ? a->pos.sub[board_before] : 0;
    pos_play(&a->pos, cell);
    a->anim[cell] = 0.0f;
    a->hint = -1;
    float pan = ((float)(cell % a->pos.w) / (float)(a->pos.w > 1 ? a->pos.w - 1 : 1)) * 1.2f - 0.6f;
    if (a->pos.variant == VAR_GRAVITY) sound(a, SFX_DROP, 0.8f, 1.0f, pan);
    sound(a, who == P_X ? SFX_PLACE_X : SFX_PLACE_O, 0.9f,
          0.94f + 0.12f * gfx_rngf(&a->rng), pan);
    burst(a, cell, mark_color(who), 14, 0.35f);
    if (board_before >= 0 && sub_before == RES_NONE &&
        (a->pos.sub[board_before] == RES_X || a->pos.sub[board_before] == RES_O)) {
        a->sub_anim[board_before] = 0.0f;
        sound(a, SFX_CAPTURE, 0.9f, 1.0f, pan);
        say(a, a->mark[0] == who ? 0 : 1, SAY_CAPTURE);
        WinLine l;
        if (pos_sub_line(&a->pos, board_before, &l))
            for (int i = 0; i < l.n; i++) burst(a, l.cells[i], mark_color(who), 10, 0.3f);
        if (a->set.shake) a->shake = fmaxf(a->shake, 0.35f);
    }
    if (a->pos.result) finish_round(a);
    else begin_turn(a);
}

bool app_can_undo(const App *a)
{
    if (a->screen != SCR_GAME || a->round_over || a->mode == MODE_WATCH) return false;
    for (int i = 0; i < a->pos.moves; i++) {
        int mark = a->pos.cell[a->pos.hist[i]];
        int slot = a->mark[0] == mark ? 0 : 1;
        if (slot_human(a, slot)) return true;
    }
    return false;
}

static void undo(App *a)
{
    if (!app_can_undo(a)) {
        sound(a, SFX_DENY, 0.6f, 1.0f, 0.0f);
        return;
    }
    ai_cancel(a);
    do {
        pos_unplay(&a->pos);
    } while (a->pos.moves > 0 && !slot_human(a, mover_slot(a)));
    for (int b = 0; b < 9; b++)
        if (a->pos.variant == VAR_ULTIMATE && a->pos.sub[b] == RES_NONE) a->sub_anim[b] = 10.0f;
    sound(a, SFX_UNDO, 0.8f, 1.0f, 0.0f);
    begin_turn(a);
}

/* ---------- menus ---------- */

static void add(UiItem *items, int *n, int id, int kind, const char *label,
                const char *value, bool disabled)
{
    UiItem *it = &items[(*n)++];
    memset(it, 0, sizeof *it);
    it->id = id;
    it->kind = kind;
    it->label = label;
    if (value) snprintf(it->value, sizeof it->value, "%s", value);
    it->disabled = disabled;
}

static const char *num(int v)
{
    static char buf[4][8];
    static int slot;
    slot = (slot + 1) & 3;
    snprintf(buf[slot], sizeof buf[slot], "%d", v);
    return buf[slot];
}

int app_items(const App *a, UiItem *items)
{
    int n = 0;
    const Settings *s = &a->set;
    if (a->screen == SCR_GAME || a->overlay == OV_CONFIRM) {
        switch (a->overlay) {
        case OV_PAUSE:
            add(items, &n, ID_P_RESUME, UI_BUTTON, "RESUME", NULL, false);
            add(items, &n, ID_P_UNDO, UI_BUTTON, "TAKE BACK", NULL, !app_can_undo(a));
            add(items, &n, ID_P_RESTART, UI_BUTTON, "RESTART ROUND", NULL, false);
            add(items, &n, ID_P_SETTINGS, UI_BUTTON, "SETTINGS", NULL, false);
            add(items, &n, ID_P_MENU, UI_BUTTON, "MAIN MENU", NULL, false);
            add(items, &n, ID_P_QUIT, UI_BUTTON, "QUIT GAME", NULL, false);
            break;
        case OV_RESULT:
            add(items, &n, ID_R_NEXT, UI_BUTTON, "NEXT ROUND", NULL, false);
            add(items, &n, ID_R_VIEW, UI_BUTTON, "VIEW BOARD", NULL, false);
            add(items, &n, ID_R_SETUP, UI_BUTTON, "CHANGE SETUP", NULL, false);
            add(items, &n, ID_R_MENU, UI_BUTTON, "MAIN MENU", NULL, false);
            break;
        case OV_CONFIRM:
            add(items, &n, ID_YES, UI_BUTTON, "YES", NULL, false);
            add(items, &n, ID_NO, UI_BUTTON, "NO", NULL, false);
            break;
        default:
            break;
        }
        return n;
    }
    switch (a->screen) {
    case SCR_TITLE:
        if (a->match_live) add(items, &n, ID_RESUME, UI_BUTTON, "CONTINUE MATCH", NULL, false);
        add(items, &n, ID_PLAY, UI_BUTTON, "NEW GAME", NULL, false);
        add(items, &n, ID_STATS, UI_BUTTON, "LANTERN TRAIL", NULL, false);
        add(items, &n, ID_SETTINGS, UI_BUTTON, "SETTINGS", NULL, false);
        add(items, &n, ID_HELP, UI_BUTTON, "HOW TO PLAY", NULL, false);
        add(items, &n, ID_QUIT, UI_BUTTON, "QUIT", NULL, false);
        break;
    case SCR_SETUP:
        add(items, &n, ID_VARIANT, UI_CHOICE, "GAME", variant_name(s->variant), false);
        add(items, &n, ID_MODE, UI_CHOICE, "MODE", MODE_NAMES[s->mode], false);
        if (s->mode == MODE_CPU)
            add(items, &n, ID_OPP, UI_CHOICE, "OPPONENT", opponent(s->opponent)->name, false);
        if (s->mode == MODE_WATCH) {
            add(items, &n, ID_OPP, UI_CHOICE, "LEFT", opponent(s->opponent)->name, false);
            add(items, &n, ID_OPP2, UI_CHOICE, "RIGHT", opponent(s->opponent2)->name, false);
        }
        if (s->mode != MODE_WATCH)
            add(items, &n, ID_YOU, UI_CHOICE, s->mode == MODE_HOTSEAT ? "PLAYER 1" : "YOU PLAY",
                YOU_NAMES[s->you], false);
        add(items, &n, ID_START, UI_BUTTON, "START", NULL, false);
        add(items, &n, ID_BACK, UI_BUTTON, "BACK", NULL, false);
        break;
    case SCR_SETTINGS:
        add(items, &n, ID_MASTER, UI_SLIDER, "VOLUME", num(s->master), false);
        add(items, &n, ID_SFX, UI_SLIDER, "EFFECTS", num(s->sfx), false);
        add(items, &n, ID_MUSIC, UI_SLIDER, "MUSIC", num(s->music), false);
        add(items, &n, ID_ANIM, UI_CHOICE, "ANIMATION", ANIM_NAMES[s->anim], false);
        add(items, &n, ID_FX, UI_CHOICE, "PARTICLES", FX_NAMES[s->particles], false);
        add(items, &n, ID_SHAKE, UI_CHOICE, "SCREEN SHAKE", s->shake ? "ON" : "OFF", false);
        add(items, &n, ID_HINTS, UI_CHOICE, "HINTS", s->hints ? "ON" : "OFF", false);
        add(items, &n, ID_BACK, UI_BUTTON, "BACK", NULL, false);
        break;
    case SCR_STATS:
        add(items, &n, ID_BACK, UI_BUTTON, "BACK", NULL, false);
        add(items, &n, ID_RESET, UI_BUTTON, "RESET STATS", NULL, false);
        break;
    case SCR_HELP:
        add(items, &n, ID_NEXT_PAGE, UI_BUTTON, "NEXT PAGE", NULL, false);
        add(items, &n, ID_BACK, UI_BUTTON, "BACK", NULL, false);
        break;
    default:
        break;
    }
    return n;
}

static int wrap(int v, int n) { return ((v % n) + n) % n; }

static void go(App *a, int screen)
{
    a->screen = screen;
    a->overlay = OV_NONE;
    a->focus = 0;
    if (screen == SCR_HELP) a->help_page = 0;
}

static int settings_return = SCR_TITLE;

static void change(App *a, int id, int step)
{
    Settings *s = &a->set;
    switch (id) {
    case ID_VARIANT: s->variant = wrap(s->variant + step, VAR_COUNT); break;
    case ID_MODE: s->mode = wrap(s->mode + step, MODE_COUNT); break;
    case ID_OPP: s->opponent = wrap(s->opponent + step, OPP_COUNT); break;
    case ID_OPP2: s->opponent2 = wrap(s->opponent2 + step, OPP_COUNT); break;
    case ID_YOU: s->you = wrap(s->you + step, YOU_COUNT); break;
    case ID_MASTER: s->master = (int)clampf_((float)(s->master + step), 0, 10); break;
    case ID_SFX: s->sfx = (int)clampf_((float)(s->sfx + step), 0, 10); break;
    case ID_MUSIC: s->music = (int)clampf_((float)(s->music + step), 0, 10); break;
    case ID_ANIM: s->anim = wrap(s->anim + step, ANIM_COUNT); break;
    case ID_FX: s->particles = wrap(s->particles + step, FX_COUNT); break;
    case ID_SHAKE: s->shake = !s->shake; break;
    case ID_HINTS: s->hints = !s->hints; break;
    default: return;
    }
    a->settings_dirty = true;
    sound(a, SFX_HOVER, 0.7f, 1.0f + 0.04f * (float)step, 0.0f);
}

static void to_title(App *a)
{
    ai_cancel(a);
    if (a->round_over) a->match_live = a->mode != MODE_WATCH;
    if (a->mode == MODE_WATCH) a->match_live = false;
    go(a, SCR_TITLE);
}

static void activate(App *a, int id)
{
    switch (id) {
    case ID_RESUME:
        a->screen = SCR_GAME;
        a->overlay = OV_NONE;
        if (a->round_over) app_new_round(a);
        else begin_turn(a);
        break;
    case ID_PLAY: go(a, SCR_SETUP); break;
    case ID_STATS: go(a, SCR_STATS); break;
    case ID_SETTINGS: settings_return = SCR_TITLE; go(a, SCR_SETTINGS); break;
    case ID_HELP: go(a, SCR_HELP); break;
    case ID_QUIT: a->overlay = OV_CONFIRM; a->confirm = CONFIRM_QUIT; a->focus = 1; break;
    case ID_START: app_start_match(a); break;
    case ID_BACK:
        if (a->screen == SCR_SETTINGS && settings_return == SCR_GAME) {
            a->screen = SCR_GAME;
            a->overlay = OV_PAUSE;
            a->focus = 0;
        } else {
            go(a, SCR_TITLE);
        }
        break;
    case ID_RESET: a->overlay = OV_CONFIRM; a->confirm = CONFIRM_RESET_STATS; a->focus = 1; break;
    case ID_NEXT_PAGE: a->help_page = (a->help_page + 1) % HELP_PAGES; break;
    case ID_P_RESUME: a->overlay = OV_NONE; break;
    case ID_P_UNDO: a->overlay = OV_NONE; undo(a); break;
    case ID_P_RESTART: a->round--; app_new_round(a); break;
    case ID_P_SETTINGS: settings_return = SCR_GAME; a->screen = SCR_SETTINGS; a->overlay = OV_NONE; a->focus = 0; break;
    case ID_P_MENU: to_title(a); break;
    case ID_P_QUIT: a->overlay = OV_CONFIRM; a->confirm = CONFIRM_QUIT; a->focus = 1; break;
    case ID_R_NEXT: app_new_round(a); break;
    case ID_R_VIEW: a->view_board = true; break;
    case ID_R_SETUP: ai_cancel(a); a->match_live = false; go(a, SCR_SETUP); break;
    case ID_R_MENU: to_title(a); break;
    case ID_YES:
        if (a->confirm == CONFIRM_QUIT) a->quit = true;
        else if (a->confirm == CONFIRM_RESET_STATS) {
            memset(&a->stats, 0, sizeof a->stats);
            a->stats_dirty = true;
            a->overlay = OV_NONE;
            a->focus = 0;
        }
        break;
    case ID_NO:
        a->overlay = a->screen == SCR_GAME ? OV_PAUSE : OV_NONE;
        a->focus = 0;
        break;
    default:
        change(a, id, +1);
        return;
    }
    sound(a, id == ID_BACK || id == ID_NO || id == ID_P_RESUME ? SFX_BACK : SFX_SELECT,
          0.8f, 1.0f, 0.0f);
}

static void back(App *a)
{
    if (a->overlay == OV_CONFIRM) {
        activate(a, ID_NO);
        return;
    }
    switch (a->screen) {
    case SCR_TITLE: {
        UiItem items[UI_MAX];
        int n = app_items(a, items);
        a->focus = n - 1;     /* QUIT */
        sound(a, SFX_HOVER, 0.6f, 0.9f, 0.0f);
        break;
    }
    case SCR_SETTINGS: activate(a, ID_BACK); break;
    case SCR_SETUP:
    case SCR_STATS:
    case SCR_HELP:
        go(a, SCR_TITLE);
        sound(a, SFX_BACK, 0.8f, 1.0f, 0.0f);
        break;
    default:
        break;
    }
}

static void menu_move(App *a, const UiItem *items, int n, int step)
{
    if (n <= 0) return;
    int f = a->focus;
    for (int i = 0; i < n; i++) {
        f = wrap(f + step, n);
        if (!items[f].disabled) break;
    }
    if (f != a->focus) sound(a, SFX_HOVER, 0.5f, 1.0f, 0.0f);
    a->focus = f;
}

static void menu_input(App *a, const AppInput *in)
{
    UiItem items[UI_MAX];
    int n = app_items(a, items);
    layout_items(a, items, n);
    if (a->focus >= n) a->focus = n - 1;
    if (a->focus < 0) a->focus = 0;
    UiItem *cur = n ? &items[a->focus] : NULL;
    switch (in->type) {
    case IN_UP: menu_move(a, items, n, -1); break;
    case IN_DOWN: menu_move(a, items, n, +1); break;
    case IN_LEFT:
    case IN_PREV:
        if (a->screen == SCR_HELP && a->overlay == OV_NONE) {
            a->help_page = wrap(a->help_page - 1, HELP_PAGES);
            sound(a, SFX_HOVER, 0.6f, 0.95f, 0.0f);
        } else if (cur && cur->kind != UI_BUTTON) change(a, cur->id, -1);
        else if (in->type == IN_LEFT) menu_move(a, items, n, -1);
        break;
    case IN_RIGHT:
    case IN_NEXT:
        if (a->screen == SCR_HELP && a->overlay == OV_NONE) {
            a->help_page = wrap(a->help_page + 1, HELP_PAGES);
            sound(a, SFX_HOVER, 0.6f, 1.05f, 0.0f);
        } else if (cur && cur->kind != UI_BUTTON) change(a, cur->id, +1);
        else if (in->type == IN_RIGHT) menu_move(a, items, n, +1);
        break;
    case IN_OK:
        if (cur && !cur->disabled) activate(a, cur->id);
        break;
    case IN_BACK:
    case IN_PAUSE:
        back(a);
        break;
    case IN_MOUSE_MOVE:
        for (int i = 0; i < n; i++)
            if (!items[i].disabled && rect_has(items[i].r, (float)in->x, (float)in->y)) {
                if (a->focus != i) sound(a, SFX_HOVER, 0.4f, 1.0f, 0.0f);
                a->focus = i;
            }
        break;
    case IN_MOUSE_DOWN:
        for (int i = 0; i < n; i++) {
            UiItem *it = &items[i];
            if (it->disabled || !rect_has(it->r, (float)in->x, (float)in->y)) continue;
            a->focus = i;
            if (it->kind == UI_BUTTON) {
                activate(a, it->id);
            } else if (it->kind == UI_SLIDER) {
                /* the track is the right half of the item */
                float t = ((float)in->x - (it->r.x + it->r.w * 0.5f)) / (it->r.w * 0.42f);
                int *field = it->id == ID_MASTER ? &a->set.master
                           : it->id == ID_SFX ? &a->set.sfx : &a->set.music;
                if ((float)in->x >= it->r.x + it->r.w * 0.5f) {
                    int v = (int)lroundf(clampf_(t, 0.0f, 1.0f) * 10.0f);
                    *field = v;
                    a->settings_dirty = true;
                    sound(a, SFX_HOVER, 0.7f, 1.0f, 0.0f);
                }
            } else {
                bool left = (float)in->x < it->r.x + it->r.w * 0.62f;
                change(a, it->id, left ? -1 : +1);
            }
            break;
        }
        break;
    case IN_WHEEL:
        if (cur && cur->kind != UI_BUTTON) change(a, cur->id, -in->value);
        else menu_move(a, items, n, in->value);
        break;
    default:
        break;
    }
}

/* ---------- play input ---------- */

static int cursor_cell(const App *a)
{
    if (a->pos.variant == VAR_GRAVITY) return pos_drop_cell(&a->pos, a->cursor);
    return a->cursor;
}

static void move_cursor(App *a, int dx, int dy)
{
    const Pos *p = &a->pos;
    a->mouse_active = false;
    if (p->variant == VAR_GRAVITY) {
        a->cursor = wrap(a->cursor + dx, p->w);
        return;
    }
    int x = a->cursor % p->w + dx, y = a->cursor / p->w + dy;
    x = wrap(x, p->w);
    y = wrap(y, p->h);
    a->cursor = y * p->w + x;
    sound(a, SFX_HOVER, 0.25f, 1.2f, 0.0f);
}

static int digit_cell(const App *a, int d)
{
    const Pos *p = &a->pos;
    /* numpad layout: 7 8 9 is the top row */
    int local = (2 - (d - 1) / 3) * 3 + (d - 1) % 3;
    switch (p->variant) {
    case VAR_CLASSIC: return local;
    case VAR_ULTIMATE:
        if (p->forced >= 0) return ult_cell(p->forced, local);
        if (a->digit_board >= 0) return ult_cell(a->digit_board, local);
        return -1;
    case VAR_GRAVITY: return d <= p->w ? pos_drop_cell(p, d - 1) : -1;
    case VAR_SQUARES: case VAR_FIVE:
        /* column, then row: the second digit counts rows from the top */
        if (a->digit_board >= 0 && d <= p->h) return (d - 1) * p->w + a->digit_board;
        return -1;
    default: return -1;
    }
}

static void play_input(App *a, const AppInput *in)
{
    if (a->round_over) {
        if (a->over_t < RESULT_DELAY / anim_speed(a)) {
            if (in->type == IN_OK || in->type == IN_MOUSE_DOWN) a->over_t = 10.0;
            return;
        }
        if (a->view_board) {
            if (in->type == IN_OK || in->type == IN_BACK || in->type == IN_VIEW ||
                in->type == IN_PAUSE || in->type == IN_MOUSE_DOWN)
                a->view_board = false;
            return;
        }
        if (in->type == IN_VIEW) {
            a->view_board = true;
            return;
        }
        menu_input(a, in);
        return;
    }
    if (a->overlay == OV_PAUSE || a->overlay == OV_CONFIRM) {
        if (a->overlay == OV_PAUSE && (in->type == IN_BACK || in->type == IN_PAUSE)) {
            a->overlay = OV_NONE;
            sound(a, SFX_BACK, 0.7f, 1.0f, 0.0f);
            return;
        }
        menu_input(a, in);
        return;
    }
    int slot = mover_slot(a);
    bool human = slot_human(a, slot);
    switch (in->type) {
    case IN_BACK:
        if (a->digit_board >= 0) {     /* Esc first takes back a board or column choice */
            a->digit_board = -1;
            sound(a, SFX_BACK, 0.5f, 1.0f, 0.0f);
            return;
        }
        /* fall through */
    case IN_PAUSE:
        a->overlay = OV_PAUSE;
        a->focus = 0;
        sound(a, SFX_SELECT, 0.7f, 0.9f, 0.0f);
        return;
    case IN_UNDO: undo(a); return;
    default: break;
    }
    if (a->mode == MODE_WATCH) {
        if (in->type == IN_OK) a->cpu_wait = 0.0;   /* hurry the demo along */
        return;
    }
    switch (in->type) {
    case IN_UP: move_cursor(a, 0, -1); break;
    case IN_DOWN: move_cursor(a, 0, 1); break;
    case IN_LEFT: move_cursor(a, -1, 0); break;
    case IN_RIGHT: move_cursor(a, 1, 0); break;
    case IN_OK:
        if (human) place(a, cursor_cell(a));
        break;
    case IN_DIGIT:
        if (human && a->pos.variant == VAR_ULTIMATE && a->pos.forced < 0 && a->digit_board < 0) {
            /* free to play anywhere: the first digit picks the board */
            int b = (2 - (in->value - 1) / 3) * 3 + (in->value - 1) % 3;
            if (pos_board_active(&a->pos, b)) {
                a->digit_board = b;
                a->cursor = ult_cell(b, 4);
                a->mouse_active = false;
                sound(a, SFX_SELECT, 0.5f, 1.0f, 0.0f);
            } else {
                sound(a, SFX_DENY, 0.5f, 1.0f, 0.0f);
            }
        } else if (human && (a->pos.variant == VAR_SQUARES || a->pos.variant == VAR_FIVE) &&
                   a->digit_board < 0) {
            /* the first digit picks the column, the second the row */
            if (in->value <= a->pos.w) {
                a->digit_board = in->value - 1;
                a->cursor = (a->cursor / a->pos.w) * a->pos.w + a->digit_board;
                a->mouse_active = false;
                sound(a, SFX_SELECT, 0.5f, 1.0f, 0.0f);
            } else {
                sound(a, SFX_DENY, 0.5f, 1.0f, 0.0f);
            }
        } else if (human) {
            int c = digit_cell(a, in->value);
            if (c >= 0) {
                a->cursor = a->pos.variant == VAR_GRAVITY ? c % a->pos.w : c;
                place(a, c);
            } else {
                sound(a, SFX_DENY, 0.5f, 1.0f, 0.0f);
            }
        }
        break;
    case IN_HINT:
        if (human && a->set.hints && !a->ai.busy) {
            ai_request(a, OPP_VESPER, true);
            sound(a, SFX_SELECT, 0.5f, 1.3f, 0.0f);
        } else {
            sound(a, SFX_DENY, 0.5f, 1.0f, 0.0f);
        }
        break;
    case IN_MOUSE_MOVE: {
        int c = layout_hit_cell(a, (float)in->x, (float)in->y);
        if (c != a->hover && c >= 0 && pos_legal(&a->pos, c) && human)
            sound(a, SFX_HOVER, 0.18f, 1.25f, 0.0f);
        a->hover = c;
        a->mouse_active = true;
        if (c >= 0) a->cursor = a->pos.variant == VAR_GRAVITY ? c % a->pos.w : c;
        break;
    }
    case IN_MOUSE_DOWN: {
        int c = layout_hit_cell(a, (float)in->x, (float)in->y);
        if (c >= 0 && human) {
            a->cursor = a->pos.variant == VAR_GRAVITY ? c % a->pos.w : c;
            place(a, c);
        }
        break;
    }
    default:
        break;
    }
}

static void relayout(App *a)
{
    layout_compute(&a->lay, a->lay.w, a->lay.h,
                   a->screen == SCR_GAME ? a->variant : -1);
}

void app_input(App *a, const AppInput *in)
{
    relayout(a);
    if (in->type != IN_MOUSE_MOVE) a->idle = 0.0;
    if (a->screen == SCR_GAME) play_input(a, in);
    else menu_input(a, in);
}

/* ---------- time ---------- */

static void update_particles(App *a, float dt)
{
    int j = 0;
    for (int i = 0; i < a->part_count; i++) {
        Particle p = a->parts[i];
        p.life += dt;
        if (p.life >= p.max_life) continue;
        p.x += p.vx * dt;
        p.y += p.vy * dt;
        float drag = p.kind == 1 ? 0.6f : 2.4f;
        p.vx -= p.vx * drag * dt;
        p.vy -= p.vy * drag * dt;
        if (p.kind == 1) p.vy -= 0.25f * dt;   /* embers rise */
        else if (p.kind == 0) p.vy += 0.35f * dt;
        a->parts[j++] = p;
    }
    a->part_count = j;
}

static void update_demo(App *a, double dt)
{
    a->demo_t += dt;
    if (a->demo.result) {
        if (a->demo_t > 2.8) {
            a->demo_variant = (a->demo_variant + 1) % VAR_COUNT;
            if (a->demo_variant == VAR_ULTIMATE) a->demo_variant++;
            pos_init(&a->demo, a->demo_variant);
            a->demo_t = 0.0;
        }
        return;
    }
    if (a->demo_t < 0.75) return;
    a->demo_t = 0.0;
    int level = a->demo.to_move == P_X ? OPP_FENNEL : OPP_BASALT;
    int cell = ai_choose(&a->demo, level, gfx_rng(&a->rng), NULL);
    if (cell >= 0) pos_play(&a->demo, cell);
}

void app_update(App *a, double dt)
{
    if (dt < 0) dt = 0;
    if (dt > 0.25) dt = 0.25;
    float fdt = (float)dt, sp = anim_speed(a);
    relayout(a);
    a->time += dt;
    a->idle += dt;
    for (int i = 0; i < POS_MAX_CELLS; i++)
        if (a->anim[i] < 10.0f) a->anim[i] += fdt * sp;
    for (int i = 0; i < 9; i++)
        if (a->sub_anim[i] < 10.0f) a->sub_anim[i] += fdt * sp;
    update_particles(a, fdt);
    a->shake = fmaxf(0.0f, a->shake - fdt * 2.2f);
    a->flash = fmaxf(0.0f, a->flash - fdt * 1.6f);
    if (a->hint >= 0) {
        a->hint_t += dt;
        if (a->hint_t > 4.0) a->hint = -1;
    }
    if (a->screen == SCR_TITLE) update_demo(a, dt);

    if (a->screen != SCR_GAME) return;
    if (a->round_over) {
        double before = a->over_t;
        a->over_t += dt;
        double delay = RESULT_DELAY / sp;
        if (before < delay && a->over_t >= delay) {
            a->overlay = OV_RESULT;
            a->focus = 0;
            if (a->lantern_new) sound(a, SFX_LANTERN, 1.0f, 1.0f, 0.0f);
        }
        /* embers drift up from the winning line for a while */
        if (a->winner_slot >= 0 && a->over_t < 3.0 && a->set.particles == FX_FULL &&
            gfx_rngf(&a->rng) < 0.5f)
            spawn(a, gfx_rngf(&a->rng), 1.02f, (gfx_rngf(&a->rng) - 0.5f) * 0.05f,
                  -0.12f - gfx_rngf(&a->rng) * 0.1f, 2.5f, 0.8f,
                  mark_color(a->mark[a->winner_slot]), 1);
        return;
    }
    if (a->overlay == OV_PAUSE || a->overlay == OV_CONFIRM) return;
    a->turn_t += dt;
    int slot = mover_slot(a);
    if (slot_human(a, slot)) return;
    a->cpu_wait -= dt;
    if (!a->ai.busy && !a->ai.ready) ai_request(a, a->kind[slot], false);
    if (a->ai.ready && a->cpu_wait <= 0.0) {
        a->ai.ready = false;
        int cell = a->ai.cell;
        if (!pos_legal(&a->pos, cell)) {
            uint8_t moves[POS_MAX_CELLS];
            int n = pos_legal_moves(&a->pos, moves);
            cell = n ? moves[0] : -1;
        }
        if (cell >= 0) place(a, cell);
    }
}

bool app_animating(const App *a)
{
    if (a->part_count > 0 || a->shake > 0.0f || a->flash > 0.0f) return true;
    if (a->screen == SCR_TITLE) return true;
    if (a->screen != SCR_GAME) return false;
    for (int i = 0; i < a->pos.w * a->pos.h; i++)
        if (a->anim[i] < 1.5f) return true;
    for (int i = 0; i < 9; i++)
        if (a->sub_anim[i] < 1.5f) return true;
    if (a->round_over && a->over_t < 4.0) return true;
    if (a->hint >= 0) return true;
    if (!a->round_over && !slot_human(a, mover_slot(a))) return true;
    return false;
}

void app_resize(App *a, int w, int h)
{
    layout_compute(&a->lay, w, h, a->screen == SCR_GAME ? a->variant : -1);
}

void app_init(App *a, uint32_t seed, bool headless)
{
    memset(a, 0, sizeof *a);
    a->rng = seed ? seed : 1u;
    a->headless = headless;
    settings_default(&a->set);
    a->hover = -1;
    a->hint = -1;
    a->digit_board = -1;
    a->winner_slot = -1;
    a->kind[0] = -1;
    a->kind[1] = OPP_WREN;
    a->mark[0] = P_X;
    a->mark[1] = P_O;
    pos_init(&a->pos, VAR_CLASSIC);
    a->demo_variant = VAR_CLASSIC;
    pos_init(&a->demo, VAR_CLASSIC);
    for (int i = 0; i < POS_MAX_CELLS; i++) a->anim[i] = 10.0f;
    for (int i = 0; i < 9; i++) a->sub_anim[i] = 10.0f;
    a->screen = SCR_TITLE;
}

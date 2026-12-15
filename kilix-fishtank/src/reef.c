#include "fishtank.h"
#include <math.h>
#include <stdlib.h>

const char *const species_names[] = {"Clownfish", "Blue tang", "Yellow tang", "Copperband",
                                    "Lionfish", "Mandarin", "Moorish idol", "Royal angel"};
const char *const ornament_names[] = {"Rose fan", "Honey sponges", "Pearl cradle"};
const char *const dive_names[] = {"Breakfast shoal", "Survey channel", "Beacon reef"};
const char *const difficulty_names[] = {"Drift", "Current", "Surge"};

int reef_count(int mask)
{
    int n = 0;
    while (mask) { mask &= mask - 1; ++n; }
    return n;
}

static void notice(const char *s)
{
    G.toast = s;
    G.toastTicks = 180;
}

int reef_goal(void)
{
    const int goals[] = {4, 3, 2};
    return goals[G.dive] + P.difficulty;
}

static void choose_target(void)
{
    int start = (int)(frandf() * MAX_FISH);
    for (int n = 0; n < MAX_FISH; ++n) {
        Fish *f = &G.fish[(start + n) % MAX_FISH];
        if (f->active && f->rested <= 0) { G.target = f->species; return; }
    }
}

static void begin_dive(void)
{
    G.progress = G.diveMask = G.tideTicks = 0;
    G.rations = 5;
    G.ticksLeft = (48 - 8 * P.difficulty) * 60;
    choose_target();
}

void reef_start(Mode mode)
{
    game_reset_world();
    G.mode = mode;
    if (mode == RUSH) {
        for (int i=0;i<FISH_SPECIES_COUNT;++i) G.fish[i].species = i;
        G.waterY = 86;
    }
    G.screen = WATER;
    G.showInfo = true;
    G.showHelp = G.placing = G.paused = false;
    G.choice = 0;
    G.dive = G.completed = G.toastTicks = 0;
    begin_dive();
}

float reef_tide_x(void)
{
    return G.W * (0.5f + 0.32f * sinf(G.tideTicks * 0.009f));
}

void reef_bite(Fish *fish)
{
    if (G.screen != WATER) return;
    fish->rested = G.mode == TANK ? 1.8f + (100-G.clarity)*0.035f : 1.8f;
    int bit = 1 << fish->species;
    if (!(P.species & bit)) {
        P.species |= bit;
        notice(species_names[fish->species]);
        profile_save();
    }
    if (G.mode != RUSH) return;
    if (G.tideTicks && fabsf(fish->x - reef_tide_x()) < G.W * 0.13f) {
        G.score += 60;
        G.rations = fminf(5, G.rations + 0.5f);
        notice("Pearl tide  +60");
    }
    G.diveMask |= bit;
    switch (G.dive) {
    case 0: ++G.progress; break;
    case 1: G.progress = reef_count(G.diveMask); break;
    case 2:
        if (fish->species == G.target) {
            ++G.progress;
            choose_target();
        }
        break;
    }
}

static void end_tour(void)
{
    G.screen = SUMMARY;
    if (G.score > P.record[P.difficulty]) P.record[P.difficulty] = G.score;
    profile_save();
}

void reef_tick(void)
{
    if (G.toastTicks > 0) --G.toastTicks;
    if (G.screen == TITLE) {
        if (G.frameCount % 300 == 0) game_add_food_at(G.W * frandf(), G.waterY, 3);
        return;
    }
    if (G.mode == TANK) {
        if (G.filterTicks > 0) {
            --G.filterTicks;
            G.clarity = fminf(100, G.clarity + 0.13f);
        }
        return;
    }
    if (G.progress >= reef_goal()) {
        ++G.completed;
        G.score += 150 + G.ticksLeft / 12;
        if (P.awards < G.completed) P.awards = G.completed;
        audio_play(AUDIO_FRENZY, 0.55f, 1.18f);
        if (G.completed == 3) { end_tour(); return; }
        ++G.dive;
        begin_dive();
        notice(ornament_names[G.completed-1]);
        profile_save();
        return;
    }
    if (--G.ticksLeft <= 0) { end_tour(); return; }
    G.rations = fminf(5, G.rations + (0.85f - P.difficulty * 0.15f) * TICK_DT);
    if (G.tideTicks > 0) --G.tideTicks;
    if (G.ticksLeft % 900 == 540) {
        G.tideTicks = 360;
        notice("Pearl tide   Feed in the light");
    }
}

int reef_menu_step(void) { return G.H < 480 ? 31 : 43; }

int reef_menu_rows(void)
{
    if (G.screen == TITLE || (G.screen == WATER && G.paused)) return 5;
    return G.screen == OPTIONS ? 4 : 0;
}

int reef_menu_width(void)
{
    if (G.screen == TITLE) return (int)fmaxf(256, G.W * 38 / 100);
    return (int)fminf(G.W - 32, G.screen == WATER ? 440 : 584) - 48;
}

int reef_menu_top(void)
{
    if (G.screen == TITLE) return G.H * 42 / 100;
    return (G.H - reef_menu_rows() * reef_menu_step()) / 2 + 12;
}
int reef_menu_row(int y)
{
    int top = reef_menu_top(), step = reef_menu_step();
    if (y < top || y >= top + reef_menu_rows() * step ||
        (y - top) % step >= step - 3) return -1;
    return (y - top) / step;
}

static void toggle_panel(Screen screen)
{
    if (G.screen == screen) G.screen = G.returnScreen;
    else { G.returnScreen = G.screen; G.screen = screen; }
    G.choice = G.screen == WATER && G.paused ? 2 : 0;
}

static void return_to_title(void)
{
    G.placing = G.paused = false;
    G.screen = TITLE;
    G.choice = 0;
}

static bool menu_input(int key)
{
    int rows = reef_menu_rows();
    if (G.screen == LOGBOOK) {
        if (key == KEY_ESC || key == 'j' || key == KEY_MOUSE || key == KEY_ENTER)
            toggle_panel(LOGBOOK);
        return true;
    }
    if (G.screen == SUMMARY) {
        if (key == KEY_ENTER || key == KEY_MOUSE || key == KEY_ESC || key == ' ') {
            G.screen = TITLE; G.choice = 0;
        }
        return true;
    }
    if (!rows) return true;
    if (key == KEY_UP || key == KEY_DOWN) {
        G.choice = (G.choice + (key == KEY_UP ? rows-1 : 1)) % rows;
        return true;
    }
    if (key == KEY_MOUSE || key == KEY_MOUSE_MOVE) {
        int row = reef_menu_row(G.mouseY);
        int width = reef_menu_width();
        int left = G.screen == TITLE ? G.W/16 : (G.W-width)/2;
        if (row < 0 || G.mouseX < left || G.mouseX >= left+width) return true;
        G.choice = row;
    }
    if (G.screen == WATER) {
        if (key == KEY_ESC || key == 'p') G.paused = false;
        else if (key == 'h' || key == '?') G.showHelp = true;
        else if (key == KEY_ENTER || key == KEY_MOUSE) {
            switch (G.choice) {
            case 0: G.paused = false; break;
            case 1: G.showHelp = true; break;
            case 2: toggle_panel(OPTIONS); break;
            case 3: return_to_title(); break;
            case 4: G.quit = true; break;
            }
        }
        return true;
    }
    if (key == KEY_ESC) {
        if (G.screen == TITLE) G.choice = rows - 1;
        else toggle_panel(OPTIONS);
        return true;
    }
    if (key != KEY_ENTER && key != ' ' && key != KEY_MOUSE &&
        key != KEY_LEFT && key != KEY_RIGHT) return true;
    if (G.screen == TITLE) {
        if (key == KEY_LEFT || key == KEY_RIGHT) return true;
        if (G.choice < 2) reef_start(G.choice == 0 ? RUSH : TANK);
        else if (G.choice == 4) G.quit = true;
        else toggle_panel(G.choice == 2 ? LOGBOOK : OPTIONS);
    } else {
        int dir = key == KEY_LEFT ? -1 : 1;
        switch (G.choice) {
        case 0:
            /* Keep the tour in the difficulty table where it started. */
            if (G.paused && G.mode == RUSH) return true;
            P.difficulty = (P.difficulty + dir + 3) % 3;
            break;
        case 1: {
            const char *override = getenv("KILIX_FISHTANK_AUDIO_VOLUME");
            if (!override || !*override) {
                P.volume = (P.volume / 10 * 10 + dir * 10 + 110) % 110;
                audio_refresh_volume();
            }
            break;
        }
        case 2: P.simple ^= 1; break;
        case 3: toggle_panel(OPTIONS); break;
        }
        profile_save();
    }
    return true;
}

bool reef_input(int key)
{
    if (key >= 'A' && key <= 'Z') key += 'a' - 'A';
    if (key == 'q') { G.quit = true; return true; }
    if (G.screen != WATER) return menu_input(key);
    if (G.showHelp) {
        if (key == 'h' || key == '?' || key == KEY_ESC || key == KEY_ENTER || key == KEY_MOUSE)
            G.showHelp = false;
        return true;
    }
    if (key == 't') { return_to_title(); return true; }
    if (G.paused) return menu_input(key);
    if (key == 'p' || (key == KEY_ESC && !G.placing)) {
        G.paused = true;
        G.choice = 0;
        return true;
    }
    if (key == 'w' && G.mode == TANK) {
        if (!G.filterTicks) {
            G.filterTicks = 300;
            audio_play(AUDIO_FEED_SPLASH,0.84f,0.7f);
            notice("Filter running");
        }
        return true;
    }
    if (key == 'j') { toggle_panel(LOGBOOK); return true; }
    if (key == 'o' && G.mode == TANK) { toggle_panel(OPTIONS); return true; }
    if (key == 'd' && G.mode == TANK) {
        if (!P.awards) notice("Finish a Rush dive to earn a specimen");
        else {
            if (G.placing) G.ornament = (G.ornament + 1) % P.awards;
            G.placing = true; notice(ornament_names[G.ornament]);
        }
        return true;
    }
    if (key == KEY_LEFT || key == KEY_RIGHT || key == KEY_UP || key == KEY_DOWN) {
        int step = (int)(24 * G.scale);
        G.mouseX = (int)clampf(G.mouseX + step*((key == KEY_RIGHT)-(key == KEY_LEFT)), 0, G.W-1);
        G.mouseY = (int)clampf(G.mouseY + step*((key == KEY_DOWN)-(key == KEY_UP)), 0, G.H-1);
        game_handle_key(KEY_MOUSE_MOVE);
        return true;
    }
    bool feed = key == KEY_ENTER || key == KEY_MOUSE || key == ' ';
    if (G.placing) {
        if (feed) {
            P.place[G.ornament] = (int)clampf(100.0f * G.mouseX / G.W, 5, 95);
            G.placing = false; profile_save();
        } else if (key == KEY_ESC) G.placing = false;
        return true;
    }
    if (G.mode == RUSH) {
        if (feed) {
            if (G.rations < 1) { notice("Feed pouch refilling"); return true; }
            G.rations -= 1;
        }
        if (key == 'f' || key == 's' || key == 'b' || key == 'm' || key == 'c' || key == 'r')
            return true;
    }
    return false;
}

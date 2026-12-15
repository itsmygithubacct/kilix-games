/* Entry point: terminal setup, fixed timestep, and headless checks. */
#include "fishtank.h"
#include <errno.h>
#include <limits.h>
#include <math.h>
#include <signal.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>
#include <unistd.h>

static void on_signal(int sig)
{
    (void)sig;
    audio_emergency_stop();
    term_emergency_restore();
    _exit(1);
}

static double now_ms(void)
{
    struct timespec ts;
    clock_gettime(CLOCK_MONOTONIC, &ts);
    return ts.tv_sec * 1000.0 + ts.tv_nsec / 1e6;
}

static void sleep_ms(double ms)
{
    if (ms <= 0.0) return;
    struct timespec ts = { (time_t)(ms / 1000.0), (long)(fmod(ms, 1000.0) * 1e6) };
    nanosleep(&ts, NULL);
}

static bool dump_ppm(const char *path)
{
    FILE *f = fopen(path, "wb");
    if (!f) { perror(path); return false; }
    fprintf(f, "P6\n%d %d\n255\n", G.W, G.H);
    const uint8_t *p = render_fb();
    for (int i = 0; i < G.W * G.H; i++)
        fwrite(p + i * 4, 1, 3, f);
    bool ok = !ferror(f);
    if (fclose(f) != 0 || !ok) { perror(path); return false; }
    printf("wrote %s\n", path);
    return true;
}

static int selftest(unsigned seed, int ticks)
{
    if (ticks <= 0) ticks = 7200;
    game_init(1000, 640, seed);
    G.headless = true;

    int maxFish = 0;
    for (int i = 0; i < ticks; i++) {
        if (i % 400 == 30)
            game_add_food_at(500.0f, 40.0f, 12);
        if (i == 900 || i == 1080)
            game_handle_key('b');
        if (i == 1500 || i == 2200)
            game_handle_key('s');
        if (i == 3200 && game_count_ships() == 1)
            game_handle_key('m');
        if ((i == 3260 || i == 3380) && game_count_ships() == 1) {
            G.mouseX = 500;
            G.mouseY = G.waterY + (int)(185.0f * G.scale);
            game_handle_key(KEY_MOUSE);
        }
        game_tick();

        int fish = game_count_fish();
        if (fish > maxFish) maxFish = fish;
        if (fish < 0 || fish > MAX_FISH || game_count_food() > MAX_FOOD ||
            game_count_sharks() > MAX_SHARKS || game_count_ships() > MAX_SHIPS ||
            game_count_cannonballs() > MAX_CANNONBALLS) {
            printf("FAIL: invalid counts at tick %d fish=%d food=%d sharks=%d ships=%d shot=%d\n",
                   i, fish, game_count_food(), game_count_sharks(),
                   game_count_ships(), game_count_cannonballs());
            game_shutdown();
            return 1;
        }

        for (int f = 0; f < MAX_FISH; f++) {
            Fish *fishp = &G.fish[f];
            if (!fishp->active) continue;
            if (isnan(fishp->x) || isnan(fishp->y) ||
                fishp->x < -1.0f || fishp->x > G.W + 1.0f ||
                fishp->y < -1.0f || fishp->y > G.H + 1.0f) {
                printf("FAIL: bad fish at tick %d index=%d x=%f y=%f\n",
                       i, f, fishp->x, fishp->y);
                game_shutdown();
                return 1;
            }
        }
        for (int s = 0; s < MAX_SHIPS; s++) {
            Ship *ship = &G.ships[s];
            if (!ship->active) continue;
            if (isnan(ship->x) || isnan(ship->y) ||
                ship->x < -1.0f || ship->x > G.W + 1.0f ||
                ship->y < -1.0f || ship->y > G.H + 1.0f) {
                printf("FAIL: bad ship at tick %d index=%d x=%f y=%f\n",
                       i, s, ship->x, ship->y);
                game_shutdown();
                return 1;
            }
        }
        for (int s = 0; s < MAX_SHARKS; s++) {
            Shark *sh = &G.sharks[s];
            if (!sh->active) continue;
            float sharkOffscreen = 260.0f * G.scale;
            if (isnan(sh->x) || isnan(sh->y) || isnan(sh->vx) || isnan(sh->vy) ||
                sh->x < -sharkOffscreen || sh->x > G.W + sharkOffscreen ||
                sh->y < -1.0f || sh->y > G.H + 1.0f ||
                sh->targetFish >= MAX_FISH || sh->stuckTimer > 1.0f) {
                printf("FAIL: bad shark at tick %d index=%d x=%f y=%f vx=%f vy=%f target=%d stuck=%f sweep=%d\n",
                       i, s, sh->x, sh->y, sh->vx, sh->vy, sh->targetFish,
                       sh->stuckTimer, sh->sweepMode);
                game_shutdown();
                return 1;
            }
        }
        for (int c = 0; c < MAX_CANNONBALLS; c++) {
            Cannonball *ball = &G.cannonballs[c];
            if (!ball->active) continue;
            if (isnan(ball->x) || isnan(ball->y) ||
                ball->x < -80.0f || ball->x > G.W + 80.0f ||
                ball->y < -120.0f || ball->y > G.H + 80.0f) {
                printf("FAIL: bad cannonball at tick %d index=%d x=%f y=%f\n",
                       i, c, ball->x, ball->y);
                game_shutdown();
                return 1;
            }
        }
    }

    printf("PASS: seed=%u ticks=%d fish=%d maxFish=%d sharks=%d ships=%d shot=%d food=%d\n",
           seed, ticks, game_count_fish(), maxFish,
           game_count_sharks(), game_count_ships(), game_count_cannonballs(), game_count_food());
    game_shutdown();
    return 0;
}

static int render_test(unsigned seed)
{
    bool ok = true, surveyCaptured = false;
    game_init(1000, 640, seed);
    G.headless = true;
    render_init(G.W, G.H);
    if (!render_plates_ready()) {
        fprintf(stderr, "render-test: an embedded plate failed to decode\n");
        ok = false;
    }

    render_frame();
    ok &= dump_ppm("render_initial.ppm");

    game_add_food_at(500.0f, 42.0f, 24);
    for (int i = 0; i < 42; i++)
        game_tick();
    game_handle_key('s');
    if (G.sharks[0].active) {
        float s = G.scale;
        Shark *sh = &G.sharks[0];
        sh->x = 142.0f * s;
        sh->y = G.groundY - 126.0f * s;
        sh->direction = 1;
        sh->facing = 1.0f;
        sh->attackTimer = 0.82f;
        sh->chargeTimer = 0.28f;
        sh->hunting = true;
        G.sharkBites[0] = (SharkBite){
            .active = true,
            .x = sh->x + 54.0f * s,
            .y = sh->y + 4.0f * s,
            .mouthX = sh->x + 54.0f * s,
            .mouthY = sh->y + 3.0f * s,
            .life = 0.86f,
            .maxLife = 1.18f,
            .victimSize = 1.45f,
            .victimFacing = 1.0f,
            .direction = 1,
            .species = 0,
            .palette = 0,
            .sharkIndex = 0,
            .seed = 0x5eedb17eu
        };
    }
    render_frame();
    ok &= dump_ppm("render_attack.ppm");

    for (int i = 42; i < 360; i++)
        game_tick();
    render_frame();
    ok &= dump_ppm("render_fishtank.ppm");

    G.screen = TITLE;
    G.frameCount = 0;
    render_frame(); ok &= dump_ppm("render_title.ppm");
    reef_start(RUSH);
    game_handle_key(KEY_ESC);
    render_frame(); ok &= dump_ppm("render_pause.ppm");
    game_handle_key(KEY_ESC);
    for (int t=0;t<5000 && G.screen==WATER;++t) {
        if (t%40==0 && G.rations>=1) {
            int best=-1;
            for (int i=0;i<MAX_FISH;++i) {
                Fish *f=&G.fish[i];
                if (!f->active || f->rested>0) continue;
                if (G.dive==1 && (G.diveMask & (1<<f->species))) continue;
                if (G.dive==2 && f->species!=G.target) continue;
                best=i; break;
            }
            if (best>=0) {
                G.mouseX=(int)G.fish[best].x; G.mouseY=(int)G.fish[best].y;
                game_handle_key(KEY_MOUSE);
            }
        }
        game_tick();
        if (!surveyCaptured && G.dive==1 && G.progress>=1) {
            surveyCaptured = true;
            render_frame(); ok &= dump_ppm("render_survey.ppm");
        }
    }
    render_frame(); ok &= dump_ppm("render_tour.ppm");
    reef_start(TANK);
    game_handle_key('j');
    render_frame(); ok &= dump_ppm("render_logbook.ppm");

    render_shutdown();
    game_shutdown();
    return ok ? 0 : 1;
}

static int run_interactive(const char *argv0)
{
    int w, h;
    if (!term_init(&w, &h)) {
        fprintf(stderr, "kilix-fishtank: needs an interactive kitty-protocol terminal\n");
        fprintf(stderr, "or run --selftest / --render-test.\n");
        return 1;
    }

    signal(SIGINT, on_signal);
    signal(SIGTERM, on_signal);
    atexit(audio_stop);
    atexit(term_shutdown);

    game_init(w, h, (uint32_t)time(NULL));
    profile_open();
    G.screen = TITLE;
    render_init(w, h);
    audio_start(argv0);

    const double frameMs = 1000.0 / 30.0;
    double next = now_ms();

    while (!G.quit) {
        int key;
        while ((key = term_poll_key()) != -1) {
            if (key == 'a' || key == 'A') {
                audio_toggle(argv0);
                continue;
            }
            game_handle_key(key);
        }

        game_tick();
        game_tick();

        render_frame();
        term_present(render_fb(), G.W, G.H);

        next += frameMs;
        double wait = next - now_ms();
        if (wait < -100.0) next = now_ms();
        sleep_ms(wait);
    }

    profile_close();
    audio_stop();
    render_shutdown();
    game_shutdown();
    return 0;
}

static bool parse_uint_arg(const char *text, unsigned *value)
{
    char *end = NULL;
    errno = 0;
    unsigned long parsed = strtoul(text, &end, 10);
    if (!text[0] || text[0] == '-' || errno == ERANGE || *end || parsed > UINT_MAX)
        return false;
    *value = (unsigned)parsed;
    return true;
}

static bool parse_ticks_arg(const char *text, int *value)
{
    char *end = NULL;
    errno = 0;
    long parsed = strtol(text, &end, 10);
    if (!text[0] || errno == ERANGE || *end || parsed < 1 || parsed > 10000000)
        return false;
    *value = (int)parsed;
    return true;
}

int main(int argc, char **argv)
{
    if (argc > 1 && !strcmp(argv[1], "--selftest")) {
        unsigned seed = 1337;
        int ticks = 7200;
        if (argc > 4 || (argc > 2 && !parse_uint_arg(argv[2], &seed)) ||
            (argc > 3 && !parse_ticks_arg(argv[3], &ticks))) {
            fprintf(stderr, "kilix-fishtank: invalid --selftest arguments\n");
            return 2;
        }
        return selftest(seed, ticks);
    }
    if (argc > 1 && !strcmp(argv[1], "--render-test")) {
        unsigned seed = 1337;
        if (argc > 3 || (argc > 2 && !parse_uint_arg(argv[2], &seed))) {
            fprintf(stderr, "kilix-fishtank: invalid --render-test arguments\n");
            return 2;
        }
        return render_test(seed);
    }
    if (argc == 2 && !strcmp(argv[1], "--sound-test")) {
        return audio_validate_assets(argv[0]) ? 0 : 1;
    }
    if (argc == 2 && !strcmp(argv[1], "--version")) {
        printf("kilix-fishtank 0.2.0\n");
        return 0;
    }
    if (argc > 1) {
        fprintf(stderr, "kilix-fishtank: unknown option '%s'\n", argv[1]);
        return 2;
    }
    return run_interactive(argv[0]);
}

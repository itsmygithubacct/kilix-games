#include "joustix.h"

#include <assert.h>
#include <stdio.h>
#include <stdlib.h>
#include <sys/wait.h>
#include <unistd.h>

GameState G;

/* Run with a fresh XDG_DATA_HOME supplied by the test target. */
int main(void)
{
    G.log.volume = 4;
    G.difficulty = 1;
    G.sound_on = true;
    profile_load();
    G.log.best[CREW] = 3400;
    G.log.furthest[SOLO] = 7;
    G.log.simple = 1;
    G.log.volume = 2;
    G.sound_on = false;
    assert(profile_save());
    G = (GameState){0};
    profile_load();
    assert(G.log.best[CREW] == 3400 && G.log.furthest[SOLO] == 7);
    assert(G.log.volume == 2 && G.log.simple && !G.sound_on);
    puts("PASS: flight records, unlocks and settings survive a reload");
    pid_t child = fork();
    assert(child >= 0);
    G.log.duel_wins[1]++;
    if (child == 0) {
        G.log.best[CREW] = 5300;
        _exit(profile_save() ? 0 : 1);
    }
    G.log.volume = 3;
    assert(profile_save());
    int status;
    assert(waitpid(child, &status, 0) == child && status == 0);
    profile_load();
    assert(G.log.duel_wins[1] == 2 && G.log.best[CREW] == 5300 && G.log.volume == 3);
    puts("PASS: simultaneous sessions preserve wins, best score and volume");
    assert(chdir(getenv("XDG_DATA_HOME")) == 0);
    FILE *f = fopen("joustix/flight-log", "w");
    assert(f);
    fputs("JX1 32455 -4", f);
    assert(fclose(f) == 0);
    G.log.volume = 4;
    profile_load();
    assert(G.log.volume == 4);
    puts("PASS: an incomplete record leaves the default volume intact");
    return 0;
}

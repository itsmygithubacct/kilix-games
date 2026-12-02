#include "joustix.h"

#include <errno.h>
#include <limits.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/file.h>
#include <sys/stat.h>
#include <unistd.h>

typedef struct {
    FlightLog log;
    int difficulty, sound;
} Profile;

static char directory[PATH_MAX];
static Profile previous;

static Profile current(void)
{
    return (Profile){ G.log, G.difficulty, G.sound_on };
}

static bool read_profile(Profile *p)
{
    char path[PATH_MAX + 16];
    snprintf(path, sizeof path, "%s/flight-log", directory);
    FILE *f = fopen(path, "r");
    if (!f) return false;
    Profile q = {0};
    int n = fscanf(f, "JX1 %9d %9d %9d %9d %9d %9d %9d %9d %9d %9d",
                   &q.log.volume, &q.log.simple, &q.difficulty, &q.sound,
                   &q.log.best[0], &q.log.furthest[0], &q.log.best[1],
                   &q.log.furthest[1], &q.log.duel_wins[0], &q.log.duel_wins[1]);
    fclose(f);
    if (n != 10 || (unsigned)q.log.volume > 4 || (unsigned)q.log.simple > 1 ||
        (unsigned)q.difficulty > 2 || (unsigned)q.sound > 1) return false;
    for (int i = 0; i < DUEL; i++)
        if (q.log.best[i] < 0 || q.log.furthest[i] < 0 || q.log.duel_wins[i] < 0) return false;
    *p = q;
    return true;
}

void profile_load(void)
{
    const char *base = getenv("XDG_DATA_HOME");
    bool xdg = base && *base == '/';
    if (!xdg) base = getenv("HOME");
    previous = current();
    if (!base || snprintf(directory, sizeof directory, "%s/%sjoustix", base,
                          xdg ? "" : ".local/share/") >= (int)sizeof directory) {
        directory[0] = 0;
        return;
    }
    if (read_profile(&previous)) {
        G.log = previous.log;
        G.sound_on = previous.sound;
        G.difficulty = previous.difficulty;
        G.high_score = G.log.best[SOLO];
    }
}

bool profile_save(void)
{
    Profile next = current(), disk;
    if (!memcmp(&next, &previous, sizeof next)) return true;
    if (!directory[0]) return false;
    for (char *p = directory + 1; ; p++) {
        if (*p && *p != '/') continue;
        char saved = *p;
        *p = 0;
        bool ok = mkdir(directory, 0700) == 0 || errno == EEXIST;
        *p = saved;
        if (!ok) return false;
        if (!saved) break;
    }
    char lock[PATH_MAX+16], path[PATH_MAX+16], tmp[PATH_MAX+16];
    snprintf(lock, sizeof lock, "%s/lock", directory);
    FILE *guard = fopen(lock, "a");
    if (!guard) return false;
    if (flock(fileno(guard), LOCK_EX)) { fclose(guard); return false; }
    disk = next;
    if (read_profile(&disk)) {
        for (int i = 0; i < DUEL; i++) {
            if (next.log.best[i] > disk.log.best[i]) disk.log.best[i] = next.log.best[i];
            if (next.log.furthest[i] > disk.log.furthest[i]) disk.log.furthest[i] = next.log.furthest[i];
        }
        disk.log.duel_wins[0] += next.log.duel_wins[0] - previous.log.duel_wins[0];
        disk.log.duel_wins[1] += next.log.duel_wins[1] - previous.log.duel_wins[1];
        if (next.log.volume != previous.log.volume) disk.log.volume = next.log.volume;
        if (next.log.simple != previous.log.simple) disk.log.simple = next.log.simple;
        if (next.difficulty != previous.difficulty) disk.difficulty = next.difficulty;
        if (next.sound != previous.sound) disk.sound = next.sound;
    }
    snprintf(path, sizeof path, "%s/flight-log", directory);
    snprintf(tmp, sizeof tmp, "%s/log.XXXXXX", directory);
    int fd = mkstemp(tmp);
    bool ok = false;
    if (fd >= 0) {
        int written = dprintf(fd, "JX1 %d %d %d %d %d %d %d %d %d %d\n",
            disk.log.volume, disk.log.simple, disk.difficulty, disk.sound,
            disk.log.best[0], disk.log.furthest[0], disk.log.best[1],
            disk.log.furthest[1], disk.log.duel_wins[0], disk.log.duel_wins[1]);
        ok = close(fd) == 0 && written > 0 && rename(tmp, path) == 0;
        if (!ok) unlink(tmp);
    }
    fclose(guard);
    if (ok) previous = next;
    return ok;
}

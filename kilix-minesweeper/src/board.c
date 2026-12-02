#include "board.h"
#include <stdlib.h>
#include <string.h>

bool valid_size(int w, int h, int mines) {
    return w >= 6 && w <= MAX_W && h >= 6 && h <= MAX_H && mines >= 1 && mines <= w * h / 4;
}
void blank(Board *b, int w, int h, int mines, uint32_t seed) {
    *b = (Board){.w = w, .h = h, .mines = mines, .seed = seed, .hit = -1};
}
static int neighbors(const Board *b, int i, int out[8]) {
    int count = 0, x = i % b->w, y = i / b->w;
    for (int dy = -1; dy <= 1; dy++)
        for (int dx = -1; dx <= 1; dx++) {
            if ((dx || dy) && x + dx >= 0 && x + dx < b->w && y + dy >= 0 && y + dy < b->h)
                out[count++] = i + dy * b->w + dx;
        }
    return count;
}
int flags(const Board *b) {
    int n = 0;
    for (int i = 0; i < b->w * b->h; i++)
        n += b->cover[i] == FLAG;
    return n;
}
void mark(Board *b, int i) {
    if (i >= 0 && i < b->w * b->h && b->phase <= ACTIVE && b->cover[i] != OPEN)
        b->cover[i] = (b->cover[i] + 1) % 3;
}
static void flood(Board *b, int i) {
    int queue[CAP], head = 0, tail = 0;
    if (b->cover[i] == OPEN || b->cover[i] == FLAG || b->phase != ACTIVE)
        return;
    if (b->clues[i] == 9) {
        b->hit = i;
        b->phase = SUNK;
        return;
    }
    queue[tail++] = i;
    b->cover[i] = OPEN;
    while (head < tail) {
        int cell = queue[head++], adj[8];
        b->opened++;
        if (b->clues[cell])
            continue;
        int count = neighbors(b, cell, adj);
        for (int j = 0; j < count; j++) {
            int next = adj[j];
            if (b->cover[next] != OPEN && b->cover[next] != FLAG) {
                b->cover[next] = OPEN;
                queue[tail++] = next;
            }
        }
    }
    if (b->opened == b->w * b->h - b->mines)
        b->phase = CLEARED;
}
void reveal(Board *b, int i) {
    if (i < 0 || i >= b->w * b->h || b->phase != ACTIVE)
        return;
    if (b->cover[i] != OPEN) {
        flood(b, i);
        return;
    }
    int adj[8], count = neighbors(b, i, adj), marked = 0;
    for (int j = 0; j < count; j++)
        marked += b->cover[adj[j]] == FLAG;
    if (marked == b->clues[i])
        for (int j = 0; j < count; j++)
            flood(b, adj[j]);
}
/* Subtract one visible clue equation from another when its hidden
 * neighbors form a subset. Only the cells in the difference can change. */
static int frontier(const Board *b, int i, int hidden[8], int *remaining) {
    int adj[8], count = neighbors(b, i, adj), n = 0;
    *remaining = b->clues[i];
    for (int j = 0; j < count; j++) {
        if (b->cover[adj[j]] == FLAG)
            (*remaining)--;
        else if (b->cover[adj[j]] != OPEN)
            hidden[n++] = adj[j];
    }
    return n;
}
static bool subtract_clues(Board *b) {
    for (int i = 0; i < b->w * b->h; i++) {
        if (b->cover[i] != OPEN || !b->clues[i])
            continue;
        int small[8], rs, ns = frontier(b, i, small, &rs);
        if (!ns)
            continue;
        for (int dy = -2; dy <= 2; dy++)
            for (int dx = -2; dx <= 2; dx++) {
                int x = i % b->w + dx, y = i / b->w + dy;
                if (x < 0 || y < 0 || x >= b->w || y >= b->h)
                    continue;
                int j = y * b->w + x;
                if (b->cover[j] != OPEN || !b->clues[j])
                    continue;
                int big[8], rb, nb = frontier(b, j, big, &rb);
                if (nb <= ns || (rb != rs && rb - rs != nb - ns))
                    continue;
                int diff[8], nd = 0;
                for (int k = 0; k < nb; k++) {
                    int t = 0;
                    while (t < ns && big[k] != small[t])
                        t++;
                    if (t == ns)
                        diff[nd++] = big[k];
                }
                if (nd != nb - ns)
                    continue;
                for (int k = 0; k < nd; k++) {
                    if (rb == rs)
                        flood(b, diff[k]);
                    else
                        b->cover[diff[k]] = FLAG;
                }
                return true;
            }
    }
    return false;
}
bool deduce(Board *b) {
    int before = b->opened + flags(b), n = b->w * b->h;
    for (int i = 0; i < n && b->phase == ACTIVE; i++) {
        if (b->cover[i] != OPEN)
            continue;
        int adj[8], count = neighbors(b, i, adj), unknown = 0, marked = 0;
        for (int j = 0; j < count; j++) {
            int state = b->cover[adj[j]];
            marked += state == FLAG;
            unknown += state != OPEN && state != FLAG;
        }
        if (!unknown)
            continue;
        if (marked == b->clues[i])
            reveal(b, i);
        else if (marked + unknown == b->clues[i]) {
            for (int j = 0; j < count; j++)
                if (b->cover[adj[j]] != OPEN)
                    b->cover[adj[j]] = FLAG;
        }
    }
    if (b->phase == ACTIVE && flags(b) == b->mines)
        for (int i = 0; i < n; i++)
            flood(b, i);
    return b->opened + flags(b) > before || (b->phase == ACTIVE && subtract_clues(b));
}
static uint32_t random32(uint32_t *state) {
    uint32_t x = *state;
    x ^= x << 13;
    x ^= x >> 17;
    x ^= x << 5;
    return *state = x;
}
static void plant(Board *b, int cell) {
    int adj[8], count = neighbors(b, cell, adj);
    b->clues[cell] = 9;
    for (int i = 0; i < count; i++)
        if (b->clues[adj[i]] != 9)
            b->clues[adj[i]]++;
}
static bool provable(const Board *b, int first) {
    Board proof = *b;
    flood(&proof, first);
    while (proof.phase == ACTIVE && deduce(&proof)) {
    }
    return proof.phase == CLEARED;
}
bool generate(Board *b, int first, bool logic) {
    if (b->phase != READY || !valid_size(b->w, b->h, b->mines) || first < 0 ||
        first >= b->w * b->h || b->cover[first] == FLAG)
        return false;
    int n = b->w * b->h;
    uint32_t rng = b->seed ? b->seed : 1;
    int pool[CAP], count = 0;
    for (int i = 0; i < n; i++)
        if (abs(i % b->w - first % b->w) > 1 || abs(i / b->w - first / b->w) > 1)
            pool[count++] = i;
    for (int attempt = 0; attempt < 40; attempt++) {
        Board trial;
        blank(&trial, b->w, b->h, 0, b->seed);
        trial.phase = ACTIVE;
        /* Try unbiased layouts first. At high densities build a field in
         * random order, retaining each additional mine only if the new
         * field still has a deductive path from the chosen opening. */
        bool incremental = logic && attempt >= 32;
        for (int m = 0; m < count && trial.mines < b->mines; m++) {
            int j = m + (int)(random32(&rng) % (count - m)), cell = pool[j];
            pool[j] = pool[m];
            pool[m] = cell;
            Board next = trial;
            plant(&next, cell);
            next.mines++;
            if (!incremental || provable(&next, first))
                trial = next;
        }
        if (trial.mines != b->mines || (logic && !incremental && !provable(&trial, first)))
            continue;
        memcpy(trial.cover, b->cover, sizeof trial.cover);
        *b = trial;
        flood(b, first);
        return true;
    }
    return false;
}

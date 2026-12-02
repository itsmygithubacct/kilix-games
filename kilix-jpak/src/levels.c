/* The campaign: four worlds of three stages, a boss arena and a secret
 * vault each.  Maps are hand-placed character grids (levels_maps.h).
 *
 * Legend
 *   .  empty            #  solid             +  background wall
 *   =  one-way ledge    ^  floor spikes      v  ceiling spikes
 *   ~  molten / plasma  w  water             C  cracked block
 *   F  false wall       <  belt left         >  belt right
 *   _  crumbling grate  S  spring            !  updraft fan
 *   L  laser emitter    %  thorns
 *   P  start            X  exit gate         K  checkpoint beacon
 *   o  bolt             R  relic             H  heart          1  extra life
 *   ?  hint sign        B  boss
 *   mmm  sideways lift  nnn  vertical lift
 *   c crawler  h hopper  t turret  b bat  f spore  k beetle  s sentinel
 *   d dripper (ceiling crystal that drops)
 */
#include "kilix_jpak.h"

#include <stdio.h>
#include <string.h>

#include "levels_maps.h"

static const char *const HINTS_1_1[] = {
    "RUN WITH ARROWS OR A D.  JUMP WITH SPACE OR Z.",
    "HOLD JUMP IN THE AIR TO FIRE THE JETPACK.",
    "SHOOT WITH X OR J, OR LAND ON A ROBOT.",
    "SHOOT CRACKED BLOCKS.  SECRETS HIDE BEHIND THEM.",
    NULL
};
static const char *const HINTS_2_1[] = {
    "SPRINGS THROW YOU HIGH.  CRYSTALS FALL FROM ABOVE.",
    NULL
};
static const char *const HINTS_2_2[] = {
    "THE WAY OUT IS AT THE TOP OF THE SHAFT.",
    NULL
};
static const char *const HINTS_3_1[] = {
    "IN WATER, TAP JUMP TO SWIM.  THE TANK REFILLS.",
    "FANS LIFT YOU.  THORNS STING.",
    NULL
};
static const char *const HINTS_4_1[] = {
    "LASER GATES PULSE.  WAIT FOR THE GLOW TO FADE.",
    NULL
};
static const char *const HINTS_4_2[] = {
    "RIDE THE LIFTS UP AND OUT OF THE VENTS.",
    NULL
};

static const LevelDef DEFS[LEVEL_COUNT] = {
    {"HANGAR WAKE-UP", "EVERY SALVAGER STARTS SOMEWHERE", 0, LK_STAGE, 0, W1_1, HINTS_1_1},
    {"CONVEYOR CANYON", "MIND THE BELTS.  MIND THE DROP", 0, LK_STAGE, 0, W1_2, NULL},
    {"SLAG WORKS", "HOT METAL, COLD ROBOTS", 0, LK_STAGE, 0, W1_3, NULL},
    {"CRUSHER CRANE", "THE YARD BOSS WANTS ITS SCRAP BACK", 0, LK_BOSS, BOSS_CRANE, W1_B, NULL},
    {"SCRAP VAULT", "A SECRET STASH ON THE BELTS", 0, LK_SECRET, 0, W1_S, NULL},

    {"CRYSTAL DRIFT", "THE MINES HUM IN THE DARK", 1, LK_STAGE, 0, W2_1, HINTS_2_1},
    {"DEEP SHAFT", "UP IS THE ONLY WAY OUT", 1, LK_STAGE, 0, W2_2, HINTS_2_2},
    {"SHARD BRIDGE", "DON'T LOOK DOWN.  REALLY", 1, LK_STAGE, 0, W2_3, NULL},
    {"PRISM WARDEN", "IT SEES IN EVERY COLOUR", 1, LK_BOSS, BOSS_WARDEN, W2_B, NULL},
    {"GEODE VAULT", "SPRINGS ALL THE WAY DOWN", 1, LK_SECRET, 0, W2_S, NULL},

    {"GREENHOUSE GATE", "SOMEONE LEFT THE SPRINKLERS ON", 2, LK_STAGE, 0, W3_1, HINTS_3_1},
    {"FAN TOWER", "CATCH THE BREEZE", 2, LK_STAGE, 0, W3_2, NULL},
    {"BRAMBLE MARSH", "EVERYTHING HERE HAS THORNS", 2, LK_STAGE, 0, W3_3, NULL},
    {"THORNBACK", "THE GARDEN BITES BACK", 2, LK_BOSS, BOSS_THORNBACK, W3_B, NULL},
    {"LILY VAULT", "RIDE THE UPDRAFTS", 2, LK_SECRET, 0, W3_S, NULL},

    {"COOLANT LINE", "THE STATION'S HEART IS NEAR", 3, LK_STAGE, 0, W4_1, HINTS_4_1},
    {"REACTOR CLIMB", "RISE ABOVE THE PLASMA", 3, LK_STAGE, 0, W4_2, HINTS_4_2},
    {"CORE GANTRY", "ONE LAST WALK", 3, LK_STAGE, 0, W4_3, NULL},
    {"THE HOARDER", "IT KEPT EVERYTHING.  EVEN THE STARS", 3, LK_BOSS, BOSS_HOARDER, W4_B, NULL},
    {"STAR VAULT", "THE HOARDER'S PRIVATE COLLECTION", 3, LK_SECRET, 0, W4_S, NULL},
};

static const char *const WORLD_NAMES[WORLD_COUNT] = {
    "RUST DOCKS", "GLOW MINES", "HYDRO GARDENS", "STAR CORE"
};

const LevelDef *level_def(int index)
{
    if (index < 0 || index >= LEVEL_COUNT) return NULL;
    return &DEFS[index];
}

const char *world_name(int world)
{
    return world >= 0 && world < WORLD_COUNT ? WORLD_NAMES[world] : "?";
}

const char *level_code(int index, char *buf, size_t len)
{
    const LevelDef *d = level_def(index);
    if (!d) { snprintf(buf, len, "?"); return buf; }
    int k = index % LEVELS_PER_WORLD;
    if (d->kind == LK_BOSS) snprintf(buf, len, "%d-B", d->world + 1);
    else if (d->kind == LK_SECRET) snprintf(buf, len, "%d-S", d->world + 1);
    else snprintf(buf, len, "%d-%d", d->world + 1, k + 1);
    return buf;
}

bool level_is_secret(int index)
{
    const LevelDef *d = level_def(index);
    return d && d->kind == LK_SECRET;
}

/* The campaign skips secret vaults; they are reached from the map. */
int level_campaign_next(int index)
{
    if (index < 0 || index >= LEVEL_COUNT) return -1;
    if (level_is_secret(index)) return -1;
    int next = index + 1;
    while (next < LEVEL_COUNT && level_is_secret(next)) next++;
    return next < LEVEL_COUNT ? next : -1;
}

static int tile_for(char c)
{
    switch (c) {
    case '#': return T_SOLID;
    case '+': return T_BACK;
    case '=': return T_PLATFORM;
    case '^': return T_SPIKE_UP;
    case 'v': return T_SPIKE_DOWN;
    case '~': return T_LIQUID;
    case 'w': return T_WATER;
    case 'C': return T_CRACKED;
    case 'F': return T_FAKE;
    case '<': return T_CONV_L;
    case '>': return T_CONV_R;
    case '_': return T_CRUMBLE;
    case 'S': return T_SPRING;
    case '!': return T_FAN;
    case 'L': return T_LASER;
    case '%': return T_THORN;
    default: return -1;
    }
}

static int ent_for(char c)
{
    switch (c) {
    case 'o': return E_BOLT;
    case 'R': return E_RELIC;
    case 'H': return E_HEART;
    case '1': return E_ONEUP;
    case 'K': return E_CHECKPOINT;
    case 'X': return E_EXIT;
    case '?': return E_HINT;
    case 'B': return E_BOSS;
    case 'c': return E_CRAWLER;
    case 'h': return E_HOPPER;
    case 't': return E_TURRET;
    case 'b': return E_BAT;
    case 'f': return E_SPORE;
    case 'k': return E_BEETLE;
    case 's': return E_SENTINEL;
    case 'd': return E_DRIPPER;
    default: return -1;
    }
}

static bool add_ent(Level *L, int kind, int x, int y, int arg)
{
    if (L->ent_count >= MAX_ENTITIES) return false;
    EntSpawn *s = &L->ents[L->ent_count++];
    s->kind = (uint8_t)kind;
    s->x = (int16_t)x;
    s->y = (int16_t)y;
    s->arg = (int8_t)arg;
    return true;
}

static void flood_secret(Level *L, int x, int y, uint16_t id)
{
    /* iterative flood fill over connected false walls */
    static int16_t stack[MAX_LW * MAX_LH][2];
    int top = 0;
    stack[top][0] = (int16_t)x; stack[top][1] = (int16_t)y; top++;
    L->secret_id[y][x] = id;
    while (top > 0) {
        top--;
        int cx = stack[top][0], cy = stack[top][1];
        static const int d[4][2] = {{1,0},{-1,0},{0,1},{0,-1}};
        for (int i = 0; i < 4; i++) {
            int nx = cx + d[i][0], ny = cy + d[i][1];
            if (nx < 0 || ny < 0 || nx >= L->w || ny >= L->h) continue;
            if (L->t[ny][nx] != T_FAKE || L->secret_id[ny][nx]) continue;
            L->secret_id[ny][nx] = id;
            stack[top][0] = (int16_t)nx; stack[top][1] = (int16_t)ny; top++;
        }
    }
}

bool level_parse(int index, Level *L, char *error, size_t error_len)
{
    const LevelDef *d = level_def(index);
    if (!d) { snprintf(error, error_len, "no level %d", index + 1); return false; }
    memset(L, 0, sizeof *L);
    L->index = index;
    L->world = d->world;
    L->kind = d->kind;
    L->boss = d->boss;
    L->name = d->name;
    L->tagline = d->tagline;
    L->hints = d->hints;
    L->spawn_x = L->exit_x = -1;
    int h = 0, w = 0;
    while (d->rows[h]) {
        int len = (int)strlen(d->rows[h]);
        if (len > w) w = len;
        h++;
    }
    if (h < 8 || h > MAX_LH || w < 16 || w > MAX_LW) {
        snprintf(error, error_len, "%s: size %dx%d out of range", d->name, w, h);
        return false;
    }
    L->w = w; L->h = h;
    int hint = 0;
    for (int y = 0; y < h; y++) {
        const char *row = d->rows[y];
        int len = (int)strlen(row);
        for (int x = 0; x < w; x++) {
            char c = x < len ? row[x] : '.';
            if (c == '.') continue;
            int t = tile_for(c);
            if (t >= 0) { L->t[y][x] = (uint8_t)t; continue; }
            if (c == 'P') {
                if (L->spawn_x >= 0) {
                    snprintf(error, error_len, "%s: two starts", d->name);
                    return false;
                }
                L->spawn_x = x; L->spawn_y = y;
                continue;
            }
            if (c == 'm' || c == 'n') {
                if (x > 0 && row[x - 1] == c) continue;   /* continuation */
                int span = 1;
                while (x + span < len && row[x + span] == c) span++;
                if (!add_ent(L, c == 'm' ? E_PLAT_H : E_PLAT_V, x, y, span)) goto full;
                continue;
            }
            int e = ent_for(c);
            if (e < 0) {
                snprintf(error, error_len, "%s: unknown cell '%c' at %d,%d",
                         d->name, c, x, y);
                return false;
            }
            if (e == E_EXIT) {
                if (L->exit_x >= 0) {
                    snprintf(error, error_len, "%s: two exits", d->name);
                    return false;
                }
                L->exit_x = x; L->exit_y = y;
            }
            int arg = 0;
            if (e == E_HINT) arg = hint++;
            if (!add_ent(L, e, x, y, arg)) goto full;
            if (e == E_BOLT) L->bolt_total++;
            else if (e == E_RELIC) L->relic_total++;
            else if (e >= E_CRAWLER && e <= E_DRIPPER) L->enemy_total++;
        }
    }
    L->hint_count = hint;
    /* cells holding a pickup or a creature inside an interior keep its back
     * wall: fill empty cells that sit between back-wall cells */
    for (int pass = 0; pass < 3; pass++)
        for (int y = 0; y < h; y++) {
            int len = (int)strlen(d->rows[y]);
            for (int x = 0; x < w && x < len; x++) {
                if (L->t[y][x] != T_EMPTY || d->rows[y][x] == '.') continue;
                int n = 0;
                if (x > 0 && L->t[y][x - 1] == T_BACK) n++;
                if (x + 1 < w && L->t[y][x + 1] == T_BACK) n++;
                if (y > 0 && L->t[y - 1][x] == T_BACK) n++;
                if (y + 1 < h && L->t[y + 1][x] == T_BACK) n++;
                if (n >= 2) L->t[y][x] = T_BACK;
            }
        }
    /* hint texts are listed left to right */
    for (int i = 0; i < L->ent_count; i++) {
        if (L->ents[i].kind != E_HINT) continue;
        int rank = 0;
        for (int j = 0; j < L->ent_count; j++)
            if (L->ents[j].kind == E_HINT &&
                (L->ents[j].x < L->ents[i].x ||
                 (L->ents[j].x == L->ents[i].x && L->ents[j].y < L->ents[i].y)))
                rank++;
        L->ents[i].arg = (int8_t)rank;
    }
    if (L->spawn_x < 0) { snprintf(error, error_len, "%s: no start", d->name); return false; }
    if (L->exit_x < 0) { snprintf(error, error_len, "%s: no exit", d->name); return false; }
    if (d->hints) {
        int n = 0;
        while (d->hints[n]) n++;
        if (n != hint) {
            snprintf(error, error_len, "%s: %d hint signs for %d hints",
                     d->name, hint, n);
            return false;
        }
    } else if (hint) {
        snprintf(error, error_len, "%s: hint signs without text", d->name);
        return false;
    }
    int want = d->kind == LK_BOSS ? 0 : RELICS_PER_LEVEL;
    if (L->relic_total != want) {
        snprintf(error, error_len, "%s: %d relics, want %d", d->name,
                 L->relic_total, want);
        return false;
    }
    if (d->kind == LK_BOSS) {
        bool boss = false;
        for (int i = 0; i < L->ent_count; i++) if (L->ents[i].kind == E_BOSS) boss = true;
        if (!boss) { snprintf(error, error_len, "%s: no boss", d->name); return false; }
    }
    uint16_t ids = 0;
    for (int y = 0; y < h; y++)
        for (int x = 0; x < w; x++)
            if (L->t[y][x] == T_FAKE && !L->secret_id[y][x]) {
                if (ids >= 8) {
                    snprintf(error, error_len, "%s: too many secret rooms", d->name);
                    return false;
                }
                flood_secret(L, x, y, ++ids);
            }
    L->secret_total = ids;
    return true;
full:
    snprintf(error, error_len, "%s: too many entities", d->name);
    return false;
}

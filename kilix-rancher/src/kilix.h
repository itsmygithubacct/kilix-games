/*
 * Kilix Rancher - an original creature-raising game for Kitty terminals.
 *
 * Game rules live in data.c, game.c, minigame.c, battle.c, life.c and
 * save.c; the renderer (gfx.c, render*.c) only reads GameState.  A headless
 * run and an interactive run therefore share every rule.
 */
#ifndef KILIX_H
#define KILIX_H

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>
#include <stdio.h>

#define KILIX_RANCHER_VERSION "1.0.0"

#define TICK_DT (1.0f / 60.0f)
#define STAT_COUNT 6
#define DRILL_COUNT 6
#define ITEM_COUNT 4
#define MOVE_COUNT 6
#define RANK_COUNT 6
#define RIVALS_PER_LEAGUE 3
#define OPPONENT_COUNT (RANK_COUNT * RIVALS_PER_LEAGUE)
#define RIVAL_MOVE_COUNT 3
#define SEASON_COUNT 4
#define JOURNAL_PAGES 9
#define HALL_SIZE 10
#define HAPPENING_COUNT 14
#define CUP_BOUTS 3
#define DRILL_MAX_LEVEL 5

#define WEEKS_PER_YEAR 48
#define WEEKS_PER_SEASON 12

/* Memory drill (Bell-and-Ember) reveal cadence, shared by the tick that
 * advances the sequence and the renderer that lights the sparks. */
#define MEMO_SLOT 0.62f
#define MEMO_LIT  0.40f

/* Heart drill (rhythm): a steady heartbeat the player taps along to. */
#define RHY_BEATS    5
#define RHY_FIRST    1.0f
#define RHY_PERIOD   0.80f
#define RHY_WINDOW   0.28f
#define RHY_APPROACH 0.80f

/* Ranch economy.  Rent (by difficulty) every 4-week month, first month free;
 * missing it is an eviction.  Hunger climbs weekly and must be fed down. */
#define MONTH_WEEKS   4
#define BANK_ACTIONS  6
#define HUNGER_WARN   75
#define HUNGER_STARVE 90

#define ACADEMY_COST  300
#define ACADEMY_GAIN  9
#define ACADEMY_ANIM  2.2f

/* Battle tuning shared by the rules and the renderer. */
#define BATTLE_SECONDS   60.0f
#define GUARD_TIME       0.70f   /* a brace lasts this long */
#define PARRY_WINDOW     0.24f   /* the first part of a brace is a parry */
#define GUARD_COST       8.0f
#define GUARD_COOLDOWN   0.35f

enum {
    KEY_ENTER = 1000,
    KEY_BACKSPACE,
    KEY_TAB,
    KEY_ESC,
    KEY_UP,
    KEY_DOWN,
    KEY_RIGHT,
    KEY_LEFT,
    KEY_PAUSE,      /* P / gamepad start: open the pause menu */
    KEY_HELP        /* F1 / ?: controls */
};

typedef enum {
    SCREEN_TITLE,
    SCREEN_NAMING,
    SCREEN_RANCH,
    SCREEN_TRAINING,
    SCREEN_CARE,
    SCREEN_ARENA,
    SCREEN_BATTLE,
    SCREEN_EVENT,
    SCREEN_JOURNAL,
    SCREEN_CREDITS,
    SCREEN_CHAMPION,
    SCREEN_DRILL,
    SCREEN_ACADEMY,
    SCREEN_DOJO,
    SCREEN_BANK,
    SCREEN_SETTINGS,
    SCREEN_HELP,
    SCREEN_HALL,
    SCREEN_COUNT
} Screen;

typedef enum {
    MG_TIMING,     /* Claw    - stop the sweep in the sweet spot */
    MG_REACTION,   /* Agility - press the instant the cue flashes */
    MG_MEMORY,     /* Focus   - repeat the ember sequence */
    MG_MASH,       /* Flame   - mash to fill the flame gauge */
    MG_HOLD,       /* Guard   - keep the drifting marker centered */
    MG_RHYTHM,     /* Heart   - tap each beat on time */
    MG_TYPE_COUNT
} MinigameType;

typedef struct {
    int drill;
    MinigameType type;
    int phase;                 /* 0 intro, 1 playing, 2 finished */
    float clock;
    int round;
    int rounds;
    float quality;
    float feedback;
    int level;                 /* drill mastery level at the start (1..5) */

    float marker;
    float marker_vel;
    float target;
    float half;

    float cue_at;
    bool cue_live;

    int seq[10];
    int seq_len;
    int seq_pos;
    bool showing;

    int taps;
    int taps_target;
    int streak;                /* consecutive good rounds/beats (juice) */

    char banner[48];
} MinigameState;

typedef enum {
    STAT_LIFE,
    STAT_POWER,
    STAT_INTELLECT,
    STAT_DEFENSE,
    STAT_SPEED,
    STAT_SKILL
} StatKind;

typedef enum {
    SEASON_BLOOM,
    SEASON_SUN,
    SEASON_HARVEST,
    SEASON_FROST
} Season;

typedef enum {
    LIFE_KIT,
    LIFE_PRIME,
    LIFE_SEASONED,
    LIFE_ELDER
} LifeStage;

typedef enum {
    EVENT_NONE,
    EVENT_TRAIN,
    EVENT_REST,
    EVENT_FEED,
    EVENT_BATTLE_RESULT,
    EVENT_RANK_UP,
    EVENT_RENT,
    EVENT_EVICTION,
    EVENT_HAPPENING,   /* a weekly happening, possibly with a choice */
    EVENT_RETIREMENT,  /* the Kilix's life has run its course */
    EVENT_CUP_RESULT,  /* a festival cup ended (won or lost) */
    EVENT_MOVE_LEARNED,
    EVENT_CUP_NOTICE   /* the season cup is this week */
} EventKind;

typedef enum {
    BATTLE_READY,      /* intro card; Esc backs out freely */
    BATTLE_COUNTDOWN,  /* 3-2-1 before the bell */
    BATTLE_ACTIVE,
    BATTLE_FINISHED
} BattlePhase;

typedef enum {
    SFX_MOVE,
    SFX_CONFIRM,
    SFX_TRAIN,
    SFX_HIT,
    SFX_WIN,
    SFX_LOSE,
    SFX_PARRY,         /* an early guard turns a blow */
    SFX_STAGGER,       /* either fighter is knocked off balance */
    SFX_CUP_WIN,       /* a seasonal cup is swept */
    SFX_HALL_ENTRY,    /* a retiring Kilix takes a place in the Hall */
    SFX_COUNT
} SoundId;

typedef enum {
    MOVE_FX_NONE,
    MOVE_FX_DRAIN,     /* steals Will from the target */
    MOVE_FX_POWERUP,   /* next landed hit x1.5, small heal */
    MOVE_FX_STAGGER,   /* a landed hit always staggers */
    MOVE_FX_PUSH       /* knocks the target back */
} MoveEffect;

typedef enum {
    STYLE_BRAWLER,     /* closes in, short wind-ups */
    STYLE_KITER,       /* keeps its distance */
    STYLE_WALL,        /* braces against big hits */
    STYLE_TRICKSTER    /* feints and drains Will */
} RivalStyle;

typedef enum {
    DIFF_COZY,
    DIFF_STANDARD,
    DIFF_FIERCE,
    DIFF_COUNT
} Difficulty;

typedef struct {
    int value[STAT_COUNT];
} Stats;

typedef struct {
    char name[24];
    Stats stats;
    int fatigue;
    int stress;
    int bond;
    int form;
    int hunger;
    int age_weeks;             /* this Kilix's own age */
    int lifespan;              /* weeks this Kilix will live */
    int vigor;                 /* good-care weeks banked toward lifespan */
    int rank;
    int rank_wins;
    int total_wins;
    int total_losses;
    int cups_won;
    int generation;            /* 1 for the first Kilix of a ranch */
    unsigned personality_seed;
} Monster;

typedef struct {
    const char *name;
    const char *subtitle;
    const char *description;
    StatKind primary;
    StatKind secondary;
    int min_gain;
    int max_gain;
    int fatigue;
    int stress;
    int success;
    int inspires;              /* MOVES[] index a great session may teach */
} DrillInfo;

typedef struct {
    const char *name;
    const char *description;
    int cost;
    int fatigue;
    int stress;
    int bond;
    int form;
    int satiety;
} ItemInfo;

typedef struct {
    const char *name;
    const char *description;
    int cost;                  /* Will spent */
    int power;
    int accuracy;
    float min_range;
    float max_range;
    StatKind scaling;
    int price;                 /* gold to learn it; 0 = known from the start */
    MoveEffect effect;
} MoveInfo;

typedef struct {
    const char *name;
    int cost;
    int power;
    int accuracy;
    float min_range;
    float max_range;
    StatKind scaling;
    MoveEffect effect;
} RivalMove;

typedef struct {
    const char *name;
    const char *species;
    const char *epithet;
    const char *sprite;        /* asset path of the plate */
    const char *atlas;         /* six 320 px pose cells */
    int ground;                /* bottom edge of grounded poses */
    uint32_t color;
    uint32_t accent;
    int league;                /* 0..RANK_COUNT-1 */
    bool warden;               /* the league's final rival */
    Stats stats;
    int guts_rate;
    int prize;
    RivalStyle style;
    RivalMove moves[RIVAL_MOVE_COUNT];
    const char *taunt;
} OpponentInfo;

typedef struct {
    const char *title;
    const char *text;
    const char *choice[2];     /* NULL choice[0]: no choice, just continue */
    int season;                /* -1 any season, else the only season */
} HappeningInfo;

#define EVENT_MAX_CHOICES 2

typedef struct {
    EventKind kind;
    float timer;
    float duration;
    int index;
    bool success;
    bool great;
    StatKind primary;
    StatKind secondary;
    int gain_primary;
    int gain_secondary;
    int money_delta;
    int choice_count;
    int choice;                /* highlighted choice */
    char choice_label[EVENT_MAX_CHOICES][40];
    char title[64];
    char detail[256];
} EventState;

/* One-shot presentation cues the rules raise and the renderer turns into
 * particles, floating numbers and shake.  The rules never read them back,
 * so they cannot change an outcome. */
typedef enum {
    FX_HIT,           /* a landed hit: amount = damage */
    FX_MISS,
    FX_DODGE,
    FX_GUARD,         /* a braced hit: amount = damage taken */
    FX_PARRY,
    FX_CRIT,          /* a Blaze critical: amount = damage */
    FX_COUNTER,       /* a wind-up was interrupted */
    FX_SULK,          /* the Kilix ignored a command */
    FX_POWERUP,
    FX_DRAIN,
    FX_KO,
    FX_WINDUP,
    FX_STAGGER
} FxKind;

#define FX_QUEUE 32
typedef struct {
    FxKind kind;
    int target;        /* 0 = the Kilix side, 1 = the rival side */
    int amount;
} FxEvent;

typedef struct {
    BattlePhase phase;
    int opponent;
    float timer;
    float intro_timer;
    float countdown;
    float player_hp;
    float enemy_hp;
    float player_max_hp;
    float enemy_max_hp;
    float player_guts;
    float enemy_guts;
    float distance;            /* 0 touching .. 1 far apart */
    float player_cooldown;
    float enemy_cooldown;
    float player_anim;         /* lunge animation clock (cosmetic) */
    float enemy_anim;
    int player_anim_move;
    int enemy_anim_move;
    bool player_anim_hit;
    bool enemy_anim_hit;
    float hurt_player;         /* hurt flash (cosmetic) */
    float hurt_enemy;
    float enemy_windup;        /* >0 while the rival winds up a strike */
    float enemy_windup_total;
    int enemy_pending;         /* rival move index being wound up */
    float player_guard;        /* >0 while bracing */
    float guard_age;           /* seconds since the brace began */
    float guard_cooldown;
    float enemy_guard;
    float player_stagger;
    float enemy_stagger;
    float sulk;                /* the Kilix is ignoring commands */
    bool power_up;             /* next landed hit x1.5 */
    bool enemy_power_up;       /* the rival's next landed hit x1.5 */
    float move_timer;          /* held movement impulse */
    int move_dir;              /* -1 closer, +1 farther */
    float hitstop;
    float slowmo;
    float shake;
    float flash;
    int selected_move;
    int last_damage;
    int winner;                /* -1 rival, 0 draw/unset, 1 Kilix */
    bool autopilot;
    bool demo;                 /* attract-mode exhibition */
    bool cup;                  /* a festival cup bout */
    int cup_bout;              /* 0..CUP_BOUTS-1 */
    int cup_purse;             /* earned so far in this cup */
    float rival_scale;         /* stat multiplier (difficulty, cups) */
    int hits_landed;
    int hits_taken;
    int parries;
    int crits;
    char callout[96];
    float callout_timer;
    FxEvent fx[FX_QUEUE];
    unsigned fx_head;          /* total cues ever raised */
} BattleState;

typedef struct {
    int volume;                /* 0..10 */
    bool shake;
    bool flashes;
    bool hints;
    int difficulty;            /* default for new ranches */
} Settings;

typedef struct {
    char name[24];
    int generation;
    int weeks;                 /* age at the end */
    int rank;
    int wins;
    int losses;
    int cups;
    int rating;
    int score;
    int difficulty;
    int cause;                 /* 0 retired, 1 evicted */
} HallEntry;

typedef struct {
    HallEntry entries[HALL_SIZE];
    int count;
} Hall;

/* Rows shared by the rules and the renderer. */
enum { TITLE_CONTINUE, TITLE_NEW, TITLE_HALL, TITLE_SETTINGS, TITLE_QUIT,
       TITLE_ROWS };
enum {
    RANCH_DRILLS, RANCH_ACADEMY, RANCH_DOJO, RANCH_CARE, RANCH_CATNAP,
    RANCH_BANK, RANCH_ARENA, RANCH_JOURNAL, RANCH_ROWS
};
enum { SET_VOLUME, SET_SOUND, SET_SHAKE, SET_FLASHES, SET_HINTS,
       SET_DIFFICULTY, SET_BACK, SET_ROWS };
enum { PAUSE_RESUME, PAUSE_SETTINGS, PAUSE_HELP, PAUSE_HALL, PAUSE_SAVE,
       PAUSE_FORFEIT, PAUSE_ABANDON, PAUSE_TITLE, PAUSE_QUIT };

#define HOTSPOT_MAX 64
typedef struct {
    int x, y, w, h;
    int id;
} Hotspot;

/* Hotspot ids: a menu row (hover selects, click confirms) or a key. */
#define HOT_MENU(i) (0x10000 | (i))
#define HOT_KEY(k)  (0x20000 | (k))

typedef struct {
    int screen;
    int previous_screen;
    int return_screen;         /* where Settings/Help/Hall go back to */
    int W, H;
    bool quit;
    bool headless;

    int cursor;
    int title_cursor;
    int drill_cursor;
    int care_cursor;
    int arena_cursor;
    int academy_cursor;
    int dojo_cursor;
    int bank_cursor;
    int settings_cursor;
    int academy_phase;
    float academy_clock;
    int academy_choice;
    int journal_page;
    int naming_difficulty;

    bool paused;
    int pause_cursor;
    bool confirm_quit;         /* pause: a second press really leaves */

    float time;
    float screen_time;
    float idle_time;           /* seconds without input (attract mode) */
    float toast_timer;
    float autosave_flash;
    float ambient_phase;
    unsigned rng;

    int total_weeks;           /* ranch calendar */
    int money;
    int bank;
    uint32_t moves_known;
    uint32_t beaten;           /* rivals beaten in league play (bitmask) */
    int rent_paid_weeks;
    int difficulty;
    int drill_xp[DRILL_COUNT];
    int trophies[SEASON_COUNT];/* best cup tier won + 1 per season, 0 none */
    int last_happening_week;
    bool pending_promotion;
    bool pending_happening;
    bool pending_retirement;
    bool pending_move;         /* a drill inspired a new move */
    int pending_move_index;
    bool cup_notice_shown;
    int happening;             /* active happening index */
    bool champion_seen;
    Monster kilix;
    EventState event;
    BattleState battle;
    MinigameState minigame;

    char name_input[24];
    int name_len;
    char toast[160];
    char save_path[512];
    char data_dir[512];        /* overrides XDG for hall/settings/save */
    bool save_override;        /* save_path came from KILIX_RANCHER_SAVE */
    bool save_exists;
    bool first_visit;
    bool sound_on;
    bool pending_overwrite;
    bool save_failed;
    bool legacy_naming;        /* naming the next generation */
    Monster heir_parent;       /* the retiring Kilix whose legacy passes on */
    int last_hall_rank;        /* where the last Hall entry landed, -1 none */

    Settings settings;
    Hall hall;

    bool demo_active;          /* attract mode is running */

    Hotspot hot[HOTSPOT_MAX];
    int hot_count;
    int mouse_x, mouse_y;      /* logical pointer position, -1 none */
} GameState;

extern GameState G;
extern const DrillInfo DRILLS[DRILL_COUNT];
extern const ItemInfo ITEMS[ITEM_COUNT];
extern const MoveInfo MOVES[MOVE_COUNT];
extern const OpponentInfo OPPONENTS[OPPONENT_COUNT];
extern const HappeningInfo HAPPENINGS[HAPPENING_COUNT];
extern const char *RANK_NAMES[RANK_COUNT];
extern const char *STAT_NAMES[STAT_COUNT];
extern const char *SEASON_NAMES[SEASON_COUNT];
extern const char *DIFFICULTY_NAMES[DIFF_COUNT];
extern const char *LIFE_STAGE_NAMES[4];
extern const char *STYLE_NAMES[4];

/* Utility and asset paths (main.c). */
static inline float clampf(float value, float low, float high)
{
    if (value < low) return low;
    if (value > high) return high;
    return value;
}

static inline int clampi(int value, int low, int high)
{
    if (value < low) return low;
    if (value > high) return high;
    return value;
}
unsigned rng_next(void);
int rng_range(int low, int high);
void asset_paths_init(void);
const char *asset_path(const char *relative);

/* Content helpers (data.c). */
int rival_index(int league, int slot);
int rent_amount(void);
int hunger_per_week(void);
float difficulty_rival_scale(void);
int opponent_rating(int index);

/* Game core (game.c). */
void game_init(unsigned seed, bool fresh);
void game_tick(float dt);
void game_handle_key(int key);
void game_pointer(int hotspot_id, bool click);
void game_new_ranch(const char *name);
void game_go_ranch(void);
void game_show_toast(const char *message);
void game_advance_week(void);
void change_screen(Screen screen);
void begin_event(EventKind kind, const char *title, const char *detail);
void continue_week_flow(void);
void play_sound(SoundId sound);
int game_sound_count(SoundId sound);   /* cues requested since game_init */
bool is_confirm_key(int key);
bool is_enter_key(int key);
int lower_key(int key);
int wrap_index(int value, int count);
void copy_text(char *out, size_t out_size, const char *text);
void normalize_game(void);
bool game_autosave_suppressed(void);
void game_set_autosave_suppressed(bool suppressed);
Season game_season(void);
const char *game_season_name(void);
const char *game_condition(void);
int game_year(void);
int game_week_of_year(void);
int game_overall_rating(void);
float game_drill_condition(int drill_index);
bool game_league_cleared(int league);
bool game_rival_unlocked(int index);
bool game_rival_beaten(int index);
int game_league_wins(int league);
bool game_cup_week(void);
void game_open_settings(void);
void game_open_pause(void);
int game_pause_items(int out[8]);
const char *game_pause_label(int id);
int game_try_collect_rent(void);
void game_open_help(void);
void game_open_hall(void);
void game_start_demo(void);
void game_stop_demo(void);

/* Drill economy shared with the mini-games (game.c). */
void perform_drill(int index);
void perform_rest(void);
void use_care_item(int index);
void learn_move(int index);
void bank_move(int amount);
void resolve_drill(int index, float quality, bool use_rng);
int drill_level(int drill);

/* Mini-games (minigame.c). */
MinigameType drill_minigame(int index);
void enter_drill(int index);
void minigame_tick(float dt);
void minigame_key(int key);
void mg_begin_round(MinigameState *m);
float triangle_wave(float t);

/* Battle (battle.c). */
void game_start_battle(int opponent);
void game_start_cup(void);
void game_use_move(int move_index);
void battle_guard(void);
void battle_tick(float dt);
void battle_key(int key);
void settle_battle(void);
void forfeit_battle(void);
void cancel_battle(void);
bool move_in_range(float min_range, float max_range, float distance);
int battle_accuracy(bool player, int move_index);
int battle_damage(bool player, int move_index, int variance);
float player_will_rate(void);
void battle_fx(FxKind kind, int target, int amount);

/* Life, legacy, hall and happenings (life.c). */
LifeStage life_stage(const Monster *monster);
float life_growth(const Monster *monster);
void life_week(void);
int legend_score(const Monster *monster);
void life_retire(int cause);
void life_begin_heir(const char *name);
bool life_roll_happening(void);
void life_present_happening(void);
void life_resolve_happening(int choice);
int hall_insert(Hall *hall, const HallEntry *entry);

/* Persistence (save.c). */
bool game_save(void);
bool game_load(void);
bool game_delete_save(void);
bool game_save_exists(void);
bool settings_load(void);
bool settings_save(void);
bool hall_load(void);
bool hall_save(void);
void save_paths_init(bool fresh);
uint32_t persistent_digest(void);
bool save_write_legacy_fixture(unsigned version);

/* Self-test (selftest.c). */
int game_selftest(unsigned seed, int weeks);

/* Software renderer (gfx.c, render*.c). */
bool render_init(int width, int height, char *error, size_t error_len);
void render_resize(int width, int height);
void render_shutdown(void);
void render_frame(void);
const uint8_t *render_fb(void);
void render_reset_effects(void);
bool render_dump_ppm(const char *path);
bool render_validate_assets(char *error, size_t error_len);
bool render_output_to_logical(int ox, int oy, int *lx, int *ly);
void render_logical_to_output(int lx, int ly, int *ox, int *oy);
int render_hotspot_at(int lx, int ly);

/* Platform layer (main.c). */
bool input_key_repeated(void);

bool sound_init(void);
void sound_play(SoundId id);
void sound_set_volume(int volume);
void sound_shutdown(void);
bool sound_validate_assets(char *error, size_t error_len);

#endif

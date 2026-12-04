/*
 * Bashed Earth - a terminal artillery game for kitty-protocol terminals.
 *
 * Rendering: RGBA framebuffer pushed to the terminal via the kitty
 * graphics protocol (zlib-compressed, base64-chunked APC sequences).
 * Terrain: falling-sand cellular automaton, one byte per pixel cell.
 *
 * The simulation (game.c, ai.c, terrain.c, neural.c, campaign.c, config.c)
 * never touches the terminal, the renderer, the profile or the mixer except
 * through sound_play*(), so the neural lab can link it headless.
 */
#ifndef BASHED_EARTH_H
#define BASHED_EARTH_H

#include <stdint.h>
#include <stdbool.h>
#include <stddef.h>

#define BASHED_EARTH_VERSION "2.0.0"

/* ---------- Core constants ---------- */
#define GRAVITY        0.25f     /* classic gravity; G.gravity is the match's */
#define TANK_WIDTH     24
#define TANK_HEIGHT    12
#define BARREL_LENGTH  18
#define MAX_HP         100
#define WIND_MAX       10
#define STARTING_MONEY 10000
#define TICK_MS        16.666f   /* one 60 Hz logic tick */
#define FUEL_PER_CAN   120       /* pixels of driving per Fuel can */
#define REPAIR_HP      35

#define MAX_PLAYERS       4
#define MAX_PROJECTILES   64
#define MAX_PARTICLES     900
#define MAX_DEBRIS        240
#define MAX_SHOCKWAVES    16
#define MAX_MARKERS       32
#define MAX_DAMAGE_NUMS   100
#define MAX_FLAMES        128
#define MAX_BLASTS        24
#define MAX_BEAMS         8
#define MAX_BOLTS         4
#define MAX_SCORCH        64
#define MAX_FEED          5

/* ---------- Weapons ----------
 * The first fifteen keep their pre-2.0 indices: the neural gunner and its
 * lab address weapons by index. */
enum {
    W_NORMAL, W_MISSILE, W_BIG, W_NUKE, W_TRIPLE, W_BOUNCY, W_ROLLER,
    W_DRILL, W_DIGGER, W_NAPALM, W_DIRT, W_MIRV,
    W_RAFT, W_PARACHUTE, W_SHIELD,
    W_TRACER, W_CLUSTER, W_SEEKER, W_LANCE, W_TREMOR, W_SKYSTRIKE, W_FROST,
    W_WARP, W_FUEL, W_REPAIR,
    W_BOMBLET,            /* internal: cluster and sky-strike sub-munitions */
    WEAPON_COUNT
};
#define FIREABLE_COUNT 20

typedef struct {
    const char *name;
    int damage;
    int blastRadius;
    int cost;
    uint32_t color;      /* 0xRRGGBB */
    /* behaviour flags / params */
    int spread;          /* triple */
    int bounces;         /* bouncy */
    int drillDepth;      /* drill */
    bool digger, fire, addTerrain, mirv, roller;
    bool isRaft, isParachute, isShield;
    const char *blurb;   /* store one-liner */
    bool isItem;         /* not fired: raft, parachute, shield, fuel, repair */
    bool unlimited;      /* never runs out: Pea Shell, Tracer */
    bool hidden;         /* never sold or listed */
    int icon;            /* cell in the weapon icon atlas */
    const char *about;   /* longer text for the help pages and the shop */
} Weapon;

extern const Weapon WEAPONS[WEAPON_COUNT];
extern const int FIREABLE[FIREABLE_COUNT];   /* Tab order */
bool weapon_is_fireable(int w);

/* ---------- Upgrades (kept for a whole series or campaign) ---------- */
enum { UPG_ARMOR, UPG_GYRO, UPG_TREADS, UPG_SHOCKS, UPG_COUNT };
#define UPG_MAX_LEVEL 3
typedef struct {
    const char *name;
    const char *about;
    int cost[UPG_MAX_LEVEL];
    uint32_t color;
} Upgrade;
extern const Upgrade UPGRADES[UPG_COUNT];

/* ---------- AI ---------- */
/* The five classic personalities come first; "Random" picks among them.
 * Neural aims and chooses its weapon with a trained policy (neural.c). */
enum { STRAT_AGGRESSIVE, STRAT_DEFENSIVE, STRAT_TACTICAL, STRAT_BALANCED,
       STRAT_TRICKSTER, STRAT_NEURAL, STRAT_COUNT };
#define STRAT_CLASSIC_COUNT STRAT_NEURAL

/* CPU skill. Normal aims exactly as the pre-2.0 AIs did, and is zero so a
 * zeroed GameState (the neural lab's) plays the classic AIs. */
enum { DIFF_NORMAL, DIFF_EASY, DIFF_HARD, DIFF_EXPERT, DIFF_COUNT };
extern const char *const DIFF_NAMES[DIFF_COUNT];
extern const int DIFF_ORDER[DIFF_COUNT];      /* Easy..Expert, for menus */

typedef struct {
    const char *name;
    float accuracy;
    int buy[WEAPON_COUNT];        /* desired counts per weapon */
    int priority[WEAPON_COUNT];   /* firing priority, terminated by -1 */
    const char *commander;        /* who leads this style in the campaign */
    const char *motto;
} AIStrategy;

extern const AIStrategy AI_STRATEGIES[STRAT_COUNT];
extern const char *AI_TAUNTS[10];
extern const char *AI_DEATH_MESSAGES[10];
extern const char *AI_NAMES[STRAT_COUNT][7];
extern const uint32_t TANK_COLORS[MAX_PLAYERS];

/* ---------- Terrain ---------- */
enum {
    M_EMPTY = 0, M_SAND_LIGHT, M_SAND_MID, M_SAND_DEEP, M_GRASS,
    M_DIRT, M_DIRT_DEEP, M_SNOW, M_ICE, M_WATER, M_RAFT_MAT,
    M_LAVA, M_BASALT, M_ASH, M_OBSIDIAN, M_REGOLITH, M_MOONROCK,
    M_CANYON_A, M_CANYON_B, M_ROCK, M_COUNT
};
/* Biomes. The first three are the pre-2.0 worlds. */
enum { TERRAIN_GRASS, TERRAIN_SAND, TERRAIN_ICE, TERRAIN_VOLCANIC,
       TERRAIN_LUNAR, TERRAIN_CANYON, BIOME_COUNT };
#define CLASSIC_BIOMES 3
typedef struct {
    const char *name;
    const char *about;
    float gravity;        /* multiple of GRAVITY */
    bool windless;
    uint32_t skyTop, skyBottom, haze;   /* procedural sky */
} Biome;
extern const Biome BIOMES[BIOME_COUNT];

void terrain_generate(int width, int height, const float *surfaceYs);
/* The whole automaton as bytes, for the neural lab's replayable turns. */
size_t terrain_serialized_size(void);
void terrain_serialize(uint8_t *out);             /* terrain_serialized_size() bytes */
bool terrain_deserialize(const uint8_t *in, size_t size);
void terrain_update(void);               /* STEPS_PER_FRAME automaton steps */
void terrain_tick_precipitation(void);
int  terrain_check_ice_stability(void);
int  terrain_vaporize_liquid(float cx, float cy, float radius);
int  terrain_remove_radius(float cx, float cy, float radius);
int  terrain_add_radius(float cx, float cy, float radius);
int  terrain_add_material(float cx, float cy, float radius, uint8_t mat);
int  terrain_freeze(float cx, float cy, float radius);   /* liquids -> solids, ice crust */
int  terrain_quake(float cx, float cy, float radius);    /* loosen and crack */
int  terrain_count_material(float cx, float cy, float radius, uint8_t mat);
bool terrain_is_ground(float x, float y);
bool terrain_is_liquid(float x, float y);
uint8_t terrain_material(float x, float y);
float terrain_get_height(float x);
float terrain_get_slope(float x);
float terrain_get_water_top(float x);    /* -1 if none */
bool terrain_place_raft(float cx, float width);
/* Lava/water reactions since the last call (positions, for steam and hiss). */
int  terrain_take_reactions(float *xs, float *ys, int cap);
const uint8_t *terrain_grid(void);       /* for the renderer */
void terrain_size(int *w, int *h);       /* the grid's dimensions (0 before any) */
uint32_t terrain_revision(void);         /* bumps on every generate */
extern const uint32_t MATERIAL_COLORS[M_COUNT];  /* 0xRRGGBB, [0] unused */

/* ---------- Entities ---------- */
typedef struct {
    int id;
    float x, y, vx, vy;
    int hp, maxHp, shield;
    float angle, power, maxPower;
    float groundAngle;
    uint32_t color;
    char name[24];
    bool isAI, falling, dead, onGround;
    bool parachuteActive, fallShielded;
    int strategy;
    int buriedTimer;
    int selectedWeapon;
    /* 2.0 */
    int fuel;                 /* pixels of driving left in the open can */
    int lavaTimer;
    float recoil, hitFlash;   /* cosmetic */
    float driveAnim;          /* cosmetic tread phase */
} Tank;

typedef struct {
    bool active;
    float x, y, vx, vy, rvx;
    int weapon, bounces, age;
    float radius;
    bool rolling, mirvSplit, inLiquid;
    int drillDepth, digDepth, stall;
    /* 2.0 */
    int owner;
    float delay;              /* sky-strike bombs wait this many ticks */
    bool homing;
} Projectile;

enum { P_TRAIL, P_FIRE, P_SMOKE, P_SPARK, P_EMBER, P_DUST, P_STEAM, P_SNOWFLAKE };
typedef struct { bool active; float x,y,vx,vy,life,decay,size; uint32_t color; int type; } Particle;
typedef struct { bool active; float x,y,vx,vy,life,size,rot,rotSpeed; uint8_t r,g,b; } Debris;
typedef struct { bool active; float x,y,radius,maxRadius,alpha; } Shockwave;
typedef struct { bool active; float x,y,radius,life; } ImpactMarker;
typedef struct { bool active; float x,y,vy,life; char text[64]; uint32_t color; bool isText; float scale; } DamageNumber;
typedef struct { bool active; float x,y,vx,vy,life; bool settled; } Flame;
/* cosmetic fireballs, beams and lightning */
typedef struct { bool active; float x, y, radius, age, life; int kind; uint32_t seed; } Blast;
typedef struct { bool active; float x0, y0, x1, y1, life; uint32_t color; } Beam;
typedef struct { bool active; float x, y, life; uint32_t seed; } Bolt;
typedef struct { float x, y, r; } Scorch;
typedef struct { char text[64]; uint32_t color; float life; } FeedLine;

/* ---------- Game state ---------- */
/* GS_START means no match is running: G.screen says which menu is up. The
 * numbering is the pre-2.0 one, which the neural lab's scenario banks check. */
enum { GS_START, GS_STORE, GS_PLAYING, GS_ANIMATING, GS_TURN_ENDING, GS_GAMEOVER, GS_PAUSED };
enum { PAUSE_RESUME, PAUSE_HELP, PAUSE_SETTINGS, PAUSE_MENU, PAUSE_QUIT, PAUSE_ROWS };
enum { GAMEOVER_NEXT, GAMEOVER_MENU, GAMEOVER_QUIT, GAMEOVER_ROWS };
#define AUTOPLAY_MS 6000.0f   /* no human at the table: pause before the next match */
enum { SET_RANDOM, SET_NONE, SET_LIGHT, SET_MEDIUM, SET_STRONG };  /* wind/precip */
enum { MODE_SKIRMISH, MODE_CAMPAIGN, MODE_DEMO };

/* Front-end screens (only while gameState == GS_START, or over a pause). */
enum { SCR_NONE, SCR_TITLE, SCR_SETUP, SCR_SETTINGS, SCR_HELP, SCR_RECORDS,
       SCR_CAMPAIGN, SCR_BRIEFING, SCR_COUNT };

/* Shop tabs */
enum { TAB_WEAPONS, TAB_ITEMS, TAB_UPGRADES, TAB_COUNT };

typedef struct {
    int volume;          /* 0..10 master */
    int music;           /* 0..10 */
    bool muted;
    int cpuLevel;        /* DIFF_* default for skirmish */
    bool shake;
    bool fullParticles;
    int backdrop;        /* BACKDROP_* */
    bool mouse;
    bool aimGuide;       /* short dotted arc in front of the barrel */
    bool fastAI;         /* shorter CPU thinking pauses */
    /* the skirmish setup, copied into the match on START */
    int seat[MAX_PLAYERS];   /* SEAT_* */
    int terrain;             /* 0 random, else biome + 1 */
    int wind, precip;        /* SET_* */
    int storms;              /* 0 off, 1 on, 2 random */
    int damage;              /* tenths: 5..20 */
    bool wallBounce;
    int series;              /* matches; 0 endless */
} Settings;
/* seat values: off, human, CPU random personality, CPU personality s at
 * SEAT_CPU + s (s = STRAT_*, neural included) */
enum { SEAT_OFF = -1, SEAT_HUMAN = 0, SEAT_RANDOM = 1, SEAT_CPU = 2 };
#define SEAT_VALUES (SEAT_CPU + STRAT_COUNT + 1)   /* off .. last strategy */
enum { BACKDROP_AUTO, BACKDROP_ART, BACKDROP_PLAIN, BACKDROP_COUNT };

#define CAMPAIGN_BATTLES 12
typedef struct {
    unsigned matches, wins, kills, shots, hits, damage, bestHit, seriesWins;
    unsigned seconds, campaignWins;
    int campaignReached;                 /* battles unlocked, 1..CAMPAIGN_BATTLES */
    uint8_t stars[CAMPAIGN_BATTLES];     /* 0..3 */
    bool campaignDone;
    /* a campaign in progress */
    bool campaignActive;
    int campWallet;
    int campAmmo[WEAPON_COUNT];
    int campUpgrades[UPG_COUNT];
} Records;

typedef struct {
    int gameState;
    int W, H;                 /* playfield pixel size */

    Tank tanks[MAX_PLAYERS];
    int numPlayers;
    Projectile projectiles[MAX_PROJECTILES];
    Particle particles[MAX_PARTICLES];
    Debris debris[MAX_DEBRIS];
    Shockwave shockwaves[MAX_SHOCKWAVES];
    ImpactMarker markers[MAX_MARKERS];
    DamageNumber damageNums[MAX_DAMAGE_NUMS];
    Flame flames[MAX_FLAMES];

    int currentPlayer, roundCount, frameCount;
    float wind, cameraShake, screenFlash;
    int currentWeapon;
    int ammo[MAX_PLAYERS][WEAPON_COUNT];
    bool wallBounce;
    float damageMultiplier;
    /* last-shot ghost trajectory */
    bool hasLastShot;
    float lastShotX, lastShotY, lastShotAngle, lastShotPower;
    uint32_t lastShotColor;

    /* turn-flow countdowns, ms */
    float pendingNextTurn, pendingAIStart, pendingAIFire;

    /* terrain / weather */
    int terrainSetting, terrainType;   /* setting: 0 random, else biome + 1 */
    int windSetting, precipSetting;
    int precipMaterial;
    float precipRate;
    int precipBudget;

    /* stalemate breaker: turns since any tank lost hp */
    int staleTurns, lastTotalHp;

    /* match / economy */
    int wallets[MAX_PLAYERS];
    int carry[MAX_PLAYERS][WEAPON_COUNT];
    int purchases[MAX_PLAYERS][WEAPON_COUNT];
    int matchWins[MAX_PLAYERS];
    int matchNumber, lastWinnerId;

    /* menus */
    int startCursor;                  /* setup-menu row */
    bool pEnabled[MAX_PLAYERS];
    bool p1Neural;                    /* unused since 2.0 seats; kept for layout */
    int pStrategy[MAX_PLAYERS];       /* STRAT_* or -1 = random */
    int storePlayer, storeCursor;
    int gameoverCursor;               /* GAMEOVER_* */
    int pauseCursor, pauseFrom;       /* PAUSE_*; the state the pause menu covers */
    float autoplayTimer;              /* ms until the next match starts by itself */
    bool optionsOpen;
    int optionsCursor;

    bool soundOn;

    bool quit;
    bool headless;                    /* selftest: no rendering */

    /* ===== 2.0 ===== */
    bool pHuman[MAX_PLAYERS];         /* seat played at this keyboard */
    int cpuLevel;                     /* DIFF_* for this match's CPUs */
    int seatLevel[MAX_PLAYERS];       /* per-seat skill (campaign foes) */
    int randomBiomes;                 /* biomes "Random" draws from; 0 = 3 */
    int stormSetting;                 /* 0 off, 1 on, 2 random */
    bool storm;                       /* this match has thunderstorms */
    float gravity;                    /* this match's gravity */
    int seriesLength;                 /* matches in a skirmish series; 0 = endless */
    bool seriesOver;
    int mode;                         /* MODE_* */
    int campaignBattle;               /* 0-based, MODE_CAMPAIGN */
    int upgrades[MAX_PLAYERS][UPG_COUNT];
    int earned[MAX_PLAYERS];          /* cash earned this match */
    int kills[MAX_PLAYERS], damageDealt[MAX_PLAYERS], shotsFired[MAX_PLAYERS],
        shotsHit[MAX_PLAYERS], bestHit[MAX_PLAYERS];
    bool repairedThisTurn;
    int storeTab;
    bool shotHit;                     /* the shot in flight hurt an enemy */
    /* AI shot memory (Hard/Expert): where its last shot at a target landed */
    float aiMissX[MAX_PLAYERS][MAX_PLAYERS], aiMissY[MAX_PLAYERS][MAX_PLAYERS];
    bool aiMissValid[MAX_PLAYERS][MAX_PLAYERS];
    float firstImpactX, firstImpactY;
    bool firstImpactSet;
    int shotTarget;                   /* who the current AI shot aims at */
    int lightningTurn;                /* countdown to the next strike */
    float pendingStrike;              /* ms until a queued lightning strike */
    float strikeX;
    int campaignFoeHpBonus;           /* armour upgrade levels for campaign foes */
    int upgBase[MAX_PLAYERS][UPG_COUNT];   /* levels when the shop opened (refunds) */
    int upgSpent[MAX_PLAYERS];        /* upgrade money spent in this shop visit */
    int roundsPlayed;                 /* turns of the human-relevant kind, for stars */

    /* the last Tracer's path (cosmetic) */
    float traceX[240], traceY[240];
    int traceN;

    /* cosmetic presentation (never read by the simulation) */
    Blast blasts[MAX_BLASTS];
    Beam beams[MAX_BEAMS];
    Bolt bolts[MAX_BOLTS];
    Scorch scorch[MAX_SCORCH];
    uint32_t scorchCount;             /* total pushed; renderer tracks its own */
    FeedLine feed[MAX_FEED];
    float hitStop;                    /* ms of frozen simulation */
    float slowMo;                     /* ms of half-speed simulation */
    float bannerTime;                 /* ms left on the turn banner */
    char banner[64];
    uint32_t bannerColor;
    float lightFlash;                 /* 0..1 lightning sky flash */
    float shakeDirX, shakeDirY;
    bool showWeaponPicker;
    int pickerCursor;
    float idleMs;                     /* front-end idle time, for the demo */

    /* front end */
    int screen, prevScreen;
    int menuCursor[SCR_COUNT];
    int helpPage;
    int briefingBattle;
    Settings settings;
    Records records;
    bool profileDirty;
    bool inlineFrames;                /* frames travel inline: plain backdrops */
    int pointerX, pointerY;           /* last mouse position in frame pixels */
    bool pointerDown;
    int hover;                        /* hovered menu row, -1 none */
} GameState;

extern GameState G;

/* store display order (game.c) */
extern const int STORE_ORDER[];
extern const int STORE_ITEMS;
#define START_ROWS 14  /* setup rows incl. START and BACK */
#define START_ROW (START_ROWS - 2)
#define QUIT_ROW  (START_ROWS - 1)

/* ---------- game.c ---------- */
void game_reset_to_start(void);
void game_start_from_menu(void);      /* setup -> store */
void game_store_confirm(void);        /* next store player / launch */
void game_store_reset(void);
void game_launch(void);
bool game_build_seats(void);          /* seats -> tanks; false if fewer than two */
void game_open_store(void);
void game_next_round(void);           /* gameover -> store */
void game_tick(void);                 /* one 60 Hz logic tick */
void game_fire(void);
void game_select_weapon(int w);
void game_handle_key(int key);        /* routed by current state */
int  game_player_ammo(int player, int w);
int  game_money_left(int player);
bool game_store_buy(int player, int w);      /* false if unaffordable */
bool game_store_refund(int player, int w);
int  game_upgrade_cost(int player, int u);   /* -1 when maxed */
bool game_buy_upgrade(int player, int u);
bool game_drive(int dir);             /* current human tank, 1 px; false if blocked */
bool game_use_repair(void);
bool game_human_turn(void);           /* a human may act right now */
bool game_any_human(void);
void ai_buy_weapons(int player);
int  ai_pick_target(int shooter);      /* weakest living opponent, lowest seat on ties */
void ai_do_turn(void);
void create_explosion(float x, float y, float radius, float damage, int weaponType);
void add_damage_text(float x, float y, const char *text, uint32_t color);
void game_feed(const char *text, uint32_t color);
float game_damage_taken_scale(int player);
void game_set_banner(const char *text, uint32_t color, float ms);
/* Called when a match ends (records), NULL in the lab. */
extern void (*game_on_match_over)(void);
/* Called when a match starts (music), NULL in the lab. */
extern void (*game_on_match_start)(void);
/* predict a shell's landing under this match's physics; false if off-field */
bool game_predict_landing(float lx, float ly, float angleDeg, float power,
                          bool stopAtTanks, int shooter, float *outX, float *outY);
float fxrandf(void);                  /* cosmetic randomness, never the sim's */

/* ---------- ai.c ---------- */
float ai_think_ms(void);

/* ---------- campaign.c ---------- */
typedef struct {
    const char *name;
    const char *brief;
    int biome;
    int foes;                     /* 1..3 */
    int foeStrategy[3];
    int foeLevel[3];
    int wind, precip;             /* SET_* */
    bool storm;
    int foeArmor;                 /* armour upgrade level of every foe */
    int foeBudget;                /* each foe's shopping money */
    int reward;
    int parRounds;                /* win within this for the third star */
    int commander;                /* STRAT_* whose commander briefs */
} Battle;
extern const Battle BATTLES[CAMPAIGN_BATTLES];
void campaign_new(void);                 /* fresh run into G.records */
void campaign_start_battle(int battle);  /* sets up G and opens the shop */
int  campaign_stars(int battle, bool won, int hpLeft, int maxHp, int rounds);
void campaign_battle_over(void);         /* updates G.records after a battle */

/* ---------- neural.c ---------- */
/* The neural gunner's contract, shared by the game and tools/neural's lab.
 * It aims at ai_pick_target(), as the classic AIs do. Features are shooter-centred and mirrored so the target is always to the
 * right; outputs are 12 weapon scores (NEURAL_WEAPONS order) then the
 * mirrored barrel angle and the power, both squashed by a sigmoid. */
#define POLICY_FEATURES 44
#define POLICY_OUTPUTS  14
#define NEURAL_WEAPON_COUNT 12
extern const int NEURAL_WEAPONS[NEURAL_WEAPON_COUNT];
void neural_features(int shooter, int target, float *out);
/* Select the weapon and set the barrel from policy outputs. */
void neural_aim(int shooter, int target, const float *outputs);
bool neural_ready(void);
const char *neural_status(void);
bool neural_do_turn(void);            /* the in-game turn; false = no policy */
struct kilix_policy;
/* The lab's candidate network in place of the shipped one; NULL restores it. */
void neural_use_policy(const struct kilix_policy *policy);

/* ---------- render.c ---------- */
void render_init(int w, int h);
void render_frame(void);              /* draws scene + UI into framebuffer */
uint8_t *render_fb(void);             /* RGBA buffer, W*H*4 */
int  render_width(void);
int  render_height(void);
void render_set_output(int w, int h); /* window size; letterboxes the playfield */
int  render_out_width(void);
int  render_out_height(void);
void render_shutdown(void);
float render_fade_level(void);          /* screen-change fade still showing (tests) */
/* map a window pixel to playfield pixel (undoing the letterbox) */
void render_window_to_field(int wx, int wy, int *fx, int *fy);

/* ---------- ui.c (front end: menus, input routing, layout) ---------- */
typedef struct { int x, y, w, h; } Rect;
void ui_open(int screen);
void ui_back(void);
void ui_handle_key(int key);          /* front-end screens */
void ui_tick(float ms);
/* Menu layout shared by the renderer and mouse hit-testing. */
int  ui_rows(int screen);
Rect ui_panel(int screen);
Rect ui_row_rect(int screen, int row);
const char *ui_row_label(int screen, int row, char *buf, size_t n);
const char *ui_row_value(int screen, int row, char *buf, size_t n);
bool ui_row_is_button(int screen, int row);
void ui_change(int screen, int row, int dir);
void ui_activate(int screen, int row);
/* in-match HUD hit areas */
Rect ui_fire_button(void);
Rect ui_weapon_button(void);
Rect ui_picker_cell(int index);
Rect ui_store_row(int index);
Rect ui_store_tab(int tab);
Rect ui_store_done(void);
Rect ui_menu_item(int count, int index, int top);  /* pause / game-over items */
int  ui_store_count(void);
int  ui_store_item(int index);        /* weapon id, or -1 - upgrade */
void ui_mouse(int x, int y, int button, int action, int wheel);
void ui_pad(unsigned pressed, unsigned held, int axisX, int axisY);
void ui_start_demo(void);
void ui_stop_demo(void);
int  ui_layout_scale(void);           /* 1 or 2: text scale for big frames */
extern const char *const SETTING_NAMES[5];
extern const char *const BIOME_SETTING_NAMES[BIOME_COUNT + 1];
#define HELP_PAGES 5

/* mouse actions (the kitty-input numbering) and buttons */
enum { MOUSE_PRESS = 1, MOUSE_RELEASE = 2, MOUSE_MOVE = 3, MOUSE_WHEEL = 4 };
enum { MOUSE_LEFT = 1, MOUSE_MIDDLE = 2, MOUSE_RIGHT = 3 };
enum { TITLE_CAMPAIGN, TITLE_SKIRMISH, TITLE_DEMO, TITLE_HELP, TITLE_RECORDS,
       TITLE_SETTINGS, TITLE_QUIT, TITLE_ROWS };
enum { SETTING_VOLUME, SETTING_MUSIC, SETTING_SOUND, SETTING_SHAKE, SETTING_PARTICLES,
       SETTING_BACKDROP, SETTING_MOUSE, SETTING_GUIDE, SETTING_CPU_SPEED, SETTING_BACK,
       SETTING_ROWS };
/* setup rows: seats 0-3, then these, then START_ROW and QUIT_ROW (Back) */
enum { SETUP_BIOME = 4, SETUP_WIND, SETUP_PRECIP, SETUP_STORMS, SETUP_DAMAGE,
       SETUP_BOUNCE, SETUP_CPU, SETUP_SERIES };
void ui_match_over(void);             /* records (game_on_match_over) */
void ui_match_start(void);            /* music (game_on_match_start) */
void ui_apply_setup(void);            /* G.settings' skirmish setup -> G */
const char *ui_seat_name(int seat, char *buf, size_t n);
float ui_hold_ms(void);               /* for the renderer's aim hint */
int  ui_pause_top(void);              /* y of the first pause item */
int  ui_gameover_top(void);           /* y of the first game-over item */
int  ui_hud_h(void);                  /* height of the bottom HUD bar */
/* pad bits */
enum { PAD_A = 1, PAD_B = 2, PAD_X = 4, PAD_Y = 8, PAD_START = 16,
       PAD_LB = 32, PAD_RB = 64, PAD_UP = 128, PAD_DOWN = 256,
       PAD_LEFT = 512, PAD_RIGHT = 1024, PAD_BACK = 2048 };

/* ---------- profile.c ---------- */
void profile_defaults(Settings *s, Records *r);
size_t profile_encode(const Settings *s, const Records *r, char *out, size_t cap);
bool profile_decode(const char *text, size_t len, Settings *s, Records *r);
void profile_load(void);              /* settings + records + legacy options */
void profile_save(void);
void profile_apply_settings(void);    /* volume etc. to the mixer */

/* ---------- art.c ---------- */
enum { ART_TITLE, ART_SKY_MEADOW, ART_SKY_DESERT, ART_SKY_TUNDRA, ART_SKY_VOLCANO,
       ART_SKY_LUNAR, ART_SKY_CANYON, ART_PORTRAITS, ART_ICONS, ART_COUNT };
void art_init(void);
void art_shutdown(void);
bool art_ready(int id);
const uint8_t *art_pixels(int id, int *w, int *h);   /* straight RGBA */
const char *art_root(void);
int  art_missing(char *buf, size_t n);  /* names of missing files, count */
#define PORTRAIT_COUNT 7                /* the six styles, then the player */
#define ICON_CELL 48

/* ---------- sound.c ---------- */
enum {
    SFX_FIRE, SFX_EXPL_SMALL, SFX_EXPL_BIG, SFX_DIRT, SFX_BOUNCE,
    SFX_SPLASH, SFX_MIRV, SFX_DRILL, SFX_SHIELD, SFX_DEATH, SFX_WIN,
    SFX_MENU_MOVE, SFX_MENU_SELECT, SFX_BUY, SFX_DENY,
    SFX_THUNDER, SFX_BEAM, SFX_WARP, SFX_ENGINE, SFX_QUAKE, SFX_POP,
    SFX_HISS, SFX_FREEZE, SFX_REPAIR, SFX_TURN, SFX_LOSE, SFX_NUKE,
    SFX_WHISTLE, SFX_COUNT
};
enum { MUSIC_NONE, MUSIC_MENU, MUSIC_BATTLE, MUSIC_COUNT };
bool sound_init(void);                /* spawn audio sink + mixer thread */
void sound_shutdown(void);
void sound_play(int id, float vol, float pitch);  /* vol 0..1, pitch ~1 */
void sound_play_at(int id, float vol, float pitch, float x);  /* panned by field x */
void sound_set_enabled(bool on);
bool sound_is_enabled(void);
void sound_set_volume(int master, int music);   /* 0..10 each */
void sound_music(int track);
int  sound_missing(char *buf, size_t n);

/* ---------- term.c ---------- */
bool term_init(int *outW, int *outH); /* raw mode + alt screen; pixel size */
void term_shutdown(void);
void term_emergency_restore(void);    /* signal-handler-safe cleanup */
void term_present(const uint8_t *rgba, int w, int h);
bool term_check_resize(int *outW, int *outH);
bool term_inline_frames(void);
int  term_poll_key(void);             /* -1 if none; else KEY_* or ascii */
bool term_key_down(int key);          /* held, when the terminal reports releases */
bool term_has_release_events(void);
/* Ctrl+C recognition, for the menu test: key, base-layout key, Ctrl held */
bool term_interrupt_check(uint32_t key, uint32_t baseLayoutKey, bool ctrl);
void term_poll_gamepads(int *axisX, int *axisY, unsigned *pressed, unsigned *held);
enum { KEY_UP = 1000, KEY_DOWN, KEY_LEFT, KEY_RIGHT, KEY_ESC, KEY_ENTER,
       KEY_BACKSPACE, KEY_TAB, KEY_BACKTAB, KEY_F1, KEY_PGUP, KEY_PGDN,
       KEY_SHIFT_LEFT, KEY_SHIFT_RIGHT, KEY_SHIFT_UP, KEY_SHIFT_DOWN };
/* mouse events arrive through ui_mouse() from term_poll_key() */

/* ---------- util ---------- */
float frandf(void);                   /* [0,1), fast xorshift */
void frand_seed(uint32_t s);
uint32_t frand_state(void);
float clampf(float v, float lo, float hi);
void options_load(void);              /* legacy ~/.config file (profile.c) */
void options_save(void);              /* = profile_save() */

#endif

#ifndef SURVEY_H
#define SURVEY_H
#include "board.h"
#include <cairo.h>
enum Screen { TITLE, SETTINGS, CUSTOM, PLAY, PAUSE, GUIDE, DEMO };
enum { INLET, SOUND, STRAIT, PERSONAL, DAILY };
typedef struct {
    int w, h, mines, logic, date, ms;
} Record;
typedef struct {
    int version, preset, logic, volume, transport, cw, ch, cm;
    Board board;
    int cursor, mode, run_logic, date, ms;
    Record records[32];
} Journal;
typedef struct {
    Journal j;
    enum Screen screen, back;
    int selection, cue;
    bool quit, dirty;
    double time, idle, burst, transition;
    uint8_t fresh_tiles[CAP];
    int origin;
    uint32_t entropy;
    Board demo;
    char notice[96];
} App;
typedef struct {
    double x, y, size;
} Grid;
void defaults(App *a);
void start(App *a, int mode, uint32_t seed, int day);
void open_cell(App *a);
void key(App *a, uint32_t k);
void mouse(App *a, double x, double y, int button);
void tick(App *a, double dt);
int best(const Journal *j);
int today(void);
const char *survey_name(int mode);
Grid grid_for(const Board *b);
void draw(App *a, cairo_t *c, int width, int height);
void art_init(void);
void art_close(void);
int selftest(void);
int render_test(const char *dir);
void audio_init(void);
void audio_play(int cue, int volume);
void audio_close(void);
/* Cues: 1 sounding, 2 marker, 3 mine, 4 chart finished (src/cues.c). */
enum { CUE_COUNT = 4, CUE_RATE = 22050, CUE_MAX = 40000 };
int cue_render(int cue, int16_t *out, int max);
int sound_render(const char *dir);
float volume_gain(int volume);
#endif

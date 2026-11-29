/* render.h - compose one frame: room, door, screens, terminal text, Kilix.
 * Pictures come from art.h; this file owns text and layout. */
#ifndef PUZZLLM_RENDER_H
#define PUZZLLM_RENDER_H

#include "activity.h"
#include "art.h"
#include "levels.h"
#include "history.h"
#include "scene.h"
#include "soft_raster.h"
#include "neuroterm_terminal.h"

#include <stdbool.h>
#include <stdint.h>

typedef struct pane_selection {
    screen_id pane;
    int start, end;          /* row-major cell indices, inclusive */
    bool active, dragging;
} pane_selection;

typedef struct view {
    const scene *sc;
    const level *lv;
    const room_art *room;
    int next_room;
    const neuroterm *omp;            /* may be NULL */
    const neuroterm *shell;          /* may be NULL */
    const history *omp_history, *shell_history;
    const activity *act;
    int goal_scroll, action_scroll;
    pane_selection selection;
    const char *agent_model;
    const char *resource_summary, *resource_devices;
    const char *hosted_agent;
    bool pi;
    const char *omp_note;     /* shown over the omp screen when not NULL */
    const char *shell_note;
    const char *goal_why;     /* "hello_world.txt does not exist yet" */
    int hints_shown;          /* 0..nhints */
    bool tooltips, room_buttons, auto_play;
    bool blink;               /* cursor blink phase */
    const uint32_t *agent_px, *shell_px; /* private Kilix frames, or NULL */
    int agent_pw, agent_ph, shell_pw, shell_ph;
} view;

typedef enum compute_mode { COMPUTE_AUTO, COMPUTE_CPU, COMPUTE_GPU } compute_mode;

enum { MENU_RESUME, MENU_QUIT, MENU_RESET, MENU_RESET_LEVEL, MENU_THINKING, MENU_COMPUTE, MENU_TOOLTIPS, MENU_ROOM_BUTTONS, MENU_HINTS_FILE, MENU_MODEL_DETAILS, MENU_LEADERBOARD, MENU_CAMPAIGN, MENU_CAMPAIGN_BOARD, MENU_CLEAR_CAMPAIGN, MENU_HARNESS, MENU_CODEX, MENU_GROK, MENU_LOCAL, MENU_OLLAMA, MENU_NEURONTE, MENU_MODEL, MENU_SCORES, MENU_DISPLAY, MENU_RESETS, MENU_CLAUDE, MENU_YOLO, MENU_DOWNLOADS, MENU_DL_GGUF_08, MENU_DL_GGUF_4B, MENU_DL_OLLAMA_06, MENU_DL_OLLAMA_4B, MENU_DL_NAME, MENU_BENCH, MENU_AUTO };

typedef enum { SESSION_KEEP, SESSION_CLEAR, SESSION_RESTART } level_session_mode;
enum { MENU_BETWEEN = MENU_AUTO + 1, MENU_LEVEL_SESSION, MENU_LEVEL_CLEANUP, MENU_CLEAN_DISK, MENU_DL_GEMMA_E2B,
       MENU_BENCH_K12, MENU_BENCH_BOOLQ, MENU_YESNO, MENU_FREETEXT, MENU_IFEVAL, MENU_GSM8K, MENU_KILIX_OPS, MENU_STOP_TEXT,
       MENU_CODING, MENU_CRUXEVAL, MENU_HUMANEVAL_PLUS, MENU_TERMINAL_BENCH, MENU_CHAT,
       MENU_DL_LLADA_MOE, MENU_DL_LLADA_15, MENU_DL_DREAM_CODER, MENU_DL_D3LLM, MENU_PLAYGROUND,
       MENU_PI_TOOLS, MENU_PI_READ, MENU_PI_BASH, MENU_PI_EDIT, MENU_PI_WRITE, MENU_PI_GREP, MENU_PI_FIND, MENU_PI_LS,
       MENU_PI_DEFAULTS, MENU_SUMMARIZE, MENU_SUMMARIZE_MODEL, MENU_SUMMARIZE_HARNESS };

enum { MENU_PAGE_MAIN, MENU_PAGE_MODEL, MENU_PAGE_SCORES, MENU_PAGE_DISPLAY, MENU_PAGE_RESET, MENU_PAGE_DOWNLOAD,
       MENU_PAGE_BETWEEN, MENU_PAGE_BENCH, MENU_PAGE_YESNO, MENU_PAGE_FREETEXT, MENU_PAGE_CODING, MENU_PAGE_MODE, MENU_PAGE_PI_TOOLS,
       MENU_PAGE_SUMMARIZE };

int menu_page_rows(int page, bool neuronte, int *out, int cap);
int menu_choice_at(int page, int x, int y);

enum { MODEL_SPEC_CAP = 16384 };
typedef enum model_details_tab { DETAILS_OLLAMA, DETAILS_LLAMA, DETAILS_CODEX, DETAILS_PI, DETAILS_GROK, DETAILS_CLAUDE, DETAILS_COUNT } model_details_tab;

int render_model_details(sr_canvas *c, model_details_tab tab, int scroll,
                         const char *prompt, const char *schema, const char *count);
void render_prompt_editor(sr_canvas *c, const char *draft, size_t cursor, const char *notice);

struct model_option;
void render_menu(sr_canvas *c, int selected, const char *active_model,
                 bool started, int level, bool confirm_reset, const char *notice, int thinking_support, bool thinking_enabled, const char *hosted_agent,
                 bool pi, const char *pi_tools, compute_mode compute, bool tooltips, bool room_buttons,
                 bool campaign, const char *campaign_model, bool hints_file, bool yolo, int page,
                 bool naming, bool auto_play, level_session_mode session_mode, bool level_cleanup);
int model_option_at(int count, int selected, int x, int y);
void render_model_menu(sr_canvas *c, const char *title, bool ollama, const struct model_option *models,
                       int count, int selected, bool loading, bool failed,
                       const char *llama_model, const char *notice);
struct score_entry;
int render_leaderboard(sr_canvas *c, const struct score_entry *scores, int count,
                       int scroll, int level, int metric, bool models, const char *notice,
                       const struct score_entry *attempt, bool campaign);
size_t render_copy_selection(const view *v, char *out, size_t cap);
int render_scroll_limit(const view *v, screen_id id);
void render_frame(sr_canvas *c, const view *v);
#endif

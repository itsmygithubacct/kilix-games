/* term.h — terminal session lifecycle, canvas scaling, present, resize.
 *
 * Frame cadence lives in main.c but the present path is here; headless
 * subcommands never call term_init().
 *
 * The implementation consumes the ordered event stream supplied by
 * kitty-terminal-session. This header is vendor-free.
 *
 * The complete 640x400 board fits the available terminal cells, using
 * nearest-neighbor sampling and centered borders. The input adapter uses
 * the same viewport and sampling rule for both cell and pixel reports.
 * KILIX_LIGHTS_SKIP_PROBE skips the graphics probe for controlled tests.
 */
#ifndef KILIX_LIGHTS_TERM_H
#define KILIX_LIGHTS_TERM_H

#include "canvas.h"

/* Start the kitty session (framebuffer probe -> raw + altscreen + mouse on
 * -> keyboard protocol push), mirror geometry into input.h, allocate the
 * present buffer. Returns 0, or -1 with errno set (ENOTSUP = not a
 * kitty-graphics terminal: print the friendly message and exit 1). */
int  term_init(void);

/* Normal teardown (idempotent; also registered via atexit). */
void term_shutdown(void);

/* Async-signal-safe restore for SIGINT/TERM/HUP/SEGV/BUS/FPE/ABRT handlers:
 * pops keyboard mode, mouse off, framebuffer emergency restore. Handlers
 * call this then _exit(128+sig). */
void term_emergency_restore(void);

/* Scale and present the 640x400 canvas. Returns false once the presenter
 * has latched a failure (kittyfb_failed) — exit the main loop on that. */
bool term_present_canvas(const Canvas *c);

/* Cheap per-frame resize poll. On true, the present buffer has been
 * reallocated, viewport recomputed, and input_set_geometry re-fed. */
bool term_check_resize(void);

/* Drain stdin through kitty-input and dispatch ordered keyboard, mouse, and
 * focus events. Call once per frame. Returns -1 if the fd died. */
int  term_read_input(void);

/* Headless parser/translation check for produced shifted ASCII text. */
bool term_translation_test(void);

/* Held-key state (kitty protocol only). term_key_down is only trustworthy
 * when term_has_release_events(); callers gate continuous actions (map
 * scroll) on that, falling back to press/repeat nudges. */
bool term_key_down(uint32_t key);
bool term_has_release_events(void);

#endif

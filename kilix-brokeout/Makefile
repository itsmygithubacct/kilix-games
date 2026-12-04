# Shared build fragments define internal archive targets; bare `make` must
# still build the runnable game.
.DEFAULT_GOAL := all

CC      ?= cc
PYTHON  ?= python3
KILIX_GAME_KIT_DIR ?= third_party/kilix-game-kit
# In the kilix-games monorepo the SDK is shared; build the kit per game so
# games never share objects built with different flags.
KILIX_GAME_KIT_BUILD_DIR ?= $(CURDIR)/build/kilix-game-kit
include $(KILIX_GAME_KIT_DIR)/mk/game-kit.mk
# PNG art is decoded by kilix-assets, also built per game.
KILIX_ASSETS_DIR ?= third_party/kilix-game-sdk/kilix-assets
KILIX_ASSETS_BUILD_DIR ?= $(CURDIR)/build/kilix-assets
include $(KILIX_ASSETS_DIR)/mk/kilix-assets.mk
override CPPFLAGS += -D_DEFAULT_SOURCE -D_POSIX_C_SOURCE=200809L \
	$(KILIX_GAME_KIT_CPPFLAGS) $(KILIX_ASSETS_CPPFLAGS)
CFLAGS  ?= -O2 -Wall -Wextra -std=c11
LDLIBS   = $(KILIX_ASSETS_LDLIBS) $(KILIX_GAME_KIT_LDLIBS)
LIBS     = $(KILIX_ASSETS_LIB) $(KILIX_GAME_KIT_LIB)

SRC = src/main.c src/game.c src/levels.c src/profile.c src/ui.c src/player.c \
	src/render.c src/art.c src/term.c src/sound.c src/tests.c
OBJ = $(SRC:.c=.o)
BIN = kitty-brokeout
# The simulation on its own, for the neural lab.
SIM_OBJ = src/game.o src/levels.o src/profile.o

all: $(BIN)

$(BIN): $(OBJ) $(LIBS)
	$(CC) $(CFLAGS) -o $@ $(OBJ) $(LIBS) $(LDLIBS)

src/%.o: src/%.c src/kitty_brokeout.h
	$(CC) $(CPPFLAGS) $(CFLAGS) -c -o $@ $<

src/render.o: $(SOFT_RASTER_DIR)/include/soft_raster.h
src/art.o: $(KILIX_ASSETS_DIR)/include/kilix_assets.h
src/profile.o: $(KILIX_STATE_DIR)/include/kilix_state.h
src/sound.o: $(PCM_MIXER_DIR)/include/pcmmix_bank.h
src/game.o: $(KILIX_STATE_DIR)/include/kilix_state.h
src/player.o: src/neural_policy_blob.h
src/term.o: $(KITTY_KEYBOARD_DIR)/include/kitty_keyboard.h \
	$(KITTY_KEYBOARD_DIR)/include/kitty_keyboard_posix.h \
	$(KITTY_FRAMEBUFFER_DIR)/include/kitty_framebuffer.h

# Headless training/evaluation lab for the neural player (not part of `all`);
# see tools/neural/README.md.
LAB = tools/neural/brokeout-lab
lab: $(LAB)
$(LAB): tools/neural/brokeout_lab.c $(SIM_OBJ) src/kitty_brokeout.h $(KILIX_GAME_KIT_LIB)
	$(CC) $(CPPFLAGS) $(CFLAGS) -Isrc -o $@ tools/neural/brokeout_lab.c $(SIM_OBJ) \
		$(KILIX_GAME_KIT_LIB) $(LDLIBS)

check-policy:
	@PYTHONDONTWRITEBYTECODE=1 python3 tools/neural/check-policy.py
	@PYTHONDONTWRITEBYTECODE=1 $(PYTHON) tools/neural/test-check-policy.py

# Every headless mode runs against a sentinel store: XDG data and state point
# at a directory holding a legacy-format high score, and after each mode
# nothing in it (names, modes, sizes, bytes) may have changed. The game must
# isolate itself. --sound-test runs with an empty PATH, so no audio sink is
# found and it stays silent. GAME is the binary under test;
# tests/sentinel_coverage.py swaps in wrappers that tamper with the store to
# prove this recipe catches it.
GAME ?= ./$(BIN)
RENDER_FIXTURES = 23
sentinel: $(BIN)
	@set -eu; store=$$(mktemp -d); dir=$$(mktemp -d); \
	trap 'rm -rf "$$store" "$$dir"' EXIT HUP INT TERM; \
	mkdir -p "$$store/kitty-brokeout"; printf '12345\n' > "$$store/kitty-brokeout/highscore"; \
	snapshot() { (cd "$$store" && find . -printf '%p %m %s\n' | sort && find . -type f -exec sha256sum {} + | sort); }; \
	before=$$(snapshot); export XDG_DATA_HOME="$$store" XDG_STATE_HOME="$$store"; \
	unchanged() { [ "$$before" = "$$(snapshot)" ] || { echo "FAIL: $$1 changed the player's high-score store" >&2; exit 1; }; }; \
	$(GAME) --input-test; unchanged --input-test; \
	$(GAME) --rules-test; unchanged --rules-test; \
	$(GAME) --menu-test; unchanged --menu-test; \
	$(GAME) --player-test; unchanged --player-test; \
	$(GAME) --selftest 1337 7200; unchanged --selftest; \
	$(GAME) --render-test 42 "$$dir"; unchanged --render-test; \
	[ "$$(ls "$$dir"/render_*.ppm | wc -l)" -eq $(RENDER_FIXTURES) ] || { echo "expected $(RENDER_FIXTURES) render fixtures" >&2; exit 1; }; \
	env PATH=/nonexistent $(GAME) --sound-test; unchanged --sound-test; \
	echo "PASS: no headless mode touched the high-score store"

test: $(BIN) check-policy test-cli
	@$(MAKE) --no-print-directory sentinel
	@PYTHONDONTWRITEBYTECODE=1 $(PYTHON) tests/sentinel_coverage.py
	@$(MAKE) --no-print-directory pty-smoke

# The real game on a pseudo-terminal, driven by keys, mouse and a resize.
pty-smoke: $(BIN)
	@PYTHONDONTWRITEBYTECODE=1 timeout 300 $(PYTHON) tests/pty_smoke.py ./$(BIN)

test-cli: $(BIN)
	@set -eu; \
	TMPDIR=$$(mktemp -d); export TMPDIR; trap 'rm -rf "$$TMPDIR"' EXIT HUP INT TERM; \
	check() { \
		set +e; timeout 10 ./$(BIN) "$$@" >/dev/null 2>&1; rc=$$?; set -e; \
		if [ "$$rc" -ne 2 ]; then \
			echo "test-cli: expected exit 2, got $$rc: $(BIN) $$*" >&2; exit 1; \
		fi; \
	}; \
	accept() { \
		set +e; timeout 2 ./$(BIN) "$$@" >/dev/null 2>&1; rc=$$?; set -e; \
		if [ "$$rc" -eq 2 ]; then \
			echo "test-cli: valid arguments refused: $(BIN) $$*" >&2; exit 1; \
		fi; \
	}; \
	check --selftest bad 7200; \
	check --selftest 1x 7200; \
	check --selftest -5 7200; \
	check --selftest -0 7200; \
	check --selftest '' 7200; \
	check --selftest 4294967296 7200; \
	check --selftest 99999999999 7200; \
	check --selftest 1337 0; \
	check --selftest 1337 -1; \
	check --selftest 1337 ''; \
	check --selftest 1337 7200x; \
	check --selftest 1337 10000001; \
	check --selftest 1337 99999999999; \
	check --selftest 1337 7200 extra; \
	accept --selftest 1337 1; \
	accept --selftest 0 1; \
	accept --selftest 4294967295 1; \
	accept --selftest 1337 10000000; \
	check --render-test bad .render-cli; \
	check --render-test 1x .render-cli; \
	check --render-test '' .render-cli; \
	check --render-test 42 .render-cli extra; \
	check --input-test extra; \
	check --rules-test extra; \
	check --sound-test extra; \
	accept --help; \
	check --version extra; \
	check --bogus-option; \
	rm -rf .render-cli

# The instrumented build uses its own SDK build directory, so the normal
# SDK archive never holds sanitizer objects and a later plain make links.
sanitize:
	$(MAKE) clean
	$(MAKE) KILIX_GAME_KIT_BUILD_DIR=$(CURDIR)/build/kilix-game-kit-sanitize CFLAGS='-O1 -g -fsanitize=address,undefined -fno-omit-frame-pointer -Wall -Wextra -Werror -std=c11' \
		KILIX_ASSETS_BUILD_DIR=$(CURDIR)/build/kilix-assets-sanitize \
		LDLIBS='$(KILIX_ASSETS_LDLIBS) $(KILIX_GAME_KIT_LDLIBS) -fsanitize=address,undefined' $(BIN)
	./$(BIN) --input-test
	./$(BIN) --rules-test
	./$(BIN) --menu-test
	./$(BIN) --player-test
	./$(BIN) --selftest 1337 7200
	@dir=$$(mktemp -d); trap 'rm -rf "$$dir"' EXIT HUP INT TERM; ./$(BIN) --render-test 42 "$$dir" >/dev/null
	$(MAKE) clean

clean:
	rm -f $(OBJ) $(BIN) $(LAB) render_*.ppm render_*.png

.PHONY: all lab check-policy sentinel test sanitize clean test-cli pty-smoke

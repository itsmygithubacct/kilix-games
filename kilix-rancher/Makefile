# Shared build fragments define internal archive targets; bare `make` must
# still build the runnable game.
.DEFAULT_GOAL := all

CC ?= cc
KILIX_GAME_KIT_DIR ?= third_party/kilix-game-kit
# In the kilix-games monorepo the SDK is shared; build the kit per game so
# games never share objects built with different flags.
KILIX_GAME_KIT_BUILD_DIR ?= $(CURDIR)/build/kilix-game-kit
include $(KILIX_GAME_KIT_DIR)/mk/game-kit.mk
# PNG art loads through the SDK's kilix-assets library, also built per game.
KILIX_ASSETS_DIR ?= third_party/kilix-game-sdk/kilix-assets
include $(KILIX_ASSETS_DIR)/mk/kilix-assets.mk
CPPFLAGS += -D_DEFAULT_SOURCE -D_POSIX_C_SOURCE=200809L \
	$(KILIX_GAME_KIT_CPPFLAGS) $(KILIX_ASSETS_CPPFLAGS)
CFLAGS ?= -O2 -Wall -Wextra -Wpedantic -std=c11
LDFLAGS ?=
LDLIBS += $(KILIX_GAME_KIT_LDLIBS) $(KILIX_ASSETS_LDLIBS)
# -pthread must reach BOTH the compile and link steps. It is placed directly on
# the recipes (not tucked into CFLAGS/LDLIBS) so it survives a command-line
# `make CFLAGS=...` override, which would otherwise replace CFLAGS wholesale.

BIN = kilix-rancher
SRC = src/main.c src/data.c src/game.c src/minigame.c src/battle.c src/life.c \
	src/save.c src/selftest.c src/gfx.c src/render.c src/render_menus.c \
	src/render_ranch.c src/render_play.c src/sound.c
OBJ = $(SRC:.c=.o)
DEP = $(OBJ:.o=.d)

PREFIX ?= /usr/local
DESTDIR ?=
ASSET_DEST = $(DESTDIR)$(PREFIX)/share/kilix-rancher/assets
IMAGE_ASSETS = assets/kilix.ppm assets/kilix_atlas.ppm assets/font.ppm \
	assets/title.png \
	assets/backgrounds/ranch.ppm assets/backgrounds/arena.ppm \
	$(wildcard assets/opponents/*.ppm) $(wildcard assets/rivals/*.png) \
	$(wildcard assets/trophies/*.png)
SFX_ASSETS := $(sort $(wildcard assets/sfx/*.wav))
EXPECTED_SFX = 29
EXPECTED_RENDERS = 50
RUNTIME_ASSETS = $(IMAGE_ASSETS) $(SFX_ASSETS)

all: $(BIN)

# $(CFLAGS) is repeated on the link line so a sanitizer/coverage build
# (make CFLAGS="-fsanitize=address ...") links its runtime correctly.
$(BIN): $(OBJ) $(KILIX_GAME_KIT_LIB) $(KILIX_ASSETS_LIB)
	$(CC) $(CFLAGS) $(LDFLAGS) -pthread -o $@ $(OBJ) \
		$(KILIX_GAME_KIT_LIB) $(KILIX_ASSETS_LIB) $(LDLIBS)

# -MMD -MP records each object's real header dependencies (in $(DEP)); the
# explicit kilix.h prerequisite covers the very first, pre-.d build.
src/%.o: src/%.c src/kilix.h | $(KILIX_ASSETS_LIB)
	$(CC) $(CPPFLAGS) $(CFLAGS) -pthread -MMD -MP -c -o $@ $<

src/sound.o: $(KILIX_GAME_KIT_DIR)/include/kilix_game_audio.h \
	$(PCM_MIXER_DIR)/include/pcmmix_bank.h
src/save.o: $(KILIX_STATE_DIR)/include/kilix_state.h
src/gfx.o src/render.o src/render_menus.o src/render_ranch.o src/render_play.o: \
	src/gfx.h src/render.h $(SOFT_RASTER_DIR)/include/soft_raster.h
src/main.o: $(KILIX_GAME_KIT_DIR)/include/kilix_game_runtime.h \
	$(KILIX_GAME_KIT_DIR)/include/kilix_game_audio.h \
	$(KITTY_TERMINAL_SESSION_DIR)/include/kitty_terminal_session.h

-include $(DEP)

validate-assets: $(BIN) $(RUNTIME_ASSETS)
	./$(BIN) --validate-assets
	@set -eu; \
	[ "$$(find assets/sfx -maxdepth 1 -type f -name '*.wav' | wc -l)" \
		-eq $(EXPECTED_SFX) ] || \
		{ echo "expected $(EXPECTED_SFX) SFX WAVs" >&2; exit 1; }; \
	for sound in $(SFX_ASSETS); do \
		test "$$(dd if="$$sound" bs=1 count=4 2>/dev/null)" = RIFF; \
		test "$$(dd if="$$sound" bs=1 skip=8 count=4 2>/dev/null)" = WAVE; \
	done

test: $(BIN) validate-assets test-cli test-mouse
	python3 -B ../tests/interrupt.py ./$(BIN)
	python3 tests/test_rival_strip.py
	./$(BIN) --selftest 1337 480
	./$(BIN) --selftest 42 240
	@set -eu; \
	render_dir=$$(mktemp -d); \
	trap 'rm -rf "$$render_dir"' EXIT HUP INT TERM; \
	./$(BIN) --render-test "$$render_dir" 1337; \
	set -- "$$render_dir"/render_*.ppm; \
	test "$$#" -eq $(EXPECTED_RENDERS); \
	for image do test -s "$$image"; done

# Real SGR pixel mouse reports through a pty: hover, click, right-click.
test-mouse: $(BIN)
	python3 tests/pty_mouse_check.py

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
	check --selftest bad 240; \
	check --selftest 1x 240; \
	check --selftest -5 240; \
	check --selftest -0 240; \
	check --selftest '' 240; \
	check --selftest 4294967296 240; \
	check --selftest 99999999999 240; \
	check --selftest 1337 0; \
	check --selftest 1337 -1; \
	check --selftest 1337 ''; \
	check --selftest 1337 240x; \
	check --selftest 1337 1000001; \
	check --selftest 1337 99999999999; \
	check --selftest 1337 240 extra; \
	accept --selftest 1337 1; \
	accept --selftest 0 1; \
	accept --selftest 4294967295 1; \
	accept --selftest 1337 1000000; \
	check --render-test .render-cli bad; \
	check --render-test .render-cli 1x; \
	check --render-test .render-cli ''; \
	check --render-test .render-cli 7 extra; \
	check --bogus-option; \
	rm -rf .render-cli

audio:
	./tools/generate_audio.sh

# The parry, stagger, cup and Hall cues (Python 3 standard library only).
audio-cues:
	python3 tools/generate_cues.py

install: $(BIN) validate-assets
	install -Dm755 $(BIN) "$(DESTDIR)$(PREFIX)/bin/$(BIN)"
	install -d -m755 "$(ASSET_DEST)" "$(ASSET_DEST)/backgrounds" \
		"$(ASSET_DEST)/opponents" "$(ASSET_DEST)/rivals" "$(ASSET_DEST)/care" \
		"$(ASSET_DEST)/icons" "$(ASSET_DEST)/minigame" "$(ASSET_DEST)/trophies" \
		"$(ASSET_DEST)/sfx"
	install -m644 assets/kilix.ppm assets/kilix_atlas.ppm assets/journal.ppm \
		assets/font.ppm assets/rent.ppm assets/title.png "$(ASSET_DEST)/"
	install -m644 assets/backgrounds/*.ppm $(wildcard assets/backgrounds/*.png) \
		"$(ASSET_DEST)/backgrounds/"
	install -m644 assets/rivals/*.png "$(ASSET_DEST)/rivals/"
	install -m644 assets/trophies/*.png "$(ASSET_DEST)/trophies/"
	install -m644 assets/opponents/*.ppm "$(ASSET_DEST)/opponents/"
	install -m644 assets/care/*.ppm "$(ASSET_DEST)/care/"
	install -m644 assets/icons/*.ppm "$(ASSET_DEST)/icons/"
	install -m644 assets/minigame/*.ppm "$(ASSET_DEST)/minigame/"
	install -m644 $(SFX_ASSETS) "$(ASSET_DEST)/sfx/"

uninstall:
	rm -f "$(DESTDIR)$(PREFIX)/bin/$(BIN)"
	rm -rf "$(DESTDIR)$(PREFIX)/share/kilix-rancher"

clean:
	rm -f $(OBJ) $(DEP) $(BIN)
	rm -rf .render-test build

.PHONY: all validate-assets test audio audio-cues install uninstall clean test-cli test-mouse

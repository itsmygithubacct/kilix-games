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
override CPPFLAGS += -D_DEFAULT_SOURCE -D_POSIX_C_SOURCE=200809L \
	$(KILIX_GAME_KIT_CPPFLAGS)
CFLAGS  ?= -O2 -Wall -Wextra -Wpedantic -std=c11
LDFLAGS ?=
LDLIBS  ?= $(KILIX_GAME_KIT_LDLIBS)
PREFIX  ?= /usr/local
DESTDIR ?=

SRC = src/profile.c src/main.c src/game.c src/pilot.c src/render.c src/term.c src/sound.c
OBJ = $(SRC:.c=.o)
BIN = joustix
ASSET_FILES = assets/stage.ppm assets/gameover.ppm assets/cover.ppm assets/wings.ppm assets/specialists.ppm assets/bounder.ppm \
	assets/hunter.ppm assets/shadow.ppm assets/props.ppm assets/platform.ppm
SFX_ASSETS := $(sort $(wildcard assets/sfx/*.wav))
EXPECTED_SFX = 40
ASSET_DEST = $(DESTDIR)$(PREFIX)/share/joustix/assets

all: $(BIN)

$(BIN): $(OBJ) $(KILIX_GAME_KIT_LIB)
	$(CC) $(LDFLAGS) -o $@ $(OBJ) $(KILIX_GAME_KIT_LIB) $(LDLIBS)

src/%.o: src/%.c src/joustix.h
	$(CC) $(CPPFLAGS) $(CFLAGS) -c -o $@ $<

src/sound.o: $(PCM_MIXER_DIR)/include/pcmmix_bank.h
src/pilot.o: src/neural_policy_blob.h
src/render.o: $(SOFT_RASTER_DIR)/include/soft_raster.h
src/term.o: $(KITTY_TERMINAL_SESSION_DIR)/include/kitty_terminal_session.h \
	$(KITTY_KEYBOARD_DIR)/include/kitty_keyboard.h \
	$(KITTY_KEYBOARD_DIR)/include/kitty_keyboard_posix.h \
	$(KITTY_FRAMEBUFFER_DIR)/include/kitty_framebuffer.h

# Headless training/evaluation lab for the neural rider (not part of `all`);
# see tools/neural/README.md.
LAB = tools/neural/joustix-lab
lab: $(LAB)
$(LAB): tools/neural/joustix_lab.c src/game.o src/joustix.h $(KILIX_GAME_KIT_LIB)
	$(CC) $(CPPFLAGS) $(CFLAGS) -Isrc -o $@ tools/neural/joustix_lab.c src/game.o \
		$(KILIX_GAME_KIT_LIB) $(LDLIBS)

check-policy:
	@PYTHONDONTWRITEBYTECODE=1 $(PYTHON) tools/neural/check-policy.py
	@PYTHONDONTWRITEBYTECODE=1 $(PYTHON) tools/neural/test-check-policy.py

test: $(BIN) validate-assets validate-audio check-policy test-cli test-profile
	./$(BIN) --rules-test
	./$(BIN) --menu-test
	./$(BIN) --pilot-test
	./$(BIN) --selftest 1337 12000
	./$(BIN) --selftest 42 12000
	@set -eu; render_dir=$$(mktemp -d); \
	trap 'find "$$render_dir" -depth -delete' EXIT HUP INT TERM; \
	JOUSTIX_RENDER_DIR="$$render_dir" ./$(BIN) --render-test 7; \
	set -- "$$render_dir"/render_*.ppm; \
	[ "$$#" -eq 16 ]; \
	for image do [ -s "$$image" ]; done

test-profile: src/profile.o tests/profile.c
	@mkdir -p build
	$(CC) $(CPPFLAGS) $(CFLAGS) -Isrc -o build/profile-test tests/profile.c src/profile.o $(LDFLAGS)
	@set -eu; scratch=$$(mktemp -d); trap 'find "$$scratch" -depth -delete' EXIT; \
		XDG_DATA_HOME="$$scratch/data" build/profile-test

test-cli: $(BIN)
	@set -eu; \
	TMPDIR=$$(mktemp -d); export TMPDIR; trap 'find "$$TMPDIR" -depth -delete' EXIT HUP INT TERM; \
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
	check --selftest bad 12000; \
	check --selftest 1x 12000; \
	check --selftest -5 12000; \
	check --selftest -0 12000; \
	check --selftest '' 12000; \
	check --selftest 4294967296 12000; \
	check --selftest 99999999999 12000; \
	check --selftest 1337 0; \
	check --selftest 1337 -1; \
	check --selftest 1337 ''; \
	check --selftest 1337 12000x; \
	check --selftest 1337 10000001; \
	check --selftest 1337 99999999999; \
	check --selftest 1337 12000 extra; \
	accept --selftest 1337 1; \
	accept --selftest 0 1; \
	accept --selftest 4294967295 1; \
	accept --selftest 1337 10000000; \
	check --render-test bad; \
	check --render-test 1x; \
	check --render-test ''; \
	check --render-test 7 extra; \
	check --bogus-option

validate-assets: $(ASSET_FILES)
	@set -eu; \
	[ "$$(find assets -maxdepth 1 -name "*.ppm" | wc -l)" -eq 10 ] || \
		{ echo "assets/ must contain only ten production images" >&2; exit 1; }; \
	check_ppm() { \
		file=$$1; width=$$2; height=$$3; \
		test -f "$$file" || { echo "missing production image: $$file" >&2; return 1; }; \
		header=$$(head -n 3 "$$file"); set -- $$header; \
		[ "$$#" -eq 4 ] && [ "$$1" = P6 ] && [ "$$2" = "$$width" ] && \
			[ "$$3" = "$$height" ] && [ "$$4" = 255 ] || \
			{ echo "invalid PPM header: $$file" >&2; return 1; }; \
		header_bytes=$$(printf 'P6\n%s %s\n255\n' "$$width" "$$height" | wc -c); \
		expected=$$((width * height * 3 + header_bytes)); \
		actual=$$(wc -c < "$$file"); \
		[ "$$actual" -eq "$$expected" ] || \
			{ echo "invalid PPM payload: $$file ($$actual, expected $$expected)" >&2; return 1; }; \
	}; \
	check_ppm assets/stage.ppm 640 360; \
	check_ppm assets/gameover.ppm 640 360; \
	check_ppm assets/cover.ppm 640 360; \
	check_ppm assets/wings.ppm 384 288; \
	check_ppm assets/specialists.ppm 320 144; \
	for image in bounder hunter shadow; do check_ppm "assets/$$image.ppm" 512 768; done; \
	check_ppm assets/props.ppm 512 512; \
	check_ppm assets/platform.ppm 640 128

validate-audio:
	@set -eu; \
	count=$$(find assets/sfx -maxdepth 1 -type f -name '*.wav' 2>/dev/null | wc -l); \
	[ "$$count" -eq $(EXPECTED_SFX) ] || \
		{ echo "expected $(EXPECTED_SFX) SFX WAVs, found $$count" >&2; exit 1; }; \
	for sound in assets/sfx/*.wav; do \
		[ "$$(dd if="$$sound" bs=1 count=4 2>/dev/null)" = RIFF ]; \
		[ "$$(dd if="$$sound" bs=1 skip=8 count=4 2>/dev/null)" = WAVE ]; \
	done
	@PYTHONDONTWRITEBYTECODE=1 python3 tools/audio-levels.py check

install: $(BIN) validate-assets validate-audio
	install -Dm755 $(BIN) "$(DESTDIR)$(PREFIX)/bin/$(BIN)"
	install -Dm644 docs/joustix.6 "$(DESTDIR)$(PREFIX)/share/man/man6/joustix.6"
	install -d -m755 "$(ASSET_DEST)" "$(ASSET_DEST)/sfx"
	install -m644 $(ASSET_FILES) "$(ASSET_DEST)/"
	install -m644 $(SFX_ASSETS) "$(ASSET_DEST)/sfx/"

uninstall:
	rm -f "$(DESTDIR)$(PREFIX)/bin/$(BIN)"
	rm -f "$(DESTDIR)$(PREFIX)/share/man/man6/joustix.6"
	rm -f $(foreach file,$(notdir $(ASSET_FILES)),"$(ASSET_DEST)/$(file)")
	rm -f $(foreach file,$(notdir $(SFX_ASSETS)),"$(ASSET_DEST)/sfx/$(file)")
	rmdir --ignore-fail-on-non-empty "$(ASSET_DEST)/sfx" "$(ASSET_DEST)" "$(DESTDIR)$(PREFIX)/share/joustix" 2>/dev/null || true

# The instrumented build uses its own SDK build directory, so the normal
# SDK archive never holds sanitizer objects and a later plain make links.
sanitize:
	$(MAKE) clean
	$(MAKE) KILIX_GAME_KIT_BUILD_DIR=$(CURDIR)/build/kilix-game-kit-sanitize \
		CFLAGS='-O1 -g -fsanitize=address,undefined -fno-omit-frame-pointer -Wall -Wextra -Werror -std=c11' \
		LDLIBS='$(KILIX_GAME_KIT_LDLIBS) -fsanitize=address,undefined' $(BIN)
	./$(BIN) --rules-test
	./$(BIN) --menu-test
	./$(BIN) --pilot-test
	./$(BIN) --selftest 1337 12000
	@set -eu; render_dir=$$(mktemp -d); trap 'find "$$render_dir" -depth -delete' EXIT HUP INT TERM; \
		JOUSTIX_RENDER_DIR="$$render_dir" ./$(BIN) --render-test 7 >/dev/null
	$(MAKE) clean

clean:
	rm -f $(OBJ) $(BIN) $(LAB) render_*.ppm

.PHONY: all test validate-assets validate-audio install uninstall clean lab check-policy sanitize test-cli test-profile

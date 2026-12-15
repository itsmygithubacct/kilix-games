# Shared build fragments define internal archive targets; bare `make` must
# still build the runnable game.
.DEFAULT_GOAL := all

CC      ?= cc
KILIX_GAME_KIT_DIR ?= third_party/kilix-game-kit
# In the kilix-games monorepo the SDK is shared; build the kit per game so
# games never share objects built with different flags.
KILIX_GAME_KIT_BUILD_DIR ?= $(CURDIR)/build/kilix-game-kit
include $(KILIX_GAME_KIT_DIR)/mk/game-kit.mk
override CPPFLAGS += -D_DEFAULT_SOURCE -D_POSIX_C_SOURCE=200809L \
	$(KILIX_GAME_KIT_CPPFLAGS)
CFLAGS  ?= -O2 -Wall -Wextra -std=c11
LDLIBS   = $(KILIX_GAME_KIT_LDLIBS)

SRC = src/main.c src/game.c src/reef.c src/profile.c src/render.c src/term.c src/audio.c src/png.c
OBJ = $(SRC:.c=.o) src/plates.o
BIN = kilix-fishtank

all: $(BIN)

$(BIN): $(OBJ) $(KILIX_GAME_KIT_LIB)
	$(CC) $(CFLAGS) -o $@ $(OBJ) $(KILIX_GAME_KIT_LIB) $(LDLIBS)

src/%.o: src/%.c src/fishtank.h
	$(CC) $(CPPFLAGS) $(CFLAGS) -c -o $@ $<

src/render.o: src/embedded_assets.h $(SOFT_RASTER_DIR)/include/soft_raster.h
src/audio.o: $(PCM_MIXER_DIR)/include/pcmmix_bank.h
src/term.o: $(KITTY_TERMINAL_SESSION_DIR)/include/kitty_terminal_session.h

test: $(BIN) test-cli test-reef validate-audio
	python3 -B ../tests/interrupt.py ./$(BIN)
	./$(BIN) --selftest 1337 7200
	./$(BIN) --render-test 42
	./$(BIN) --sound-test

test-cli: $(BIN)
	@set -eu; \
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
	check --render-test bad; \
	check --render-test 1x; \
	check --render-test ''; \
	check --render-test 7 extra; \
	check --sound-test extra; \
	check --version extra; \
	check --bogus-option

clean:
	rm -f $(OBJ) $(BIN) render_*.ppm render_*.png

.PHONY: all test clean test-cli

# The source paintings are embedded as PNG files and decoded at start-up
# (src/png.c), so the build needs no image tools.
src/plates.o: src/plates.S assets/plates/copperband.png assets/plates/specimens_atlas.png \
		assets/plates/channel.png
	$(CC) -c -o $@ $<

build/test-reef: tests/reef.c src/game.o src/reef.o src/profile.o src/audio.o $(KILIX_GAME_KIT_LIB)
	$(CC) $(CPPFLAGS) $(CFLAGS) -Isrc -o $@ $^ $(LDLIBS)

test-reef: build/test-reef
	@set -eu; dir=$$(mktemp -d); \
	trap 'rm -f "$$dir/kilix-fishtank/reef-v1"; rmdir "$$dir/kilix-fishtank" "$$dir"' EXIT; \
	XDG_DATA_HOME="$$dir" ./build/test-reef

.PHONY: test-reef

# Every cue on its loudness plan (docs/audio-levels.json) with the hashes
# its provenance manifest records.
validate-audio:
	@if command -v python3 >/dev/null; then PYTHONDONTWRITEBYTECODE=1 python3 tools/audio-levels.py check; \
	else echo "validate-audio: python3 not found, loudness check skipped"; fi

.PHONY: validate-audio

# The plates are inside the executable; the sounds are looked up beside it,
# then in ../share/kilix-fishtank/assets/audio (find_audio_root in src/audio.c).
PREFIX ?= /usr/local
AUDIO_DEST = $(DESTDIR)$(PREFIX)/share/kilix-fishtank/assets/audio
EVENT_SOUNDS := $(sort $(wildcard assets/audio/events/*.wav))

install: $(BIN)
	install -Dm755 $(BIN) "$(DESTDIR)$(PREFIX)/bin/$(BIN)"
	install -d -m755 "$(AUDIO_DEST)/events"
	install -m644 assets/audio/fishtank_ambience.wav "$(AUDIO_DEST)/"
	install -m644 $(EVENT_SOUNDS) "$(AUDIO_DEST)/events/"

.PHONY: install

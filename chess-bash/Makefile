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
LDFLAGS ?=
LDLIBS  ?=
THREAD_FLAGS ?= -pthread
CHESS_LIBS = $(KILIX_GAME_KIT_LDLIBS)
PREFIX  ?= /usr/local
DESTDIR ?=

SRC = src/main.c src/game.c src/engine.c src/ai.c src/profile.c src/content.c src/ui.c \
	src/render.c src/term.c src/sound.c
OBJ = $(SRC:.c=.o)
BIN = chess-bash
ENGINE_LIFECYCLE_TEST = tests/engine-lifecycle

ROOT_IMAGES = assets/title.ppm assets/pieces.ppm assets/pieces_direction.ppm \
	assets/pieces_fight.ppm assets/effects.ppm assets/portraits.ppm \
	assets/icons.ppm assets/icons2.ppm assets/crest.ppm
BOARD_IMAGES = assets/boards/ivy-courtyard.ppm \
	assets/boards/marble-terminal.ppm assets/boards/desert-ruins.ppm \
	assets/boards/ice-cathedral.ppm assets/boards/volcanic-forge.ppm \
	assets/boards/orbital-space.ppm
SFX_ASSETS = assets/sfx/select.wav assets/sfx/select_v02.wav \
	assets/sfx/select_v03.wav assets/sfx/move_step.wav \
	assets/sfx/move_step_v02.wav assets/sfx/move_step_v03.wav \
	assets/sfx/move_step_v04.wav assets/sfx/move_step_v05.wav \
	assets/sfx/move_step_v06.wav assets/sfx/capture_clank.wav \
	assets/sfx/capture_clank_v02.wav assets/sfx/capture_clank_v03.wav \
	assets/sfx/capture_clank_v04.wav assets/sfx/capture_clank_v05.wav \
	assets/sfx/fall_thud.wav assets/sfx/fall_thud_v02.wav \
	assets/sfx/fall_thud_v03.wav assets/sfx/fall_thud_v04.wav \
	assets/sfx/start_trumpet.wav assets/sfx/start_trumpet_v02.wav \
	assets/sfx/win_trumpet.wav assets/sfx/win_trumpet_v02.wav \
	assets/sfx/check.wav assets/sfx/check_v02.wav assets/sfx/check_v03.wav
MUSIC_ASSETS = assets/music/thinking_loop.wav assets/music/battle_loop.wav \
	assets/music/victory_fanfare.wav
ASSET_FILES = $(ROOT_IMAGES) $(BOARD_IMAGES) $(SFX_ASSETS) $(MUSIC_ASSETS)
ASSET_DEST = $(DESTDIR)$(PREFIX)/share/chess-bash/assets

all: $(BIN)

$(BIN): $(OBJ) $(KILIX_GAME_KIT_LIB)
	$(CC) $(LDFLAGS) -o $@ $(OBJ) $(KILIX_GAME_KIT_LIB) \
		$(THREAD_FLAGS) $(LDLIBS) $(CHESS_LIBS)

src/%.o: src/%.c src/chess_bash.h
	$(CC) $(CPPFLAGS) $(CFLAGS) $(THREAD_FLAGS) -c -o $@ $<

src/content.o: src/puzzles.inc

src/render.o: $(SOFT_RASTER_DIR)/include/soft_raster.h
src/sound.o: $(PCM_MIXER_DIR)/include/pcmmix_bank.h
src/term.o: $(KITTY_KEYBOARD_DIR)/include/kitty_keyboard.h \
	$(KITTY_KEYBOARD_DIR)/include/kitty_keyboard_posix.h \
	$(KITTY_FRAMEBUFFER_DIR)/include/kitty_framebuffer.h

$(ENGINE_LIFECYCLE_TEST): tests/engine-lifecycle.c src/engine.c src/chess_bash.h
	$(CC) $(CPPFLAGS) $(CFLAGS) $(THREAD_FLAGS) -Isrc $(LDFLAGS) \
		-o $@ tests/engine-lifecycle.c src/engine.c $(LDLIBS)

test: $(BIN) $(ENGINE_LIFECYCLE_TEST) validate-assets test-cli
	python3 -B ../tests/interrupt.py ./$(BIN)
	./$(ENGINE_LIFECYCLE_TEST) ./tests/fake-uci.sh
	./$(BIN) --rules-test
	./$(BIN) --perft-test
	./$(BIN) --fallback-test
	./$(BIN) --ai-suite
	./$(BIN) --puzzle-test
	CHESS_BASH_NO_STOCKFISH=1 ./$(BIN) --ui-test
	./$(BIN) --frame-test
	./$(BIN) --sound-check
	./$(BIN) --selftest 1337 160
	./$(BIN) --selftest 42 300
	./$(BIN) --selftest 7 500
	@render_dir=$$(mktemp -d); \
	trap 'rm -rf "$$render_dir"' EXIT HUP INT TERM; \
	(cd "$$render_dir" && CHESS_BASH_RENDER_DIR="$$render_dir" \
		"$(CURDIR)/$(BIN)" --render-test 42); \
	set -- "$$render_dir"/render_*.ppm; \
	[ "$$#" -eq 35 ]; \
	for image do [ -s "$$image" ]; done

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
	check --selftest bad 160; \
	check --selftest 1x 160; \
	check --selftest -5 160; \
	check --selftest -0 160; \
	check --selftest '' 160; \
	check --selftest 4294967296 160; \
	check --selftest 99999999999 160; \
	check --selftest 1337 0; \
	check --selftest 1337 -1; \
	check --selftest 1337 ''; \
	check --selftest 1337 160x; \
	check --selftest 1337 10000001; \
	check --selftest 1337 99999999999; \
	check --selftest 1337 160 extra; \
	accept --selftest 1337 1; \
	accept --selftest 0 1; \
	accept --selftest 4294967295 1; \
	accept --selftest 1337 10000000; \
	check --render-test bad; \
	check --render-test 1x; \
	check --render-test ''; \
	check --render-test 7 extra; \
	check --fallback-test extra; \
	check --rules-test extra; \
	check --perft-test extra; \
	check --sound-test extra; \
	check --sound-check extra; \
	check --sound-export; \
	check --sound-export a b; \
	check --frame-test extra; \
	check --version extra; \
	check --help extra; \
	check --bogus-option; \
	check --perft; \
	check --perft ''; \
	check --perft -1; \
	check --perft 9; \
	check --perft 1x; \
	check --perft 4294967297; \
	check --perft -4294967295; \
	accept --perft 0; \
	accept --perft 8; \
	check --perft 1 'rnbqkbnr/pppppppp/8/8/8/8/PPPPPPPP/RNBQKBNR w KQkq - 0 1' extra; \
	check --ai-test 0 1; \
	check --ai-test 20000x 1; \
	check --ai-test 10000001 1; \
	check --ai-test 20000 -1; \
	check --ai-test 20000 6; \
	check --ai-test 20000 ''; \
	accept --ai-test 10000000 2; \
	accept --ai-test 20000 0; \
	accept --ai-test 1 5; \
	check --ai-suite extra; \
	check --ui-test extra; \
	check --puzzle-test extra; \
	check --puzzle-gen; \
	check --puzzle-gen 1; \
	check --puzzle-gen 1 0; \
	check --ai-test 20000 1 extra; \
	set +e; out=$$(CHESS_BASH_ASSETS="$$TMPDIR/no-assets" timeout 10 ./$(BIN) 2>&1 </dev/null); rc=$$?; set -e; \
	case "$$rc:$$out" in \
	1:*"required asset"*) ;; \
	*) echo "test-cli: missing assets not reported before start (exit $$rc): $$out" >&2; exit 1 ;; \
	esac; \
	check --script; \
	check --script a b; \
	check --battle-test; \
	check --battle-test a b; \
	rm -rf .render-cli

validate-assets: $(ASSET_FILES)
	@set -eu; \
	check_ppm() { \
		file=$$1; width=$$2; height=$$3; \
		test -f "$$file" || { echo "missing asset: $$file" >&2; return 1; }; \
		header=$$(head -n 3 "$$file"); set -- $$header; \
		[ "$$#" -eq 4 ] && [ "$$1" = P6 ] && [ "$$2" = "$$width" ] && \
			[ "$$3" = "$$height" ] && [ "$$4" = 255 ] || \
			{ echo "invalid PPM header: $$file" >&2; return 1; }; \
		header_bytes=$$(printf 'P6\n%s %s\n255\n' "$$width" "$$height" | wc -c); \
		expected=$$((width * height * 3 + header_bytes)); \
		actual=$$(wc -c < "$$file"); \
		[ "$$actual" -eq "$$expected" ] || \
			{ echo "invalid PPM payload: $$file ($$actual, expected $$expected bytes)" >&2; return 1; }; \
	}; \
	check_wav() { \
		file=$$1; \
		test -s "$$file" || { echo "missing audio asset: $$file" >&2; return 1; }; \
		[ "$$(dd if="$$file" bs=1 count=4 2>/dev/null)" = RIFF ] && \
			[ "$$(dd if="$$file" bs=1 skip=8 count=4 2>/dev/null)" = WAVE ] || \
			{ echo "invalid WAV header: $$file" >&2; return 1; }; \
		format=$$(od -An -tu2 -j20 -N2 "$$file" | tr -d '[:space:]'); \
		channels=$$(od -An -tu2 -j22 -N2 "$$file" | tr -d '[:space:]'); \
		rate=$$(od -An -tu4 -j24 -N4 "$$file" | tr -d '[:space:]'); \
		bits=$$(od -An -tu2 -j34 -N2 "$$file" | tr -d '[:space:]'); \
		[ "$$format" = 1 ] && [ "$$channels" = 1 ] && \
			[ "$$rate" = 44100 ] && [ "$$bits" = 16 ] || \
			{ echo "unsupported WAV format: $$file (need mono 44.1 kHz PCM16)" >&2; return 1; }; \
	}; \
	check_ppm assets/title.ppm 640 360; \
	check_ppm assets/pieces.ppm 768 256; \
	check_ppm assets/pieces_direction.ppm 768 512; \
	check_ppm assets/pieces_fight.ppm 768 1024; \
	check_ppm assets/effects.ppm 640 384; \
	check_ppm assets/portraits.ppm 960 160; \
	check_ppm assets/icons.ppm 512 64; \
	check_ppm assets/icons2.ppm 512 64; \
	check_ppm assets/crest.ppm 256 256; \
	for image in $(BOARD_IMAGES); do check_ppm "$$image" 640 360; done; \
	for audio in $(SFX_ASSETS) $(MUSIC_ASSETS); do check_wav "$$audio"; done

install: $(BIN) validate-assets
	install -Dm755 $(BIN) "$(DESTDIR)$(PREFIX)/bin/$(BIN)"
	install -d -m755 "$(ASSET_DEST)" "$(ASSET_DEST)/boards" \
		"$(ASSET_DEST)/sfx" "$(ASSET_DEST)/music"
	install -m644 $(ROOT_IMAGES) "$(ASSET_DEST)/"
	install -m644 $(BOARD_IMAGES) "$(ASSET_DEST)/boards/"
	install -m644 $(SFX_ASSETS) "$(ASSET_DEST)/sfx/"
	install -m644 $(MUSIC_ASSETS) "$(ASSET_DEST)/music/"
	install -Dm644 docs/chess-bash.6 "$(DESTDIR)$(PREFIX)/share/man/man6/chess-bash.6"

uninstall:
	rm -f "$(DESTDIR)$(PREFIX)/bin/$(BIN)"
	rm -rf "$(DESTDIR)$(PREFIX)/share/chess-bash"
	rm -f "$(DESTDIR)$(PREFIX)/share/man/man6/chess-bash.6"

clean:
	rm -f $(OBJ) $(BIN) $(ENGINE_LIFECYCLE_TEST) \
		render_*.ppm render_*.png battle_*.ppm battle_*.png
	rm -rf .test-render

.PHONY: all test validate-assets install uninstall clean test-cli

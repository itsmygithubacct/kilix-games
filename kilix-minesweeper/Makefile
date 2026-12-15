.DEFAULT_GOAL := all
CC ?= cc
KILIX_GAME_KIT_DIR := third_party/kilix-game-sdk/kilix-game-kit
KILIX_GAME_KIT_BUILD_DIR := $(CURDIR)/build/kit
include $(KILIX_GAME_KIT_DIR)/mk/game-kit.mk
CFLAGS ?= -std=c11 -O2 -Wall -Wextra -Wpedantic
CPPFLAGS += -D_POSIX_C_SOURCE=200809L -D_DEFAULT_SOURCE -Isrc -Ibuild $(KILIX_GAME_KIT_CPPFLAGS) $(shell pkg-config --cflags cairo)
LDLIBS += $(KILIX_GAME_KIT_LDLIBS) $(shell pkg-config --libs cairo)
OBJ := $(patsubst src/%.c,build/%.o,$(wildcard src/*.c))
.PHONY: all test test-cli validate-audio install clean
PREFIX ?= /usr/local
all: kilix-minesweeper
kilix-minesweeper: $(OBJ) $(KILIX_GAME_KIT_LIB)
	$(CC) $(CFLAGS) -o $@ $^ $(LDLIBS)
build/%.o: src/%.c
	@mkdir -p build
	$(CC) $(CPPFLAGS) $(CFLAGS) -MMD -MP -c $< -o $@
build/art.h: assets/coast.png assets/symbols.png
	@mkdir -p build
	python3 -c 'import pathlib,sys; print("\n".join("static const unsigned char "+p.stem+"[] = {"+",".join(map(str,p.read_bytes()))+"};" for p in map(pathlib.Path,sys.argv[1:])))' $^ > $@
build/render.o: build/art.h
test: all test-cli validate-audio
	python3 -B ../tests/interrupt.py ./kilix-minesweeper
	./kilix-minesweeper --selftest
	python3 tests/terminal.py ./kilix-minesweeper

# Keep the instrumented game and SDK separate from the installable build.
SAN_DIR := $(CURDIR)/build/sanitize/$(notdir $(firstword $(CC)))
SAN_LIB := $(SAN_DIR)/kit/$(notdir $(KILIX_GAME_KIT_LIB))
SAN_FLAGS := -std=c11 -O1 -g -Wall -Wextra -Wpedantic -fno-omit-frame-pointer \
	-fsanitize=address,undefined -fno-sanitize-recover=all
.PHONY: sanitize
sanitize: export ASAN_OPTIONS := detect_leaks=1:halt_on_error=1
sanitize: export UBSAN_OPTIONS := halt_on_error=1
sanitize: build/art.h
	$(MAKE) -C $(KILIX_GAME_KIT_ROOT) BUILD_DIR="$(SAN_DIR)/kit" \
		CFLAGS="$(SAN_FLAGS)" "$(SAN_LIB)"
	$(CC) $(CPPFLAGS) $(SAN_FLAGS) -Dmain=survey_main -c src/main.c -o "$(SAN_DIR)/main.o"
	$(CC) $(CPPFLAGS) $(SAN_FLAGS) $(shell pkg-config --cflags fontconfig) \
		tests/sanitize.c "$(SAN_DIR)/main.o" $(filter-out src/main.c,$(wildcard src/*.c)) \
		"$(SAN_LIB)" $(LDLIBS) $(shell pkg-config --libs fontconfig) -o "$(SAN_DIR)/survey"
	"$(SAN_DIR)/survey" --selftest
	python3 tests/terminal.py "$(SAN_DIR)/survey"

# Render the synthesized cues and hold them to docs/audio-levels.json.
validate-audio: all
	@mkdir -p build/cues
	./kilix-minesweeper --sound-render build/cues >/dev/null
	@PYTHONDONTWRITEBYTECODE=1 python3 tools/audio-levels.py check
test-cli: all
	@set -eu; \
	check() { \
		set +e; timeout 10 ./kilix-minesweeper "$$@" </dev/null >/dev/null 2>&1; rc=$$?; set -e; \
		if [ "$$rc" -ne 2 ]; then \
			echo "test-cli: expected exit 2, got $$rc: kilix-minesweeper $$*" >&2; exit 1; \
		fi; \
	}; \
	accept() { \
		set +e; timeout 5 ./kilix-minesweeper "$$@" </dev/null >/dev/null 2>&1; rc=$$?; set -e; \
		if [ "$$rc" -eq 2 ]; then \
			echo "test-cli: valid arguments refused: kilix-minesweeper $$*" >&2; exit 1; \
		fi; \
	}; \
	check --seed bad; check --seed 1x; check --seed -5; check --seed ''; check --seed +7; \
	check --seed 4294967296; check --seed 99999999999; check --seed; check --seed 7 extra; \
	check --selftest extra; check --render-test; check --render-test a b; \
	check --sound-render; check --version extra; check --help extra; \
	check --bogus-option; check -q; check ''; \
	accept --version; accept --help; accept --seed 0; accept --seed 4294967295; \
	echo "test-cli: argument checks passed"
# Art is embedded and the cues are synthesized, so the binary is all there is.
install: all
	install -Dm755 kilix-minesweeper "$(DESTDIR)$(PREFIX)/bin/kilix-minesweeper"
clean:
	$(RM) -r build kilix-minesweeper
-include $(OBJ:.o=.d)

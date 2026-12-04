# Shared build fragments define internal archive targets; bare `make` must
# still build the runnable game.
.DEFAULT_GOAL := all

CC      ?= cc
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
CFLAGS  ?= -O2 -Wall -Wextra -Wpedantic -std=c11
LDFLAGS ?=
LDLIBS  ?= $(KILIX_ASSETS_LDLIBS) $(KILIX_GAME_KIT_LDLIBS)
LIBS     = $(KILIX_ASSETS_LIB) $(KILIX_GAME_KIT_LIB)
PYTHON  ?= python3
PREFIX  ?= /usr/local
DESTDIR ?=
RENDER_FIXTURES = 32

SRC = src/main.c src/game.c src/levels.c src/physics.c src/entities.c src/boss.c \
	src/bot.c src/profile.c src/art.c src/render.c src/ui.c src/term.c src/sound.c \
	src/tests.c
OBJ = $(SRC:.c=.o)
BIN = kilix-jpak

all: $(BIN)

$(BIN): $(OBJ) $(LIBS)
	$(CC) $(LDFLAGS) -o $@ $(OBJ) $(LIBS) $(LDLIBS)

src/%.o: src/%.c src/kilix_jpak.h
	$(CC) $(CPPFLAGS) $(CFLAGS) -MMD -MP -c -o $@ $<

src/art.o: $(KILIX_ASSETS_DIR)/include/kilix_assets.h

test: $(BIN) originality-check test-cli
	./$(BIN) --rules-test
	./$(BIN) --input-test
	./$(BIN) --sound-test
	./$(BIN) --selftest 1337 12000
	./$(BIN) --selftest 42 6000
	@render_dir=$$(mktemp -d); \
	trap 'rm -r "$$render_dir"' EXIT HUP INT TERM; \
	KILIX_JPAK_RENDER_DIR="$$render_dir" ./$(BIN) --render-test 7 >/dev/null; \
	set -- "$$render_dir"/render_*.ppm; \
	[ "$$#" -eq $(RENDER_FIXTURES) ] || { echo "expected $(RENDER_FIXTURES) renders, got $$#" >&2; exit 1; }; \
	for image do [ -s "$$image" ]; done; \
	! cmp -s "$$render_dir/render_walk_stride_a.ppm" \
	          "$$render_dir/render_walk_stride_b.ppm"; \
	echo "PASS render-test fixtures=$$#"
	@$(MAKE) --no-print-directory pty-smoke

test-fast: $(BIN) test-cli
	./$(BIN) --rules-test
	./$(BIN) --input-test
	./$(BIN) --selftest 1337 1800

# The real game on a pseudo-terminal, driven by keys, mouse and a resize.
pty-smoke: $(BIN)
	@PYTHONDONTWRITEBYTECODE=1 timeout 300 $(PYTHON) tests/pty_smoke.py ./$(BIN)

test-cli: $(BIN)
	@set -eu; \
	check() { \
		set +e; KILIX_JPAK_NO_PROFILE=1 timeout 20 ./$(BIN) "$$@" >/dev/null 2>&1; rc=$$?; set -e; \
		if [ "$$rc" -ne 2 ]; then \
			echo "test-cli: expected exit 2, got $$rc: $(BIN) $$*" >&2; exit 1; \
		fi; \
	}; \
	./$(BIN) --version >/dev/null; \
	./$(BIN) --help >/dev/null; \
	./$(BIN) --dump-level 1 >/dev/null; \
	./$(BIN) --dump-level 20 >/dev/null; \
	check --dump-level 1junk; \
	check --dump-level 0; \
	check --dump-level 21; \
	check --level +1; \
	check --level 0; \
	check --level 21; \
	check --selftest 1 2 extra; \
	check --selftest bad 10; \
	check --selftest 4294967296 10; \
	check --selftest 1 0; \
	check --render-test 1x; \
	check --rules-test extra; \
	check --input-test extra; \
	check --sound-test extra; \
	check --bot-report 1 extra; \
	check --bot-report bad; \
	check --version extra; \
	check --bogus-option; \
	echo "PASS test-cli"

# No foreign game data in the tree, and every shipped image is recorded in
# the provenance file.
originality-check:
	@bad=$$(find . \( -path './.git' -o -path './third_party' -o -path './build' \) -prune -o \
		-type f \( -iname '*.dat' -o -iname '*.exe' -o -iname '*.jet' \) -print); \
	[ -z "$$bad" ] || { echo "foreign data files found:" >&2; echo "$$bad" >&2; exit 1; }
	@for f in assets/art/*.png; do \
		grep -q "$$(basename "$$f")" assets/art/PROVENANCE.md || \
			{ echo "$$f is missing from assets/art/PROVENANCE.md" >&2; exit 1; }; \
	done

# The instrumented build uses its own SDK build directory, so the normal
# SDK archive never holds sanitizer objects and a later plain make links.
sanitize:
	$(MAKE) clean
	$(MAKE) KILIX_GAME_KIT_BUILD_DIR=$(CURDIR)/build/kilix-game-kit-sanitize \
		KILIX_ASSETS_BUILD_DIR=$(CURDIR)/build/kilix-assets-sanitize \
		CFLAGS='-O1 -g -Wall -Wextra -Wpedantic -std=c11 -fsanitize=address,undefined -fno-omit-frame-pointer' \
		LDFLAGS='-fsanitize=address,undefined'
	./$(BIN) --rules-test
	./$(BIN) --input-test
	./$(BIN) --sound-test
	./$(BIN) --selftest 9 2400
	@render_dir=$$(mktemp -d); \
	trap 'rm -r "$$render_dir"' EXIT HUP INT TERM; \
	KILIX_JPAK_RENDER_DIR="$$render_dir" ./$(BIN) --render-test 9 >/dev/null
	$(MAKE) clean
	$(MAKE)

install: $(BIN)
	install -Dm755 $(BIN) "$(DESTDIR)$(PREFIX)/bin/$(BIN)"
	install -Dm644 docs/kilix-jpak.6 "$(DESTDIR)$(PREFIX)/share/man/man6/kilix-jpak.6"
	for f in assets/art/*.png; do \
		install -Dm644 "$$f" "$(DESTDIR)$(PREFIX)/share/kilix-jpak/$$f"; \
	done

uninstall:
	rm -f "$(DESTDIR)$(PREFIX)/bin/$(BIN)"
	rm -f "$(DESTDIR)$(PREFIX)/share/man/man6/kilix-jpak.6"
	rm -f "$(DESTDIR)$(PREFIX)/share/kilix-jpak/assets/art/"*.png

clean:
	rm -f $(OBJ) $(OBJ:.o=.d) $(BIN) render_*.ppm render_*.png

-include $(OBJ:.o=.d)

.PHONY: all test test-fast test-cli pty-smoke originality-check sanitize install uninstall clean

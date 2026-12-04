# Shared build fragments define internal archive targets; bare `make` must
# still build the runnable game.
.DEFAULT_GOAL := all

CC       ?= cc
PYTHON   ?= python3
KILIX_GAME_KIT_DIR ?= third_party/kilix-game-kit
# In the kilix-games monorepo the SDK is shared; build the kit per game so
# games never share objects built with different flags.
KILIX_GAME_KIT_BUILD_DIR ?= $(CURDIR)/build/kilix-game-kit
include $(KILIX_GAME_KIT_DIR)/mk/game-kit.mk
# The graphical edition also loads PNG art through kilix-assets.
KILIX_ASSETS_DIR ?= third_party/kilix-game-sdk/kilix-assets
KILIX_ASSETS_BUILD_DIR ?= $(CURDIR)/build/kilix-assets
include $(KILIX_ASSETS_DIR)/mk/kilix-assets.mk
override CPPFLAGS += -D_DEFAULT_SOURCE -D_POSIX_C_SOURCE=200809L \
	$(KILIX_GAME_KIT_CPPFLAGS)
CFLAGS   ?= -O2 -Wall -Wextra -Wpedantic -std=c11
override CFLAGS += -ffp-contract=off
LDFLAGS  ?=
LDLIBS   ?= $(KILIX_GAME_KIT_LDLIBS)
PREFIX   ?= /usr/local
DESTDIR  ?=

# The text edition.
SRC = src/main.c src/engine.c src/game.c src/render.c src/term.c
OBJ = $(SRC:.c=.o)
BIN = tictactoe-tui

# The graphical edition: its own binary, sharing the rules engine, solver
# and neural player in src/engine.c.
GFX_SRC = gfx/main.c gfx/rules.c gfx/ai.c gfx/app.c gfx/layout.c gfx/draw.c \
	gfx/text.c gfx/audio.c gfx/save.c gfx/tests.c
GFX_OBJ = $(GFX_SRC:.c=.o)
GFX_BIN = tictactoe-gfx
GFX_ASSETS = $(sort $(wildcard assets/gfx/*.png))
SFX_ASSETS = $(sort $(wildcard assets/sfx/*.wav))
GFX_SHARE = $(DESTDIR)$(PREFIX)/share/tictactoe-gfx/assets

all: $(BIN) $(GFX_BIN)

$(BIN): $(OBJ) $(KILIX_GAME_KIT_LIB)
	$(CC) $(LDFLAGS) -o $@ $(OBJ) $(KILIX_GAME_KIT_LIB) $(LDLIBS)

src/%.o: src/%.c src/ttt.h
	$(CC) $(CPPFLAGS) $(CFLAGS) -c -o $@ $<

src/engine.o: src/neural_policy_blob.h

$(GFX_BIN): $(GFX_OBJ) src/engine.o $(KILIX_ASSETS_LIB) $(KILIX_GAME_KIT_LIB)
	$(CC) $(LDFLAGS) -o $@ $(GFX_OBJ) src/engine.o $(KILIX_ASSETS_LIB) \
		$(KILIX_GAME_KIT_LIB) $(LDLIBS) $(KILIX_ASSETS_LDLIBS)

gfx/%.o: gfx/%.c gfx/gfx.h src/ttt.h
	$(CC) $(CPPFLAGS) $(KILIX_ASSETS_CPPFLAGS) $(CFLAGS) -c -o $@ $<

# Retrains the network (numpy) and reinstalls the blob, header and provenance.
train:
	PYTHONDONTWRITEBYTECODE=1 $(PYTHON) tools/neural/train.py

check-policy:
	@PYTHONDONTWRITEBYTECODE=1 $(PYTHON) tools/neural/check-policy.py
	@PYTHONDONTWRITEBYTECODE=1 $(PYTHON) tools/neural/test-check-policy.py

# Regenerates the sound bank (deterministic; needs only Python 3).
sfx:
	PYTHONDONTWRITEBYTECODE=1 $(PYTHON) tools/gen_sfx.py --out assets/sfx

check-sfx:
	@PYTHONDONTWRITEBYTECODE=1 $(PYTHON) tools/gen_sfx.py --check assets/sfx

test: $(BIN) $(GFX_BIN) check-policy check-sfx
	./$(BIN) --rules-test
	./$(BIN) --neural-test
	./$(BIN) --render-test
	@PYTHONDONTWRITEBYTECODE=1 $(PYTHON) tests/pty_check.py
	./$(GFX_BIN) --rules-test
	./$(GFX_BIN) --ai-test
	@set -eu; \
	first=$$(mktemp); second=$$(mktemp); \
	trap 'rm -f "$$first" "$$second"' EXIT HUP INT TERM; \
	./$(GFX_BIN) --selftest 1337 >"$$first"; \
	./$(GFX_BIN) --selftest 1337 >"$$second"; \
	cmp "$$first" "$$second"; tail -n 1 "$$first"
	@set -eu; \
	dir=$$(mktemp -d); trap 'rm -rf "$$dir"' EXIT HUP INT TERM; \
	./$(GFX_BIN) --render-test "$$dir" | tail -n 2; \
	set -- "$$dir"/render_*.ppm; \
	[ "$$#" -ge 20 ] || { echo "expected at least 20 render fixtures, found $$#" >&2; exit 1; }
	@PYTHONDONTWRITEBYTECODE=1 $(PYTHON) tests/pty_check_gfx.py
	@set -eu; \
	root=$$(mktemp -d); trap 'rm -rf "$$root"' EXIT HUP INT TERM; \
	$(MAKE) --no-print-directory DESTDIR="$$root" PREFIX=/usr/local install; \
	"$$root/usr/local/bin/$(BIN)" --version; \
	(cd / && "$$root/usr/local/bin/$(GFX_BIN)" --asset-check)

# Optional: run the graphical edition on a pseudo-terminal, press a few keys
# and save the frames it sends as PNGs (needs /dev/shm and Pillow; skips
# without them). FRAMES_DIR=... chooses where.
capture-frames: $(GFX_BIN)
	@PYTHONDONTWRITEBYTECODE=1 $(PYTHON) tests/capture_frames.py $(if $(FRAMES_DIR),--out "$(FRAMES_DIR)")

# The instrumented build uses its own SDK build directories, so the normal
# SDK archives never hold sanitizer objects and a later plain make links.
sanitize:
	$(MAKE) clean
	$(MAKE) KILIX_GAME_KIT_BUILD_DIR=$(CURDIR)/build/kilix-game-kit-sanitize \
		KILIX_ASSETS_BUILD_DIR=$(CURDIR)/build/kilix-assets-sanitize \
		CFLAGS='-O1 -g -fsanitize=address,undefined -fno-omit-frame-pointer -Wall -Wextra -Wpedantic -Werror -std=c11' \
		LDFLAGS='-fsanitize=address,undefined' $(BIN) $(GFX_BIN)
	./$(BIN) --rules-test
	./$(BIN) --neural-test
	./$(BIN) --render-test
	./$(GFX_BIN) --rules-test
	./$(GFX_BIN) --selftest 7
	@dir=$$(mktemp -d); trap 'rm -rf "$$dir"' EXIT HUP INT TERM; \
	./$(GFX_BIN) --render-test "$$dir" | tail -n 1
	$(MAKE) clean

install: $(BIN) $(GFX_BIN)
	install -Dm755 $(BIN) "$(DESTDIR)$(PREFIX)/bin/$(BIN)"
	install -Dm755 $(GFX_BIN) "$(DESTDIR)$(PREFIX)/bin/$(GFX_BIN)"
	install -d -m755 "$(GFX_SHARE)/gfx" "$(GFX_SHARE)/sfx"
	install -m644 $(GFX_ASSETS) "$(GFX_SHARE)/gfx/"
	install -m644 $(SFX_ASSETS) "$(GFX_SHARE)/sfx/"

uninstall:
	rm -f "$(DESTDIR)$(PREFIX)/bin/$(BIN)" "$(DESTDIR)$(PREFIX)/bin/$(GFX_BIN)"
	rm -rf "$(DESTDIR)$(PREFIX)/share/tictactoe-gfx"

clean:
	rm -f $(OBJ) $(BIN) $(GFX_OBJ) $(GFX_BIN)
	rm -rf build

.PHONY: all train check-policy sfx check-sfx capture-frames test sanitize install uninstall clean

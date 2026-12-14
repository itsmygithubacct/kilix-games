# solitaire-tui: two editions of one game.
#   bin/solitaire-tui  the curses edition (pure Python, nothing to compile)
#   kilix-solitaire    the graphical edition (C, Kitty graphics via kilix-game-sdk)
#
# The SDK fragments define their own archive targets; bare `make` must still
# run the default goal below.
.DEFAULT_GOAL := all

PYTHON ?= python3
CC     ?= cc

KILIX_GAME_SDK_DIR ?= third_party/kilix-game-sdk
include $(KILIX_GAME_SDK_DIR)/mk/kilix-game-sdk.mk
# Build the kit per game so games never share objects built with other flags.
KILIX_GAME_KIT_BUILD_DIR ?= $(CURDIR)/build/kilix-game-kit
KILIX_ASSETS_BUILD_DIR ?= $(CURDIR)/build/kilix-assets
include $(KILIX_GAME_KIT_DIR)/mk/game-kit.mk
include $(KILIX_ASSETS_DIR)/mk/kilix-assets.mk

VERSION ?= 1.0.0
CFLAGS  ?= -O2 -Wall -Wextra -Wpedantic -std=c11
override CPPFLAGS += -Isrc $(KILIX_GAME_KIT_CPPFLAGS) $(KILIX_ASSETS_CPPFLAGS) \
	-DKILIX_SOLITAIRE_VERSION=\"$(VERSION)\"
LDLIBS += $(KILIX_ASSETS_LDLIBS) $(KILIX_GAME_KIT_LDLIBS)

BIN := kilix-solitaire
PREFIX ?= /usr/local
GAME_ASSETS := $(wildcard assets/backs/*.png assets/courts/*.png assets/fonts/*.png \
            assets/fonts/*.txt assets/sfx/*.wav assets/tables/*.png assets/title/*.png) \
            assets/PROVENANCE.md assets/prompts.json
O   := build/obj
SRC := $(sort $(wildcard src/*.c))
OBJ := $(SRC:src/%.c=$(O)/%.o)
DEP := $(OBJ:.o=.d)

.PHONY: all graphical check-policy test test-python test-graphical run run-graphical \
	simulate render clean install test-install

# `all` is the catalog gate for the curses edition: it checks that the
# launcher can run and that the shipped network is the one its manifest
# describes. It needs no compiler, so the curses edition installs anywhere.
all: check-policy
	@test -x bin/solitaire-tui
	@PYTHONDONTWRITEBYTECODE=1 ./bin/solitaire-tui --version

graphical: $(BIN)

$(BIN): $(OBJ) $(KILIX_ASSETS_LIB) $(KILIX_GAME_KIT_LIB)
	$(CC) $(CFLAGS) -pthread -o $@ $(OBJ) $(KILIX_ASSETS_LIB) $(KILIX_GAME_KIT_LIB) $(LDLIBS)

$(O):
	mkdir -p $@

$(O)/%.o: src/%.c | $(O)
	$(CC) $(CPPFLAGS) $(CFLAGS) -pthread -MMD -MP -c -o $@ $<

check-policy:
	@PYTHONDONTWRITEBYTECODE=1 $(PYTHON) tools/neural/check-policy.py

# The curses launcher remains usable from a source checkout without a C build.
install: $(BIN)
	install -Dm755 $(BIN) "$(DESTDIR)$(PREFIX)/bin/$(BIN)"
	@set -e; for file in $(GAME_ASSETS); do \
		install -Dm644 "$$file" "$(DESTDIR)$(PREFIX)/share/$(BIN)/$$file"; \
	done
	install -Dm644 LICENSE "$(DESTDIR)$(PREFIX)/share/doc/$(BIN)/LICENSE"

test-install: $(BIN)
	@set -eu; d=$$(mktemp -d); trap 'rm -r -- "$$d"' EXIT; \
	 $(MAKE) --no-print-directory install DESTDIR="$$d" PREFIX=/usr; \
	 cd "$$d"; unset KILIX_SOLITAIRE_ASSETS; \
	 ./usr/bin/$(BIN) --asset-test

test: test-python test-graphical test-install

# The curses edition's unittest modules, run side by side (tools/run_tests.py).
test-python: check-policy
	PYTHONDONTWRITEBYTECODE=1 $(PYTHON) tools/run_tests.py

test-graphical: $(BIN)
	./$(BIN) --version
	./$(BIN) --asset-test
	./$(BIN) --rules-test
	./$(BIN) --ui-test
	./$(BIN) --frame-test
	@a=$$(./$(BIN) --selftest 1337 40); b=$$(./$(BIN) --selftest 1337 40); \
	 test "$$a" = "$$b" || { echo "selftest is not deterministic" >&2; exit 1; }; \
	 echo "$$a"
	@d=$$(mktemp -d); trap 'rm -rf "$$d"' EXIT; \
	 ./$(BIN) --render-test "$$d" && \
	 $(PYTHON) tools/validate_renders.py "$$d"
	KILIX_SOLITAIRE_BIN=$(CURDIR)/$(BIN) PYTHONDONTWRITEBYTECODE=1 \
	 $(PYTHON) -m unittest tests.test_graphical_pty

run:
	./bin/solitaire-tui

run-graphical: $(BIN)
	./$(BIN)

# Render every screen to docs/screenshots/ (PNG) for review and the README.
render: $(BIN)
	@d=$$(mktemp -d); trap 'rm -rf "$$d"' EXIT; \
	 ./$(BIN) --render-test "$$d" && \
	 $(PYTHON) tools/validate_renders.py "$$d" --docs docs/screenshots

simulate:
	./bin/solitaire-tui --simulate greedy --games 200

clean:
	find . -name __pycache__ -type d -prune -exec rm -rf {} +
	rm -rf build $(BIN)

-include $(DEP)

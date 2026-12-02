.DEFAULT_GOAL := all
CC ?= cc
KILIX_GAME_KIT_DIR := third_party/kilix-game-sdk/kilix-game-kit
KILIX_GAME_KIT_BUILD_DIR := $(CURDIR)/build/kit
include $(KILIX_GAME_KIT_DIR)/mk/game-kit.mk
CFLAGS ?= -std=c11 -O2 -Wall -Wextra -Wpedantic
CPPFLAGS += -D_POSIX_C_SOURCE=200809L -D_DEFAULT_SOURCE -Isrc -Ibuild $(KILIX_GAME_KIT_CPPFLAGS) $(shell pkg-config --cflags cairo)
LDLIBS += $(KILIX_GAME_KIT_LDLIBS) $(shell pkg-config --libs cairo)
OBJ := $(patsubst src/%.c,build/%.o,$(wildcard src/*.c))
.PHONY: all test clean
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
test: all
	./kilix-minesweeper --selftest
	python3 tests/terminal.py ./kilix-minesweeper
clean:
	$(RM) -r build kilix-minesweeper
-include $(OBJ:.o=.d)

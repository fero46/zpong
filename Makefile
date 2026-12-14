# Quick build for Linux and macOS. Needs SDL 3.4 or newer and pkg-config.
# For Windows, IDEs and the browser build use CMakeLists.txt instead.
CC      ?= cc
CFLAGS  ?= -O2 -g
WARN    := -std=c11 -Wall -Wextra -Wpedantic
SDL_CFLAGS := $(shell pkg-config --cflags sdl3)
SDL_LIBS   := $(shell pkg-config --libs sdl3)

SRC := $(wildcard src/*.c)
HDR := $(wildcard src/*.h)

build/zpong: $(SRC) $(HDR)
	@mkdir -p build
	$(CC) $(CFLAGS) $(WARN) $(SDL_CFLAGS) $(SRC) -o $@ $(SDL_LIBS) -lm

build/sim_test: tests/sim_test.c src/game.c src/game.h
	@mkdir -p build
	$(CC) $(CFLAGS) $(WARN) -Isrc tests/sim_test.c src/game.c -o $@ -lm

.PHONY: run test clean
run: build/zpong
	./build/zpong

test: build/sim_test
	./build/sim_test

clean:
	rm -rf build

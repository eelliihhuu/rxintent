CC = gcc

# Robustly find flags for SDL2 and Lua (checking common Lua version suffixes)
SDL_CFLAGS := $(shell pkg-config --cflags sdl2 2>/dev/null || pkg-config --cflags SDL2 2>/dev/null)
SDL_LIBS   := $(shell pkg-config --libs sdl2 2>/dev/null || pkg-config --libs SDL2 2>/dev/null)
LUA_CFLAGS := $(shell pkg-config --cflags lua5.4 2>/dev/null || pkg-config --cflags lua 2>/dev/null || pkg-config --cflags lua5.3 2>/dev/null)
LUA_LIBS   := $(shell pkg-config --libs lua5.4 2>/dev/null || pkg-config --libs lua 2>/dev/null || pkg-config --libs lua5.3 2>/dev/null)

CFLAGS = -Wall -Wextra -O2 -fPIC $(SDL_CFLAGS) $(LUA_CFLAGS)
LIBS = $(SDL_LIBS) $(LUA_LIBS) -lm
TARGET = string_synth.so
SRC = orchintent.c

all: $(TARGET)

$(TARGET): $(SRC)
	$(CC) $(CFLAGS) -shared $(SRC) -o $(TARGET) $(LIBS)

clean:
	rm -f $(TARGET)

.PHONY: all clean
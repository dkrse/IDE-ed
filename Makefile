CC      = gcc
CFLAGS  = -std=gnu11 -Wall -Wextra -O2 $(shell pkg-config --cflags gtk4 vte-2.91-gtk4)
LDFLAGS = $(shell pkg-config --libs gtk4 vte-2.91-gtk4)

SRC = src/ed.c
BIN = ed

all: $(BIN)

$(BIN): $(SRC)
	$(CC) $(CFLAGS) -o $@ $< $(LDFLAGS)

debug: CFLAGS = -std=gnu11 -Wall -Wextra -O0 -g $(shell pkg-config --cflags gtk4 vte-2.91-gtk4)
debug: $(BIN)

clean:
	rm -f $(BIN)

.PHONY: all debug clean

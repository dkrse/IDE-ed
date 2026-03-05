CC      = gcc
CFLAGS  = -std=gnu11 -Wall -Wextra -O2 $(shell pkg-config --cflags gtk4 vte-2.91-gtk4 gtksourceview-5)
LDFLAGS = $(shell pkg-config --libs gtk4 vte-2.91-gtk4 gtksourceview-5) -ldl

BUILDDIR = build
SRC = src/ui.c src/ssh.c src/editor.c src/file_browser.c src/terminal.c src/indenter.c src/markdown.c
OBJ = $(SRC:src/%.c=$(BUILDDIR)/%.o)
BIN = $(BUILDDIR)/ed

all: $(BIN)

$(BIN): $(OBJ)
	$(CC) -o $@ $(OBJ) $(LDFLAGS)

$(BUILDDIR)/%.o: src/%.c src/ed.h | $(BUILDDIR)
	$(CC) $(CFLAGS) -c -o $@ $<

$(BUILDDIR):
	mkdir -p $(BUILDDIR)

debug: CFLAGS = -std=gnu11 -Wall -Wextra -O0 -g $(shell pkg-config --cflags gtk4 vte-2.91-gtk4 gtksourceview-5)
debug: $(BIN)

clean:
	rm -rf $(BUILDDIR)

.PHONY: all debug clean

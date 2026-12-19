CC ?= cc
CFLAGS ?= -O2
WARN := -std=c11 -Wall -Wextra -Wpedantic

PKGS := gtk4 vte-2.91-gtk4
PKG_CFLAGS := $(shell pkg-config --cflags $(PKGS))
PKG_LIBS := $(shell pkg-config --libs $(PKGS))

.PHONY: all clean test

all: swiftpkg

swiftpkg: src/main.c src/catalog.c src/catalog.h
	$(CC) $(CFLAGS) $(WARN) $(PKG_CFLAGS) src/main.c src/catalog.c -o $@ $(PKG_LIBS)

test: tests/catalog-test
	./tests/catalog-test

tests/catalog-test: tests/catalog-test.c src/catalog.c src/catalog.h
	$(CC) $(CFLAGS) $(WARN) -Isrc tests/catalog-test.c src/catalog.c -o $@

clean:
	rm -f swiftpkg tests/catalog-test
# Makefile - folder-size-tagger (MinGW-w64 gcc + windres)
SHELL      = cmd.exe
CC        = gcc
WINDRES   = windres
CFLAGS    = -municode -mwindows -O2 -Wall -Wextra -static
LIBS      = -lole32 -lshell32 -lcomctl32 -luser32 -lgdi32
CORE      = src/path.c src/format.c src/scan.c src/rename.c src/journal.c src/config.c src/item.c
GUI       = src/main.c src/gui.c src/views.c src/actions.c src/worker.c src/cli.c
HEADERS   = $(wildcard src/*.h)
TESTFLAGS = -municode -O2 -Wall -Wextra -static -Wl,--stack,16777216

all: build/folder-size-tagger.exe

build/folder-size-tagger.exe: $(GUI) $(CORE) $(HEADERS) build/app_res.o | build
	$(CC) $(CFLAGS) -o $@ $(GUI) $(CORE) build/app_res.o $(LIBS)

build/app_res.o: res/app.rc res/app.ico res/manifest.xml | build
	$(WINDRES) res/app.rc -I res -O coff -o $@

build:
	if not exist build mkdir build

test: build/test_core.exe
	build\test_core.exe

build/test_core.exe: tests/test_core.c $(CORE) $(HEADERS) | build
	$(CC) $(TESTFLAGS) -o $@ tests\test_core.c $(CORE) -lshell32 -lole32

cli-test: build/folder-size-tagger.exe
	powershell -NoProfile -ExecutionPolicy Bypass -File tests\cli-test.ps1

clean:
	if exist build rmdir /s /q build

.PHONY: all test cli-test clean

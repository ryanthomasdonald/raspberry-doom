################################################################
#
# rdoom-sight: Raspberry DOOM's sight tables, built on a computer
# (sight.c says how). One program: the boot menu's game list and DOOM's
# map loading and table builder (DOOM built with VIDEO=none: no display,
# sound or libraries).
#
#   make                 for this computer (Linux or macOS; needs a C
#                        compiler: on a Mac, Apple's Command Line Tools,
#                        "xcode-select --install"; and zlib, which macOS
#                        and most Linux systems have)
#   make universal       macOS: one program for Apple Silicon and Intel
#                        Macs, macOS 12 and later
#   make windows         Windows (64-bit, 10 and later), cross-compiled
#                        with mingw-w64 (posix threads) and its zlib:
#                        build/windows/rdoom-sight.exe, one file
#
################################################################

ENGINE		:= ../../DOOM/linuxdoom-1.10
LOADER		:= ../../src/loader
CC		?= cc
CFLAGS		?= -O2
ARCHFLAGS	?=
O		?= build
W32		?=
EXE		?=
VERSION		?= $(shell git describe --tags --always --dirty 2>/dev/null || echo dev)

FRONT		:= sight.c $(LOADER)/mods.c $(LOADER)/addon.c $(LOADER)/wad.c \
		   $(LOADER)/tables.c
FRONTFLAGS	:= -std=gnu11 -Wall -Wno-unused -I$(LOADER) \
		   -DRDOOM_SIGHT_VERSION='"$(VERSION)"'
ifeq ($(W32),1)
FRONTFLAGS	+= -include ../../src/platform/w32compat.h -I../../src/platform/w32
endif

all: $(O)/rdoom-sight$(EXE)

# DOOM's objects (its own Makefile, its own flags), then one program
$(O)/rdoom-sight$(EXE): $(FRONT) FORCE
	$(MAKE) -C $(ENGINE) VIDEO=none W32=$(W32) O=$(abspath $(O))/engine CC="$(CC)" \
		CFLAGS="$(CFLAGS) $(ARCHFLAGS)" LDFLAGS="$(LDFLAGS)" $(abspath $(O))/engine/rdoom
	$(CC) $(CFLAGS) $(ARCHFLAGS) $(FRONTFLAGS) $(FRONT) \
		$$(ls $(O)/engine/*.o | grep -v '/i_main\.o$$') \
		-o $@ $(LDFLAGS) -lm -lpthread -lz

MACMIN		:= -mmacosx-version-min=12.0
universal:
	$(MAKE) O=$(O)/arm64 CC=clang ARCHFLAGS="-arch arm64 $(MACMIN)"
	$(MAKE) O=$(O)/x86_64 CC=clang ARCHFLAGS="-arch x86_64 $(MACMIN)"
	lipo -create -output $(O)/rdoom-sight $(O)/arm64/rdoom-sight \
		$(O)/x86_64/rdoom-sight

W64CC		?= x86_64-w64-mingw32-gcc-posix
windows:
	$(MAKE) O=$(O)/windows CC=$(W64CC) W32=1 EXE=.exe LDFLAGS=-static

clean:
	rm -rf $(O)

FORCE:
.PHONY: all universal windows clean FORCE

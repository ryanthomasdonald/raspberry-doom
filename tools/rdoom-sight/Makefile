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
#
################################################################

ENGINE		:= ../../DOOM/linuxdoom-1.10
LOADER		:= ../../src/loader
CC		?= cc
CFLAGS		?= -O2
ARCHFLAGS	?=
O		?= build
VERSION		?= $(shell git describe --tags --always --dirty 2>/dev/null || echo dev)

FRONT		:= sight.c $(LOADER)/mods.c $(LOADER)/addon.c $(LOADER)/wad.c \
		   $(LOADER)/tables.c
FRONTFLAGS	:= -std=gnu11 -Wall -Wno-unused -I$(LOADER) \
		   -DRDOOM_SIGHT_VERSION='"$(VERSION)"'

all: $(O)/rdoom-sight

# DOOM's objects (its own Makefile, its own flags), then one program
$(O)/rdoom-sight: $(FRONT) FORCE
	$(MAKE) -C $(ENGINE) VIDEO=none O=$(abspath $(O))/engine CC="$(CC)" \
		CFLAGS="$(CFLAGS) $(ARCHFLAGS)" $(abspath $(O))/engine/rdoom
	$(CC) $(CFLAGS) $(ARCHFLAGS) $(FRONTFLAGS) $(FRONT) \
		$$(ls $(O)/engine/*.o | grep -v '/i_main\.o$$') \
		-o $@ -lm -lpthread -lz

MACMIN		:= -mmacosx-version-min=12.0
universal:
	$(MAKE) O=$(O)/arm64 CC=clang ARCHFLAGS="-arch arm64 $(MACMIN)"
	$(MAKE) O=$(O)/x86_64 CC=clang ARCHFLAGS="-arch x86_64 $(MACMIN)"
	lipo -create -output $(O)/rdoom-sight $(O)/arm64/rdoom-sight \
		$(O)/x86_64/rdoom-sight

clean:
	rm -rf $(O)

FORCE:
.PHONY: all universal clean FORCE

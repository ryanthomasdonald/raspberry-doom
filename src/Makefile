# Raspberry DOOM - platform layer, tools and host tests.
#
# Cross-compiled by Buildroot (CC/CFLAGS/PKG_CONFIG come from the package
# recipe), or natively on a Linux PC for quick checks:
#
#   make          build rdoom-display-test (needs libdrm headers)
#   make test     build and run the unit tests (no hardware needed)
#   make musrender  host tool: render a WAD music lump to WAV

CC         ?= cc
PKG_CONFIG ?= pkg-config
CFLAGS     ?= -O2
override CFLAGS += -std=gnu11 -Wall -Wextra
DRM_CFLAGS := $(shell $(PKG_CONFIG) --cflags libdrm)
DRM_LIBS   := $(shell $(PKG_CONFIG) --libs libdrm)

PLATFORM_SRCS := platform/scale.c platform/video_drm.c platform/input_evdev.c

all: rdoom-display-test

rdoom-display-test: display-test/main.c $(PLATFORM_SRCS) platform/*.h
	$(CC) $(CFLAGS) $(DRM_CFLAGS) $(LDFLAGS) -o $@ display-test/main.c \
		$(PLATFORM_SRCS) $(DRM_LIBS)

tests/test_scale: tests/test_scale.c platform/scale.c platform/scale.h
	$(CC) $(CFLAGS) -o $@ tests/test_scale.c platform/scale.c

tests/test_mixer: tests/test_mixer.c platform/mixer.c platform/audio.h
	$(CC) $(CFLAGS) -o $@ tests/test_mixer.c platform/mixer.c -lpthread

tests/test_mus: tests/test_mus.c platform/mus.c platform/mus.h
	$(CC) $(CFLAGS) -Iplatform -o $@ tests/test_mus.c platform/mus.c

# Render a music lump to WAV with the game's music code (host tool)
FLUID_CFLAGS = $(shell $(PKG_CONFIG) --cflags fluidsynth)
FLUID_LIBS   = $(shell $(PKG_CONFIG) --libs fluidsynth)
musrender: tools/musrender.c platform/music.c platform/mus.c platform/mixer.c platform/*.h
	$(CC) $(CFLAGS) -Iplatform $(FLUID_CFLAGS) -o $@ tools/musrender.c \
		platform/music.c platform/mus.c platform/mixer.c $(FLUID_LIBS) -lm -lpthread

# display-test against the fake PPM "panel" instead of DRM
tests/display-test-ppm: display-test/main.c platform/scale.c platform/video_ppm.c platform/input_evdev.c platform/*.h
	$(CC) $(CFLAGS) -o $@ display-test/main.c platform/scale.c \
		platform/video_ppm.c platform/input_evdev.c

test: tests/test_scale tests/test_mixer tests/test_mus tests/display-test-ppm
	mkdir -p tests/out
	./tests/test_scale
	./tests/test_mixer
	./tests/test_mus ../WADs/doom1.wad
	RDOOM_FAKE_OUT=tests/out/display-test-portrait.ppm ./tests/display-test-ppm

install: rdoom-display-test
	install -D -m 0755 rdoom-display-test $(DESTDIR)/usr/bin/rdoom-display-test

clean:
	rm -rf rdoom-display-test musrender tests/test_scale tests/test_mixer tests/test_mus tests/display-test-ppm tests/out

.PHONY: all test install clean

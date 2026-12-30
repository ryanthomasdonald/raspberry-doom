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

PLATFORM_SRCS := platform/scale.c platform/video_drm.c platform/present_queue.c platform/input_evdev.c platform/motion.c

LOADER_SRCS := loader/loader.c loader/art.c loader/strip.c loader/wad.c loader/settings.c loader/addon.c loader/mods.c \
               loader/bindings.c loader/tables.c loader/lan.c loader/lobby.c platform/scale.c platform/present_queue.c platform/input_evdev.c platform/motion.c platform/mixer.c platform/doomkeys.c
ALSA_CFLAGS := $(shell $(PKG_CONFIG) --cflags alsa)
ALSA_LIBS   := $(shell $(PKG_CONFIG) --libs alsa)

all: rdoom-display-test rdoom-loader rdoom-datapart

# The card's data partition, added on its first boot (platform/datapart.h)
rdoom-datapart: tools/rdoom-datapart.c platform/datapart.c platform/datapart.h
	$(CC) $(CFLAGS) $(LDFLAGS) -o $@ tools/rdoom-datapart.c platform/datapart.c

tests/test_datapart: tests/test_datapart.c platform/datapart.c platform/datapart.h
	$(CC) $(CFLAGS) -o $@ tests/test_datapart.c platform/datapart.c

# The boot menu (DRM/KMS + ALSA, like the game)
rdoom-loader: $(LOADER_SRCS) platform/video_drm.c platform/audio_alsa.c loader/*.h platform/*.h
	$(CC) $(CFLAGS) -Iplatform $(DRM_CFLAGS) $(ALSA_CFLAGS) $(LDFLAGS) -o $@ \
		$(LOADER_SRCS) platform/video_drm.c platform/audio_alsa.c \
		$(DRM_LIBS) $(ALSA_LIBS) -lm -lpthread

# Host build: fake PPM panel, audio recorded to WAV, scripted keys
tests/loader-ppm: $(LOADER_SRCS) platform/video_ppm.c platform/audio_wav.c loader/*.h platform/*.h
	$(CC) $(CFLAGS) -Iplatform -o $@ $(LOADER_SRCS) platform/video_ppm.c \
		platform/audio_wav.c -lm -lpthread

rdoom-display-test: display-test/main.c $(PLATFORM_SRCS) platform/*.h
	$(CC) $(CFLAGS) $(DRM_CFLAGS) $(LDFLAGS) -o $@ display-test/main.c \
		$(PLATFORM_SRCS) $(DRM_LIBS) -lm -lpthread

tests/test_scale: tests/test_scale.c platform/scale.c platform/scale.h
	$(CC) $(CFLAGS) -o $@ tests/test_scale.c platform/scale.c -lm -lpthread

# video_drm.c against a pretend display (fakedrm.c instead of libdrm)
tests/test_chip: tests/test_chip.c tests/fakedrm.c $(PLATFORM_SRCS) platform/*.h
	$(CC) $(CFLAGS) $(DRM_CFLAGS) -o $@ tests/test_chip.c tests/fakedrm.c platform/video_drm.c \
		platform/scale.c platform/present_queue.c -lm -lpthread

tests/test_pq: tests/test_pq.c platform/present_queue.c platform/present_queue.h
	$(CC) $(CFLAGS) -Iplatform -o $@ tests/test_pq.c platform/present_queue.c -lpthread

tests/test_mixer: tests/test_mixer.c platform/mixer.c platform/audio.h
	$(CC) $(CFLAGS) -o $@ tests/test_mixer.c platform/mixer.c -lpthread

tests/test_stats: tests/test_stats.c platform/stats.c platform/stats.h
	$(CC) $(CFLAGS) -o $@ tests/test_stats.c platform/stats.c -lpthread

tests/test_strip: tests/test_strip.c loader/strip.c loader/*.h
	$(CC) $(CFLAGS) -o $@ tests/test_strip.c loader/strip.c

tests/test_motion: tests/test_motion.c platform/motion.c platform/motion.h
	$(CC) $(CFLAGS) -o $@ tests/test_motion.c platform/motion.c -lm

tests/test_input: tests/test_input.c platform/input_evdev.c platform/input.h platform/motion.c platform/motion.h
	$(CC) $(CFLAGS) -o $@ tests/test_input.c platform/motion.c -lm

tests/test_modepick: tests/test_modepick.c platform/modepick.h
	$(CC) $(CFLAGS) -o $@ tests/test_modepick.c

tests/test_cardpick: tests/test_cardpick.c platform/cardpick.h
	$(CC) $(CFLAGS) -o $@ tests/test_cardpick.c

tests/test_addon: tests/test_addon.c loader/addon.c loader/wad.c loader/*.h
	$(CC) $(CFLAGS) -o $@ tests/test_addon.c loader/addon.c loader/wad.c

tests/test_mods: tests/test_mods.c loader/mods.c loader/wad.c loader/*.h
	$(CC) $(CFLAGS) -o $@ tests/test_mods.c loader/mods.c loader/wad.c

tests/test_art: tests/test_art.c loader/art.c loader/wad.c loader/*.h
	$(CC) $(CFLAGS) -o $@ tests/test_art.c loader/art.c loader/wad.c

tests/test_mus: tests/test_mus.c platform/mus.c platform/mus.h
	$(CC) $(CFLAGS) -Iplatform -o $@ tests/test_mus.c platform/mus.c

# Render a music lump to WAV with the game's music code (host tool)
FLUID_CFLAGS = $(shell $(PKG_CONFIG) --cflags fluidsynth)
FLUID_LIBS   = $(shell $(PKG_CONFIG) --libs fluidsynth)
ifeq ($(shell $(PKG_CONFIG) --exists opusfile && echo yes),yes)
FLUID_CFLAGS += -DRDOOM_OPUS $(shell $(PKG_CONFIG) --cflags opusfile)
FLUID_LIBS   += $(shell $(PKG_CONFIG) --libs opusfile)
endif
musrender: tools/musrender.c platform/music.c platform/stream.c platform/mus.c platform/mixer.c platform/*.h
	$(CC) $(CFLAGS) -Iplatform $(FLUID_CFLAGS) -o $@ tools/musrender.c \
		platform/music.c platform/stream.c platform/mus.c platform/mixer.c $(FLUID_LIBS) -lm -lpthread

# display-test against the fake PPM "panel" instead of DRM
tests/display-test-ppm: display-test/main.c platform/scale.c platform/video_ppm.c platform/present_queue.c platform/input_evdev.c platform/motion.c platform/*.h
	$(CC) $(CFLAGS) -o $@ display-test/main.c platform/scale.c \
		platform/video_ppm.c platform/present_queue.c platform/input_evdev.c platform/motion.c -lm -lpthread

test: tests/test_datapart tests/test_scale tests/test_chip tests/test_pq tests/test_mixer tests/test_mus tests/test_art tests/test_addon tests/test_mods tests/test_modepick tests/test_cardpick tests/test_strip tests/test_stats tests/test_motion tests/test_input tests/display-test-ppm
	mkdir -p tests/out
	./tests/test_datapart
	./tests/test_scale
	./tests/test_chip
	./tests/test_pq
	./tests/test_mixer
	./tests/test_mus ../WADs/doom1.wad
	./tests/test_art ../WADs/doom1.wad
	./tests/test_addon
	./tests/test_mods
	./tests/test_modepick
	./tests/test_cardpick
	./tests/test_strip
	./tests/test_stats
	./tests/test_motion
	./tests/test_input
	RDOOM_FAKE_OUT=tests/out/display-test-portrait.ppm ./tests/display-test-ppm

install: rdoom-display-test rdoom-loader rdoom-datapart
	install -D -m 0755 rdoom-display-test $(DESTDIR)/usr/bin/rdoom-display-test
	install -D -m 0755 rdoom-loader $(DESTDIR)/usr/bin/rdoom-loader
	install -D -m 0755 rdoom-datapart $(DESTDIR)/usr/sbin/rdoom-datapart

clean:
	rm -rf rdoom-display-test rdoom-loader rdoom-datapart tests/test_datapart tests/loader-ppm musrender tests/test_scale tests/test_chip tests/test_mixer tests/test_mus tests/test_art tests/test_addon tests/test_mods tests/test_modepick tests/test_cardpick tests/test_strip tests/test_stats tests/test_motion tests/test_input tests/display-test-ppm tests/out

.PHONY: all test install clean

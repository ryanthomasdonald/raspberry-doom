################################################################
#
# Raspberry DOOM build of linuxdoom-1.10.
#
# The X11 video/input (i_video.c) and OSS/sndserver sound (i_sound.c)
# backends are replaced by i_video_rdoom.c (keys: platform/doomkeys.c) and
# i_sound_rdoom.c on top of the shared platform layer in src/platform.
#
#   make                 DRM/KMS build (the real thing; needs libdrm,
#                        alsa-lib and fluidsynth)
#   make VIDEO=ppm       host build that renders to PPM files instead,
#                        for testing on a PC without a display
#   make VIDEO=none      no display, sound or music at all (no libraries
#                        needed): only builds sight tables (-buildreject),
#                        for rdoom-sight (tools/rdoom-sight; Linux, macOS)
#   ... W32=1            and for Windows, with mingw-w64 (rdoom-sight's
#                        "make windows": src/platform/w32compat.h)
#   make VIDEO=web       the browser build (Emscripten: emcc on the PATH):
#                        build-web/rdoom.mjs + rdoom.wasm, an ES module the
#                        page imports (web/ has a test page)
#
# Cross-compiling (Buildroot) only needs CC, CFLAGS, PKG_CONFIG and
# PLATFORM_DIR overridden.
#
################################################################

CC		?= gcc
PKG_CONFIG	?= pkg-config
PLATFORM_DIR	?= ../../src/platform
VIDEO		?= drm
# Sound output: alsa (device, alsa-lib) or wav (host: records to a file)
ifeq ($(VIDEO),drm)
AUDIO		?= alsa
else ifeq ($(VIDEO),none)
AUDIO		:= none
else ifeq ($(VIDEO),web)
AUDIO		:= web
CC		:= emcc
else
AUDIO		?= wav
endif
O		?= build-$(VIDEO)

CFLAGS		?= -O2 -g
# -fsigned-char: DOOM relies on signed char (ticcmd_t movement) and char
#                is unsigned on ARM.
# -fno-strict-aliasing: 1993 code type-puns freely.
# -fcommon: several globals are defined in more than one file.
# -fwrapv: the game logic relies on signed integer wraparound (angles,
#          random spreads); make it defined so the optimiser keeps it.
# -std=gnu11: C23 (GCC 15 default) makes true/false keywords, which
#             clashes with doomtype.h.
override CFLAGS	+= -std=gnu11 -fsigned-char -fno-strict-aliasing -fcommon -fwrapv \
		   -DNORMALUNIX -DLINUX -I$(PLATFORM_DIR) \
		   -Wall -Wno-unused -Wno-parentheses -Wno-pointer-sign \
		   -Wno-missing-braces -Wno-misleading-indentation \
		   -Werror=implicit-function-declaration \
		   -Werror=int-conversion -Werror=pointer-to-int-cast \
		   -Werror=int-to-pointer-cast
# Track header dependencies: without this, changing a struct in a header
# leaves stale objects with the old layout (and silently desyncs demos).
override CFLAGS	+= -MMD -MP
LIBS		:= -lm -lpthread -lz
# Keyboard and mouse: evdev, or the page's events in the browser
INPUT		:= evdev
MUSIC		:= music
ifeq ($(VIDEO),web)
INPUT		:= web
# Music: the Pi's music.c on FluidSynth built for the browser
# (FLUIDSYNTH_WEB=<prefix with include/ and lib/libfluidsynth.a>: see
# web/build-fluidsynth.sh); without it, none (music_web.c)
FLUIDSYNTH_WEB	?=
ifeq ($(FLUIDSYNTH_WEB),)
MUSIC		:= music_web
else
MUSIC		:= music
endif
override CFLAGS	:= $(filter-out -O2 -g,$(CFLAGS)) -O3
# zlib (ZDoom's compressed nodes): Emscripten's own, downloaded on first
# use; or, with ZLIB_SRC=<zlib's source folder>, its inflate files built
# here (where the download isn't reachable)
ZLIB_SRC	?=
# The Linux key codes (KEY_*) the page's keys are turned into: the build
# machine's own kernel header, as on the Pi (Emscripten has none)
override CFLAGS	+= -I$(O)/inc
WEB_HEADERS	:= $(O)/inc/linux/input-event-codes.h
ifeq ($(ZLIB_SRC),)
ZLIB		:= -sUSE_ZLIB=1
override CFLAGS	+= $(ZLIB)
else
ZLIB		:=
override CFLAGS	+= -I$(ZLIB_SRC)
ZLIB_OBJS	:= $(addprefix $(O)/zlib_,adler32.o crc32.o inffast.o inflate.o inftrees.o zutil.o)
endif
# Saves and settings kept in the browser (IndexedDB)
WEB_JS		:= ../../web/rdoom-web.js
# No threads (SharedArrayBuffer needs headers a plain host can't give):
# pthread_create fails, and the scaler and the sight-table builder do
# without. The page starts main itself once the WAD is in the file system.
LIBS		:= -lm $(ZLIB) -sMODULARIZE=1 -sEXPORT_ES6=1 \
		   -sEXPORT_NAME=createRdoom -sENVIRONMENT=web \
		   -sALLOW_MEMORY_GROWTH=1 -sINITIAL_MEMORY=128MB \
		   -sINVOKE_RUN=0 -sEXIT_RUNTIME=0 -sFORCE_FILESYSTEM=1 \
		   -sEXPORTED_RUNTIME_METHODS=FS,ENV,callMain \
		   -sSTACK_SIZE=1MB --post-js $(WEB_JS)
ifneq ($(FLUIDSYNTH_WEB),)
override CFLAGS	+= -I$(FLUIDSYNTH_WEB)/include
LIBS		+= $(FLUIDSYNTH_WEB)/lib/libfluidsynth.a
endif
endif
# Windows (VIDEO=none only): POSIX calls it lacks, from w32compat
W32		?=
ifeq ($(W32),1)
override CFLAGS	+= -include $(PLATFORM_DIR)/w32compat.h -I$(PLATFORM_DIR)/w32
endif
ifeq ($(AUDIO),alsa)
override CFLAGS	+= $(shell $(PKG_CONFIG) --cflags alsa)
LIBS		+= $(shell $(PKG_CONFIG) --libs alsa)
endif

# Music: FluidSynth renders the MUS scores with a General MIDI soundfont
ifeq ($(filter none web,$(VIDEO)),)
override CFLAGS	+= $(shell $(PKG_CONFIG) --cflags fluidsynth)
LIBS		+= $(shell $(PKG_CONFIG) --libs fluidsynth)
# Ogg Opus music (v1.9.0), when libopusfile is there (always on the Pi)
ifeq ($(shell $(PKG_CONFIG) --exists opusfile && echo yes),yes)
override CFLAGS	+= -DRDOOM_OPUS $(shell $(PKG_CONFIG) --cflags opusfile)
LIBS		+= $(shell $(PKG_CONFIG) --libs opusfile)
endif
endif

ifeq ($(VIDEO),drm)
override CFLAGS	+= $(shell $(PKG_CONFIG) --cflags libdrm)
LIBS		+= $(shell $(PKG_CONFIG) --libs libdrm)
endif

OBJS =					\
		$(O)/doomdef.o		\
		$(O)/doomstat.o		\
		$(O)/m_inflate.o	\
		$(O)/p_boom.o		\
		$(O)/p_secnode.o	\
		$(O)/p_musinfo.o	\
		$(O)/p_mbf.o	\
		$(O)/p_nanobsp.o	\
		$(O)/p_reject.o	\
		$(O)/p_genlin.o		\
		$(O)/dstrings.o		\
		$(O)/i_system.o		\
		$(O)/i_net.o		\
		$(O)/d_lan.o		\
		$(O)/tables.o		\
		$(O)/f_finale.o		\
		$(O)/f_wipe.o 		\
		$(O)/d_main.o		\
		$(O)/deh.o		\
		$(O)/umapinfo.o	\
		$(O)/d_net.o		\
		$(O)/d_items.o		\
		$(O)/g_game.o		\
		$(O)/m_menu.o		\
		$(O)/m_misc.o		\
		$(O)/m_argv.o  		\
		$(O)/m_bbox.o		\
		$(O)/m_fixed.o		\
		$(O)/m_swap.o		\
		$(O)/m_cheat.o		\
		$(O)/m_random.o		\
		$(O)/am_map.o		\
		$(O)/p_ceilng.o		\
		$(O)/p_doors.o		\
		$(O)/p_enemy.o		\
		$(O)/p_floor.o		\
		$(O)/p_inter.o		\
		$(O)/p_lights.o		\
		$(O)/p_map.o		\
		$(O)/p_maputl.o		\
		$(O)/p_plats.o		\
		$(O)/p_pspr.o		\
		$(O)/p_setup.o		\
		$(O)/p_sight.o		\
		$(O)/p_spec.o		\
		$(O)/p_switch.o		\
		$(O)/p_mobj.o		\
		$(O)/p_telept.o		\
		$(O)/p_tick.o		\
		$(O)/p_saveg.o		\
		$(O)/p_user.o		\
		$(O)/r_bsp.o		\
		$(O)/r_data.o		\
		$(O)/r_draw.o		\
		$(O)/r_main.o		\
		$(O)/r_plane.o		\
		$(O)/r_segs.o		\
		$(O)/r_sky.o		\
		$(O)/r_things.o		\
		$(O)/r_interp.o		\
		$(O)/w_wad.o		\
		$(O)/wi_stuff.o		\
		$(O)/v_video.o		\
		$(O)/st_lib.o		\
		$(O)/st_stuff.o		\
		$(O)/hu_stuff.o		\
		$(O)/hu_lib.o		\
		$(O)/s_sound.o		\
		$(O)/z_zone.o		\
		$(O)/info.o		\
		$(O)/sounds.o		\
		$(O)/i_main.o

ifeq ($(VIDEO),none)
OBJS +=		$(O)/i_null.o
ifeq ($(W32),1)
OBJS +=		$(O)/platform_w32compat.o
endif
else
OBJS +=					\
		$(O)/i_sound_rdoom.o	\
		$(O)/i_video_rdoom.o	\
		$(O)/platform_scale.o	\
		$(O)/platform_video.o	\
		$(O)/platform_pq.o	\
		$(O)/platform_input.o	\
		$(O)/platform_motion.o	\
		$(O)/platform_mixer.o	\
		$(O)/platform_audio.o	\
		$(O)/platform_mus.o	\
		$(O)/platform_music.o	\
		$(O)/platform_stream.o	\
		$(O)/platform_stats.o	\
		$(O)/platform_doomkeys.o
endif

ifeq ($(VIDEO),web)
all: $(O)/rdoom.mjs

$(O)/rdoom.mjs: $(OBJS) $(ZLIB_OBJS) $(WEB_JS)
	$(CC) $(CFLAGS) $(LDFLAGS) $(OBJS) $(ZLIB_OBJS) -o $@ $(LIBS)

$(O)/inc/linux/input-event-codes.h: /usr/include/linux/input-event-codes.h
	mkdir -p $(dir $@)
	cp $< $@

$(O)/platform_doomkeys.o $(O)/platform_input.o: $(WEB_HEADERS)

$(O)/zlib_%.o: $(ZLIB_SRC)/%.c | $(O)
	$(CC) -O3 -I$(ZLIB_SRC) -c $< -o $@
else
all: $(O)/rdoom

$(O)/rdoom: $(OBJS)
	$(CC) $(CFLAGS) $(LDFLAGS) $(OBJS) -o $@ $(LIBS)
endif

$(O)/%.o: %.c | $(O)
	$(CC) $(CFLAGS) -c $< -o $@

$(O)/platform_scale.o: $(PLATFORM_DIR)/scale.c | $(O)
	$(CC) $(CFLAGS) -c $< -o $@
$(O)/platform_video.o: $(PLATFORM_DIR)/video_$(VIDEO).c | $(O)
	$(CC) $(CFLAGS) -c $< -o $@
$(O)/platform_pq.o: $(PLATFORM_DIR)/present_queue.c | $(O)
	$(CC) $(CFLAGS) -c $< -o $@
$(O)/platform_input.o: $(PLATFORM_DIR)/input_$(INPUT).c | $(O)
	$(CC) $(CFLAGS) -c $< -o $@
$(O)/platform_motion.o: $(PLATFORM_DIR)/motion.c | $(O)
	$(CC) $(CFLAGS) -c $< -o $@
$(O)/platform_mixer.o: $(PLATFORM_DIR)/mixer.c | $(O)
	$(CC) $(CFLAGS) -c $< -o $@
$(O)/platform_audio.o: $(PLATFORM_DIR)/audio_$(AUDIO).c | $(O)
	$(CC) $(CFLAGS) -c $< -o $@
$(O)/platform_mus.o: $(PLATFORM_DIR)/mus.c | $(O)
	$(CC) $(CFLAGS) -c $< -o $@
$(O)/platform_music.o: $(PLATFORM_DIR)/$(MUSIC).c | $(O)
	$(CC) $(CFLAGS) -c $< -o $@
$(O)/platform_stream.o: $(PLATFORM_DIR)/stream.c | $(O)
	$(CC) $(CFLAGS) -c $< -o $@
$(O)/platform_stats.o: $(PLATFORM_DIR)/stats.c | $(O)
	$(CC) $(CFLAGS) -c $< -o $@
$(O)/platform_doomkeys.o: $(PLATFORM_DIR)/doomkeys.c | $(O)
	$(CC) $(CFLAGS) -c $< -o $@
$(O)/platform_w32compat.o: $(PLATFORM_DIR)/w32compat.c | $(O)
	$(CC) $(CFLAGS) -c $< -o $@

$(O):
	mkdir -p $@

-include $(OBJS:.o=.d)

install: $(O)/rdoom
	install -D -m 0755 $(O)/rdoom $(DESTDIR)/usr/games/rdoom

clean:
	rm -rf build-* linux

.PHONY: all install clean

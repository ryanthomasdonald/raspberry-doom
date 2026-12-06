/*
 * music.h - DOOM music through FluidSynth and a General MIDI soundfont.
 *
 * The synthesiser has no audio driver of its own: it is rendered on the
 * audio thread as a source of the sound effect mixer (audio.h), so music
 * and effects share one output stream and one clock. MUS lumps are
 * sequenced by mus.c at 140 ticks per second (exactly 315 output samples
 * per tick at 44100 Hz); standard MIDI lumps (some PWADs) go through
 * FluidSynth's own MIDI file player.
 *
 * Settings (environment, normally from rdoom.env):
 *   RDOOM_MUSIC=0           no music
 *   RDOOM_SOUNDFONT=file    a soundfont in RDOOM_SOUNDFONT_DIR, or a path
 *   RDOOM_SOUNDFONT_DIR     where to look (default /boot/SoundFonts)
 *   RDOOM_MUSIC_GAIN=dB     music level relative to the default (e.g. -3)
 *   RDOOM_MUSIC_REVERB=0    no reverb/chorus (saves CPU)
 *   RDOOM_MUSIC_REVERB_LEVEL=50  reverb amount, percent (default 50)
 * Without RDOOM_SOUNDFONT the first .sf2 in the folder (alphabetical) other
 * than the bundled TimGM6mb.sf2 is used, falling back to TimGM6mb.sf2.
 */
#ifndef RDOOM_MUSIC_H
#define RDOOM_MUSIC_H

#include <stddef.h>

/* Load the soundfont and attach to the mixer (call after ra_init()).
 * Returns 0, or -1 if music is unavailable (the game carries on). */
int  rm_init(void);
void rm_shutdown(void);

/* Start a song (MUS or MIDI lump; the data must stay valid while it
 * plays), replacing any current one. Returns 0, or -1 if unplayable. */
int  rm_play(const void *data, size_t len, int looping);
void rm_stop(void);
void rm_pause(int paused);
/* 0..127, from the game's music volume slider */
void rm_set_volume(int volume);
/* Is a song playing (started, not stopped, not finished)? */
int  rm_playing(void);
/* The synth's load so far (stats): CPU seconds spent rendering, and
 * seconds of audio rendered. Their ratio is the share of one core. */
void rm_load(double *cpu_seconds, double *audio_seconds);

#endif

/*
 * music_web.c - the browser's music (Emscripten): music.h.
 *
 * First milestone: none. Next: OPL (the WAD's GENMIDI) and soundfonts
 * through a small SF2 player in place of FluidSynth, and MP3/OGG through
 * stream.c as on the Pi.
 */
#include "music.h"

int  rm_init(void) { return -1; }
void rm_shutdown(void) {}
int  rm_play(const void *data, size_t len, int looping)
{
    (void)data; (void)len; (void)looping;
    return -1;
}
void rm_stop(void) {}
void rm_pause(int paused) { (void)paused; }
void rm_set_volume(int volume) { (void)volume; }
int  rm_playing(void) { return 0; }
void rm_load(double *cpu_seconds, double *audio_seconds)
{
    *cpu_seconds = 0;
    *audio_seconds = 0;
}

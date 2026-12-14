/*
 * stream.h - recorded music (MP3, Ogg Vorbis, Ogg Opus) as a song lump.
 *
 * Some add-ons replace DOOM's MUS/MIDI music with recordings: SIGIL II's
 * MP3 edition (Buckethead's soundtrack) has an MP3 file in each D_ lump.
 * Such a lump is decoded as it plays (minimp3, stb_vorbis: third_party/;
 * Opus, v1.9.0, with libopusfile when the build has it: RDOOM_OPUS),
 * resampled to the mixer's rate with cubic interpolation, and looped
 * without a gap. music.c mixes it in where FluidSynth's output would go.
 */
#ifndef RDOOM_STREAM_H
#define RDOOM_STREAM_H

#include <stddef.h>

enum { RS_NONE = 0, RS_MP3 = 1, RS_OGG = 2, RS_OPUS = 3 };

/* What a song lump holds: RS_MP3 (an ID3 tag or an MPEG audio frame
 * header), RS_OGG ("OggS": Vorbis), RS_OPUS ("OggS" with an "OpusHead"),
 * or RS_NONE (MUS, MIDI, anything else). */
int rs_detect(const void *data, size_t len);

typedef struct rs_stream rs_stream;

/* Start decoding `data` (which must stay valid while it plays) at
 * `out_rate` frames a second. NULL if it can't be decoded. */
rs_stream *rs_open(const void *data, size_t len, int out_rate, int looping);
/* Decode the next `frames` frames into l[] and r[] (-1..1). Returns how
 * many were made: fewer than asked only at the end of a song that
 * doesn't loop. */
int  rs_read(rs_stream *s, float *l, float *r, int frames);
/* The source's own sample rate and channels (for messages). */
void rs_info(const rs_stream *s, int *rate, int *channels);
void rs_close(rs_stream *s);

#endif

/*
 * webm2ogg.h - TGE's music (Opus in WebM) as Ogg Opus, which Raspberry
 * DOOM plays (v1.9.0): the same Opus packets, only re-wrapped.
 */
#ifndef TGE_WEBM2OGG_H
#define TGE_WEBM2OGG_H

#include <stddef.h>
#include <stdint.h>

/* The WebM file's first Opus track as an Ogg Opus file (malloc'd, its
 * length in *out_len); NULL if it has none or can't be read. gain_q8 is
 * added to its header's output gain (dB in Q7.8: 256 = +1 dB). */
uint8_t *webm_to_ogg_opus(const uint8_t *data, size_t len, int gain_q8, size_t *out_len);

#endif

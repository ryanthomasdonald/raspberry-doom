/*
 * art.h - TGE's art in DOOM's terms: a palette of its own (with room for
 * DOOM's status bar, weapons and fonts), DOOM's graphics moved onto it,
 * and pictures as patches and flats.
 *
 * The palette: TGE's pictures and DOOM's graphics, counted in a histogram
 * and cut into 256 colours (median cut, TGE's art weighted most); then
 * each colour put at the index of DOOM's palette nearest to it, so DOOM's
 * code that names colours by index (the automap's reds, greens and greys)
 * still finds about the colours it means.
 */
#ifndef TGE_ART_H
#define TGE_ART_H

#include <stddef.h>
#include <stdint.h>

/* 1. Count colours: rgba pixels (alpha < 128 skipped), each `weight`
 * times. */
void art_count(const uint8_t *rgba, size_t npixels, int weight);
/* ...and an 8-bit picture in DOOM's palette (patch or flat bytes). */
void art_count_indexed(const uint8_t *px, size_t n, const uint8_t doompal[768], int weight);

/* 2. Make the palette (doompal: DOOM's first PLAYPAL palette). */
void art_build(const uint8_t doompal[768]);

/* The palette's index nearest to a colour. */
int  art_nearest(int r, int g, int b);

/* The lumps: PLAYPAL (14 palettes, 10752 bytes) and COLORMAP (34 maps,
 * 8704 bytes). */
void art_playpal(uint8_t out[14 * 768]);
void art_colormap(uint8_t out[34 * 256]);

/* DOOM's graphics, moved onto the palette: lut[i] for DOOM's index i. */
void art_remap_lut(const uint8_t doompal[768], uint8_t lut[256]);
/* A patch's pixels remapped in place (0, or -1 if it isn't a patch). */
int  art_remap_patch(uint8_t *lump, size_t len, const uint8_t lut[256]);

/* rgba (w x h), scaled by `scale` (nearest pixel) to the palette:
 * malloc'd w*scale x h*scale indices; *mask (if not NULL) gets 1 where
 * opaque. */
uint8_t *art_index(const uint8_t *rgba, int w, int h, int scale, uint8_t **mask);
/* ...or to any size W x H (nearest pixel) */
uint8_t *art_index_to(const uint8_t *rgba, int w, int h, int W, int H, uint8_t **mask);
/* An indexed picture as a patch (malloc'd, its length in *len); mask NULL:
 * all opaque. */
uint8_t *art_patch(const uint8_t *px, const uint8_t *mask, int w, int h,
                   int leftoff, int topoff, size_t *len);

#endif

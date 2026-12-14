/*
 * png.h - PNG images as 8-bit RGBA (TGE's art): every colour type, 8-bit
 * and lower depths, 16-bit (cut to 8), not interlaced. zlib does the
 * inflating.
 */
#ifndef TGE_PNG_H
#define TGE_PNG_H

#include <stddef.h>
#include <stdint.h>

typedef struct {
    int w, h;
    uint8_t *rgba;              /* w * h * 4, rows top to bottom */
} image;

/* 0, or -1 (not a PNG this reads; *img untouched) */
int  png_decode(const uint8_t *data, size_t len, image *img);
void image_free(image *img);

#endif

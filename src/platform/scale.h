/*
 * scale.h - pixel-perfect integer upscaler with 90-degree rotation support.
 *
 * Takes an 8-bit indexed source image (e.g. DOOM's 320x200 screen), looks
 * each pixel up in a 256-entry XRGB8888 palette, and writes it into a 32-bit
 * destination buffer using independent *integer* X and Y scale factors.
 * No filtering, no interpolation: every source pixel becomes an exact
 * sx-by-sy block of identical destination pixels.
 *
 * Rotation exists because panels such as the Raspberry Pi Touch Display 2
 * are natively portrait (1200x1920) while we want to play in landscape
 * (1920x1200). Rotating while scaling costs nothing extra: the same number
 * of destination pixels is written either way.
 */
#ifndef RDOOM_SCALE_H
#define RDOOM_SCALE_H

#include <stdint.h>
#include <stddef.h>

typedef enum {
    RS_ROTATE_0   = 0,
    RS_ROTATE_90  = 90,   /* image turned clockwise on the physical panel */
    RS_ROTATE_180 = 180,
    RS_ROTATE_270 = 270,  /* image turned counter-clockwise */
} rs_rotation;

typedef enum {
    /* Scale X and Y by 5n and 6n: 320x200 at a 6:5 pixel aspect, which is
     * how DOOM looked on a 4:3 CRT. Falls back to RS_FIT_SQUARE when the
     * display is too small for even n = 1. */
    RS_FIT_ASPECT_4_3 = 0,
    /* Same integer factor on both axes (square pixels, 16:10 image). */
    RS_FIT_SQUARE     = 1,
} rs_fit;

typedef struct {
    /* inputs */
    int src_w, src_h;          /* source image size, e.g. 320x200 */
    int phys_w, phys_h;        /* physical framebuffer size, e.g. 1200x1920 */
    rs_rotation rotation;

    /* outputs (filled in by rs_setup) */
    int log_w, log_h;          /* display size as the player sees it */
    int scale_x, scale_y;      /* integer factors in the player's frame */
    int off_x, off_y;          /* top-left of the image in the player's frame */

    /* internal lookup tables, phys_h and phys_w entries respectively.
     * A pixel is src[row_off[py] + col_off[px]]; -1 means border. */
    int32_t *row_off;
    int32_t *col_off;
    int span_x0, span_x1;      /* physical columns that hold the image */
    uint32_t *line;            /* one cached-RAM scanline (phys_w pixels) */
} rs_scaler;

/* Choose scale factors for `fit`, centre the image, build the lookup tables.
 * Returns 0 on success, -1 on bad arguments or allocation failure. */
int  rs_setup(rs_scaler *s, int src_w, int src_h, int phys_w, int phys_h,
              rs_rotation rot, rs_fit fit);
void rs_free(rs_scaler *s);

/* Fill the whole destination with one colour (used once per buffer so the
 * borders around the image never have to be redrawn). */
void rs_clear(const rs_scaler *s, uint32_t *dst, size_t dst_pitch_bytes,
              uint32_t color);

/* Draw `src` into `dst`. Only the image area is written. Output rows that
 * repeat (same source line) are built once in s->line and then memcpy'd,
 * so the cost is one palette lookup per *distinct* output row. */
void rs_blit(const rs_scaler *s, uint32_t *dst, size_t dst_pitch_bytes,
             const uint8_t *src, const uint32_t pal[256]);
/* Same for a true-colour source (XRGB8888 pixels, src_w * src_h). */
void rs_blit32(const rs_scaler *s, uint32_t *dst, size_t dst_pitch_bytes,
               const uint32_t *src);

#endif

/*
 * scale.c - see scale.h.
 *
 * The trick that makes every rotation share one inner loop:
 *
 *   rotation 0/180 : a physical row is a source row, a physical column
 *                    is a source column.
 *   rotation 90/270: a physical row is a source *column* and a physical
 *                    column is a source *row*.
 *
 * Either way a destination pixel is src[row_off[py] + col_off[px]], where
 * row_off and col_off are precomputed once. Rotating is therefore just a
 * different pair of tables.
 */
#include "scale.h"

#include <stdlib.h>
#include <string.h>

static void choose_scale(rs_scaler *s, rs_fit fit)
{
    if (fit == RS_FIT_ASPECT_4_3) {
        /* 4:3 output from a 16:10 source means a 6:5 pixel aspect ratio:
         * X grows by 5n and Y by 6n. 1920x1200 -> n = 1 -> 1600x1200. */
        int nx = s->log_w / (s->src_w * 5);
        int ny = s->log_h / (s->src_h * 6);
        int n = nx < ny ? nx : ny;
        if (n >= 1) {
            s->scale_x = 5 * n;
            s->scale_y = 6 * n;
            return;
        }
    }
    int kx = s->log_w / s->src_w;
    int ky = s->log_h / s->src_h;
    int k = kx < ky ? kx : ky;
    if (k < 1)
        k = 1; /* display smaller than the source; image gets cropped */
    s->scale_x = k;
    s->scale_y = k;
}

/* Map a logical (player's view) coordinate to a source index along one
 * axis, or -1 when it falls in the border. */
static int log_to_src(int l, int off, int scale, int src_len)
{
    if (l < off)
        return -1;
    int v = (l - off) / scale;
    return v < src_len ? v : -1;
}

int rs_setup(rs_scaler *s, int src_w, int src_h, int phys_w, int phys_h,
             rs_rotation rot, rs_fit fit)
{
    memset(s, 0, sizeof(*s));
    if (src_w <= 0 || src_h <= 0 || phys_w <= 0 || phys_h <= 0)
        return -1;
    if (rot != RS_ROTATE_0 && rot != RS_ROTATE_90 &&
        rot != RS_ROTATE_180 && rot != RS_ROTATE_270)
        return -1;

    s->src_w = src_w;
    s->src_h = src_h;
    s->phys_w = phys_w;
    s->phys_h = phys_h;
    s->rotation = rot;

    int sideways = (rot == RS_ROTATE_90 || rot == RS_ROTATE_270);
    s->log_w = sideways ? phys_h : phys_w;
    s->log_h = sideways ? phys_w : phys_h;

    choose_scale(s, fit);
    s->off_x = (s->log_w - src_w * s->scale_x) / 2;
    s->off_y = (s->log_h - src_h * s->scale_y) / 2;

    s->row_off = malloc(sizeof(int32_t) * (size_t)phys_h);
    s->col_off = malloc(sizeof(int32_t) * (size_t)phys_w);
    s->line = malloc(sizeof(uint32_t) * (size_t)phys_w);
    if (!s->row_off || !s->col_off || !s->line) {
        rs_free(s);
        return -1;
    }

    /* Physical -> logical, per rotation (lw/lh = logical size):
     *   0  : lx = px,          ly = py
     *   90 : lx = py,          ly = lh - 1 - px   (clockwise)
     *   180: lx = lw - 1 - px, ly = lh - 1 - py
     *   270: lx = lw - 1 - py, ly = px            (counter-clockwise)
     */
    for (int py = 0; py < phys_h; py++) {
        int v;
        switch (rot) {
        case RS_ROTATE_0:
            v = log_to_src(py, s->off_y, s->scale_y, src_h);
            s->row_off[py] = v < 0 ? -1 : v * src_w;
            break;
        case RS_ROTATE_180:
            v = log_to_src(s->log_h - 1 - py, s->off_y, s->scale_y, src_h);
            s->row_off[py] = v < 0 ? -1 : v * src_w;
            break;
        case RS_ROTATE_90:
            s->row_off[py] = log_to_src(py, s->off_x, s->scale_x, src_w);
            break;
        default: /* 270 */
            s->row_off[py] = log_to_src(s->log_w - 1 - py, s->off_x,
                                        s->scale_x, src_w);
            break;
        }
    }

    s->span_x0 = phys_w;
    s->span_x1 = 0;
    for (int px = 0; px < phys_w; px++) {
        int v;
        switch (rot) {
        case RS_ROTATE_0:
            v = log_to_src(px, s->off_x, s->scale_x, src_w);
            s->col_off[px] = v;
            break;
        case RS_ROTATE_180:
            v = log_to_src(s->log_w - 1 - px, s->off_x, s->scale_x, src_w);
            s->col_off[px] = v;
            break;
        case RS_ROTATE_90:
            v = log_to_src(s->log_h - 1 - px, s->off_y, s->scale_y, src_h);
            s->col_off[px] = v < 0 ? -1 : v * src_w;
            break;
        default: /* 270 */
            v = log_to_src(px, s->off_y, s->scale_y, src_h);
            s->col_off[px] = v < 0 ? -1 : v * src_w;
            break;
        }
        if (s->col_off[px] >= 0) {
            if (px < s->span_x0)
                s->span_x0 = px;
            s->span_x1 = px + 1;
        }
    }
    return 0;
}

void rs_free(rs_scaler *s)
{
    free(s->row_off);
    free(s->col_off);
    free(s->line);
    s->row_off = s->col_off = NULL;
    s->line = NULL;
}

void rs_clear(const rs_scaler *s, uint32_t *dst, size_t pitch, uint32_t color)
{
    for (int y = 0; y < s->phys_h; y++) {
        uint32_t *row = (uint32_t *)((uint8_t *)dst + (size_t)y * pitch);
        for (int x = 0; x < s->phys_w; x++)
            row[x] = color;
    }
}

void rs_blit32(const rs_scaler *s, uint32_t *dst, size_t pitch,
               const uint32_t *src)
{
    const int x0 = s->span_x0, x1 = s->span_x1;
    if (x1 <= x0)
        return;
    const size_t span_bytes = sizeof(uint32_t) * (size_t)(x1 - x0);
    int32_t built = -1;

    for (int py = 0; py < s->phys_h; py++) {
        int32_t ro = s->row_off[py];
        if (ro < 0)
            continue;
        if (ro != built) {
            const uint32_t *base = src + ro;
            uint32_t *out = s->line;
            for (int px = x0; px < x1; px++)
                out[px] = base[s->col_off[px]];
            built = ro;
        }
        uint32_t *row = (uint32_t *)((uint8_t *)dst + (size_t)py * pitch);
        memcpy(row + x0, s->line + x0, span_bytes);
    }
}

void rs_blit(const rs_scaler *s, uint32_t *dst, size_t pitch,
             const uint8_t *src, const uint32_t pal[256])
{
    const int x0 = s->span_x0, x1 = s->span_x1;
    if (x1 <= x0)
        return;
    const size_t span_bytes = sizeof(uint32_t) * (size_t)(x1 - x0);
    int32_t built = -1; /* row_off value currently held in s->line */

    for (int py = 0; py < s->phys_h; py++) {
        int32_t ro = s->row_off[py];
        if (ro < 0)
            continue;
        if (ro != built) {
            const uint8_t *base = src + ro;
            uint32_t *out = s->line;
            for (int px = x0; px < x1; px++)
                out[px] = pal[base[s->col_off[px]]];
            built = ro;
        }
        /* The destination is usually write-combined GPU memory: write it
         * strictly sequentially and never read it back. */
        uint32_t *row = (uint32_t *)((uint8_t *)dst + (size_t)py * pitch);
        memcpy(row + x0, s->line + x0, span_bytes);
    }
}

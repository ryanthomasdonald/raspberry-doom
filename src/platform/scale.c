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

#include <math.h>
#include <stdlib.h>
#include <string.h>

/* ------------------------------------------------- linear light (filtered) */

/* sRGB <-> linear light, 12 bits linear: blending in linear light keeps a
 * seam pixel as bright as the two pixels it mixes (in sRGB values a mix of
 * light and dark comes out too dark, and moving detail would pulse). */
static uint16_t s2l[256];
static uint8_t l2s[4096];

static void gamma_tables(void)
{
    if (l2s[4095])
        return;
    for (int i = 0; i < 256; i++) {
        double c = i / 255.0;
        double l = c <= 0.04045 ? c / 12.92 : pow((c + 0.055) / 1.055, 2.4);
        s2l[i] = (uint16_t)lround(l * 4095.0);
    }
    for (int i = 0; i < 4096; i++) {
        double l = i / 4095.0;
        double c = l <= 0.0031308 ? l * 12.92 : 1.055 * pow(l, 1 / 2.4) - 0.055;
        l2s[i] = (uint8_t)lround(c * 255.0);
    }
}

/* Per output column (or row) of an n_out-pixel image of n_src source
 * pixels: the source pixel under its left (top) edge, and the share of the
 * next source pixel in it, 0..256 (the area it covers). With n_out >=
 * n_src an output pixel spans at most one source boundary. */
static void axis_table(int n_out, int n_src, int32_t *src, uint16_t *w)
{
    double f = (double)n_out / n_src;
    for (int l = 0; l < n_out; l++) {
        double s0 = l / f, s1 = (l + 1) / f;
        int a = (int)floor(s0 + 1e-9);
        if (a > n_src - 1)
            a = n_src - 1;
        int b = a + 1;
        long wt = 0;
        if (b < n_src && s1 > b + 1e-9)
            wt = lround((s1 - b) / (s1 - s0) * 256.0);
        if (wt >= 256) {            /* (rounding) entirely the next pixel */
            a = b;
            wt = 0;
        }
        src[l] = a;
        w[l] = (uint16_t)(wt < 0 ? 0 : wt);
    }
}

/* The image size for `fit`; sets filtered when the factors aren't whole
 * numbers. */
static void choose_scale(rs_scaler *s, rs_fit fit)
{
    if (fit == RS_FIT_ASPECT_4_3) {
        /* 4:3 from a 16:10 source means a 6:5 pixel aspect ratio. The
         * image fills the height: h x h*4/3 (1080 -> 1440x1080), or the
         * width on screens narrower than 4:3 (5:4: 1280x960). */
        int h = s->log_h, w = (int)lround(h * 4.0 / 3.0);
        if (w > s->log_w) {
            w = s->log_w;
            h = (int)lround(w * 3.0 / 4.0);
        }
        if (w >= s->src_w && h >= s->src_h) {
            s->img_w = w;
            s->img_h = h;
            s->scale_x = w / s->src_w;
            s->scale_y = h / s->src_h;
            s->filtered = (w % s->src_w) != 0 || (h % s->src_h) != 0;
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
    s->img_w = s->src_w * k;
    s->img_h = s->src_h * k;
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
    s->off_x = (s->log_w - s->img_w) / 2;
    s->off_y = (s->log_h - s->img_h) / 2;

    if (s->filtered) {
        gamma_tables();
        size_t n = (size_t)s->img_w * (size_t)src_h;
        s->fx_src = malloc(sizeof(int32_t) * (size_t)s->img_w);
        s->fy_src = malloc(sizeof(int32_t) * (size_t)s->img_h);
        s->fx_w = malloc(sizeof(uint16_t) * (size_t)s->img_w);
        s->fy_w = malloc(sizeof(uint16_t) * (size_t)s->img_h);
        s->srgb = malloc(sizeof(uint32_t) * n);
        if (rot != RS_ROTATE_0)
            s->frame = malloc(sizeof(uint32_t) * (size_t)s->img_w * (size_t)s->img_h);
        if (!s->fx_src || !s->fy_src || !s->fx_w || !s->fy_w ||
            !s->srgb || (rot != RS_ROTATE_0 && !s->frame)) {
            rs_free(s);
            return -1;
        }
        axis_table(s->img_w, src_w, s->fx_src, s->fx_w);
        axis_table(s->img_h, src_h, s->fy_src, s->fy_w);
        /* the columns as runs per source pixel: run_n copies from run_x0,
         * then a seam pixel when seam_w (the next pixel's share) > 0 */
        s->run_x0 = calloc((size_t)src_w, sizeof(int32_t));
        s->run_n = calloc((size_t)src_w, sizeof(int32_t));
        s->seam_w = calloc((size_t)src_w, sizeof(uint16_t));
        s->tmp = malloc(sizeof(uint32_t) * (size_t)src_w);
        if (!s->run_x0 || !s->run_n || !s->seam_w || !s->tmp) {
            rs_free(s);
            return -1;
        }
        for (int x = 0; x < src_w; x++)
            s->run_x0[x] = -1;
        for (int ix = 0; ix < s->img_w; ix++) {
            int a = s->fx_src[ix];
            if (s->fx_w[ix])
                s->seam_w[a] = s->fx_w[ix];     /* last column of a's run */
            else {
                if (s->run_x0[a] < 0)
                    s->run_x0[a] = ix;
                s->run_n[a]++;
            }
        }
        for (int x = 0; x < src_w; x++)         /* (a pixel narrower than */
            if (s->run_x0[x] < 0)               /*  a screen pixel: none here) */
                s->run_x0[x] = x > 0 ? s->run_x0[x - 1] + s->run_n[x - 1] + (s->seam_w[x - 1] != 0) : 0;
    }

    s->row_off = malloc(sizeof(int32_t) * (size_t)phys_h);
    s->col_off = malloc(sizeof(int32_t) * (size_t)phys_w);
    s->line = malloc(sizeof(uint32_t) * (size_t)phys_w);
    s->line2 = malloc(sizeof(uint32_t) * (size_t)phys_w);
    if (!s->row_off || !s->col_off || !s->line || !s->line2) {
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
    free(s->line2);
    free(s->fx_src);
    free(s->fy_src);
    free(s->fx_w);
    free(s->fy_w);
    free(s->srgb);
    free(s->frame);
    free(s->run_x0);
    free(s->run_n);
    free(s->seam_w);
    free(s->tmp);
    s->run_x0 = s->run_n = NULL;
    s->seam_w = NULL;
    s->tmp = NULL;
    s->row_off = s->col_off = s->fx_src = s->fy_src = NULL;
    s->line = s->line2 = s->srgb = s->frame = NULL;
    s->ov = NULL;
    s->fx_w = s->fy_w = NULL;
}

/* ---------------------------------------------------------------- overlay */

void rs_set_overlay(rs_scaler *s, const uint32_t *ov, int w, int h)
{
    if (!ov || w <= 0 || h <= 0) {
        s->ov = NULL;
        return;
    }
    s->ov_stride = w;
    if (w > s->img_w)
        w = s->img_w;
    if (h > s->img_h)
        h = s->img_h;
    s->ov = ov;
    s->ov_w = w;
    s->ov_h = h;
}

/* The overlay's top-left corner in the player's frame. */
static inline int ov_x0(const rs_scaler *s) { return s->off_x + s->img_w - s->ov_w; }
static inline int ov_y0(const rs_scaler *s) { return s->off_y; }

/* Premultiplied "over": overlay RGB plus the background scaled by 1 - A.
 * The background's scaling comes from a table per alpha (built once, the
 * first time an alpha is seen): exact (x * (255 - A) / 255) without three
 * divisions per pixel, which cost the Pi ~1.8 ms a frame for the stats
 * panel. Opaque and transparent pixels skip it altogether. */
static uint8_t dim_tab[256][256];
static uint8_t dim_built[256];

static const uint8_t *dim_for(unsigned a)
{
    if (!dim_built[a]) {
        for (unsigned v = 0; v < 256; v++)
            dim_tab[a][v] = (uint8_t)(v * (255 - a) / 255);
        dim_built[a] = 1;
    }
    return dim_tab[a];
}

static inline uint32_t ov_over(uint32_t bg, uint32_t o, const uint8_t *dim)
{
    unsigned r = ((o >> 16) & 255) + dim[(bg >> 16) & 255];
    unsigned g = ((o >> 8) & 255) + dim[(bg >> 8) & 255];
    unsigned b = (o & 255) + dim[bg & 255];
    return (bg & 0xff000000u) | (r > 255 ? 255 : r) << 16 | (g > 255 ? 255 : g) << 8 |
           (b > 255 ? 255 : b);
}

/* The stats panel's backdrop: 3/8 of the background, all three channels
 * at once (two shifts, two masks, an add). */
static inline uint32_t ov_backdrop(uint32_t b)
{
    return (b & 0xff000000u) | (((b >> 2) & 0x3f3f3fu) + ((b >> 3) & 0x1f1f1fu));
}

static inline uint32_t ov_blend(uint32_t bg, uint32_t o)
{
    unsigned a = o >> 24;
    if (a == 0)
        return bg;
    if (a == 255)
        return (bg & 0xff000000u) | (o & 0xffffffu);
    if (o == RS_OV_BACKDROP)
        return ov_backdrop(bg);
    const uint8_t *dim = dim_for(a);
    if (!dim)
        return bg;
    return ov_over(bg, o, dim);
}

/* Blend the overlay's row for logical row ly into `line`, whose element 0
 * is logical column lx0. */
static void ov_row(const rs_scaler *s, int ly, uint32_t *line, int lx0)
{
    int oy = ly - ov_y0(s);
    if (!s->ov || oy < 0 || oy >= s->ov_h)
        return;
    const uint32_t *o = s->ov + (size_t)oy * s->ov_stride;
    uint32_t *d = line + (ov_x0(s) - lx0);
    unsigned last_a = 256;
    const uint8_t *dim = NULL;
    for (int x = 0; x < s->ov_w; x++) {
        uint32_t ox = o[x];
        unsigned a = ox >> 24;
        if (a == 255)
            d[x] = (d[x] & 0xff000000u) | (ox & 0xffffffu);
        else if (ox == RS_OV_BACKDROP)
            d[x] = ov_backdrop(d[x]);
        else if (a) {
            if (a != last_a) {          /* (the panel uses one alpha) */
                dim = dim_for(a);
                last_a = a;
            }
            if (dim)
                d[x] = ov_over(d[x], ox, dim);
        }
    }
}

/* Rotated panels with whole-number scaling write straight to the screen:
 * blend the overlay there afterwards (reads back the panel's pixels). */
static void ov_post(const rs_scaler *s, uint32_t *dst, size_t pitch)
{
    if (!s->ov || s->rotation == RS_ROTATE_0)
        return;
    for (int oy = 0; oy < s->ov_h; oy++)
        for (int ox = 0; ox < s->ov_w; ox++) {
            uint32_t o = s->ov[(size_t)oy * s->ov_stride + ox];
            if (!(o >> 24))
                continue;
            int lx = ov_x0(s) + ox, ly = ov_y0(s) + oy, px, py;
            switch (s->rotation) {
            case RS_ROTATE_90:  px = s->log_h - 1 - ly; py = lx; break;
            case RS_ROTATE_180: px = s->log_w - 1 - lx; py = s->log_h - 1 - ly; break;
            default:            px = ly; py = s->log_w - 1 - lx; break;   /* 270 */
            }
            uint32_t *p = (uint32_t *)((uint8_t *)dst + (size_t)py * pitch) + px;
            *p = ov_blend(*p, o);
        }
}

/* ------------------------------------------------------- filtered blits */

static inline uint32_t mix(uint32_t c0, uint32_t c1, unsigned w)
{
    unsigned iw = 256 - w;
    unsigned r = (s2l[(c0 >> 16) & 255] * iw + s2l[(c1 >> 16) & 255] * w) >> 8;
    unsigned g = (s2l[(c0 >> 8) & 255] * iw + s2l[(c1 >> 8) & 255] * w) >> 8;
    unsigned b = (s2l[c0 & 255] * iw + s2l[c1 & 255] * w) >> 8;
    return (c0 & 0xff000000u) | (uint32_t)l2s[r] << 16 | (uint32_t)l2s[g] << 8 | l2s[b];
}

/* Expand one source row (display colours, src_w pixels) to the image's
 * width: each source pixel is a run of copies, then (where its right edge
 * falls inside a screen pixel) one seam pixel mixing it with the next. */
static void hexpand(const rs_scaler *s, const uint32_t *row, uint32_t *out)
{
    for (int x = 0; x < s->src_w; x++) {
        uint32_t c = row[x];
        uint32_t *o = out + s->run_x0[x];
        for (int k = s->run_n[x]; k > 0; k--)
            *o++ = c;
        if (s->seam_w[x])
            *o = row[x + 1] == c ? c : mix(c, row[x + 1], s->seam_w[x]);
    }
}

/* Every source row, expanded (palette or true colour). */
static void hpass8(const rs_scaler *s, const uint8_t *src, const uint32_t pal[256])
{
    uint32_t *tmp = s->tmp;
    for (int r = 0; r < s->src_h; r++) {
        const uint8_t *row = src + (size_t)r * s->src_w;
        for (int x = 0; x < s->src_w; x++)
            tmp[x] = pal[row[x]];
        hexpand(s, tmp, s->srgb + (size_t)r * s->img_w);
    }
}

static void hpass32(const rs_scaler *s, const uint32_t *src)
{
    for (int r = 0; r < s->src_h; r++)
        hexpand(s, src + (size_t)r * s->src_w, s->srgb + (size_t)r * s->img_w);
}

/* Image row y into out (img_w pixels). Rows with no seam are a copy of
 * their expanded source row. Seam rows mix the two source rows first, at
 * source width (320 mixes, not 1440), then expand like any other row. */
static void vpass_row(const rs_scaler *s, int y, uint32_t *out,
                      const uint8_t *src8, const uint32_t *pal, const uint32_t *src32)
{
    int r = s->fy_src[y];
    unsigned w = s->fy_w[y];
    if (!w) {
        memcpy(out, s->srgb + (size_t)r * s->img_w, sizeof(uint32_t) * (size_t)s->img_w);
        return;
    }
    uint32_t *tmp = s->tmp;
    for (int x = 0; x < s->src_w; x++) {
        uint32_t c0, c1;
        if (src8) {
            c0 = pal[src8[(size_t)r * s->src_w + x]];
            c1 = pal[src8[(size_t)(r + 1) * s->src_w + x]];
        } else {
            c0 = src32[(size_t)r * s->src_w + x];
            c1 = src32[(size_t)(r + 1) * s->src_w + x];
        }
        tmp[x] = c0 == c1 ? c0 : mix(c0, c1, w);
    }
    hexpand(s, tmp, out);
}

/* The image, both passes done, into dst (rotated when the panel is). */
static void filtered_out(const rs_scaler *s, uint32_t *dst, size_t pitch,
                         const uint8_t *src8, const uint32_t *pal, const uint32_t *src32)
{
    if (s->rotation == RS_ROTATE_0) {
        for (int y = 0; y < s->img_h; y++) {
            uint32_t *row = (uint32_t *)((uint8_t *)dst + (size_t)(s->off_y + y) * pitch);
            /* build in cached RAM, then one sequential copy: the
             * destination is usually write-combined GPU memory */
            vpass_row(s, y, s->line, src8, pal, src32);
            ov_row(s, s->off_y + y, s->line, s->off_x);
            memcpy(row + s->off_x, s->line, sizeof(uint32_t) * (size_t)s->img_w);
        }
        return;
    }
    for (int y = 0; y < s->img_h; y++) {
        vpass_row(s, y, s->frame + (size_t)y * s->img_w, src8, pal, src32);
        ov_row(s, s->off_y + y, s->frame + (size_t)y * s->img_w, s->off_x);
    }
    /* physical -> logical as in rs_setup; only the image's pixels */
    for (int py = 0; py < s->phys_h; py++) {
        uint32_t *row = (uint32_t *)((uint8_t *)dst + (size_t)py * pitch);
        for (int px = 0; px < s->phys_w; px++) {
            int lx, ly;
            switch (s->rotation) {
            case RS_ROTATE_90:  lx = py; ly = s->log_h - 1 - px; break;
            case RS_ROTATE_180: lx = s->log_w - 1 - px; ly = s->log_h - 1 - py; break;
            default:            lx = s->log_w - 1 - py; ly = px; break;     /* 270 */
            }
            int ix = lx - s->off_x, iy = ly - s->off_y;
            if (ix >= 0 && ix < s->img_w && iy >= 0 && iy < s->img_h)
                row[px] = s->frame[(size_t)iy * s->img_w + ix];
        }
    }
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
    if (s->filtered) {
        hpass32(s, src);
        filtered_out(s, dst, pitch, NULL, NULL, src);
        return;
    }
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
        const uint32_t *out = s->line;
        if (s->ov && s->rotation == RS_ROTATE_0 && py >= ov_y0(s) &&
            py < ov_y0(s) + s->ov_h) {
            memcpy(s->line2 + x0, s->line + x0, span_bytes);   /* s->line is reused */
            ov_row(s, py, s->line2, 0);
            out = s->line2;
        }
        memcpy(row + x0, out + x0, span_bytes);
    }
    ov_post(s, dst, pitch);
}

void rs_blit(const rs_scaler *s, uint32_t *dst, size_t pitch,
             const uint8_t *src, const uint32_t pal[256])
{
    if (s->filtered) {
        hpass8(s, src, pal);
        filtered_out(s, dst, pitch, src, pal, NULL);
        return;
    }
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
        const uint32_t *out = s->line;
        if (s->ov && s->rotation == RS_ROTATE_0 && py >= ov_y0(s) &&
            py < ov_y0(s) + s->ov_h) {
            memcpy(s->line2 + x0, s->line + x0, span_bytes);   /* s->line is reused */
            ov_row(s, py, s->line2, 0);
            out = s->line2;
        }
        memcpy(row + x0, out + x0, span_bytes);
    }
    ov_post(s, dst, pitch);
}

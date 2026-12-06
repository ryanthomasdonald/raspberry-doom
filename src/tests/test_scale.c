/*
 * Host-side tests for the scaler (no hardware needed).
 *
 *   make -C src test
 *
 * Checks the scale factors chosen for the Touch Display 2 and a few other
 * panels, verifies every rotation pixel-by-pixel against a straightforward
 * reference implementation, and writes PPM previews to src/tests/out/.
 * Non-integer 4:3 (1080p and others) is checked against a reference area
 * filter, for shimmer (a 1-pixel line's brightness wherever it sits),
 * across rotations, and for true colour.
 */
#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "../platform/scale.h"

static int failures;
#define CHECK(cond, ...) do { if (!(cond)) { failures++; \
    printf("FAIL %s:%d: ", __FILE__, __LINE__); printf(__VA_ARGS__); \
    printf("\n"); } } while (0)

/* Reference: logical pixel -> source pixel, then logical -> physical. */
static uint32_t ref_pixel(const rs_scaler *s, const uint8_t *src,
                          const uint32_t *pal, int px, int py)
{
    int lx, ly;
    switch (s->rotation) {
    case RS_ROTATE_0:   lx = px; ly = py; break;
    case RS_ROTATE_90:  lx = py; ly = s->log_h - 1 - px; break;
    case RS_ROTATE_180: lx = s->log_w - 1 - px; ly = s->log_h - 1 - py; break;
    default:            lx = s->log_w - 1 - py; ly = px; break;
    }
    int sx = lx - s->off_x, sy = ly - s->off_y;
    if (sx < 0 || sy < 0 || sx >= s->src_w * s->scale_x ||
        sy >= s->src_h * s->scale_y)
        return 0xdeadbeef; /* border: untouched by rs_blit */
    return pal[src[(sy / s->scale_y) * s->src_w + sx / s->scale_x]];
}

static void write_ppm(const char *path, const uint32_t *buf, int w, int h)
{
    FILE *f = fopen(path, "wb");
    if (!f)
        return;
    fprintf(f, "P6\n%d %d\n255\n", w, h);
    for (int i = 0; i < w * h; i++) {
        uint8_t rgb[3] = { buf[i] >> 16, buf[i] >> 8, buf[i] };
        fwrite(rgb, 1, 3, f);
    }
    fclose(f);
}

static void test_case(const char *name, int pw, int ph, rs_rotation rot,
                      rs_fit fit, int exp_sx, int exp_sy, int exp_ox,
                      int exp_oy)
{
    enum { SW = 320, SH = 200 };
    static uint8_t src[SW * SH];
    uint32_t pal[256];
    for (int i = 0; i < 256; i++)
        pal[i] = 0xff000000u | (uint32_t)(i * 7 & 255) << 16 |
                 (uint32_t)(i * 13 & 255) << 8 | (uint32_t)(i * 29 & 255);
    /* asymmetric pattern so any flip/rotation error is caught */
    for (int y = 0; y < SH; y++)
        for (int x = 0; x < SW; x++)
            src[y * SW + x] = (uint8_t)(x + 3 * y + (x * y) / 7);
    src[0] = 1; /* top-left marker */

    rs_scaler s;
    CHECK(rs_setup(&s, SW, SH, pw, ph, rot, fit) == 0, "%s: setup", name);
    CHECK(s.scale_x == exp_sx && s.scale_y == exp_sy,
          "%s: scale %dx%d, expected %dx%d", name, s.scale_x, s.scale_y,
          exp_sx, exp_sy);
    CHECK(s.off_x == exp_ox && s.off_y == exp_oy,
          "%s: offset %d,%d, expected %d,%d", name, s.off_x, s.off_y,
          exp_ox, exp_oy);

    /* pitch deliberately wider than the row, like real dumb buffers */
    size_t pitch_px = (size_t)pw + 16;
    uint32_t *dst = malloc(sizeof(uint32_t) * pitch_px * (size_t)ph);
    for (size_t i = 0; i < pitch_px * (size_t)ph; i++)
        dst[i] = 0xdeadbeef;
    rs_blit(&s, dst, pitch_px * 4, src, pal);

    int bad = 0;
    for (int py = 0; py < ph && bad < 5; py++)
        for (int px = 0; px < pw && bad < 5; px++) {
            uint32_t got = dst[(size_t)py * pitch_px + px];
            uint32_t want = ref_pixel(&s, src, pal, px, py);
            if (got != want) {
                bad++;
                CHECK(0, "%s: pixel (%d,%d) = %08x, want %08x", name, px, py,
                      got, want);
            }
        }
    /* padding beyond the visible row must never be written */
    for (int py = 0; py < ph; py++)
        for (size_t px = (size_t)pw; px < pitch_px; px++)
            if (dst[(size_t)py * pitch_px + px] != 0xdeadbeef) {
                CHECK(0, "%s: wrote into pitch padding", name);
                py = ph;
                break;
            }

    /* preview with a packed buffer, borders black */
    uint32_t *packed = malloc(sizeof(uint32_t) * (size_t)pw * (size_t)ph);
    for (int py = 0; py < ph; py++)
        for (int px = 0; px < pw; px++) {
            uint32_t v = dst[(size_t)py * pitch_px + px];
            packed[py * pw + px] = v == 0xdeadbeef ? 0 : v;
        }
    char path[128];
    snprintf(path, sizeof(path), "tests/out/%s.ppm", name);
    write_ppm(path, packed, pw, ph);

    printf("%-28s phys %4dx%-4d rot %3d -> view %4dx%-4d scale %dx%d "
           "image %4dx%-4d at %d,%d\n", name, pw, ph, rot, s.log_w, s.log_h,
           s.scale_x, s.scale_y, SW * s.scale_x, SH * s.scale_y, s.off_x,
           s.off_y);
    free(packed);
    free(dst);
    rs_free(&s);
}

/* rs_blit32 of palette-expanded pixels must equal rs_blit, at every
 * rotation (the loader draws true colour through the same scaler). */
static void test_blit32(rs_rotation rot)
{
    enum { SW = 320, SH = 200, PW = 1200, PH = 1920 };
    rs_scaler s;
    CHECK(rs_setup(&s, SW, SH, PW, PH, rot, RS_FIT_ASPECT_4_3) == 0,
          "blit32 setup rot %d", rot);
    static uint8_t src8[SW * SH];
    static uint32_t src32[SW * SH], pal[256];
    for (int i = 0; i < 256; i++)
        pal[i] = 0xff000000u | (uint32_t)(i * 2654435761u >> 8);
    for (int i = 0; i < SW * SH; i++) {
        src8[i] = (uint8_t)(i * 7 + i / SW * 13);
        src32[i] = pal[src8[i]];
    }
    uint32_t *a = calloc((size_t)PW * PH, 4), *b = calloc((size_t)PW * PH, 4);
    rs_blit(&s, a, PW * 4, src8, pal);
    rs_blit32(&s, b, PW * 4, src32);
    CHECK(memcmp(a, b, (size_t)PW * PH * 4) == 0, "blit32 != blit, rot %d", rot);
    free(a);
    free(b);
    rs_free(&s);
    printf("blit32 rot %3d: identical to the palette blit\n", rot);
}

/* ------------------------------------------------------- filtered (4:3) */

static double lin_of(int c)
{
    double v = c / 255.0;
    return v <= 0.04045 ? v / 12.92 : pow((v + 0.055) / 1.055, 2.4);
}

static int srgb_of(double l)
{
    double v = l <= 0.0031308 ? l * 12.92 : 1.055 * pow(l, 1 / 2.4) - 0.055;
    int c = (int)lround(v * 255.0);
    return c < 0 ? 0 : c > 255 ? 255 : c;
}

/* Area of [a, b) (source units) inside source pixel i. */
static double overlap(double a, double b, int i)
{
    double lo = a > i ? a : i, hi = b < i + 1 ? b : i + 1;
    return hi > lo ? hi - lo : 0;
}

/* Reference: the image pixel (ix, iy) as the area average, in linear
 * light, of the source pixels it covers (doubles, no tables). */
static uint32_t ref_area(int img_w, int img_h, const uint8_t *src,
                         const uint32_t *pal, int ix, int iy)
{
    enum { SW = 320, SH = 200 };
    double fx = (double)img_w / SW, fy = (double)img_h / SH;
    double x0 = ix / fx, x1 = (ix + 1) / fx, y0 = iy / fy, y1 = (iy + 1) / fy;
    double acc[3] = { 0, 0, 0 }, area = 0;
    for (int sy = (int)y0; sy <= (int)y1 && sy < SH; sy++)
        for (int sx = (int)x0; sx <= (int)x1 && sx < SW; sx++) {
            double a = overlap(x0, x1, sx) * overlap(y0, y1, sy);
            if (a <= 0)
                continue;
            uint32_t c = pal[src[sy * SW + sx]];
            acc[0] += a * lin_of((c >> 16) & 255);
            acc[1] += a * lin_of((c >> 8) & 255);
            acc[2] += a * lin_of(c & 255);
            area += a;
        }
    return (uint32_t)srgb_of(acc[0] / area) << 16 | (uint32_t)srgb_of(acc[1] / area) << 8 |
           (uint32_t)srgb_of(acc[2] / area);
}

static int chan_diff(uint32_t a, uint32_t b)
{
    int d = 0;
    for (int sh = 0; sh <= 16; sh += 8) {
        int x = abs((int)((a >> sh) & 255) - (int)((b >> sh) & 255));
        if (x > d)
            d = x;
    }
    return d;
}

static void test_filtered(const char *name, int pw, int ph, int exp_w, int exp_h,
                          int exp_ox, int exp_oy)
{
    enum { SW = 320, SH = 200 };
    static uint8_t src[SW * SH];
    uint32_t pal[256];
    for (int i = 0; i < 256; i++)
        pal[i] = 0xff000000u | (uint32_t)(i * 7 & 255) << 16 |
                 (uint32_t)(i * 13 & 255) << 8 | (uint32_t)(i * 29 & 255);
    for (int y = 0; y < SH; y++)
        for (int x = 0; x < SW; x++)
            src[y * SW + x] = (uint8_t)(x + 3 * y + (x * y) / 7);

    rs_scaler s;
    CHECK(rs_setup(&s, SW, SH, pw, ph, RS_ROTATE_0, RS_FIT_ASPECT_4_3) == 0, "%s: setup", name);
    CHECK(s.filtered && s.img_w == exp_w && s.img_h == exp_h && s.off_x == exp_ox &&
          s.off_y == exp_oy, "%s: image %dx%d at %d,%d (filtered %d), expected %dx%d at %d,%d",
          name, s.img_w, s.img_h, s.off_x, s.off_y, s.filtered, exp_w, exp_h, exp_ox, exp_oy);
    size_t pitch_px = (size_t)pw + 16;
    uint32_t *dst = malloc(sizeof(uint32_t) * pitch_px * (size_t)ph);
    for (size_t i = 0; i < pitch_px * (size_t)ph; i++)
        dst[i] = 0xdeadbeef;
    rs_blit(&s, dst, pitch_px * 4, src, pal);

    /* every image pixel within 1 of the double-precision area filter (a
     * seam in both directions may be 2 off: two rounded passes); the
     * border and the pitch padding untouched; block interiors exact */
    int worst = 0, over = 0, border = 0, exact_bad = 0;
    for (int py = 0; py < ph; py++)
        for (int px = 0; px < (int)pitch_px; px++) {
            uint32_t got = dst[(size_t)py * pitch_px + px];
            int ix = px - s.off_x, iy = py - s.off_y;
            if (px >= pw || ix < 0 || iy < 0 || ix >= s.img_w || iy >= s.img_h) {
                border += got != 0xdeadbeef;
                continue;
            }
            int d = chan_diff(got, ref_area(s.img_w, s.img_h, src, pal, ix, iy));
            if (d > worst)
                worst = d;
            over += d > 2;
            if (s.fx_w[ix] == 0 && s.fy_w[iy] == 0 &&
                got != pal[src[s.fy_src[iy] * SW + s.fx_src[ix]]])
                exact_bad++;
        }
    CHECK(over == 0 && border == 0 && exact_bad == 0,
          "%s: %d pixels off the area filter by > 2 (worst %d), %d border/padding pixels "
          "written, %d block-interior pixels not exact", name, over, worst, border, exact_bad);

    /* how much is a plain copy: columns/rows with no seam */
    int cx = 0, cy = 0;
    for (int i = 0; i < s.img_w; i++)
        cx += s.fx_w[i] == 0;
    for (int i = 0; i < s.img_h; i++)
        cy += s.fy_w[i] == 0;

    uint32_t *packed = malloc(sizeof(uint32_t) * (size_t)pw * (size_t)ph);
    for (int py = 0; py < ph; py++)
        for (int px = 0; px < pw; px++) {
            uint32_t v = dst[(size_t)py * pitch_px + px];
            packed[py * pw + px] = v == 0xdeadbeef ? 0 : v;
        }
    char path[128];
    snprintf(path, sizeof(path), "tests/out/%s.ppm", name);
    write_ppm(path, packed, pw, ph);
    printf("%-28s phys %4dx%-4d -> image %4dx%-4d at %d,%d (%.2fx%.2f, filtered): "
           "worst %d off the reference; %d%% of columns, %d%% of rows without a seam\n",
           name, pw, ph, s.img_w, s.img_h, s.off_x, s.off_y, (double)s.img_w / SW,
           (double)s.img_h / SH, worst, 100 * cx / s.img_w, 100 * cy / s.img_h);
    free(packed);
    free(dst);
    rs_free(&s);
}

/* Shimmer: a 1-pixel bright line on black, at every source column (and
 * row). Nearest-neighbour scaling at 4.5x draws it 4 or 5 pixels wide, so
 * moving detail pulses; the area filter keeps its total brightness (in
 * linear light) the same wherever it is. */
static void test_shimmer(int pw, int ph)
{
    enum { SW = 320, SH = 200 };
    static uint8_t src[SW * SH];
    uint32_t pal[256] = { 0 };
    pal[1] = 0xffffffffu;
    rs_scaler s;
    CHECK(rs_setup(&s, SW, SH, pw, ph, RS_ROTATE_0, RS_FIT_ASPECT_4_3) == 0, "shimmer setup");
    uint32_t *dst = calloc((size_t)pw * ph, 4);
    double lo[2] = { 1e9, 1e9 }, hi[2] = { 0, 0 };
    for (int axis = 0; axis < 2; axis++)
        for (int i = 0; i < (axis ? SH : SW); i++) {
            memset(src, 0, sizeof(src));
            for (int j = 0; j < (axis ? SW : SH); j++)
                src[axis ? i * SW + j : j * SW + i] = 1;
            rs_blit(&s, dst, (size_t)pw * 4, src, pal);
            /* the line's brightness across the middle row (column) */
            double sum = 0;
            if (axis == 0) {
                const uint32_t *row = dst + (size_t)(s.off_y + s.img_h / 2) * pw;
                for (int x = 0; x < s.img_w; x++)
                    sum += lin_of(row[s.off_x + x] & 255);
            } else {
                for (int y = 0; y < s.img_h; y++)
                    sum += lin_of(dst[(size_t)(s.off_y + y) * pw + s.off_x + s.img_w / 2] & 255);
            }
            if (sum < lo[axis]) lo[axis] = sum;
            if (sum > hi[axis]) hi[axis] = sum;
        }
    double vx = (hi[0] - lo[0]) / hi[0] * 100, vy = (hi[1] - lo[1]) / hi[1] * 100;
    CHECK(vx < 1.5 && vy < 1.5, "shimmer: a 1-pixel line's brightness varies %.2f%% "
          "(columns), %.2f%% (rows)", vx, vy);
    printf("shimmer %dx%d: a 1-pixel line's brightness varies %.2f%% across columns, "
           "%.2f%% across rows (nearest-neighbour: %.0f%%, %.0f%%)\n", pw, ph, vx, vy,
           100.0 * (ceil((double)s.img_w / SW) - floor((double)s.img_w / SW)) / ceil((double)s.img_w / SW),
           100.0 * (ceil((double)s.img_h / SH) - floor((double)s.img_h / SH)) / ceil((double)s.img_h / SH));
    free(dst);
    rs_free(&s);
}

/* Filtered output must be the same picture at every rotation, and true
 * colour the same as the palette blit. */
static void test_filtered_rotations(void)
{
    enum { SW = 320, SH = 200, LW = 1920, LH = 1080 };
    static uint8_t src8[SW * SH];
    static uint32_t src32[SW * SH], pal[256];
    for (int i = 0; i < 256; i++)
        pal[i] = 0xff000000u | (uint32_t)(i * 2654435761u >> 8);
    for (int i = 0; i < SW * SH; i++) {
        src8[i] = (uint8_t)(i * 7 + i / SW * 13);
        src32[i] = pal[src8[i]];
    }
    rs_scaler s0;
    rs_setup(&s0, SW, SH, LW, LH, RS_ROTATE_0, RS_FIT_ASPECT_4_3);
    uint32_t *ref = calloc((size_t)LW * LH, 4), *t32 = calloc((size_t)LW * LH, 4);
    rs_blit(&s0, ref, LW * 4, src8, pal);
    rs_blit32(&s0, t32, LW * 4, src32);
    CHECK(memcmp(ref, t32, (size_t)LW * LH * 4) == 0, "filtered: blit32 != blit");
    static const rs_rotation rots[] = { RS_ROTATE_90, RS_ROTATE_180, RS_ROTATE_270 };
    for (int k = 0; k < 3; k++) {
        rs_rotation rot = rots[k];
        int sideways = rot != RS_ROTATE_180;
        int pw = sideways ? LH : LW, ph = sideways ? LW : LH;
        rs_scaler s;
        rs_setup(&s, SW, SH, pw, ph, rot, RS_FIT_ASPECT_4_3);
        uint32_t *d = calloc((size_t)pw * ph, 4);
        rs_blit(&s, d, (size_t)pw * 4, src8, pal);
        int bad = 0;
        for (int py = 0; py < ph; py++)
            for (int px = 0; px < pw; px++) {
                int lx, ly;
                switch (rot) {
                case RS_ROTATE_90:  lx = py; ly = LH - 1 - px; break;
                case RS_ROTATE_180: lx = LW - 1 - px; ly = LH - 1 - py; break;
                default:            lx = LW - 1 - py; ly = px; break;
                }
                bad += d[(size_t)py * pw + px] != ref[(size_t)ly * LW + lx];
            }
        CHECK(bad == 0, "filtered rot %d: %d pixels differ from the unrotated picture", rot, bad);
        free(d);
        rs_free(&s);
    }
    printf("filtered: rotations 90/180/270 and true colour identical to the plain blit\n");
    free(ref);
    free(t32);
    rs_free(&s0);
}

/* The stats overlay: over the image's top-right corner (in the player's
 * frame), a premultiplied "over" of the plain frame, nothing else touched;
 * integer and filtered paths, every rotation. */
static void test_overlay(const char *name, int pw, int ph, rs_rotation rot)
{
    enum { SW = 320, SH = 200, OW = 37, OH = 23 };
    static uint8_t src[SW * SH];
    uint32_t pal[256];
    for (int i = 0; i < 256; i++)
        pal[i] = 0xff000000u | (uint32_t)(i * 2654435761u >> 8);
    for (int i = 0; i < SW * SH; i++)
        src[i] = (uint8_t)(i * 7 + i / SW * 13);
    static uint32_t ov[OW * OH];
    for (int i = 0; i < OW * OH; i++)    /* transparent, translucent, opaque, the panel's backdrop */
        ov[i] = i % 4 == 0 ? 0 : i % 4 == 1 ? 0x99000000u : i % 4 == 2 ? 0xff40c080u : RS_OV_BACKDROP;
    rs_scaler s;
    CHECK(rs_setup(&s, SW, SH, pw, ph, rot, RS_FIT_ASPECT_4_3) == 0, "%s: setup", name);
    uint32_t *a = calloc((size_t)pw * ph, 4), *b = calloc((size_t)pw * ph, 4);
    rs_blit(&s, a, (size_t)pw * 4, src, pal);
    rs_set_overlay(&s, ov, OW, OH);
    rs_blit(&s, b, (size_t)pw * 4, src, pal);
    int bad = 0, changed = 0;
    for (int py = 0; py < ph; py++)
        for (int px = 0; px < pw; px++) {
            int lx, ly;
            switch (rot) {
            case RS_ROTATE_0:   lx = px; ly = py; break;
            case RS_ROTATE_90:  lx = py; ly = s.log_h - 1 - px; break;
            case RS_ROTATE_180: lx = s.log_w - 1 - px; ly = s.log_h - 1 - py; break;
            default:            lx = s.log_w - 1 - py; ly = px; break;
            }
            int ox = lx - (s.off_x + s.img_w - OW), oy = ly - s.off_y;
            uint32_t bg = a[(size_t)py * pw + px], got = b[(size_t)py * pw + px], want = bg;
            if (ox >= 0 && ox < OW && oy >= 0 && oy < OH) {
                uint32_t o = ov[oy * OW + ox];
                unsigned al = o >> 24;
                if (al == 255)
                    want = (bg & 0xff000000u) | (o & 0xffffffu);
                else if (o == RS_OV_BACKDROP)
                    want = (bg & 0xff000000u) | (((bg >> 2) & 0x3f3f3fu) + ((bg >> 3) & 0x1f1f1fu));
                else if (al) {
                    unsigned k = 255 - al;
                    want = (bg & 0xff000000u) | (((bg >> 16) & 255) * k / 255) << 16 |
                           (((bg >> 8) & 255) * k / 255) << 8 | ((bg & 255) * k / 255);
                }
            }
            bad += got != want;
            changed += got != bg;
        }
    CHECK(bad == 0 && changed > 0, "%s: overlay: %d pixels wrong (%d changed)", name, bad, changed);
    printf("overlay %-22s %s: %d pixels changed, all as expected\n", name,
           s.filtered ? "filtered" : "integer ", changed);
    free(a);
    free(b);
    rs_free(&s);
}

/* Bands: every band count draws exactly what one band does, on every
 * path (integer, filtered, rotated, true colour), with the overlay on,
 * over many frames (the helpers are reused). */
static void test_bands(void)
{
    enum { SW = 320, SH = 200, OW = 41, OH = 29 };
    static uint8_t src[SW * SH];
    static uint32_t src32[SW * SH], ov[OW * OH];
    uint32_t pal[256];
    for (int i = 0; i < 256; i++)
        pal[i] = 0xff000000u | (uint32_t)(i * 2654435761u >> 8);
    for (int i = 0; i < OW * OH; i++)
        ov[i] = i % 3 == 0 ? 0 : i % 3 == 1 ? 0x80102030u : RS_OV_BACKDROP;
    static const struct { int w, h; rs_rotation r; rs_fit f; } C[] = {
        { 1920, 1200, RS_ROTATE_0, RS_FIT_ASPECT_4_3 },   /* integer */
        { 1920, 1080, RS_ROTATE_0, RS_FIT_ASPECT_4_3 },   /* filtered */
        { 1920, 1080, RS_ROTATE_0, RS_FIT_SQUARE },
        { 1200, 1920, RS_ROTATE_90, RS_FIT_ASPECT_4_3 },
        { 1080, 1920, RS_ROTATE_270, RS_FIT_ASPECT_4_3 },
        { 1280, 720, RS_ROTATE_180, RS_FIT_ASPECT_4_3 },
        { 333, 251, RS_ROTATE_0, RS_FIT_ASPECT_4_3 },     /* odd sizes */
    };
    int checked = 0;
    for (size_t c = 0; c < sizeof(C) / sizeof(C[0]); c++) {
        int pw = C[c].w, ph = C[c].h;
        size_t n = (size_t)pw * ph;
        uint32_t *ref = malloc(n * 4), *got = malloc(n * 4);
        rs_scaler s;
        CHECK(rs_setup(&s, SW, SH, pw, ph, C[c].r, C[c].f) == 0, "bands: setup");
        rs_set_overlay(&s, ov, OW, OH);
        for (int frame = 0; frame < 6; frame++) {
            for (int i = 0; i < SW * SH; i++) {
                src[i] = (uint8_t)(i * 7 + i / SW * 13 + frame * 31);
                src32[i] = pal[src[i]] ^ (uint32_t)(i * frame) << 3;
            }
            for (int k = 0; k < 2; k++) {
                rs_set_bands(&s, 1);
                memset(ref, 0, n * 4);
                if (k)
                    rs_blit32(&s, ref, (size_t)pw * 4, src32);
                else
                    rs_blit(&s, ref, (size_t)pw * 4, src, pal);
                for (int nb = 2; nb <= RS_MAX_BANDS; nb++) {
                    CHECK(rs_set_bands(&s, nb) == nb, "bands: %d helpers started", nb - 1);
                    memset(got, 0, n * 4);
                    if (k)
                        rs_blit32(&s, got, (size_t)pw * 4, src32);
                    else
                        rs_blit(&s, got, (size_t)pw * 4, src, pal);
                    CHECK(memcmp(ref, got, n * 4) == 0, "bands: %dx%d rot%d fit%d %s, %d bands differ",
                          pw, ph, C[c].r, C[c].f, k ? "rgb" : "pal", nb);
                    checked++;
                }
            }
        }
        rs_free(&s);
        free(ref);
        free(got);
    }
    printf("bands: 2-%d bands identical to one (%d frames: every path, overlay on)\n",
           RS_MAX_BANDS, checked);
}

int main(void)
{
    test_blit32(RS_ROTATE_0);
    test_blit32(RS_ROTATE_90);
    test_blit32(RS_ROTATE_270);
    /* The target: Touch Display 2 10.1", native portrait 1200x1920. */
    test_case("td2_rot90",  1200, 1920, RS_ROTATE_90,  RS_FIT_ASPECT_4_3,
              5, 6, 160, 0);
    test_case("td2_rot270", 1200, 1920, RS_ROTATE_270, RS_FIT_ASPECT_4_3,
              5, 6, 160, 0);
    /* Same panel if the firmware already presents it as landscape. */
    test_case("landscape_1920x1200", 1920, 1200, RS_ROTATE_0,
              RS_FIT_ASPECT_4_3, 5, 6, 160, 0);
    test_case("landscape_rot180", 1920, 1200, RS_ROTATE_180,
              RS_FIT_ASPECT_4_3, 5, 6, 160, 0);
    test_case("td2_square", 1200, 1920, RS_ROTATE_90, RS_FIT_SQUARE,
              6, 6, 0, 0);
    /* 4:3 always fills the height: non-integer factors are area-filtered */
    test_filtered("hdmi_1080p", 1920, 1080, 1440, 1080, 240, 0);
    test_filtered("hdmi_1440p", 2560, 1440, 1920, 1440, 320, 0);
    test_filtered("hdmi_720p", 1280, 720, 960, 720, 160, 0);
    test_filtered("hdmi_4k", 3840, 2160, 2880, 2160, 480, 0);
    test_filtered("sxga_5_4", 1280, 1024, 1280, 960, 0, 32);  /* narrower: fills the width */
    test_shimmer(1920, 1080);
    test_overlay("1920x1200", 1920, 1200, RS_ROTATE_0);
    test_overlay("1920x1080", 1920, 1080, RS_ROTATE_0);
    test_overlay("td2 rot90", 1200, 1920, RS_ROTATE_90);
    test_overlay("1080 rot270", 1080, 1920, RS_ROTATE_270);
    test_overlay("1920x1080 rot180", 1920, 1080, RS_ROTATE_180);
    test_filtered_rotations();
    test_bands();
    /* square pixels stay integer: 1080p -> 5x5 */
    test_case("hdmi_1080p_square", 1920, 1080, RS_ROTATE_0, RS_FIT_SQUARE,
              5, 5, 160, 40);

    if (failures) {
        printf("\n%d check(s) FAILED\n", failures);
        return 1;
    }
    printf("\nall scaler checks passed\n");
    return 0;
}

/*
 * Host-side tests for the integer scaler (no hardware needed).
 *
 *   make -C src test
 *
 * Checks the scale factors chosen for the Touch Display 2 and a few other
 * panels, verifies every rotation pixel-by-pixel against a straightforward
 * reference implementation, and writes PPM previews to src/tests/out/.
 */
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
    /* 1080p HDMI: 6n*200 > 1080, falls back to square 5x5 (1600x1000) */
    test_case("hdmi_1080p", 1920, 1080, RS_ROTATE_0, RS_FIT_ASPECT_4_3,
              5, 5, 160, 40);
    /* 4K HDMI: 10x12 (3200x2400) is too tall for 2160, so n = 1 */
    test_case("hdmi_4k", 3840, 2160, RS_ROTATE_0, RS_FIT_ASPECT_4_3,
              5, 6, 1120, 480);

    if (failures) {
        printf("\n%d check(s) FAILED\n", failures);
        return 1;
    }
    printf("\nall scaler checks passed\n");
    return 0;
}

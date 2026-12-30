/*
 * test_modepick.c - the display mode chosen for typical screens.
 */
#include "../platform/modepick.h"

#include <stdio.h>
#include <string.h>

static int failures;

static void expect(const char *what, const mp_mode *m, int n, const char *want,
                   int ew, int eh, int ehz)
{
    int i = mp_pick(m, n, want);
    int ok = i >= 0 && m[i].w == ew && m[i].h == eh && m[i].hz == ehz;
    printf("  %-34s -> %dx%d@%d%s\n", what, i >= 0 ? m[i].w : 0, i >= 0 ? m[i].h : 0,
           i >= 0 ? m[i].hz : 0, ok ? "" : "   FAIL");
    if (!ok)
        failures++;
}

#define N(a) (int)(sizeof(a) / sizeof(a[0]))

int main(void)
{
    const mp_mode wuxga[] = { { 1920, 1200, 60, 1 }, { 1920, 1080, 60, 0 },
                              { 1280, 720, 60, 0 } };
    const mp_mode fhd[] = { { 1920, 1080, 60, 1 }, { 1280, 720, 60, 0 } };
    const mp_mode qhd[] = { { 2560, 1440, 60, 1 }, { 1920, 1080, 60, 0 } };
    /* a 4K TV on a Pi 4: native 4K at 30 Hz; 1080p at 60 and 50 */
    const mp_mode tv4k[] = { { 3840, 2160, 30, 1 }, { 3840, 2160, 25, 0 },
                             { 1920, 1080, 50, 0 }, { 1920, 1080, 60, 0 },
                             { 1280, 720, 60, 0 } };
    /* a 4K monitor offering 4K at 60 and 1440p */
    const mp_mode mon4k[] = { { 3840, 2160, 60, 1 }, { 2560, 1440, 60, 0 },
                              { 1920, 1080, 60, 0 } };
    /* only modes we'd rather avoid: keep the preferred one */
    const mp_mode odd[] = { { 3840, 2160, 30, 1 }, { 3840, 2160, 24, 0 } };
    const mp_mode dsi[] = { { 1200, 1920, 60, 1 } };    /* Touch Display 2 */

    expect("1920x1200 monitor (the main target)", wuxga, N(wuxga), NULL, 1920, 1200, 60);
    expect("1080p monitor", fhd, N(fhd), NULL, 1920, 1080, 60);
    expect("1440p monitor", qhd, N(qhd), NULL, 2560, 1440, 60);
    expect("4K TV (native 30 Hz)", tv4k, N(tv4k), NULL, 1920, 1080, 60);
    expect("4K monitor at 60 Hz", mon4k, N(mon4k), NULL, 2560, 1440, 60);
    expect("4K only, 30 Hz", odd, N(odd), NULL, 3840, 2160, 30);
    expect("Touch Display 2 (portrait)", dsi, N(dsi), NULL, 1200, 1920, 60);
    expect("RDOOM_MODE=1280x720", wuxga, N(wuxga), "1280x720", 1280, 720, 60);
    expect("RDOOM_MODE=3840x2160 on a TV", tv4k, N(tv4k), "3840x2160", 3840, 2160, 30);
    expect("RDOOM_MODE not offered", wuxga, N(wuxga), "800x600", 1920, 1200, 60);

    /* the first timing of a 4K, a 1080p and a 1920x1200 screen's EDID */
    unsigned char edid[128] = { 0 };
    static const struct { int w, h, want; } SCREENS[] = {
        { 3840, 2160, 1 }, { 3840, 2400, 1 }, { 1920, 1080, 0 }, { 1920, 1200, 0 },
        { 2560, 1440, 0 }, { 3440, 1440, 0 } };
    if (mp_edid_4k(edid)) {
        printf("FAIL an EDID without timings is no 4K screen\n");
        failures++;
    }
    for (unsigned i = 0; i < N(SCREENS); i++) {
        edid[54] = 0x04; edid[55] = 0x74;
        edid[56] = SCREENS[i].w & 255; edid[58] = (unsigned char)(SCREENS[i].w >> 8 << 4);
        edid[59] = SCREENS[i].h & 255; edid[61] = (unsigned char)(SCREENS[i].h >> 8 << 4);
        if (mp_edid_4k(edid) != SCREENS[i].want) {
            printf("FAIL 4K by EDID: %dx%d\n", SCREENS[i].w, SCREENS[i].h);
            failures++;
        }
    }

    if (failures) {
        printf("test_modepick: %d FAILED\n", failures);
        return 1;
    }
    printf("test_modepick: all passed\n");
    return 0;
}

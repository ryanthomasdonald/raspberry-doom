/*
 * test_strip.c - the menu's credit line (its wording for releases and
 * development builds, and that it always fits the 320-pixel band) and the
 * raspberry badge (that it stays inside its frame).
 */
#include "../loader/strip.h"
#include "../loader/art.h"

#include <stdint.h>
#include <stdio.h>
#include <string.h>

static int failures;

static void expect(const char *version, const char *want_part)
{
    char line[200];
    strip_text(line, sizeof(line), version, 2026);
    int w = strip_width(line);
    int ok = w <= ART_W - 2 && strstr(line, want_part) != NULL;
    printf("  %-26s -> %3d px  %s%s\n", version, w, strstr(line, "\x01 ") + 2,
           ok ? "" : "   FAIL");
    if (!ok)
        failures++;
}

int main(void)
{
    expect("v1.0.0", "VERSION 1.0.0 ");
    expect("v1.10.2", "VERSION 1.10.2 ");
    expect("v10.10.10", "VERSION 10.10.10 ");
    expect("v100.100.100", "V100.100.100 ");   /* too long: VERSION -> V */
    expect("1444438", "BUILD 1444438 ");
    expect("1444438-dirty", "BUILD 1444438 ");          /* -dirty dropped to fit */
    expect("v1.0.0-3-g1444438-dirty", "BUILD 1.0.0-3 ");
    expect("v1.0.0-3-g1444438", "BUILD 1.0.0-3 ");
    expect("", "BUILD DEV ");
    expect("v1.0.0-and-a-very-long-suffix-indeed-xyz", "V1.0.0");
    /* the badge stays inside its frame (clear of the shotgun above it and
     * of the credit band below), and the berry clears its word */
    static uint32_t pic[ART_W * ART_H];
    for (int i = 0; i < ART_W * ART_H; i++)
        pic[i] = 0x123456u;
    badge_draw(pic);
    int outside = 0, inner = 0;
    for (int y = 0; y < ART_H; y++)
        for (int x = 0; x < ART_W; x++) {
            int in = x >= BADGE_X0 && x <= BADGE_X1 && y >= BADGE_Y0 && y <= BADGE_Y1;
            if (!in && pic[y * ART_W + x] != 0x123456u)
                outside++;
            if (in && pic[y * ART_W + x] == 0x123456u)
                inner++;
        }
    /* rows above the word: no yellow there, and some berry */
    int berry = 0, yellow_mid = 0;
    for (int y = BADGE_Y0 + 1; y <= BADGE_Y1 - 8; y++)
        for (int x = BADGE_X0 + 1; x < BADGE_X1; x++) {
            uint32_t c = pic[y * ART_W + x];
            berry += c != 0x000047u;
            yellow_mid += c == 0xffff00u;
        }
    int ok = outside == 0 && inner == 0 && berry > 300 && yellow_mid == 0 &&
             BADGE_Y1 < STRIP_Y0;
    printf("  badge: %d pixels outside its frame, %d berry pixels, %d stray label pixels%s\n",
           outside, berry, yellow_mid, ok ? "" : "   FAIL");
    if (!ok)
        failures++;

    if (failures) {
        printf("test_strip: %d FAILED\n", failures);
        return 1;
    }
    printf("test_strip: all passed\n");
    return 0;
}

/*
 * test_strip.c - the menu's credit line: its wording for releases and
 * development builds, and that it always fits the 320-pixel band.
 */
#include "../loader/strip.h"
#include "../loader/art.h"

#include <stdio.h>
#include <string.h>

static int failures;

static void expect(const char *version, const char *want_part)
{
    char line[200];
    strip_text(line, sizeof(line), version, 2026);
    int w = strip_width(line);
    int ok = w <= ART_W - 4 && strstr(line, want_part) != NULL;
    printf("  %-26s -> %3d px  %s%s\n", version, w, strstr(line, "\x01 ") + 2,
           ok ? "" : "   FAIL");
    if (!ok)
        failures++;
}

int main(void)
{
    expect("v1.0.0", "VERSION 1.0.0 ");
    expect("v10.12.3", "VERSION 10.12.3 ");
    expect("1444438", "BUILD 1444438 ");
    expect("1444438-dirty", "BUILD 1444438 ");          /* -dirty dropped to fit */
    expect("v1.0.0-3-g1444438-dirty", "BUILD 1.0.0-3 ");
    expect("v1.0.0-3-g1444438", "BUILD 1.0.0-3 ");
    expect("", "BUILD DEV ");
    expect("v1.0.0-and-a-very-long-suffix-indeed-xyz", "VERSION 1.0.0");
    if (failures) {
        printf("test_strip: %d FAILED\n", failures);
        return 1;
    }
    printf("test_strip: all passed\n");
    return 0;
}

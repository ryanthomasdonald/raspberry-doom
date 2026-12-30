/*
 * test_stats.c - the stats overlay's building blocks: /proc parsers, the
 * font's widths, and the panel's size and pixels (run under ASan too).
 */
#include "../platform/stats.h"
#include "../platform/video.h"
#include "../platform/scale.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>
#include <unistd.h>

/* stubs: the real ones live in the audio, music and video modules */
int ra_underruns(void) { return 0; }
void rm_load(double *c, double *a) { *c = 0; *a = 0; }
void rv_get_timing(rv_timing *t) { memset(t, 0, sizeof(*t)); }

static int failures;
#define CHECK(c, ...) do { if (!(c)) { failures++; printf("FAIL: " __VA_ARGS__); printf("\n"); } } while (0)

/* the fan's line, from folders as a Pi 5's kernel has them */
static char fans[] = "/tmp/test_stats.XXXXXX";

static void put(const char *name, const char *text)
{
    char p[96];
    snprintf(p, sizeof(p), "%s/%s", fans, name);
    if (!text) {
        remove(p);
        return;
    }
    FILE *f = fopen(p, "w");
    if (f) {
        fputs(text, f);
        fclose(f);
    }
}

static void fan_is(long temp_mc, const char *want, int want_state)
{
    char out[16] = "";
    int state = 9, r = rst_fan(fans, fans, temp_mc, out, sizeof(out), &state);
    CHECK(want ? r == 1 && !strcmp(out, want) && state == want_state : r == 0,
          "fan at %ld: %d \"%s\" %d, want \"%s\" %d", temp_mc, r, out, state, want ? want : "(no line)",
          want_state);
}

static void test_fan(void)
{
    char p[96];
    if (!mkdtemp(fans))
        return;
    for (int i = 0; i < 2; i++) {
        snprintf(p, sizeof(p), "%s/hwmon%d", fans, i);
        mkdir(p, 0700);
    }
    fan_is(40000, NULL, 0);                     /* a Pi 4 */
    put("status", "disabled");
    fan_is(40000, "NONE", -1);
    put("status", "okay");
    fan_is(40000, "NO DRIVER", 2);
    put("hwmon0/name", "cpu_thermal\n");
    put("hwmon1/name", "pwmfan\n");
    put("hwmon1/pwm1", "0\n");
    put("hwmon1/fan1_input", "0\n");
    fan_is(45000, "OFF", 0);
    fan_is(62000, "OFF", 2);
    put("hwmon1/pwm1", "75\n");
    fan_is(51000, "0 RPM", 1);
    fan_is(65000, "0 RPM", 2);
    put("hwmon1/fan1_input", "2874\n");
    fan_is(51000, "2874 RPM", 0);
    put("hwmon1/fan1_input", NULL);
    fan_is(51000, "29%", 0);
    static const char *const ALL[] = { "status", "hwmon0/name", "hwmon1/name", "hwmon1/pwm1",
                                       "hwmon0", "hwmon1", "" };
    for (unsigned i = 0; i < sizeof(ALL) / sizeof(ALL[0]); i++)
        put(ALL[i], NULL);
}

int main(void)
{
    test_fan();

    /* /proc/stat as a Pi 4 shows it */
    const char *stat =
        "cpu  4705 0 3176 279843 196 0 117 0 0 0\n"
        "cpu0 1200 0 800 70000 50 0 100 0 0 0\n"
        "cpu1 1100 0 790 69900 46 0 10 0 0 0\n"
        "cpu2 1300 0 793 69950 50 0 4 0 0 0\n"
        "cpu3 1105 0 793 69993 50 0 3 0 0 0\n"
        "intr 1234 0 0\nctxt 5678\n";
    uint64_t idle[8];
    int n = rst_parse_stat(stat, idle, 8);
    CHECK(n == 4, "parse_stat: %d cores, want 4", n);
    CHECK(idle[0] == 70000 + 50 && idle[3] == 69993 + 50,
          "parse_stat: cpu0 idle %llu, cpu3 %llu", (unsigned long long)idle[0],
          (unsigned long long)idle[3]);

    const char *mem = "MemTotal:        3884148 kB\nMemFree:         3500000 kB\n"
                      "MemAvailable:    3762000 kB\nBuffers:           10000 kB\n";
    long t = 0, a = 0;
    CHECK(rst_parse_meminfo(mem, &t, &a) == 0 && t == 3884148 && a == 3762000,
          "parse_meminfo: %ld %ld", t, a);
    CHECK(rst_parse_meminfo("nothing here", &t, &a) != 0, "parse_meminfo: accepted junk");

    /* widths: 5 + gap per letter; narrow marks keep their own width */
    CHECK(rst_text_width("FPS") == 17, "width FPS = %d", rst_text_width("FPS"));
    CHECK(rst_text_width("16.7") == 5 + 1 + 5 + 1 + 1 + 1 + 5,
          "width 16.7 = %d", rst_text_width("16.7"));
    CHECK(rst_text_width("52\x01" "C") == 5 + 1 + 5 + 1 + 3 + 1 + 5,
          "width 52 deg C = %d", rst_text_width("52\x01" "C"));

    /* the panel: 13 lines at 3x, the backdrop everywhere, text opaque */
    static uint32_t buf[640 * 640];
    rst_line lines[13];
    const char *labels[13] = { "FPS", "FRAME", "WORST", "RENDER", "SCALE", "VSYNC", "CPU",
                               "TEMP", "LOAD", "RAM", "MUSIC", "AUDIO", "THROTTLE" };
    const char *values[13] = { "60", "16.7 MS", "17.1 MS", "3.1 MS", "0.9 MS", "11.9 MS",
                               "1500 MHZ", "52\x01" "C", "34 12 8 5%", "118/3793MB", "4.2%",
                               "OK", "OK" };
    for (int i = 0; i < 13; i++) {
        lines[i].label = labels[i];
        snprintf(lines[i].value, sizeof(lines[i].value), "%s", values[i]);
        lines[i].colour = 0xffffff;
    }
    int w, h;
    rst_render(buf, 640, 640, lines, 13, NULL, 0, 0, &w, &h);
    int opaque = 0, back = 0, other = 0;
    for (int i = 0; i < w * h; i++) {
        uint32_t a8 = buf[i] >> 24;
        opaque += a8 == 255;
        back += buf[i] == RS_OV_BACKDROP;
        other += a8 != 255 && buf[i] != RS_OV_BACKDROP;
    }
    CHECK(h == (13 * 7 - 2 + 4) * RST_SCALE, "panel height %d", h);
    CHECK(w % RST_SCALE == 0 && w > 200 && w < 300, "panel width %d", w);
    CHECK(opaque % (RST_SCALE * RST_SCALE) == 0 && opaque > 0 && other == 0,
          "panel pixels: %d text, %d backdrop, %d other", opaque, back, other);
    /* a wider minimum is honoured (no jitter) */
    int w2, h2;
    rst_render(buf, 640, 640, lines, 13, NULL, 0, w + 10 * RST_SCALE, &w2, &h2);
    CHECK(w2 > w, "min width ignored: %d vs %d", w2, w);
    printf("panel %dx%d screen pixels: %d text, %d backdrop\n", w, h, opaque, back);

    /* the video lines: smaller (2x2 blocks), a line's gap below the rest */
    rst_line vid[2] = { { "MODE", "1920X1200 59.95HZ", 0xffffff },
                        { "SCALE", "5X6 INTEGER", 0xffffff } };
    int w3, h3;
    rst_render(buf, 640, 640, lines, 13, vid, 2, 0, &w3, &h3);
    CHECK(h3 == h + 7 * RST_SCALE_SMALL + (2 * 7 - 2) * RST_SCALE_SMALL,
          "panel with video lines: height %d (without %d)", h3, h);
    int small_px = 0;
    for (int y = h; y < h3; y++)
        for (int x = 0; x < w3; x++)
            small_px += buf[y * w3 + x] >> 24 == 255;
    CHECK(small_px > 0 && small_px % (RST_SCALE_SMALL * RST_SCALE_SMALL) == 0,
          "video lines: %d text pixels", small_px);

    if (failures) {
        printf("test_stats: %d FAILED\n", failures);
        return 1;
    }
    printf("test_stats: all passed\n");
    return 0;
}

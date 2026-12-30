/*
 * test_chip.c - who puts the picture on the screen (video_drm.c with a
 * pretend display, fakedrm.c): the display chip must show exactly what
 * scale.c does, the stats panel included, and leave to scale.c what it
 * can't do or would blur.
 */
#include "../platform/video.h"

#include <signal.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/wait.h>
#include <unistd.h>

enum { CPU, CHIP, BUFFERED };

static const struct test {
    const char *name, *modes, *fit;
    int high, buffered, want;       /* want: who shows it, with the defaults */
    const char *env, *value;        /* one more setting */
} TESTS[] = {
    { "1920x1200, 4:3", "1920x1200", "aspect", 0, 0, CHIP, NULL, NULL },
    { "1920x1200, square", "1920x1200", "square", 0, 0, CHIP, NULL, NULL },
    { "1080p, square", "1920x1080", "square", 0, 0, CHIP, NULL, NULL },
    { "1080p, 4:3 (blended)", "1920x1080", "aspect", 0, 0, CPU, NULL, NULL },
    { "1600x1200, high, 4:3 (blended)", "1600x1200", "aspect", 1, 0, CPU, NULL, NULL },
    { "1920x1200, high, square", "1920x1200", "square", 1, 0, CHIP, NULL, NULL },
    { "high, buffered, but the chip can", "1920x1200", "square", 1, 1, CHIP, NULL, NULL },
    { "high, buffered", "1920x1200", "aspect", 1, 1, BUFFERED, NULL, NULL },
    { "a portrait panel", "1200x1920", "aspect", 0, 0, CPU, NULL, NULL },
    { "no vsync", "1920x1200", "aspect", 0, 0, CPU, "RDOOM_VSYNC", "0" },
    { "a driver that can't", "1920x1200", "aspect", 0, 0, CPU, "FAKEDRM_NO_SCALE", "1" },
    { "a driver that stops", "1920x1200", "aspect", 0, 0, CPU, "FAKEDRM_REFUSE", "5" },
};
#define N(a) (int)(sizeof(a) / sizeof(a[0]))
#define FRAMES 12

static char dir[] = "/tmp/test_chip.XXXXXX";

/* One run, in a process of its own: FRAMES frames, the last one's screen in
 * `out`. Ends with who showed it. */
static void run(const struct test *t, int chip_off, int true_colour, const char *out)
{
    char path[64], shot[16];
    snprintf(path, sizeof(path), "%s/display", dir);
    fclose(fopen(path, "w"));
    snprintf(shot, sizeof(shot), "%d", FRAMES);
    setenv("RDOOM_DRM_DEVICE", path, 1);
    setenv("FAKEDRM_MODES", t->modes, 1);
    setenv("FAKEDRM_OUT", out, 1);
    setenv("RDOOM_FIT", t->fit, 1);
    if (t->env)
        setenv(t->env, t->value, 1);
    if (chip_off)
        setenv("RDOOM_HW_SCALE", "0", 1);

    const int w = t->high ? 640 : 320, h = t->high ? 400 : 200;
    rv_config cfg;
    rv_default_config(&cfg, w, h);
    cfg.buffered = t->buffered;
    if (rv_init(&cfg) < 0)
        _exit(99);
    rv_info info;
    rv_timing tm;

    static uint8_t frame[640 * 400], pal[768];
    static uint32_t frame32[640 * 400], panel[2][90 * 40];
    for (int f = 1; f <= FRAMES; f++) {
        for (int i = 0; i < 768; i++)
            pal[i] = (uint8_t)(i * 7 + f * 3);
        rv_set_palette(pal);
        for (int i = 0; i < w * h; i++) {
            frame[i] = (uint8_t)(i * 31 + i / w * 5 + f);
            frame32[i] = 0xff000000u | (uint32_t)(i * 2654435u + f);
        }
        /* the panel: comes, changes size and contents, half transparent */
        const int pw = f < 6 ? 60 : 90, ph = f < 6 ? 20 : 40;
        uint32_t *p = panel[f & 1];
        for (int i = 0; i < pw * ph; i++)
            p[i] = i % 7 ? 0x80000000u : 0xff000000u | (uint32_t)(i * f * 911);
        rv_set_overlay(f < 3 || f == 8 || true_colour ? NULL : p, pw, ph);
        if (f == FRAMES)
            setenv("FAKEDRM_SHOT", shot, 1);
        rv_wait_ready();
        if (true_colour)
            rv_present32(frame32);
        else
            rv_present(frame);
    }
    rv_get_info(&info);
    rv_get_timing(&tm);
    const int who = info.hardware ? CHIP : tm.buffered ? BUFFERED : CPU;
    if (t->env && !strcmp(t->env, "RDOOM_VSYNC"))
        _exit(who);             /* (no flips to take a picture at) */
    signal(SIGTERM, SIG_IGN);
    rv_shutdown();              /* (waits for the last frame) */
    _exit(who);
}

static int start(const struct test *t, int chip_off, int true_colour, const char *out)
{
    int st;
    fflush(stdout);
    pid_t pid = fork();
    if (pid == 0) {
        char err[64];
        snprintf(err, sizeof(err), "%s/errors", dir);
        if (!freopen(err, "a", stderr) || !freopen("/dev/null", "w", stdout))
            _exit(98);
        run(t, chip_off, true_colour, out);
    }
    if (waitpid(pid, &st, 0) != pid || !WIFEXITED(st))
        return -1;
    return WEXITSTATUS(st);
}

/* The largest difference of two pictures; -1: not the same size, or missing */
static int differ(const char *a, const char *b)
{
    FILE *fa = fopen(a, "rb"), *fb = fopen(b, "rb");
    int most = fa && fb ? 0 : -1, x, y;
    long n = 0;
    while (most >= 0 && ((x = getc(fa)) != EOF) + ((y = getc(fb)) != EOF)) {
        if (x == EOF || y == EOF)
            most = -1;
        else if (abs(x - y) > most)
            most = abs(x - y);
        n++;
    }
    if (fa)
        fclose(fa);
    if (fb)
        fclose(fb);
    return n < 1000 ? -1 : most;
}

int main(void)
{
    static const char *const WHO[] = { "scale.c", "the chip", "the presenter" };
    int failures = 0;
    if (!mkdtemp(dir))
        return 1;
    for (int i = 0; i < N(TESTS); i++)
        for (int true_colour = 0; true_colour < 2; true_colour++) {
            const struct test *t = &TESTS[i];
            char a[64], b[64];
            snprintf(a, sizeof(a), "%s/a.ppm", dir);
            snprintf(b, sizeof(b), "%s/b.ppm", dir);
            remove(a);
            remove(b);
            int who = start(t, 0, true_colour, a), other = start(t, 1, true_colour, b);
            int d = t->env && !strcmp(t->env, "RDOOM_VSYNC") ? 0 : differ(a, b);
            /* (1: how a half transparent pixel is rounded) */
            int ok = who == t->want && (other == CPU || other == BUFFERED) && d >= 0 && d <= 1;
            if (!ok) {
                printf("FAIL %s%s: %s (%d), want %s; difference %d\n", t->name,
                       true_colour ? ", true colour" : "", who >= 0 && who < 3 ? WHO[who] : "?", who,
                       WHO[t->want], d);
                failures++;
            }
        }
    char path[64], line[256];
    snprintf(path, sizeof(path), "%s/errors", dir);
    FILE *f = fopen(path, "r");
    while (f && fgets(line, sizeof(line), f))
        if (strstr(line, "WRONG") || strstr(line, "rror")) {
            printf("FAIL %s", line);
            failures++;
        }
    if (f)
        fclose(f);
    static const char *const FILES[] = { "a.ppm", "b.ppm", "display", "errors" };
    for (int i = 0; i < N(FILES); i++) {
        snprintf(path, sizeof(path), "%s/%s", dir, FILES[i]);
        remove(path);
    }
    rmdir(dir);
    if (failures) {
        printf("test_chip: %d FAILED\n", failures);
        return 1;
    }
    printf("test_chip: all passed\n");
    return 0;
}

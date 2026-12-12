/*
 * test_pq.c - present_queue: frames arrive whole and in order, the
 * caller's buffers are free to reuse at once, and drawing and presenting
 * overlap (a frame costs the longer of the two, not their sum).
 */
#include "present_queue.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>

#define W 64
#define H 40

static int fails;
#define CHECK(c, ...) do { if (!(c)) { fails++; printf("FAIL: " __VA_ARGS__); printf("\n"); } } while (0)

static int shown, next_expected, bad_frames, ov_bad;
static int present_ms;

static double now_s(void)
{
    struct timespec t;
    clock_gettime(CLOCK_MONOTONIC, &t);
    return t.tv_sec + t.tv_nsec * 1e-9;
}

static void busy_ms(int ms)
{
    double end = now_s() + ms / 1000.0;
    while (now_s() < end)
        ;
}

/* Frame k: every byte k & 255, palette entry 0 = k, overlay pixel = k. */
static void show(const uint8_t *src, const uint32_t pal[256],
                 const uint32_t *ov, int ow, int oh)
{
    int k = (int)pal[0];
    if (k != next_expected)
        bad_frames++;
    next_expected = k + 1;
    for (int i = 0; i < W * H; i++)
        if (src[i] != (uint8_t)k) {
            bad_frames++;
            break;
        }
    if (!ov || ow != 4 || oh != 2 || ov[7] != (uint32_t)k)
        ov_bad++;
    if (present_ms)
        busy_ms(present_ms);
    shown++;
}

/* n frames, each drawn in draw_ms; seconds per frame */
static double run(int n, int draw_ms)
{
    uint8_t src[W * H];
    uint32_t pal[256] = { 0 }, ov[8];
    double t0 = now_s();
    for (int k = 0; k < n; k++) {
        if (draw_ms)
            busy_ms(draw_ms);
        memset(src, k & 255, sizeof(src));
        pal[0] = (uint32_t)k;
        for (int i = 0; i < 8; i++)
            ov[i] = (uint32_t)k;
        pq_submit(src, pal, ov, 4, 2);
        /* the caller's buffers are its own again: scribble on them */
        memset(src, 0xee, sizeof(src));
        pal[0] = 0xdeadbeef;
        ov[7] = 0xdeadbeef;
    }
    pq_drain();
    return (now_s() - t0) / n;
}

int main(void)
{
    CHECK(pq_start(show, W, H) == 0, "pq_start");

    /* order and contents, no delays */
    run(500, 0);
    CHECK(shown == 500, "%d of 500 frames shown", shown);
    CHECK(bad_frames == 0, "%d frames out of order or torn", bad_frames);
    CHECK(ov_bad == 0, "%d overlays wrong", ov_bad);

    /* overlap: drawing 12 ms, presenting 6 ms -> ~12 ms a frame, not 18 */
    shown = 0;
    next_expected = 0;
    present_ms = 6;
    double per = run(40, 12);
    printf("draw 12 ms + present 6 ms: %.1f ms a frame (unbuffered would be 18)\n",
           per * 1000);
    CHECK(per < 0.0155, "no overlap: %.1f ms a frame", per * 1000);
    CHECK(shown == 40 && bad_frames == 0, "overlap run: %d shown, %d bad", shown, bad_frames);

    /* presenting slower than drawing: the caller is held to the presenter */
    shown = 0;
    next_expected = 0;
    present_ms = 10;
    per = run(30, 2);
    printf("draw 2 ms + present 10 ms: %.1f ms a frame (held to the presenter)\n",
           per * 1000);
    CHECK(per > 0.0095, "the caller ran ahead: %.1f ms a frame", per * 1000);
    CHECK(pq_wait_time() > 0.1, "waits not counted (%.3f s)", pq_wait_time());

    pq_stop();
    CHECK(!pq_running(), "still running after pq_stop");
    if (fails) {
        printf("%d present_queue check(s) failed\n", fails);
        return 1;
    }
    printf("present_queue: all checks passed\n");
    return 0;
}

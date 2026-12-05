/*
 * rdoom-display-test - phase-1 bring-up tool.
 *
 * Renders a 320x200 8-bit test pattern through exactly the same scaler,
 * DRM output and evdev input code the DOOM port will use, so the board,
 * panel, rotation, integer scaling and USB input can be verified before
 * the engine is involved.
 *
 * What to look for on the panel:
 *   - The arrow at the top points UP and "TOP" reads left-to-right.
 *     If not, set RDOOM_ROTATE=270 (or 90/180) in /boot/rdoom.env.
 *   - Corner blocks: red top-left, green top-right, blue bottom-left,
 *     yellow bottom-right.
 *   - The checkerboard and 1px grid are perfectly sharp, every cell the
 *     same size: no blur and no uneven rows means integer scaling works.
 *   - The white frame is the 320x200 image edge; black bars either side.
 *   - Mouse or arrow keys move the cursor, mouse buttons recolour it,
 *     key presses show up on the bottom line. ESC quits.
 */
#include <linux/input-event-codes.h>
#include <signal.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>

#include "../platform/input.h"
#include "../platform/video.h"

#define W 320
#define H 200

/* palette indices */
enum { C_BLACK, C_WHITE, C_RED, C_GREEN, C_BLUE, C_YELLOW, C_GREY, C_DARK,
       C_CYAN, C_MAGENTA, C_ORANGE, C_RAMP = 16 /* 16..255: colour ramp */ };

static uint8_t fb[W * H];
static volatile sig_atomic_t quit;

static void on_signal(int s) { (void)s; quit = 1; }

/* ---- tiny 5x7 font: digits, capitals and a few symbols ---------------- */
static const char FONT_CHARS[] =
    "0123456789ABCDEFGHIJKLMNOPQRSTUVWXYZ:.x-/=%()";
static const uint8_t FONT[][7] = {
    {14,17,19,21,25,17,14},{4,12,4,4,4,4,14},{14,17,1,2,4,8,31},
    {31,2,4,2,1,17,14},{2,6,10,18,31,2,2},{31,16,30,1,1,17,14},
    {6,8,16,30,17,17,14},{31,1,2,4,8,8,8},{14,17,17,14,17,17,14},
    {14,17,17,15,1,2,12},                                       /* 0-9 */
    {14,17,17,31,17,17,17},{30,17,17,30,17,17,30},{14,17,16,16,16,17,14},
    {28,18,17,17,17,18,28},{31,16,16,30,16,16,31},{31,16,16,30,16,16,16},
    {14,17,16,23,17,17,15},{17,17,17,31,17,17,17},{14,4,4,4,4,4,14},
    {7,2,2,2,2,18,12},{17,18,20,24,20,18,17},{16,16,16,16,16,16,31},
    {17,27,21,21,17,17,17},{17,17,25,21,19,17,17},{14,17,17,17,17,17,14},
    {30,17,17,30,16,16,16},{14,17,17,17,21,18,13},{30,17,17,30,20,18,17},
    {15,16,16,14,1,1,30},{31,4,4,4,4,4,4},{17,17,17,17,17,17,14},
    {17,17,17,17,17,10,4},{17,17,17,21,21,21,10},{17,17,10,4,10,17,17},
    {17,17,10,4,4,4,4},{31,1,2,4,8,16,31},                      /* A-Z */
    {0,12,12,0,12,12,0},{0,0,0,0,0,12,12},{0,0,17,10,4,10,17},
    {0,0,0,31,0,0,0},{1,2,2,4,8,8,16},{0,0,31,0,31,0,0},
    {24,25,2,4,8,19,3},{2,4,8,8,8,4,2},{8,4,2,2,2,4,8},
};

static void put(int x, int y, uint8_t c)
{
    if (x >= 0 && x < W && y >= 0 && y < H)
        fb[y * W + x] = c;
}

static void rect(int x, int y, int w, int h, uint8_t c)
{
    for (int j = y; j < y + h; j++)
        for (int i = x; i < x + w; i++)
            put(i, j, c);
}

static void text(int x, int y, const char *s, uint8_t c)
{
    for (; *s; s++, x += 6) {
        const char *p = strchr(FONT_CHARS, *s);
        if (!p || *s == '\0')
            continue; /* unknown chars (incl. space) render blank */
        const uint8_t *g = FONT[p - FONT_CHARS];
        for (int row = 0; row < 7; row++)
            for (int col = 0; col < 5; col++)
                if (g[row] & (16 >> col))
                    put(x + col, y + row, c);
    }
}

static void make_palette(uint8_t pal[768])
{
    static const uint8_t base[][3] = {
        {0,0,0},{255,255,255},{255,0,0},{0,255,0},{0,0,255},{255,255,0},
        {128,128,128},{40,40,40},{0,255,255},{255,0,255},{255,128,0},
    };
    memset(pal, 0, 768);
    memcpy(pal, base, sizeof(base));
    for (int i = C_RAMP; i < 256; i++) { /* hue ramp across 240 entries */
        int t = (i - C_RAMP) * 6 * 256 / 240, seg = t / 256, f = t % 256;
        uint8_t r = 0, g = 0, b = 0;
        switch (seg) {
        case 0: r = 255; g = f; break;
        case 1: r = 255 - f; g = 255; break;
        case 2: g = 255; b = f; break;
        case 3: g = 255 - f; b = 255; break;
        case 4: r = f; b = 255; break;
        default: r = 255; b = 255 - f; break;
        }
        pal[i * 3] = r; pal[i * 3 + 1] = g; pal[i * 3 + 2] = b;
    }
}

static void draw_static(const rv_info *vi)
{
    memset(fb, C_DARK, sizeof(fb));

    /* 1px grid every 10 pixels */
    for (int y = 0; y < H; y += 10)
        for (int x = 0; x < W; x++)
            put(x, y, C_GREY);
    for (int x = 0; x < W; x += 10)
        for (int y = 0; y < H; y++)
            put(x, y, C_GREY);

    /* white frame on the very edge of the 320x200 image */
    rect(0, 0, W, 1, C_WHITE); rect(0, H - 1, W, 1, C_WHITE);
    rect(0, 0, 1, H, C_WHITE); rect(W - 1, 0, 1, H, C_WHITE);

    /* orientation corners */
    rect(1, 1, 20, 20, C_RED);
    rect(W - 21, 1, 20, 20, C_GREEN);
    rect(1, H - 21, 20, 20, C_BLUE);
    rect(W - 21, H - 21, 20, 20, C_YELLOW);

    /* "up" arrow + label */
    for (int i = 0; i < 12; i++)
        rect(W / 2 - i, 4 + i, 2 * i + 1, 1, C_WHITE);
    rect(W / 2 - 3, 16, 7, 12, C_WHITE);
    text(W / 2 + 12, 8, "TOP", C_WHITE);

    /* 1-pixel checkerboard: any filtering would turn this grey/blurry */
    for (int y = 40; y < 80; y++)
        for (int x = 30; x < 90; x++)
            put(x, y, ((x ^ y) & 1) ? C_WHITE : C_BLACK);
    /* 2-pixel stripes, horizontal and vertical */
    for (int y = 40; y < 80; y++)
        for (int x = 100; x < 140; x++)
            put(x, y, (x / 2) & 1 ? C_WHITE : C_BLACK);
    for (int y = 40; y < 80; y++)
        for (int x = 150; x < 190; x++)
            put(x, y, (y / 2) & 1 ? C_WHITE : C_BLACK);

    /* colour ramp: one source column per palette entry */
    for (int i = C_RAMP; i < 256; i++)
        rect(40 + (i - C_RAMP), 90, 1, 16, (uint8_t)i);

    /* a circle: should look round when the 4:3 (5x6) aspect is right */
    for (int y = -25; y <= 25; y++)
        for (int x = -30; x <= 30; x++) {
            /* DOOM's pixels are 1.2x taller than wide, so a circle in
             * screen space is an ellipse 1.2x wider in pixel units. */
            double nx = x / 30.0, ny = y / 25.0, d = nx * nx + ny * ny;
            if (d <= 1.0 && d >= 0.80)
                put(255 + x, 60 + y, C_CYAN);
        }

    char line[64];
    snprintf(line, sizeof(line), "%s %dx%d %dHZ", vi->connector, vi->phys_w,
             vi->phys_h, vi->refresh_hz);
    text(30, 116, line, C_WHITE);
    snprintf(line, sizeof(line), "ROT %d  VIEW %dx%d", vi->rotation,
             vi->log_w, vi->log_h);
    text(30, 126, line, C_WHITE);
    snprintf(line, sizeof(line), "SCALE %dx%d = %dx%d  AT %d.%d",
             vi->scale_x, vi->scale_y, W * vi->scale_x, H * vi->scale_y,
             vi->off_x, vi->off_y);
    text(30, 136, line, C_WHITE);
}

static double now(void)
{
    struct timespec ts;
    clock_gettime(CLOCK_MONOTONIC, &ts);
    return ts.tv_sec + ts.tv_nsec / 1e9;
}

int main(void)
{
    signal(SIGINT, on_signal);
    signal(SIGTERM, on_signal);

    rv_config cfg;
    rv_default_config(&cfg, W, H);
    if (rv_init(&cfg) < 0)
        return 1;
    ri_init();

    rv_info vi;
    rv_get_info(&vi);
    printf("display-test: %s %dx%d@%d, rotation %d, view %dx%d, "
           "scale %.2fx%.2f%s -> %dx%d at (%d,%d)\n",
           vi.connector, vi.phys_w, vi.phys_h, vi.refresh_hz, vi.rotation,
           vi.log_w, vi.log_h, (double)vi.img_w / W, (double)vi.img_h / H,
           vi.filtered ? " (area-filtered)" : "", vi.img_w, vi.img_h,
           vi.off_x, vi.off_y);
    fflush(stdout);

    uint8_t pal[768];
    make_palette(pal);
    rv_set_palette(pal);

    static uint8_t base[W * H];
    draw_static(&vi);
    memcpy(base, fb, sizeof(fb));

    int cx = 250, cy = 150, ccol = C_ORANGE, frames = 0;
    char last_key[32] = "PRESS KEYS - ESC QUITS";
    double t0 = now(), fps = 0;

    while (!quit) {
        ri_event ev;
        while (ri_poll(&ev)) {
            switch (ev.type) {
            case RI_KEY_DOWN:
            case RI_KEY_REPEAT:
                if (ev.code == KEY_ESC)
                    quit = 1;
                if (ev.code == KEY_LEFT)  cx -= 2;
                if (ev.code == KEY_RIGHT) cx += 2;
                if (ev.code == KEY_UP)    cy -= 2;
                if (ev.code == KEY_DOWN)  cy += 2;
                snprintf(last_key, sizeof(last_key), "KEY %d", ev.code);
                break;
            case RI_MOUSE_MOTION:
                cx += ev.dx / 2;
                cy += ev.dy / 2;
                break;
            case RI_MOUSE_BUTTON:
                if (ev.value) {
                    ccol = ev.code == BTN_LEFT ? C_RED
                         : ev.code == BTN_RIGHT ? C_GREEN : C_MAGENTA;
                    snprintf(last_key, sizeof(last_key), "MOUSE BUTTON %d",
                             ev.code);
                }
                break;
            case RI_MOUSE_WHEEL:
                snprintf(last_key, sizeof(last_key), "WHEEL %d", ev.value);
                break;
            default:
                break;
            }
        }
        if (cx < 4) cx = 4;
        if (cx > W - 5) cx = W - 5;
        if (cy < 4) cy = 4;
        if (cy > H - 5) cy = H - 5;

        memcpy(fb, base, sizeof(fb));
        rect(cx - 3, cy - 3, 7, 7, (uint8_t)ccol);
        text(30, 150, last_key, C_YELLOW);
        char line[48];
        snprintf(line, sizeof(line), "%d INPUT DEVS  %.1f FPS",
                 ri_device_count(), fps);
        text(30, 160, line, C_YELLOW);
        /* moving bar: tearing or dropped frames are easy to spot */
        rect(30 + (frames * 2) % (W - 70), 175, 10, 6, C_MAGENTA);

        rv_present(fb);
        frames++;
        double t = now();
        if (t - t0 >= 1.0) {
            fps = frames / (t - t0);
            frames = 0;
            t0 = t;
        }
    }

    ri_shutdown();
    rv_shutdown();
    return 0;
}

/*
 * test_art.c - the loader's menu lettering, cut out of the WAD's menu
 * pictures, must be free of strays: every outline pixel (palette 191)
 * touches its own letter's fill, and every letter has ink in its first and
 * last column (letters overlap by one shared outline column). Also checks
 * that the menu words can be drawn, B included (assembled from P and D).
 */
#include "../loader/art.h"

#include <stdio.h>
#include <string.h>

static int failures;
#define CHECK(c, ...) do { if (!(c)) { failures++; printf("FAIL: " __VA_ARGS__); printf("\n"); } } while (0)

static void check_glyph(const art_pic *p, const char *size, int ch)
{
    if (!p->px)
        return;
    int w = p->w, h = p->h, strays = 0, left = 0, right = 0;
    for (int y = 0; y < h; y++) {
        left |= p->px[y * w] >= 0;
        right |= p->px[y * w + w - 1] >= 0;
        for (int x = 0; x < w; x++) {
            if (p->px[y * w + x] != 191)
                continue;
            int touch = 0;
            for (int dy = -1; dy <= 1; dy++)
                for (int dx = -1; dx <= 1; dx++) {
                    int xx = x + dx, yy = y + dy;
                    if (xx >= 0 && yy >= 0 && xx < w && yy < h) {
                        int v = p->px[yy * w + xx];
                        touch |= v >= 0 && v != 191;
                    }
                }
            strays += !touch;
        }
    }
    CHECK(strays == 0, "%s '%c': %d stray outline pixel(s)", size, ch, strays);
    CHECK(left && right, "%s '%c': empty edge column", size, ch);
}

int main(int argc, char **argv)
{
    const char *path = argc > 1 ? argv[1] : "../WADs/doom1.wad";
    wad_file w;
    art_set a;
    if (wad_open(&w, path)) {
        printf("(skipped: no %s)\n", path);
        return 0;
    }
    CHECK(art_load(&a, &w) == 0, "art_load");
    int n = 0;
    for (int c = 33; c < 128; c++) {
        check_glyph(&a.big[c], "big", c);
        check_glyph(&a.small[c], "small", c);
        n += !!a.big[c].px;
    }
    const char *words[] = { "WADs", "Options", "Video", "Audio", "Bindings" };
    static uint32_t fb[ART_W * ART_H];
    for (int i = 0; i < 5; i++) {
        for (const char *s = words[i]; *s; s++) {
            int c = (unsigned char)*s;
            const art_pic *g = c >= 'a' ? &a.small[c - 32] : &a.big[c];
            CHECK(g->px != NULL, "no glyph for '%c' in \"%s\"", c, words[i]);
        }
        int x = art_big_text(&a, fb, 10, 20 + 16 * i, words[i], 1.0f);
        CHECK(x - 10 == art_big_width(&a, words[i]) - 1, "width of \"%s\"", words[i]);
    }
    CHECK(a.big['B'].h > a.small['B'].h, "tall B");

    /* HUD font: short characters sit on the line via their patch offsets
     * (a "." drawn at the top of the line looked like half a colon) */
    {
        static uint32_t f2[ART_W * ART_H];
        const int y0 = 50;
        memset(f2, 0, sizeof(f2));
        art_small_text(&a, f2, 10, y0, "A.", 1.0f);
        int ytopA = -1, ytopDot = -1, ybotA = -1, ybotDot = -1;
        int xdot = 10 + a.hu['A'].w;
        for (int y = 0; y < ART_H; y++)
            for (int x = 0; x < ART_W; x++) {
                if (!f2[y * ART_W + x])
                    continue;
                int *top = x < xdot ? &ytopA : &ytopDot, *bot = x < xdot ? &ybotA : &ybotDot;
                if (*top < 0) *top = y;
                *bot = y;
            }
        CHECK(ytopA == y0, "HUD 'A' top at %d, want %d", ytopA, y0);
        CHECK(ybotDot == ybotA, "HUD '.' bottom row %d, 'A' bottom row %d", ybotDot, ybotA);
        CHECK(ytopDot > y0 + 2, "HUD '.' drawn at the top of the line (row %d)", ytopDot);
    }
    art_free(&a);
    wad_close(&w);
    if (failures) {
        printf("test_art: %d FAILED\n", failures);
        return 1;
    }
    printf("test_art: %d letters clean, menu words drawable\n", n);
    return 0;
}

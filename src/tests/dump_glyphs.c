/* dump_glyphs - print the loader's menu letters as text: '.' transparent,
 * '#' outline (191), letters for fill. For inspecting the cuts. */
#include "../loader/art.h"
#include <stdio.h>
#include <string.h>

static void show(const art_pic *p, const char *what, int c)
{
    if (!p->px)
        return;
    printf("%s '%c' %dx%d\n", what, c, p->w, p->h);
    for (int y = 0; y < p->h; y++) {
        for (int x = 0; x < p->w; x++) {
            int v = p->px[y * p->w + x];
            putchar(v < 0 ? '.' : v == 191 ? '#' : 'a' + (v % 26));
        }
        putchar('\n');
    }
}

/* argv[3]: also write a PPM sheet: tall capitals A-Z on the top row,
 * small letters below, each on a grey tile, zoomed 8x */
static void sheet(const art_set *a, const char *out)
{
    const int Z = 8, cell = 20, cols = 26, W = cols * cell * Z, H = 2 * cell * Z;
    static uint32_t img[26 * 20 * 8 * 2 * 20 * 8];
    for (int i = 0; i < W * H; i++)
        img[i] = 0xff303830;
    for (int row = 0; row < 2; row++)
        for (int c = 0; c < 26; c++) {
            const art_pic *p = row ? &a->small['A' + c] : &a->big['A' + c];
            for (int y = 0; y < cell; y++)              /* tile */
                for (int x = 0; x < cell; x++)
                    if (((x + y) & 1) == 0)
                        for (int yy = 0; yy < Z; yy++)
                            for (int xx = 0; xx < Z; xx++)
                                img[((row * cell + y) * Z + yy) * W + (c * cell + x) * Z + xx] = 0xff3c463c;
            if (!p->px)
                continue;
            int ox = c * cell + 1, oy = row * cell + (cell - 1 - p->h);
            for (int y = 0; y < p->h; y++)
                for (int x = 0; x < p->w; x++) {
                    int v = p->px[y * p->w + x];
                    if (v < 0)
                        continue;
                    for (int yy = 0; yy < Z - 1; yy++)
                        for (int xx = 0; xx < Z - 1; xx++)
                            img[((oy + y) * Z + yy) * W + (ox + x) * Z + xx] = a->pal[v];
                }
        }
    FILE *f = fopen(out, "wb");
    fprintf(f, "P6\n%d %d\n255\n", W, H);
    for (int i = 0; i < W * H; i++) {
        unsigned char rgb[3] = { img[i] >> 16, img[i] >> 8, img[i] };
        fwrite(rgb, 1, 3, f);
    }
    fclose(f);
}

int main(int argc, char **argv)
{
    wad_file w;
    art_set a;
    if (argc < 3 || wad_open(&w, argv[1]) || art_load(&a, &w))
        return 1;
    if (argc > 3)
        sheet(&a, argv[3]);
    for (const char *s = argv[2]; *s; s++) {
        int c = (unsigned char)*s;
        if (c >= 'a' && c <= 'z')
            show(&a.small[c - 32], "small", c - 32);
        else
            show(&a.big[c], "big", c);
    }
    return 0;
}

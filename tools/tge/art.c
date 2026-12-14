/*
 * art.c - TGE's art in DOOM's terms (art.h).
 */
#include "art.h"

#include <stdlib.h>
#include <string.h>

#define BINS (64 * 64 * 64)     /* the histogram: 6 bits a channel */

static uint64_t *hist;          /* weight per bin */
static uint8_t pal[768];        /* the palette made */
static int16_t *near;           /* nearest index per bin (-1: not yet) */

static int bin(int r, int g, int b)
{
    return (r >> 2) << 12 | (g >> 2) << 6 | (b >> 2);
}

void art_count(const uint8_t *rgba, size_t n, int weight)
{
    if (!hist && !(hist = calloc(BINS, sizeof(*hist))))
        return;
    for (size_t i = 0; i < n; i++, rgba += 4)
        if (rgba[3] >= 128)
            hist[bin(rgba[0], rgba[1], rgba[2])] += (uint64_t)weight;
}

void art_count_indexed(const uint8_t *px, size_t n, const uint8_t doompal[768], int weight)
{
    if (!hist && !(hist = calloc(BINS, sizeof(*hist))))
        return;
    for (size_t i = 0; i < n; i++) {
        const uint8_t *c = doompal + 3 * px[i];
        hist[bin(c[0], c[1], c[2])] += (uint64_t)weight;
    }
}

/* ---- median cut ---- */

typedef struct {
    int *bins, n;               /* its bins (a slice of one array) */
    uint64_t weight;
    int lo[3], hi[3];           /* its extent per channel (in bins) */
} box;

static int chan(int b, int c)
{
    return b >> (12 - 6 * c) & 63;
}

static void measure(box *x)
{
    x->weight = 0;
    for (int c = 0; c < 3; c++)
        x->lo[c] = 63, x->hi[c] = 0;
    for (int i = 0; i < x->n; i++) {
        int b = x->bins[i];
        x->weight += hist[b];
        for (int c = 0; c < 3; c++) {
            int v = chan(b, c);
            if (v < x->lo[c]) x->lo[c] = v;
            if (v > x->hi[c]) x->hi[c] = v;
        }
    }
}

static int sort_chan;
static int by_chan(const void *a, const void *b)
{
    return chan(*(const int *)a, sort_chan) - chan(*(const int *)b, sort_chan);
}

static int perceptual(int c)    /* green counts most, blue least */
{
    static const int w[3] = { 3, 4, 2 };
    return w[c];
}

static int dist(const uint8_t *a, int r, int g, int b)
{
    int dr = a[0] - r, dg = a[1] - g, db = a[2] - b;
    return 3 * dr * dr + 4 * dg * dg + 2 * db * db;
}

typedef struct { int d; short a, b; } pair;

static int by_dist(const void *x, const void *y)
{
    int a = ((const pair *)x)->d, b = ((const pair *)y)->d;
    return (a > b) - (a < b);
}

void art_build(const uint8_t doompal[768])
{
    int nb = 0, *all = malloc(sizeof(int) * BINS);
    for (int b = 0; hist && b < BINS; b++)
        if (hist[b])
            all[nb++] = b;
    box boxes[256];
    int n = 1;
    boxes[0].bins = all, boxes[0].n = nb;
    measure(&boxes[0]);
    while (n < 256) {
        /* split the box with the most weight times extent */
        int best = -1;
        double score = 0;
        for (int i = 0; i < n; i++) {
            if (boxes[i].n < 2)
                continue;
            int ext = 0;
            for (int c = 0; c < 3; c++) {
                int e = (boxes[i].hi[c] - boxes[i].lo[c]) * perceptual(c);
                if (e > ext) ext = e;
            }
            double s = (double)boxes[i].weight * ext;
            if (s > score)
                score = s, best = i;
        }
        if (best < 0)
            break;
        box *x = &boxes[best];
        int c = 0, ext = -1;
        for (int k = 0; k < 3; k++) {
            int e = (x->hi[k] - x->lo[k]) * perceptual(k);
            if (e > ext) ext = e, c = k;
        }
        sort_chan = c;
        qsort(x->bins, (size_t)x->n, sizeof(int), by_chan);
        uint64_t half = x->weight / 2, acc = 0;
        int cut = 1;
        for (int i = 0; i < x->n - 1; i++) {
            acc += hist[x->bins[i]];
            cut = i + 1;
            if (acc >= half)
                break;
        }
        box *y = &boxes[n++];
        y->bins = x->bins + cut, y->n = x->n - cut;
        x->n = cut;
        measure(x);
        measure(y);
    }
    /* each box's colour: its weighted mean */
    uint8_t made[256][3];
    int nm = 0;
    for (int i = 0; i < n; i++) {
        double s[3] = { 0, 0, 0 }, w = 0;
        for (int k = 0; k < boxes[i].n; k++) {
            int b = boxes[i].bins[k];
            for (int c = 0; c < 3; c++)
                s[c] += (double)hist[b] * (chan(b, c) * 4 + 2);
            w += (double)hist[b];
        }
        if (w <= 0)
            continue;
        for (int c = 0; c < 3; c++)
            made[nm][c] = (uint8_t)(s[c] / w + 0.5);
        nm++;
    }
    free(all);
    /* too few colours (a small picture): DOOM's fill the rest */
    for (int i = 0; nm < 256; i++, nm++)
        memcpy(made[nm], doompal + 3 * i, 3);
    /* each at the free DOOM index nearest it: the closest pairs first */
    pair *p = malloc(sizeof(pair) * 256 * 256);
    for (int a = 0; a < 256; a++)
        for (int b = 0; b < 256; b++) {
            p[a * 256 + b].d = dist(doompal + 3 * b, made[a][0], made[a][1], made[a][2]);
            p[a * 256 + b].a = (short)a, p[a * 256 + b].b = (short)b;
        }
    qsort(p, 256 * 256, sizeof(pair), by_dist);
    char useda[256] = { 0 }, usedb[256] = { 0 };
    for (int i = 0; i < 256 * 256; i++)
        if (!useda[p[i].a] && !usedb[p[i].b]) {
            useda[p[i].a] = usedb[p[i].b] = 1;
            memcpy(pal + 3 * p[i].b, made[p[i].a], 3);
        }
    free(p);
    free(near);
    near = malloc(sizeof(*near) * BINS);
    memset(near, 0xff, sizeof(*near) * BINS);
}

int art_nearest(int r, int g, int b)
{
    int k = bin(r, g, b);
    if (near && near[k] >= 0)
        return near[k];
    int best = 0, bd = 1 << 30;
    for (int i = 0; i < 256; i++) {
        int d = dist(pal + 3 * i, r, g, b);
        if (d < bd)
            bd = d, best = i;
    }
    if (near)
        near[k] = (int16_t)best;
    return best;
}

/* ---- the lumps ---- */

void art_playpal(uint8_t out[14 * 768])
{
    /* 0: the palette; 1-8: pain (to red); 9-12: pickups (to gold); 13:
     * the radiation suit (to green). As DOOM's. */
    static const int to[14][3] = {
        { 0, 0, 0 }, { 255, 0, 0 }, { 255, 0, 0 }, { 255, 0, 0 }, { 255, 0, 0 },
        { 255, 0, 0 }, { 255, 0, 0 }, { 255, 0, 0 }, { 255, 0, 0 },
        { 215, 186, 69 }, { 215, 186, 69 }, { 215, 186, 69 }, { 215, 186, 69 },
        { 0, 256, 0 } };
    for (int p = 0; p < 14; p++) {
        double f = p == 0 ? 0 : p <= 8 ? p / 9.0 : p <= 12 ? (p - 8) * 0.125 : 0.125;
        for (int i = 0; i < 768; i++) {
            double v = pal[i] + (to[p][i % 3] - pal[i]) * f;
            out[p * 768 + i] = (uint8_t)(v > 255 ? 255 : v + 0.5);
        }
    }
}

void art_colormap(uint8_t out[34 * 256])
{
    for (int l = 0; l < 32; l++) {
        double f = (32 - l) / 32.0;
        for (int i = 0; i < 256; i++)
            out[l * 256 + i] = (uint8_t)art_nearest((int)(pal[3 * i] * f + 0.5),
                                                     (int)(pal[3 * i + 1] * f + 0.5),
                                                     (int)(pal[3 * i + 2] * f + 0.5));
    }
    for (int i = 0; i < 256; i++) {     /* 32: invulnerability, inverted grey */
        int y = (pal[3 * i] * 3 + pal[3 * i + 1] * 6 + pal[3 * i + 2]) / 10;
        out[32 * 256 + i] = (uint8_t)art_nearest(255 - y, 255 - y, 255 - y);
        out[33 * 256 + i] = (uint8_t)art_nearest(0, 0, 0);
    }
}

void art_remap_lut(const uint8_t doompal[768], uint8_t lut[256])
{
    for (int i = 0; i < 256; i++)
        lut[i] = (uint8_t)art_nearest(doompal[3 * i], doompal[3 * i + 1], doompal[3 * i + 2]);
}

static int rd16(const uint8_t *p) { return p[0] | p[1] << 8; }
static uint32_t rd32(const uint8_t *p)
{
    return p[0] | p[1] << 8 | p[2] << 16 | (uint32_t)p[3] << 24;
}

int art_remap_patch(uint8_t *d, size_t len, const uint8_t lut[256])
{
    if (len < 8)
        return -1;
    int w = rd16(d), h = rd16(d + 2);
    if (w <= 0 || w > 4096 || h <= 0 || h > 4096 || len < 8 + 4 * (size_t)w)
        return -1;
    /* check it all first: a lump that isn't a patch stays as it is */
    for (int pass = 0; pass < 2; pass++)
        for (int x = 0; x < w; x++) {
            size_t p = rd32(d + 8 + 4 * x);
            for (;;) {
                if (p >= len)
                    return -1;
                if (d[p] == 0xff)
                    break;
                if (p + 3 > len)
                    return -1;
                int n = d[p + 1];
                if (p + 4 + (size_t)n > len)
                    return -1;
                if (pass)
                    for (int i = 0; i < n; i++)
                        d[p + 3 + i] = lut[d[p + 3 + i]];
                p += 4 + (size_t)n;
            }
        }
    return 0;
}

uint8_t *art_index(const uint8_t *rgba, int w, int h, int scale, uint8_t **mask)
{
    return art_index_to(rgba, w, h, w * scale, h * scale, mask);
}

uint8_t *art_index_to(const uint8_t *rgba, int w, int h, int W, int H, uint8_t **mask)
{
    uint8_t *o = malloc((size_t)W * H), *m = mask ? malloc((size_t)W * H) : NULL;
    if (!o || (mask && !m)) {
        free(o);
        free(m);
        return NULL;
    }
    for (int y = 0; y < H; y++)
        for (int x = 0; x < W; x++) {
            const uint8_t *c = rgba + ((size_t)((long)y * h / H) * w + (long)x * w / W) * 4;
            o[(size_t)y * W + x] = (uint8_t)art_nearest(c[0], c[1], c[2]);
            if (m)
                m[(size_t)y * W + x] = c[3] >= 128;
        }
    if (mask)
        *mask = m;
    return o;
}

uint8_t *art_patch(const uint8_t *px, const uint8_t *mask, int w, int h,
                   int leftoff, int topoff, size_t *len)
{
    /* at most: the header, and per column every pixel in its own post */
    size_t cap = 8 + 4 * (size_t)w + (size_t)w * (5 * (size_t)h + 1), n = 8 + 4 * (size_t)w;
    uint8_t *d = calloc(1, cap);
    if (!d)
        return NULL;
    d[0] = (uint8_t)w, d[1] = (uint8_t)(w >> 8), d[2] = (uint8_t)h, d[3] = (uint8_t)(h >> 8);
    d[4] = (uint8_t)leftoff, d[5] = (uint8_t)(leftoff >> 8);
    d[6] = (uint8_t)topoff, d[7] = (uint8_t)(topoff >> 8);
    for (int x = 0; x < w; x++) {
        uint32_t at = (uint32_t)n;
        memcpy(d + 8 + 4 * x, (uint8_t[4]){ (uint8_t)at, (uint8_t)(at >> 8),
                                            (uint8_t)(at >> 16), (uint8_t)(at >> 24) }, 4);
        int y = 0;
        while (y < h && y <= 254) {
            if (mask && !mask[(size_t)y * w + x]) {
                y++;
                continue;
            }
            /* a post: from y while opaque, at most 128 long (and none
             * may start past row 254: pictures up to 382 rows) */
            int len0 = 0;
            while (y + len0 < h && len0 < 128 && (!mask || mask[(size_t)(y + len0) * w + x]))
                len0++;
            d[n++] = (uint8_t)y;
            d[n++] = (uint8_t)len0;
            d[n++] = px[(size_t)y * w + x];
            for (int i = 0; i < len0; i++)
                d[n++] = px[(size_t)(y + i) * w + x];
            d[n++] = px[(size_t)(y + len0 - 1) * w + x];
            y += len0;
        }
        d[n++] = 0xff;
    }
    *len = n;
    return d;
}

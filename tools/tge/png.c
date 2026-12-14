/*
 * png.c - PNG images as 8-bit RGBA (png.h).
 */
#include "png.h"

#include <stdlib.h>
#include <string.h>
#include <zlib.h>

static uint32_t be32(const uint8_t *p)
{
    return (uint32_t)p[0] << 24 | (uint32_t)p[1] << 16 | (uint32_t)p[2] << 8 | p[3];
}

static int paeth(int a, int b, int c)
{
    int p = a + b - c, pa = abs(p - a), pb = abs(p - b), pc = abs(p - c);
    return pa <= pb && pa <= pc ? a : pb <= pc ? b : c;
}

void image_free(image *img)
{
    free(img->rgba);
    img->rgba = NULL;
}

int png_decode(const uint8_t *d, size_t len, image *img)
{
    static const uint8_t sig[8] = { 0x89, 'P', 'N', 'G', '\r', '\n', 0x1a, '\n' };
    if (len < 8 + 25 || memcmp(d, sig, 8))
        return -1;
    uint32_t w = 0, h = 0;
    int depth = 0, ctype = -1, interlace = 0;
    uint8_t pal[256][4];
    int npal = 0;
    memset(pal, 255, sizeof(pal));
    int trns_grey = -1, trns_rgb[3] = { -1, -1, -1 };
    uint8_t *z = NULL;          /* the IDAT data, joined */
    size_t zlen = 0, zcap = 0;
    size_t p = 8;
    while (p + 12 <= len) {
        uint32_t n = be32(d + p);
        const uint8_t *type = d + p + 4, *c = d + p + 8;
        if (n > len - p - 12)
            break;
        if (!memcmp(type, "IHDR", 4) && n >= 13) {
            w = be32(c), h = be32(c + 4);
            depth = c[8], ctype = c[9], interlace = c[12];
        } else if (!memcmp(type, "PLTE", 4)) {
            npal = (int)(n / 3 > 256 ? 256 : n / 3);
            for (int i = 0; i < npal; i++)
                pal[i][0] = c[3 * i], pal[i][1] = c[3 * i + 1], pal[i][2] = c[3 * i + 2];
        } else if (!memcmp(type, "tRNS", 4)) {
            if (ctype == 3)
                for (uint32_t i = 0; i < n && i < 256; i++)
                    pal[i][3] = c[i];
            else if (ctype == 0 && n >= 2)
                trns_grey = c[0] << 8 | c[1];
            else if (ctype == 2 && n >= 6)
                for (int k = 0; k < 3; k++)
                    trns_rgb[k] = c[2 * k] << 8 | c[2 * k + 1];
        } else if (!memcmp(type, "IDAT", 4)) {
            if (zlen + n > zcap) {
                zcap = (zlen + n) * 2;
                uint8_t *nz = realloc(z, zcap);
                if (!nz) {
                    free(z);
                    return -1;
                }
                z = nz;
            }
            memcpy(z + zlen, c, n);
            zlen += n;
        } else if (!memcmp(type, "IEND", 4))
            break;
        p += 12 + n;
    }
    static const int chans[7] = { 1, 0, 3, 1, 2, 0, 4 };
    if (!z || !w || !h || w > 16384 || h > 16384 || interlace || ctype < 0 || ctype > 6
        || !chans[ctype] || (depth != 8 && depth != 16 && (depth > 8 || ctype == 2 || ctype >= 4))) {
        free(z);
        return -1;
    }
    int bpp = (chans[ctype] * depth + 7) / 8;           /* bytes per pixel, for filters */
    size_t stride = ((size_t)w * chans[ctype] * depth + 7) / 8;
    uLongf rawlen = (uLongf)((stride + 1) * h);
    uint8_t *raw = malloc(rawlen);
    if (!raw || uncompress(raw, &rawlen, z, (uLong)zlen) != Z_OK
        || rawlen != (stride + 1) * h) {
        free(raw);
        free(z);
        return -1;
    }
    free(z);
    /* undo the filters, in place */
    for (uint32_t y = 0; y < h; y++) {
        uint8_t *row = raw + y * (stride + 1), f = row[0], *r = row + 1;
        const uint8_t *up = y ? raw + (y - 1) * (stride + 1) + 1 : NULL;
        for (size_t i = 0; i < stride; i++) {
            int a = i >= (size_t)bpp ? r[i - bpp] : 0, b = up ? up[i] : 0,
                c = up && i >= (size_t)bpp ? up[i - bpp] : 0;
            switch (f) {
              case 1: r[i] += a; break;
              case 2: r[i] += b; break;
              case 3: r[i] += (a + b) / 2; break;
              case 4: r[i] += paeth(a, b, c); break;
              default: break;
            }
        }
    }
    uint8_t *out = malloc((size_t)w * h * 4);
    if (!out) {
        free(raw);
        return -1;
    }
    for (uint32_t y = 0; y < h; y++) {
        const uint8_t *r = raw + y * (stride + 1) + 1;
        for (uint32_t x = 0; x < w; x++) {
            uint8_t *o = out + ((size_t)y * w + x) * 4;
            int s[4] = { 0, 0, 0, 255 }, raw16[4] = { 0 };
            for (int k = 0; k < chans[ctype]; k++) {
                if (depth == 16) {
                    const uint8_t *q = r + ((size_t)x * chans[ctype] + k) * 2;
                    raw16[k] = q[0] << 8 | q[1];
                    s[k] = q[0];
                } else if (depth == 8) {
                    s[k] = raw16[k] = r[(size_t)x * chans[ctype] + k];
                } else {                /* 1, 2, 4 bits: one channel */
                    size_t bit = (size_t)x * depth;
                    int v = r[bit / 8] >> (8 - depth - bit % 8) & ((1 << depth) - 1);
                    raw16[0] = v;
                    s[0] = ctype == 3 ? v : v * 255 / ((1 << depth) - 1);
                }
            }
            switch (ctype) {
              case 0:   /* grey */
                o[0] = o[1] = o[2] = (uint8_t)s[0];
                o[3] = raw16[0] == trns_grey ? 0 : 255;
                break;
              case 2:   /* RGB */
                o[0] = (uint8_t)s[0], o[1] = (uint8_t)s[1], o[2] = (uint8_t)s[2];
                o[3] = raw16[0] == trns_rgb[0] && raw16[1] == trns_rgb[1]
                       && raw16[2] == trns_rgb[2] ? 0 : 255;
                break;
              case 3:   /* palette */
                memcpy(o, pal[s[0] & 255], 4);
                break;
              case 4:   /* grey + alpha */
                o[0] = o[1] = o[2] = (uint8_t)s[0], o[3] = (uint8_t)s[1];
                break;
              default:  /* RGBA */
                for (int k = 0; k < 4; k++)
                    o[k] = (uint8_t)s[k];
                break;
            }
        }
    }
    free(raw);
    img->w = (int)w, img->h = (int)h, img->rgba = out;
    return 0;
}

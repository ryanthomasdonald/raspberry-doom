/*
 * wadout.c - WADs written, and an IWAD's basics (wadout.h).
 */
#include "wadout.h"

#include <stdio.h>
#include <string.h>

/* ---- a WAD in memory ---- */


int write_wad(const char *path, const char *kind, const lump *l, int n)
{
    FILE *f = fopen(path, "wb");
    if (!f)
        return -1;
    size_t pos = 12;
    for (int i = 0; i < n; i++)
        pos += l[i].len;
    uint8_t h[12];
    memcpy(h, kind, 4);
    h[4] = (uint8_t)n, h[5] = (uint8_t)(n >> 8), h[6] = (uint8_t)(n >> 16), h[7] = (uint8_t)(n >> 24);
    h[8] = (uint8_t)pos, h[9] = (uint8_t)(pos >> 8), h[10] = (uint8_t)(pos >> 16), h[11] = (uint8_t)(pos >> 24);
    fwrite(h, 1, 12, f);
    for (int i = 0; i < n; i++)
        if (l[i].len)
            fwrite(l[i].data, 1, l[i].len, f);
    size_t at = 12;
    for (int i = 0; i < n; i++) {
        uint8_t d[16];
        for (int k = 0; k < 4; k++) {
            d[k] = (uint8_t)(at >> (8 * k));
            d[4 + k] = (uint8_t)(l[i].len >> (8 * k));
        }
        memcpy(d + 8, l[i].name, 8);
        fwrite(d, 1, 16, f);
        at += l[i].len;
    }
    return fclose(f);
}

lump L(const char *name, const void *data, size_t len)
{
    lump l;
    memset(l.name, 0, 8);
    memcpy(l.name, name, strlen(name) < 8 ? strlen(name) : 8);
    l.data = data;
    l.len = len;
    return l;
}

/* ---- DOOM's basics: an IWAD's lumps, less its levels and demos ---- */

int is_map_marker(const char *n)
{
    return (n[0] == 'E' && n[1] >= '1' && n[1] <= '9' && n[2] == 'M'
            && n[3] >= '0' && n[3] <= '9' && !n[4])
        || (!strncmp(n, "MAP", 3) && n[3] >= '0' && n[3] <= '9'
            && n[4] >= '0' && n[4] <= '9' && !n[5]);
}

int is_map_lump(const char *n)
{
    static const char *const names[] = {
        "THINGS", "LINEDEFS", "SIDEDEFS", "VERTEXES", "SEGS", "SSECTORS",
        "NODES", "SECTORS", "REJECT", "BLOCKMAP", "BEHAVIOR",
    };
    for (size_t i = 0; i < sizeof(names) / sizeof(*names); i++)
        if (!strcmp(n, names[i]))
            return 1;
    return 0;
}

uint32_t le32(const uint8_t *p)
{
    return p[0] | p[1] << 8 | p[2] << 16 | (uint32_t)p[3] << 24;
}

/* base's lumps to keep, into l (room for its count); their number, or -1
 * if it isn't a DOOM IWAD. Its E1M1 music is left out too (TGE's is
 * added). */
int basics(const uint8_t *d, size_t len, lump *l)
{
    if (len < 12 || memcmp(d, "IWAD", 4))
        return -1;
    uint32_t n = le32(d + 4), o = le32(d + 8);
    if (o > len || n > (len - o) / 16)
        return -1;
    int k = 0, inmap = 0, palette = 0, e1m1 = 0;
    for (uint32_t i = 0; i < n; i++) {
        const uint8_t *e = d + o + 16 * i;
        uint32_t at = le32(e), sz = le32(e + 4);
        char name[9];
        memcpy(name, e + 8, 8);
        name[8] = 0;
        if (at > len || sz > len - at)
            return -1;
        if (is_map_marker(name)) {
            inmap = 1;
            e1m1 |= !strcmp(name, "E1M1");
            continue;
        }
        if (inmap && is_map_lump(name))
            continue;
        inmap = 0;
        if (!strncmp(name, "DEMO", 4) || !strcmp(name, "D_E1M1"))
            continue;
        palette |= !strcmp(name, "PLAYPAL");
        l[k] = L(name, d + at, sz);
        k++;
    }
    return palette && e1m1 ? k : -1;
}


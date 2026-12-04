/*
 * wad.c - see wad.h.
 */
#include "wad.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <strings.h>

static uint32_t rd32(const uint8_t *p)
{
    return p[0] | p[1] << 8 | p[2] << 16 | (uint32_t)p[3] << 24;
}

int wad_kind(const char *path)
{
    char h[4];
    FILE *f = fopen(path, "rb");
    if (!f)
        return 0;
    size_t n = fread(h, 1, 4, f);
    fclose(f);
    if (n != 4)
        return 0;
    return memcmp(h, "IWAD", 4) == 0 ? 1 : memcmp(h, "PWAD", 4) == 0 ? 2 : 0;
}

int wad_read_dir(const char *path, wad_lump **lumps, int *n)
{
    *lumps = NULL;
    *n = 0;
    FILE *f = fopen(path, "rb");
    if (!f)
        return 0;
    uint8_t h[12] = { 0 };
    int kind = 0;
    if (fread(h, 1, 12, f) == 12)
        kind = memcmp(h, "IWAD", 4) == 0 ? 1 : memcmp(h, "PWAD", 4) == 0 ? 2 : 0;
    uint32_t count = rd32(h + 4), dir = rd32(h + 8);
    if (!kind || count > 65536 || dir > 0x7fffffffu ||
        fseek(f, (long)dir, SEEK_SET) != 0) {
        fclose(f);
        return 0;
    }
    uint8_t *raw = malloc(16 * (size_t)count + 1);
    if (!raw || fread(raw, 16, count, f) != count) {
        free(raw);
        fclose(f);
        return 0;
    }
    fclose(f);
    *lumps = calloc(count ? count : 1, sizeof(wad_lump));
    for (uint32_t i = 0; i < count; i++) {
        (*lumps)[i].pos = rd32(raw + 16 * i);
        (*lumps)[i].size = rd32(raw + 16 * i + 4);
        memcpy((*lumps)[i].name, raw + 16 * i + 8, 8);
    }
    free(raw);
    *n = (int)count;
    return kind;
}

int wad_open(wad_file *w, const char *path)
{
    memset(w, 0, sizeof(*w));
    FILE *f = fopen(path, "rb");
    if (!f)
        return -1;
    fseek(f, 0, SEEK_END);
    long size = ftell(f);
    rewind(f);
    if (size < 12) {
        fclose(f);
        return -1;
    }
    w->data = malloc((size_t)size);
    w->size = (size_t)size;
    if (!w->data || fread(w->data, 1, w->size, f) != w->size) {
        fclose(f);
        wad_close(w);
        return -1;
    }
    fclose(f);
    if (memcmp(w->data, "IWAD", 4) && memcmp(w->data, "PWAD", 4)) {
        wad_close(w);
        return -1;
    }
    memcpy(w->kind, w->data, 4);
    uint32_t n = rd32(w->data + 4), dir = rd32(w->data + 8);
    if (dir > w->size || n > (w->size - dir) / 16) {
        wad_close(w);
        return -1;
    }
    w->lumps = calloc(n ? n : 1, sizeof(wad_lump));
    w->nlumps = (int)n;
    for (uint32_t i = 0; i < n; i++) {
        const uint8_t *e = w->data + dir + 16 * i;
        wad_lump *l = &w->lumps[i];
        l->pos = rd32(e);
        l->size = rd32(e + 4);
        memcpy(l->name, e + 8, 8);
        if (l->pos > w->size || l->size > w->size - l->pos)
            l->size = 0;                /* broken entry: treat as empty */
    }
    return 0;
}

void wad_close(wad_file *w)
{
    free(w->data);
    free(w->lumps);
    memset(w, 0, sizeof(*w));
}

const uint8_t *wad_find(const wad_file *w, const char *name, size_t *size)
{
    for (int i = w->nlumps - 1; i >= 0; i--)
        if (strncasecmp(w->lumps[i].name, name, 8) == 0) {
            if (size)
                *size = w->lumps[i].size;
            return w->data + w->lumps[i].pos;
        }
    return NULL;
}

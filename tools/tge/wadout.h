/*
 * wadout.h - a WAD's lumps in memory, written out; DOOM's basics taken
 * from an IWAD (all of it less its levels, demos and E1M1 music).
 */
#ifndef TGE_WADOUT_H
#define TGE_WADOUT_H

#include <stddef.h>
#include <stdint.h>

typedef struct {
    char name[8];
    const uint8_t *data;
    size_t len;
} lump;

lump L(const char *name, const void *data, size_t len);
/* kind "IWAD" or "PWAD"; 0, or -1 */
int  write_wad(const char *path, const char *kind, const lump *l, int n);

int  is_map_marker(const char *n);
int  is_map_lump(const char *n);
uint32_t le32(const uint8_t *p);
/* base's lumps to keep, into l (room for its count); their number, or -1
 * if it isn't a DOOM IWAD */
int  basics(const uint8_t *d, size_t len, lump *l);

#endif

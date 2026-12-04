/*
 * wad.h - minimal read-only WAD access for the loader.
 */
#ifndef RDOOM_WAD_H
#define RDOOM_WAD_H

#include <stddef.h>
#include <stdint.h>

typedef struct {
    char name[9];
    uint32_t pos, size;
} wad_lump;

typedef struct {
    char kind[5];           /* "IWAD" or "PWAD" */
    uint8_t *data;          /* the whole file */
    size_t size;
    wad_lump *lumps;
    int nlumps;
} wad_file;

/* Load a WAD into memory. Returns 0, or -1 (not a readable WAD). */
int  wad_open(wad_file *w, const char *path);
void wad_close(wad_file *w);
/* Lump data and size by name (last match, as DOOM does), or NULL. */
const uint8_t *wad_find(const wad_file *w, const char *name, size_t *size);
/* Just the 4-byte header kind of a file: 1 = IWAD, 2 = PWAD, 0 = neither. */
int  wad_kind(const char *path);
/* Only the header and directory (lump names and sizes), without loading
 * the data: cheap even for big WADs. Returns the kind (1 IWAD, 2 PWAD) and
 * fills *lumps (malloc'd) and *n, or returns 0 (unreadable). */
int  wad_read_dir(const char *path, wad_lump **lumps, int *n);

#endif

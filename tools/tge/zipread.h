/*
 * zipread.h - files out of a zip in memory (GitHub's source zips: one
 * top folder, "doom_tge-<commit>/", then the repository's files).
 */
#ifndef TGE_ZIPREAD_H
#define TGE_ZIPREAD_H

#include <stddef.h>
#include <stdint.h>

typedef struct {
    const uint8_t *data;
    size_t len;
    size_t cdir;        /* the central directory's offset */
    int count;
} zip_t;

/* 0, or -1 if it isn't a zip. `data` must stay valid. */
int zip_open(zip_t *z, const uint8_t *data, size_t len);

/* The file at `path` inside the top folder (e.g. "layouts/level.json"),
 * malloc'd (with a NUL after it), its length in *out_len; NULL if it
 * isn't there or can't be read. */
uint8_t *zip_read(const zip_t *z, const char *path, size_t *out_len);

#endif

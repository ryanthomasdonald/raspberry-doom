/*
 * rdoom-tge - builds DOOM: The Gallery Experience for Raspberry DOOM.
 *
 * Stage 1 (v1.9.0, in progress): TGE's level as a DOOM map and its music,
 * in a PWAD to load over any IWAD:
 *
 *     rdoom-tge doom_tge.zip tge.wad
 *
 * doom_tge.zip: GitHub's source zip of bobatealee/doom_tge at the commit
 * this builder knows (TGE_COMMIT). Later stages fetch it themselves, add
 * the art and DOOM's basics from the card's doom1.wad, and write a game
 * of its own (an IWAD) onto the card.
 */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "json.h"
#include "sha256.h"
#include "tge_map.h"
#include "webm2ogg.h"
#include "zipread.h"

#define TGE_COMMIT "31ff8c0a320aea9e09128ee760d96971a5c745b1"

/* The files this builder reads, and what they must be (TGE at
 * TGE_COMMIT): another version may lay out its level differently. */
static const struct {
    const char *path, *sha256;
} files[] = {
    { "layouts/level.json", NULL },     /* (filled in below) */
    { "music/level.webm", "a5594120831c5e002372bc2fb7e5c60d89d0bc678782a9efa74af07ff84f5a38" },
};

static uint8_t *read_file(const char *path, size_t *len)
{
    FILE *f = fopen(path, "rb");
    if (!f)
        return NULL;
    fseek(f, 0, SEEK_END);
    long n = ftell(f);
    fseek(f, 0, SEEK_SET);
    uint8_t *b = n > 0 ? malloc((size_t)n) : NULL;
    if (!b || fread(b, 1, (size_t)n, f) != (size_t)n) {
        free(b);
        fclose(f);
        return NULL;
    }
    fclose(f);
    *len = (size_t)n;
    return b;
}

/* ---- a WAD in memory ---- */

typedef struct {
    char name[8];
    const uint8_t *data;
    size_t len;
} lump;

static int write_wad(const char *path, const char *kind, const lump *l, int n)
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

static lump L(const char *name, const void *data, size_t len)
{
    lump l;
    memset(l.name, 0, 8);
    memcpy(l.name, name, strlen(name) < 8 ? strlen(name) : 8);
    l.data = data;
    l.len = len;
    return l;
}

int main(int argc, char **argv)
{
    if (argc != 3) {
        fprintf(stderr, "usage: rdoom-tge doom_tge.zip out.wad\n");
        return 2;
    }
    size_t zlen;
    uint8_t *zdata = read_file(argv[1], &zlen);
    zip_t z;
    if (!zdata || zip_open(&z, zdata, zlen)) {
        fprintf(stderr, "rdoom-tge: %s isn't a zip\n", argv[1]);
        return 1;
    }

    /* the music: checked, re-wrapped */
    size_t wlen, olen;
    uint8_t *webm = zip_read(&z, files[1].path, &wlen);
    char h[65];
    if (!webm) {
        fprintf(stderr, "rdoom-tge: %s: no %s in it\n", argv[1], files[1].path);
        return 1;
    }
    sha256_hex(webm, wlen, h);
    if (strcmp(h, files[1].sha256))
        fprintf(stderr, "rdoom-tge: warning: %s isn't the version this builder knows\n",
                files[1].path);
    uint8_t *ogg = webm_to_ogg_opus(webm, wlen, &olen);
    if (!ogg) {
        fprintf(stderr, "rdoom-tge: %s: can't read its Opus audio\n", files[1].path);
        return 1;
    }

    /* the level */
    size_t jlen, err = 0;
    uint8_t *jtext = zip_read(&z, files[0].path, &jlen);
    jnode *level = jtext ? json_parse((const char *)jtext, &err) : NULL;
    if (!level) {
        fprintf(stderr, "rdoom-tge: %s: can't be read (at byte %zu)\n", files[0].path, err);
        return 1;
    }
    tge_map m;
    if (tge_build_map(level, &m))
        return 1;
    printf("rdoom-tge: E1M1: %d sectors, %d lines (%d on doors), %d vertices\n",
           m.sectors_n, m.lines, m.doors, m.vertices);

    lump l[] = {
        L("E1M1", NULL, 0),
        L("THINGS", m.things, m.nthings),
        L("LINEDEFS", m.linedefs, m.nlinedefs),
        L("SIDEDEFS", m.sidedefs, m.nsidedefs),
        L("VERTEXES", m.vertexes, m.nvertexes),
        L("SEGS", NULL, 0), L("SSECTORS", NULL, 0), L("NODES", NULL, 0),
        L("SECTORS", m.sectors, m.nsectors),
        L("REJECT", NULL, 0), L("BLOCKMAP", NULL, 0),
        L("D_E1M1", ogg, olen),
    };
    if (write_wad(argv[2], "PWAD", l, (int)(sizeof(l) / sizeof(*l)))) {
        fprintf(stderr, "rdoom-tge: can't write %s\n", argv[2]);
        return 1;
    }
    printf("rdoom-tge: wrote %s\n", argv[2]);
    tge_free_map(&m);
    json_free(level);
    free(jtext);
    free(ogg);
    free(webm);
    free(zdata);
    return 0;
}

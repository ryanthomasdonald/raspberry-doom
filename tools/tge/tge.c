/*
 * rdoom-tge - builds DOOM: The Gallery Experience for Raspberry DOOM.
 *
 * Stage 1 (v1.9.0, in progress): TGE's level as a DOOM map and its music,
 * in a PWAD to load over any IWAD:
 *
 *     rdoom-tge tge.wad                       (fetches TGE with curl)
 *     rdoom-tge --zip doom_tge.zip tge.wad    (a copy already here)
 *     rdoom-tge --iwad doom1.wad doom_tge.wad (a game of its own)
 *
 * The zip is GitHub's source zip of bobatealee/doom_tge at the commit this
 * builder knows (TGE_COMMIT); a fetched one is kept beside the WAD for the
 * next run. With --iwad, the result is an IWAD: DOOM's basics (palette,
 * textures, sprites, sounds, menus) from the shareware doom1.wad, without
 * its levels and demos, and TGE's level and music. Later stages add TGE's
 * art and gallery.
 */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>

#include "json.h"
#include "sha256.h"
#include "tge_map.h"
#include "webm2ogg.h"
#include "zipread.h"

#define TGE_COMMIT "31ff8c0a320aea9e09128ee760d96971a5c745b1"
#define TGE_URL "https://codeload.github.com/bobatealee/doom_tge/zip/" TGE_COMMIT
#define TGE_ZIP "doom_tge-31ff8c0.zip"

/* The files this builder reads, and what they must be (TGE at
 * TGE_COMMIT): another version may lay out its level differently. Each
 * file is checked on its own because GitHub's zips of a commit aren't
 * the same bytes every time. gain: for the music, dB added in its Opus
 * header (TGE's tracks peak well under full scale; these bring each
 * one's peak to about -1 dBFS). */
enum { F_LEVEL, F_MUSIC_LEVEL };
static const struct {
    const char *path, *sha256;
    double gain;
} files[] = {
    [F_LEVEL] = { "layouts/level.json",
                  "8541cb6c064c00a69dfe0581f3276f7ad66ed6d804f9e1cc1f44e4c8e2002994", 0 },
    [F_MUSIC_LEVEL] = { "music/level.webm",
                        "a5594120831c5e002372bc2fb7e5c60d89d0bc678782a9efa74af07ff84f5a38", 8.5 },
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

/* a file of the zip, checked against what this builder knows */
static uint8_t *tge_file(zip_t *z, int i, size_t *len)
{
    uint8_t *d = zip_read(z, files[i].path, len);
    if (!d) {
        fprintf(stderr, "rdoom-tge: the zip has no %s\n", files[i].path);
        return NULL;
    }
    char h[65];
    sha256_hex(d, *len, h);
    if (strcmp(h, files[i].sha256))
        fprintf(stderr, "rdoom-tge: warning: %s isn't the version this builder knows\n",
                files[i].path);
    return d;
}

/* TGE_ZIP beside out, fetched with curl if it isn't there yet */
static char *fetch_zip(const char *out)
{
    const char *slash = strrchr(out, '/');
#ifdef _WIN32
    const char *bs = strrchr(out, '\\');
    if (bs && (!slash || bs > slash))
        slash = bs;
#endif
    size_t dirlen = slash ? (size_t)(slash - out + 1) : 0;
    char *zip = malloc(dirlen + sizeof(TGE_ZIP) + 8);
    memcpy(zip, out, dirlen);
    strcpy(zip + dirlen, TGE_ZIP);
    struct stat st;
    if (!stat(zip, &st) && st.st_size > 0)
        return zip;
    if (strchr(zip, '"')) {
        fprintf(stderr, "rdoom-tge: can't fetch into %s\n", zip);
        return NULL;
    }
    char *part = malloc(strlen(zip) + 6);
    sprintf(part, "%s.part", zip);
    char *cmd = malloc(strlen(part) + sizeof(TGE_URL) + 64);
    sprintf(cmd, "curl -fL --retry 3 -o \"%s\" %s", part, TGE_URL);
    printf("rdoom-tge: fetching DOOM: The Gallery Experience (%.7s)...\n", TGE_COMMIT);
    fflush(stdout);
    int rc = system(cmd);
    free(cmd);
    if (rc || rename(part, zip)) {
        remove(part);
        fprintf(stderr, "rdoom-tge: couldn't fetch %s with curl; download it yourself\n"
                "and give it to --zip\n", TGE_URL);
        free(part);
        free(zip);
        return NULL;
    }
    free(part);
    return zip;
}

/* ---- DOOM's basics: an IWAD's lumps, less its levels and demos ---- */

static int is_map_marker(const char *n)
{
    return (n[0] == 'E' && n[1] >= '1' && n[1] <= '9' && n[2] == 'M'
            && n[3] >= '0' && n[3] <= '9' && !n[4])
        || (!strncmp(n, "MAP", 3) && n[3] >= '0' && n[3] <= '9'
            && n[4] >= '0' && n[4] <= '9' && !n[5]);
}

static int is_map_lump(const char *n)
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

static uint32_t le32(const uint8_t *p)
{
    return p[0] | p[1] << 8 | p[2] << 16 | (uint32_t)p[3] << 24;
}

/* base's lumps to keep, into l (room for its count); their number, or -1
 * if it isn't a DOOM IWAD. Its E1M1 music is left out too (TGE's is
 * added). */
static int basics(const uint8_t *d, size_t len, lump *l)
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

int main(int argc, char **argv)
{
    const char *zipname = NULL, *iwad = NULL, *out = NULL;
    for (int i = 1; i < argc; i++) {
        if (!strcmp(argv[i], "--zip") && i + 1 < argc)
            zipname = argv[++i];
        else if (!strcmp(argv[i], "--iwad") && i + 1 < argc)
            iwad = argv[++i];
        else if (argv[i][0] != '-' && !out)
            out = argv[i];
        else
            out = NULL, i = argc;
    }
    if (!out) {
        fprintf(stderr, "usage: rdoom-tge [--zip doom_tge.zip] [--iwad doom1.wad] out.wad\n");
        return 2;
    }
    size_t blen = 0;
    uint8_t *base = NULL;
    if (iwad && !(base = read_file(iwad, &blen))) {
        fprintf(stderr, "rdoom-tge: can't read %s\n", iwad);
        return 1;
    }
    char *fetched = NULL;
    if (!zipname && !(zipname = fetched = fetch_zip(out)))
        return 1;
    size_t zlen;
    uint8_t *zdata = read_file(zipname, &zlen);
    zip_t z;
    if (!zdata || zip_open(&z, zdata, zlen)) {
        fprintf(stderr, "rdoom-tge: %s isn't a zip\n", zipname);
        return 1;
    }

    /* the music: checked, re-wrapped */
    size_t wlen, olen;
    uint8_t *webm = tge_file(&z, F_MUSIC_LEVEL, &wlen);
    if (!webm)
        return 1;
    uint8_t *ogg = webm_to_ogg_opus(webm, wlen, (int)(files[F_MUSIC_LEVEL].gain * 256), &olen);
    if (!ogg) {
        fprintf(stderr, "rdoom-tge: %s: can't read its Opus audio\n", files[F_MUSIC_LEVEL].path);
        return 1;
    }

    /* the level */
    size_t jlen, err = 0;
    uint8_t *jtext = tge_file(&z, F_LEVEL, &jlen);
    jnode *level = jtext ? json_parse((const char *)jtext, &err) : NULL;
    if (!level) {
        if (jtext)
            fprintf(stderr, "rdoom-tge: %s: can't be read (at byte %zu)\n", files[F_LEVEL].path, err);
        return 1;
    }
    tge_map m;
    if (tge_build_map(level, &m))
        return 1;
    printf("rdoom-tge: E1M1: %d sectors, %d lines (%d on doors), %d vertices\n",
           m.sectors_n, m.lines, m.doors, m.vertices);

    /* the WAD: DOOM's basics first (with --iwad), then TGE's */
    lump tge[] = {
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
    int ntge = (int)(sizeof(tge) / sizeof(*tge)), nl = 0;
    lump *l = malloc(sizeof(lump) * ((base ? blen / 16 : 0) + ntge));
    if (base && (nl = basics(base, blen, l)) < 0) {
        fprintf(stderr, "rdoom-tge: %s isn't DOOM's (the shareware doom1.wad is what's needed)\n", iwad);
        return 1;
    }
    memcpy(l + nl, tge, sizeof(tge));
    nl += ntge;
    if (write_wad(out, base ? "IWAD" : "PWAD", l, nl)) {
        fprintf(stderr, "rdoom-tge: can't write %s\n", out);
        return 1;
    }
    printf("rdoom-tge: wrote %s\n", out);
    tge_free_map(&m);
    json_free(level);
    free(jtext);
    free(ogg);
    free(webm);
    free(zdata);
    free(fetched);
    free(l);
    free(base);
    return 0;
}

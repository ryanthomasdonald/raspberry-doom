/*
 * test_mods.c - the WADs menu's entries (mods.c) for a stand-in WADs
 * folder laid out like downloaded add-ons: a folder with a main WAD, a map
 * fix and a patch; Boom, ZDoom and packed downloads; SIGIL + SIGIL II.
 */
#define _GNU_SOURCE
#include "../loader/mods.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>

static int failures;

typedef struct { const char *name; const void *data; unsigned size; } lump;

static void make_wad(const char *path, const char *kind, const lump *l, int n)
{
    FILE *f = fopen(path, "wb");
    unsigned pos = 12, total = 0;
    for (int i = 0; i < n; i++)
        total += l[i].size;
    unsigned char h[12];
    memcpy(h, kind, 4);
    h[4] = n & 255; h[5] = (n >> 8) & 255; h[6] = h[7] = 0;
    unsigned dir = 12 + total;
    h[8] = dir & 255; h[9] = (dir >> 8) & 255; h[10] = (dir >> 16) & 255; h[11] = 0;
    fwrite(h, 1, 12, f);
    for (int i = 0; i < n; i++)
        fwrite(l[i].data, 1, l[i].size, f);
    for (int i = 0; i < n; i++) {
        unsigned char e[16] = { 0 };
        e[0] = pos & 255; e[1] = (pos >> 8) & 255; e[2] = (pos >> 16) & 255;
        e[4] = l[i].size & 255; e[5] = (l[i].size >> 8) & 255;
        memcpy(e + 8, l[i].name, strnlen(l[i].name, 8));
        fwrite(e, 1, 16, f);
        pos += l[i].size;
    }
    fclose(f);
}

static void touch(const char *path)
{
    FILE *f = fopen(path, "w");
    fputs("x", f);
    fclose(f);
}

/* a map: marker + the classic lumps; LINEDEFS holds one line with the
 * given special; NODES starts with the given magic (or is empty) */
static int map(lump *l, const char *name, const unsigned char *line, const char *nodes)
{
    static const char *const L[] = { "THINGS", "LINEDEFS", "SIDEDEFS", "VERTEXES",
                                     "SEGS", "SSECTORS", "NODES", "SECTORS",
                                     "REJECT", "BLOCKMAP" };
    int n = 0;
    l[n++] = (lump){ name, "", 0 };
    for (int i = 0; i < 10; i++) {
        l[n] = (lump){ L[i], "", 0 };
        if (i == 1)
            l[n] = (lump){ L[i], line, 14 };
        if (i == 5)     /* one subsector: a map with nodes, small */
            l[n] = (lump){ L[i], "\0\0\0\0", 4 };
        if (i == 6 && nodes)
            l[n] = (lump){ L[i], nodes, 4 };
        n++;
    }
    return n;
}

static const mod_entry *find(const mod_entry *m, int n, const char *label)
{
    for (int i = 0; i < n; i++)
        if (strcmp(m[i].label, label) == 0)
            return &m[i];
    return NULL;
}

static void expect(const mod_entry *m, int n, const char *label, const char *tag,
                   int nextra, const char *deh_end)
{
    const mod_entry *e = find(m, n, label);
    int ok = e && strcmp(e->tag, tag) == 0 && e->nextra == nextra &&
             (deh_end ? strlen(e->deh) >= strlen(deh_end) &&
                        strcmp(e->deh + strlen(e->deh) - strlen(deh_end), deh_end) == 0
                      : e->deh[0] == 0);
    printf("  %-26s %-14s +%d %s %s\n", label, e ? e->tag : "(missing)",
           e ? e->nextra : -1, e && e->deh[0] ? "deh" : "", ok ? "" : "  <- FAIL");
    if (!ok)
        failures++;
}

int main(void)
{
    char tmpl[] = "/tmp/test_mods.XXXXXX";
    const char *d = mkdtemp(tmpl);
    char p[700];
    unsigned char vanilla[14] = { 0, 0, 1, 0, 1, 0, 11, 0, 0, 0, 0, 0, 255, 255 };
    unsigned char boom[14] = { 0, 0, 1, 0, 1, 0, 0x60, 0x2c, 0, 0, 0, 0, 255, 255 };
    lump l[64];
    int n;

    /* IWADs at the top */
    n = 0; l[n++] = (lump){ "PLAYPAL", "", 0 };
    n += map(l + n, "E1M1", vanilla, NULL);
    l[n++] = (lump){ "E4M1", "", 0 };
    snprintf(p, sizeof(p), "%s/doom.wad", d);   make_wad(p, "IWAD", l, n);
    snprintf(p, sizeof(p), "%s/doom1.wad", d);  make_wad(p, "IWAD", l, 1 + 11);

    /* av/: main WAD (2 maps), a fix for MAP02, a patch, a DOS program */
    snprintf(p, sizeof(p), "%s/av", d);  mkdir(p, 0755);
    n = map(l, "MAP01", vanilla, NULL); n += map(l + n, "MAP02", vanilla, NULL);
    l[n++] = (lump){ "CREDIT", "", 0 };
    snprintf(p, sizeof(p), "%s/av/AV.WAD", d);  make_wad(p, "PWAD", l, n);
    n = map(l, "MAP02", vanilla, NULL);
    snprintf(p, sizeof(p), "%s/av/AVMOVFIX.WAD", d);  make_wad(p, "PWAD", l, n);
    snprintf(p, sizeof(p), "%s/av/AV.DEH", d);  touch(p);
    snprintf(p, sizeof(p), "%s/av/AV.EXE", d);  touch(p);
    snprintf(p, sizeof(p), "%s/av/readme.txt", d);  touch(p);

    /* eternal/eternal/: one level deeper (a zip's own folder); a side WAD
     * with a map of its own plus pictures (its own entry), an empty one */
    snprintf(p, sizeof(p), "%s/eternal", d);  mkdir(p, 0755);
    snprintf(p, sizeof(p), "%s/eternal/eternal", d);  mkdir(p, 0755);
    n = map(l, "MAP01", vanilla, NULL); n += map(l + n, "MAP02", vanilla, NULL);
    n += map(l + n, "MAP03", vanilla, NULL);
    snprintf(p, sizeof(p), "%s/eternal/eternal/ETERNALL.WAD", d);  make_wad(p, "PWAD", l, n);
    n = map(l, "MAP01", vanilla, NULL);
    l[n++] = (lump){ "INTERPIC", "", 0 };
    snprintf(p, sizeof(p), "%s/eternal/eternal/CREDITS.WAD", d);  make_wad(p, "PWAD", l, n);
    snprintf(p, sizeof(p), "%s/eternal/eternal/NULL.WAD", d);  make_wad(p, "PWAD", l, 0);
    snprintf(p, sizeof(p), "%s/eternal/eternal/PATCHER.EXE", d);  touch(p);
    snprintf(p, sizeof(p), "%s/eternal/eternal/A.DEH", d);  touch(p);
    snprintf(p, sizeof(p), "%s/eternal/eternal/B.DEH", d);  touch(p);

    /* Boom lines, extended nodes, Hexen-format and UDMF maps */
    snprintf(p, sizeof(p), "%s/boomy", d);  mkdir(p, 0755);
    n = map(l, "MAP01", boom, NULL);
    snprintf(p, sizeof(p), "%s/boomy/boomy.wad", d);  make_wad(p, "PWAD", l, n);
    n = map(l, "MAP01", vanilla, "XNOD");
    snprintf(p, sizeof(p), "%s/xnodes.wad", d);  make_wad(p, "PWAD", l, n);
    n = map(l, "MAP01", vanilla, "XGLN");
    snprintf(p, sizeof(p), "%s/glnodes.wad", d);  make_wad(p, "PWAD", l, n);
    static const char cl[] = "mbf21\n";
    n = map(l, "MAP01", vanilla, NULL); l[n++] = (lump){ "COMPLVL", cl, sizeof(cl) - 1 };
    snprintf(p, sizeof(p), "%s/mbf21.wad", d);  make_wad(p, "PWAD", l, n);
    n = map(l, "MAP01", vanilla, NULL);
    l[n++] = (lump){ "BEHAVIOR", "", 0 };
    snprintf(p, sizeof(p), "%s/void", d);  mkdir(p, 0755);
    snprintf(p, sizeof(p), "%s/void/void.wad", d);  make_wad(p, "PWAD", l, n);
    n = map(l, "MAP01", vanilla, NULL);
    l[6] = (lump){ "SSECTORS", "", 0 };         /* no nodes: ZDoom builds them */
    snprintf(p, sizeof(p), "%s/nonodes.wad", d);  make_wad(p, "PWAD", l, n);
    n = 0;
    l[n++] = (lump){ "MAP01", "", 0 }; l[n++] = (lump){ "TEXTMAP", "", 0 };
    l[n++] = (lump){ "ENDMAP", "", 0 };
    snprintf(p, sizeof(p), "%s/udmf.wad", d);  make_wad(p, "PWAD", l, n);

    /* downloads still packed; an unrelated folder */
    snprintf(p, sizeof(p), "%s/smb", d);  mkdir(p, 0755);
    snprintf(p, sizeof(p), "%s/smb/SKYMAYBE.EXE", d);  touch(p);
    snprintf(p, sizeof(p), "%s/zipped", d);  mkdir(p, 0755);
    snprintf(p, sizeof(p), "%s/zipped/thing.zip", d);  touch(p);
    snprintf(p, sizeof(p), "%s/loose.zip", d);  touch(p);
    snprintf(p, sizeof(p), "%s/notes", d);  mkdir(p, 0755);
    snprintf(p, sizeof(p), "%s/notes/readme.txt", d);  touch(p);
    snprintf(p, sizeof(p), "%s/._hidden.wad", d);  touch(p);

    /* SIGIL and SIGIL II (UMAPINFO naming their episodes), and a patch
     * next to a top-level add-on */
    static const char um5[] = "map E5M1 { episode = \"M_EPI5\", \"Sigil\", \"s\" }";
    static const char um6[] = "map E6M1 { episode = \"M_EPI6\", \"Sigil II\", \"s\" }";
    n = map(l, "E5M1", vanilla, NULL); l[n++] = (lump){ "UMAPINFO", um5, sizeof(um5) - 1 };
    snprintf(p, sizeof(p), "%s/SIGIL_v1_23.wad", d);  make_wad(p, "PWAD", l, n);
    n = map(l, "E6M1", vanilla, NULL); l[n++] = (lump){ "UMAPINFO", um6, sizeof(um6) - 1 };
    snprintf(p, sizeof(p), "%s/SIGIL_II_V1_0.WAD", d);  make_wad(p, "PWAD", l, n);
    n = map(l, "MAP01", vanilla, NULL);
    snprintf(p, sizeof(p), "%s/mymap.wad", d);  make_wad(p, "PWAD", l, n);
    snprintf(p, sizeof(p), "%s/MYMAP.DEH", d);  touch(p);

    mod_entry *m;
    int k = mods_scan(d, &m);
    printf("%d entries\n", k);
    expect(m, k, "doom.wad", "", 0, NULL);
    expect(m, k, "doom1.wad", "(SHAREWARE)", 0, NULL);
    expect(m, k, "av", "", 1, "/av/AV.DEH");
    expect(m, k, "eternal", "", 0, NULL);           /* two patches, neither named like it */
    expect(m, k, "eternal/CREDITS.WAD", "", 0, NULL);
    expect(m, k, "boomy", "", 0, NULL);             /* v1.7.0: plays */
    expect(m, k, "xnodes.wad", "", 0, NULL);
    expect(m, k, "glnodes.wad", "ZDOOM ONLY", 0, NULL);
    expect(m, k, "mbf21.wad", "", 0, NULL);          /* v1.9.0: plays */
    expect(m, k, "void", "ZDOOM ONLY", 0, NULL);
    expect(m, k, "udmf.wad", "ZDOOM ONLY", 0, NULL);
    expect(m, k, "nonodes.wad", "", 0, NULL);       /* v1.9.0: DOOM builds them */
    expect(m, k, "smb/", "UNPACK FIRST", 0, NULL);
    expect(m, k, "zipped/", "UNZIP FIRST", 0, NULL);
    expect(m, k, "loose.zip", "UNZIP FIRST", 0, NULL);
    expect(m, k, "DOOM + SIGIL + SIGIL II", "", 1, NULL);
    expect(m, k, "SIGIL_II_V1_0.WAD", "", 0, NULL);
    expect(m, k, "mymap.wad", "", 0, "/MYMAP.DEH");
    if (k != 19) {
        printf("FAIL: want 19 entries (no notes/, NULL.WAD, AVMOVFIX.WAD, ._hidden.wad)\n");
        for (int i = 0; i < k; i++)
            printf("    %s\n", m[i].label);
        failures++;
    }
    const mod_entry *t = find(m, k, "DOOM + SIGIL + SIGIL II");
    if (t && (!strstr(t->path, "SIGIL_v1_23") || !strstr(t->extra[0], "SIGIL_II")))
        printf("FAIL: SIGIL first, then SIGIL II\n"), failures++;
    free(m);

    /* both editions of SIGIL II (its MIDI one and its MP3 one): a game
     * with each, told apart by their music */
    {
        char d2[200];
        snprintf(d2, sizeof(d2), "%s/two", d);
        mkdir(d2, 0755);
        static const char mus[] = "MUS\x1a....", mp3[] = "ID3\x04....";
        n = map(l, "E5M1", vanilla, NULL); l[n++] = (lump){ "UMAPINFO", um5, sizeof(um5) - 1 };
        snprintf(p, sizeof(p), "%s/SIGIL_v1_23.wad", d2);  make_wad(p, "PWAD", l, n);
        n = map(l, "E6M1", vanilla, NULL); l[n++] = (lump){ "UMAPINFO", um6, sizeof(um6) - 1 };
        l[n++] = (lump){ "D_E6M1", mus, sizeof(mus) - 1 };
        snprintf(p, sizeof(p), "%s/SIGIL_II_V1_0.WAD", d2);  make_wad(p, "PWAD", l, n);
        l[n - 1] = (lump){ "D_E6M1", mp3, sizeof(mp3) - 1 };
        snprintf(p, sizeof(p), "%s/SIGIL_II_MP3_V1_0.WAD", d2);  make_wad(p, "PWAD", l, n);
        k = mods_scan(d2, &m);
        expect(m, k, "DOOM + SIGIL + SIGIL II (MIDI)", "", 1, NULL);
        expect(m, k, "DOOM + SIGIL + SIGIL II (MP3)", "", 1, NULL);
        const mod_entry *a = find(m, k, "DOOM + SIGIL + SIGIL II (MIDI)"),
                        *b = find(m, k, "DOOM + SIGIL + SIGIL II (MP3)");
        if (k != 5 || !a || !b || !strstr(a->extra[0], "SIGIL_II_V1_0")
            || !strstr(b->extra[0], "SIGIL_II_MP3") || !strcmp(a->key, b->key)) {
            printf("FAIL: two editions: %d entries, each its own game and key\n", k);
            failures++;
        }
        free(m);
    }

    char cmd[700];
    snprintf(cmd, sizeof(cmd), "rm -rf '%s'", d);
    if (system(cmd) != 0)
        printf("(could not remove %s)\n", d);
    printf(failures ? "test_mods: %d FAILED\n" : "test_mods: all passed\n", failures);
    return failures != 0;
}

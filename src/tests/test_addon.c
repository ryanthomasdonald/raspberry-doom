/*
 * test_addon.c - the base game the loader picks for add-on WADs, with
 * stand-in WADs that hold only the lump names that matter (map markers).
 */
#define _GNU_SOURCE
#include "../loader/addon.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>

static int failures;

static void make_wad(const char *dir, const char *name, const char *kind,
                     const char *lumps)
{
    char path[1024], list[512];
    snprintf(path, sizeof(path), "%s/%s", dir, name);
    FILE *f = fopen(path, "wb");
    if (!kind) {                        /* not a WAD at all */
        fputs("not a wad", f);
        fclose(f);
        return;
    }
    snprintf(list, sizeof(list), "%s", lumps);
    int n = 0;
    char names[64][9];
    for (char *t = strtok(list, " "); t && n < 64; t = strtok(NULL, " "))
        snprintf(names[n++], 9, "%s", t);
    unsigned char h[12];
    memcpy(h, kind, 4);
    h[4] = n & 255; h[5] = (n >> 8) & 255; h[6] = h[7] = 0;
    h[8] = 12; h[9] = h[10] = h[11] = 0;    /* directory right after */
    fwrite(h, 1, 12, f);
    for (int i = 0; i < n; i++) {
        unsigned char e[16] = { 0 };
        e[0] = 12;                          /* every lump empty, at 12 */
        memcpy(e + 8, names[i], strnlen(names[i], 8));
        fwrite(e, 1, 16, f);
    }
    fclose(f);
}

static void expect(const char *dir, char **names, int n, const char *pwad,
                   const char *want_base, const char *want_why)
{
    char base[256] = "", w1[64] = "", w2[64] = "";
    int r = addon_base(dir, names, n, pwad, base, sizeof(base), w1, w2, sizeof(w1));
    int ok = want_base ? r == 0 && strcasecmp(base, want_base) == 0
                       : r != 0 && (strstr(w1, want_why) || strstr(w2, want_why));
    printf("  %-26s -> %-14s %s%s%s\n", pwad, r == 0 ? base : "(refused)",
           r == 0 ? "" : w1, r == 0 ? "" : " / ", r == 0 ? "" : w2);
    if (!ok) {
        printf("FAIL: %s: want %s\n", pwad, want_base ? want_base : want_why);
        failures++;
    }
}

int main(void)
{
    char tmpl[] = "/tmp/test_addon.XXXXXX";
    const char *d = mkdtemp(tmpl);
    char A[600], B[600], C[600];
    snprintf(A, sizeof(A), "%s/A", d);
    snprintf(B, sizeof(B), "%s/B", d);
    snprintf(C, sizeof(C), "%s/C", d);
    mkdir(A, 0755); mkdir(B, 0755); mkdir(C, 0755);

    /* add-ons, in every folder */
    const char *dirs[] = { A, B, C };
    for (int i = 0; i < 3; i++) {
        make_wad(dirs[i], "SIGIL_COMPAT_v1_23.wad", "PWAD",
                 "E3M1 THINGS LINEDEFS E3M2 E3M9 D_E3M1 TITLEPIC");
        make_wad(dirs[i], "SIGIL_v1_23.wad", "PWAD", "E5M1 E5M2 E5M3 E5M4 E5M5 E5M6 E5M7 E5M8 E5M9 THINGS M_EPI5 D_E5M1 D_E5M2 D_E5M3 D_E5M4 D_E5M5 D_E5M6 D_E5M7 D_E5M8 D_E5M9 WILV40 WILV41 WILV42 WILV43 WILV44 WILV45 WILV46 WILV47 WILV48");
        make_wad(dirs[i], "noart5.wad", "PWAD", "E5M1 THINGS");
        make_wad(dirs[i], "nomusic5.wad", "PWAD", "E5M1 E5M2 E5M3 E5M4 E5M5 E5M6 E5M7 E5M8 E5M9 THINGS M_EPI5 D_E5M1 D_E5M2 D_E5M3 D_E5M4 D_E5M5 D_E5M6 D_E5M7 D_E5M8 WILV40 WILV41 WILV42 WILV43 WILV44 WILV45 WILV46 WILV47 WILV48");
        make_wad(dirs[i], "sigil2.wad", "PWAD", "E6M1 THINGS M_EPI6");
        make_wad(dirs[i], "SIGIL_II_V1_0.WAD", "PWAD", "E6M1 THINGS M_EPI6 UMAPINFO");
        make_wad(dirs[i], "umapinfo5.wad", "PWAD", "E5M1 THINGS UMAPINFO");
        make_wad(dirs[i], "mymaps.wad", "PWAD", "MAP01 THINGS MAP02");
        make_wad(dirs[i], "music.wad", "PWAD", "D_E1M1 D_RUNNIN");
        make_wad(dirs[i], "e4mod.wad", "PWAD", "E4M1 THINGS");
        make_wad(dirs[i], "broken.wad", NULL, NULL);
        make_wad(dirs[i], "doom1.wad", "IWAD", "PLAYPAL E1M1 E1M9");
    }
    /* A: Ultimate DOOM, DOOM II, TNT */
    make_wad(A, "DOOM.WAD", "IWAD", "PLAYPAL E1M1 E2M1 E3M1 E4M1 E4M9");
    make_wad(A, "doom2.wad", "IWAD", "PLAYPAL MAP01 MAP32");
    make_wad(A, "tnt.wad", "IWAD", "PLAYPAL MAP01 MAP32");
    /* B: registered DOOM (no episode 4) under an unusual name, TNT only */
    make_wad(B, "my registered doom.wad", "IWAD", "PLAYPAL E1M1 E2M1 E3M1 E3M9");
    make_wad(B, "tnt.wad", "IWAD", "PLAYPAL MAP01 MAP32");
    /* C: shareware only */

    char *na[] = { "SIGIL_COMPAT_v1_23.wad", "SIGIL_v1_23.wad", "noart5.wad", "nomusic5.wad", "sigil2.wad", "mymaps.wad",
                   "music.wad", "e4mod.wad", "broken.wad", "doom1.wad",
                   "DOOM.WAD", "doom2.wad", "tnt.wad" };
    char *nb[] = { "SIGIL_COMPAT_v1_23.wad", "SIGIL_v1_23.wad", "noart5.wad", "nomusic5.wad", "sigil2.wad", "mymaps.wad",
                   "music.wad", "e4mod.wad", "broken.wad", "doom1.wad",
                   "my registered doom.wad", "tnt.wad" };
    char *nc[] = { "SIGIL_COMPAT_v1_23.wad", "SIGIL_v1_23.wad", "noart5.wad", "nomusic5.wad", "sigil2.wad", "mymaps.wad",
                   "music.wad", "e4mod.wad", "broken.wad", "doom1.wad" };
    int ka = sizeof(na) / sizeof(na[0]), kb = sizeof(nb) / sizeof(nb[0]),
        kc = sizeof(nc) / sizeof(nc[0]);

    printf("A: shareware, Ultimate DOOM, DOOM II, TNT\n");
    expect(A, na, ka, "SIGIL_COMPAT_v1_23.wad", "DOOM.WAD", NULL);
    expect(A, na, ka, "SIGIL_v1_23.wad", "DOOM.WAD", NULL);
    expect(A, na, ka, "noart5.wad", NULL, "LACKS MAPS");
    expect(A, na, ka, "nomusic5.wad", NULL, "LACKS MAPS");
    expect(A, na, ka, "sigil2.wad", NULL, "EPISODE 6");
    expect(A, na, ka, "SIGIL_II_V1_0.WAD", "DOOM.WAD", NULL);
    expect(A, na, ka, "umapinfo5.wad", "DOOM.WAD", NULL);
    {   /* an add-on in a folder, by its path */
        char p[700];
        snprintf(p, sizeof(p), "%s/SIGIL_II_V1_0.WAD", B);
        expect(A, na, ka, p, "DOOM.WAD", NULL);
    }
    expect(A, na, ka, "mymaps.wad", "doom2.wad", NULL);
    expect(A, na, ka, "music.wad", "DOOM.WAD", NULL);
    expect(A, na, ka, "e4mod.wad", "DOOM.WAD", NULL);
    expect(A, na, ka, "broken.wad", NULL, "CAN'T BE READ");
    printf("B: shareware, registered DOOM (other name), TNT\n");
    expect(B, nb, kb, "SIGIL_COMPAT_v1_23.wad", "my registered doom.wad", NULL);
    expect(B, nb, kb, "mymaps.wad", "tnt.wad", NULL);
    expect(B, nb, kb, "music.wad", "my registered doom.wad", NULL);
    expect(B, nb, kb, "e4mod.wad", NULL, "ULTIMATE DOOM");
    expect(B, nb, kb, "SIGIL_v1_23.wad", NULL, "ULTIMATE DOOM");
    expect(B, nb, kb, "SIGIL_II_V1_0.WAD", NULL, "ULTIMATE DOOM");
    printf("C: shareware only\n");
    expect(C, nc, kc, "SIGIL_COMPAT_v1_23.wad", NULL, "NOT SHAREWARE");
    expect(C, nc, kc, "mymaps.wad", NULL, "DOOM II");
    expect(C, nc, kc, "music.wad", NULL, "NOT SHAREWARE");
    expect(C, nc, kc, "SIGIL_v1_23.wad", NULL, "ULTIMATE DOOM");

    char cmd[700];
    snprintf(cmd, sizeof(cmd), "rm -rf '%s'", d);
    if (system(cmd) != 0)
        printf("(could not remove %s)\n", d);
    if (failures) {
        printf("test_addon: %d FAILED\n", failures);
        return 1;
    }
    printf("test_addon: all passed\n");
    return 0;
}

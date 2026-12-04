/*
 * addon.c - see addon.h.
 */
#define _GNU_SOURCE
#include "addon.h"
#include "wad.h"

#include <ctype.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <strings.h>

/* What a WAD's maps say */
typedef struct {
    int max_episode;            /* highest ExMy episode, 0 if none */
    int doom2_maps;             /* any MAPxx */
    int epi5_art;               /* M_EPI5: the episode-menu picture */
} maps;

static maps scan_maps(const wad_lump *l, int n)
{
    maps m = { 0, 0, 0 };
    for (int i = 0; i < n; i++) {
        const char *s = l[i].name;
        /* ExMy: E, digit, M, digit, end (names are NUL-padded to 8) */
        if (toupper((unsigned char)s[0]) == 'E' && isdigit((unsigned char)s[1]) &&
            toupper((unsigned char)s[2]) == 'M' && isdigit((unsigned char)s[3]) &&
            (s[4] == 0 || (isdigit((unsigned char)s[4]) && s[5] == 0))) {
            int e = s[1] - '0';
            if (e > m.max_episode)
                m.max_episode = e;
        }
        if (strncasecmp(s, "MAP", 3) == 0 && isdigit((unsigned char)s[3]) &&
            isdigit((unsigned char)s[4]) && s[5] == 0)
            m.doom2_maps = 1;
        if (strncasecmp(s, "M_EPI5", 8) == 0)
            m.epi5_art = 1;
    }
    return m;
}

enum { IW_NONE, IW_SHAREWARE, IW_REGISTERED, IW_ULTIMATE, IW_COMMERCIAL };

static int iwad_type(const char *path)
{
    wad_lump *l;
    int n, kind = wad_read_dir(path, &l, &n);
    int t = IW_NONE;
    if (kind == 1) {
        maps m = scan_maps(l, n);
        if (m.doom2_maps)
            t = IW_COMMERCIAL;
        else if (m.max_episode >= 4)
            t = IW_ULTIMATE;
        else if (m.max_episode >= 2)
            t = IW_REGISTERED;
        else if (m.max_episode == 1)
            t = IW_SHAREWARE;
    }
    free(l);
    return t;
}

/* Preference within a type: the usual file name first, then the rest in
 * list order. (tnt.wad and plutonia.wad are DOOM II engines too, but a
 * DOOM II add-on is made for doom2.wad's textures.) */
static int name_rank(const char *name, int type)
{
    if (type == IW_COMMERCIAL) {
        if (strcasecmp(name, "doom2.wad") == 0)
            return 0;
        if (strcasecmp(name, "tnt.wad") == 0 || strcasecmp(name, "plutonia.wad") == 0)
            return 2;
        return 1;
    }
    if (strcasecmp(name, "doom.wad") == 0 || strcasecmp(name, "doomu.wad") == 0)
        return 0;
    return 1;
}

static void say(char *a, char *b, size_t n, const char *l1, const char *l2)
{
    snprintf(a, n, "%s", l1);
    snprintf(b, n, "%s", l2);
}

int addon_base(const char *dir, char *const *names, int n, const char *pwad,
               char *base, size_t base_n, char *why1, char *why2,
               size_t why_n)
{
    char path[1024];
    snprintf(path, sizeof(path), "%s/%s", dir, pwad);
    wad_lump *l;
    int nl;
    if (wad_read_dir(path, &l, &nl) != 2) {
        free(l);
        say(why1, why2, why_n, "THIS WAD CAN'T BE READ", "");
        return -1;
    }
    maps m = scan_maps(l, nl);
    free(l);

    /* Episode 5 is added to The Ultimate Doom's menu (SIGIL.WAD), which
     * needs the add-on's own picture for the menu; there is no room for
     * more episodes */
    if (m.max_episode >= 6) {
        say(why1, why2, why_n, "IT HAS EPISODE 6 OR LATER, WHICH",
            "THIS DOOM CAN'T PLAY");
        return -1;
    }
    if (m.max_episode == 5 && !m.epi5_art) {
        say(why1, why2, why_n, "IT HAS AN EPISODE 5 WITHOUT A MENU",
            "PICTURE (M_EPI5), WHICH THIS DOOM NEEDS");
        return -1;
    }

    /* acceptable IWAD types, best first */
    int want[3] = { IW_NONE, IW_NONE, IW_NONE };
    if (m.doom2_maps) {
        want[0] = IW_COMMERCIAL;
    } else if (m.max_episode >= 4) {
        want[0] = IW_ULTIMATE;
    } else if (m.max_episode >= 1) {
        want[0] = IW_ULTIMATE;
        want[1] = IW_REGISTERED;
    } else {                    /* no maps: music/graphics/sound mods */
        want[0] = IW_ULTIMATE;
        want[1] = IW_REGISTERED;
        want[2] = IW_COMMERCIAL;
    }

    int best = -1, best_w = 99, best_r = 99;
    for (int i = 0; i < n; i++) {
        snprintf(path, sizeof(path), "%s/%s", dir, names[i]);
        if (wad_kind(path) != 1)
            continue;
        int t = iwad_type(path);
        for (int w = 0; w < 3; w++)
            if (want[w] != IW_NONE && t == want[w]) {
                int r = name_rank(names[i], t);
                if (w < best_w || (w == best_w && r < best_r)) {
                    best = i;
                    best_w = w;
                    best_r = r;
                }
            }
    }
    if (best >= 0) {
        snprintf(base, base_n, "%s", names[best]);
        return 0;
    }
    if (m.doom2_maps)
        say(why1, why2, why_n, "IT NEEDS DOOM II:", "PUT DOOM2.WAD IN THE WADS FOLDER");
    else if (m.max_episode >= 4)
        say(why1, why2, why_n, "IT NEEDS THE ULTIMATE DOOM:",
            "PUT ITS DOOM.WAD IN THE WADS FOLDER");
    else
        say(why1, why2, why_n, "IT NEEDS THE FULL DOOM (NOT SHAREWARE):",
            "PUT DOOM.WAD IN THE WADS FOLDER");
    return -1;
}

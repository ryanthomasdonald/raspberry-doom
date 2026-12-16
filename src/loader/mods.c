/*
 * mods.c - see mods.h.
 */
#define _GNU_SOURCE
#include "mods.h"
#include "wad.h"

#include <ctype.h>
#include <dirent.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <strings.h>
#include <sys/stat.h>

/* ------------------------------------------------------------ helpers */

static int ends_with(const char *s, const char *ext)
{
    size_t l = strlen(s), e = strlen(ext);
    return l > e && strcasecmp(s + l - e, ext) == 0;
}

static const char *base_name(const char *p)
{
    const char *s = strrchr(p, '/');
    return s ? s + 1 : p;
}

static void say(char *a, char *b, size_t n, const char *l1, const char *l2)
{
    snprintf(a, n, "%s", l1);
    snprintf(b, n, "%s", l2);
}

/* a lump's bytes (malloc'd), or NULL */
static uint8_t *read_lump(const char *path, const wad_lump *l)
{
    FILE *f = fopen(path, "rb");
    if (!f)
        return NULL;
    uint8_t *buf = malloc(l->size + 1);
    if (!buf || fseek(f, (long)l->pos, SEEK_SET) != 0 ||
        fread(buf, 1, l->size, f) != l->size) {
        free(buf);
        fclose(f);
        return NULL;
    }
    buf[l->size] = 0;
    fclose(f);
    return buf;
}

/* the lumps of a classic map, after its marker */
static const char *const MAP_LUMPS[] = {
    "THINGS", "LINEDEFS", "SIDEDEFS", "VERTEXES", "SEGS", "SSECTORS",
    "NODES", "SECTORS", "REJECT", "BLOCKMAP", "BEHAVIOR", NULL
};

static int is_map_lump(const char *n)
{
    for (int i = 0; MAP_LUMPS[i]; i++)
        if (strcasecmp(n, MAP_LUMPS[i]) == 0)
            return 1;
    return 0;
}

/* a map marker: the lump before THINGS or TEXTMAP */
static int is_marker(const wad_lump *l, int i, int n)
{
    return i + 1 < n && (strcasecmp(l[i + 1].name, "THINGS") == 0 ||
                         strcasecmp(l[i + 1].name, "TEXTMAP") == 0);
}

/* What a WAD holds, from its directory */
typedef struct {
    int kind;                   /* 1 IWAD, 2 PWAD, 0 not a WAD */
    int nlumps;
    int nmaps;
    int only_maps;              /* nothing but maps (a map fix) */
    int min_episode;            /* lowest ExMy episode, 0 if none */
    int doom1_maps, doom2_maps;
    int umapinfo;
    char maps[64][9];           /* the first 64 map names */
} wad_info;

static int scan_info(const char *path, wad_info *w)
{
    wad_lump *l;
    int n;
    memset(w, 0, sizeof(*w));
    w->kind = wad_read_dir(path, &l, &n);
    w->nlumps = n;
    w->only_maps = n > 0;
    for (int i = 0; i < n; i++) {
        const char *s = l[i].name;
        if (is_marker(l, i, n)) {
            if (w->nmaps < 64)
                snprintf(w->maps[w->nmaps], 9, "%s", s);
            w->nmaps++;
            if (toupper((unsigned char)s[0]) == 'E' && isdigit((unsigned char)s[1]) &&
                toupper((unsigned char)s[2]) == 'M') {
                int e = s[1] - '0';
                w->doom1_maps = 1;
                if (!w->min_episode || e < w->min_episode)
                    w->min_episode = e;
            } else
                w->doom2_maps = 1;
            continue;
        }
        if (strcasecmp(s, "UMAPINFO") == 0)
            w->umapinfo = 1;
        if (!is_map_lump(s) && strcasecmp(s, "TEXTMAP") && strcasecmp(s, "ENDMAP")
            && strcasecmp(s, "ZNODES") && strcasecmp(s, "DIALOGUE"))
            w->only_maps = 0;
    }
    free(l);
    return w->kind;
}

/* ------------------------------------------------------------ the check */

int mods_check(const char *path, char *tag, size_t tag_n, char *why1,
               char *why2, size_t why_n)
{
    wad_lump *l;
        int n, glnodes = 0, zdoom = 0;
    if (wad_read_dir(path, &l, &n) == 0) {
        free(l);
        snprintf(tag, tag_n, "%s", "");
        say(why1, why2, why_n, "THIS WAD CAN'T BE READ", "");
        return -1;
    }
    for (int i = 0; i < n && !zdoom; i++) {
                /* (COMPLVL, the rules a WAD asks for: all of them play since
         * v1.9.0, MBF21 the last; DOOM reads it) */

        if (!is_marker(l, i, n))
            continue;
        if (strcasecmp(l[i + 1].name, "TEXTMAP") == 0) {
            zdoom = 1;                          /* UDMF */
            break;
        }
        for (int j = i + 1; j < n && j <= i + 11 && is_map_lump(l[j].name); j++) {
            const char *s = l[j].name;
            if (strcasecmp(s, "BEHAVIOR") == 0) {
                zdoom = 1;                      /* Hexen format */
                break;
            }
            /* (no nodes at all, left for the port to build at load:
             * DOOM builds them too since v1.9.0, p_nanobsp.c) */

            if (strcasecmp(s, "NODES") == 0 && l[j].size >= 4) {
                /* v1.7.0 reads extended nodes (XNOD/ZNOD, DeePBSP), not
                 * GL nodes alone (ZDoom's XGLN...) */
                wad_lump h = l[j];
                h.size = 4;
                uint8_t *b = read_lump(path, &h);
                if (b && (!memcmp(b, "XGL", 3) || !memcmp(b, "ZGL", 3)))
                    glnodes = 1;
                free(b);
            }
        }
    }
    free(l);
    if (zdoom || glnodes) {
        snprintf(tag, tag_n, "ZDOOM ONLY");
        say(why1, why2, why_n, "ITS MAPS ARE MADE FOR ZDOOM/GZDOOM,",
            "WHICH THIS DOOM CAN'T PLAY");
        return -1;
    }
    
    tag[0] = 0;
    why1[0] = why2[0] = 0;
    return 0;
}

/* ------------------------------------------------------------ the list */

typedef struct {
    mod_entry *e;
    int n, cap;
} list;

static mod_entry *add(list *L)
{
    if (L->n == L->cap) {
        L->cap = L->cap ? L->cap * 2 : 32;
        L->e = realloc(L->e, sizeof(mod_entry) * (size_t)L->cap);
    }
    mod_entry *e = &L->e[L->n++];
    memset(e, 0, sizeof(*e));
    return e;
}

static void upper(char *s)
{
    for (; *s; s++)
        *s = (char)toupper((unsigned char)*s);
}

/* an entry for one WAD (IWAD or PWAD) */
static mod_entry *wad_entry(list *L, const char *path, const char *label,
                            const wad_info *w)
{
    mod_entry *e = add(L);
    snprintf(e->label, sizeof(e->label), "%s", label);
    snprintf(e->path, sizeof(e->path), "%s", path);
    snprintf(e->key, sizeof(e->key), "%s", path);
    e->iwad = w->kind == 1;
    if (strcasecmp(base_name(path), "doom1.wad") == 0 && e->iwad)
        /* doom1.wad is the shareware episode, not "the first DOOM": say
         * so, so first-timers don't pick it by mistake */
        snprintf(e->tag, sizeof(e->tag), "(SHAREWARE)");
    if (!e->iwad)
        mods_check(path, e->tag, sizeof(e->tag), e->why1, e->why2, sizeof(e->why1));
    return e;
}

/* files of a folder (and of folders in it, two levels down: zips often
 * hold a folder of their own), as full paths */
typedef struct {
    char **p;
    int n, cap;
} files;

static void collect(files *F, const char *dir, int depth)
{
    DIR *d = opendir(dir);
    if (!d)
        return;
    struct dirent *de;
    while ((de = readdir(d))) {
        if (de->d_name[0] == '.' || strncmp(de->d_name, "__MACOSX", 8) == 0)
            continue;
        char p[MOD_PATH];
        if ((size_t)snprintf(p, sizeof(p), "%s/%s", dir, de->d_name) >= sizeof(p))
            continue;
        struct stat st;
        if (stat(p, &st) != 0)
            continue;
        if (S_ISDIR(st.st_mode)) {
            if (depth < 2)
                collect(F, p, depth + 1);
            continue;
        }
        if (F->n == F->cap) {
            F->cap = F->cap ? F->cap * 2 : 32;
            F->p = realloc(F->p, sizeof(char *) * (size_t)F->cap);
        }
        F->p[F->n++] = strdup(p);
    }
    closedir(d);
}

static int cmp_path(const void *a, const void *b)
{
    return strcasecmp(*(char *const *)a, *(char *const *)b);
}

/* Does the fix WAD f only replace maps the main WAD m has? */
static int fixes(const wad_info *f, const wad_info *m)
{
    if (!f->only_maps || !f->nmaps || f->nmaps > 64)
        return 0;
    for (int i = 0; i < f->nmaps; i++) {
        int found = 0;
        for (int j = 0; j < m->nmaps && j < 64 && !found; j++)
            found = strcasecmp(f->maps[i], m->maps[j]) == 0;
        if (!found)
            return 0;
    }
    return 1;
}

/* the stem of a path's file name, upper case ("av/AV.DEH" -> "AV") */
static void stem(char *out, size_t n, const char *path)
{
    snprintf(out, n, "%s", base_name(path));
    char *dot = strrchr(out, '.');
    if (dot)
        *dot = 0;
    upper(out);
}

static void scan_folder(list *L, const char *dir, const char *name)
{
    char top[MOD_PATH];
    if ((size_t)snprintf(top, sizeof(top), "%s/%s", dir, name) >= sizeof(top))
        return;
    files F = { 0 };
    collect(&F, top, 0);
    if (F.n)
        qsort(F.p, (size_t)F.n, sizeof(char *), cmp_path);

    int nw = 0, packed_zip = 0, packed_exe = 0;
    int *wi = calloc((size_t)F.n + 1, sizeof(int));
    wad_info *info = calloc((size_t)F.n + 1, sizeof(wad_info));
    for (int i = 0; i < F.n; i++) {
        if (ends_with(F.p[i], ".wad") && scan_info(F.p[i], &info[nw]) &&
            info[nw].nlumps > 0)
            wi[nw++] = i;
        else if (ends_with(F.p[i], ".zip") || ends_with(F.p[i], ".pk3") ||
                 ends_with(F.p[i], ".pk7"))
            packed_zip = 1;
        else if (ends_with(F.p[i], ".exe") || ends_with(F.p[i], ".rar") ||
                 ends_with(F.p[i], ".7z"))
            packed_exe = 1;
    }

    if (!nw) {
        /* nothing playable: say why, if it's a packed download */
        if (packed_zip || packed_exe) {
            mod_entry *e = add(L);
            snprintf(e->label, sizeof(e->label), "%.90s/", name);
            snprintf(e->key, sizeof(e->key), "%s", top);
            snprintf(e->tag, sizeof(e->tag), packed_zip ? "UNZIP FIRST" : "UNPACK FIRST");
            if (packed_zip)
                say(e->why1, e->why2, sizeof(e->why1),
                    "IT'S STILL ZIPPED: UNZIP IT ON A",
                    "COMPUTER AND COPY THE FILES OVER");
            else
                say(e->why1, e->why2, sizeof(e->why1),
                    "IT'S PACKED IN A PROGRAM (.EXE/.RAR):",
                    "UNPACK IT ON A COMPUTER (7-ZIP)");
        }
        goto done;
    }

    /* the main PWAD: the most maps (then the biggest directory) */
    int main_k = -1;
    for (int k = 0; k < nw; k++) {
        if (info[k].kind != 2)
            continue;
        if (main_k < 0 || info[k].nmaps > info[main_k].nmaps ||
            (info[k].nmaps == info[main_k].nmaps && info[k].nlumps > info[main_k].nlumps))
            main_k = k;
    }

    for (int k = 0; k < nw; k++) {
        const char *p = F.p[wi[k]];
        char label[160];
        snprintf(label, sizeof(label), "%.70s/%.80s", name, base_name(p));
        if (k == main_k || (main_k >= 0 && fixes(&info[k], &info[main_k])))
            continue;
        wad_entry(L, p, label, &info[k]);       /* IWADs, other WADs */
    }
    if (main_k >= 0) {
        /* shown as the folder's name: it's the add-on */
        const char *p = F.p[wi[main_k]];
        char label[160];
        snprintf(label, sizeof(label), "%.90s", name);
        mod_entry *e = wad_entry(L, p, label, &info[main_k]);
        for (int k = 0; k < nw && e->nextra < MOD_MAXEXTRA; k++)
            if (k != main_k && info[k].kind == 2 && fixes(&info[k], &info[main_k]))
                snprintf(e->extra[e->nextra++], MOD_PATH, "%s", F.p[wi[k]]);
        /* its DeHackEd patch: the one named like it, else the only one */
        char want[128], s[128];
        int ndeh = 0, only = -1;
        stem(want, sizeof(want), p);
        for (int i = 0; i < F.n; i++) {
            if (!ends_with(F.p[i], ".deh") && !ends_with(F.p[i], ".bex"))
                continue;
            ndeh++;
            only = i;
            stem(s, sizeof(s), F.p[i]);
            if (strcmp(s, want) == 0)
                snprintf(e->deh, sizeof(e->deh), "%s", F.p[i]);
        }
        if (!e->deh[0] && ndeh == 1)
            snprintf(e->deh, sizeof(e->deh), "%s", F.p[only]);
    }

done:
    for (int i = 0; i < F.n; i++)
        free(F.p[i]);
    free(F.p);
    free(wi);
    free(info);
}

/* An add-on that only adds episodes to The Ultimate Doom (all its maps in
 * episodes 5 and up, with UMAPINFO): its first episode and its name from
 * UMAPINFO's "episode" line, else 0 */
static int episode_addon(const char *path, char *name, size_t n)
{
    wad_info w;
    if (scan_info(path, &w) != 2 || !w.umapinfo || w.doom2_maps || w.min_episode < 5)
        return 0;
    stem(name, n, path);
    wad_lump *l;
    int nl;
    wad_read_dir(path, &l, &nl);
    for (int i = nl - 1; i >= 0; i--)
        if (strcasecmp(l[i].name, "UMAPINFO") == 0) {
            char *t = (char *)read_lump(path, &l[i]);
            char *ep = t ? strcasestr(t, "episode") : NULL;
            /* episode = "M_EPI5", "SIGIL", "S" */
            char *q1 = ep ? strchr(ep, ',') : NULL;
            char *a = q1 ? strchr(q1, '"') : NULL;
            char *b = a ? strchr(a + 1, '"') : NULL;
            if (b && b - a - 1 > 0 && (size_t)(b - a - 1) < n) {
                memcpy(name, a + 1, (size_t)(b - a - 1));
                name[b - a - 1] = 0;
                upper(name);
            }
            free(t);
            break;
        }
    free(l);
    return w.min_episode;
}

/* The kind of an add-on's music (its first D_ lump): "MP3", "OGG",
 * "MIDI", or "" */
static void music_kind(const char *path, char *out, size_t n)
{
    out[0] = 0;
    wad_lump *l;
    int nl;
    if (!wad_read_dir(path, &l, &nl))
        return;
    FILE *f = fopen(path, "rb");
    for (int i = 0; f && i < nl && !out[0]; i++) {
        uint8_t b[4];
        if (strncasecmp(l[i].name, "D_", 2) || l[i].size < 4
            || fseek(f, (long)l[i].pos, SEEK_SET) || fread(b, 1, 4, f) != 4)
            continue;
        if (!memcmp(b, "ID3", 3) || (b[0] == 0xff && (b[1] & 0xe0) == 0xe0))
            snprintf(out, n, "MP3");
        else if (!memcmp(b, "OggS", 4))
            snprintf(out, n, "OGG");
        else if (!memcmp(b, "MUS\x1a", 4) || !memcmp(b, "MThd", 4))
            snprintf(out, n, "MIDI");
    }
    if (f)
        fclose(f);
    free(l);
}

static int cmp_label(const void *a, const void *b)
{
    return strcasecmp(((const mod_entry *)a)->label, ((const mod_entry *)b)->label);
}

int mods_scan(const char *dir, mod_entry **out)
{
    return mods_scan_dirs(&dir, 1, 0, out);
}

int mods_scan_dirs(const char *const *dirs, int ndirs, unsigned flat, mod_entry **out)
{
    list L = { 0 };
    *out = NULL;
    char **seen = NULL;         /* the names found so far (the first wins) */
    int nseen = 0, any = 0;
    for (int di = 0; di < ndirs; di++) {
        const char *dir = dirs[di];
        DIR *d = opendir(dir);
        if (!d)
            continue;
        any = 1;
        struct dirent *de;
        while ((de = readdir(d))) {
            /* skip hidden files, including macOS "._name.wad" companions */
            if (de->d_name[0] == '.' || strncmp(de->d_name, "__MACOSX", 8) == 0)
                continue;
            /* (a name an earlier folder has: that one's, as the Pi's
             * launcher does) */
            int dup = 0;
            for (int k = 0; k < nseen && !dup; k++)
                dup = strcmp(seen[k], de->d_name) == 0;
            if (dup)
                continue;
            seen = realloc(seen, sizeof(char *) * (size_t)(nseen + 1));
            seen[nseen++] = strdup(de->d_name);
            char p[MOD_PATH];
            if ((size_t)snprintf(p, sizeof(p), "%s/%s", dir, de->d_name) >= sizeof(p))
                continue;
            struct stat st;
            if (stat(p, &st) != 0)
                continue;
            if (((flat >> di) & 1) && (!S_ISREG(st.st_mode) || !ends_with(de->d_name, ".wad")))
                continue;
            if (S_ISDIR(st.st_mode)) {
                scan_folder(&L, dir, de->d_name);
                continue;
            }
            if (ends_with(de->d_name, ".wad")) {
                wad_info w;
                scan_info(p, &w);
                mod_entry *e = wad_entry(&L, p, de->d_name, &w);
                /* a patch next to it, named like it (AV.WAD + AV.DEH) */
                char deh[MOD_PATH];
                for (int x = 0; x < 2 && !e->iwad; x++) {
                    snprintf(deh, sizeof(deh), "%.*s%s", (int)(strlen(p) - 4), p,
                             x ? ".bex" : ".deh");
                    for (int c = 0; c < 2; c++) {
                        if (c)      /* and in capitals */
                            for (char *s = deh + strlen(dir) + 1; *s; s++)
                                *s = (char)toupper((unsigned char)*s);
                        if (stat(deh, &st) == 0)
                            snprintf(e->deh, sizeof(e->deh), "%s", deh);
                    }
                }
            } else if (ends_with(de->d_name, ".zip")) {
                mod_entry *e = add(&L);
                snprintf(e->label, sizeof(e->label), "%.90s", de->d_name);
                snprintf(e->key, sizeof(e->key), "%s", p);
                snprintf(e->tag, sizeof(e->tag), "UNZIP FIRST");
                say(e->why1, e->why2, sizeof(e->why1), "IT'S STILL ZIPPED: UNZIP IT ON A",
                    "COMPUTER AND COPY THE FILES OVER");
            }
        }
        closedir(d);
    }
    for (int k = 0; k < nseen; k++)
        free(seen[k]);
    free(seen);
    if (!any)
        return 0;

    /* SIGIL + SIGIL II together: the episode-only add-ons, in episode
     * order, as one game (when there are two episodes or more). Two
     * editions of one episode (SIGIL II's MIDI and MP3 ones): a game with
     * each, told apart by their music (or their file names) */
    {
        int idx[8], ep[8], k = 0;
        char names[8][40];
        for (int i = 0; i < L.n && k < 8; i++)
            if (!L.e[i].iwad && !L.e[i].why1[0] &&
                (ep[k] = episode_addon(L.e[i].path, names[k], sizeof(names[k]))))
                idx[k++] = i;
        for (int a = 0; a < k; a++)             /* by episode, then file */
            for (int b = a + 1; b < k; b++)
                if (ep[b] < ep[a] || (ep[b] == ep[a]
                                      && strcasecmp(L.e[idx[b]].path, L.e[idx[a]].path) < 0)) {
                    int t = ep[a]; ep[a] = ep[b]; ep[b] = t;
                    t = idx[a]; idx[a] = idx[b]; idx[b] = t;
                    char tn[40];
                    memcpy(tn, names[a], 40); memcpy(names[a], names[b], 40);
                    memcpy(names[b], tn, 40);
                }
        /* the episodes: where each one's editions start, and how many */
        int g0[8], gn[8], ng = 0;
        for (int a = 0; a < k; a++) {
            if (a && ep[a] == ep[a - 1])
                gn[ng - 1]++;
            else
                g0[ng] = a, gn[ng++] = 1;
        }
        /* an edition's word: its music's kind, if the editions differ in
         * it; else its file name */
        char word[8][40];
        for (int g = 0; g < ng; g++) {
            int same = 1;
            for (int a = g0[g]; a < g0[g] + gn[g]; a++) {
                music_kind(L.e[idx[a]].path, word[a], sizeof(word[a]));
                same &= !strcmp(word[a], word[g0[g]]) && word[a][0];
            }
            for (int a = g0[g]; gn[g] > 1 && a < g0[g] + gn[g]; a++)
                if (same || !word[a][0])
                    stem(word[a], sizeof(word[a]), L.e[idx[a]].path);
        }
        /* one game per choice of editions (at most 4) */
        int pick[8] = { 0 }, games = 0;
        while (ng > 1 && games < 4) {
            char label[96] = "DOOM", which[64] = "";
            mod_entry parts[8];
            int np = 0;
            for (int g = 0; g < ng; g++) {
                int a = g0[g] + pick[g];
                size_t l = strlen(label);
                snprintf(label + l, sizeof(label) - l, " + %.30s", names[a]);
                if (gn[g] > 1) {
                    l = strlen(which);
                    snprintf(which + l, sizeof(which) - l, "%s%.30s", l ? ", " : "", word[a]);
                }
                parts[np++] = L.e[idx[a]];
            }
            if (which[0]) {
                size_t l = strlen(label);
                snprintf(label + l, sizeof(label) - l, " (%s)", which);
            }
            /* each part with its own fix WADs, in episode order; the
             * first part's patch (one -deh per game) */
            mod_entry *e = add(&L);             /* (may move L.e) */
            snprintf(e->label, sizeof(e->label), "%s", label);
            snprintf(e->path, sizeof(e->path), "%s", parts[0].path);
            if (which[0])       /* (each its own; one edition: as before) */
                snprintf(e->key, sizeof(e->key), "together:%.240s+%.240s", parts[0].path,
                         parts[np - 1].path);
            else
                snprintf(e->key, sizeof(e->key), "together:%.480s", parts[0].path);
            for (int a = 0; a < np; a++) {
                if (a && e->nextra < MOD_MAXEXTRA)
                    snprintf(e->extra[e->nextra++], MOD_PATH, "%s", parts[a].path);
                for (int x = 0; x < parts[a].nextra && e->nextra < MOD_MAXEXTRA; x++)
                    snprintf(e->extra[e->nextra++], MOD_PATH, "%s", parts[a].extra[x]);
                if (!e->deh[0] && parts[a].deh[0])
                    snprintf(e->deh, sizeof(e->deh), "%s", parts[a].deh);
            }
            games++;
            /* the next choice */
            int g = ng - 1;
            while (g >= 0 && ++pick[g] == gn[g])
                pick[g--] = 0;
            if (g < 0)
                break;
        }
    }

    if (L.n)
        qsort(L.e, (size_t)L.n, sizeof(mod_entry), cmp_label);
    *out = L.e;
    return L.n;
}

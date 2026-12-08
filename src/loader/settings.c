/*
 * settings.c - see settings.h.
 */
#define _GNU_SOURCE
#include "settings.h"
#include "../platform/bootrw.h"

#include <dirent.h>
#include <fcntl.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <strings.h>
#include <unistd.h>

static const char *ON_OFF_V[] = { "1", "0" }, *ON_OFF_N[] = { "ON", "OFF" };
static const char *FPS_V[] = { "1", "0" };
static const char *FPS_N[] = { "SMOOTH 60 FPS", "CLASSIC 35 FPS" };
static const char *STATS_V[] = { "off", "simple", "verbose" };
static const char *STATS_N[] = { "OFF", "SIMPLE", "VERBOSE" };
static const char *FIT_V[] = { "aspect", "square" };
static const char *FIT_N[] = { "4:3 (ORIGINAL)", "SQUARE PIXELS" };
static const char *HIRES_V[] = { "0", "1" };
static const char *HIRES_N[] = { "CLASSIC", "HIGH 640X400" };

/* soundfont choice: "" = automatic, then every .sf2 in the folder */
static const char **sf_values, **sf_names;
static char **sf_files, **sf_shown;
static int nsf;

static setting VIDEO[] = {
    { "FRAME RATE", "RDOOM_UNCAPPED", OPT_CHOICE, 2, FPS_V, FPS_N, 0, 0, 0, 0, NULL, 0, -1, 0, 0 },
    { "MOUSE NOVERT", "RDOOM_NOVERT", OPT_CHOICE, 2, ON_OFF_V, ON_OFF_N, 0, 0, 0, 0, NULL, 0, -1, 0, 0 },
    { "STATS", "RDOOM_STATS", OPT_CHOICE, 3, STATS_V, STATS_N, 0, 0, 0, 0, NULL, 0, -1, 0, 0 },
    { "SCALING", "RDOOM_FIT", OPT_CHOICE, 2, FIT_V, FIT_N, 0, 0, 0, 0, NULL, 0, -1, 0, 0 },
    /* hi-res: Smooth only (needs FRAME RATE, entry 0, on smooth) */
    { "DETAIL", "RDOOM_HIRES", OPT_CHOICE, 2, HIRES_V, HIRES_N, 0, 0, 0, 0, NULL, 0, 0, 0, 0 },
};

static setting AUDIO[] = {
    { "MUSIC", "RDOOM_MUSIC", OPT_CHOICE, 2, ON_OFF_V, ON_OFF_N, 0, 0, 0, 0, NULL, 0, -1, 0, 0 },
    { "SOUNDFONT", "RDOOM_SOUNDFONT", OPT_CHOICE, 1, NULL, NULL, 0, 0, 0, 0, NULL, 0, 0, 0, 0 },
    { "MUSIC LEVEL", "RDOOM_MUSIC_GAIN", OPT_RANGE, 0, NULL, NULL, -12, 12, 1, 1, " DB", 0, 0, 0, 0 },
    { "REVERB", "RDOOM_MUSIC_REVERB", OPT_CHOICE, 2, ON_OFF_V, ON_OFF_N, 0, 0, 0, 0, NULL, 0, 0, 0, 0 },
    { "REVERB AMOUNT", "RDOOM_MUSIC_REVERB_LEVEL", OPT_RANGE, 0, NULL, NULL, 0, 100, 10, 0, "%", 50, 3, 0, 0 },
};

static setting BINDINGS[] = {
    { "ALWAYS RUN", "RDOOM_ALWAYS_RUN", OPT_CHOICE, 2, ON_OFF_V, ON_OFF_N, 0, 0, 0, 0, NULL, 0, -1, 0, 0 },
};

static struct { setting *s; int n; } PAGES[PAGE_COUNT] = {
    { VIDEO, sizeof(VIDEO) / sizeof(VIDEO[0]) },
    { AUDIO, sizeof(AUDIO) / sizeof(AUDIO[0]) },
    { BINDINGS, sizeof(BINDINGS) / sizeof(BINDINGS[0]) },
};

static int dirty;

static int has_sf2_ext(const char *n)
{
    size_t l = strlen(n);
    return l > 4 && strcasecmp(n + l - 4, ".sf2") == 0;
}

static int cmp_name(const void *a, const void *b)
{
    return strcasecmp(*(char *const *)a, *(char *const *)b);
}

static void scan_soundfonts(void)
{
    const char *dir = getenv("RDOOM_SOUNDFONT_DIR");
    if (!dir || !*dir)
        dir = "/boot/SoundFonts";
    int cap = 0;
    nsf = 0;
    DIR *d = opendir(dir);
    if (d) {
        struct dirent *e;
        while ((e = readdir(d)))
            if (e->d_name[0] != '.' && has_sf2_ext(e->d_name)) {
                if (nsf == cap) {
                    cap = cap ? cap * 2 : 16;
                    sf_files = realloc(sf_files, sizeof(char *) * (size_t)cap);
                }
                sf_files[nsf++] = strdup(e->d_name);
            }
        closedir(d);
    }
    if (nsf)
        qsort(sf_files, (size_t)nsf, sizeof(char *), cmp_name);
    sf_values = malloc(sizeof(char *) * (size_t)(nsf + 1));
    sf_names = malloc(sizeof(char *) * (size_t)(nsf + 1));
    sf_shown = malloc(sizeof(char *) * (size_t)(nsf + 1));
    sf_values[0] = "";
    sf_names[0] = "AUTO";
    for (int i = 0; i < nsf; i++) {
        sf_shown[i] = strndup(sf_files[i], strlen(sf_files[i]) - 4); /* no .sf2 */
        sf_values[i + 1] = sf_files[i];
        sf_names[i + 1] = sf_shown[i];
    }
    AUDIO[1].values = sf_values;
    AUDIO[1].names = sf_names;
    AUDIO[1].n = nsf + 1;
}

static const char *settings_path(void)
{
    const char *path = getenv("RDOOM_LOADER_SETTINGS");
    return path && *path ? path : "/boot/rdoom/settings.env";
}

/* Which options are already in the settings file (set in an earlier
 * session): they stay in it when it is rewritten. */
static void mark_saved(void)
{
    FILE *f = fopen(settings_path(), "r");
    if (!f)
        return;
    char line[512];
    while (fgets(line, sizeof(line), f))
        for (int p = 0; p < PAGE_COUNT; p++)
            for (int i = 0; i < PAGES[p].n; i++) {
                size_t n = strlen(PAGES[p].s[i].env);
                if (strncmp(line, PAGES[p].s[i].env, n) == 0 && line[n] == '=')
                    PAGES[p].s[i].saved = 1;
            }
    fclose(f);
}

static void load(setting *s)
{
    const char *v = getenv(s->env);
    s->cur = s->dflt;
    /* before v1.2.0 the stats were an on/off FPS counter: the game still
     * reads RDOOM_SHOW_FPS=1 as "simple", so show that too */
    if (!v && strcmp(s->env, "RDOOM_STATS") == 0) {
        const char *old = getenv("RDOOM_SHOW_FPS");
        if (old && atoi(old)) {
            s->cur = 1;
            /* and keep it: settings.env is rewritten with only the saved
             * options, which would drop the old RDOOM_SHOW_FPS line */
            s->saved = 1;
        }
        return;
    }
    if (!v)
        return;
    if (s->kind == OPT_CHOICE) {
        if (strcmp(s->env, "RDOOM_SOUNDFONT") == 0 && strchr(v, '/')) {
            const char *b = strrchr(v, '/');
            v = b + 1;                  /* a path: match its file name */
        }
        for (int i = 0; i < s->n; i++)
            if (strcasecmp(v, s->values[i]) == 0)
                s->cur = i;
    } else if (*v) {
        double d = atof(v);
        int x = (int)(d >= 0 ? d + 0.5 : d - 0.5);
        x = s->lo + (x - s->lo + s->step / 2) / s->step * s->step;
        s->cur = x < s->lo ? s->lo : x > s->hi ? s->hi : x;
    }
}

void settings_init(void)
{
    scan_soundfonts();
    for (int p = 0; p < PAGE_COUNT; p++)
        for (int i = 0; i < PAGES[p].n; i++)
            load(&PAGES[p].s[i]);
    mark_saved();
    dirty = 0;
}

setting *settings_page(int page, int *n)
{
    *n = PAGES[page].n;
    return PAGES[page].s;
}

void setting_text(const setting *s, char *buf, size_t n)
{
    if (s->kind == OPT_CHOICE)
        snprintf(buf, n, "%s", s->names[s->cur]);
    else if (s->show_sign)
        snprintf(buf, n, "%+d%s", s->cur, s->unit);
    else
        snprintf(buf, n, "%d%s", s->cur, s->unit);
}

int setting_change(setting *s, int dir)
{
    int old = s->cur;
    if (s->kind == OPT_CHOICE) {
        if (s->n > 1)
            s->cur = (s->cur + (dir > 0 ? 1 : s->n - 1)) % s->n;
    } else {
        s->cur += dir * s->step;
        if (s->cur < s->lo) s->cur = s->lo;
        if (s->cur > s->hi) s->cur = s->hi;
    }
    if (s->cur != old)
        dirty = s->saved = 1;
    return s->cur != old;
}

int setting_active(const setting *page, int i)
{
    for (int d = page[i].dep, guard = 0; d >= 0 && guard < 8; d = page[d].dep, guard++)
        if (page[d].kind != OPT_CHOICE || page[d].cur != 0)
            return 0;
    return 1;
}

/* single-quoted for sh */
static void put_quoted(FILE *f, const char *v)
{
    fputc('\'', f);
    for (; *v; v++)
        if (*v == '\'')
            fputs("'\\''", f);
        else
            fputc(*v, f);
    fputc('\'', f);
}

static int settings_write(const char *path, const char *tmp);

int settings_save(void)
{
    if (!dirty)
        return 0;
    const char *path = settings_path();
    char tmp[1024];
    snprintf(tmp, sizeof(tmp), "%s.new", path);
    rb_writable(1);         /* the card is read-only otherwise (bootrw.h) */
    int r = settings_write(path, tmp);
    rb_writable(0);         /* read-only again: flushed, the card clean */
    return r;
}

static int settings_write(const char *path, const char *tmp)
{
    FILE *f = fopen(tmp, "w");
    if (!f) {
        perror(tmp);
        return -1;
    }
    fprintf(f, "# Written by the boot menu's Options pages: the options changed\n"
               "# in the menu. Read after rdoom.env, so these win; delete this\n"
               "# file to go back to rdoom.env.\n");
    for (int p = 0; p < PAGE_COUNT; p++)
        for (int i = 0; i < PAGES[p].n; i++) {
            const setting *s = &PAGES[p].s[i];
            if (!s->saved)
                continue;
            fprintf(f, "%s=", s->env);
            if (s->kind == OPT_CHOICE)
                put_quoted(f, s->values[s->cur]);
            else
                fprintf(f, "%d", s->cur);
            fputc('\n', f);
        }
    /* write it out completely before replacing the old file: the FAT
     * partition may lose power at any time */
    if (fflush(f) != 0 || fsync(fileno(f)) != 0) {
        fclose(f);
        remove(tmp);
        return -1;
    }
    fclose(f);
    if (rename(tmp, path) != 0) {
        perror(path);
        remove(tmp);
        return -1;
    }
    /* and the folder entry, so the rename itself is on the card */
    char dir[1024];
    snprintf(dir, sizeof(dir), "%s", path);
    char *slash = strrchr(dir, '/');
    if (slash) {
        *(slash == dir ? slash + 1 : slash) = 0;
        int fd = open(dir, O_RDONLY);
        if (fd >= 0) {
            fsync(fd);
            close(fd);
        }
    }
    dirty = 0;
    fprintf(stderr, "loader: settings saved to %s\n", path);
    return 0;
}

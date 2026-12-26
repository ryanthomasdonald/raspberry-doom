/*
 * settings.c - see settings.h.
 */
#define _GNU_SOURCE
#include "settings.h"
#include "../platform/bootrw.h"
#include "../platform/sflevel.h"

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
static const char *SHIFT_V[] = { "0", "1", "2" };     /* RDOOM_MOUSE_SHIFT */
static const char *SHIFT_N[] = { "X1", "X2", "X4" };
/* (HIGH first: an option that depends on another needs its choice 0) */
static const char *HIRES_V[] = { "1", "0" };
static const char *HIRES_N[] = { "HIGH", "NORMAL" };

/* soundfont choice: "" = automatic, then every .sf2 in the folder */
static const char **sf_values, **sf_names;
static char **sf_files, **sf_shown;
static int nsf;

/* The frame rate first: it decides which of the rest apply (Classic is
 * vanilla throughout: Smooth-only options are greyed, with a note).
 * BUFFERED SCALING (v1.8.0) needs high detail: each frame is scaled on
 * the other cores while the next is drawn, for one frame more latency. */
static setting VIDEO[] = {
    { "FRAME RATE", "RDOOM_UNCAPPED", OPT_CHOICE, 2, FPS_V, FPS_N, 0, 0, 0, 0, NULL, 0, -1, 0, 0, NULL },
    { "DETAIL", "RDOOM_HIRES", OPT_CHOICE, 2, HIRES_V, HIRES_N, 0, 0, 0, 0, NULL, 1, 0, 0, 0, "SMOOTH ONLY" },
    { "BUFFERED SCALING", "RDOOM_BUFFERED", OPT_CHOICE, 2, ON_OFF_V, ON_OFF_N, 0, 0, 0, 0, NULL, 1, 1, 0, 0, "HIGH ONLY" },
    { "SCALING", "RDOOM_FIT", OPT_CHOICE, 2, FIT_V, FIT_N, 0, 0, 0, 0, NULL, 0, -1, 0, 0, NULL },
    { "STATS", "RDOOM_STATS", OPT_CHOICE, 3, STATS_V, STATS_N, 0, 0, 0, 0, NULL, 0, -1, 0, 0, NULL },
};

/* What each Video option does, shown under the page for the one under the
 * cursor (the HUD font: upper case). Enough for a power user to know what
 * happens underneath, plain enough to pick the right setting. */
static const char *VIDEO_INFO[] = {
    "SMOOTH: 60 FPS (OR THE SCREEN'S OWN RATE); MOVEMENT IS BLENDED BETWEEN "
    "DOOM'S 35 GAME TICS PER SECOND. CLASSIC: DOOM EXACTLY AS IN 1993, 35 FPS. "
    "THE GAME ITSELF PLAYS THE SAME EITHER WAY.",
    "NORMAL: DOOM'S OWN 320X200. HIGH: THE 3D VIEW AND AUTOMAP AT 640X400, FOR "
    "SHARPER WALLS AND MONSTERS (MENUS AND STATUS BAR UNCHANGED). TWICE THE "
    "DRAWING WORK, SO HUGE MAPS MAY DIP BELOW 60 FPS.",
    "SCALES EACH FINISHED FRAME ON THE SPARE CPU CORES WHILE THE NEXT IS DRAWN, "
    "SO HUGE MAPS HOLD 60 FPS IN HIGH DETAIL. ADDS ONE FRAME (ABOUT 17 MS) OF "
    "INPUT LAG: ONLY TURN ON IF BIG MAPS CONSISTENTLY DIP BELOW 60.",
    "4:3: FILLS THE SCREEN'S HEIGHT IN THE SHAPE DOOM WAS MADE FOR - 1990S CRT "
    "MONITORS (TALLER, SMOOTHLY BLENDED PIXELS). SQUARE PIXELS: WHOLE-NUMBER "
    "SCALING, RAZOR SHARP, BUT A LITTLE FLATTER AND SMALLER.",
    "SIMPLE: FRAME RATE, FRAME TIME, CPU LOAD, AND TEMPERATURE. VERBOSE: A PANEL "
    "OF WHERE EACH FRAME'S TIME GOES (DRAWING, SCALING, WAITING FOR THE "
    "SCREEN), CORE LOADS, CLOCK, RAM, MUSIC, THROTTLING.",
};

static setting AUDIO[] = {
    { "MUSIC", "RDOOM_MUSIC", OPT_CHOICE, 2, ON_OFF_V, ON_OFF_N, 0, 0, 0, 0, NULL, 0, -1, 0, 0, NULL },
    { "SOUNDFONT", "RDOOM_SOUNDFONT", OPT_CHOICE, 1, NULL, NULL, 0, 0, 0, 0, NULL, 0, 0, 0, 0, NULL },
    { "MUSIC LEVEL", "RDOOM_MUSIC_GAIN", OPT_RANGE, 0, NULL, NULL, -12, 12, 1, 1, " DB", 0, 0, 0, 0, NULL },
    { "REVERB", "RDOOM_MUSIC_REVERB", OPT_CHOICE, 2, ON_OFF_V, ON_OFF_N, 0, 0, 0, 0, NULL, 0, 0, 0, 0, NULL },
    { "REVERB AMOUNT", "RDOOM_MUSIC_REVERB_LEVEL", OPT_RANGE, 0, NULL, NULL, 0, 100, 10, 0, "%", 50, 3, 0, 0, NULL },
    /* recorded music (MP3/OGG lumps, e.g. SIGIL II's MP3 edition): its own
     * level, as no soundfont is involved; up to +6 dB, where SIGIL II's
     * loudest moment reaches full scale at the top of the music slider */
    { "MP3/OGG LEVEL", "RDOOM_STREAM_GAIN", OPT_RANGE, 0, NULL, NULL, -12, 6, 1, 1, " DB", 0, 0, 0, 0, NULL },
};

/* (followed on the page by the keys and mouse buttons: bindings.c) */
static setting CONTROLS[] = {
    { "ALWAYS RUN", "RDOOM_ALWAYS_RUN", OPT_CHOICE, 2, ON_OFF_V, ON_OFF_N, 0, 0, 0, 0, NULL, 0, -1, 0, 0, NULL },
    { "MOUSE NOVERT", "RDOOM_NOVERT", OPT_CHOICE, 2, ON_OFF_V, ON_OFF_N, 0, 0, 0, 0, NULL, 0, -1, 0, 0, NULL },
    { "MOUSE SPEED", "RDOOM_MOUSE_SHIFT", OPT_CHOICE, 3, SHIFT_V, SHIFT_N, 0, 0, 0, 0, NULL, 1, -1, 0, 0, NULL },
};

static struct { setting *s; int n; } PAGES[PAGE_COUNT] = {
    { VIDEO, sizeof(VIDEO) / sizeof(VIDEO[0]) },
    { AUDIO, sizeof(AUDIO) / sizeof(AUDIO[0]) },
    { CONTROLS, sizeof(CONTROLS) / sizeof(CONTROLS[0]) },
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

/* ---- the music level, per soundfont ----
 *
 * Soundfonts differ wildly in loudness, so MUSIC LEVEL is remembered for
 * each one: choosing a soundfont brings back its level (if it has none
 * yet, its default: sf_default_level, 0 dB but for the bundled one). Kept
 * in soundfont-levels.txt next to the settings file, one "<level> <file
 * name>" per line; the level of the soundfont in use also goes to the
 * settings file as RDOOM_MUSIC_GAIN, which DOOM reads.
 *
 * Up to v1.9.0 the bundled soundfont's default was 0 dB, and was written
 * down like a level the player chose. A file without LEVELS_V2 is from
 * then: a 0 for it becomes its default now, once. */
#define LEVELS_V2 "# 2.0"       /* (older versions skip the line) */
#define SF_AUDIO 1              /* AUDIO[]: SOUNDFONT */
#define LEVEL_AUDIO 2           /* AUDIO[]: MUSIC LEVEL */
#define BUNDLED_SF2 SF_BUNDLED         /* (as in platform/music.c) */
static struct { char *name; int level; } lv[64];
static int nlv, lv_dirty, lv_force, lv_old;

static void levels_path(char *out, size_t n)
{
    snprintf(out, n, "%s", settings_path());
    char *slash = strrchr(out, '/');
    snprintf(slash ? slash + 1 : out, n - (size_t)(slash ? slash + 1 - out : 0),
             "soundfont-levels.txt");
}

/* the soundfont DOOM will play: the chosen one, or for AUTO the first of
 * the user's (then the bundled one), as platform/music.c picks it */
static const char *current_sf(void)
{
    if (AUDIO[SF_AUDIO].cur > 0)
        return sf_files[AUDIO[SF_AUDIO].cur - 1];
    for (int i = 0; i < nsf; i++)
        if (strcasecmp(sf_files[i], BUNDLED_SF2) != 0)
            return sf_files[i];
    return nsf ? sf_files[0] : "";
}

static int level_find(const char *name)
{
    for (int i = 0; i < nlv; i++)
        if (strcasecmp(lv[i].name, name) == 0)
            return i;
    return -1;
}

static void level_put(const char *name, int level)
{
    if (!*name)
        return;
    int i = level_find(name);
    if (i < 0) {
        if (nlv == (int)(sizeof(lv) / sizeof(lv[0])))
            return;
        i = nlv++;
        lv[i].name = strdup(name);
    } else if (lv[i].level == level)
        return;
    lv[i].level = level;
    lv_dirty = 1;
}

static void levels_load(void)
{
    char path[1024], line[600];
    levels_path(path, sizeof(path));
    FILE *f = fopen(path, "r");
    lv_old = 1;
    if (f) {
        while (fgets(line, sizeof(line), f)) {
            int level, off = 0;
            if (strncmp(line, LEVELS_V2, strlen(LEVELS_V2)) == 0)
                lv_old = 0;
            if (sscanf(line, "%d %n", &level, &off) != 1 || !off)
                continue;
            char *name = line + off;
            name[strcspn(name, "\r\n")] = 0;
            level_put(name, level);
        }
        fclose(f);
    }
    lv_dirty = 0;
    /* the soundfont in use: its remembered level; or, the first time
     * (e.g. after an upgrade), remember the level it has now */
    int i = level_find(current_sf());
    if (lv_old) {
        const char *e = getenv(AUDIO[LEVEL_AUDIO].env);
        int b = level_find(BUNDLED_SF2);
        if (b >= 0 && lv[b].level == 0)
            level_put(BUNDLED_SF2, sf_default_level(BUNDLED_SF2));
        else if (i < 0 && strcasecmp(current_sf(), BUNDLED_SF2) == 0 &&
                 AUDIO[LEVEL_AUDIO].saved && e && *e && atof(e) == 0) {
            level_put(BUNDLED_SF2, sf_default_level(BUNDLED_SF2));
            i = level_find(BUNDLED_SF2);
        }
        lv_dirty = 1;           /* (with the mark, at the next save) */
    }
    if (i >= 0 && AUDIO[LEVEL_AUDIO].cur != lv[i].level) {
        /* and DOOM must get it too (settings.env), whatever rdoom.env says */
        AUDIO[LEVEL_AUDIO].cur = lv[i].level;
        AUDIO[LEVEL_AUDIO].saved = 1;
        lv_force = 1;
    } else if (i < 0) {
        /* none remembered: the level in the settings file, or one set by
         * hand in rdoom.env, else the soundfont's default */
        const char *e = getenv(AUDIO[LEVEL_AUDIO].env);
        int dflt = sf_default_level(current_sf());
        if (!AUDIO[LEVEL_AUDIO].saved && !(e && *e) &&
            AUDIO[LEVEL_AUDIO].cur != dflt) {
            AUDIO[LEVEL_AUDIO].cur = dflt;
            AUDIO[LEVEL_AUDIO].saved = 1;
            lv_force = 1;               /* DOOM must get it too */
        }
        level_put(current_sf(), AUDIO[LEVEL_AUDIO].cur);
    }
}

static int levels_write(void)
{
    if (!lv_dirty)
        return 0;
    char path[1024], tmp[1100];
    levels_path(path, sizeof(path));
    snprintf(tmp, sizeof(tmp), "%s.new", path);
    FILE *f = fopen(tmp, "w");
    if (!f)
        return -1;
    fprintf(f, LEVELS_V2 "\n");
    for (int i = 0; i < nlv; i++)
        fprintf(f, "%d %s\n", lv[i].level, lv[i].name);
    int ok = fflush(f) == 0 && fsync(fileno(f)) == 0;
    ok &= fclose(f) == 0;
    if (!ok || rename(tmp, path) != 0) {
        remove(tmp);
        return -1;
    }
    lv_dirty = 0;
    return 0;
}

/* after a change on the Audio page */
static void levels_follow(const setting *s)
{
    if (s == &AUDIO[SF_AUDIO]) {
        /* a new soundfont: its own level, its default if none yet */
        int i = level_find(current_sf());
        int level = i >= 0 ? lv[i].level : sf_default_level(current_sf());
        if (AUDIO[LEVEL_AUDIO].cur != level)
            AUDIO[LEVEL_AUDIO].cur = level;
        AUDIO[LEVEL_AUDIO].saved = 1;
        level_put(current_sf(), level);
    } else if (s == &AUDIO[LEVEL_AUDIO]) {
        level_put(current_sf(), s->cur);
    }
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
    levels_load();
    dirty = lv_force;
}

const char *settings_info(int page, int i)
{
    if (page == PAGE_VIDEO && i >= 0 && i < (int)(sizeof(VIDEO_INFO) / sizeof(VIDEO_INFO[0])))
        return VIDEO_INFO[i];
    return NULL;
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
    if (s->cur != old) {
        dirty = s->saved = 1;
        levels_follow(s);
    }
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
    if (levels_write() != 0)
        r = -1;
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

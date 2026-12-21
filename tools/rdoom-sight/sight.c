/*
 * rdoom-sight - build Raspberry DOOM's sight tables on a computer.
 *
 * Big add-ons often ship maps without a sight table (REJECT), and the Pi
 * builds those itself: the boot menu offers to before an add-on's first
 * game. That's all four cores for hours on a big megawad. This does the
 * same on a Mac or a Linux PC, many times faster, straight onto the SD
 * card: put the card in, run rdoom-sight, put the card back in the Pi.
 *
 * It is the Pi's own code: the boot menu's (src/loader: which games are
 * on the card, which IWAD each add-on needs, the folder names) and DOOM's
 * (built without display or sound, "make VIDEO=none"), which this same
 * program runs as a child for each game ("rdoom-sight -iwad ...
 * -buildreject MAP01 ..."). The tables come out identical, to the byte,
 * to the Pi's own; DOOM finds them by their maps' shapes.
 *
 *   rdoom-sight                     find the card, list its games, ask
 *   rdoom-sight /Volumes/RDOOM      the card (or its WADs folder)
 *   rdoom-sight CARD all            every game that still needs tables
  *   rdoom-sight CARD 3 5            games 3 and 5 of the list
 *
 * (v1.9.0: Windows too, as rdoom-sight.exe: the card is a drive, E:.
 * And a card's two drives: RDOOMBOOT, the card above, and RDOOMDATA, the
 * rest of the card that the Pi makes on its first start; its games are
 * listed too, found by themselves.)
 */
#include <ctype.h>
#include <dirent.h>
#include <errno.h>
#include <limits.h>
#include <signal.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <strings.h>
#include <sys/stat.h>
#include <time.h>
#include <unistd.h>
#ifdef __APPLE__
#include <mach-o/dyld.h>
#include <spawn.h>
#endif
#ifdef _WIN32
#define WIN32_LEAN_AND_MEAN
#include <windows.h>
#endif

#include "addon.h"
#include "mods.h"
#include "tables.h"

#ifndef RDOOM_SIGHT_VERSION
#define RDOOM_SIGHT_VERSION "dev"
#endif

/* DOOM (DOOM/linuxdoom-1.10, i_main.c's part) */
extern int myargc;
extern char **myargv;
void D_DoomMain(void);

/* ------------------------------------------------------------ helpers */

static int is_dir(const char *p)
{
    struct stat st;
    return stat(p, &st) == 0 && S_ISDIR(st.st_mode);
}

static int is_file(const char *p)
{
    struct stat st;
    return stat(p, &st) == 0 && S_ISREG(st.st_mode);
}

static double now_s(void)
{
    struct timespec ts;
    clock_gettime(CLOCK_MONOTONIC, &ts);
    return ts.tv_sec + ts.tv_nsec / 1e9;
}

static const char *hms(double s, char *buf, size_t n)
{
    long t = (long)(s + 0.5);
    if (t >= 3600)
        snprintf(buf, n, "%ld:%02ld:%02ld", t / 3600, t / 60 % 60, t % 60);
    else
        snprintf(buf, n, "%ld:%02ld", t / 60, t % 60);
    return buf;
}

/* Windows' paths with forward slashes, as the rest of the code (and
 * DOOM) joins them */
static void slashes(char *p)
{
#ifdef _WIN32
    for (; *p; p++)
        if (*p == '\\')
            *p = '/';
#else
    (void)p;
#endif
}

/* This program's own file, to run again as DOOM. */
static int self_path(char *out, size_t n, const char *argv0)
{
#ifdef _WIN32
    DWORD r = GetModuleFileNameA(NULL, out, (DWORD)n);
    if (r > 0 && r < n)
        return 0;
#elif defined(__APPLE__)
    char tmp[PATH_MAX];
    uint32_t size = sizeof(tmp);
    if (_NSGetExecutablePath(tmp, &size) == 0 && realpath(tmp, out))
        return 0;
#else
    ssize_t r = readlink("/proc/self/exe", out, n - 1);
    if (r > 0) {
        out[r] = 0;
        return 0;
    }
#endif
    if (strchr(argv0, '/') && realpath(argv0, out))
        return 0;
    (void)n;
    return -1;
}

/* -------------------------------------------------------------- the card */

/* The card's boot partition, RDOOMBOOT: rdoom.env in its root (the
 * built-in WADs beside it since v1.9.0; before, a WADs folder) */
static int is_card(const char *dir)
{
    char p[PATH_MAX];
    snprintf(p, sizeof(p), "%s/rdoom.env", dir);
    return is_file(p);
}

/* A card's data partition (v1.9.0): RDOOMDATA, its WADs folder, and the
 * README.txt the Pi wrote there, or the drive's name (the folder it's
 * mounted at; on Windows, its label) */
static int is_data(const char *dir)
{
    char p[PATH_MAX], line[64] = "";
    snprintf(p, sizeof(p), "%s/WADs", dir);
    if (!is_dir(p))
        return 0;
    snprintf(p, sizeof(p), "%s/README.txt", dir);
    FILE *f = fopen(p, "r");
    if (f) {
        if (!fgets(line, sizeof(line), f))
            line[0] = 0;
        fclose(f);
        if (strncmp(line, "Raspberry DOOM: your games", 26) == 0)
            return 1;
    }
    const char *base = strrchr(dir, '/');
    base = base ? base + 1 : dir;
    if (strncasecmp(base, "RDOOMDATA", 9) == 0)
        return 1;
#ifdef _WIN32
    char root[8], label[MAX_PATH + 1];
    snprintf(root, sizeof(root), "%.2s\\", dir);
    if (strlen(dir) <= 3 && GetVolumeInformationA(root, label, sizeof(label), NULL, NULL,
                                                  NULL, NULL, 0)
        && strcasecmp(label, "RDOOMDATA") == 0)
        return 1;
#endif
    return 0;
}

static int add_cards_in(const char *parent, char found[][PATH_MAX], int n, int max,
                        int (*is_card)(const char *))
{
    DIR *d = opendir(parent);
    if (!d)
        return n;
    struct dirent *e;
    while ((e = readdir(d)) && n < max) {
        char p[PATH_MAX];
        if (e->d_name[0] == '.')
            continue;
        snprintf(p, sizeof(p), "%s/%s", parent, e->d_name);
        if (is_card(p))
            snprintf(found[n++], PATH_MAX, "%s", p);
        else if (strcmp(parent, "/media") == 0 || strcmp(parent, "/run/media") == 0)
            n = add_cards_in(p, found, n, max, is_card);   /* /media/<user>/<card> */
    }
    closedir(d);
    return n;
}

static int read_line(char *buf, size_t n)
{
    if (!fgets(buf, (int)n, stdin))
        return -1;
    buf[strcspn(buf, "\r\n")] = 0;
    return 0;
}

/* The card given (it, or its WADs folder), or the one plugged in; or
 * (is_data) its data drive. what: "card" or "data drive" (none: 1, and
 * nothing said). */
static int find_drive(const char *arg, char *out, int (*is_card)(const char *),
                      const char *what)
{
    if (arg) {
        char p[PATH_MAX];
                if (!realpath(arg, p)) {
            fprintf(stderr, "rdoom-sight: %s: %s\n", arg, strerror(errno));
            return -1;
        }
        slashes(p);
        /* "E:/" -> "E:" (the folder names are joined with '/') */
        {
            size_t l = strlen(p);
            if (l > 1 && p[l - 1] == '/' && !(l == 1))
                p[l - 1] = 0;
        }
        if (!is_card(p)) {
            char *slash = strrchr(p, '/');
            if (slash && strcasecmp(slash + 1, "WADs") == 0) {
                *slash = 0;
                if (!*p)
                    strcpy(p, "/");
            }
        }
        if (!is_card(p)) {
            fprintf(stderr, "rdoom-sight: %s isn't a Raspberry DOOM card (no "
                            "rdoom.env)\n", arg);
            return -1;
        }
        snprintf(out, PATH_MAX, "%s", p);
        return 0;
    }
        static char found[16][PATH_MAX];
    int n = 0;
#ifdef _WIN32
    /* the drives (A: and B: are floppies) */
    DWORD drives = GetLogicalDrives();
    for (int d = 2; d < 26 && n < 16; d++)
        if (drives & (1u << d)) {
            char p[4] = { (char)('A' + d), ':', 0, 0 };
            if (is_card(p))
                snprintf(found[n++], PATH_MAX, "%s", p);
        }
#endif
    n = add_cards_in("/Volumes", found, n, 16, is_card);
    n = add_cards_in("/media", found, n, 16, is_card);
    n = add_cards_in("/run/media", found, n, 16, is_card);
    n = add_cards_in("/mnt", found, n, 16, is_card);
    if (n == 0 && is_card == is_data)
        return 1;
    if (n == 0) {
        #ifdef _WIN32
        fprintf(stderr, "No Raspberry DOOM SD card found. Put the card in this computer\n"
                        "(or give its drive: rdoom-sight E:).\n");
#else
        fprintf(stderr, "No Raspberry DOOM SD card found. Put the card in this computer\n"
                        "(or give its folder: rdoom-sight /Volumes/NAME).\n");
#endif
        return -1;
    }
    int pick = 0;
    if (n > 1) {
        printf("Raspberry DOOM %ss found:\n", what);
        for (int i = 0; i < n; i++)
            printf("  %d. %s\n", i + 1, found[i]);
        printf("Which one? ");
        fflush(stdout);
        char line[32];
        if (read_line(line, sizeof(line)) != 0 || (pick = atoi(line) - 1) < 0 || pick >= n)
            return -1;
    }
    snprintf(out, PATH_MAX, "%s", found[pick]);
    return 0;
}

/* the card's two drives */
static int find_card(const char *arg, char *out)
{
    return find_drive(arg, out, is_card, "card");
}

static int find_data(char *out)
{
    /* (RDOOM_SIGHT_DATA: a folder as the data drive, for tests) */
    const char *e = getenv("RDOOM_SIGHT_DATA");
    if (e && *e) {
        snprintf(out, PATH_MAX, "%s", e);
        return is_data(out) ? 0 : 1;
    }
    return find_drive(NULL, out, is_data, "data drive");
}

/* ------------------------------------------------------------- the games */

typedef struct {
    const mod_entry *m;
    char iwad[PATH_MAX];
    const char *files[1 + MOD_MAXEXTRA];
    int nfiles;
    char game[256];
    char names[TABLES_MAXMAPS][9];
    int need, total;
    int state;                  /* tables_state */
    char why[160];              /* can't run here */
} game;

static char wad_dir[PATH_MAX];          /* RDOOMBOOT's WADs: its root (or
                                         * WADs folder, before v1.9.0) */
static int wad_flat;                    /* the root: its .wad files only */
static char data_dir[PATH_MAX + 8];     /* RDOOMDATA's ("" none) */
static char **wads;                     /* both folders' .wad files: paths */
static int nwads;

static int has_wad_ext(const char *n)
{
    size_t l = strlen(n);
    return l > 4 && strcasecmp(n + l - 4, ".wad") == 0;
}

/* (by file name, as the Pi's menu sorts them) */
static int cmp_name(const void *a, const void *b)
{
    const char *x = *(char *const *)a, *y = *(char *const *)b;
    return strcasecmp(strrchr(x, '/') ? strrchr(x, '/') + 1 : x,
                      strrchr(y, '/') ? strrchr(y, '/') + 1 : y);
}

/* as the boot menu's scan_wads(), of both drives' WADs folders as the
 * Pi's launcher puts them together (RDOOMDATA's first, where both have a
 * name) */
static void scan_wads(void)
{
    const char *dirs[2] = { data_dir, wad_dir };
    int cap = 0;
    for (int k = 0; k < 2; k++) {
        if (!dirs[k][0])
            continue;
        DIR *dir = opendir(dirs[k]);
        if (!dir)
            continue;
        struct dirent *e;
        while ((e = readdir(dir))) {
            if (e->d_name[0] == '.' || !has_wad_ext(e->d_name))
                continue;
            char full[PATH_MAX];
            snprintf(full, sizeof(full), "%s/%s", dirs[k], e->d_name);
            if (!is_file(full))
                continue;
            int dup = 0;
            for (int i = 0; i < nwads && !dup; i++)
                dup = strcmp(strrchr(wads[i], '/') + 1, e->d_name) == 0;
            if (dup)
                continue;
            if (nwads == cap) {
                cap = cap ? cap * 2 : 32;
                wads = realloc(wads, sizeof(char *) * (size_t)cap);
            }
            char p[PATH_MAX];
            snprintf(p, sizeof(p), "%s/%s", dirs[k], e->d_name);
            wads[nwads++] = strdup(p);
        }
        closedir(dir);
    }
    if (nwads)
        qsort(wads, (size_t)nwads, sizeof(char *), cmp_name);
}

/* as the boot menu's write_choice() and tables_offer() */
static void look(game *g, const mod_entry *m)
{
    char base[512], why1[64], why2[64];
    memset(g, 0, sizeof(*g));
    g->m = m;
    if (m->why1[0]) {
        snprintf(g->why, sizeof(g->why), "%s %s", m->why1, m->why2);
        return;
    }
    if (!m->iwad && addon_base(wad_dir, wads, nwads, m->path, base, sizeof(base),
                               why1, why2, sizeof(why1)) != 0) {
        snprintf(g->why, sizeof(g->why), "%s %s", why1, why2);
        return;
    }
    if (m->iwad || strchr(base, '/'))
        snprintf(g->iwad, sizeof(g->iwad), "%s", m->iwad ? m->path : base);
    else if (snprintf(g->iwad, sizeof(g->iwad), "%s/%s", wad_dir, base) >= (int)sizeof(g->iwad))
        g->iwad[0] = 0;
    /* the entry's own WADs, in load order (the IWAD ships its tables) */
    const char *w[1 + MOD_MAXEXTRA];
    int nw = 0;
    w[nw++] = m->path;
    for (int k = 0; k < m->nextra && nw < 1 + MOD_MAXEXTRA; k++)
        w[nw++] = m->extra[k];
    if (!m->iwad) {
        memcpy(g->files, w, sizeof(w));
        g->nfiles = nw;
    }
    tables_game_name(g->iwad, g->files, g->nfiles, g->game, sizeof(g->game));
    g->state = tables_state(g->game);
    g->need = tables_needed(w, nw, g->names, TABLES_MAXMAPS, &g->total);
}

/* ------------------------------------------------------------- building */

static volatile sig_atomic_t stop;

static void on_signal(int sig)
{
    (void)sig;
    stop = 1;
}

/* Build game g's tables, showing how it goes. 0 done, -1 stopped. */
static int build(game *g, int tty)
{
    tables_job job;
    int from = 0, last = 0;
    double t0 = now_s(), tmap = t0, tprint = 0;
    char a[32], b[32];

    printf("\n%s: %d of its %d maps need a sight table.\n", g->m->label, g->need,
           g->total);
    memset(&job, 0, sizeof(job));
    if (tables_start(&job, g->iwad, g->files, g->nfiles, g->m->deh, g->names, g->need) != 0) {
        fprintf(stderr, "rdoom-sight: couldn't start DOOM\n");
        return -1;
    }
    for (;;) {
        int r = tables_poll(&job);
        if (stop) {
            tables_cancel(&job);
            if (tty)
                printf("\r\033[K");
            printf("Stopped. The tables built so far are kept: run rdoom-sight again "
                   "to go on.\n");
            return -1;
        }
        /* a map finished: its line */
        while (last < job.done) {
            last++;
            double t = now_s();
            if (tty)
                printf("\r\033[K");
            printf("  %-8s %-14s %8s\n", g->names[from + last - 1],
                   last <= TABLES_MAXMAPS ? job.status[last - 1] : "",
                   hms(t - tmap, a, sizeof(a)));
            tmap = t;
        }
        if (r == 0) {
            /* DOOM stopped: at the end, or on a map it couldn't load */
            int next = from + (job.map > 0 ? job.map : 1);
            if (!job.finished && next < g->need && job.failed < 8) {
                printf("  %-8s DOOM couldn't load it; going on\n", g->names[next - 1]);
                from = next;
                last = 0;
                job.map = 0;
                job.done = 0;
                if (tables_start(&job, g->iwad, g->files, g->nfiles, g->m->deh,
                                 g->names + from, g->need - from) == 0)
                    continue;
            }
            break;
        }
        double t = now_s();
        if (tty && t - tprint > 0.5 && job.map > 0) {
            tprint = t;
            printf("\r\033[K  %-8s %3d%%   map %d of %d   total %s", job.name, job.percent,
                   from + job.map, g->need, hms(t - t0, b, sizeof(b)));
            fflush(stdout);
        }
        usleep(100000);
    }
    tables_mark(g->game, 1);
    printf("Done in %s. (Folder: rdoom/cache/sight/%s)\n", hms(now_s() - t0, a, sizeof(a)),
           g->game);
    return 0;
}

/* ------------------------------------------------------------------ main */

#ifdef _WIN32
/* Double-clicked, the program has a console window of its own, which
 * closes when it ends: keep it until Enter, so the summary can be read. */
static void pause_own_console(void)
{
    DWORD ids[2];
    if (GetConsoleProcessList(ids, 2) == 1) {
        printf("\nPress Enter to close this window.");
        fflush(stdout);
        char line[8];
        if (!fgets(line, sizeof(line), stdin))
            return;
    }
}
#endif

static void usage(void)
{
    printf("rdoom-sight %s - build Raspberry DOOM's sight tables on this computer\n\n"
           "  rdoom-sight              find the SD card, list its games, ask which\n"
           #ifdef _WIN32
           "  rdoom-sight CARD         the card's drive (e.g. E:)\n"
#else
           "  rdoom-sight CARD         the card's folder (e.g. /Volumes/RDOOM)\n"
#endif
           "  rdoom-sight CARD all     every game that still needs its tables\n"
           "  rdoom-sight CARD 2 5     games 2 and 5 of the list\n\n"
           "The tables go on the card (rdoom/cache/sight/<game>/), where the Pi\n"
           "finds them; the boot menu then doesn't offer to build them again.\n",
           RDOOM_SIGHT_VERSION);
}

int main(int argc, char **argv)
{
    /* run again as DOOM, to build one game's tables */
    for (int i = 1; i < argc; i++)
        if (strcmp(argv[i], "-buildreject") == 0) {
            myargc = argc;
            myargv = argv;
            D_DoomMain();
            return 0;
        }

    #ifdef _WIN32
    atexit(pause_own_console);
#endif
    const char *cardarg = NULL;
    int firstpick = 1;
    if (argc > 1 && (strcmp(argv[1], "-h") == 0 || strcmp(argv[1], "--help") == 0)) {
        usage();
        return 0;
    }
    if (argc > 1 && strcmp(argv[1], "--version") == 0) {
        printf("rdoom-sight %s\n", RDOOM_SIGHT_VERSION);
        return 0;
    }
    if (argc > 1 && !(strcmp(argv[1], "all") == 0 || isdigit((unsigned char)argv[1][0]))) {
        cardarg = argv[1];
        firstpick = 2;
    }

    char card[PATH_MAX], self[PATH_MAX], p[PATH_MAX + 32];
    if (find_card(cardarg, card) != 0)
        return 1;
    if (self_path(self, sizeof(self), argv[0]) != 0) {
        fprintf(stderr, "rdoom-sight: can't find my own program file\n");
        return 1;
    }
        slashes(self);
    printf("Card: %s\n", card);

    /* as the Pi's launcher (rdoom-launch), with the card here */
    /* its built-in WADs: in its root (v1.9.0), or its WADs folder */
    if (snprintf(wad_dir, sizeof(wad_dir), "%s/WADs", card) >= (int)sizeof(wad_dir)) {
        fprintf(stderr, "rdoom-sight: %s: too long a path\n", card);
        return 1;
    }
    if (!is_dir(wad_dir)) {
        snprintf(wad_dir, sizeof(wad_dir), "%s", card);
        wad_flat = 1;
    }
    setenv("DOOMWADDIR", wad_dir, 1);
    /* its data drive (RDOOMDATA), if it has one: the user's WADs, and
     * where the Pi keeps the user's folder (rdoom/: settings, saves,
     * tables) */
    char data[PATH_MAX], *user = card;
    if (find_data(data) == 0
        && snprintf(data_dir, sizeof(data_dir), "%s/WADs", data) < (int)sizeof(data_dir)) {
        printf("Its games' drive: %s\n", data);
        user = data;
    } else
        data_dir[0] = 0;
    snprintf(p, sizeof(p), "%s/rdoom", user);
    mkdir(p, 0755);
    setenv("HOME", p, 1);
    snprintf(p, sizeof(p), "%s/rdoom/saves", user);
    setenv("RDOOM_SAVEDIR", p, 1);
    setenv("RDOOM_DOOM_BIN", self, 1);
    unsetenv("RDOOM_BOOT_MOUNT");

    scan_wads();
    mod_entry *mods = NULL;
    const char *dirs[2] = { data_dir, wad_dir };
    int nmods = data_dir[0] ? mods_scan_dirs(dirs, 2, wad_flat ? 2u : 0u, &mods)
                            : mods_scan_dirs(dirs + 1, 1, wad_flat ? 1u : 0u, &mods);
    game *games = calloc((size_t)(nmods ? nmods : 1), sizeof(game));
    int *list = calloc((size_t)(nmods ? nmods : 1), sizeof(int));
    int n = 0, cant = 0;
    for (int i = 0; i < nmods; i++) {
        look(&games[i], &mods[i]);
        if (games[i].why[0])
            cant++;
        else if (games[i].need > 0)
            list[n++] = i;
    }

    if (n == 0) {
        printf("Every game on the card has its sight tables already (%d games",
               nmods - cant);
        if (cant)
            printf("; %d can't run on Raspberry DOOM", cant);
        printf(").\n");
        return 0;
    }
    printf("\nGames with maps that need a sight table:\n");
    for (int k = 0; k < n; k++) {
        const game *g = &games[list[k]];
        printf("  %2d. %-40.40s %3d of %3d maps%s\n", k + 1, g->m->label, g->need,
               g->total, g->state == 1 ? "   (built)" : g->state == 2 ? "   (not now)" : "");
    }

    /* which ones */
    int pick[256], npick = 0;
    char line[512];
    const char *src;
    if (argc > firstpick) {
        line[0] = 0;
        for (int i = firstpick; i < argc; i++) {
            strncat(line, argv[i], sizeof(line) - strlen(line) - 2);
            strcat(line, " ");
        }
        src = line;
    } else {
        printf("\nBuild which? (numbers, \"all\" for every one not built yet, "
               "Enter to quit): ");
        fflush(stdout);
        if (read_line(line, sizeof(line)) != 0)
            return 0;
        src = line;
    }
    for (const char *s = src; *s;) {
        while (*s == ' ' || *s == ',')
            s++;
        if (!*s)
            break;
        if (strncasecmp(s, "all", 3) == 0) {
            for (int k = 0; k < n && npick < 256; k++)
                if (games[list[k]].state != 1)
                    pick[npick++] = list[k];
            s += 3;
        } else if (isdigit((unsigned char)*s)) {
            int k = atoi(s) - 1;
            while (isdigit((unsigned char)*s))
                s++;
            if (k < 0 || k >= n) {
                fprintf(stderr, "rdoom-sight: no game %d in the list\n", k + 1);
                return 1;
            }
            if (npick < 256)
                pick[npick++] = list[k];
        } else {
            fprintf(stderr, "rdoom-sight: \"%s\"? (numbers from the list, or all)\n", s);
            return 1;
        }
    }
    if (npick == 0) {
        printf("Nothing to build.\n");
        return 0;
    }

        signal(SIGINT, on_signal);
    signal(SIGTERM, on_signal);
#ifdef SIGHUP
    signal(SIGHUP, on_signal);
#endif
#ifdef _WIN32
    /* don't let the PC fall asleep mid-build (until we exit) */
    SetThreadExecutionState(ES_CONTINUOUS | ES_SYSTEM_REQUIRED);
#endif
#ifdef __APPLE__
    {
        /* don't let the Mac fall asleep mid-build (caffeinate ends with us) */
        char pid[24];
        snprintf(pid, sizeof(pid), "%d", (int)getpid());
        char *cargv[] = { "caffeinate", "-i", "-w", pid, NULL };
        pid_t c;
        extern char **environ;
        posix_spawn(&c, "/usr/bin/caffeinate", NULL, NULL, cargv, environ);
    }
#endif
        int tty = isatty(1);
#ifdef _WIN32
    /* the progress line rewrites itself with ANSI codes (Windows 10 and
     * later: when the console takes them) */
    {
        HANDLE h = GetStdHandle(STD_OUTPUT_HANDLE);
        DWORD mode;
        if (tty && !(GetConsoleMode(h, &mode)
                     && SetConsoleMode(h, mode | 0x0004 /* VT processing */)))
            tty = 0;
    }
#endif
    for (int k = 0; k < npick; k++)
        if (build(&games[pick[k]], tty) != 0)
            return 130;
    printf("\nAll done. Eject the card safely, then put it back in the Pi.\n");
    return 0;
}

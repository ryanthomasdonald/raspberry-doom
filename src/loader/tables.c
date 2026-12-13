/*
 * tables.c - see tables.h.
 */
#define _GNU_SOURCE
#include "tables.h"
#include "wad.h"
#include "../platform/bootrw.h"

#include <ctype.h>
#include <errno.h>
#include <fcntl.h>
#include <signal.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <strings.h>
#include <sys/stat.h>
#include <sys/wait.h>
#include <time.h>
#include <unistd.h>

static double now_s(void)
{
    struct timespec t;
    clock_gettime(CLOCK_MONOTONIC, &t);
    return t.tv_sec + t.tv_nsec * 1e-9;
}

/* ------------------------------------------------------ which maps need one */

/* A map marker: ExMy or MAPxx (what DOOM can warp to). */
static int is_map_name(const char *n)
{
    if (n[0] == 'E' && isdigit((unsigned char)n[1]) && n[2] == 'M' &&
        isdigit((unsigned char)n[3]) && !n[4])
        return 1;
    return strncmp(n, "MAP", 3) == 0 && isdigit((unsigned char)n[3]) &&
           isdigit((unsigned char)n[4]) && !n[5];
}

/* REJECT missing, empty or all zero (as DOOM's p_reject.c decides). */
static int reject_empty(FILE *f, const wad_lump *l)
{
    if (strcmp(l->name, "REJECT") != 0 || l->size == 0)
        return 1;
    if (fseek(f, (long)l->pos, SEEK_SET) != 0)
        return 0;
    uint8_t buf[4096];
    uint32_t left = l->size;
    while (left) {
        size_t n = left < sizeof(buf) ? left : sizeof(buf);
        if (fread(buf, 1, n, f) != n)
            return 0;
        for (size_t i = 0; i < n; i++)
            if (buf[i])
                return 0;
        left -= (uint32_t)n;
    }
    return 1;
}

int tables_needed(const char *const *wads, int nwads,
                  char out[][9], int max, int *total)
{
    /* each map's latest definition: its file and its needs */
    static struct { char name[9]; int needs; } maps[TABLES_MAXMAPS];
    int nmaps = 0;
    for (int w = 0; w < nwads; w++) {
        wad_lump *lumps;
        int nl;
        if (!wad_read_dir(wads[w], &lumps, &nl))
            continue;
        FILE *f = fopen(wads[w], "rb");
        for (int i = 0; f && i + 1 < nl; i++) {
            if (!is_map_name(lumps[i].name) || strcmp(lumps[i + 1].name, "THINGS") != 0)
                continue;
            /* REJECT is the 10th lump after the marker (DOOM's ML_REJECT) */
            const wad_lump *rej = i + 9 < nl ? &lumps[i + 9] : NULL;
            int needs = rej ? reject_empty(f, rej) : 1;
            int k = 0;
            while (k < nmaps && strcmp(maps[k].name, lumps[i].name) != 0)
                k++;
            if (k == nmaps) {
                if (nmaps == TABLES_MAXMAPS)
                    continue;
                snprintf(maps[nmaps++].name, 9, "%s", lumps[i].name);
            }
            maps[k].needs = needs;
        }
        if (f)
            fclose(f);
        free(lumps);
    }
    int n = 0;
    for (int k = 0; k < nmaps && n < max; k++)
        if (maps[k].needs)
        {
            memcpy(out[n], maps[k].name, 8);
            out[n++][8] = 0;
        }
    /* in map order (MAP01, MAP02...; E1M1, E1M2...), as they're played */
    qsort(out, (size_t)n, sizeof(out[0]), (int (*)(const void *, const void *))strcmp);
    if (total)
        *total = nmaps;
    return n;
}

/* ---------------------------------------------------- asked already? */

/* Where DOOM keeps the tables (p_reject.c): RDOOM_REJECTCACHE, else
 * RDOOM_SAVEDIR/../cache. The menu's notes go there too. */
static int cache_dir(char *out, size_t n)
{
    const char *c = getenv("RDOOM_REJECTCACHE"), *s = getenv("RDOOM_SAVEDIR");
    if (c && *c)
        snprintf(out, n, "%s", c);
    else if (s && *s)
        snprintf(out, n, "%s/../cache", s);
    else
        return -1;
    return 0;
}

static int state_path(const char *key, char *out, size_t n)
{
    char dir[900];
    if (cache_dir(dir, sizeof(dir)) != 0)
        return -1;
    uint64_t h = 1469598103934665603ULL;        /* FNV-1a of the entry's key */
    for (const char *p = key; *p; p++)
        h = (h ^ (uint8_t)*p) * 1099511628211ULL;
    snprintf(out, n, "%s/menu-%016llx.txt", dir, (unsigned long long)h);
    return 0;
}

int tables_state(const char *key)
{
    char path[1024], word[16] = "";
    if (state_path(key, path, sizeof(path)) != 0)
        return 0;
    FILE *f = fopen(path, "r");
    if (!f)
        return 0;
    int r = fscanf(f, "%15s", word);
    fclose(f);
    if (r != 1)
        return 0;
    return strcmp(word, "built") == 0 ? 1 : strcmp(word, "declined") == 0 ? 2 : 0;
}

void tables_mark(const char *key, int state)
{
    char path[1024], tmp[1100], dir[900];
    if (state_path(key, path, sizeof(path)) != 0 || cache_dir(dir, sizeof(dir)) != 0)
        return;
    snprintf(tmp, sizeof(tmp), "%s.new", path);
    rb_writable(1);
    mkdir(dir, 0755);
    FILE *f = fopen(tmp, "w");
    if (f) {
        /* (written whole, then renamed over: the power can go any time) */
        fprintf(f, "%s\n%s\n", state == 1 ? "built" : "declined", key);
        fflush(f);
        fsync(fileno(f));
        fclose(f);
        rename(tmp, path);
    }
    rb_writable(0);
}

/* ------------------------------------------------------------ the build */

int tables_start(tables_job *j, const char *iwad, const char *const *files,
                 int nfiles, const char *deh, char names[][9], int n)
{
    const char *doom = getenv("RDOOM_DOOM_BIN");
    if (!doom || !*doom)
        doom = "/usr/games/rdoom";
    const char *argv[16 + TABLES_MAXMAPS + 16];
    int a = 0;
    argv[a++] = doom;
    if (iwad) {
        argv[a++] = "-iwad";
        argv[a++] = iwad;
    }
    if (nfiles > 0) {
        argv[a++] = "-file";
        for (int i = 0; i < nfiles && i < 8; i++)
            argv[a++] = files[i];
    }
    if (deh && *deh) {
        argv[a++] = "-deh";
        argv[a++] = deh;
    }
    argv[a++] = "-buildreject";
    for (int i = 0; i < n && i < TABLES_MAXMAPS; i++)
        argv[a++] = names[i];
    argv[a] = NULL;

    int fds[2];
    if (pipe(fds) != 0)
        return -1;
    pid_t pid = fork();
    if (pid < 0) {
        close(fds[0]);
        close(fds[1]);
        return -1;
    }
    if (pid == 0) {
        dup2(fds[1], 1);
        int null = open("/dev/null", O_WRONLY);
        if (null >= 0)
            dup2(null, 2);
        close(fds[0]);
        close(fds[1]);
        /* (only the build: no sound, no display) */
        setenv("RDOOM_AUDIO", "0", 1);
        execv(doom, (char *const *)argv);
        _exit(127);
    }
    close(fds[1]);
    fcntl(fds[0], F_SETFL, fcntl(fds[0], F_GETFL) | O_NONBLOCK);
    j->pid = pid;
    j->fd = fds[0];
    j->linelen = 0;
    j->finished = 0;
    j->percent = 0;
    if (!j->t0)
        j->t0 = now_s();
    return 0;
}

static void parse(tables_job *j, const char *l)
{
    int a, b, p;
    char name[16];
    if (sscanf(l, "REJECT map %d %d %15s", &a, &b, name) == 3) {
        j->map = a;
        j->maps = b;
        snprintf(j->name, sizeof(j->name), "%.8s", name);
        j->percent = 0;
    } else if (sscanf(l, "REJECT progress %d", &p) == 1)
        j->percent = p;
    else if (strncmp(l, "REJECT done", 11) == 0 || strncmp(l, "REJECT skip", 11) == 0)
        j->percent = 100;
    else if (strcmp(l, "REJECT finished") == 0)
        j->finished = 1;
}

int tables_poll(tables_job *j)
{
    if (j->pid <= 0)
        return -1;
    for (;;) {
        char c[512];
        ssize_t r = read(j->fd, c, sizeof(c));
        if (r > 0) {
            for (ssize_t i = 0; i < r; i++) {
                if (c[i] == '\n') {
                    j->line[j->linelen] = 0;
                    parse(j, j->line);
                    j->linelen = 0;
                } else if (j->linelen < (int)sizeof(j->line) - 1)
                    j->line[j->linelen++] = c[i];
            }
            continue;
        }
        if (r < 0 && (errno == EAGAIN || errno == EINTR))
            return 1;                   /* running, nothing new */
        break;                          /* EOF: DOOM is gone */
    }
    int st;
    waitpid(j->pid, &st, 0);
    close(j->fd);
    j->pid = 0;
    j->fd = -1;
    if (!j->finished)
        j->failed++;
    return 0;
}

void tables_cancel(tables_job *j)
{
    if (j->pid > 0) {
        kill(j->pid, SIGTERM);
        int st;
        waitpid(j->pid, &st, 0);
        close(j->fd);
        j->pid = 0;
        j->fd = -1;
    }
}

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
#include <time.h>
#include <unistd.h>
#ifdef _WIN32
#define WIN32_LEAN_AND_MEAN
#include <windows.h>
#else
#include <sys/wait.h>
#endif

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
            /* (as DOOM: a map of one sector, or without BSP nodes, e.g.
             * a one-room stub for a credits screen, has nothing to hide
             * from anything and gets no table) */
            const wad_lump *nodes = i + 7 < nl ? &lumps[i + 7] : NULL;
            const wad_lump *sec = i + 8 < nl ? &lumps[i + 8] : NULL;
            if (!nodes || strcmp(nodes->name, "NODES") != 0 || nodes->size == 0 ||
                !sec || strcmp(sec->name, "SECTORS") != 0 || sec->size < 2 * 26)
                needs = 0;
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

/* Where DOOM keeps a game's tables (p_reject.c): RDOOM_REJECTCACHE, else
 * RDOOM_SAVEDIR/../cache/sight, then /<game>. The menu's note goes there
 * too, so the folder holds everything about that game's tables. */
static int game_dir(const char *game, char *out, size_t n)
{
    const char *c = getenv("RDOOM_REJECTCACHE"), *s = getenv("RDOOM_SAVEDIR");
    if (c && *c)
        snprintf(out, n, "%s/%s", c, game);
    else if (s && *s)
        snprintf(out, n, "%s/../cache/sight/%s", s, game);
    else
        return -1;
    return 0;
}

static void add_name(const char *path, char *out, size_t size, size_t *n)
{
    const char *f = strrchr(path, '/');
    f = f ? f + 1 : path;
    const char *dot = strrchr(f, '.');
    if (!dot || strcasecmp(dot, ".wad") != 0)
        return;                         /* (as DOOM: WADs only) */
    size_t len = (size_t)(dot - f);
    if (*n + len + 4 >= size)
        return;
    if (*n) {
        memcpy(out + *n, " + ", 3);
        *n += 3;
    }
    while (len--) {
        char c = (char)tolower((unsigned char)*f++);
        out[(*n)++] = (c == '/' || c == '\\' || (unsigned char)c < ' ') ? '_' : c;
    }
    out[*n] = 0;
}

void tables_game_name(const char *iwad, const char *const *files, int nfiles,
                      char *out, size_t size)
{
    size_t n = 0;
    out[0] = 0;
    if (iwad)
        add_name(iwad, out, size, &n);
    for (int i = 0; i < nfiles; i++)
        add_name(files[i], out, size, &n);
    if (!n)
        snprintf(out, size, "other");
}

int tables_state(const char *game)
{
    char dir[1024], path[1100], word[16] = "";
    if (game_dir(game, dir, sizeof(dir)) != 0)
        return 0;
    snprintf(path, sizeof(path), "%s/menu.txt", dir);
    FILE *f = fopen(path, "r");
    if (!f)
        return 0;
    int r = fscanf(f, "%15s", word);
    fclose(f);
    if (r != 1)
        return 0;
    return strcmp(word, "built") == 0 ? 1 : strcmp(word, "declined") == 0 ? 2 : 0;
}

void tables_mark(const char *game, int state)
{
    char dir[1024], path[1100], tmp[1200];
    if (game_dir(game, dir, sizeof(dir)) != 0)
        return;
    snprintf(path, sizeof(path), "%s/menu.txt", dir);
    snprintf(tmp, sizeof(tmp), "%s.new", path);
    rb_writable(1);
    for (char *p = dir + 1; *p; p++)    /* mkdir -p */
        if (*p == '/') {
            *p = 0;
            mkdir(dir, 0755);
            *p = '/';
        }
    mkdir(dir, 0755);
    FILE *f = fopen(tmp, "wb");   /* (the same bytes on Windows) */
    if (f) {
        /* (written whole, then renamed over: the power can go any time) */
        fprintf(f, "%s\n", state == 1 ? "built" : "declined");
        fprintf(f, "# The boot menu's answer for this game's sight tables:\n"
                   "# built, or declined (\"not now\"). Delete this file to be\n"
                   "# asked again.\n");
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

#ifdef _WIN32
    /* (Windows: CreateProcess, its stdout a pipe; the arguments quoted
     * as the C runtime unquotes them) */
    char cmd[32768];
    size_t len = 0;
    for (int k = 0; argv[k] && len < sizeof(cmd) - 4; k++) {
        const char *s = argv[k];
        if (k)
            cmd[len++] = ' ';
        cmd[len++] = '"';
        for (; *s && len < sizeof(cmd) - 4; s++) {
            int bs = 0;
            while (*s == '\\') {
                bs++;
                s++;
            }
            int dbl = !*s || *s == '"';
            for (int b = 0; b < bs * (dbl ? 2 : 1) && len < sizeof(cmd) - 4; b++)
                cmd[len++] = '\\';
            if (!*s)
                break;
            if (*s == '"')
                cmd[len++] = '\\';
            cmd[len++] = *s;
        }
        cmd[len++] = '"';
    }
    cmd[len] = 0;
    SECURITY_ATTRIBUTES sa = { sizeof(sa), NULL, TRUE };
    HANDLE rd, wr, nul;
    if (!CreatePipe(&rd, &wr, &sa, 0))
        return -1;
    SetHandleInformation(rd, HANDLE_FLAG_INHERIT, 0);
    nul = CreateFileA("NUL", GENERIC_WRITE, FILE_SHARE_WRITE, &sa, OPEN_EXISTING, 0, NULL);
    STARTUPINFOA si;
    PROCESS_INFORMATION pi;
    memset(&si, 0, sizeof(si));
    si.cb = sizeof(si);
    si.dwFlags = STARTF_USESTDHANDLES;
    si.hStdInput = NULL;
    si.hStdOutput = wr;
    si.hStdError = nul;
    /* (only the build: no sound, no display) */
    setenv("RDOOM_AUDIO", "0", 1);
    if (!CreateProcessA(doom, cmd, NULL, NULL, TRUE, CREATE_NO_WINDOW, NULL, NULL, &si, &pi)) {
        CloseHandle(rd);
        CloseHandle(wr);
        if (nul != INVALID_HANDLE_VALUE)
            CloseHandle(nul);
        return -1;
    }
    CloseHandle(wr);
    if (nul != INVALID_HANDLE_VALUE)
        CloseHandle(nul);
    CloseHandle(pi.hThread);
    j->proc = pi.hProcess;
    j->pipe = rd;
    j->pid = (pid_t)pi.dwProcessId;
    j->fd = -1;
#else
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
#endif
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
    else if (strncmp(l, "REJECT done", 11) == 0 || strncmp(l, "REJECT skip", 11) == 0) {
        const char *c = strchr(l, ':');      /* "REJECT done MAP01: built" */
        j->percent = 100;
        j->done++;
        if (j->done <= TABLES_MAXMAPS)
            snprintf(j->status[j->done - 1], sizeof(j->status[0]), "%s",
                     l[7] == 's' ? "skipped" : c ? c + 2 : "");
    }
    else if (strcmp(l, "REJECT finished") == 0)
        j->finished = 1;
}

#ifdef _WIN32
int tables_poll(tables_job *j)
{
    if (j->pid <= 0)
        return -1;
    for (;;) {
        char c[512];
        DWORD avail = 0, r = 0;
        if (!PeekNamedPipe(j->pipe, NULL, 0, NULL, &avail, NULL))
            break;                      /* DOOM is gone */
        if (!avail)
            return 1;                   /* running, nothing new */
        if (!ReadFile(j->pipe, c, avail < sizeof(c) ? avail : sizeof(c), &r, NULL) || !r)
            break;
        for (DWORD i = 0; i < r; i++) {
            if (c[i] == '\r')
                continue;
            if (c[i] == '\n') {
                j->line[j->linelen] = 0;
                parse(j, j->line);
                j->linelen = 0;
            } else if (j->linelen < (int)sizeof(j->line) - 1)
                j->line[j->linelen++] = c[i];
        }
    }
    WaitForSingleObject(j->proc, INFINITE);
    CloseHandle(j->proc);
    CloseHandle(j->pipe);
    j->pid = 0;
    j->proc = j->pipe = NULL;
    if (!j->finished)
        j->failed++;
    return 0;
}

void tables_cancel(tables_job *j)
{
    if (j->pid > 0) {
        TerminateProcess(j->proc, 1);
        WaitForSingleObject(j->proc, INFINITE);
        CloseHandle(j->proc);
        CloseHandle(j->pipe);
        j->pid = 0;
        j->proc = j->pipe = NULL;
    }
}
#else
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
#endif

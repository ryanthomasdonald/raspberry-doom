/*
 * bindings.c - see bindings.h.
 */
#include "bindings.h"
#include "doomkeys.h"
#include "../platform/bootrw.h"

#include <fcntl.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>

#define MAXA 64

static int key[MAXA];           /* per dk_actions */
static int button[3];           /* per mouse button: dk_mouse_actions index, -1 */
static int dirty;

static void doomrc_path(char *out, size_t n)
{
    const char *home = getenv("HOME");
    snprintf(out, n, "%s/.doomrc", home && *home ? home : ".");
}

void bindings_reset(void)
{
    for (int i = 0; i < dk_nactions && i < MAXA; i++)
        key[i] = dk_actions[i].dflt;
    for (int b = 0; b < 3; b++)
        button[b] = -1;
    for (int a = 0; a < dk_nmouse_actions; a++)
        if (dk_mouse_actions[a].dflt >= 0 && dk_mouse_actions[a].dflt < 3)
            button[dk_mouse_actions[a].dflt] = a;
    dirty = 1;
}

void bindings_init(void)
{
    bindings_reset();
    dirty = 0;
    char path[1024], line[256], name[128];
    doomrc_path(path, sizeof(path));
    FILE *f = fopen(path, "r");
    if (!f)
        return;
    int mb[16];
    char set[MAXA] = { 0 };
    for (int a = 0; a < dk_nmouse_actions && a < 16; a++)
        mb[a] = dk_mouse_actions[a].dflt;
    while (fgets(line, sizeof(line), f)) {
        int v;
        if (sscanf(line, "%127s %d", name, &v) != 2)
            continue;
        for (int i = 0; i < dk_nactions && i < MAXA; i++)
            if (strcmp(name, dk_actions[i].cfg) == 0)
                key[i] = v >= 0 && v < 256 ? v : 0, set[i] = 1;
        for (int a = 0; a < dk_nmouse_actions && a < 16; a++)
            if (strcmp(name, dk_mouse_actions[a].cfg) == 0)
                mb[a] = v;
    }
    fclose(f);
    /* an action newer than the file (CHAT, v2.0.0): its default key, but
     * not one the player already uses */
    for (int i = 0; i < dk_nactions && i < MAXA; i++)
        for (int j = 0; !set[i] && key[i] && j < dk_nactions && j < MAXA; j++)
            if (set[j] && key[j] == key[i] && (dk_actions[j].where & dk_actions[i].where)) {
                key[i] = 0;
                dirty = 1;
            }
    for (int b = 0; b < 3; b++)
        button[b] = -1;
    for (int a = 0; a < dk_nmouse_actions && a < 16; a++)
        if (mb[a] >= 0 && mb[a] < 3)
            button[mb[a]] = a;  /* (two on one button: the later wins) */
}

int binding_key(int i)
{
    return i >= 0 && i < dk_nactions ? key[i] : 0;
}

int binding_set(int i, int k)
{
    int lost = -1;
    if (i < 0 || i >= dk_nactions)
        return -1;
    if (k)
        for (int j = 0; j < dk_nactions; j++)
            if (j != i && key[j] == k && (dk_actions[j].where & dk_actions[i].where)) {
                key[j] = 0;
                lost = j;
            }
    if (key[i] != k || lost >= 0)
        dirty = 1;
    key[i] = k;
    return lost;
}

int mouse_button_action(int b)
{
    return b >= 0 && b < 3 ? button[b] : -1;
}

void mouse_button_cycle(int b, int dir)
{
    if (b < 0 || b >= 3)
        return;
    /* -1 (nothing), then every action */
    int n = dk_nmouse_actions + 1;
    int v = (button[b] + 1 + (dir > 0 ? 1 : n - 1)) % n - 1;
    /* an action is on one button at most: take it from any other */
    for (int o = 0; o < 3; o++)
        if (o != b && v >= 0 && button[o] == v)
            button[o] = -1;
    button[b] = v;
    dirty = 1;
}

/* the line's setting name, if it's one of ours */
static int ours(const char *line)
{
    char name[128];
    if (sscanf(line, "%127s", name) != 1)
        return 0;
    for (int i = 0; i < dk_nactions; i++)
        if (strcmp(name, dk_actions[i].cfg) == 0)
            return 1;
    for (int a = 0; a < dk_nmouse_actions; a++)
        if (strcmp(name, dk_mouse_actions[a].cfg) == 0)
            return 1;
    return 0;
}

int bindings_save(void)
{
    if (!dirty)
        return 0;
    char path[1024], tmp[1100], line[512];
    doomrc_path(path, sizeof(path));
    snprintf(tmp, sizeof(tmp), "%s.tmp", path);

    rb_writable(1);             /* the card is read-only otherwise */
    int ok = 0;
    FILE *out = fopen(tmp, "w"), *in = fopen(path, "r");
    if (out) {
        ok = 1;
        if (in)                 /* everything else, as it was */
            while (fgets(line, sizeof(line), in))
                if (!ours(line))
                    fputs(line, out);
        for (int i = 0; i < dk_nactions; i++)
            fprintf(out, "%s\t\t%d\n", dk_actions[i].cfg, key[i]);
        for (int a = 0; a < dk_nmouse_actions; a++) {
            int b = -1;
            for (int o = 0; o < 3; o++)
                if (button[o] == a)
                    b = o;
            fprintf(out, "%s\t\t%d\n", dk_mouse_actions[a].cfg, b);
        }
        /* written out completely before it replaces the old file */
        ok = fflush(out) == 0 && fsync(fileno(out)) == 0;
        ok &= fclose(out) == 0;
        ok = ok && rename(tmp, path) == 0;
        if (!ok)
            remove(tmp);
        else {
            /* and the folder entry, so the rename is on the card */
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
        }
    }
    if (in)
        fclose(in);
    rb_writable(0);
    if (!ok) {
        perror(path);
        return -1;
    }
    dirty = 0;
    fprintf(stderr, "loader: controls saved to %s\n", path);
    return 0;
}

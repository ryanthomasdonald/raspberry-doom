/*
 * tables.h - the boot menu's "build the sight tables" step (v1.8.0).
 *
 * A map's REJECT lump tells DOOM which sectors can never see each other;
 * many big add-ons ship it empty, and DOOM then builds one itself, in the
 * background while the map plays (DOOM's p_reject.c), and keeps it on the
 * card. Before an add-on's first game the menu offers to build them all
 * at once instead: DOOM run headless ("rdoom ... -buildreject MAP01 ..."),
 * on every core, with the menu showing its progress.
 */
#ifndef RDOOM_TABLES_H
#define RDOOM_TABLES_H

#include <stddef.h>
#include <sys/types.h>

#define TABLES_MAXMAPS 128

/* The maps, in these WADs (loaded in this order: later ones replace
 * earlier maps of the same name), whose REJECT is empty or all zero.
 * Returns how many (names in out[]), and the number of maps in *total. */
int tables_needed(const char *const *wads, int nwads,
                  char out[][9], int max, int *total);

/* The game's name, as DOOM names its savegame and sight-table folders:
 * the WADs' file names (lower case, no .wad) joined with " + ", e.g.
 * "doom2 + aaliens_v1_2". */
void tables_game_name(const char *iwad, const char *const *files, int nfiles,
                      char *out, size_t size);
/* Asked already for this game? 0 not yet, 1 built, 2 declined (kept in
 * its tables' folder, cache/sight/<game>/menu.txt). */
int  tables_state(const char *game);
void tables_mark(const char *game, int state);

/* A headless DOOM building the tables. */
typedef struct {
        pid_t pid;
    int fd;                     /* its stdout */
#ifdef _WIN32
    void *proc, *pipe;          /* (Windows: its process and stdout) */
#endif
    char line[256];
    int linelen;
    int map, maps;              /* map `map` of `maps` (1-based) */
    char name[9];
    int percent;                /* of this map */
    int done;                   /* maps finished, and how each went: */
    char status[TABLES_MAXMAPS][16];    /* "built", "already built"... */
    int started;                /* maps started since the first try (for
                                 * resuming past a map DOOM can't load) */
    int failed;                 /* maps DOOM stopped on */
    int finished;               /* "REJECT finished" seen */
    double t0;
} tables_job;

/* Start DOOM: `doom` [-iwad iwad] [-file files...] [-deh deh] -buildreject
 * names... Returns 0, or -1. */
int  tables_start(tables_job *j, const char *iwad, const char *const *files,
                  int nfiles, const char *deh, char names[][9], int n);
/* Read what DOOM has said. Returns 1 while it runs, 0 when it is done
 * (j->finished: every map; else it stopped and can be resumed with the
 * maps after j->map), -1 on error. */
int  tables_poll(tables_job *j);
void tables_cancel(tables_job *j);

#endif

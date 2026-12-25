/*
 * lobby.c - see lobby.h.
 */
#define _GNU_SOURCE
#include "lobby.h"
#include "art.h"
#include "lan.h"
#include "settings.h"
#include "wad.h"

#include <arpa/inet.h>
#include <ctype.h>
#include <pthread.h>
#include <stdatomic.h>
#include <stdlib.h>
#include <string.h>
#include <strings.h>
#include <sys/wait.h>
#include <unistd.h>

#define MAXMAPS 128
#define ROW 11

typedef enum { S_MENU, S_PICK, S_SETUP, S_FIND, S_LOBBY } screen;

typedef struct { char name[9]; int coop, dm; } map_info;  /* its player starts */

static struct {
    lan_lobby l;
    screen s;
    int up;                     /* the network asked for */
    int cur_menu, cur_setup, cur_find, cur_lobby;
    /* hosting: the game picked */
    char pick_key[MOD_PATH];
    char path[LAN_FILES][MOD_PATH];     /* its files here (joined: the ones found) */
    lan_game g;
    map_info map[MAXMAPS];
    int nmaps, map_i;
    int lobby_open;
    int going;
    /* signing files, off the menu's thread (they can be large) */
    pthread_t th;
    int working;                /* the thread runs */
    atomic_int done;            /* ...has finished */
    int for_rev;                /* joined: the game it looks for */
    lan_game want;
    int missing;                /* joined: file[missing-1] isn't here; 0 all are */
    int other;                  /* ...but one of its name is, not the same */
} B;

static const char *MODE_N[] = { "CO-OP", "DEATHMATCH", "DEATHMATCH 2.0" };
static const char *SKILL_N[] = { "I'M TOO YOUNG TO DIE", "HEY, NOT TOO ROUGH",
                                 "HURT ME PLENTY", "ULTRA-VIOLENCE", "NIGHTMARE!" };
static const char *RATE_N[] = { "EVERYONE'S OWN", "ALL CLASSIC", "ALL SMOOTH" };
static const char *COLOUR_N[] = { "GREEN", "INDIGO", "BROWN", "RED" };

static const char *state_path(void)
{
    const char *e = getenv("RDOOM_LOADER_LANSTATE");
    return e && *e ? e : "/tmp/rdoom-lan";
}

/* ---------------------------------------------------------------- this machine */

/* "Raspberry Pi 5 Model B Rev 1.0" -> "PI 5" */
static void machine_name(char *out, size_t n)
{
    char m[128] = "";
    const char *e = getenv("RDOOM_LAN_NAME");
    FILE *f = e ? NULL : fopen("/proc/device-tree/model", "r");
    if (f) {
        size_t k = fread(m, 1, sizeof(m) - 1, f);
        m[k] = 0;
        fclose(f);
    }
    const char *p = strstr(m, "Raspberry Pi ");
    if (e)
        snprintf(out, n, "%s", e);
    else if (p)
        snprintf(out, n, "PI %.*s", (int)strcspn(p + 13, " "), p + 13);
    else
        snprintf(out, n, "PC");
}

static void own_version(char *out, size_t n)
{
    const char *e = getenv("RDOOM_VERSION_FILE");
    FILE *f = fopen(e && *e ? e : "/etc/rdoom-version", "r");
    snprintf(out, n, "DEV");
    if (f) {
        char v[40];
        if (fscanf(f, "%39s", v) == 1)
            snprintf(out, n, "%s", v);
        fclose(f);
    }
}

static int own_smooth(void)
{
    int n;
    const setting *s = settings_page(PAGE_VIDEO, &n);
    for (int i = 0; i < n; i++)
        if (strcmp(s[i].env, "RDOOM_UNCAPPED") == 0)
            return strcmp(s[i].values[s[i].cur], "0") != 0;
    return 1;
}

static void network(const char *what)
{
    const char *c = getenv("RDOOM_NET_CMD");
    if (!c || !*c)
        return;
    /* (a grandchild does it: nothing to wait for) */
    pid_t p = fork();
    if (p == 0) {
        if (fork() == 0) {
            execl(c, c, what, (char *)NULL);
            _exit(127);
        }
        _exit(0);
    }
    if (p > 0)
        waitpid(p, NULL, 0);
}

static int open_network(void)
{
    char name[24], version[40];
    if (!B.up) {
        network("up");
        B.up = 1;
    }
    if (B.l.state != LAN_OFF)
        return 0;
    machine_name(name, sizeof(name));
    own_version(version, sizeof(version));
    return lan_open(&B.l, name, version);
}

/* ---------------------------------------------------------------- the maps */

static int cmp_map(const void *a, const void *b)
{
    return strcmp(((const map_info *)a)->name, ((const map_info *)b)->name);
}

static int map_name(const char *n)
{
    return (n[0] == 'E' && isdigit((unsigned char)n[1]) && n[2] == 'M' &&
            isdigit((unsigned char)n[3]) && !n[4]) ||
           (strncmp(n, "MAP", 3) == 0 && isdigit((unsigned char)n[3]) &&
            isdigit((unsigned char)n[4]) && !n[5]);
}

/* The game's maps with their player starts (THINGS: 10 bytes each, the
 * type at 6; 1-4 co-op's, 11 deathmatch's), later files' over earlier
 * ones'. first: the first map of the last file that has any. */
static void read_maps(const char paths[][MOD_PATH], const lan_game *g)
{
    char first[9] = "";
    B.nmaps = 0;
    for (int w = 0; w < g->nfiles; w++) {
        wad_lump *lumps;
        int nl, any = 0;
        if (g->file[w].kind == 'd' || !wad_read_dir(paths[w], &lumps, &nl))
            continue;
        FILE *f = fopen(paths[w], "rb");
        for (int i = 0; f && i + 1 < nl; i++) {
            if (!map_name(lumps[i].name) || strcmp(lumps[i + 1].name, "THINGS") != 0)
                continue;
            map_info m = { .coop = 0 };
            memcpy(m.name, lumps[i].name, 9);
            uint8_t t[10];
            int seen = 0;
            fseek(f, (long)lumps[i + 1].pos, SEEK_SET);
            for (uint32_t k = 0; k + 10 <= lumps[i + 1].size && fread(t, 1, 10, f) == 10; k += 10) {
                int type = t[6] | t[7] << 8;
                if (type >= 1 && type <= 4)
                    seen |= 1 << (type - 1);
                m.dm += type == 11;
            }
            while (seen >> m.coop & 1)
                m.coop++;
            int k = 0;
            while (k < B.nmaps && strcmp(B.map[k].name, m.name) != 0)
                k++;
            if (k == MAXMAPS)
                continue;
            B.map[k] = m;
            if (k == B.nmaps)
                B.nmaps++;
            if (!any || strcmp(m.name, first) < 0)
                memcpy(first, m.name, 9);
            any = 1;
        }
        if (f)
            fclose(f);
        free(lumps);
    }
    qsort(B.map, (size_t)B.nmaps, sizeof(B.map[0]), cmp_map);
    B.map_i = 0;
    for (int i = 0; i < B.nmaps; i++)
        if (strcmp(B.map[i].name, first) == 0)
            B.map_i = i;
}

static int map_ok(int i)
{
    return B.g.mode == LAN_COOP ? B.map[i].coop >= 2 : B.map[i].dm >= 4;
}

/* the nearest map from i on that suits the mode; -1 none does */
static int map_from(int i, int dir)
{
    for (int k = 0; k < B.nmaps; k++, i += dir) {
        i = (i + B.nmaps) % B.nmaps;
        if (map_ok(i))
            return i;
    }
    return -1;
}

static void settle_map(void)
{
    int i = B.nmaps ? map_from(B.map_i, 1) : -1;
    B.g.map[0] = 0;
    if (i >= 0) {
        B.map_i = i;
        memcpy(B.g.map, B.map[i].name, 9);
    }
}

/* ---------------------------------------------------------------- the files */

static const char *file_name(const char *path)
{
    const char *s = strrchr(path, '/');
    return s ? s + 1 : path;
}

/* Host: sign the picked game's files */
static void *sign_all(void *arg)
{
    (void)arg;
    B.missing = 0;
    for (int i = 0; i < B.want.nfiles && !B.missing; i++)
        if (lan_sign(B.path[i], &B.want.file[i].size, &B.want.file[i].sig) != 0)
            B.missing = i + 1;
    atomic_store(&B.done, 1);
    return NULL;
}

static long size_of(const char *path)
{
    FILE *f = fopen(path, "rb");
    long n = -1;
    if (f) {
        fseek(f, 0, SEEK_END);
        n = ftell(f);
        fclose(f);
    }
    return n;
}

/* Joined: find each of the host's files among ours, by what's in them */
static void *find_all(void *arg)
{
    (void)arg;
    B.missing = B.other = 0;
    for (int i = 0; i < B.want.nfiles; i++) {
        const lan_file *w = &B.want.file[i];
        const char *p;
        int found = 0, other = 0;
        for (int k = 0; (p = ui_file(k)) && !found; k++) {
            uint32_t size;
            uint64_t sig;
            if (size_of(p) == (long)w->size && lan_sign(p, &size, &sig) == 0 && sig == w->sig) {
                snprintf(B.path[i], sizeof(B.path[i]), "%s", p);
                found = 1;
            } else if (strcasecmp(file_name(p), w->name) == 0)
                other = 1;
        }
        if (!found) {
            B.missing = i + 1;
            B.other = other;
            break;
        }
    }
    atomic_store(&B.done, 1);
    return NULL;
}

static void work(void *(*fn)(void *))
{
    atomic_store(&B.done, 0);
    B.working = pthread_create(&B.th, NULL, fn, NULL) == 0;
    if (!B.working)
        fn(NULL);
}

static int finished(void)
{
    if (!B.working || !atomic_load(&B.done))
        return 0;
    pthread_join(B.th, NULL);
    B.working = 0;
    return 1;
}

static void finish(void)        /* (wait for it) */
{
    if (B.working)
        pthread_join(B.th, NULL);
    B.working = 0;
}

/* ---------------------------------------------------------------- hosting */

static void upper(char *s)
{
    for (; *s; s++)
        *s = (char)toupper((unsigned char)*s);
}

static int pick(const mod_entry *m)
{
    char iwad[MOD_PATH], why1[64], why2[64];
    lan_game *g = &B.g;

    if (ui_entry_iwad(m, iwad, sizeof(iwad), why1, why2, sizeof(why1)) != 0) {
        ui_notice("CAN'T START THAT ONE", why1, why2);
        return -1;
    }
    finish();
    int same = strcmp(B.pick_key, m->key) == 0 && g->nfiles;
    lan_game old = *g;
    memset(g, 0, sizeof(*g));
    snprintf(B.pick_key, sizeof(B.pick_key), "%s", m->key);
    snprintf(g->label, sizeof(g->label), "%.63s", m->label);
#define ADD(k, p) do { g->file[g->nfiles].kind = (k); \
        snprintf(B.path[g->nfiles], MOD_PATH, "%s", (p)); \
        snprintf(g->file[g->nfiles].name, sizeof(g->file[0].name), "%.39s", file_name(p)); \
        g->nfiles++; } while (0)
    ADD('i', iwad);
    if (!m->iwad) {
        ADD('w', m->path);
        for (int k = 0; k < m->nextra; k++)
            ADD('w', m->extra[k]);
        if (m->deh[0])
            ADD('d', m->deh);
    }
#undef ADD
    /* the settings stay from game to game; the map only with the same one */
    if (old.nfiles) {
        g->mode = old.mode; g->skill = old.skill; g->rate = old.rate;
        g->nomonsters = old.nomonsters; g->fast = old.fast; g->respawn = old.respawn;
        g->frags = old.frags; g->minutes = old.minutes;
    } else {
        g->skill = 2;
        g->frags = 20;
    }
    read_maps((const char (*)[MOD_PATH])B.path, g);
    if (same)
        for (int i = 0; i < B.nmaps; i++)
            if (strcmp(B.map[i].name, old.map) == 0)
                B.map_i = i;
    settle_map();
    B.want = *g;
    work(sign_all);
    return 0;
}

/* The settings page's rows */
enum { R_MODE, R_SKILL, R_MAP, R_MONSTERS, R_FAST, R_RESPAWN, R_FRAGS, R_TIME, R_RATE,
       R_OPEN, R_COUNT };

static int row_on(int r)
{
    if (r == R_FRAGS || r == R_TIME)
        return B.g.mode != LAN_COOP;
    if (r == R_FAST || r == R_RESPAWN)
        return !B.g.nomonsters;
    return 1;
}

static const char *ROW_N[] = { "GAME", "SKILL", "START MAP", "MONSTERS", "FAST MONSTERS",
                               "RESPAWNING MONSTERS", "FRAG LIMIT", "TIME LIMIT", "FRAME RATE" };

static void row_value(int r, const lan_game *g, char *v, size_t n)
{
    switch (r) {
    case R_MODE:     snprintf(v, n, "%s", MODE_N[g->mode]); break;
    case R_SKILL:    snprintf(v, n, "%s", SKILL_N[g->skill]); break;
    case R_MAP:      snprintf(v, n, "%s", g->map[0] ? g->map : "NONE FOR THIS GAME"); break;
    case R_MONSTERS: snprintf(v, n, "%s", g->nomonsters ? "OFF" : "ON"); break;
    case R_FAST:     snprintf(v, n, "%s", g->fast ? "ON" : "OFF"); break;
    case R_RESPAWN:  snprintf(v, n, "%s", g->respawn ? "ON" : "OFF"); break;
    case R_FRAGS:    g->frags ? snprintf(v, n, "%d FRAGS", g->frags) : snprintf(v, n, "NONE"); break;
    case R_TIME:     g->minutes ? snprintf(v, n, "%d MINUTES", g->minutes) : snprintf(v, n, "NONE"); break;
    case R_RATE:     snprintf(v, n, "%s", RATE_N[g->rate]); break;
    default:         v[0] = 0;
    }
}

static int row_change(int r, int dir)
{
    lan_game *g = &B.g;
    if (!row_on(r))
        return 0;
    switch (r) {
    case R_MODE:
        g->mode = (g->mode + dir + 3) % 3;
        settle_map();
        return 1;
    case R_SKILL:    g->skill = (g->skill + dir + 5) % 5; return 1;
    case R_MAP: {
        int i = B.nmaps ? map_from(B.map_i + dir, dir) : -1;
        if (i < 0 || i == B.map_i)
            return 0;
        B.map_i = i;
        memcpy(g->map, B.map[i].name, 9);
        return 1;
    }
    case R_MONSTERS: g->nomonsters ^= 1; return 1;
    case R_FAST:     g->fast ^= 1; return 1;
    case R_RESPAWN:  g->respawn ^= 1; return 1;
    case R_FRAGS: {
        int v = g->frags + dir * 5;
        if (v < 0 || v > 100) return 0;
        g->frags = v;
        return 1;
    }
    case R_TIME: {
        int v = g->minutes + dir * 5;
        if (v < 0 || v > 60) return 0;
        g->minutes = v;
        return 1;
    }
    case R_RATE:     g->rate = (g->rate + dir + 3) % 3; return 1;
    }
    return 0;
}

static int open_lobby(uint32_t session)
{
    if (!B.g.map[0]) {
        ui_notice(B.g.mode == LAN_COOP ? "NO MAP HERE HAS PLACES FOR TWO PLAYERS"
                                       : "NO MAP HERE HAS DEATHMATCH PLACES", NULL, NULL);
        return -1;
    }
    finish();                   /* the signatures (a moment, for a large WAD) */
    if (B.missing) {
        ui_notice("CAN'T READ ITS FILES", B.g.file[B.missing - 1].name, NULL);
        return -1;
    }
    for (int i = 0; i < B.g.nfiles; i++)
        B.g.file[i] = B.want.file[i];
    if (B.lobby_open)
        lan_change(&B.l, &B.g);
    else if (open_network() != 0 || lan_host(&B.l, session, &B.g) != 0) {
        ui_notice("NO NETWORK", NULL, NULL);
        return -1;
    }
    B.lobby_open = 1;
    B.s = S_LOBBY;
    B.cur_lobby = 0;
    return 0;
}

static void close_lobby(void)
{
    lan_look(&B.l);
    B.lobby_open = 0;
    unlink(state_path());
}

/* ---------------------------------------------------------------- after a game */

static void save_state(void)
{
    FILE *f = fopen(state_path(), "w");
    if (!f)
        return;
    const lan_game *g = &B.g;
    if (B.l.me == 0)
        fprintf(f, "host %u %d %d %d %d %d %d %d %d %s\n%s\n", B.l.session, g->mode, g->skill,
                g->nomonsters, g->fast, g->respawn, g->frags, g->minutes, g->rate, g->map,
                B.pick_key);
    else
        fprintf(f, "join %u\n", B.l.session);
    fclose(f);
}

static void tell_result(void)
{
    const char *p = getenv("RDOOM_LANRESULT");
    char s[64] = "";
    FILE *f = p && *p ? fopen(p, "r") : NULL;
    if (!f)
        return;
    if (fgets(s, sizeof(s), f)) {
        s[strcspn(s, "\n")] = 0;
        ui_notice(s, NULL, NULL);
    }
    fclose(f);
    unlink(p);
}

int lobby_resume(void)
{
    char what[8] = "", key_[MOD_PATH] = "", map[9] = "";
    unsigned session = 0;
    lan_game g;
    memset(&g, 0, sizeof(g));
    FILE *f = fopen(state_path(), "r");
    if (!f)
        return 0;
    int n = fscanf(f, "%7s %u %d %d %d %d %d %d %d %d %8s\n", what, &session, &g.mode, &g.skill,
                   &g.nomonsters, &g.fast, &g.respawn, &g.frags, &g.minutes, &g.rate, map);
    if (fgets(key_, sizeof(key_), f))
        key_[strcspn(key_, "\n")] = 0;
    fclose(f);
    B.up = 1;                   /* (left up for the game) */
    if (n >= 2 && open_network() == 0) {
        if (strcmp(what, "join") == 0) {
            B.l.self.smooth = own_smooth();
            lan_join(&B.l, session, NULL);
            B.s = S_LOBBY;
            tell_result();
            return 1;
        }
        const mod_entry *m = n == 11 ? ui_wads_picked() : NULL;
        if (m && strcmp(m->key, key_) == 0 && g.mode >= 0 && g.mode <= LAN_ALTDM &&
            g.skill >= 0 && g.skill <= 4 && g.rate >= 0 && g.rate <= LAN_SMOOTH) {
            g.nfiles = 1;       /* (a game played before: keep its settings) */
            memcpy(g.map, map, sizeof(g.map));
            B.g = g;
            snprintf(B.pick_key, sizeof(B.pick_key), "%s", key_);
            if (pick(m) == 0 && open_lobby(session) == 0) {
                tell_result();
                return 1;
            }
        }
    }
    unlink(state_path());
    tell_result();
    B.s = S_MENU;
    return 1;
}

void lobby_enter(void)
{
    B.s = S_MENU;
    B.cur_menu = 0;
    if (open_network() != 0)
        ui_notice("NO NETWORK", NULL, NULL);
}

void lobby_quit(void)
{
    finish();
    if (B.l.state != LAN_OFF)
        lan_close(&B.l);
}

/* ---------------------------------------------------------------- keys */

/* Up/down, past the rows <on> says are greyed (NULL: none are); one
 * sound however many it passes */
static void move(int *c, int n, key k, int (*on)(int))
{
    if (n > 0 && (k == K_UP || k == K_DOWN)) {
        int from = *c;
        do
            *c = (*c + (k == K_DOWN ? 1 : n - 1)) % n;
        while (on && !on(*c) && *c != from);
        ui_play(SND_MOVE);
    }
}

int lobby_key(key k)
{
    int hosting = B.l.state == LAN_HOSTING || B.l.state == LAN_STARTING;
    if (B.l.state == LAN_STARTING || B.l.state == LAN_GO)
        return LOBBY_STAY;      /* on our way */
    switch (B.s) {
    case S_MENU:
        move(&B.cur_menu, 2, k, NULL);
        if (k == K_BACK) {
            ui_play(SND_BACK);
            lobby_quit();
            network("down");
            B.up = 0;
            return LOBBY_LEAVE;
        }
        if (k == K_ENTER) {
            ui_play(SND_SELECT);
            B.s = B.cur_menu ? S_FIND : S_PICK;
            B.cur_find = 0;
            if (B.cur_menu && open_network() == 0)
                lan_look(&B.l);
        }
        break;
    case S_PICK:
        if (k == K_BACK) {
            ui_play(SND_BACK);
            B.s = B.lobby_open ? S_LOBBY : S_MENU;
        } else if (k == K_ENTER) {
            const mod_entry *m = ui_wads_picked();
            if (m && pick(m) == 0) {
                ui_play(SND_SELECT);
                B.s = S_SETUP;
                B.cur_setup = 0;
            } else
                ui_play(SND_NOPE);
        } else
            ui_wads_key(k);
        break;
    case S_SETUP:
        if (k == K_UP || k == K_DOWN)
            move(&B.cur_setup, R_COUNT, k, row_on);
        else if (k == K_BACK) {
            ui_play(SND_BACK);
            /* (an open lobby: back to it with what's been changed) */
            if (!B.lobby_open || open_lobby(0) != 0)
                B.s = S_PICK;
        } else if (k == K_ENTER && B.cur_setup == R_OPEN)
            ui_play(open_lobby(0) == 0 ? SND_SELECT : SND_NOPE);
        else if (k == K_LEFT || k == K_RIGHT || k == K_ENTER)
            ui_play(row_change(B.cur_setup, k == K_LEFT ? -1 : 1) ? SND_CHANGE : SND_NOPE);
        break;
    case S_FIND:
        move(&B.cur_find, B.l.nfound, k, NULL);
        if (k == K_BACK) {
            ui_play(SND_BACK);
            B.s = S_MENU;
        } else if (k == K_ENTER && B.cur_find < B.l.nfound) {
            const lan_found *f = &B.l.found[B.cur_find];
            ui_play(SND_SELECT);
            struct sockaddr_in at = f->addr;
            B.l.self.smooth = own_smooth();
            lan_join(&B.l, f->session, &at);
            B.s = S_LOBBY;
        }
        break;
    case S_LOBBY:
        if (hosting) {
            move(&B.cur_lobby, 3, k, NULL);
            if (k == K_ENTER && B.cur_lobby == 0) {
                if (lan_can_start(&B.l)) {
                    ui_play(SND_SELECT);
                    lan_start(&B.l);
                } else {
                    int n = 0;
                    for (int i = 1; i < LAN_PLAYERS; i++)
                        n += B.l.player[i].here;
                    ui_play(SND_NOPE);
                    ui_notice(n ? "NOT EVERYONE IS READY" : "NOBODY HAS JOINED YET", NULL, NULL);
                }
            } else if (k == K_ENTER) {
                ui_play(SND_SELECT);
                B.s = B.cur_lobby == 1 ? S_SETUP : S_PICK;
                B.cur_setup = 0;
            } else if (k == K_BACK) {
                ui_play(SND_BACK);
                close_lobby();
                B.s = S_SETUP;
            }
        } else if (k == K_BACK) {
            ui_play(SND_BACK);
            finish();
            lan_look(&B.l);
            unlink(state_path());
            B.s = S_FIND;
        } else if (k == K_ENTER) {
            if (B.l.state == LAN_JOINED && B.l.self.has == LAN_HAS) {
                B.l.self.ready ^= 1;
                ui_play(SND_CHANGE);
            } else
                ui_play(SND_NOPE);
        }
        break;
    }
    return LOBBY_STAY;
}

/* ---------------------------------------------------------------- every frame */

static const char *missing_text(void)
{
    static char s[96];
    const lan_file *f = &B.want.file[B.missing - 1];
    snprintf(s, sizeof(s), B.other ? "YOUR %s ISN'T THE SAME AS THE HOST'S"
                                   : "YOU DON'T HAVE %s", f->name);
    upper(s);
    return s;
}

int lobby_frame(void)
{
    if (B.l.state == LAN_OFF)
        return LOBBY_STAY;
    B.l.self.smooth = own_smooth();
    lan_poll(&B.l);
    if (B.l.why[0]) {
        ui_notice(B.l.why, NULL, NULL);
        fprintf(stderr, "loader: %s\n", B.l.why);
        ui_play(SND_NOPE);
        B.l.why[0] = 0;
        if (B.l.state == LAN_LOOKING) {
            unlink(state_path());
            B.s = S_FIND;
        }
    }
    if (B.cur_find >= B.l.nfound)
        B.cur_find = B.l.nfound ? B.l.nfound - 1 : 0;
    if (B.l.state == LAN_JOINED) {
        /* do we have the host's game? */
        if (finished()) {
            if (B.for_rev == B.l.game_rev)
                B.l.self.has = B.missing ? LAN_HASNOT : LAN_HAS;
            if (B.missing)
                fprintf(stderr, "loader: %s\n", missing_text());
        }
        if (!B.working && B.l.self.has == LAN_CHECKING) {
            B.for_rev = B.l.game_rev;
            B.want = B.l.game;
            work(find_all);
        }
    }
    if (B.l.state == LAN_GO) {
        if (!B.going) {
            B.going = 1;
            if (B.l.me)
                B.g = B.l.game;
            save_state();
        }
        return LOBBY_START;
    }
    return LOBBY_STAY;
}

int lobby_write_choice(const char *path)
{
    const lan_game *g = &B.g;
    FILE *f = fopen(path, "w");
    char host[INET_ADDRSTRLEN] = "";
    int port = LAN_GAMEPORT;
    const char *e = getenv("RDOOM_LAN_PORT");
    if (!f)
        return -1;
    if (e && atoi(e) > 0)
        port = atoi(e);
    int first = 1;              /* the WADs on the IWAD, then the patch */
    if (g->nfiles > 1 && g->file[1].kind == 'w') {
        fprintf(f, "%s\nPWAD\n%s\n", B.path[1], B.path[0]);
        first = 2;
    } else
        fprintf(f, "%s\nIWAD\n\n", B.path[0]);
    for (int i = first; i < g->nfiles; i++)
        fprintf(f, "%s %s\n", g->file[i].kind == 'd' ? "deh" : "file", B.path[i]);
    fprintf(f, "lan\narg -lansession\narg %u\narg -lanport\narg %d\n", B.l.match, port);
    if (B.l.me == 0) {
        fprintf(f, "arg -lanhost\narg %d\narg -skill\narg %d\narg -warp\n", B.l.nplayers,
                g->skill + 1);
        if (g->map[0] == 'E')
            fprintf(f, "arg %c\narg %c\n", g->map[1], g->map[3]);
        else
            fprintf(f, "arg %d\n", atoi(g->map + 3));
        if (g->mode != LAN_COOP)
            fprintf(f, "arg %s\n", g->mode == LAN_DM ? "-deathmatch" : "-altdeath");
        if (g->nomonsters)
            fprintf(f, "arg -nomonsters\n");
        if (g->fast && !g->nomonsters)
            fprintf(f, "arg -fast\n");
        if (g->respawn && !g->nomonsters)
            fprintf(f, "arg -respawn\n");
    } else {
        inet_ntop(AF_INET, &B.l.host_addr, host, sizeof(host));
        fprintf(f, "arg -lanjoin\narg %s\narg %d\n", host, B.l.me + 1);
    }
    if (B.l.me == 0)
        fprintf(f, "key %s\n", B.pick_key);
    /* (the level's limits: the same on every machine, d_lan.c checks) */
    if (g->mode != LAN_COOP && g->frags)
        fprintf(f, "arg -frags\narg %d\n", g->frags);
    if (g->mode != LAN_COOP && g->minutes)
        fprintf(f, "arg -timer\narg %d\n", g->minutes);
    if (g->rate != LAN_ANYRATE)
        fprintf(f, "env RDOOM_UNCAPPED=%d\n", g->rate == LAN_SMOOTH);
    int bad = ferror(f);
    fprintf(stderr, "loader: network game %u: player %d of %d\n", B.l.session, B.l.me + 1,
            B.l.nplayers);
    return fclose(f) != 0 || bad ? -1 : 0;
}

/* ---------------------------------------------------------------- drawing */

static void draw_rows(void)
{
    char v[64];
    const int lx = 52, y0 = 50, vx = lx + ui_width("RESPAWNING MONSTERS") + 14;
    for (int r = 0; r < R_OPEN; r++) {
        int sel = r == B.cur_setup, y = y0 + r * ROW;
        float b = !row_on(r) ? 0.35f : sel ? 1.0f : 0.7f;
        row_value(r, &B.g, v, sizeof(v));
        if (!row_on(r))
            snprintf(v, sizeof(v), "-");
        ui_fit(v, ART_W - vx - 4);
        if (sel)
            ui_text(lx - 10, y, ">", 1.0f);
        ui_text(lx, y, ROW_N[r], b);
        ui_text(vx, y, v, b);
    }
    int sel = B.cur_setup == R_OPEN, y = y0 + R_OPEN * ROW + 6;
    if (sel)
        ui_text(lx - 10, y, ">", 1.0f);
    ui_text(lx, y, B.lobby_open ? "BACK TO THE LOBBY" : "OPEN THE LOBBY", sel ? 1.0f : 0.7f);
}

static void draw_lobby(void)
{
    char s[160], v[64];
    int hosting = B.l.state == LAN_HOSTING || B.l.state == LAN_STARTING ||
                  (B.l.state == LAN_GO && B.l.me == 0);
    const lan_game *g = &B.l.game;

    if (B.l.state == LAN_JOINING) {
        ui_centred("WAITING FOR THE HOST", 90, 1.0f);
        ui_centred("ITS GAME MAY STILL BE ON", 104, 0.7f);
        ui_hint("BACKSPACE: LEAVE");
        return;
    }
    snprintf(v, sizeof(v), "%s", g->label);
    upper(v);
    ui_fit(v, 220);
    snprintf(s, sizeof(s), "%s   %s", v, g->map);
    ui_centred(s, 48, 1.0f);
    snprintf(s, sizeof(s), "%s   %s", MODE_N[g->mode], SKILL_N[g->skill]);
    ui_centred(s, 59, 0.8f);
    s[0] = 0;
    if (g->mode != LAN_COOP && g->frags)
        sprintf(s + strlen(s), "%d FRAGS   ", g->frags);
    if (g->mode != LAN_COOP && g->minutes)
        sprintf(s + strlen(s), "%d MINUTES   ", g->minutes);
    if (g->nomonsters)
        strcat(s, "NO MONSTERS   ");
    if (!g->nomonsters && g->fast)
        strcat(s, "FAST   ");
    if (!g->nomonsters && g->respawn)
        strcat(s, "RESPAWNING   ");
    if (g->rate)
        strcat(s, RATE_N[g->rate]);
    while (*s && s[strlen(s) - 1] == ' ')
        s[strlen(s) - 1] = 0;
    ui_fit(s, 300);
    ui_centred(s, 70, 0.8f);

    for (int i = 0; i < LAN_PLAYERS; i++) {
        const lan_player *q = &B.l.player[i];
        int y = 88 + i * ROW;
        float b = q->here ? 0.9f : 0.35f;
        snprintf(s, sizeof(s), "%d", i + 1);
        ui_text(40, y, s, b);
        if (!q->here) {
            ui_text(52, y, "-", b);
            continue;
        }
        ui_text(52, y, COLOUR_N[i], b);
        snprintf(s, sizeof(s), "%.12s%s", q->name, i == B.l.me ? " (YOU)" : "");
        upper(s);
        ui_text(104, y, s, b);
        ui_text(186, y, (g->rate ? g->rate == LAN_SMOOTH : q->smooth) ? "SMOOTH" : "CLASSIC", b);
        const char *st = i == 0 ? "HOST" : q->has == LAN_HASNOT ? "NO GAME" :
                         q->has == LAN_CHECKING ? "..." : q->ready ? "READY" : "NOT READY";
        ui_text(242, y, st, q->ready || i == 0 ? 1.0f : 0.6f);
    }

    if (B.l.state == LAN_STARTING || B.l.state == LAN_GO) {
        ui_centred("STARTING...", 146, 1.0f);
        return;
    }
    if (hosting) {
        static const char *it[] = { "START THE GAME", "CHANGE THE SETTINGS", "CHANGE THE GAME" };
        for (int i = 0; i < 3; i++) {
            float b = i == B.cur_lobby ? 1.0f : i == 0 && !lan_can_start(&B.l) ? 0.4f : 0.7f;
            if (i == B.cur_lobby)
                ui_text(42, 140 + i * ROW, ">", 1.0f);
            ui_text(52, 140 + i * ROW, it[i], b);
        }
        ui_hint("ENTER: SELECT   BACKSPACE: CLOSE");
        return;
    }
    const lan_player *q = &B.l.self;
    if (q->has == LAN_HASNOT && B.missing) {
        snprintf(s, sizeof(s), "%s", missing_text());
        ui_fit(s, 300);
        ui_centred(s, 133, 1.0f);
        ui_centred("COPY THE HOST'S TO YOUR WADS FOLDER", 141, 0.8f);
        ui_hint("BACKSPACE: LEAVE");
    } else if (q->has == LAN_CHECKING) {
        ui_centred("LOOKING FOR THE HOST'S GAME ON YOUR CARD...", 146, 0.8f);
        ui_hint("BACKSPACE: LEAVE");
    } else {
        ui_centred(q->ready ? "READY! THE HOST STARTS THE GAME" : "PRESS ENTER WHEN YOU'RE READY",
                   146, 1.0f);
        ui_hint(q->ready ? "ENTER: NOT READY   BACKSPACE: LEAVE"
                         : "ENTER: READY   BACKSPACE: LEAVE");
    }
}

static void draw_find(void)
{
    char s[128];
    ui_heading("Find Game");
    if (!B.l.nfound) {
        int link = lan_link();
        ui_centred(link == 2 ? "LOOKING FOR GAMES..." : link ? "NO CABLE" : "NO ETHERNET HERE",
                   86, 1.0f);
        ui_centred(link == 2 ? "THE HOST OPENS ONE: MULTIPLAYER, HOST GAME" :
                   "CONNECT BOTH PIS WITH AN ETHERNET CABLE,", 102, 0.7f);
        if (link != 2)
            ui_centred("OR EACH TO THE SAME ROUTER OR SWITCH", 113, 0.7f);
        ui_hint("BACKSPACE: BACK");
        return;
    }
    for (int i = 0; i < B.l.nfound; i++) {
        const lan_found *f = &B.l.found[i];
        int sel = i == B.cur_find, y = 56 + i * ROW;
        float b = sel ? 1.0f : 0.7f;
        if (sel)
            ui_text(22, y, ">", 1.0f);
        snprintf(s, sizeof(s), "%.10s", f->name);
        upper(s);
        ui_text(32, y, s, b);
        snprintf(s, sizeof(s), "%s", f->label);
        upper(s);
        ui_fit(s, 118);
        ui_text(76, y, s, b);
        ui_text(202, y, f->mode ? "DEATHMATCH" : "CO-OP", b);
        snprintf(s, sizeof(s), "%d/%d", f->players, LAN_PLAYERS);
        ui_text(286, y, s, b);
    }
    ui_hint("ENTER: JOIN   BACKSPACE: BACK");
}

void lobby_draw(double t)
{
    static const char *items[] = { "Host Game", "Find Game" };
    switch (B.s) {
    case S_MENU: {
        int link = lan_link();
        ui_heading("Multiplayer");
        ui_big_items(items, 2, 92, B.cur_menu, t);
        ui_centred(link == 2 ? "NETWORK: CONNECTED" : link ? "NETWORK: NO CABLE"
                                                          : "NETWORK: NO ETHERNET HERE", 140, 0.7f);
        ui_hint("ENTER: SELECT   BACKSPACE: BACK");
        break;
    }
    case S_PICK:
        ui_wads_draw("Host Game", "ENTER: PLAY THIS   BACKSPACE: BACK");
        break;
    case S_SETUP:
        ui_heading("Game Settings");
        draw_rows();
        ui_hint(B.cur_setup == R_OPEN ? "ENTER: SELECT   BACKSPACE: BACK"
                                      : "LEFT/RIGHT: CHANGE   BACKSPACE: BACK");
        break;
    case S_FIND:
        draw_find();
        break;
    case S_LOBBY:
        ui_heading("Lobby");
        draw_lobby();
        break;
    }
}

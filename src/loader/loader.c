/*
 * rdoom-loader - the boot menu. Runs before DOOM, completely outside it:
 * pick a WAD, the loader writes the choice to a file and exits, and the
 * launcher starts DOOM with it. Quitting DOOM comes back here.
 *
 * Menu tree (DOOM's own lettering, sounds and skull cursor):
 *   WADs     -> the WADs folder, listed in the small HUD font; Enter plays
 *   Options  -> Video, Audio, Bindings (not wired up yet)
 * Keys: Up/Down (Page Up/Down, Home/End in the list), Enter, Backspace = back.
 *
 * Environment:
 *   DOOMWADDIR             the WADs folder (default /boot/WADs)
 *   RDOOM_LOADER_CHOICE    where to write the choice (default /tmp/rdoom-choice):
 *                          line 1 the WAD's path, line 2 IWAD or PWAD
 *   RDOOM_LOADER_LAST      path of the last game played (cursor starts there)
 *   RDOOM_LOADER_ART       IWAD to take the art from (default: doom1.wad,
 *                          doom.wad, doom2.wad, ... whichever is there)
 *   RDOOM_LOADER_DIM       background brightness in percent (default 30)
 *   RDOOM_LOADER_SCRIPT    testing: keys to press instead of the keyboard,
 *                          e.g. "down,enter,wait,back"
 * Exit status: 0 = a WAD was chosen, 1 = error (the launcher falls back to
 * starting DOOM directly).
 */
#define _GNU_SOURCE
#include "art.h"
#include "audio.h"
#include "input.h"
#include "video.h"
#include "wad.h"

#include <dirent.h>
#include <linux/input-event-codes.h>
#include <signal.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <strings.h>
#include <time.h>

#define LINE_BIG    16          /* DOOM's menu LINEHEIGHT */
#define LINE_SMALL  10
#define LIST_ROWS   12
#define FADE_S      0.30

typedef enum { MENU_MAIN, MENU_WADS, MENU_OPTIONS } menu_id;
typedef enum { K_NONE, K_UP, K_DOWN, K_PGUP, K_PGDN, K_HOME, K_END,
               K_ENTER, K_BACK } key;

static const char *MAIN_ITEMS[] = { "WADs", "Options" };
static const char *OPTION_ITEMS[] = { "Video", "Audio", "Bindings" };

static struct {
    art_set art;
    wad_file artwad;
    float dim;
    uint32_t fb[ART_W * ART_H];
    uint32_t bg[ART_W * ART_H];
    menu_id menu;
    int cur[3];                 /* cursor per menu */
    int top;                    /* first visible row of the WAD list */
    char dir[512];
    char **wads;                /* file names in the WADs folder */
    int nwads;
    int audio;
    struct { const uint8_t *data; uint32_t len; int rate; } snd[5];
} L;

enum { SND_MOVE, SND_SELECT, SND_BACK, SND_NOPE, SND_COUNT };

static double now(void)
{
    struct timespec t;
    clock_gettime(CLOCK_MONOTONIC, &t);
    return t.tv_sec + t.tv_nsec / 1e9;
}

/* ---------------------------------------------------------------- WADs */

static int has_wad_ext(const char *n)
{
    size_t l = strlen(n);
    return l > 4 && strcasecmp(n + l - 4, ".wad") == 0;
}

static int cmp_name(const void *a, const void *b)
{
    return strcasecmp(*(char *const *)a, *(char *const *)b);
}

static void scan_wads(void)
{
    const char *d = getenv("DOOMWADDIR");
    snprintf(L.dir, sizeof(L.dir), "%s", d && *d ? d : "/boot/WADs");
    DIR *dir = opendir(L.dir);
    if (!dir)
        return;
    struct dirent *e;
    int cap = 0;
    while ((e = readdir(dir))) {
        /* skip hidden files, including macOS "._name.wad" companions */
        if (e->d_name[0] == '.' || !has_wad_ext(e->d_name))
            continue;
        if (L.nwads == cap) {
            cap = cap ? cap * 2 : 32;
            L.wads = realloc(L.wads, sizeof(char *) * (size_t)cap);
        }
        L.wads[L.nwads++] = strdup(e->d_name);
    }
    closedir(dir);
    if (L.nwads)
        qsort(L.wads, (size_t)L.nwads, sizeof(char *), cmp_name);
}

static void wad_path(char *out, size_t n, const char *name)
{
    snprintf(out, n, "%s/%s", L.dir, name);
}

/* The art comes from an IWAD: the preferred ones first, then any IWAD. */
static int load_art(void)
{
    const char *pref[] = { getenv("RDOOM_LOADER_ART"), "doom1.wad", "doom.wad",
                           "doom2.wad", "tnt.wad", "plutonia.wad", "doomu.wad" };
    char path[1024];
    for (size_t i = 0; i < sizeof(pref) / sizeof(pref[0]); i++) {
        if (!pref[i] || !*pref[i])
            continue;
        if (strchr(pref[i], '/'))
            snprintf(path, sizeof(path), "%s", pref[i]);
        else {
            /* case-insensitive match in the folder */
            int k;
            for (k = 0; k < L.nwads && strcasecmp(L.wads[k], pref[i]); k++)
                ;
            if (k == L.nwads)
                continue;
            wad_path(path, sizeof(path), L.wads[k]);
        }
        if (wad_open(&L.artwad, path) == 0) {
            if (art_load(&L.art, &L.artwad) == 0) {
                fprintf(stderr, "loader: art from %s\n", path);
                return 0;
            }
            art_free(&L.art);
            wad_close(&L.artwad);
        }
    }
    for (int k = 0; k < L.nwads; k++) {
        wad_path(path, sizeof(path), L.wads[k]);
        if (wad_kind(path) != 1 || wad_open(&L.artwad, path))
            continue;
        if (art_load(&L.art, &L.artwad) == 0) {
            fprintf(stderr, "loader: art from %s\n", path);
            return 0;
        }
        art_free(&L.art);
        wad_close(&L.artwad);
    }
    return -1;
}

/* ---------------------------------------------------------------- sound */

static void load_sound(int id, const char *const names[])
{
    for (; *names; names++) {
        size_t n;
        const uint8_t *d = wad_find(&L.artwad, *names, &n);
        if (!d || n < 8 || d[0] != 3 || d[1] != 0)
            continue;
        uint32_t len = d[4] | d[5] << 8 | d[6] << 16 | (uint32_t)d[7] << 24;
        if (len > n - 8)
            len = (uint32_t)(n - 8);
        L.snd[id].data = d + 8;
        if (len > 32) {                 /* DMX padding, as in the game */
            L.snd[id].data += 16;
            len -= 32;
        }
        L.snd[id].len = len;
        L.snd[id].rate = (d[2] | d[3] << 8) ? (d[2] | d[3] << 8) : 11025;
        return;
    }
}

static void play(int id)
{
    if (L.audio && L.snd[id].data)
        ra_play(L.snd[id].data, L.snd[id].len, L.snd[id].rate, 120, 120);
}

/* ---------------------------------------------------------------- input */

static key map_key(int code)
{
    switch (code) {
    case KEY_UP:        return K_UP;
    case KEY_DOWN:      return K_DOWN;
    case KEY_PAGEUP:    return K_PGUP;
    case KEY_PAGEDOWN:  return K_PGDN;
    case KEY_HOME:      return K_HOME;
    case KEY_END:       return K_END;
    case KEY_ENTER:
    case KEY_KPENTER:   return K_ENTER;
    case KEY_BACKSPACE: return K_BACK;
    }
    return K_NONE;
}

/* Scripted keys for tests: one every 12 frames after the fade-in. */
static const char *script;
static key next_scripted(int frame)
{
    static int last = 0;
    if (!script || !*script || frame - last < 12)
        return K_NONE;
    last = frame;
    const char *end = strchr(script, ',');
    size_t n = end ? (size_t)(end - script) : strlen(script);
    static const struct { const char *s; key k; } T[] = {
        { "up", K_UP }, { "down", K_DOWN }, { "pgup", K_PGUP },
        { "pgdn", K_PGDN }, { "home", K_HOME }, { "end", K_END },
        { "enter", K_ENTER }, { "back", K_BACK } };
    key k = K_NONE;
    for (size_t i = 0; i < sizeof(T) / sizeof(T[0]); i++)
        if (strlen(T[i].s) == n && strncmp(script, T[i].s, n) == 0)
            k = T[i].k;
    script = end ? end + 1 : script + n;
    return k;
}

/* ---------------------------------------------------------------- drawing */

static int big_items(const char *const *items, int n, int first_base,
                     int cursor, double t)
{
    int w = 0;
    for (int i = 0; i < n; i++) {
        int iw = art_big_width(&L.art, items[i]);
        if (iw > w)
            w = iw;
    }
    int x = (ART_W - w) / 2;
    for (int i = 0; i < n; i++)
        art_big_text(&L.art, L.fb, x, first_base + i * LINE_BIG, items[i], 1.0f);
    /* skull: DOOM's SKULLXOFF -32, 5 px above the item, blinking every
     * 8 tics */
    const art_pic *sk = &L.art.skull[(int)(t * 35 / 8) & 1];
    int item_top = first_base + cursor * LINE_BIG - 14;
    art_pic_draw(&L.art, L.fb, sk, x - 32 - sk->left, item_top - 5 - sk->top, 1.0f);
    return x;
}

static void heading(const char *s)
{
    int w = art_big_width(&L.art, s);
    art_big_text(&L.art, L.fb, (ART_W - w) / 2, 30, s, 1.0f);
}

static void hint(const char *s)
{
    int w = art_small_width(&L.art, s);
    art_small_text(&L.art, L.fb, (ART_W - w) / 2, 180, s, 0.85f);
}

static void small_centred(const char *s, int y, float b)
{
    int w = art_small_width(&L.art, s);
    art_small_text(&L.art, L.fb, (ART_W - w) / 2, y, s, b);
}

static void draw_wads(void)
{
    heading("WADs");
    if (!L.nwads) {
        small_centred("NO WADS FOUND", 80, 1.0f);
        small_centred("PUT .WAD FILES IN THE WADS FOLDER", 92, 0.85f);
        small_centred("ON THE SD CARD", 102, 0.85f);
        hint("BACKSPACE: BACK");
        return;
    }
    int cur = L.cur[MENU_WADS];
    if (cur < L.top)
        L.top = cur;
    if (cur >= L.top + LIST_ROWS)
        L.top = cur - LIST_ROWS + 1;
    const int x = 70, y0 = 46, maxw = ART_W - x - 20;
    for (int r = 0; r < LIST_ROWS && L.top + r < L.nwads; r++) {
        int i = L.top + r;
        char name[256];
        snprintf(name, sizeof(name), "%s", L.wads[i]);
        /* too long: cut, with "..." */
        while (art_small_width(&L.art, name) > maxw && strlen(name) > 4) {
            name[strlen(name) - 4] = 0;
            strcat(name, "...");
        }
        int sel = i == cur;
        if (sel)
            art_small_text(&L.art, L.fb, x - 10, y0 + r * LINE_SMALL, ">", 1.0f);
        art_small_text(&L.art, L.fb, x, y0 + r * LINE_SMALL, name,
                       sel ? 1.0f : 0.7f);
    }
    if (L.top > 0)
        art_small_text(&L.art, L.fb, x, y0 - LINE_SMALL, "...", 0.55f);
    if (L.top + LIST_ROWS < L.nwads)
        art_small_text(&L.art, L.fb, x, y0 + LIST_ROWS * LINE_SMALL, "...", 0.55f);
    char pos[64];
    snprintf(pos, sizeof(pos), "%d OF %d", cur + 1, L.nwads);
    small_centred(pos, 168, 0.55f);
    hint("ENTER: PLAY   BACKSPACE: BACK");
}

static void draw(double t)
{
    memcpy(L.fb, L.bg, sizeof(L.fb));
    switch (L.menu) {
    case MENU_MAIN:
        big_items(MAIN_ITEMS, 2, 100, L.cur[MENU_MAIN], t);
        hint("ENTER: SELECT");
        break;
    case MENU_OPTIONS:
        heading("Options");
        big_items(OPTION_ITEMS, 3, 84, L.cur[MENU_OPTIONS], t);
        hint("ENTER: SELECT   BACKSPACE: BACK");
        break;
    case MENU_WADS:
        draw_wads();
        break;
    }
}

/* ---------------------------------------------------------------- actions */

static int count(menu_id m)
{
    return m == MENU_MAIN ? 2 : m == MENU_OPTIONS ? 3 : L.nwads;
}

static int write_choice(int i)
{
    const char *out = getenv("RDOOM_LOADER_CHOICE");
    if (!out || !*out)
        out = "/tmp/rdoom-choice";
    char path[1024];
    wad_path(path, sizeof(path), L.wads[i]);
    FILE *f = fopen(out, "w");
    if (!f) {
        perror(out);
        return -1;
    }
    fprintf(f, "%s\n%s\n", path, wad_kind(path) == 2 ? "PWAD" : "IWAD");
    fclose(f);
    fprintf(stderr, "loader: chose %s\n", path);
    return 0;
}

/* returns 1 when a game was chosen */
static int handle(key k)
{
    int n = count(L.menu), *c = &L.cur[L.menu];
    switch (k) {
    case K_UP:
    case K_DOWN:
        if (n > 0) {
            *c = (*c + (k == K_DOWN ? 1 : n - 1)) % n;
            play(SND_MOVE);
        }
        break;
    case K_PGUP:
    case K_PGDN:
    case K_HOME:
    case K_END:
        if (L.menu == MENU_WADS && n > 0) {
            int t = k == K_HOME ? 0 : k == K_END ? n - 1 :
                    *c + (k == K_PGDN ? LIST_ROWS : -LIST_ROWS);
            t = t < 0 ? 0 : t >= n ? n - 1 : t;
            if (t != *c)
                play(SND_MOVE);
            *c = t;
        }
        break;
    case K_BACK:
        if (L.menu != MENU_MAIN) {
            L.menu = MENU_MAIN;
            play(SND_BACK);
        }
        break;
    case K_ENTER:
        if (L.menu == MENU_MAIN) {
            L.menu = *c == 0 ? MENU_WADS : MENU_OPTIONS;
            play(SND_SELECT);
        } else if (L.menu == MENU_WADS && n > 0) {
            if (write_choice(*c) == 0) {
                play(SND_SELECT);
                return 1;
            }
        } else {
            play(SND_NOPE);         /* Options pages: not yet */
        }
        break;
    default:
        break;
    }
    return 0;
}

/* ---------------------------------------------------------------- main */

static volatile sig_atomic_t quit;
static void on_signal(int s) { (void)s; quit = 1; }

int main(void)
{
    signal(SIGTERM, on_signal);
    signal(SIGINT, on_signal);
    scan_wads();
    if (load_art() != 0) {
        fprintf(stderr, "loader: no IWAD with DOOM's title and menu art in "
                "%s\n", L.dir);
        return 1;
    }
    const char *e = getenv("RDOOM_LOADER_DIM");
    L.dim = (e && *e ? atof(e) : 30) / 100.0f;
    if (L.dim < 0.05f) L.dim = 0.05f;
    if (L.dim > 1.0f) L.dim = 1.0f;
    art_background(&L.art, L.bg, L.dim);

    const char *last = getenv("RDOOM_LOADER_LAST");
    if (last && *last) {
        const char *base = strrchr(last, '/');
        base = base ? base + 1 : last;
        for (int i = 0; i < L.nwads; i++)
            if (strcasecmp(L.wads[i], base) == 0)
                L.cur[MENU_WADS] = i;
    }

    static const char *const s_move[] = { "DSPSTOP", NULL };
    static const char *const s_sel[] = { "DSPISTOL", NULL };
    static const char *const s_back[] = { "DSSWTCHX", NULL };
    static const char *const s_nope[] = { "DSNOWAY", "DSOOF", NULL };
    load_sound(SND_MOVE, s_move);
    load_sound(SND_SELECT, s_sel);
    load_sound(SND_BACK, s_back);
    load_sound(SND_NOPE, s_nope);

    rv_config cfg;
    rv_default_config(&cfg, ART_W, ART_H);
    if (rv_init(&cfg) != 0) {
        fprintf(stderr, "loader: no display\n");
        return 1;
    }
    script = getenv("RDOOM_LOADER_SCRIPT");
    if (!script)
        ri_init();
    L.audio = ra_init() == 0;

    double t0 = now(), fade_out = 0;
    int frame = 0, chosen = 0;
    while (!quit) {
        rv_wait_ready();
        double t = now() - t0;
        key k = K_NONE;
        if (script) {
            if (t > FADE_S)
                k = next_scripted(frame);
        } else {
            ri_event ev;
            while (ri_poll(&ev)) {
                if ((ev.type == RI_KEY_DOWN || ev.type == RI_KEY_REPEAT) &&
                    !fade_out && map_key(ev.code) != K_NONE)
                    k = map_key(ev.code);   /* (one per frame is plenty) */
                else if (ev.type == RI_MOUSE_WHEEL && !fade_out)
                    k = ev.value > 0 ? K_UP : K_DOWN;
            }
        }
        if (k != K_NONE && !fade_out && handle(k)) {
            chosen = 1;
            fade_out = t;
        }
        draw(t);
        float b = t < FADE_S ? (float)(t / FADE_S) : 1.0f;
        if (fade_out) {
            double f = (t - fade_out) / FADE_S;
            b = f >= 1 ? 0.0f : (float)(1 - f);
        }
        art_fade(L.fb, b);
        rv_present32(L.fb);
        frame++;
        if (fade_out && t - fade_out > FADE_S + 0.05)
            break;
        if (script && !*script && !fade_out && frame > 2000)
            break;                  /* tests: script finished, no choice */
    }
    if (L.audio)
        ra_shutdown();
    if (!script)
        ri_shutdown();
    rv_shutdown();
    art_free(&L.art);
    wad_close(&L.artwad);
    return chosen ? 0 : 1;
}

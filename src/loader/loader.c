/*
 * rdoom-loader - the boot menu. Runs before DOOM, completely outside it:
 * pick a WAD, the loader writes the choice to a file and exits, and the
 * launcher starts DOOM with it. Quitting DOOM comes back here.
 *
 * Menu tree (DOOM's own lettering, sounds and skull cursor):
 *   WADs     -> the WADs folder, listed in the small HUD font; Enter plays
 *   Multiplayer -> network games: host or join, the lobby (lobby.c)
 *   Options  -> Video, Audio, Bindings: settings in the small font,
 *               changed with Left/Right (Enter also flips on/off choices,
 *               but not stepped values), saved when leaving the
 *               page (settings.c) and passed to DOOM by the launcher
 * Keys: Up/Down (Page Up/Down, Home/End in the list), Enter, Left/Right,
 * Backspace = back.
 *
 * Environment:
 *   DOOMWADDIR             the WADs folder (default /boot/WADs)
 *   RDOOM_LOADER_CHOICE    where to write the choice (default /tmp/rdoom-choice):
 *                          line 1 the WAD's path, line 2 IWAD or PWAD
 *   RDOOM_LOADER_LAST      path of the last game played (cursor starts there)
 *   RDOOM_LOADER_ART       IWAD to take the art from (default: doom1.wad,
 *                          doom.wad, doom2.wad, ... whichever is there)
 *   RDOOM_LOADER_DIM       background brightness in percent (default 30)
 *   RDOOM_LOADER_SETTINGS  the Options pages' file (default
 *                          /boot/rdoom/settings.env)
 *   RDOOM_LOADER_SCRIPT    testing: keys to press instead of the keyboard,
 *                          e.g. "down,enter,wait,back"; "quit" ends the
 *                          menu (else it stays a while for what follows)
 * Exit status: 0 = a WAD was chosen, 1 = error (the launcher falls back to
 * starting DOOM directly).
 */
#define _GNU_SOURCE
#include "art.h"
#include "strip.h"
#include "addon.h"
#include "mods.h"
#include "bindings.h"
#include "doomkeys.h"
#include "audio.h"
#include "input.h"
#include "settings.h"
#include "video.h"
#include "wad.h"
#include "tables.h"
#include "ui.h"
#include "lobby.h"

#include <ctype.h>
#include <dirent.h>
#include <linux/input-event-codes.h>
#include <pthread.h>
#include <stdatomic.h>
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

typedef enum { MENU_MAIN, MENU_WADS, MENU_MULTI, MENU_OPTIONS,
               MENU_VIDEO, MENU_AUDIO, MENU_CONTROLS, MENU_COUNT } menu_id;

static const char *MAIN_ITEMS[] = { "WADs", "Multiplayer", "Options" };
static const char *OPTION_ITEMS[] = { "Video", "Audio", "Controls" };

static struct {
    art_set art;
    wad_file artwad;
    float dim;
    uint32_t fb[ART_W * ART_H];
    uint32_t bg[ART_W * ART_H];
    menu_id menu;
    int cur[MENU_COUNT];        /* cursor per menu */
    int top;                    /* first visible row of the WAD list */
    char dir[512];
    char **wads;                /* file names in the WADs folder */
    int nwads;
    mod_entry *mods;            /* the WADs menu (mods.c): these files and
                                 * the add-on folders */
    int nmods;
    atomic_int audio;           /* output ready (opened in the background) */
    pthread_t audio_thread;
    int audio_started;
    int ctop;                   /* first visible row of the Controls page */
    int capture;                /* Controls: waiting for a key for action
                                 * capture-1 (0: not waiting) */
    double msg_until;           /* notice (msg) shown until then */
    char msg[3][64];            /* up to 3 lines, HUD font */
    struct { const uint8_t *data; uint32_t len; int rate; } snd[6];
    /* v1.8.0: the sight tables step before an add-on's first game */
    enum { TB_NONE, TB_ASK, TB_BUILD } tables;
    int tmod;                   /* the WADs entry being started */
    char tiwad[1024];           /* its IWAD */
    char tnames[TABLES_MAXMAPS][9];   /* the maps to build... */
    int tn, ttotal;             /* ...how many, of how many maps */
    int tfrom;                  /* tnames[tfrom..] for this run of DOOM */
    tables_job job;
    int launch;                 /* the build is done: start the game */
    char tgame[256];            /* its name (the tables' folder) */
} L;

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
    L.nmods = mods_scan(L.dir, &L.mods);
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

/* Opening the output waits up to 3 s for the card to appear (just after
 * boot the driver may still be loading; with no card, e.g. on a Pi 5, it
 * never does). Do it on a thread so the menu is on screen meanwhile. */
static void *open_audio(void *arg)
{
    (void)arg;
    if (ra_init() == 0)
        atomic_store(&L.audio, 1);
    return NULL;
}

static void play(int id)
{
    if (getenv("RDOOM_LOADER_SOUNDLOG"))        /* (tests) */
        fprintf(stderr, "SOUND %d\n", id);
    if (atomic_load(&L.audio) && L.snd[id].data)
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
    case KEY_LEFT:      return K_LEFT;
    case KEY_RIGHT:     return K_RIGHT;
    }
    return K_NONE;
}

/* Scripted keys for tests: one every 12 frames after the fade-in. */
static const char *script;
static void capture_key(int code);

static key next_scripted(int frame)
{
    static int last = 0;
    if (!script || !*script || frame - last < 12)
        return K_NONE;
    last = frame;
    const char *end = strchr(script, ',');
    size_t n = end ? (size_t)(end - script) : strlen(script);
    /* "raw:<evdev code>": a real key, for the Controls page's capture */
    if (n > 4 && strncmp(script, "raw:", 4) == 0) {
        int code = atoi(script + 4);
        script = end ? end + 1 : script + n;
        if (L.capture)
            capture_key(code);
        return K_NONE;
    }
    if (n == 4 && strncmp(script, "quit", 4) == 0) {   /* tests: the end */
        script = "";
        raise(SIGTERM);
        return K_NONE;
    }
    static const struct { const char *s; key k; } T[] = {
        { "up", K_UP }, { "down", K_DOWN }, { "pgup", K_PGUP },
        { "pgdn", K_PGDN }, { "home", K_HOME }, { "end", K_END },
        { "enter", K_ENTER }, { "back", K_BACK }, { "left", K_LEFT },
        { "right", K_RIGHT } };
    key k = K_NONE;
    for (size_t i = 0; i < sizeof(T) / sizeof(T[0]); i++)
        if (strlen(T[i].s) == n && strncmp(script, T[i].s, n) == 0)
            k = T[i].k;
    script = end ? end + 1 : script + n;
    if (k != K_NONE)
        L.capture = 0;          /* a menu key while waiting: no capture */
    return k;
}

/* ---------------------------------------------------------------- drawing */

/* A short notice over whatever screen is up: up to 3 lines on a darkened
 * band, so it reads over the WAD list too. */
static void notice(const char *l1, const char *l2, const char *l3)
{
    snprintf(L.msg[0], sizeof(L.msg[0]), "%s", l1 ? l1 : "");
    snprintf(L.msg[1], sizeof(L.msg[1]), "%s", l2 ? l2 : "");
    snprintf(L.msg[2], sizeof(L.msg[2]), "%s", l3 ? l3 : "");
    L.msg_until = now() + 4.0;
}

static void draw_small_centred(const char *s, int y, float b);

static void draw_notice(void)
{
    int lines = 0;
    for (int i = 0; i < 3; i++)
        if (L.msg[i][0])
            lines = i + 1;
    const int y0 = 96 - lines * 6, y1 = y0 + lines * 12 + 6;
    for (int y = y0; y < y1; y++)
        for (int x = 12; x < ART_W - 12; x++) {
            uint32_t c = L.fb[y * ART_W + x];
            L.fb[y * ART_W + x] = 0xff000000u | ((c >> 2) & 0x3f3f3f);
        }
    for (int i = 0; i < lines; i++)
        draw_small_centred(L.msg[i], y0 + 5 + i * 12, i == 0 ? 1.0f : 0.85f);
}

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
    int x = (ART_W - w) / 2;
    if (x + w > BADGE_X0 - 4)           /* (a long one: clear of the badge) */
        x = BADGE_X0 - 4 - w > 4 ? BADGE_X0 - 4 - w : 4;
    art_small_text(&L.art, L.fb, x, 180, s, 0.85f);
}

static void small_centred(const char *s, int y, float b)
{
    int w = art_small_width(&L.art, s);
    art_small_text(&L.art, L.fb, (ART_W - w) / 2, y, s, b);
}

static void draw_small_centred(const char *s, int y, float b)
{
    small_centred(s, y, b);
}

/* Cut text to fit max_w pixels, ending it with "..." */
static void fit_text(char *s, int max_w)
{
    while (art_small_width(&L.art, s) > max_w && strlen(s) > 4) {
        s[strlen(s) - 4] = 0;
        strcat(s, "...");
    }
}

#define LINE_OPT 12

/* Word-wrap text into lines maxw wide (a word wider than that is cut where
 * it fits), from y down `pitch` apart while there's room above y1; drawn
 * only when draw. Returns the lines it takes (all of them, room or not). */
static int box_layout(const char *text, int x, int y, int y1, int maxw, int pitch,
                      float b, int draw)
{
    const char *p = text;
    int lines = 0;
    while (*p) {
        /* the longest run of whole words that fits */
        char line[128];
        int fit = 0;
        const char *q = p;
        while (*q) {
            const char *w = q;
            while (*w && *w != ' ')
                w++;
            int n = (int)(w - p);
            if (n >= (int)sizeof(line))
                break;
            memcpy(line, p, (size_t)n);
            line[n] = 0;
            if (art_small_width(&L.art, line) > maxw)
                break;
            fit = n;
            q = *w ? w + 1 : w;
        }
        if (!fit) {                     /* one word wider than the box: */
            fit = (int)strcspn(p, " "); /* as much of it as fits */
            if (fit >= (int)sizeof(line))
                fit = (int)sizeof(line) - 1;
            for (; fit > 1; fit--) {
                memcpy(line, p, (size_t)fit);
                line[fit] = 0;
                if (art_small_width(&L.art, line) <= maxw)
                    break;
            }
        }
        memcpy(line, p, (size_t)fit);
        line[fit] = 0;
        if (draw && y + 8 <= y1)
            art_small_text(&L.art, L.fb, x, y, line, b);
        p += fit;
        while (*p == ' ')
            p++;
        y += pitch;
        lines++;
    }
    return lines;
}

/* The selected option's explanation: a darkened box from y to just above
 * y1, the text word-wrapped inside it. Text too long for it (a long add-on
 * name on the sight tables page, say) gets narrower margins, then lines a
 * pixel closer, rather than losing its end. */
static void draw_box_text_m(const char *text, int y, int y1, float b, int margin)
{
    const int pad = 4;
    int pitch = 8;
    if (box_layout(text, 0, 0, 0, ART_W - 2 * margin - 2 * pad, 8, b, 0) * 8
        > y1 - y - pad - 1 && margin > 4) {
        margin = 4;
        if (box_layout(text, 0, 0, 0, ART_W - 2 * margin - 2 * pad, 8, b, 0) * 8
            > y1 - y - pad - 1)
            pitch = 7;
    }
    const int x0 = margin, x1 = ART_W - margin;
    for (int yy = y; yy < y1; yy++)
        for (int x = x0; x < x1; x++) {
            uint32_t c = L.fb[yy * ART_W + x];
            L.fb[yy * ART_W + x] = 0xff000000u | ((c >> 2) & 0x3f3f3f);
        }
    box_layout(text, x0 + pad, y + pad + 1, y1, x1 - x0 - 2 * pad, pitch, b, 1);
}

static void draw_box_text(const char *text, int y, int y1, float b)
{
    draw_box_text_m(text, y, y1, b, 20);
}

static void draw_page(menu_id m, const char *title)
{
    heading(title);
    int n;
    setting *s = settings_page(m - MENU_VIDEO, &n);
    const int lx = 52, y0 = 52;
    int lw = 0;
    for (int i = 0; i < n; i++) {
        int w = art_small_width(&L.art, s[i].label);
        if (w > lw) lw = w;
    }
    const int vx = lx + lw + 16;
    for (int i = 0; i < n; i++) {
        int sel = i == L.cur[m], on = setting_active(s, i);
        float b = !on ? 0.35f : sel ? 1.0f : 0.7f;
        int y = y0 + i * LINE_OPT;
        char v[256];
        setting_text(&s[i], v, sizeof(v));
        if (!on && s[i].off_note)       /* e.g. "CLASSIC  (SMOOTH ONLY)" */
            snprintf(v + strlen(v), sizeof(v) - strlen(v), "  (%s)", s[i].off_note);
        fit_text(v, ART_W - vx - 6);
        if (sel)
            art_small_text(&L.art, L.fb, lx - 10, y, ">", 1.0f);
        art_small_text(&L.art, L.fb, lx, y, s[i].label, b);
        art_small_text(&L.art, L.fb, vx, y, v, b);
    }
    const char *info = settings_info(m - MENU_VIDEO, L.cur[m]);
    if (info)
        draw_box_text(info, y0 + n * LINE_OPT + 3, 175, 0.8f);
    hint("LEFT/RIGHT: CHANGE   BACKSPACE: BACK");
}

static void draw_wads(const char *title, const char *enter)
{
    heading(title);
    if (!L.nmods) {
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
    for (int r = 0; r < LIST_ROWS && L.top + r < L.nmods; r++) {
        int i = L.top + r;
        const mod_entry *m = &L.mods[i];
        char name[256];
        snprintf(name, sizeof(name), "%s", m->label);
        /* a tag after it: (SHAREWARE), or why it can't run (dimmer still) */
        const char *tag = m->tag[0] ? m->tag : NULL;
        int tw = tag ? art_small_width(&L.art, tag) + 8 : 0;
        fit_text(name, maxw - tw);
        int sel = i == cur, bad = m->why1[0] != 0;
        float b = sel ? 1.0f : 0.7f;
        if (bad)
            b *= 0.6f;
        if (sel)
            art_small_text(&L.art, L.fb, x - 10, y0 + r * LINE_SMALL, ">", 1.0f);
        art_small_text(&L.art, L.fb, x, y0 + r * LINE_SMALL, name, b);
        if (tag)
            art_small_text(&L.art, L.fb, x + art_small_width(&L.art, name) + 8,
                           y0 + r * LINE_SMALL, tag, sel ? 0.75f : 0.5f);
    }
    if (L.top > 0)
        art_small_text(&L.art, L.fb, x, y0 - LINE_SMALL, "...", 0.55f);
    if (L.top + LIST_ROWS < L.nmods)
        art_small_text(&L.art, L.fb, x, y0 + LIST_ROWS * LINE_SMALL, "...", 0.55f);
    char pos[64];
    snprintf(pos, sizeof(pos), "%d OF %d", cur + 1, L.nmods);
    small_centred(pos, 168, 0.55f);
    hint(enter);
}

/* ---------------------------------------------------------------- Controls */

/* The Controls page's rows: its settings (always run, mouse), then every
 * action's key (bindings.c), the three mouse buttons and "reset". */
#define CTRL_ROWS 10      /* (rows below 150 would run into the badge) */

static int ctrl_nset(void)
{
    int n;
    settings_page(PAGE_CONTROLS, &n);
    return n;
}

static int ctrl_count(void)
{
    return ctrl_nset() + dk_nactions + 3 + 1;
}

/* what row r is: a setting, an action, a mouse button or the reset */
enum { ROW_SETTING, ROW_ACTION, ROW_BUTTON, ROW_RESET };
static int ctrl_row(int r, int *idx)
{
    int ns = ctrl_nset();
    if (r < ns) { *idx = r; return ROW_SETTING; }
    r -= ns;
    if (r < dk_nactions) { *idx = r; return ROW_ACTION; }
    r -= dk_nactions;
    if (r < 3) { *idx = r; return ROW_BUTTON; }
    *idx = 0;
    return ROW_RESET;
}

/* With always run on, the run key walks: say which */
static const char *run_label(const char *label)
{
    int ns;
    setting *s = settings_page(PAGE_CONTROLS, &ns);
    if (strcmp(label, "RUN (HOLD)") == 0 && s[0].cur == 0)     /* ALWAYS RUN: ON */
        return "WALK (HOLD)";
    return label;
}

static void draw_controls(void)
{
    heading("Controls");
    int n = ctrl_count(), cur = L.cur[MENU_CONTROLS];
    int ns;
    setting *s = settings_page(PAGE_CONTROLS, &ns);
    /* screen lines: the rows, with an empty line between the settings and
     * the keys (L.ctop counts lines, so the gap scrolls like a row) */
    const int lines = n + 1, cl = cur + (cur >= ns);
    if (cl < L.ctop)
        L.ctop = cl;
    if (cl >= L.ctop + CTRL_ROWS)
        L.ctop = cl - CTRL_ROWS + 1;
    const int lx = 52, y0 = 52;
    int lw = 0;                         /* the values after the widest label */
    for (int i = 0; i < ns; i++)
        if (art_small_width(&L.art, s[i].label) > lw) lw = art_small_width(&L.art, s[i].label);
    for (int i = 0; i < dk_nactions; i++)
        if (art_small_width(&L.art, dk_actions[i].label) > lw) lw = art_small_width(&L.art, dk_actions[i].label);
    for (int i = 0; i < 3; i++)
        if (art_small_width(&L.art, dk_button_names[i]) > lw) lw = art_small_width(&L.art, dk_button_names[i]);
    const int vx = lx + lw + 12;
    for (int r = 0; r < CTRL_ROWS && L.ctop + r < lines; r++) {
        int line = L.ctop + r, idx, y = y0 + r * LINE_SMALL;
        if (line == ns)
            continue;                   /* the gap */
        int row = line - (line > ns);
        int sel = row == cur;
        const char *label = "";
        char v[128] = "";
        switch (ctrl_row(row, &idx)) {
        case ROW_SETTING:
            label = s[idx].label;
            setting_text(&s[idx], v, sizeof(v));
            break;
        case ROW_ACTION:
            label = run_label(dk_actions[idx].label);
            if (L.capture == idx + 1)
                snprintf(v, sizeof(v), "PRESS A KEY...");
            else
                snprintf(v, sizeof(v), "%s", dk_name(binding_key(idx)));
            break;
        case ROW_BUTTON: {
            int a = mouse_button_action(idx);
            label = dk_button_names[idx];
            snprintf(v, sizeof(v), "%s", a >= 0 ? run_label(dk_mouse_actions[a].label) : "NOTHING");
            break;
        }
        default:
            label = "RESET TO DEFAULTS";
            break;
        }
        fit_text(v, ART_W - vx - 6);
        float b = sel ? 1.0f : 0.7f;
        if (sel)
            art_small_text(&L.art, L.fb, lx - 10, y, ">", 1.0f);
        art_small_text(&L.art, L.fb, lx, y, label, b);
        art_small_text(&L.art, L.fb, vx, y, v, b);
    }
    if (L.ctop > 0)
        art_small_text(&L.art, L.fb, lx, y0 - LINE_SMALL, "...", 0.55f);
    if (L.ctop + CTRL_ROWS < lines)
        art_small_text(&L.art, L.fb, lx, y0 + CTRL_ROWS * LINE_SMALL, "...", 0.55f);
    int idx, kind = ctrl_row(cur, &idx);
    if (L.capture)
        hint("ESC: CANCEL   BACKSPACE: UNBIND");
    else if (kind == ROW_ACTION || kind == ROW_RESET)
        hint("ENTER: CHANGE   BACKSPACE: BACK");
    else
        hint("LEFT/RIGHT: CHANGE   BACKSPACE: BACK");
}

/* A key pressed while waiting for one (Linux evdev code). */
static void capture_key(int code)
{
    int i = L.capture - 1;
    L.capture = 0;
    if (code == KEY_ESC) {
        play(SND_BACK);
        return;
    }
    int k = code == KEY_BACKSPACE ? 0 : RDOOM_TranslateKey(code);
    if (code != KEY_BACKSPACE && (!k || dk_reserved(k))) {
        play(SND_NOPE);
        if (k)
            notice("THAT KEY KEEPS ITS OWN JOB", "ESC, F1-F12 AND PAUSE", "CAN'T BE BOUND");
        else
            notice("DOOM CAN'T USE THAT KEY", NULL, NULL);
        return;
    }
    int lost = binding_set(i, k);
    play(SND_CHANGE);
    if (lost >= 0) {
        char l1[64], l2[64];
        snprintf(l1, sizeof(l1), "%s WAS %s'S KEY", dk_name(k), dk_actions[lost].label);
        snprintf(l2, sizeof(l2), "%s IS NOW UNBOUND", dk_actions[lost].label);
        fit_text(l1, ART_W - 30);
        fit_text(l2, ART_W - 30);
        notice(l1, l2, NULL);
    }
}

static void bar(int y, int percent)
{
    const int x0 = 40, x1 = ART_W - 40, h = 6;
    int xf = x0 + (x1 - x0) * (percent < 0 ? 0 : percent > 100 ? 100 : percent) / 100;
    for (int yy = y; yy < y + h; yy++)
        for (int x = x0; x < x1; x++)
            L.fb[yy * ART_W + x] = x < xf ? 0xffb01010u :
                0xff000000u | ((L.fb[yy * ART_W + x] >> 2) & 0x3f3f3f);
}

static void draw_tables(void)
{
    char s[256];
    heading("Sight Tables");
    if (L.tables == TB_ASK) {
        /* (the name: on one line at most, cut with "..." if need be) */
        char name[sizeof(L.mods[0].label)];
        snprintf(name, sizeof(name), "%s", L.mods[L.tmod].label);
        for (char *p = name; *p; p++)
            *p = (char)toupper((unsigned char)*p);
        fit_text(name, ART_W - 2 * 4 - 2 * 4);
        snprintf(s, sizeof(s),
                 "%d OF THE %d MAPS IN %s SHIP WITHOUT A SIGHT TABLE (REJECT). ",
                 L.tn, L.ttotal, name);
        char body[900];
        snprintf(body, sizeof(body), "%s"
                 "DOOM USES IT TO KNOW AT ONCE WHICH MONSTERS CAN'T POSSIBLY SEE "
                 "YOU; WITHOUT IT, EVERY MONSTER'S SIGHT CHECK TRACES THROUGH THE "
                 "MAP AND BIG MAPS SLOW DOWN (A HUGE ONE CAN DROP EVEN HALF OF ITS "
                 "FRAMES). BUILDING THEM NOW USES ALL FOUR CPU CORES AND CAN TAKE "
                 "SEVERAL HOURS FOR A LARGE WAD (OR BUILD THEM MUCH FASTER ON A "
                 "COMPUTER WITH RDOOM-SIGHT; SEE THE README), BUT ONLY THIS FIRST "
                 "TIME, AS THEY ARE SAVED ON THE SD CARD FOR GOOD. NOT NOW: EACH "
                 "MAP BUILDS ITS OWN TABLE IN THE BACKGROUND WHILE YOU PLAY IT, BUT "
                 "EXPECT SOME DIPS DUE TO PARALLEL PROCESSING.", s);
        for (char *p = body; *p; p++)
            *p = (char)toupper((unsigned char)*p);
        draw_box_text_m(body, 44, 177, 0.9f, 10);    /* (a long page: wider) */
        hint("ENTER: BUILD NOW   BACKSPACE: NOT NOW");
        return;
    }
    const tables_job *j = &L.job;
    int map = L.tfrom + (j->map > 0 ? j->map : 1);
    snprintf(s, sizeof(s), "BUILDING FOR %.40s", L.mods[L.tmod].label);
    for (char *p = s; *p; p++)
        *p = (char)toupper((unsigned char)*p);
    fit_text(s, ART_W - 30);
    small_centred(s, 58, 1.0f);
    snprintf(s, sizeof(s), "MAP %d OF %d: %s", map, L.tn,
             j->name[0] ? j->name : L.tnames[map - 1]);
    small_centred(s, 80, 0.9f);
    bar(92, j->percent);
    int all = ((map - 1) * 100 + j->percent) / (L.tn ? L.tn : 1);
    snprintf(s, sizeof(s), "ALL MAPS: %d%%", all);
    small_centred(s, 112, 0.9f);
    bar(124, all);
    int secs = (int)(now() - j->t0);
    if (secs >= 3600)                   /* 1:05:09 from an hour on */
        snprintf(s, sizeof(s), "ELAPSED %d:%02d:%02d", secs / 3600, secs / 60 % 60, secs % 60);
    else                                /* 4:07 */
        snprintf(s, sizeof(s), "ELAPSED %d:%02d", secs / 60, secs % 60);
    small_centred(s, 144, 0.7f);
    hint("BACKSPACE: STOP (BUILT TABLES ARE KEPT)");
}

static void draw(double t)
{
    memcpy(L.fb, L.bg, sizeof(L.fb));
    if (L.tables != TB_NONE) {
        draw_tables();
        if (now() < L.msg_until)
            draw_notice();
        return;
    }
    switch (L.menu) {
    case MENU_MAIN:
        big_items(MAIN_ITEMS, 3, 92, L.cur[MENU_MAIN], t);
        hint("ENTER: SELECT");
        break;
    case MENU_OPTIONS:
        heading("Options");
        big_items(OPTION_ITEMS, 3, 84, L.cur[MENU_OPTIONS], t);
        hint("ENTER: SELECT   BACKSPACE: BACK");
        break;
    case MENU_WADS:
        draw_wads("WADs", "ENTER: PLAY   BACKSPACE: BACK");
        break;
    case MENU_MULTI:
        lobby_draw(t);
        break;
    case MENU_VIDEO:
        draw_page(L.menu, "Video");
        break;
    case MENU_AUDIO:
        draw_page(L.menu, "Audio");
        break;
    case MENU_CONTROLS:
        draw_controls();
        break;
    default:
        break;
    }
    if (now() < L.msg_until)
        draw_notice();
}

/* ---------------------------------------------------------------- actions */

static int count(menu_id m)
{
    int n;
    switch (m) {
    case MENU_MAIN:     return 3;
    case MENU_MULTI:    return 0;
    case MENU_OPTIONS:  return 3;
    case MENU_WADS:     return L.nmods;
    case MENU_CONTROLS: return ctrl_count();
    default:
        settings_page(m - MENU_VIDEO, &n);
        return n;
    }
}

static int is_page(menu_id m)
{
    return m == MENU_VIDEO || m == MENU_AUDIO || m == MENU_CONTROLS;
}

/* Left/Right/Enter on an option */
static void change(int dir)
{
    int n, idx;
    if (L.menu == MENU_CONTROLS) {
        switch (ctrl_row(L.cur[L.menu], &idx)) {
        case ROW_BUTTON:
            mouse_button_cycle(idx, dir);
            play(SND_CHANGE);
            return;
        case ROW_ACTION:
        case ROW_RESET:
            play(SND_NOPE);         /* (Enter changes those) */
            return;
        default:
            break;                  /* a setting: as on the other pages */
        }
    }
    setting *s = settings_page(L.menu - MENU_VIDEO, &n);
    int i = L.cur[L.menu];
    if (i >= n || !setting_active(s, i))
        play(SND_NOPE);
    else if (setting_change(&s[i], dir))
        play(SND_CHANGE);
}

static const char *choice_path(void)
{
    const char *out = getenv("RDOOM_LOADER_CHOICE");
    return out && *out ? out : "/tmp/rdoom-choice";
}

static int write_choice(int i)
{
    const char *out = choice_path();
    const mod_entry *m = &L.mods[i];
    const char *path = m->path;
    char base[512], why1[64], why2[64], bpath[1024];

    /* one that can't run here (NEEDS BOOM, UNZIP FIRST...): say why */
    if (m->why1[0] || (!m->iwad &&
        addon_base(L.dir, L.wads, L.nwads, path, base, sizeof(base),
                   why1, why2, sizeof(why1)) != 0)) {
        char title[64];
        snprintf(title, sizeof(title), "CAN'T START %.48s", m->label);
        fit_text(title, ART_W - 30);
        if (m->why1[0])
            notice(title, m->why1, m->why2);
        else
            notice(title, why1, why2);
        fprintf(stderr, "loader: %s: %s %s\n", m->label,
                m->why1[0] ? m->why1 : why1, m->why1[0] ? m->why2 : why2);
        return -1;
    }
    FILE *f = fopen(out, "w");
    if (!f) {
        perror(out);
        return -1;
    }
    if (!m->iwad) {
        /* an add-on: on the IWAD it needs (addon.c), then its fix WADs
         * (or SIGIL II after SIGIL) and its DeHackEd patch */
        wad_path(bpath, sizeof(bpath), base);
        snprintf(L.tiwad, sizeof(L.tiwad), "%s", bpath);
        fprintf(f, "%s\nPWAD\n%s\n", path, bpath);
        for (int k = 0; k < m->nextra; k++)
            fprintf(f, "file %s\n", m->extra[k]);
        if (m->deh[0])
            fprintf(f, "deh %s\n", m->deh);
        fprintf(f, "key %s\n", m->key);
        fprintf(stderr, "loader: chose %s on %s (+%d, %s)\n", path, bpath,
                m->nextra, m->deh[0] ? m->deh : "no patch");
    } else {
        snprintf(L.tiwad, sizeof(L.tiwad), "%s", path);
        fprintf(f, "%s\nIWAD\n", path);
        fprintf(stderr, "loader: chose %s\n", path);
    }
    fclose(f);
    return 0;
}

/* Save the Options pages' changes; if the card can't be written (e.g.
 * write-protected), say so rather than pretend. */
static void save_or_complain(void)
{
    int a = settings_save(), b = bindings_save();
    if (a != 0 || b != 0) {
        play(SND_NOPE);
        notice("COULD NOT SAVE THE SETTINGS", "IS THE SD CARD WRITE-PROTECTED?", NULL);
    }
}

/* returns 1 when a game was chosen */
/* ------------------------------------------------------------- sight tables */

/* The entry's own WADs (not the IWAD under an add-on: IWADs ship their
 * tables), in load order. */
static int entry_wads(const mod_entry *m, const char **w)
{
    int n = 0;
    w[n++] = m->path;
    for (int k = 0; k < m->nextra && n < 1 + MOD_MAXEXTRA; k++)
        w[n++] = m->extra[k];
    return n;
}

/* Before entry i's first game: maps without a sight table? Then ask (and
 * return 1); otherwise 0, start the game. Asked once per entry. */
static int tables_offer(int i)
{
    const mod_entry *m = &L.mods[i];
    const char *e = getenv("RDOOM_TABLES_OFFER");
    if (e && *e == '0')
        return 0;
    if (!getenv("RDOOM_SAVEDIR") && !getenv("RDOOM_REJECTCACHE"))
        return 0;                       /* nowhere to keep them */
    const char *w[1 + MOD_MAXEXTRA];
    int nw = entry_wads(m, w);
    tables_game_name(L.tiwad, m->iwad ? NULL : w, m->iwad ? 0 : nw,
                     L.tgame, sizeof(L.tgame));
    if (tables_state(L.tgame))
        return 0;                       /* built, or "not now", before */
    L.tn = tables_needed(w, nw, L.tnames, TABLES_MAXMAPS, &L.ttotal);
    fprintf(stderr, "loader: %s: %d of %d maps without a sight table\n",
            m->label, L.tn, L.ttotal);
    if (!L.tn)
        return 0;
    L.tmod = i;
    L.tables = TB_ASK;
    return 1;
}

/* Run DOOM for tnames[tfrom..]. */
static int tables_run(void)
{
    const mod_entry *m = &L.mods[L.tmod];
    const char *files[1 + MOD_MAXEXTRA];
    int nf = m->iwad ? 0 : entry_wads(m, files);
    return tables_start(&L.job, L.tiwad, files, nf, m->deh, L.tnames + L.tfrom,
                        L.tn - L.tfrom);
}

/* Each frame while building: follow DOOM; when it stops short of the
 * end (a map it can't load), go on from the next map. */
static void tables_follow(void)
{
    if (tables_poll(&L.job) != 0)
        return;
    int next = L.tfrom + (L.job.map > 0 ? L.job.map : 1);
    if (!L.job.finished && next < L.tn && L.job.failed < 8) {
        fprintf(stderr, "loader: DOOM stopped on %s; going on from %s\n",
                L.job.name, L.tnames[next]);
        L.tfrom = next;
        L.job.map = 0;
        if (tables_run() == 0)
            return;
    }
    fprintf(stderr, "loader: sight tables done in %.0f s\n", now() - L.job.t0);
    tables_mark(L.tgame, 1);
    L.tables = TB_NONE;
    L.launch = 1;
}

/* Keys on the two screens. Returns 1: start the game. */
static int tables_key(key k)
{
    if (L.tables == TB_ASK) {
        if (k == K_ENTER) {
            memset(&L.job, 0, sizeof(L.job));
            L.tfrom = 0;
            if (tables_run() != 0) {
                fprintf(stderr, "loader: couldn't start DOOM for the tables\n");
                L.tables = TB_NONE;
                return 1;
            }
            L.tables = TB_BUILD;
            play(SND_SELECT);
        } else if (k == K_BACK) {
            tables_mark(L.tgame, 2);     /* not now: don't ask again */
            L.tables = TB_NONE;
            play(SND_SELECT);
            return 1;
        }
    } else if (L.tables == TB_BUILD && k == K_BACK) {
        tables_cancel(&L.job);
        L.tables = TB_NONE;
        play(SND_BACK);
        notice("STOPPED", "THE TABLES BUILT SO FAR ARE KEPT", NULL);
    }
    return 0;
}

/* ------------------------------------------------- for the lobby (ui.h) */

void ui_heading(const char *s) { heading(s); }
void ui_big_items(const char *const *it, int n, int base, int c, double t)
{
    big_items(it, n, base, c, t);
}
void ui_text(int x, int y, const char *s, float b) { art_small_text(&L.art, L.fb, x, y, s, b); }
int  ui_width(const char *s) { return art_small_width(&L.art, s); }
void ui_centred(const char *s, int y, float b) { small_centred(s, y, b); }
void ui_fit(char *s, int max_w) { fit_text(s, max_w); }
void ui_hint(const char *s) { hint(s); }
void ui_notice(const char *a, const char *b, const char *c) { notice(a, b, c); }
void ui_play(int id) { play(id); }
void ui_wads_draw(const char *title, const char *h) { draw_wads(title, h); }

static void wads_move(key k)
{
    int n = L.nmods, *c = &L.cur[MENU_WADS];
    int t = k == K_HOME ? 0 : k == K_END ? n - 1 :
            *c + (k == K_PGDN ? LIST_ROWS : -LIST_ROWS);
    t = t < 0 ? 0 : t >= n ? n - 1 : t;
    if (t != *c)
        play(SND_MOVE);
    *c = t;
}

void ui_wads_key(key k)
{
    int n = L.nmods, *c = &L.cur[MENU_WADS];
    if (n <= 0)
        return;
    if (k == K_UP || k == K_DOWN) {
        *c = (*c + (k == K_DOWN ? 1 : n - 1)) % n;
        play(SND_MOVE);
    } else if (k == K_PGUP || k == K_PGDN || k == K_HOME || k == K_END)
        wads_move(k);
}

const mod_entry *ui_wads_picked(void)
{
    return L.nmods ? &L.mods[L.cur[MENU_WADS]] : NULL;
}

int ui_entry_iwad(const mod_entry *m, char *iwad, size_t n, char *why1, char *why2,
                  size_t why_n)
{
    char base[512];
    if (m->why1[0]) {
        snprintf(why1, why_n, "%s", m->why1);
        snprintf(why2, why_n, "%s", m->why2);
        return -1;
    }
    if (m->iwad)
        snprintf(iwad, n, "%s", m->path);
    else {
        if (addon_base(L.dir, L.wads, L.nwads, m->path, base, sizeof(base), why1, why2,
                       why_n) != 0)
            return -1;
        snprintf(iwad, n, "%s/%s", L.dir, base);
    }
    return 0;
}

const char *ui_file(int k)
{
    static __thread char path[1024];
    if (k < L.nwads) {
        wad_path(path, sizeof(path), L.wads[k]);
        return path;
    }
    k -= L.nwads;
    for (int i = 0; i < L.nmods; i++) {
        const mod_entry *m = &L.mods[i];
        int n = 1 + m->nextra + (m->deh[0] != 0);
        if (k < n)
            return k == 0 ? m->path : k <= m->nextra ? m->extra[k - 1] : m->deh;
        k -= n;
    }
    return NULL;
}

static int handle(key k)
{
    if (getenv("RDOOM_LOADER_SOUNDLOG"))
        fprintf(stderr, "KEY %d menu %d\n", (int)k, (int)L.menu);
    if (L.tables != TB_NONE)
        return tables_key(k);
    /* a notice on screen: the next key only takes it away, so a message
     * (e.g. "... IS NOW UNBOUND") never makes the key do something else */
    if (now() < L.msg_until) {
        L.msg_until = 0;
        return 0;
    }
    if (L.menu == MENU_MULTI) {
        if (lobby_key(k) == LOBBY_LEAVE)
            L.menu = MENU_MAIN;
        return 0;
    }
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
        if (L.menu == MENU_WADS && n > 0)
            wads_move(k);
        break;
    case K_LEFT:
    case K_RIGHT:
        if (is_page(L.menu))
            change(k == K_RIGHT ? 1 : -1);
        break;
    case K_BACK:
        if (is_page(L.menu)) {
            save_or_complain();         /* back up to Options */
            L.menu = MENU_OPTIONS;
            play(SND_BACK);
        } else if (L.menu != MENU_MAIN) {
            L.menu = MENU_MAIN;
            play(SND_BACK);
        }
        break;
    case K_ENTER:
        if (L.menu == MENU_MAIN) {
            L.menu = *c == 0 ? MENU_WADS : *c == 1 ? MENU_MULTI : MENU_OPTIONS;
            play(SND_SELECT);
            if (L.menu == MENU_MULTI)
                lobby_enter();
        } else if (L.menu == MENU_OPTIONS) {
            L.menu = MENU_VIDEO + *c;
            play(SND_SELECT);
        } else if (L.menu == MENU_WADS && n > 0) {
            save_or_complain();
            if (write_choice(*c) == 0) {
                play(SND_SELECT);
                return tables_offer(*c) ? 0 : 1;
            }
            play(SND_NOPE);         /* e.g. an add-on with no base game */
        } else if (L.menu == MENU_CONTROLS && ctrl_row(*c, &n) == ROW_ACTION) {
            L.capture = n + 1;          /* the next key pressed (capture_key) */
            play(SND_SELECT);
        } else if (L.menu == MENU_CONTROLS && ctrl_row(*c, &n) == ROW_RESET) {
            bindings_reset();
            play(SND_CHANGE);
            notice("CONTROLS RESET TO DEFAULTS", NULL, NULL);
        } else if (L.menu == MENU_CONTROLS && ctrl_row(*c, &n) == ROW_BUTTON) {
            change(1);
        } else if (is_page(L.menu)) {
            /* Enter flips on/off choices; stepped values (music level,
             * reverb amount) change only with Left/Right, so Enter can't
             * creep them up by accident */
            int n;
            setting *st = settings_page(L.menu - MENU_VIDEO, &n);
            if (*c < n && st[*c].kind == OPT_CHOICE)
                change(1);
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
        /* exit status 2 (no IWAD at all): the launcher tells the user to
         * add a game; 1 (IWADs, but no usable art): it starts DOOM */
        int iwads = 0;
        char path[1024];
        for (int k = 0; k < L.nwads; k++) {
            wad_path(path, sizeof(path), L.wads[k]);
            iwads += wad_kind(path) == 1;
        }
        fprintf(stderr, "loader: no IWAD with DOOM's title and menu art in "
                "%s (%d IWADs)\n", L.dir, iwads);
        return iwads ? 1 : 2;
    }
    /* our credit line in the title's bottom band, with this build's
     * version and year (from /etc/rdoom-version: written at build time) */
    {
        char version[64] = "", line[160];
        int year = 0;
        const char *vf = getenv("RDOOM_VERSION_FILE");
        FILE *f = fopen(vf && *vf ? vf : "/etc/rdoom-version", "r");
        if (f) {
            if (fscanf(f, "%63s %d", version, &year) < 1)
                version[0] = 0;
            fclose(f);
        }
        if (year < 2026)
            year = atoi(__DATE__ + 7);          /* the year it was compiled */
        strip_text(line, sizeof(line), version, year);
        strip_draw(L.art.title, line);
        badge_draw(L.art.title);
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
        /* the entry's key (a path, or "together:..."), or (as saved
         * before v1.6.0) a WAD's path, matched by its name */
        int found = 0;
        for (int i = 0; i < L.nmods && !found; i++)
            if (strcmp(L.mods[i].key, last) == 0) {
                L.cur[MENU_WADS] = i;
                found = 1;
            }
        for (int i = 0; i < L.nmods && !found; i++)
            if (strcasecmp(L.mods[i].label, base) == 0) {
                L.cur[MENU_WADS] = i;
                found = 1;
            }
    }

    static const char *const s_move[] = { "DSPSTOP", NULL };
    static const char *const s_sel[] = { "DSPISTOL", NULL };
    static const char *const s_back[] = { "DSSWTCHX", NULL };
    static const char *const s_nope[] = { "DSNOWAY", "DSOOF", NULL };
    static const char *const s_change[] = { "DSSTNMOV", "DSPSTOP", NULL };
    load_sound(SND_MOVE, s_move);
    load_sound(SND_SELECT, s_sel);
    load_sound(SND_BACK, s_back);
    load_sound(SND_NOPE, s_nope);
    load_sound(SND_CHANGE, s_change);
    settings_init();
    bindings_init();

    rv_config cfg;
    rv_default_config(&cfg, ART_W, ART_H);
    if (rv_init(&cfg) != 0) {
        fprintf(stderr, "loader: no display\n");
        return 1;
    }
    if (lobby_resume())                 /* back from a network game */
        L.menu = MENU_MULTI, L.cur[MENU_MAIN] = 1;
    script = getenv("RDOOM_LOADER_SCRIPT");
    if (!script)
        ri_init();
    L.audio_started = pthread_create(&L.audio_thread, NULL, open_audio, NULL) == 0;

    double t0 = now(), fade_out = 0;
    int frame = 0, chosen = 0;
    while (!quit) {
        rv_wait_ready();
        double t = now() - t0;
        if (script) {
            key k = t > FADE_S ? next_scripted(frame) : K_NONE;
            if (k != K_NONE && !fade_out && handle(k)) {
                chosen = 1;
                fade_out = t;
            }
        } else {
            /* every key since the last frame, in order (until a game is
             * chosen: then the rest is ignored) */
            ri_event ev;
            while (ri_poll(&ev)) {
                key k = K_NONE;
                if (L.capture && ev.type == RI_KEY_DOWN) {
                    capture_key(ev.code);   /* Controls: a new key */
                    continue;
                }
                if (L.capture)
                    continue;
                if (ev.type == RI_KEY_DOWN && now() < L.msg_until) {
                    L.msg_until = 0;        /* any key: just the notice away */
                    continue;
                }
                if (ev.type == RI_KEY_DOWN || ev.type == RI_KEY_REPEAT)
                    k = map_key(ev.code);
                else if (ev.type == RI_MOUSE_WHEEL)
                    k = ev.value > 0 ? K_UP : K_DOWN;
                if (k != K_NONE && !fade_out && handle(k)) {
                    chosen = 1;
                    fade_out = t;
                }
            }
        }
        if (L.tables == TB_BUILD)
            tables_follow();
        if (L.menu == MENU_MULTI && lobby_frame() == LOBBY_START && !fade_out) {
            /* (the lobby goes on answering while the screen fades) */
            if (lobby_write_choice(choice_path()) != 0) {
                fprintf(stderr, "loader: can't write %s\n", choice_path());
                break;
            }
            chosen = 1;
            fade_out = t;
        }
        if (L.launch && !fade_out) {
            L.launch = 0;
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
        if (script && !*script && !fade_out && frame > 2000 && L.tables != TB_BUILD)
            break;                  /* tests: script finished, no choice */
    }
    if (L.tables == TB_BUILD)
        tables_cancel(&L.job);          /* (quitting mid-build) */
    lobby_quit();
    settings_save();                    /* (only if anything changed) */
    bindings_save();
    if (L.audio_started)
        pthread_join(L.audio_thread, NULL);
    if (atomic_load(&L.audio))
        ra_shutdown();
    if (!script)
        ri_shutdown();
    rv_shutdown();
    art_free(&L.art);
    wad_close(&L.artwad);
    return chosen ? 0 : 1;
}

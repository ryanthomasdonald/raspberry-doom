/*
 * ui.h - what loader.c lends the lobby's screens (lobby.c): DOOM's
 * lettering, sounds, notices, the WADs list.
 */
#ifndef RDOOM_UI_H
#define RDOOM_UI_H

#include "mods.h"

typedef enum { K_NONE, K_UP, K_DOWN, K_PGUP, K_PGDN, K_HOME, K_END,
               K_ENTER, K_BACK, K_LEFT, K_RIGHT } key;
enum { SND_MOVE, SND_SELECT, SND_BACK, SND_NOPE, SND_CHANGE, SND_COUNT };

void ui_heading(const char *s);
void ui_big_items(const char *const *items, int n, int first_base, int cursor, double t);
void ui_text(int x, int y, const char *s, float b);
int  ui_width(const char *s);
void ui_centred(const char *s, int y, float b);
void ui_fit(char *s, int max_w);        /* cut with "..." */
void ui_hint(const char *s);
void ui_notice(const char *l1, const char *l2, const char *l3);
void ui_play(int sound);

/* the WADs list, to pick a game from */
void ui_wads_draw(const char *title, const char *hint);
void ui_wads_key(key k);                /* moving in it */
const mod_entry *ui_wads_picked(void);  /* NULL: none there */
/* An entry's IWAD (path). Returns 0; -1 when it can't run: why (two short
 * lines). */
int  ui_entry_iwad(const mod_entry *m, char *iwad, size_t n, char *why1,
                   char *why2, size_t why_n);
/* every .wad in the WADs folder and in the add-ons there: path k, or NULL */
const char *ui_file(int k);

#endif

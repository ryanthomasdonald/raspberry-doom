/*
 * art.h - everything the loader draws, taken from a DOOM IWAD at run time:
 * the title picture (dimmed in true colour), DOOM's big red menu lettering
 * (cut out of the menu pictures), the small HUD message font and the skull
 * cursor. Nothing derived from id's artwork is stored in the repository.
 *
 * The screen is 320x200 XRGB8888, shown through the same pixel-exact
 * scaler as the game.
 */
#ifndef RDOOM_ART_H
#define RDOOM_ART_H

#include <stdint.h>
#include "wad.h"

#define ART_W 320
#define ART_H 200

typedef struct {
    int w, h;
    int16_t *px;            /* palette index, or -1 = transparent */
    int left, top;          /* patch offsets (skull) */
} art_pic;

typedef struct {
    uint32_t pal[256];      /* XRGB8888 */
    uint32_t *title;        /* TITLEPIC in true colour, full brightness */
    art_pic big[128];       /* tall capitals (menu lettering) */
    art_pic small[128];     /* the small letters of the menu lettering */
    art_pic hu[128];        /* HUD font, STCFN033..095 */
    art_pic skull[2];       /* M_SKULL1/2 */
    int body;               /* height of a small menu letter */
} art_set;

/* Build everything from an IWAD. Returns 0, or -1 if it lacks the art. */
int  art_load(art_set *a, const wad_file *w);
void art_free(art_set *a);

/* The title, every pixel's RGB scaled by `bright` (0..1). */
void art_background(const art_set *a, uint32_t *fb, float bright);

/* Menu lettering: upper-case characters use the tall capitals, lower-case
 * the small letters (so "WADs" and "Options" come out as written). y is
 * the baseline. Returns the x after the text. bright scales the colours. */
int  art_big_text(const art_set *a, uint32_t *fb, int x, int y,
                  const char *s, float bright);
int  art_big_width(const art_set *a, const char *s);
/* HUD font (upper case only, like DOOM's messages). y is the top. */
int  art_small_text(const art_set *a, uint32_t *fb, int x, int y,
                    const char *s, float bright);
int  art_small_width(const art_set *a, const char *s);
#define ART_SMALL_H 8           /* line height of the HUD font */

void art_pic_draw(const art_set *a, uint32_t *fb, const art_pic *p, int x,
                  int y, float bright);

/* Scale a whole frame (fades). */
void art_fade(uint32_t *fb, float bright);

#endif

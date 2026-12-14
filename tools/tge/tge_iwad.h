/*
 * tge_iwad.h - DOOM: The Gallery Experience as an IWAD of its own: DOOM's
 * basics from the shareware doom1.wad (its status bar, menus, fonts,
 * weapons, sounds), moved onto a palette made for TGE's art (art.h); TGE's
 * level (tge_map.h) with its textures and flats; its sky; its music.
 */
#ifndef TGE_IWAD_H
#define TGE_IWAD_H

#include <stddef.h>
#include <stdint.h>

#include "json.h"
#include "tge_map.h"
#include "zipread.h"

/* base: doom1.wad's bytes (changed in place); ogg: the level's music.
 * Writes out; m gets the level (for its numbers). 0, or -1 with a
 * message. */
int tge_iwad(const zip_t *z, const jnode *level, const uint8_t *ogg, size_t olen,
             uint8_t *base, size_t blen, const char *out, tge_map *m);

#endif

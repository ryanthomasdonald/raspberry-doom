/*
 * addon.h - which IWAD an add-on (PWAD) needs, and where it is.
 *
 * An add-on can't run on its own: DOOM loads it on top of an IWAD (-iwad
 * base -file addon). Left to itself, DOOM picks the IWAD from a fixed list
 * (DOOM II first), so a DOOM 1 add-on like Sigil would load on DOOM II.
 * The add-on's map names tell what it needs:
 *
 *   MAPxx   DOOM II (doom2.wad; Final DOOM's tnt/plutonia only if alone)
 *   E4My    The Ultimate Doom (episode 4)
 *   E2/E3   registered or Ultimate DOOM
 *   E1My    registered or Ultimate DOOM (the shareware doom1.wad refuses
 *           add-ons: "You cannot -file with the shareware version")
 *   E5My    The Ultimate Doom, which then gets a fifth episode (SIGIL.WAD;
 *           with UMAPINFO, or else the menu picture M_EPI5 and the rest).
 *           SIGIL_COMPAT.WAD replaces episode 3 instead and also works on
 *           registered DOOM
 *   E6+     The Ultimate Doom, with a UMAPINFO lump describing the episode
 *           (SIGIL II); refused without one
 *   none    (music, graphics, sounds only) registered/Ultimate DOOM, else
 *           DOOM II
 *
 * IWADs are recognised by content, not by name: E4M1 = Ultimate, E2M1 or
 * E3M1 = registered, E1M1 only = shareware, MAP01 = DOOM II / Final DOOM.
 */
#ifndef RDOOM_ADDON_H
#define RDOOM_ADDON_H

#include <stddef.h>

/* For the PWAD dir/pwad (or pwad itself if it is a path; names: the WADs
 * folder's .wad files, where the IWADs are: names in dir, or paths), find
 * the IWAD to start it with. Returns 0 and the IWAD's entry in names (a
 * file name in dir, or its path) in base, or
 * -1 with two short lines for the screen (upper case, HUD font) in why1
 * and why2. */
int addon_base(const char *dir, char *const *names, int n, const char *pwad,
               char *base, size_t base_n, char *why1, char *why2,
               size_t why_n);

#endif

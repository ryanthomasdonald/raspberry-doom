/*
 * mods.h - the WADs menu's entries (v1.6.0): WADs in the WADs folder and
 * add-ons dropped in as folders, as downloaded (unzipped).
 *
 *   WADs/doom.wad                    a game (IWAD)
 *   WADs/SIGIL_II_V1_0.WAD           an add-on (PWAD), on the IWAD it needs
 *   WADs/av/AV.WAD + AVMOVFIX.WAD    a folder ("av" in the menu): its main
 *                                     WAD (the most maps),
 *          + AV.DEH + AV.EXE ...      the small WADs that only fix some of
 *                                     its maps (loaded after it), a
 *                                     DeHackEd patch for it; programs,
 *                                     text, demos ignored. Its other WADs
 *                                     are entries of their own.
 *
 * Entries that can't run say why (greyed, with a short tag):
 *   ZDOOM ONLY     Hexen-format or UDMF maps, or GL nodes only
 *                  (ZDoom/GZDoom; maps without nodes play since v1.9.0)
  * (Boom maps and extended nodes play since v1.7.0, MBF and MBF21 add-ons
 * since v1.9.0: no tag.)
 *   UNZIP FIRST    a .zip (unzip it on a computer)
 *   UNPACK FIRST   only a self-extracting .exe, .rar or .7z inside
 * Two or more add-ons that only add episodes to The Ultimate Doom (SIGIL,
 * SIGIL II) also get an entry that loads them together.
 */
#ifndef RDOOM_MODS_H
#define RDOOM_MODS_H

#include <stddef.h>

#define MOD_MAXEXTRA 8
#define MOD_PATH 512

typedef struct {
    char label[96];             /* shown in the list */
    char tag[24];               /* after it, dimmer ("" none) */
    char key[MOD_PATH];         /* remembered as the last choice */
    char path[MOD_PATH];        /* the WAD (main WAD) */
    int iwad;                   /* a game of its own */
    char extra[MOD_MAXEXTRA][MOD_PATH];   /* WADs loaded after it */
    int nextra;
    char deh[MOD_PATH];         /* a DeHackEd patch for it, or "" */
    char why1[64], why2[64];    /* can't run: why ("" when it can) */
} mod_entry;

/* Scan the WADs folder. Returns the number of entries (sorted by label)
 * in *out (free() it), 0 if none. */
int mods_scan(const char *dir, mod_entry **out);
/* ...or of several folders, as one (v1.9.0: a card's RDOOMDATA and
 * RDOOMBOOT drives, for rdoom-sight); a name in more than one: the first
 * folder's. flat: bit k set, only the .wad files right in dirs[k] (no
 * folders, zips: RDOOMBOOT's root, as the Pi's launcher lists it) */
int mods_scan_dirs(const char *const *dirs, int ndirs, unsigned flat, mod_entry **out);

/* Can this PWAD's maps be played here? 0 yes; else -1 with the tag and
 * two short lines (upper case, HUD font). */
int mods_check(const char *path, char *tag, size_t tag_n, char *why1,
               char *why2, size_t why_n);

#endif

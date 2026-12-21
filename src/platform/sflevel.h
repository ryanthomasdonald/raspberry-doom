/*
 * sflevel.h - a soundfont's music level before anyone has chosen one.
 *
 * The music level (dB) is remembered per soundfont (the boot menu's
 * Audio page); this is where a soundfont starts. 0 dB for all but the
 * bundled TimGM6mb: its loudest songs (E1M2, E1M5, E1M7, E2M6...) peak
 * some 3.6 dB above the loudest of the SC-55 v1.2b soundfont the game's
 * balance was tuned with (short-term loudness, 95th percentile, over all
 * 32 of Ultimate DOOM's songs), so it starts 4 dB down. Song by song the
 * two differ either way (each voices its instruments differently); this
 * matches the loudest the music gets. The user's call, v2.0.0.
 *
 * Shared by music.c (no level given at all: the browser) and the boot
 * menu (a soundfont with no level of its own yet).
 */
#ifndef RDOOM_SFLEVEL_H
#define RDOOM_SFLEVEL_H

#include <strings.h>

#define SF_BUNDLED "TimGM6mb.sf2"
#define SF_BUNDLED_LEVEL_DB (-4)

static inline int sf_default_level(const char *name)
{
    return name && strcasecmp(name, SF_BUNDLED) == 0 ? SF_BUNDLED_LEVEL_DB : 0;
}

#endif

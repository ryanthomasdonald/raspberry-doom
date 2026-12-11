// Emacs style mode select   -*- C++ -*-
//-----------------------------------------------------------------------------
//
// DESCRIPTION:
//  RDOOM: MUSINFO, music that changes as the player moves (ZDoom's lump,
//  supported by PrBoom+ and dsda-doom; Ancient Aliens uses it).
//
//  The lump lists, per map, numbered music lumps:
//	MAP01
//	1 D_RUNNIN
//	2 D_FLEE
//  Things of types 14101 to 14164 are music changers: when the player
//  has been in a changer's sector for 30 tics, track (type - 14100)
//  plays; 14100 brings back the level's own music. Changers aren't drawn
//  and do nothing else. As in PrBoom+, from its s_advsound.c.
//
//-----------------------------------------------------------------------------

#include <ctype.h>
#include <string.h>
#include <strings.h>
#include <stdlib.h>
#include "i_system.h"

#include "doomdef.h"
#include "doomstat.h"
#include "w_wad.h"
#include "z_zone.h"
#include "p_local.h"
#include "s_sound.h"
#include "r_state.h"

#define MUSINFO_FIRST	14100
#define MUSINFO_LAST	14164
#define MUSINFO_TRACKS	(MUSINFO_LAST - MUSINFO_FIRST + 1)

typedef struct
{
    sector_t*	sector;
    int		track;
} changer_t;

static char		tracks[MUSINFO_TRACKS][9];	// this map's ("" none)
static changer_t*	changers;
static int		numchangers, maxchangers;
static int		pending = -1;	// the changer the player is in
static int		current = -1;	// the one whose track plays
static int		tics;

// Called at each level start, before the things spawn
void P_MusInfoLevel (const char* mapname)
{
    int		lump = W_CheckNumForName ("MUSINFO");
    char*	text;
    int		len, i, inmap = 0;
    char	tok[64];

    numchangers = 0;
    pending = current = -1;
    tics = 0;
    memset (tracks, 0, sizeof(tracks));
    if (lump < 0)
	return;

    text = W_CacheLumpNum (lump, PU_STATIC);
    len = W_LumpLength (lump);
    for (i = 0; i < len; )
    {
	int	n = 0, num;

	// a token (comments // to the end of the line)
	while (i < len && isspace ((unsigned char)text[i]))
	    i++;
	if (i + 1 < len && text[i] == '/' && text[i+1] == '/')
	{
	    while (i < len && text[i] != '\n')
		i++;
	    continue;
	}
	while (i < len && !isspace ((unsigned char)text[i]) && n < 63)
	    tok[n++] = text[i++];
	tok[n] = 0;
	if (!n)
	    continue;

	if (!isdigit ((unsigned char)tok[0]))
	{
	    inmap = !strcasecmp (tok, mapname);	// a map's name
	    continue;
	}
	num = atoi (tok);
	// its lump name
	while (i < len && (text[i] == ' ' || text[i] == '\t'))
	    i++;
	n = 0;
	while (i < len && !isspace ((unsigned char)text[i]) && n < 63)
	    tok[n++] = text[i++];
	tok[n] = 0;
	if (inmap && num > 0 && num < MUSINFO_TRACKS && n && n <= 8
	    && W_CheckNumForName (tok) >= 0)
	{
	    strncpy (tracks[num], tok, 8);
	    tracks[num][8] = 0;
	}
    }
    Z_Free (text);
}

// A map thing: is it a music changer? (it is then not spawned)
boolean P_MusInfoThing (int type, fixed_t x, fixed_t y)
{
    if (type < MUSINFO_FIRST || type > MUSINFO_LAST)
	return false;
    if (numchangers == maxchangers)
    {
	maxchangers = maxchangers ? maxchangers * 2 : 16;
	changers = realloc (changers, maxchangers * sizeof(*changers));
	if (!changers)
	    I_Error ("P_MusInfoThing: out of memory");
    }
    changers[numchangers].sector = R_PointInSubsector (x, y)->sector;
    changers[numchangers].track = type - MUSINFO_FIRST;
    numchangers++;
    return true;
}

// Each tic: the displayed player's sector
void P_MusInfoTicker (void)
{
    mobj_t*	mo = players[displayplayer].mo;
    int		i, in = -1;

    if (!numchangers || !mo)
	return;
    for (i = 0; i < numchangers; i++)
	if (changers[i].sector == mo->subsector->sector)
	{
	    in = i;
	    break;
	}
    if (in < 0)
	return;			// keeps the last changer's track
    if (in != pending)
    {
	pending = in;
	tics = 30;
	return;
    }
    if (tics > 0 && --tics)
	return;
    if (pending == current)
	return;
    current = pending;
    {
	int track = changers[current].track;

	if (track == 0)
	    S_LevelMusic ();
	else if (tracks[track][0])
	    S_ChangeMusicLump (tracks[track], true);
    }
}

// For savegames: the changer whose track plays (-1 none), and back
int P_MusInfoCurrent (void)
{
    return current;
}

void P_MusInfoRestore (int changer)
{
    if (changer < 0 || changer >= numchangers)
	return;
    pending = current = changer;
    tics = 0;
    if (changers[changer].track == 0)
	S_LevelMusic ();
    else if (tracks[changers[changer].track][0])
	S_ChangeMusicLump (tracks[changers[changer].track], true);
}

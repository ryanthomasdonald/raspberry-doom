// Emacs style mode select   -*- C++ -*- 
//-----------------------------------------------------------------------------
//
// $Id:$
//
// Copyright (C) 1993-1996 by id Software, Inc.
//
// This source is available for distribution and/or modification
// only under the terms of the DOOM Source Code License as
// published by id Software. All rights reserved.
//
// The source is distributed in the hope that it will be useful,
// but WITHOUT ANY WARRANTY; without even the implied warranty of
// FITNESS FOR A PARTICULAR PURPOSE. See the DOOM Source Code License
// for more details.
//
// $Log:$
//
// DESCRIPTION:
//	Archiving: SaveGame I/O.
//
//-----------------------------------------------------------------------------

static const char
rcsid[] = "$Id: p_tick.c,v 1.4 1997/02/03 16:47:55 b1 Exp $";

#include <stdint.h>
#include <stdlib.h>
#include "i_system.h"
#include "z_zone.h"
#include "p_local.h"

// State.
#include "doomstat.h"
#include "m_random.h"	// RDOOM
#include "r_state.h"

byte*		save_p;
int		savegame_version = 6;	// RDOOM: of the save being read

// RDOOM: a structure as version 3 saves hold it: today's, up to its
// first Boom field (rounded up to its alignment, as sizeof was)
#include <stddef.h>
#define V3SIZE(type, field)	((offsetof(type, field) + 7) & ~(size_t)7)
#define SAVESIZE(type, field)	(savegame_version < 4 ? V3SIZE(type, field) \
				 : sizeof(type))


// RDOOM: bounds for loading. G_DoLoadGame sets save_end to the end of the
// file; every read and every saved index is checked, so a damaged or
// truncated save stops with a message instead of reading past the file
// or following a wild index (vanilla trusted the file completely).
byte*		save_end;

static void P_BadSave (void)
{
    I_Error ("This save is damaged and can't be loaded.");
}

static void P_SaveNeed (size_t n)
{
    if (save_end && (save_p > save_end || (size_t)(save_end - save_p) < n))
	P_BadSave ();
}

static intptr_t P_SaveIndex (intptr_t i, intptr_t n)
{
    if (i < 0 || i >= n)
	P_BadSave ();
    return i;
}


// Pads save_p to a 4-byte boundary
//  so that the load/save works on SGI&Gecko.
// RDOOM: 8 bytes: the structures saved hold 64-bit pointers. (With 4,
// every other structure was misaligned: harmless on the Pi's CPU, but
// undefined behaviour, which UBSan reports.) The save and load buffers
// are both 8-byte aligned (malloc, Z_Malloc).
#define SAVEALIGN	8
#define PADSAVEP()	save_p += (SAVEALIGN - ((intptr_t) save_p & (SAVEALIGN-1))) & (SAVEALIGN-1)



//
// P_ArchiveSize
// RDOOM: an upper bound on what P_ArchivePlayers, P_ArchiveWorld,
// P_ArchiveThinkers and P_ArchiveSpecials write. Each thinker is saved at
// most once (as a thing or as a special), as a class byte, up to
// SAVEALIGN-1 pad bytes and its structure.
//
#define MAXOF(a,b)	((a) > (b) ? (a) : (b))
size_t P_ArchiveSize (void)
{
    size_t	biggest, n;
    thinker_t*	th;

    biggest = MAXOF (sizeof(mobj_t), sizeof(ceiling_t));
    biggest = MAXOF (biggest, sizeof(vldoor_t));
    biggest = MAXOF (biggest, sizeof(floormove_t));
    biggest = MAXOF (biggest, sizeof(plat_t));
    biggest = MAXOF (biggest, sizeof(lightflash_t));
    biggest = MAXOF (biggest, sizeof(strobe_t));
    biggest = MAXOF (biggest, sizeof(glow_t));
    biggest = MAXOF (biggest, sizeof(fireflicker_t));	// RDOOM: and Boom's
    biggest = MAXOF (biggest, sizeof(elevator_t));
    biggest = MAXOF (biggest, sizeof(scroll_t));
    biggest = MAXOF (biggest, sizeof(pusher_t));
    biggest = MAXOF (biggest, sizeof(friction_t));

    n = 0;
    for (th = thinkercap.next ; th != &thinkercap ; th = th->next)
	n++;

    return MAXPLAYERS * (SAVEALIGN - 1 + sizeof(player_t))	// players
	+ (size_t)numsectors * 7 * sizeof(short)		// world
	+ (size_t)numlines * 13 * sizeof(short)
	+ SAVEALIGN + (size_t)numsectors * 7 * sizeof(fixed_t)	// v4's
	+ (size_t)numsides * 2 * sizeof(fixed_t) + 5 * sizeof(int)
	+ n * (1 + SAVEALIGN - 1 + biggest) + 2;		// thinkers, 2 end markers
}


//
// P_ArchivePlayers
//
void P_ArchivePlayers (void)
{
    int		i;
    int		j;
    player_t*	dest;
		
    for (i=0 ; i<MAXPLAYERS ; i++)
    {
	if (!playeringame[i])
	    continue;
	
	PADSAVEP();

	dest = (player_t *)save_p;
	memcpy (dest,&players[i],sizeof(player_t));
	save_p += sizeof(player_t);
	for (j=0 ; j<NUMPSPRITES ; j++)
	{
	    if (dest->psprites[j].state)
	    {
		dest->psprites[j].state 
		    = (state_t *)(dest->psprites[j].state-states);
	    }
	}
    }
}



//
// P_UnArchivePlayers
//
void P_UnArchivePlayers (void)
{
    int		i;
    int		j;
	
    for (i=0 ; i<MAXPLAYERS ; i++)
    {
	if (!playeringame[i])
	    continue;
	
	PADSAVEP();

	P_SaveNeed (sizeof(player_t));
	memcpy (&players[i], save_p, sizeof(player_t));
	save_p += sizeof(player_t);
	
	// will be set when unarc thinker
	players[i].mo = NULL;	
	players[i].message = NULL;
	players[i].attacker = NULL;

	for (j=0 ; j<NUMPSPRITES ; j++)
	{
	    if (players[i]. psprites[j].state)
	    {
		players[i]. psprites[j].state 
		    = &states[P_SaveIndex ((intptr_t)players[i].psprites[j].state, num_states)];
	    }
	}
    }
}


//
// P_ArchiveWorld
//
void P_ArchiveWorld (void)
{
    int			i;
    int			j;
    sector_t*		sec;
    line_t*		li;
    side_t*		si;
    short*		put;
	
    put = (short *)save_p;
    
    // do sectors
    for (i=0, sec = sectors ; i<numsectors ; i++,sec++)
    {
	*put++ = sec->floorheight >> FRACBITS;
	*put++ = sec->ceilingheight >> FRACBITS;
	*put++ = sec->floorpic;
	*put++ = sec->ceilingpic;
	*put++ = sec->lightlevel;
	*put++ = sec->special;		// needed?
	*put++ = sec->tag;		// needed?
    }

    
    // do lines
    for (i=0, li = lines ; i<numlines ; i++,li++)
    {
	*put++ = li->flags;
	*put++ = li->special;
	*put++ = li->tag;
	for (j=0 ; j<2 ; j++)
	{
	    if (li->sidenum[j] == -1)
		continue;
	    
	    si = &sides[li->sidenum[j]];

	    *put++ = si->textureoffset >> FRACBITS;
	    *put++ = si->rowoffset >> FRACBITS;
	    *put++ = si->toptexture;
	    *put++ = si->bottomtexture;
	    *put++ = si->midtexture;	
	}
    }
	
    save_p = (byte *)put;
}



//
// P_UnArchiveWorld
//
void P_UnArchiveWorld (void)
{
    int			i;
    int			j;
    sector_t*		sec;
    line_t*		li;
    side_t*		si;
    short*		get;
	
    // the whole block: 7 shorts a sector, 3 a line, 5 a side
    {
	size_t	n = (size_t)numsectors * 7;
	for (i=0, li = lines ; i<numlines ; i++,li++)
	    n += 3 + 5 * ((li->sidenum[0] != -1) + (li->sidenum[1] != -1));
	P_SaveNeed (n * sizeof(short));
    }
    get = (short *)save_p;
    
    // do sectors
    for (i=0, sec = sectors ; i<numsectors ; i++,sec++)
    {
	sec->floorheight = *get++ << FRACBITS;
	sec->ceilingheight = *get++ << FRACBITS;
	sec->floorpic = *get++;
	sec->ceilingpic = *get++;
	sec->lightlevel = *get++;
	sec->special = *get++;		// needed?
	sec->tag = *get++;		// needed?
	sec->floordata = sec->ceilingdata = sec->lightingdata = NULL;
	sec->soundtarget = 0;
    }
    
    // do lines
    for (i=0, li = lines ; i<numlines ; i++,li++)
    {
	li->flags = *get++;
	li->special = *get++;
	li->tag = *get++;
	for (j=0 ; j<2 ; j++)
	{
	    if (li->sidenum[j] == -1)
		continue;
	    si = &sides[li->sidenum[j]];
	    si->textureoffset = *get++ << FRACBITS;
	    si->rowoffset = *get++ << FRACBITS;
	    si->toptexture = *get++;
	    si->bottomtexture = *get++;
	    si->midtexture = *get++;
	}
    }
    save_p = (byte *)get;	
}





//
// RDOOM: version 4 adds Boom's moving parts of the world, at full
// precision (vanilla's whole units above round them): heights (floors
// can stop between units in Boom maps), scrolled flat offsets, the
// automap's memory of secrets, and wall offsets (scrollers).
//
void P_ArchiveWorldBoom (void)
{
    int		i;
    fixed_t*	put;

    PADSAVEP();
    put = (fixed_t *)save_p;
    for (i = 0; i < numsectors; i++)
    {
	*put++ = sectors[i].floorheight;
	*put++ = sectors[i].ceilingheight;
	*put++ = sectors[i].floor_xoffs;
	*put++ = sectors[i].floor_yoffs;
	*put++ = sectors[i].ceiling_xoffs;
	*put++ = sectors[i].ceiling_yoffs;
	*put++ = sectors[i].oldspecial;
    }
    for (i = 0; i < numsides; i++)
    {
	*put++ = sides[i].textureoffset;
	*put++ = sides[i].rowoffset;
    }
    M_GetRandomState (put);	// the random numbers' state
    put += 3;
    // the Revenant tracer's phase (A_Tracer), and MUSINFO's track
    {
	extern int gametic, basetic;
	*put++ = (gametic - basetic) & 3;
    }
    *put++ = P_MusInfoCurrent ();
    save_p = (byte *)put;
}

void P_UnArchiveWorldBoom (void)
{
    int		i;
    fixed_t*	get;

    if (savegame_version < 4)
	return;
    PADSAVEP();
    P_SaveNeed (((size_t)numsectors * 7 + (size_t)numsides * 2 + 5) * sizeof(fixed_t));
    get = (fixed_t *)save_p;
    for (i = 0; i < numsectors; i++)
    {
	sectors[i].floorheight = *get++;
	sectors[i].ceilingheight = *get++;
	sectors[i].floor_xoffs = *get++;
	sectors[i].floor_yoffs = *get++;
	sectors[i].ceiling_xoffs = *get++;
	sectors[i].ceiling_yoffs = *get++;
	sectors[i].oldspecial = *get++;
    }
    for (i = 0; i < numsides; i++)
    {
	sides[i].textureoffset = *get++;
	sides[i].rowoffset = *get++;
    }
    M_SetRandomState (get);
    get += 3;
    {
	extern int gametic, basetic;
	basetic = gametic - (*get++ & 3);
    }
    P_MusInfoRestore (*get++);
    save_p = (byte *)get;
}


//
// Thinkers
//
typedef enum
{
    tc_end,
    tc_mobj

} thinkerclass_t;



//
// P_ArchiveThinkers
//
//
// RDOOM: a thing's target and tracer (whom it attacks; a revenant missile's
// quarry) are pointers. Vanilla saved them raw and, on loading, cleared
// target and kept tracer: a monster caught mid-attack fired at nothing
// and a homing missile steered by a stale pointer, both crashes (Deus
// Vult MAP05). Now they are saved as -(n+1), n being the thing's place
// in the saved list (pointers are never that small), and linked again on
// loading. Saves from before keep raw pointers: those are matched to
// things by the old addresses the saved list itself holds (each saved
// thing's thinker links name its neighbours), and the rest left empty.
//
typedef struct { intptr_t key; int index; } P_PtrIndex;

static int P_ComparePtr (const void *a, const void *b)
{
    intptr_t x = ((const P_PtrIndex *) a)->key, y = ((const P_PtrIndex *) b)->key;
    return x < y ? -1 : x > y;
}

static P_PtrIndex*	ptrindex;
static int		numptrindex;

static int P_FindPtr (intptr_t key)
{
    P_PtrIndex	k = { key, 0 }, *r;

    if (!key || !numptrindex)
	return -1;
    r = bsearch (&k, ptrindex, numptrindex, sizeof(*ptrindex), P_ComparePtr);
    return r ? r->index : -1;
}

static mobj_t* P_SavedRef (mobj_t *m)
{
    int i = P_FindPtr ((intptr_t) m);
    return i < 0 ? NULL : (mobj_t *) (intptr_t) -(i + 1);
}

void P_ArchiveThinkers (void)
{
    thinker_t*		th;
    mobj_t*		mobj;
    int			n = 0;

    // RDOOM: every thing's place in the saved list
    for (th = thinkercap.next ; th != &thinkercap ; th=th->next)
	if (th->function.acp1 == (actionf_p1)P_MobjThinker)
	    n++;
    ptrindex = realloc (ptrindex, (n + 1) * sizeof(*ptrindex));
    numptrindex = 0;
    for (th = thinkercap.next ; th != &thinkercap ; th=th->next)
	if (th->function.acp1 == (actionf_p1)P_MobjThinker)
	{
	    ptrindex[numptrindex].key = (intptr_t) th;
	    ptrindex[numptrindex].index = numptrindex;
	    numptrindex++;
	}
    qsort (ptrindex, numptrindex, sizeof(*ptrindex), P_ComparePtr);
	
    // save off the current thinkers
    for (th = thinkercap.next ; th != &thinkercap ; th=th->next)
    {
	if (th->function.acp1 == (actionf_p1)P_MobjThinker)
	{
	    *save_p++ = tc_mobj;
	    PADSAVEP();
	    mobj = (mobj_t *)save_p;
	    memcpy (mobj, th, sizeof(*mobj));
	    save_p += sizeof(*mobj);
	    mobj->state = (state_t *)(mobj->state - states);
	    mobj->target = P_SavedRef (mobj->target);	// RDOOM
	    mobj->tracer = P_SavedRef (mobj->tracer);
	    mobj->lastenemy = P_SavedRef (mobj->lastenemy);	// v4
	    
	    if (mobj->player)
		mobj->player = (player_t *)((mobj->player-players) + 1);
	    continue;
	}
		
	// I_Error ("P_ArchiveThinkers: Unknown thinker function");
    }

    // add a terminating marker
    *save_p++ = tc_end;	
}



//
// RDOOM: link the loaded things' targets and tracers again: -(n+1) is the
// n-th thing (saves from now on); a raw pointer (older saves) is looked up
// among the old addresses the saved links give: thing n+1's "prev" and
// thing n-1's "next" are thing n's address, whenever no other kind of
// thinker sat between them (any wrong guess is the address of a door or
// light, which no target points to). Anything else stays empty.
//
static void P_LinkTargets (mobj_t **loaded, intptr_t *saved, int n)
{
    int		i, k, m = 0, want = 0, got = 0;

    ptrindex = realloc (ptrindex, (2 * n + 1) * sizeof(*ptrindex));
    for (i = 0; i < n; i++)
    {
	if (i + 1 < n)
	    ptrindex[m++] = (P_PtrIndex) { saved[5*(i+1)+2], i };
	if (i > 0)
	    ptrindex[m++] = (P_PtrIndex) { saved[5*(i-1)+3], i };
    }
    numptrindex = m;
    qsort (ptrindex, numptrindex, sizeof(*ptrindex), P_ComparePtr);

    for (i = 0; i < n; i++)
	for (k = 0; k < 3; k++)		// target, tracer, lastenemy
	{
	    intptr_t	v = saved[5*i + (k == 2 ? 4 : k)];
	    int		j = -1;
	    want += v != 0;
	    if (v < 0 && v >= -(intptr_t) n)
		j = (int) (-v - 1);
	    else if (v > 0)
		j = P_FindPtr (v);
	    if (j >= 0 && j < n)
	    {
		if (k == 0)
		    loaded[i]->target = loaded[j];
		else if (k == 1)
		    loaded[i]->tracer = loaded[j];
		else
		    loaded[i]->lastenemy = loaded[j];
		got++;
	    }
	}
    if (want)
	printf ("P_UnArchiveThinkers: %d of %d targets and tracers linked\n",
		got, want);
}

//
// P_UnArchiveThinkers
//
void P_UnArchiveThinkers (void)
{
    byte		tclass;
    thinker_t*		currentthinker;
    thinker_t*		next;
    mobj_t*		mobj;
    
    // remove all the current thinkers
    currentthinker = thinkercap.next;
    while (currentthinker != &thinkercap)
    {
	next = currentthinker->next;
	
	if (currentthinker->function.acp1 == (actionf_p1)P_MobjThinker)
	    P_RemoveMobj ((mobj_t *)currentthinker);
	else
	    Z_Free (currentthinker);

	currentthinker = next;
    }
    P_InitThinkers ();

    // RDOOM: the things read, and what each saved (see P_ArchiveThinkers)
    mobj_t**	loaded = NULL;
    intptr_t*	saved = NULL;	// per thing: target, tracer, prev, next, lastenemy
    int		nloaded = 0, maxloaded = 0;
	
    // read in saved thinkers
    while (1)
    {
	P_SaveNeed (1);
	tclass = *save_p++;
	switch (tclass)
	{
	  case tc_end:
	    P_LinkTargets (loaded, saved, nloaded);	// RDOOM
	    free (loaded);
	    free (saved);
	    return; 	// end of list
			
	  case tc_mobj:
	    PADSAVEP();
	    mobj = Z_Malloc (sizeof(*mobj), PU_LEVEL, NULL);
	    {
				// (RDOOM: version 5 saves end before MBF's fields)
		size_t size = savegame_version < 4 ? V3SIZE (mobj_t, touching_sectorlist)
		    : savegame_version < 6 ? V3SIZE (mobj_t, flags2) : sizeof(mobj_t);

		memset (mobj, 0, sizeof(*mobj));
		P_SaveNeed (size);
		memcpy (mobj, save_p, size);
		save_p += size;
	    }
	    // RDOOM: Boom's: rebuilt (sector nodes) or new (friction)
	    mobj->touching_sectorlist = NULL;
	    if (!mobj->friction)
	    {
		mobj->friction = ORIG_FRICTION;
		mobj->movefactor = ORIG_FRICTION_FACTOR;
	    }
	    mobj->state = &states[P_SaveIndex ((intptr_t)mobj->state, num_states)];
	    // RDOOM: target and tracer are linked once all are read
	    if (nloaded == maxloaded)
	    {
		maxloaded = maxloaded ? maxloaded * 2 : 256;
		loaded = realloc (loaded, maxloaded * sizeof(*loaded));
		saved = realloc (saved, maxloaded * 5 * sizeof(*saved));
		if (!loaded || !saved)
		    I_Error ("P_UnArchiveThinkers: out of memory");
	    }
	    loaded[nloaded] = mobj;
	    saved[5*nloaded] = (intptr_t) mobj->target;
	    saved[5*nloaded+1] = (intptr_t) mobj->tracer;
	    saved[5*nloaded+2] = (intptr_t) mobj->thinker.prev;
	    saved[5*nloaded+3] = (intptr_t) mobj->thinker.next;
	    saved[5*nloaded+4] = (intptr_t) mobj->lastenemy;	// RDOOM: v4
	    nloaded++;
	    mobj->target = NULL;
	    mobj->tracer = NULL;
	    mobj->lastenemy = NULL;
	    if (mobj->player)
	    {
		mobj->player = &players[P_SaveIndex ((intptr_t)mobj->player-1, MAXPLAYERS)];
		mobj->player->mo = mobj;
	    }
	    P_SetThingPosition (mobj);
	    	    mobj->info = &mobjinfo[P_SaveIndex (mobj->type, num_mobj_types)];
	    if (savegame_version < 6)
	    {
		// RDOOM: MBF21's flags (DOOM's bosses' ways) as they spawn
		mobj->flags2 = mobj->info->flags2;
		mobj->dropoffz = mobj->subsector->sector->floorheight;
	    }
	    mobj->floorz = mobj->subsector->sector->floorheight;
	    mobj->ceilingz = mobj->subsector->sector->ceilingheight;
	    mobj->thinker.function.acp1 = (actionf_p1)P_MobjThinker;
	    P_AddThinker (&mobj->thinker);
	    break;
			
	  default:
	    I_Error ("Unknown tclass %i in savegame",tclass);
	}
	
    }

}


//
// P_ArchiveSpecials
// RDOOM: PrBoom+'s (Boom's thinkers too). The numbers are those of
// vanilla's saves first: version 3 saves read as they were.
//
enum
{
    tc_ceiling,
    tc_door,
    tc_floor,
    tc_plat,
    tc_flash,
    tc_strobe,
    tc_glow,
    tc_endspecials,
    // RDOOM: version 4's
    tc_elevator,	// Boom
    tc_scroll,
    tc_pusher,
    tc_friction,
    tc_flicker,		// fire flicker (vanilla never saved them)
} specials_e;

// A structure into the save, its sector pointer as a number
#define SAVE_THINKER(tc, type, src)				\
    (*save_p++ = (tc), PADSAVEP(), memcpy (save_p, (src), sizeof(type)), \
     save_p += sizeof(type), (type *)(save_p - sizeof(type)))

void P_ArchiveSpecials (void)
{
    thinker_t*		th;

    // save off the current thinkers
    for (th = thinkercap.next ; th != &thinkercap ; th=th->next)
    {
	if (th->function.acv == (actionf_v)NULL)
	{
	    // in stasis: a stopped ceiling or plat on its active list
	    platlist_t*		pl;
	    ceilinglist_t*	cl;

	    for (pl = activeplats; pl; pl = pl->next)
		if (pl->plat == (plat_t *)th)
		    goto plat;
	    for (cl = activeceilings; cl; cl = cl->next)
		if (cl->ceiling == (ceiling_t *)th)
		    goto ceiling;
	    continue;
	}

	if (th->function.acp1 == (actionf_p1)T_MoveCeiling)
	{
	    ceiling_t*	ceiling;
	  ceiling:
	    ceiling = SAVE_THINKER (tc_ceiling, ceiling_t, th);
	    ceiling->sector = (sector_t *)(ceiling->sector - sectors);
	    ceiling->list = NULL;
	    continue;
	}

	if (th->function.acp1 == (actionf_p1)T_VerticalDoor)
	{
	    vldoor_t*	door = SAVE_THINKER (tc_door, vldoor_t, th);

	    door->sector = (sector_t *)(door->sector - sectors);
	    door->line = (line_t *)(door->line ? door->line - lines : -1);
	    continue;
	}

	if (th->function.acp1 == (actionf_p1)T_MoveFloor)
	{
	    floormove_t* floor = SAVE_THINKER (tc_floor, floormove_t, th);

	    floor->sector = (sector_t *)(floor->sector - sectors);
	    continue;
	}

	if (th->function.acp1 == (actionf_p1)T_PlatRaise)
	{
	    plat_t*	plat;
	  plat:
	    plat = SAVE_THINKER (tc_plat, plat_t, th);
	    plat->sector = (sector_t *)(plat->sector - sectors);
	    plat->list = NULL;
	    continue;
	}

	if (th->function.acp1 == (actionf_p1)T_LightFlash)
	{
	    lightflash_t* flash = SAVE_THINKER (tc_flash, lightflash_t, th);

	    flash->sector = (sector_t *)(flash->sector - sectors);
	    continue;
	}

	if (th->function.acp1 == (actionf_p1)T_StrobeFlash)
	{
	    strobe_t*	strobe = SAVE_THINKER (tc_strobe, strobe_t, th);

	    strobe->sector = (sector_t *)(strobe->sector - sectors);
	    continue;
	}

	if (th->function.acp1 == (actionf_p1)T_Glow)
	{
	    glow_t*	glow = SAVE_THINKER (tc_glow, glow_t, th);

	    glow->sector = (sector_t *)(glow->sector - sectors);
	    continue;
	}

	if (th->function.acp1 == (actionf_p1)T_FireFlicker)
	{
	    fireflicker_t* flick = SAVE_THINKER (tc_flicker, fireflicker_t, th);

	    flick->sector = (sector_t *)(flick->sector - sectors);
	    continue;
	}

	if (th->function.acp1 == (actionf_p1)T_MoveElevator)
	{
	    elevator_t*	elevator = SAVE_THINKER (tc_elevator, elevator_t, th);

	    elevator->sector = (sector_t *)(elevator->sector - sectors);
	    continue;
	}

	if (th->function.acp1 == (actionf_p1)T_Scroll)
	{
	    SAVE_THINKER (tc_scroll, scroll_t, th);
	    continue;
	}

	if (th->function.acp1 == (actionf_p1)T_Pusher)
	{
	    pusher_t*	pusher = SAVE_THINKER (tc_pusher, pusher_t, th);

	    pusher->source = NULL;	// found again from its sector
	    continue;
	}

	if (th->function.acp1 == (actionf_p1)T_Friction)
	{
	    SAVE_THINKER (tc_friction, friction_t, th);
	    continue;
	}
    }

    // add a terminating marker
    *save_p++ = tc_endspecials;
}


// A structure from the save (size: what that save's version wrote)
static void* P_LoadThinker (size_t size, size_t full)
{
    void*	p;

    PADSAVEP();
    p = Z_Malloc (full, PU_LEVEL, NULL);
    memset (p, 0, full);
    P_SaveNeed (size);
    memcpy (p, save_p, size);
    save_p += size;
    return p;
}

#define LOAD_THINKER(type)	((type *)P_LoadThinker (sizeof(type), sizeof(type)))
#define LOAD_SECTOR(p)		(p = &sectors[P_SaveIndex ((intptr_t)(p), numsectors)])

//
// P_UnArchiveSpecials
//
void P_UnArchiveSpecials (void)
{
    byte		tclass;

    // read in saved thinkers
    while (1)
    {
	P_SaveNeed (1);
	tclass = *save_p++;
	switch (tclass)
	{
	  case tc_endspecials:
	    return;	// end of list

	  case tc_ceiling:
	  {
	    ceiling_t*	ceiling = P_LoadThinker (SAVESIZE (ceiling_t, oldspeed),
						 sizeof(ceiling_t));

	    LOAD_SECTOR (ceiling->sector);
	    ceiling->sector->ceilingdata = ceiling;
	    if (ceiling->thinker.function.acp1)
		ceiling->thinker.function.acp1 = (actionf_p1)T_MoveCeiling;
	    P_AddThinker (&ceiling->thinker);
	    P_AddActiveCeiling (ceiling);
	    break;
	  }

	  case tc_door:
	  {
	    vldoor_t*	door = P_LoadThinker (SAVESIZE (vldoor_t, line),
					      sizeof(vldoor_t));

	    LOAD_SECTOR (door->sector);
	    if (savegame_version < 4)
		door->line = NULL;
	    else
	    {
		intptr_t l = (intptr_t)door->line;

		door->line = l >= 0 && l < numlines ? &lines[l] : NULL;
	    }
	    door->sector->ceilingdata = door;
	    door->thinker.function.acp1 = (actionf_p1)T_VerticalDoor;
	    P_AddThinker (&door->thinker);
	    break;
	  }

	  case tc_floor:
	  {
	    floormove_t* floor = P_LoadThinker (SAVESIZE (floormove_t, oldspecial),
						sizeof(floormove_t));

	    LOAD_SECTOR (floor->sector);
	    floor->sector->floordata = floor;
	    floor->thinker.function.acp1 = (actionf_p1)T_MoveFloor;
	    P_AddThinker (&floor->thinker);
	    break;
	  }

	  case tc_plat:
	  {
	    plat_t*	plat = P_LoadThinker (SAVESIZE (plat_t, list),
					      sizeof(plat_t));

	    LOAD_SECTOR (plat->sector);
	    plat->sector->floordata = plat;
	    if (plat->thinker.function.acp1)
		plat->thinker.function.acp1 = (actionf_p1)T_PlatRaise;
	    P_AddThinker (&plat->thinker);
	    P_AddActivePlat (plat);
	    break;
	  }

	  case tc_flash:
	  {
	    lightflash_t* flash = LOAD_THINKER (lightflash_t);

	    LOAD_SECTOR (flash->sector);
	    flash->thinker.function.acp1 = (actionf_p1)T_LightFlash;
	    P_AddThinker (&flash->thinker);
	    break;
	  }

	  case tc_strobe:
	  {
	    strobe_t*	strobe = LOAD_THINKER (strobe_t);

	    LOAD_SECTOR (strobe->sector);
	    strobe->thinker.function.acp1 = (actionf_p1)T_StrobeFlash;
	    P_AddThinker (&strobe->thinker);
	    break;
	  }

	  case tc_glow:
	  {
	    glow_t*	glow = LOAD_THINKER (glow_t);

	    LOAD_SECTOR (glow->sector);
	    glow->thinker.function.acp1 = (actionf_p1)T_Glow;
	    P_AddThinker (&glow->thinker);
	    break;
	  }

	  case tc_flicker:
	  {
	    fireflicker_t* flick = LOAD_THINKER (fireflicker_t);

	    LOAD_SECTOR (flick->sector);
	    flick->thinker.function.acp1 = (actionf_p1)T_FireFlicker;
	    P_AddThinker (&flick->thinker);
	    break;
	  }

	  case tc_elevator:
	  {
	    elevator_t*	elevator = LOAD_THINKER (elevator_t);

	    LOAD_SECTOR (elevator->sector);
	    elevator->sector->floordata = elevator;
	    elevator->sector->ceilingdata = elevator;
	    elevator->thinker.function.acp1 = (actionf_p1)T_MoveElevator;
	    P_AddThinker (&elevator->thinker);
	    break;
	  }

	  case tc_scroll:
	  {
	    scroll_t*	scroll = LOAD_THINKER (scroll_t);

	    scroll->thinker.function.acp1 = (actionf_p1)T_Scroll;
	    P_AddThinker (&scroll->thinker);
	    break;
	  }

	  case tc_pusher:
	  {
	    pusher_t*	pusher = LOAD_THINKER (pusher_t);

	    pusher->thinker.function.acp1 = (actionf_p1)T_Pusher;
	    pusher->source = P_GetPushThing (pusher->affectee);
	    P_AddThinker (&pusher->thinker);
	    break;
	  }

	  case tc_friction:
	  {
	    friction_t*	friction = LOAD_THINKER (friction_t);

	    friction->thinker.function.acp1 = (actionf_p1)T_Friction;
	    P_AddThinker (&friction->thinker);
	    break;
	  }

	  default:
	    I_Error ("P_UnarchiveSpecials:Unknown tclass %i "
		     "in savegame",tclass);
	}
    }
}

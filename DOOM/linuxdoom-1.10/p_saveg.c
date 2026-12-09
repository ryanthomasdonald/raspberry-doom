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
#include "r_state.h"

byte*		save_p;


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

    n = 0;
    for (th = thinkercap.next ; th != &thinkercap ; th = th->next)
	n++;

    return MAXPLAYERS * (SAVEALIGN - 1 + sizeof(player_t))	// players
	+ (size_t)numsectors * 7 * sizeof(short)		// world
	+ (size_t)numlines * 13 * sizeof(short)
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
		    = &states[P_SaveIndex ((intptr_t)players[i].psprites[j].state, NUMSTATES)];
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
	sec->specialdata = 0;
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
	    ptrindex[m++] = (P_PtrIndex) { saved[4*(i+1)+2], i };
	if (i > 0)
	    ptrindex[m++] = (P_PtrIndex) { saved[4*(i-1)+3], i };
    }
    numptrindex = m;
    qsort (ptrindex, numptrindex, sizeof(*ptrindex), P_ComparePtr);

    for (i = 0; i < n; i++)
	for (k = 0; k < 2; k++)
	{
	    intptr_t	v = saved[4*i+k];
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
		else
		    loaded[i]->tracer = loaded[j];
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
    intptr_t*	saved = NULL;	// per thing: target, tracer, prev, next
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
	    P_SaveNeed (sizeof(*mobj));
	memcpy (mobj, save_p, sizeof(*mobj));
	    save_p += sizeof(*mobj);
	    mobj->state = &states[P_SaveIndex ((intptr_t)mobj->state, NUMSTATES)];
	    // RDOOM: target and tracer are linked once all are read
	    if (nloaded == maxloaded)
	    {
		maxloaded = maxloaded ? maxloaded * 2 : 256;
		loaded = realloc (loaded, maxloaded * sizeof(*loaded));
		saved = realloc (saved, maxloaded * 4 * sizeof(*saved));
		if (!loaded || !saved)
		    I_Error ("P_UnArchiveThinkers: out of memory");
	    }
	    loaded[nloaded] = mobj;
	    saved[4*nloaded] = (intptr_t) mobj->target;
	    saved[4*nloaded+1] = (intptr_t) mobj->tracer;
	    saved[4*nloaded+2] = (intptr_t) mobj->thinker.prev;
	    saved[4*nloaded+3] = (intptr_t) mobj->thinker.next;
	    nloaded++;
	    mobj->target = NULL;
	    mobj->tracer = NULL;
	    if (mobj->player)
	    {
		mobj->player = &players[P_SaveIndex ((intptr_t)mobj->player-1, MAXPLAYERS)];
		mobj->player->mo = mobj;
	    }
	    P_SetThingPosition (mobj);
	    mobj->info = &mobjinfo[P_SaveIndex (mobj->type, NUMMOBJTYPES)];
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
    tc_endspecials

} specials_e;	



//
// Things to handle:
//
// T_MoveCeiling, (ceiling_t: sector_t * swizzle), - active list
// T_VerticalDoor, (vldoor_t: sector_t * swizzle),
// T_MoveFloor, (floormove_t: sector_t * swizzle),
// T_LightFlash, (lightflash_t: sector_t * swizzle),
// T_StrobeFlash, (strobe_t: sector_t *),
// T_Glow, (glow_t: sector_t *),
// T_PlatRaise, (plat_t: sector_t *), - active list
//
void P_ArchiveSpecials (void)
{
    thinker_t*		th;
    ceiling_t*		ceiling;
    vldoor_t*		door;
    floormove_t*	floor;
    plat_t*		plat;
    lightflash_t*	flash;
    strobe_t*		strobe;
    glow_t*		glow;
    int			i;
	
    // save off the current thinkers
    for (th = thinkercap.next ; th != &thinkercap ; th=th->next)
    {
	if (th->function.acv == (actionf_v)NULL)
	{
	    for (i = 0; i < maxceilings;i++)
		if (activeceilings[i] == (ceiling_t *)th)
		    break;
	    
	    if (i<maxceilings)
	    {
		*save_p++ = tc_ceiling;
		PADSAVEP();
		ceiling = (ceiling_t *)save_p;
		memcpy (ceiling, th, sizeof(*ceiling));
		save_p += sizeof(*ceiling);
		ceiling->sector = (sector_t *)(ceiling->sector - sectors);
	    }
	    continue;
	}
			
	if (th->function.acp1 == (actionf_p1)T_MoveCeiling)
	{
	    *save_p++ = tc_ceiling;
	    PADSAVEP();
	    ceiling = (ceiling_t *)save_p;
	    memcpy (ceiling, th, sizeof(*ceiling));
	    save_p += sizeof(*ceiling);
	    ceiling->sector = (sector_t *)(ceiling->sector - sectors);
	    continue;
	}
			
	if (th->function.acp1 == (actionf_p1)T_VerticalDoor)
	{
	    *save_p++ = tc_door;
	    PADSAVEP();
	    door = (vldoor_t *)save_p;
	    memcpy (door, th, sizeof(*door));
	    save_p += sizeof(*door);
	    door->sector = (sector_t *)(door->sector - sectors);
	    continue;
	}
			
	if (th->function.acp1 == (actionf_p1)T_MoveFloor)
	{
	    *save_p++ = tc_floor;
	    PADSAVEP();
	    floor = (floormove_t *)save_p;
	    memcpy (floor, th, sizeof(*floor));
	    save_p += sizeof(*floor);
	    floor->sector = (sector_t *)(floor->sector - sectors);
	    continue;
	}
			
	if (th->function.acp1 == (actionf_p1)T_PlatRaise)
	{
	    *save_p++ = tc_plat;
	    PADSAVEP();
	    plat = (plat_t *)save_p;
	    memcpy (plat, th, sizeof(*plat));
	    save_p += sizeof(*plat);
	    plat->sector = (sector_t *)(plat->sector - sectors);
	    continue;
	}
			
	if (th->function.acp1 == (actionf_p1)T_LightFlash)
	{
	    *save_p++ = tc_flash;
	    PADSAVEP();
	    flash = (lightflash_t *)save_p;
	    memcpy (flash, th, sizeof(*flash));
	    save_p += sizeof(*flash);
	    flash->sector = (sector_t *)(flash->sector - sectors);
	    continue;
	}
			
	if (th->function.acp1 == (actionf_p1)T_StrobeFlash)
	{
	    *save_p++ = tc_strobe;
	    PADSAVEP();
	    strobe = (strobe_t *)save_p;
	    memcpy (strobe, th, sizeof(*strobe));
	    save_p += sizeof(*strobe);
	    strobe->sector = (sector_t *)(strobe->sector - sectors);
	    continue;
	}
			
	if (th->function.acp1 == (actionf_p1)T_Glow)
	{
	    *save_p++ = tc_glow;
	    PADSAVEP();
	    glow = (glow_t *)save_p;
	    memcpy (glow, th, sizeof(*glow));
	    save_p += sizeof(*glow);
	    glow->sector = (sector_t *)(glow->sector - sectors);
	    continue;
	}
    }
	
    // add a terminating marker
    *save_p++ = tc_endspecials;	

}


//
// P_UnArchiveSpecials
//
void P_UnArchiveSpecials (void)
{
    byte		tclass;
    ceiling_t*		ceiling;
    vldoor_t*		door;
    floormove_t*	floor;
    plat_t*		plat;
    lightflash_t*	flash;
    strobe_t*		strobe;
    glow_t*		glow;
	
	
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
	    PADSAVEP();
	    ceiling = Z_Malloc (sizeof(*ceiling), PU_LEVEL, NULL);
	    P_SaveNeed (sizeof(*ceiling));
	memcpy (ceiling, save_p, sizeof(*ceiling));
	    save_p += sizeof(*ceiling);
	    ceiling->sector = &sectors[P_SaveIndex ((intptr_t)ceiling->sector, numsectors)];
	    ceiling->sector->specialdata = ceiling;

	    if (ceiling->thinker.function.acp1)
		ceiling->thinker.function.acp1 = (actionf_p1)T_MoveCeiling;

	    P_AddThinker (&ceiling->thinker);
	    P_AddActiveCeiling(ceiling);
	    break;
				
	  case tc_door:
	    PADSAVEP();
	    door = Z_Malloc (sizeof(*door), PU_LEVEL, NULL);
	    P_SaveNeed (sizeof(*door));
	memcpy (door, save_p, sizeof(*door));
	    save_p += sizeof(*door);
	    door->sector = &sectors[P_SaveIndex ((intptr_t)door->sector, numsectors)];
	    door->sector->specialdata = door;
	    door->thinker.function.acp1 = (actionf_p1)T_VerticalDoor;
	    P_AddThinker (&door->thinker);
	    break;
				
	  case tc_floor:
	    PADSAVEP();
	    floor = Z_Malloc (sizeof(*floor), PU_LEVEL, NULL);
	    P_SaveNeed (sizeof(*floor));
	memcpy (floor, save_p, sizeof(*floor));
	    save_p += sizeof(*floor);
	    floor->sector = &sectors[P_SaveIndex ((intptr_t)floor->sector, numsectors)];
	    floor->sector->specialdata = floor;
	    floor->thinker.function.acp1 = (actionf_p1)T_MoveFloor;
	    P_AddThinker (&floor->thinker);
	    break;
				
	  case tc_plat:
	    PADSAVEP();
	    plat = Z_Malloc (sizeof(*plat), PU_LEVEL, NULL);
	    P_SaveNeed (sizeof(*plat));
	memcpy (plat, save_p, sizeof(*plat));
	    save_p += sizeof(*plat);
	    plat->sector = &sectors[P_SaveIndex ((intptr_t)plat->sector, numsectors)];
	    plat->sector->specialdata = plat;

	    if (plat->thinker.function.acp1)
		plat->thinker.function.acp1 = (actionf_p1)T_PlatRaise;

	    P_AddThinker (&plat->thinker);
	    P_AddActivePlat(plat);
	    break;
				
	  case tc_flash:
	    PADSAVEP();
	    flash = Z_Malloc (sizeof(*flash), PU_LEVEL, NULL);
	    P_SaveNeed (sizeof(*flash));
	memcpy (flash, save_p, sizeof(*flash));
	    save_p += sizeof(*flash);
	    flash->sector = &sectors[P_SaveIndex ((intptr_t)flash->sector, numsectors)];
	    flash->thinker.function.acp1 = (actionf_p1)T_LightFlash;
	    P_AddThinker (&flash->thinker);
	    break;
				
	  case tc_strobe:
	    PADSAVEP();
	    strobe = Z_Malloc (sizeof(*strobe), PU_LEVEL, NULL);
	    P_SaveNeed (sizeof(*strobe));
	memcpy (strobe, save_p, sizeof(*strobe));
	    save_p += sizeof(*strobe);
	    strobe->sector = &sectors[P_SaveIndex ((intptr_t)strobe->sector, numsectors)];
	    strobe->thinker.function.acp1 = (actionf_p1)T_StrobeFlash;
	    P_AddThinker (&strobe->thinker);
	    break;
				
	  case tc_glow:
	    PADSAVEP();
	    glow = Z_Malloc (sizeof(*glow), PU_LEVEL, NULL);
	    P_SaveNeed (sizeof(*glow));
	memcpy (glow, save_p, sizeof(*glow));
	    save_p += sizeof(*glow);
	    glow->sector = &sectors[P_SaveIndex ((intptr_t)glow->sector, numsectors)];
	    glow->thinker.function.acp1 = (actionf_p1)T_Glow;
	    P_AddThinker (&glow->thinker);
	    break;
				
	  default:
	    I_Error ("P_UnarchiveSpecials:Unknown tclass %i "
		     "in savegame",tclass);
	}
	
    }

}


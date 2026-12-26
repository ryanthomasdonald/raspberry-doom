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
//	Thinker, Ticker.
//
//-----------------------------------------------------------------------------

static const char
rcsid[] = "$Id: p_tick.c,v 1.4 1997/02/03 16:47:55 b1 Exp $";

#include "z_zone.h"
#include "p_local.h"
#include "r_interp.h"

#include "doomstat.h"


int	leveltime;

//
// THINKERS
// All thinkers should be allocated by Z_Malloc
// so they can be operated on uniformly.
// The actual structures will vary in size,
// but the first element must be thinker_t.
//



// Both the head and tail of the thinker list.
thinker_t	thinkercap;


//
// P_InitThinkers
//
void P_InitThinkers (void)
{
    thinkercap.prev = thinkercap.next  = &thinkercap;
}




//
// P_AddThinker
// Adds a new thinker at the end of the list.
//
void P_AddThinker (thinker_t* thinker)
{
    thinkercap.prev->next = thinker;
    thinker->next = &thinkercap;
    thinker->prev = thinkercap.prev;
    thinkercap.prev = thinker;
}



//
// P_RemoveThinker
// Deallocation is lazy -- it will not actually be freed
// until its thinking turn comes up.
//
void P_RemoveThinker (thinker_t* thinker)
{
  // FIXME: NOP.
  thinker->function.acv = (actionf_v)(-1);
}



//
// P_AllocateThinker
// Allocates memory and adds a new thinker at the end of the list.
//
void P_AllocateThinker (thinker_t*	thinker)
{
}



//
// P_RunThinkers
//
void P_RunThinkers (void)
{
    thinker_t*	currentthinker;

    currentthinker = thinkercap.next;
    while (currentthinker != &thinkercap)
    {
	if ( currentthinker->function.acv == (actionf_v)(-1) )
	{
	    // time to remove it
	    currentthinker->next->prev = currentthinker->prev;
	    currentthinker->prev->next = currentthinker->next;
	    Z_Free (currentthinker);
	}
	else
	{
	    if (currentthinker->function.acp1)
		currentthinker->function.acp1 (currentthinker);
	}
	currentthinker = currentthinker->next;
    }
}




//
// RDOOM: RDOOM_STATEHASH=1 (2: every tic) prints a checksum of the world (every thing's
// position, health, type and animation; every sector's heights, light
// and special; the random number index: under Boom rules a count of
// calls, as the matching dsda-doom hook prints) once a second of game time, so
// two builds can be checked to play a demo identically (tests only).
//
#include <stdio.h>
#include <stdlib.h>
#include "m_random.h"
extern int rndindex, prndindex;
static void P_StateHash (void)
{
    static int	on = -1;
    thinker_t*	th;
    unsigned long long h = 1469598103934665603ULL;
    int		i, n = 0;

    if (on < 0)
    {
	char*	e = getenv ("RDOOM_STATEHASH");
	on = !e ? 0 : atoi (e) == 2 ? 2 : 1;	// 2: every tic
    }
    {
	static int from = -2, to;
	if (from == -2)
	{
	    char* e = getenv ("RDOOM_STATEDUMP");
	    from = -1;
	    if (e) sscanf (e, "%d,%d", &from, &to);
	}
	if (from >= 0 && leveltime >= from && leveltime <= to)
	{
	    printf ("DUMP tic %d rnd %d\n", leveltime, prndindex);
	    for (th = thinkercap.next ; th != &thinkercap ; th = th->next)
		if (th->function.acp1 == (actionf_p1)P_MobjThinker)
		{
		    mobj_t* m = (mobj_t *)th;
		    printf ("DUMP mo type %d at %d %d %d hp %d tics %d st %d mom %d %d\n",
			    m->type, m->x, m->y, m->z, m->health, m->tics,
			    (int)(m->state - states), m->momx, m->momy);
		}
	    for (i = 0 ; i < numsectors ; i++)
		printf ("DUMP sec %d f %d c %d l %d s %d\n", i, sectors[i].floorheight,
			sectors[i].ceilingheight, sectors[i].lightlevel, sectors[i].special);
	}
    }
    if (!on || (on == 1 && leveltime % 35))
	return;
#define MIX(v)	(h = (h ^ (unsigned long long)(unsigned)(v)) * 1099511628211ULL)
    for (th = thinkercap.next ; th != &thinkercap ; th = th->next)
	if (th->function.acp1 == (actionf_p1)P_MobjThinker)
	{
	    mobj_t* m = (mobj_t *)th;
	    MIX (m->x); MIX (m->y); MIX (m->z); MIX (m->health);
	    MIX (m->type); MIX (m->tics); MIX (m->momx); MIX (m->momy);
	    n++;
	}
    for (i = 0 ; i < numsectors ; i++)
    {
	MIX (sectors[i].floorheight); MIX (sectors[i].ceilingheight);
	MIX (sectors[i].lightlevel); MIX (sectors[i].special);
    }
    MIX (prndindex);
    printf ("STATEHASH map %d.%d tic %d things %d hash %016llx\n",
	    gameepisode, gamemap, leveltime, n, h);
}

//
// P_Ticker
//

void P_Ticker (void)
{
    int		i;
    
    r_mouseapplied = 0;	// RDOOM: set again if the player turns (p_user.c)

    // run the tic
    if (paused)
	return;
		
    // pause if in menu and at least one tic has been run
    if ( !netgame
	 && menuactive
	 && !demoplayback
	 && players[consoleplayer].viewz != 1)
    {
	return;
    }

    // RDOOM: remember where everything is before this tic moves it
    R_InterpSnapshot ();
		
    for (i=0 ; i<MAXPLAYERS ; i++)
	if (playeringame[i])
	    P_PlayerThink (&players[i]);
			
    P_RunThinkers ();
    P_UpdateSpecials ();
    P_MusInfoTicker ();		// RDOOM: MUSINFO
    P_RejectTicker ();		// RDOOM: a built REJECT table goes into use
    P_RespawnSpecials ();

    // for par times
    leveltime++;	
    P_StateHash ();	// RDOOM: tests
}

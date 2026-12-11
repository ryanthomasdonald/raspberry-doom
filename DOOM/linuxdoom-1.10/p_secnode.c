// Emacs style mode select   -*- C++ -*-
//-----------------------------------------------------------------------------
//
// Copyright (C) 1999 by id Software, Chi Hoang, Lee Killough, Jim Flynn,
//  Rand Phares, Ty Halderman
// Copyright (C) 1999-2000 by Jess Haas, Nicolas Kalkhof, Colin Phipps,
//  Florian Schulze
// Copyright 2005, 2006 by Florian Schulze, Colin Phipps, Neil Stevens,
//  Andrey Budko
//
// This program is free software; you can redistribute it and/or
// modify it under the terms of the GNU General Public License
// as published by the Free Software Foundation; either version 2
// of the License, or (at your option) any later version.
//
// DESCRIPTION:
//  RDOOM: Boom's sector nodes (from PrBoom+'s p_map.c, phares 3/14/98):
//  which sectors each thing touches, and which things touch each
//  sector. Conveyors (Boom line types 252/253), wind and currents
//  (224/225) and friction (223) act on every thing touching their
//  sector, not only on those whose centre is in it. Kept only under
//  Boom rules (see p_boom.h): vanilla never needs them.
//
//-----------------------------------------------------------------------------

#include "doomdef.h"
#include "doomstat.h"
#include "z_zone.h"
#include "m_bbox.h"
#include "p_local.h"
#include "p_boom.h"
#include "r_state.h"

extern fixed_t	tmbbox[4];	// p_map.c

msecnode_t*	sector_list;		// the list being built
static msecnode_t* headsecnode;		// free nodes

void P_InitSecnodes (void)		// at each level start
{
    headsecnode = NULL;			// (their memory is PU_LEVEL)
    sector_list = NULL;
}

static msecnode_t* P_GetSecnode (void)
{
    msecnode_t*	node;

    if (headsecnode)
    {
	node = headsecnode;
	headsecnode = headsecnode->m_snext;
    }
    else
	node = Z_Malloc (sizeof(*node), PU_LEVEL, NULL);
    return node;
}

static void P_PutSecnode (msecnode_t* node)
{
    node->m_snext = headsecnode;
    headsecnode = node;
}

// Searches the current list to see if this sector is already there. If
// not, it adds a sector node at the head of the list of sectors this
// object appears in. This is called when creating a list of nodes that
// will get linked in later. Returns a pointer to the new node.
static msecnode_t* P_AddSecnode (sector_t* s, mobj_t* thing,
				 msecnode_t* nextnode)
{
    msecnode_t*	node;

    for (node = nextnode; node; node = node->m_tnext)
	if (node->m_sector == s)	// already have a node for it?
	{
	    node->m_thing = thing;	// yes: setting m_thing says keep it
	    return nextnode;
	}

    // add one at the head of the list
    node = P_GetSecnode ();
    node->visited = 0;
    node->m_sector = s;
    node->m_thing = thing;
    node->m_tprev = NULL;
    node->m_tnext = nextnode;
    if (nextnode)
	nextnode->m_tprev = node;

    // and at the head of the sector's thread
    node->m_sprev = NULL;
    node->m_snext = s->touching_thinglist;
    if (s->touching_thinglist)
	node->m_snext->m_sprev = node;
    s->touching_thinglist = node;
    return node;
}

// Deletes a sector node from the list of sectors this object appears in;
// returns the next node on the thing's thread, or NULL.
static msecnode_t* P_DelSecnode (msecnode_t* node)
{
    msecnode_t*	tp;
    msecnode_t*	tn;
    msecnode_t*	sp;
    msecnode_t*	sn;

    if (!node)
	return NULL;
    tp = node->m_tprev;
    tn = node->m_tnext;
    if (tp)
	tp->m_tnext = tn;
    if (tn)
	tn->m_tprev = tp;

    sp = node->m_sprev;
    sn = node->m_snext;
    if (sp)
	sp->m_snext = sn;
    else
	node->m_sector->touching_thinglist = sn;
    if (sn)
	sn->m_sprev = sp;

    P_PutSecnode (node);
    return tn;
}

void P_DelSeclist (msecnode_t* node)
{
    while (node)
	node = P_DelSecnode (node);
}

// The sectors the lines crossing the thing's box separate
static fixed_t	sn_bbox[4];
static mobj_t*	sn_thing;

static boolean PIT_GetSectors (line_t* ld)
{
    if (sn_bbox[BOXRIGHT] <= ld->bbox[BOXLEFT]
	|| sn_bbox[BOXLEFT] >= ld->bbox[BOXRIGHT]
	|| sn_bbox[BOXTOP] <= ld->bbox[BOXBOTTOM]
	|| sn_bbox[BOXBOTTOM] >= ld->bbox[BOXTOP])
	return true;
    if (P_BoxOnLineSide (sn_bbox, ld) != -1)
	return true;

    // this line crosses through the object
    sector_list = P_AddSecnode (ld->frontsector, sn_thing, sector_list);
    if (ld->backsector && ld->backsector != ld->frontsector)
	sector_list = P_AddSecnode (ld->backsector, sn_thing, sector_list);
    return true;
}

// Alters (or creates) sector_list, the sectors the thing at (x, y)
// touches
void P_CreateSecNodeList (mobj_t* thing, fixed_t x, fixed_t y)
{
    int		xl, xh, yl, yh, bx, by;
    msecnode_t*	node;

    // First, clear out the existing m_thing fields. As each node is
    // added or verified as needed, m_thing will be set properly. When
    // finished, delete all nodes where m_thing is still NULL. These
    // represent the sectors the thing has vacated.
    for (node = sector_list; node; node = node->m_tnext)
	node->m_thing = NULL;

    sn_thing = thing;
    sn_bbox[BOXTOP] = y + thing->radius;
    sn_bbox[BOXBOTTOM] = y - thing->radius;
    sn_bbox[BOXRIGHT] = x + thing->radius;
    sn_bbox[BOXLEFT] = x - thing->radius;

    validcount++;	// so each line is looked at once

    xl = (sn_bbox[BOXLEFT] - bmaporgx) >> MAPBLOCKSHIFT;
    xh = (sn_bbox[BOXRIGHT] - bmaporgx) >> MAPBLOCKSHIFT;
    yl = (sn_bbox[BOXBOTTOM] - bmaporgy) >> MAPBLOCKSHIFT;
    yh = (sn_bbox[BOXTOP] - bmaporgy) >> MAPBLOCKSHIFT;

    for (bx = xl; bx <= xh; bx++)
	for (by = yl; by <= yh; by++)
	    P_BlockLinesIterator (bx, by, PIT_GetSectors);

    // the sector of the (x, y) point too
    sector_list = P_AddSecnode (thing->subsector->sector, thing, sector_list);

    // Boom (and PrBoom+ for its demos) did this with the move globals,
    // and left them set to this thing: later checks in the same tic see
    // that (cph: "the strife we get into for using global variables")
    {
	extern mobj_t*	tmthing;
	extern fixed_t	tmx, tmy;
	int		i;

	tmthing = thing;
	tmx = x;
	tmy = y;
	for (i = 0; i < 4; i++)
	    tmbbox[i] = sn_bbox[i];
    }

    // delete the nodes no longer used (m_thing still NULL)
    node = sector_list;
    while (node)
    {
	if (node->m_thing == NULL)
	{
	    if (node == sector_list)
		sector_list = node->m_tnext;
	    node = P_DelSecnode (node);
	}
	else
	    node = node->m_tnext;
    }
}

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
//	Do all the WAD I/O, get map description,
//	set up initial state and misc. LUTs.
//
//-----------------------------------------------------------------------------

static const char
rcsid[] = "$Id: p_setup.c,v 1.5 1997/02/03 22:45:12 b1 Exp $";


#include <math.h>
#include <stdlib.h>
#include <string.h>
#include "m_inflate.h"

#include "z_zone.h"

#include "m_swap.h"
#include "m_bbox.h"

#include "g_game.h"

#include "i_system.h"
#include "w_wad.h"

#include "doomdef.h"
#include "p_local.h"
#include "r_interp.h"

#include "s_sound.h"

#include "doomstat.h"


void	P_SpawnMapThing (mapthing_t*	mthing);


//
// MAP related Lookup tables.
// Store VERTEXES, LINEDEFS, SIDEDEFS, etc.
//
int		numvertexes;
vertex_t*	vertexes;

int		numsegs;
seg_t*		segs;

int		numsectors;
sector_t*	sectors;

int		numsubsectors;
subsector_t*	subsectors;

int		numnodes;
node_t*		nodes;

int		numlines;
line_t*		lines;

int		numsides;
side_t*		sides;


// BLOCKMAP
// Created from axis aligned bounding box
// of the map, a rectangular array of
// blocks of size ...
// Used to speed up collision detection
// by spatial subdivision in 2D.
//
// Blockmap size.
int		bmapwidth;
int		bmapheight;	// size in mapblocks
int*		blockmap;	// RDOOM: int (was short): see P_LoadBlockMap
// offsets in blockmap are from here
int*		blockmaplump;		
// origin of block map
fixed_t		bmaporgx;
fixed_t		bmaporgy;
// for thing chains
mobj_t**	blocklinks;		


// REJECT
// For fast sight rejection.
// Speeds up enemy AI by skipping detailed
//  LineOf Sight calculation.
// Without special effect, this could be
//  used as a PVS lookup as well.
//
byte*		rejectmatrix;


// Maintain single and multi player starting spots.
#define MAX_DEATHMATCH_STARTS	10

mapthing_t	deathmatchstarts[MAX_DEATHMATCH_STARTS];
mapthing_t*	deathmatch_p;
mapthing_t	playerstarts[MAXPLAYERS];





//
// P_LoadVertexes
//
void P_LoadVertexes (int lump)
{
    byte*		data;
    int			i;
    mapvertex_t*	ml;
    vertex_t*		li;

    // Determine number of lumps:
    //  total lump length / vertex record length.
    numvertexes = W_LumpLength (lump) / sizeof(mapvertex_t);

    // Allocate zone memory for buffer.
    vertexes = Z_Malloc (numvertexes*sizeof(vertex_t),PU_LEVEL,0);	

    // Load data into cache.
    data = W_CacheLumpNum (lump,PU_STATIC);
	
    ml = (mapvertex_t *)data;
    li = vertexes;

    // Copy and convert vertex coordinates,
    // internal representation as fixed.
    for (i=0 ; i<numvertexes ; i++, li++, ml++)
    {
	li->x = SHORT(ml->x)<<FRACBITS;
	li->y = SHORT(ml->y)<<FRACBITS;
    }

    // Free buffer memory.
    Z_Free (data);
}



//
// RDOOM: map indices are read unsigned, so limit-removing maps (more than
// 32767 vertices, sidedefs, segs...) load: vanilla read them as signed
// shorts and crashed past 32767. 0xffff stays "none" for sidedefs. An
// index past its array is an error with the map's name, not a crash.
//
static char	p_mapname[9];	// the map being loaded, for errors
static const char *P_MapName (void) { return p_mapname; }

#define UIDX(x)		((int)(unsigned short)SHORT(x))

static int P_Index (int i, int n, const char *what)
{
    if (i < 0 || i >= n)
	I_Error ("Map %s: bad %s index %d (of %d)", P_MapName (), what, i, n);
    return i;
}

//
// RDOOM: one seg's links, shared by the three node formats. Extended
// nodes (ZDoom's) store no angle or offset: they are computed from the
// vertices (offset < 0 asks for that).
//
static void P_InitSeg (seg_t* li, int v1, int v2, int linedef, int side,
		       angle_t angle, fixed_t offset, int computed)
{
    line_t*	ldef;

    li->v1 = &vertexes[P_Index (v1, numvertexes, "vertex")];
    li->v2 = &vertexes[P_Index (v2, numvertexes, "vertex")];
    ldef = &lines[P_Index (linedef, numlines, "linedef")];
    li->linedef = ldef;
    side = side ? 1 : 0;
    if (computed)
    {
	vertex_t*	from = side ? ldef->v2 : ldef->v1;
	double		dx = (double)li->v1->x - from->x;
	double		dy = (double)li->v1->y - from->y;

	angle = R_PointToAngle2 (li->v1->x, li->v1->y, li->v2->x, li->v2->y);
	offset = (fixed_t)sqrt (dx*dx + dy*dy);
    }
    li->angle = angle;
    li->offset = offset;
    li->sidedef = &sides[P_Index (ldef->sidenum[side], numsides, "sidedef")];
    li->frontsector = li->sidedef->sector;
    // RDOOM: a two-sided flag without a second sidedef is treated as
    // one-sided (vanilla read sides[-1])
    if ((ldef-> flags & ML_TWOSIDED) && ldef->sidenum[side^1] != -1)
	li->backsector = sides[ldef->sidenum[side^1]].sector;
    else
	li->backsector = 0;
}

static void P_CheckSubsectors (void)
{
    int		i;

    // RDOOM: the subsectors must point inside the segs
    for (i = 0; i < numsubsectors; i++)
	if (subsectors[i].numlines < 1
	    || subsectors[i].firstline + subsectors[i].numlines > numsegs)
	    I_Error ("Map %s: subsector %d's segs past the end", P_MapName (), i);
}

//
// P_LoadSegs
//
void P_LoadSegs (int lump)
{
    byte*		data;
    int			i;
    mapseg_t*		ml;
    seg_t*		li;
	
    numsegs = W_LumpLength (lump) / sizeof(mapseg_t);
    segs = Z_Malloc (numsegs*sizeof(seg_t),PU_LEVEL,0);	
    memset (segs, 0, numsegs*sizeof(seg_t));
    data = W_CacheLumpNum (lump,PU_STATIC);
	
    ml = (mapseg_t *)data;
    li = segs;
    for (i=0 ; i<numsegs ; i++, li++, ml++)
	P_InitSeg (li, UIDX(ml->v1), UIDX(ml->v2), UIDX(ml->linedef),
		   SHORT(ml->side), (SHORT(ml->angle))<<16,
		   (SHORT(ml->offset))<<16, 0);
	
    Z_Free (data);
    P_CheckSubsectors ();
}


//
// P_LoadSubsectors
//
void P_LoadSubsectors (int lump)
{
    byte*		data;
    int			i;
    mapsubsector_t*	ms;
    subsector_t*	ss;
	
    numsubsectors = W_LumpLength (lump) / sizeof(mapsubsector_t);
    subsectors = Z_Malloc (numsubsectors*sizeof(subsector_t),PU_LEVEL,0);	
    data = W_CacheLumpNum (lump,PU_STATIC);
	
    ms = (mapsubsector_t *)data;
    memset (subsectors,0, numsubsectors*sizeof(subsector_t));
    ss = subsectors;
    
    for (i=0 ; i<numsubsectors ; i++, ss++, ms++)
    {
	ss->numlines = UIDX(ms->numsegs);
	ss->firstline = UIDX(ms->firstseg);
    }
	
    Z_Free (data);
}



//
// P_LoadSectors
//
void P_LoadSectors (int lump)
{
    byte*		data;
    int			i;
    mapsector_t*	ms;
    sector_t*		ss;
	
    numsectors = W_LumpLength (lump) / sizeof(mapsector_t);
    sectors = Z_Malloc (numsectors*sizeof(sector_t),PU_LEVEL,0);	
    memset (sectors, 0, numsectors*sizeof(sector_t));
    data = W_CacheLumpNum (lump,PU_STATIC);
	
    ms = (mapsector_t *)data;
    ss = sectors;
    for (i=0 ; i<numsectors ; i++, ss++, ms++)
    {
	ss->floorheight = SHORT(ms->floorheight)<<FRACBITS;
	ss->ceilingheight = SHORT(ms->ceilingheight)<<FRACBITS;
	ss->oldfloorheight = ss->floorheight;		// RDOOM
	ss->oldceilingheight = ss->ceilingheight;
	ss->floorpic = R_FlatNumForName(ms->floorpic);
	ss->ceilingpic = R_FlatNumForName(ms->ceilingpic);
	ss->lightlevel = SHORT(ms->lightlevel);
	ss->special = SHORT(ms->special);
	ss->tag = SHORT(ms->tag);
	ss->thinglist = NULL;
	// RDOOM: Boom's fields (PrBoom+'s P_LoadSectors)
	ss->iSectorID = i;
	ss->heightsec = -1;		// sector used to get floor and ceiling height
	ss->floorlightsec = -1;		// sector used to get floor lighting
	ss->ceilinglightsec = -1;	// sector used to get ceiling lighting
	ss->bottommap = ss->midmap = ss->topmap = 0;	// dynamic colormaps
	ss->friction = ORIG_FRICTION;
	ss->movefactor = ORIG_FRICTION_FACTOR;
	ss->prevsec = ss->nextsec = -1;
    }
	
    Z_Free (data);
}


//
// RDOOM: a vanilla node child (16 bits, 0x8000 = subsector) in the
// engine's 32-bit form, checked.
//
static int P_NodeChild (int c)
{
    if (c == 0xffff)
	return -1;
    if (c & ML_NF_SUBSECTOR)
	return P_Index (c & ~ML_NF_SUBSECTOR, numsubsectors, "subsector")
	    | NF_SUBSECTOR;
    return P_Index (c, numnodes, "node");
}

static int P_NodeChild32 (unsigned c)
{
    if (c & 0x80000000u)
	return P_Index (c & 0x7fffffff, numsubsectors, "subsector")
	    | NF_SUBSECTOR;
    return P_Index (c, numnodes, "node");
}

//
// P_LoadNodes
//
void P_LoadNodes (int lump)
{
    byte*	data;
    int		i;
    int		j;
    int		k;
    mapnode_t*	mn;
    node_t*	no;
	
    numnodes = W_LumpLength (lump) / sizeof(mapnode_t);
    nodes = Z_Malloc (numnodes*sizeof(node_t),PU_LEVEL,0);	
    data = W_CacheLumpNum (lump,PU_STATIC);
	
    mn = (mapnode_t *)data;
    no = nodes;
    
    for (i=0 ; i<numnodes ; i++, no++, mn++)
    {
	no->x = SHORT(mn->x)<<FRACBITS;
	no->y = SHORT(mn->y)<<FRACBITS;
	no->dx = SHORT(mn->dx)<<FRACBITS;
	no->dy = SHORT(mn->dy)<<FRACBITS;
	for (j=0 ; j<2 ; j++)
	{
	    no->children[j] = P_NodeChild (UIDX(mn->children[j]));
	    for (k=0 ; k<4 ; k++)
		no->bbox[j][k] = SHORT(mn->bbox[j][k])<<FRACBITS;
	}
    }
	
    Z_Free (data);
}


//
// RDOOM: extended node formats, written by node builders for maps past
// vanilla's 16-bit limits (as in PrBoom+, from the formats' specs):
//  - DeePBSP ("xNd4\0\0\0\0" at the start of NODES): 32-bit indices
//    in SEGS, SSECTORS and NODES.
//  - ZDoom's XNOD (uncompressed) and ZNOD (zlib), all in NODES: extra
//    vertices (16.16 fixed), subsectors, segs (no angle or offset),
//    nodes. SEGS and SSECTORS are empty.
//
typedef struct
{
    const byte*	p;
    const byte*	end;
} rd_t;

static unsigned RD32 (rd_t* r)
{
    unsigned	v;

    if (r->end - r->p < 4)
	I_Error ("Map %s: extended nodes cut short", P_MapName ());
    v = r->p[0] | r->p[1] << 8 | r->p[2] << 16 | (unsigned)r->p[3] << 24;
    r->p += 4;
    return v;
}

static int RD16 (rd_t* r)	// signed
{
    int		v;

    if (r->end - r->p < 2)
	I_Error ("Map %s: extended nodes cut short", P_MapName ());
    v = (short)(r->p[0] | r->p[1] << 8);
    r->p += 2;
    return v;
}

static int RD8 (rd_t* r)
{
    if (r->end - r->p < 1)
	I_Error ("Map %s: extended nodes cut short", P_MapName ());
    return *r->p++;
}

static void* P_LevelAlloc (size_t n, size_t size, const char* what)
{
    void*	p;

    if (n > 0x7fffffff / size)
	I_Error ("Map %s: too many %s (%u)", P_MapName (), what, (unsigned)n);
    p = Z_Malloc (n * size + 1, PU_LEVEL, 0);
    memset (p, 0, n * size);
    return p;
}

// One node, vanilla layout but 32-bit children
static void P_ReadNode (rd_t* r, node_t* no)
{
    int		j, k;

    no->x = RD16 (r) << FRACBITS;
    no->y = RD16 (r) << FRACBITS;
    no->dx = RD16 (r) << FRACBITS;
    no->dy = RD16 (r) << FRACBITS;
    for (j = 0; j < 2; j++)
	for (k = 0; k < 4; k++)
	    no->bbox[j][k] = RD16 (r) << FRACBITS;
    for (j = 0; j < 2; j++)
	no->children[j] = RD32 (r);	// checked by P_CheckNodes
}

static void P_CheckNodes (void)
{
    int		i, j;

    for (i = 0; i < numnodes; i++)
	for (j = 0; j < 2; j++)
	    nodes[i].children[j] = P_NodeChild32 (nodes[i].children[j]);
}

static void P_LoadDeePBSP (int sslump, int nodelump, int seglump)
{
    rd_t	r;
    byte*	data;
    int		i;

    data = W_CacheLumpNum (sslump, PU_STATIC);
    r.p = data;
    r.end = data + W_LumpLength (sslump);
    // a subsector: a 16-bit count of segs, then the first's 32-bit index:
    // 6 bytes (as PrBoom+ reads them; v1.7.0 took 8, and real DeePBSP
    // maps, Eviternity II's MAP24, failed)
    numsubsectors = W_LumpLength (sslump) / 6;
    subsectors = P_LevelAlloc (numsubsectors, sizeof(subsector_t), "subsectors");
    for (i = 0; i < numsubsectors; i++)
    {
	subsectors[i].numlines = RD16 (&r) & 0xffff;
	subsectors[i].firstline = RD32 (&r);
    }
    Z_Free (data);

    data = W_CacheLumpNum (nodelump, PU_STATIC);
    r.p = data + 8;
    r.end = data + W_LumpLength (nodelump);
    numnodes = (W_LumpLength (nodelump) - 8) / 32;
    nodes = P_LevelAlloc (numnodes, sizeof(node_t), "nodes");
    for (i = 0; i < numnodes; i++)
	P_ReadNode (&r, &nodes[i]);
    Z_Free (data);
    P_CheckNodes ();

    data = W_CacheLumpNum (seglump, PU_STATIC);
    r.p = data;
    r.end = data + W_LumpLength (seglump);
    numsegs = W_LumpLength (seglump) / 16;
    segs = P_LevelAlloc (numsegs, sizeof(seg_t), "segs");
    for (i = 0; i < numsegs; i++)
    {
	unsigned	v1 = RD32 (&r), v2 = RD32 (&r);
	int		angle = RD16 (&r) & 0xffff;
	int		linedef = RD16 (&r) & 0xffff;
	int		side = RD16 (&r);
	int		offset = RD16 (&r) & 0xffff;

	if (v1 > 0x7fffffff || v2 > 0x7fffffff)
	    I_Error ("Map %s: bad vertex in segs", P_MapName ());
	P_InitSeg (&segs[i], v1, v2, linedef, side, (angle_t)angle << 16,
		   offset << 16, 0);
    }
    Z_Free (data);
    P_CheckSubsectors ();
}

static void P_LoadZNodes (int nodelump)
{
    byte*	data = W_CacheLumpNum (nodelump, PU_STATIC);
    int		len = W_LumpLength (nodelump);
    byte*	unz = NULL;
    rd_t	r;
    unsigned	orgverts, newverts, n, first;
    int		i;

    if (!memcmp (data, "ZNOD", 4))
    {
	size_t	ulen;
	int	err;

	unz = M_Inflate (data + 4, len - 4, &ulen, &err);
	if (!unz)
	    I_Error (err == 2 ? "Map %s: out of memory for nodes"
		     : "Map %s: compressed nodes are damaged", P_MapName ());
	r.p = unz;
	r.end = unz + ulen;
    }
    else
    {
	r.p = data + 4;
	r.end = data + len;
    }

    // vertices: the map's first orgverts, then the builder's
    orgverts = RD32 (&r);
    newverts = RD32 (&r);
    if (orgverts > (unsigned)numvertexes || newverts > 0x1000000)
	I_Error ("Map %s: bad extended vertices", P_MapName ());
    if (orgverts + newverts != (unsigned)numvertexes)
    {
	vertex_t*	nv = P_LevelAlloc (orgverts + newverts, sizeof(vertex_t),
					   "vertices");

	memcpy (nv, vertexes, orgverts * sizeof(vertex_t));
	for (i = 0; i < numlines; i++)
	{
	    if (lines[i].v1 - vertexes >= (int)orgverts
		|| lines[i].v2 - vertexes >= (int)orgverts)
		I_Error ("Map %s: linedef %d past the extended vertices",
			 P_MapName (), i);
	    lines[i].v1 = nv + (lines[i].v1 - vertexes);
	    lines[i].v2 = nv + (lines[i].v2 - vertexes);
	}
	Z_Free (vertexes);
	vertexes = nv;
	numvertexes = orgverts + newverts;
    }
    for (n = 0; n < newverts; n++)
    {
	vertexes[orgverts + n].x = RD32 (&r);
	vertexes[orgverts + n].y = RD32 (&r);
    }

    n = RD32 (&r);
    if (n > 0x1000000)
	I_Error ("Map %s: bad extended subsectors", P_MapName ());
    numsubsectors = n;
    subsectors = P_LevelAlloc (numsubsectors, sizeof(subsector_t), "subsectors");
    for (i = 0, first = 0; i < numsubsectors; i++)
    {
	subsectors[i].firstline = first;
	subsectors[i].numlines = RD32 (&r);
	first += subsectors[i].numlines;
	if (first > 0x1000000)
	    I_Error ("Map %s: bad extended subsectors", P_MapName ());
    }

    n = RD32 (&r);
    if (n != first)
	I_Error ("Map %s: extended segs miscounted", P_MapName ());
    numsegs = n;
    segs = P_LevelAlloc (numsegs, sizeof(seg_t), "segs");
    for (i = 0; i < numsegs; i++)
    {
	unsigned	v1 = RD32 (&r), v2 = RD32 (&r);
	int		linedef = RD16 (&r) & 0xffff;
	int		side = RD8 (&r);

	if (v1 > 0x7fffffff || v2 > 0x7fffffff)
	    I_Error ("Map %s: bad vertex in segs", P_MapName ());
	P_InitSeg (&segs[i], v1, v2, linedef, side, 0, 0, 1);
    }

    n = RD32 (&r);
    if (n > 0x1000000)
	I_Error ("Map %s: bad extended nodes", P_MapName ());
    numnodes = n;
    nodes = P_LevelAlloc (numnodes, sizeof(node_t), "nodes");
    for (i = 0; i < numnodes; i++)
	P_ReadNode (&r, &nodes[i]);
    P_CheckNodes ();

    free (unz);
    Z_Free (data);
    P_CheckSubsectors ();
}

//
// RDOOM: the BSP in whichever format the map has
//
static void P_LoadBSP (int lumpnum)
{
    int		nodelump = lumpnum + ML_NODES;
    int		len = W_LumpLength (nodelump);
    byte	head[8] = {0};

    if (len >= 8)
    {
	byte*	data = W_CacheLumpNum (nodelump, PU_STATIC);

	memcpy (head, data, 8);
	Z_Free (data);
    }
    if (!memcmp (head, "xNd4\0\0\0\0", 8))
	P_LoadDeePBSP (lumpnum + ML_SSECTORS, nodelump, lumpnum + ML_SEGS);
    else if (!memcmp (head, "XNOD", 4) || !memcmp (head, "ZNOD", 4))
	P_LoadZNodes (nodelump);
    else if (!memcmp (head, "XGL", 3) || !memcmp (head, "ZGL", 3))
	I_Error ("Map %s has only GL nodes, which this engine can't use.\n"
		 "Rebuild its nodes (for example with ZDBSP) in a map editor.",
		 P_MapName ());
    else if (len < (int)sizeof(mapnode_t)
	     && W_LumpLength (lumpnum + ML_SSECTORS) < (int)sizeof(mapsubsector_t))
    {
	// RDOOM: no nodes at all (v1.9.0): built here, as ZDoom and Woof!
	// do (p_nanobsp.c)
	void BSP_BuildNodes (void);

	BSP_BuildNodes ();
	printf ("P_LoadBSP: %s had no nodes: built %d nodes, %d subsectors\n",
		P_MapName (), numnodes, numsubsectors);
    }
    else
    {
	P_LoadSubsectors (lumpnum+ML_SSECTORS);
	P_LoadNodes (lumpnum+ML_NODES);
	P_LoadSegs (lumpnum+ML_SEGS);
    }
}


//
// P_LoadThings
//
void P_LoadThings (int lump)
{
    byte*		data;
    int			i;
    mapthing_t*		mt;
    int			numthings;
    boolean		spawn;
	
    data = W_CacheLumpNum (lump,PU_STATIC);
    numthings = W_LumpLength (lump) / sizeof(mapthing_t);
	
    mt = (mapthing_t *)data;
    for (i=0 ; i<numthings ; i++, mt++)
    {
	spawn = true;

	// Do not spawn cool, new monsters if !commercial
	if ( gamemode != commercial)
	{
	    switch(mt->type)
	    {
	      case 68:	// Arachnotron
	      case 64:	// Archvile
	      case 88:	// Boss Brain
	      case 89:	// Boss Shooter
	      case 69:	// Hell Knight
	      case 67:	// Mancubus
	      case 71:	// Pain Elemental
	      case 65:	// Former Human Commando
	      case 66:	// Revenant
	      case 84:	// Wolf SS
		spawn = false;
		break;
	    }
	}
	if (spawn == false)
	    break;

	// Do spawn all other stuff. 
	mt->x = SHORT(mt->x);
	mt->y = SHORT(mt->y);
	mt->angle = SHORT(mt->angle);
	mt->type = SHORT(mt->type);
	mt->options = SHORT(mt->options);
	
	P_SpawnMapThing (mt);
    }
	
    Z_Free (data);
}


//
// P_LoadLineDefs
// Also counts secret lines for intermissions.
//
void P_LoadLineDefs (int lump)
{
    byte*		data;
    int			i;
    maplinedef_t*	mld;
    line_t*		ld;
    vertex_t*		v1;
    vertex_t*		v2;
	
    numlines = W_LumpLength (lump) / sizeof(maplinedef_t);
    lines = Z_Malloc (numlines*sizeof(line_t),PU_LEVEL,0);	
    memset (lines, 0, numlines*sizeof(line_t));
    data = W_CacheLumpNum (lump,PU_STATIC);
	
    mld = (maplinedef_t *)data;
    ld = lines;
    for (i=0 ; i<numlines ; i++, mld++, ld++)
    {
	ld->flags = (unsigned short) SHORT(mld->flags);
	// RDOOM: MBF21's comp_reservedlineflag, on below MBF21: a map that
	// sets the reserved bit has junk in the high ones
	if (!mbf21 && (ld->flags & ML_RESERVED))
	    ld->flags &= 0x1ff;
	ld->special = SHORT(mld->special);
	ld->tag = SHORT(mld->tag);
	v1 = ld->v1 = &vertexes[P_Index (UIDX(mld->v1), numvertexes, "vertex")];
	v2 = ld->v2 = &vertexes[P_Index (UIDX(mld->v2), numvertexes, "vertex")];
	ld->dx = v2->x - v1->x;
	ld->dy = v2->y - v1->y;
	
	if (!ld->dx)
	    ld->slopetype = ST_VERTICAL;
	else if (!ld->dy)
	    ld->slopetype = ST_HORIZONTAL;
	else
	{
	    if (FixedDiv (ld->dy , ld->dx) > 0)
		ld->slopetype = ST_POSITIVE;
	    else
		ld->slopetype = ST_NEGATIVE;
	}
		
	if (v1->x < v2->x)
	{
	    ld->bbox[BOXLEFT] = v1->x;
	    ld->bbox[BOXRIGHT] = v2->x;
	}
	else
	{
	    ld->bbox[BOXLEFT] = v2->x;
	    ld->bbox[BOXRIGHT] = v1->x;
	}

	if (v1->y < v2->y)
	{
	    ld->bbox[BOXBOTTOM] = v1->y;
	    ld->bbox[BOXTOP] = v2->y;
	}
	else
	{
	    ld->bbox[BOXBOTTOM] = v2->y;
	    ld->bbox[BOXTOP] = v1->y;
	}

	// RDOOM: Boom's fields (PrBoom+'s P_LoadLineDefs)
	ld->iLineID = i;
	ld->tranlump = -1;		// no translucency by default
	ld->soundorg.x = ld->bbox[BOXLEFT] / 2 + ld->bbox[BOXRIGHT] / 2;
	ld->soundorg.y = ld->bbox[BOXTOP] / 2 + ld->bbox[BOXBOTTOM] / 2;

	ld->sidenum[0] = UIDX(mld->sidenum[0]);
	ld->sidenum[1] = UIDX(mld->sidenum[1]);
	for (int s = 0; s < 2; s++)
	    if (ld->sidenum[s] == 0xffff)
		ld->sidenum[s] = -1;
	    else
		P_Index (ld->sidenum[s], numsides, "sidedef");
	// RDOOM: a line without a front side gets sidedef 0, with a note, as
	// in Boom (killough 11/98; Ancient Aliens MAP21 has one)
	if (ld->sidenum[0] == -1)
	{
	    printf ("P_LoadLineDefs: map %s line %d has no front side\n",
		    P_MapName (), i);
	    ld->sidenum[0] = 0;
	    ld->frontsector = sides[0].sector;
	}

	// RDOOM: Boom's: the special overloads its first side's texture
	// names (see P_LoadSideDefs2)
	if (ld->sidenum[0] != -1 && ld->special)
	    sides[ld->sidenum[0]].special = ld->special;

	// RDOOM: a two-sided flag without a second sidedef is cleared, as
	// in Boom (code testing the flag then reads the missing back side)
	if (ld->sidenum[1] == -1)
	    ld->flags &= ~ML_TWOSIDED;

	if (ld->sidenum[0] != -1)
	    ld->frontsector = sides[ld->sidenum[0]].sector;
	else
	    ld->frontsector = 0;

	if (ld->sidenum[1] != -1)
	    ld->backsector = sides[ld->sidenum[1]].sector;
	else
	    ld->backsector = 0;
    }
	
    Z_Free (data);
}


//
// P_LoadSideDefs
//
void P_LoadSideDefs (int lump)
{
    byte*		data;
    int			i;
    mapsidedef_t*	msd;
    side_t*		sd;
	
    numsides = W_LumpLength (lump) / sizeof(mapsidedef_t);
    sides = Z_Malloc (numsides*sizeof(side_t),PU_LEVEL,0);	
    memset (sides, 0, numsides*sizeof(side_t));
    data = W_CacheLumpNum (lump,PU_STATIC);
	
    msd = (mapsidedef_t *)data;
    sd = sides;
    for (i=0 ; i<numsides ; i++, msd++, sd++)
    {
	sd->textureoffset = SHORT(msd->textureoffset)<<FRACBITS;
	sd->rowoffset = SHORT(msd->rowoffset)<<FRACBITS;
	sd->sector = &sectors[P_Index (UIDX(msd->sector), numsectors, "sector")];
	// RDOOM: textures in P_LoadSideDefs2, once the lines are known
    }
	
    Z_Free (data);
}

//
// RDOOM: Boom's type 260 (killough 4/11/98, PrBoom+'s P_LoadLineDefs2):
// translucent middle textures, on this line (tag 0) or on every line
// with its tag. tranlump: -1 none, 0 the standard table, n lump n-1.
//
static void P_SetTranslucentLines (void)
{
    int		i, j;

    if (demo_compatibility)
	return;
    for (i = 0; i < numlines; i++)
	if (lines[i].special == 260)
	{
	    int lump = sides[lines[i].sidenum[0]].special;

	    if (!lines[i].tag)
		lines[i].tranlump = lump;
	    else
		for (j = 0; j < numlines; j++)
		    if (lines[j].tag == lines[i].tag)
			lines[j].tranlump = lump;
	}
}

//
// RDOOM: the sides' textures (PrBoom+'s P_LoadSideDefs2, killough
// 4/4/98): after the lines, because under Boom rules a line's special can
// make its first side's texture names mean something else:
//  - 242 (deep water...): colormap names (WATERMAP...) give the control
//    sector's colormaps under, between and above its heights;
//  - 260 (translucent middle texture): a 64KB lump named as the middle
//    texture is the translucency table to use (else the standard one).
//
void P_LoadSideDefs2 (int lump)
{
    byte*		data = W_CacheLumpNum (lump,PU_STATIC);
    int			i;
    mapsidedef_t*	msd = (mapsidedef_t *)data;
    side_t*		sd = sides;

    for (i=0 ; i<numsides ; i++, msd++, sd++)
    {
	sector_t*	sec = sd->sector;

	switch (demo_compatibility ? 0 : sd->special)
	{
	  case 242:		// colormaps, or textures if not colormaps
	    sd->bottomtexture =
		(sec->bottommap = R_ColormapNumForName (msd->bottomtexture)) < 0 ?
		sec->bottommap = 0, R_TextureNumForName (msd->bottomtexture) : 0;
	    sd->midtexture =
		(sec->midmap = R_ColormapNumForName (msd->midtexture)) < 0 ?
		sec->midmap = 0, R_TextureNumForName (msd->midtexture) : 0;
	    sd->toptexture =
		(sec->topmap = R_ColormapNumForName (msd->toptexture)) < 0 ?
		sec->topmap = 0, R_TextureNumForName (msd->toptexture) : 0;
	    break;

	  case 260:		// translucency table, or a texture
	  {
	    int	l = strncasecmp ("TRANMAP", msd->midtexture, 8) ?
		    W_CheckNumForName (msd->midtexture) : -1;

	    if (!strncasecmp ("TRANMAP", msd->midtexture, 8))
	    {
		sd->special = 0;	// the standard table
		sd->midtexture = 0;
	    }
	    else if (l >= 0 && W_LumpLength (l) == 65536)
	    {
		sd->special = l + 1;	// that lump
		sd->midtexture = 0;
	    }
	    else
	    {
		sd->special = 0;
		sd->midtexture = R_TextureNumForName (msd->midtexture);
	    }
	    sd->toptexture = R_TextureNumForName (msd->toptexture);
	    sd->bottomtexture = R_TextureNumForName (msd->bottomtexture);
	    break;
	  }

	  default:
	    sd->toptexture = R_TextureNumForName (msd->toptexture);
	    sd->bottomtexture = R_TextureNumForName (msd->bottomtexture);
	    sd->midtexture = R_TextureNumForName (msd->midtexture);
	    break;
	}
    }
    Z_Free (data);
}


//
// RDOOM: the blockmap is kept as ints. Its offsets are read unsigned (up to
// 65535 words, as limit-removing ports do: vanilla's signed shorts broke
// past 64 KB) and, when the lump is missing, broken or too big for 16-bit
// offsets to reach (Deus Vult's MAP05: 188 KB), it is rebuilt from the
// linedefs. Needs the vertices and linedefs loaded.
//
static boolean P_BlockMapValid (const unsigned short *w, int count)
{
    int		cells, i, o;

    if (count < 4)
	return false;
    cells = w[2] * w[3];
    // past 64K words the offsets have wrapped (PrBoom+'s rule)
    if (!cells || count < 4 + cells || count >= 0x10000)
	return false;
    for (i = 0; i < cells; i++)
    {
	o = w[4 + i];
	if (o < 4 + cells || o >= count)
	    return false;
	while (o < count && w[o] != 0xffff)
	    if (w[o++] >= numlines)
		return false;
	if (o >= count)
	    return false;
    }
    return true;
}

// does the line (in map units) touch the block x0..x1, y0..y1?
static boolean P_LineTouchesBox (const line_t *ld, int64_t x0, int64_t y0,
				  int64_t x1, int64_t y1)
{
    int64_t	ax = ld->v1->x >> FRACBITS, ay = ld->v1->y >> FRACBITS;
    int64_t	dx = (ld->v2->x >> FRACBITS) - ax, dy = (ld->v2->y >> FRACBITS) - ay;
    int64_t	c[4][2] = { {x0, y0}, {x1, y0}, {x0, y1}, {x1, y1} };
    int		pos = 0, neg = 0, i;

    for (i = 0; i < 4; i++)
    {
	int64_t s = dx * (c[i][1] - ay) - dy * (c[i][0] - ax);
	if (s > 0) pos++;
	else if (s < 0) neg++;
	else pos++, neg++;
    }
    return pos && neg;
}

static void P_CreateBlockMap (void)
{
    int		minx = INT_MAX, miny = INT_MAX, maxx = INT_MIN, maxy = INT_MIN;
    int		w, h, i, x, y, total;
    int*	count;
    int**	cell;
    int*	fill;
    int*	bm;
    int		o;

    for (i = 0; i < numvertexes; i++)
    {
	int vx = vertexes[i].x >> FRACBITS, vy = vertexes[i].y >> FRACBITS;
	if (vx < minx) minx = vx;
	if (vx > maxx) maxx = vx;
	if (vy < miny) miny = vy;
	if (vy > maxy) maxy = vy;
    }
    if (!numvertexes)
	minx = miny = maxx = maxy = 0;
    minx -= 8;
    miny -= 8;
    w = ((maxx - minx) >> MAPBLOCKSHIFT - FRACBITS) + 1;
    h = ((maxy - miny) >> MAPBLOCKSHIFT - FRACBITS) + 1;

    // count, then fill, the lines touching each block
    count = calloc (w * h, sizeof(int));
    cell = calloc (w * h, sizeof(int*));
    fill = calloc (w * h, sizeof(int));
    if (!count || !cell || !fill)
	I_Error ("P_CreateBlockMap: out of memory");
    for (int pass = 0; pass < 2; pass++)
    {
	for (i = 0; i < numlines; i++)
	{
	    const line_t *ld = &lines[i];
	    int bx0 = ((ld->bbox[BOXLEFT] >> FRACBITS) - minx) >> 7;
	    int bx1 = ((ld->bbox[BOXRIGHT] >> FRACBITS) - minx) >> 7;
	    int by0 = ((ld->bbox[BOXBOTTOM] >> FRACBITS) - miny) >> 7;
	    int by1 = ((ld->bbox[BOXTOP] >> FRACBITS) - miny) >> 7;

	    for (y = by0; y <= by1 && y < h; y++)
		for (x = bx0; x <= bx1 && x < w; x++)
		{
		    int64_t X = minx + (x << 7), Y = miny + (y << 7);
		    if (!P_LineTouchesBox (ld, X, Y, X + 127, Y + 127))
			continue;
		    if (pass == 0)
			count[y * w + x]++;
		    else
			cell[y * w + x][fill[y * w + x]++] = i;
		}
	}
	if (pass == 0)
	    for (i = 0; i < w * h; i++)
		if (count[i] && !(cell[i] = malloc (count[i] * sizeof(int))))
		    I_Error ("P_CreateBlockMap: out of memory");
    }

    // header, offsets, then each list as vanilla's: 0, the lines, -1
    total = 4 + w * h;
    for (i = 0; i < w * h; i++)
	total += count[i] + 2;
    bm = Z_Malloc (total * sizeof(int), PU_LEVEL, 0);
    bm[0] = minx;
    bm[1] = miny;
    bm[2] = w;
    bm[3] = h;
    o = 4 + w * h;
    for (i = 0; i < w * h; i++)
    {
	bm[4 + i] = o;
	bm[o++] = 0;
	for (x = 0; x < count[i]; x++)
	    bm[o++] = cell[i][x];
	bm[o++] = -1;
	free (cell[i]);
    }
    free (count);
    free (cell);
    free (fill);
    blockmaplump = bm;
    printf ("P_LoadBlockMap: %s's blockmap rebuilt (%dx%d)\n",
	    P_MapName (), w, h);
}

void P_LoadBlockMap (int lump)
{
    int		i;
    int		count;
    unsigned short* raw;
	
    count = W_LumpLength (lump)/2;
    raw = W_CacheLumpNum (lump,PU_STATIC);
    for (i=0 ; i<count ; i++)
	raw[i] = SHORT(raw[i]);

    if (P_BlockMapValid (raw, count))
    {
	blockmaplump = Z_Malloc (count * sizeof(int), PU_LEVEL, 0);
	blockmaplump[0] = (short)raw[0];	// the origin is signed
	blockmaplump[1] = (short)raw[1];
	for (i=2 ; i<count ; i++)
	    blockmaplump[i] = raw[i] == 0xffff ? -1 : raw[i];
    }
    else
	P_CreateBlockMap ();
    Z_Free (raw);
    blockmap = blockmaplump+4;
		
    bmaporgx = blockmaplump[0]<<FRACBITS;
    bmaporgy = blockmaplump[1]<<FRACBITS;
    bmapwidth = blockmaplump[2];
    bmapheight = blockmaplump[3];
	
    // clear out mobj chains
    count = sizeof(*blocklinks)* bmapwidth*bmapheight;
    blocklinks = Z_Malloc (count,PU_LEVEL, 0);
    memset (blocklinks, 0, count);
}



//
// P_LoadReject
// RDOOM: a REJECT lump shorter than the map needs (some node builders
// leave it empty) is padded with zeros ("can see"); vanilla read past it.
//
static void P_LoadReject (int lump)
{
    int		need = (numsectors * numsectors + 7) / 8;
    int		len = W_LumpLength (lump);

    if (len >= need)
    {
	rejectmatrix = W_CacheLumpNum (lump, PU_LEVEL);
	return;
    }
    rejectmatrix = Z_Malloc (need, PU_LEVEL, 0);
    memset (rejectmatrix, 0, need);
    if (len)
	W_ReadLump (lump, rejectmatrix);
}


//
// P_GroupLines
// Builds sector line lists and subsector sector numbers.
// Finds block bounding boxes for sectors.
//
//
// RDOOM: slime trails. The node builder splits lines into segs, and the
// split points it adds are stored rounded to whole map units, so they lie
// up to a unit or two off their line. The renderer measures a seg's
// distance from its first point and the line's angle: off the line, that
// distance is wrong, most visibly when the player stands close to the
// line (a sliver drawn as a full-height column), and from afar as the
// classic "slime trails". As in PrBoom+ and Crispy Doom, every such
// split point is moved back onto its line (projected, at full fixed-point
// precision). Only points no linedef uses are moved: the game's own
// geometry (collisions, sight, sounds) uses linedef endpoints only, so
// gameplay and demos are unchanged.
//
static void P_RemoveSlimeTrails (void)
{
    byte*	fixed = calloc (numvertexes, 1);	// 1: a linedef's, 2: done
    int		i, k;

    if (!fixed)
	return;
    for (i = 0 ; i < numlines ; i++)
	fixed[lines[i].v1 - vertexes] = fixed[lines[i].v2 - vertexes] = 1;

    for (i = 0 ; i < numsegs ; i++)
    {
	line_t*	l = segs[i].linedef;

	if (!l->dx || !l->dy)
	    continue;			// axis-aligned: points are exact
	for (k = 0 ; k < 2 ; k++)
	{
	    vertex_t*	v = k ? segs[i].v2 : segs[i].v1;
	    // (128-bit: squared lengths times fixed-point coordinates can
	    // pass 2^63 on a line spanning most of the map)
	    __int128	dx = l->dx >> FRACBITS, dy = l->dy >> FRACBITS;
	    __int128	dx2 = dx * dx, dy2 = dy * dy, dxy = dx * dy, s = dx2 + dy2;
	    __int128	x0 = v->x, y0 = v->y, x1 = l->v1->x, y1 = l->v1->y;

	    // (a point the node builder made isn't in vertexes[]: exact
	    // already, p_nanobsp.c)
	    if (v < vertexes || v >= vertexes + numvertexes
		|| fixed[v - vertexes] || !s)
		continue;
	    fixed[v - vertexes] = 2;
	    v->x = (fixed_t)((dx2 * x0 + dy2 * x1 + dxy * (y0 - y1)) / s);
	    v->y = (fixed_t)((dy2 * y0 + dx2 * y1 + dxy * (x0 - x1)) / s);
	}
    }
    free (fixed);
}

void P_GroupLines (void)
{
    line_t**		linebuffer;
    int			i;
    int			j;
    int			total;
    line_t*		li;
    sector_t*		sector;
    subsector_t*	ss;
    seg_t*		seg;
    fixed_t		bbox[4];
    int			block;
	
    // look up sector number for each subsector
    ss = subsectors;
    for (i=0 ; i<numsubsectors ; i++, ss++)
    {
	seg = &segs[ss->firstline];
	ss->sector = seg->sidedef->sector;
    }

    // count number of lines in each sector
    li = lines;
    total = 0;
    for (i=0 ; i<numlines ; i++, li++)
    {
	total++;
	li->frontsector->linecount++;

	if (li->backsector && li->backsector != li->frontsector)
	{
	    li->backsector->linecount++;
	    total++;
	}
    }
	
    // build line tables for each sector	
    // RDOOM: in one pass over the lines (vanilla scanned every line for
    // every sector: seconds on a Pi for a 10,000-sector map), same order
    linebuffer = Z_Malloc ((total+1)*sizeof(*linebuffer), PU_LEVEL, 0);
    for (i=0, j=0 ; i<numsectors ; i++)
    {
	sectors[i].lines = linebuffer + j;
	j += sectors[i].linecount;
	sectors[i].linecount = 0;
    }
    for (i=0, li=lines ; i<numlines ; i++, li++)
    {
	li->frontsector->lines[li->frontsector->linecount++] = li;
	if (li->backsector && li->backsector != li->frontsector)
	    li->backsector->lines[li->backsector->linecount++] = li;
    }
    sector = sectors;
    for (i=0 ; i<numsectors ; i++, sector++)
    {
	M_ClearBox (bbox);
	for (j=0 ; j<sector->linecount ; j++)
	{
	    li = sector->lines[j];
	    M_AddToBox (bbox, li->v1->x, li->v1->y);
	    M_AddToBox (bbox, li->v2->x, li->v2->y);
	}
			
	// set the degenmobj_t to the middle of the bounding box
	sector->soundorg.x = (bbox[BOXRIGHT]+bbox[BOXLEFT])/2;
	sector->soundorg.y = (bbox[BOXTOP]+bbox[BOXBOTTOM])/2;
		
	// adjust bounding box to map blocks
	block = (bbox[BOXTOP]-bmaporgy+MAXRADIUS)>>MAPBLOCKSHIFT;
	block = block >= bmapheight ? bmapheight-1 : block;
	sector->blockbox[BOXTOP]=block;

	block = (bbox[BOXBOTTOM]-bmaporgy-MAXRADIUS)>>MAPBLOCKSHIFT;
	block = block < 0 ? 0 : block;
	sector->blockbox[BOXBOTTOM]=block;

	block = (bbox[BOXRIGHT]-bmaporgx+MAXRADIUS)>>MAPBLOCKSHIFT;
	block = block >= bmapwidth ? bmapwidth-1 : block;
	sector->blockbox[BOXRIGHT]=block;

	block = (bbox[BOXLEFT]-bmaporgx-MAXRADIUS)>>MAPBLOCKSHIFT;
	block = block < 0 ? 0 : block;
	sector->blockbox[BOXLEFT]=block;
    }
	
}


//
// RDOOM: the map's geometry, from the vertexes to its REJECT table (built
// here for a map that ships without one: p_reject.c). P_SetupLevel goes
// on to the things; the boot menu's table build stops here.
//
static void P_LoadGeometry (int lumpnum)
{
    P_LoadVertexes (lumpnum+ML_VERTEXES);
    P_LoadSectors (lumpnum+ML_SECTORS);
    P_LoadSideDefs (lumpnum+ML_SIDEDEFS);

    P_LoadLineDefs (lumpnum+ML_LINEDEFS);
    P_LoadSideDefs2 (lumpnum+ML_SIDEDEFS);	// RDOOM: Boom's overloading
    P_SetTranslucentLines ();			// RDOOM: Boom's 260
    P_LoadBlockMap (lumpnum+ML_BLOCKMAP);	// RDOOM: after the lines (may
						//  be rebuilt from them)
    P_LoadBSP (lumpnum);			// RDOOM: vanilla or extended
	
    P_LoadReject (lumpnum+ML_REJECT);
    P_GroupLines ();
    P_RemoveSlimeTrails ();	// RDOOM
    P_RejectLevel ();		// RDOOM: a REJECT table for maps without one
}

//
// RDOOM: build (or find on the card) the REJECT table of map `name` and
// nothing else: rdoom -buildreject (d_main.c). Prints what was done.
//
void P_BuildRejectFor (const char* name)
{
    int		lumpnum = W_CheckNumForName ((char*)name);
    static const char* what[] = { "has its own", "already built", "built" };

    if (lumpnum < 0)
    {
	printf ("REJECT skip %s: no such map\n", name);
	return;
    }
    Z_FreeTags (PU_LEVEL, PU_PURGELEVEL-1);
    P_InitThinkers ();
    P_InitSecnodes ();
    snprintf (p_mapname, sizeof(p_mapname), "%s", name);
    leveltime = 0;
    // (v1.9.0: a map with no nodes gets them built, then its table)
    P_LoadGeometry (lumpnum);
    printf ("REJECT done %s: %s\n", name, what[P_RejectStatus ()]);
    fflush (stdout);
}

//
// P_SetupLevel
//
void
P_SetupLevel
( int		episode,
  int		map,
  int		playermask,
  skill_t	skill)
{
    int		i;
    char	lumpname[9];
    int		lumpnum;
	
    R_InterpReset ();	// RDOOM: nothing to interpolate from yet

    totalkills = totalitems = totalsecret = wminfo.maxfrags = 0;
    wminfo.partime = 180;
    for (i=0 ; i<MAXPLAYERS ; i++)
    {
	players[i].killcount = players[i].secretcount 
	    = players[i].itemcount = 0;
    }

    // Initial height of PointOfView
    // will be set by player think.
    players[consoleplayer].viewz = 1; 

    // Make sure all sounds are stopped before Z_FreeTags.
    S_Start ();			

    
#if 0 // UNUSED
    if (debugfile)
    {
	Z_FreeTags (PU_LEVEL, MAXINT);
	Z_FileDumpHeap (debugfile);
    }
    else
#endif
	Z_FreeTags (PU_LEVEL, PU_PURGELEVEL-1);


    // UNUSED W_Profile ();
    P_InitThinkers ();
    P_InitSecnodes ();		// RDOOM: Boom's (their memory is PU_LEVEL)

    // if working with a devlopment map, reload it
    W_Reload ();			
	   
    // find map name
    if ( gamemode == commercial)
    {
	if (map<10)
	    sprintf (lumpname,"map0%i", map);
	else
	    sprintf (lumpname,"map%i", map);
    }
    else
    {
	lumpname[0] = 'E';
	lumpname[1] = '0' + episode;
	lumpname[2] = 'M';
	lumpname[3] = '0' + map;
	lumpname[4] = 0;
    }

    lumpnum = W_GetNumForName (lumpname);
    memcpy (p_mapname, lumpname, sizeof(p_mapname));
	
    leveltime = 0;
	


    // note: most of this ordering is important	
    P_LoadGeometry (lumpnum);

    bodyqueslot = 0;
    deathmatch_p = deathmatchstarts;
    P_MusInfoLevel (lumpname);		// RDOOM: MUSINFO's tracks for this map
    P_LoadThings (lumpnum+ML_THINGS);
    
    // if deathmatch, randomly spawn the active players
    if (deathmatch)
    {
	for (i=0 ; i<MAXPLAYERS ; i++)
	    if (playeringame[i])
	    {
		players[i].mo = NULL;
		G_DeathMatchSpawnPlayer (i);
	    }
			
    }

    // clear special respawning que
    iquehead = iquetail = 0;		
	
    // set up world state
    P_SpawnSpecials ();
	
    // build subsector connect matrix
    //	UNUSED P_ConnectSubsectors ();

    // preload graphics
    if (precache)
	R_PrecacheLevel ();

    //printf ("free memory: 0x%x\n", Z_FreeMemory());

}



//
// P_Init
//
void P_Init (void)
{
    P_InitSwitchList ();
    P_InitPicAnims ();
    R_InitSprites (sprnames);
}




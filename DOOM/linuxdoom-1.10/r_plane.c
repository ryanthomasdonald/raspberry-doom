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
//	Here is a core component: drawing the floors and ceilings,
//	 while maintaining a per column clipping list only.
//	Moreover, the sky areas have to be determined.
//
//-----------------------------------------------------------------------------


static const char
rcsid[] = "$Id: r_plane.c,v 1.4 1997/02/03 16:47:55 b1 Exp $";

#include <stdlib.h>

#include "i_system.h"
#include "z_zone.h"
#include "w_wad.h"

#include <stdint.h>
#include "doomdef.h"
#include "m_grow.h"
#include "doomstat.h"

#include "r_local.h"
#include "r_sky.h"



planefunction_t		floorfunc;
planefunction_t		ceilingfunc;

//
// opening
//

// Here comes the obnoxious "visplane".
// RDOOM: no limit (was 128: "R_FindPlane: no more visplanes", and
// R_CheckPlane overflowed silently). Each visplane is allocated once and
// kept: walls hold pointers to their floor/ceiling planes, so they must
// never move; the list of pointers grows.
static visplane_t**	visplanes;
static int		numvisplanes;	// in use this frame
static int		allocvisplanes;	// allocated so far
static int		maxvisplanes;	// capacity of the pointer list

// RDOOM: R_FindPlane looked through every plane; with thousands of them
// (add-on maps) that adds up, so the planes in use are also chained in
// buckets by their key. Each chain is in creation order, so the search
// returns the same (oldest) match the linear scan did.
#define PLANEHASH	128
static visplane_t*	hashhead[PLANEHASH];
static visplane_t*	hashtail[PLANEHASH];

static int PlaneHash (fixed_t height, int picnum, int lightlevel)
{
    unsigned	h = (unsigned)height * 7u + (unsigned)picnum * 131u
		  + (unsigned)lightlevel * 31u;
    return (int)((h ^ (h >> 16)) & (PLANEHASH - 1));
}

// a new plane (from NewVisplane) with its key set: chain it
static void HashPlane (visplane_t* pl)
{
    int		h = PlaneHash (pl->height, pl->picnum, pl->lightlevel);

    pl->hashnext = NULL;
    if (hashtail[h])
	hashtail[h]->hashnext = pl;
    else
	hashhead[h] = pl;
    hashtail[h] = pl;
}
static fixed_t	plane_xoffs, plane_yoffs;	// RDOOM: the plane being drawn's
visplane_t*		floorplane;
visplane_t*		ceilingplane;

// RDOOM: grows (was SCREENWIDTH*64, unchecked). Drawsegs keep pointers
// into it, rebased when it moves (R_OpeningRoom).
short*			openings;
short*			lastopening;
static int		maxopenings;


//
// Clip values are the solid pixel bounding the range.
//  floorclip starts out SCREENHEIGHT
//  ceilingclip starts out -1
//
short			floorclip[MAXSCREENWIDTH];
short			ceilingclip[MAXSCREENWIDTH];

//
// spanstart holds the start of a plane span
// initialized to 0 at start
//
int			spanstart[MAXSCREENHEIGHT];
int			spanstop[MAXSCREENHEIGHT];

//
// texture mapping
//
lighttable_t**		planezlight;
fixed_t			planeheight;

fixed_t			yslope[MAXSCREENHEIGHT];
fixed_t			distscale[MAXSCREENWIDTH];
fixed_t			basexscale;
fixed_t			baseyscale;

fixed_t			cachedheight[MAXSCREENHEIGHT];
fixed_t			cacheddistance[MAXSCREENHEIGHT];
fixed_t			cachedxstep[MAXSCREENHEIGHT];
fixed_t			cachedystep[MAXSCREENHEIGHT];



//
// R_InitPlanes
// Only at game startup.
//
void R_InitPlanes (void)
{
  // Doh!
}


//
// R_MapPlane
//
// Uses global vars:
//  planeheight
//  ds_source
//  basexscale
//  baseyscale
//  viewx
//  viewy
//
// BASIC PRIMITIVE
//
void
R_MapPlane
( int		y,
  int		x1,
  int		x2 )
{
    angle_t	angle;
    fixed_t	distance;
    fixed_t	length;
    unsigned	index;
	
#ifdef RANGECHECK
    if (x2 < x1
	|| x1<0
	|| x2>=viewwidth
	|| (unsigned)y>viewheight)
    {
	I_Error ("R_MapPlane: %i, %i at %i",x1,x2,y);
    }
#endif

    if (planeheight != cachedheight[y])
    {
	cachedheight[y] = planeheight;
	distance = cacheddistance[y] = FixedMul (planeheight, yslope[y]);
	ds_xstep = cachedxstep[y] = FixedMul (distance,basexscale);
	ds_ystep = cachedystep[y] = FixedMul (distance,baseyscale);
    }
    else
    {
	distance = cacheddistance[y];
	ds_xstep = cachedxstep[y];
	ds_ystep = cachedystep[y];
    }
	
    length = FixedMul (distance,distscale[x1]);
    angle = (viewangle + xtoviewangle[x1])>>ANGLETOFINESHIFT;
    ds_xfrac = viewx + FixedMul(finecosine[angle], length) + plane_xoffs;
    ds_yfrac = -viewy - FixedMul(finesine[angle], length) + plane_yoffs;

    if (fixedcolormap)
	ds_colormap = fixedcolormap;
    else
    {
	index = distance >> LIGHTZSHIFT;
	
	if (index >= MAXLIGHTZ )
	    index = MAXLIGHTZ-1;

	ds_colormap = planezlight[index];
    }
	
    ds_y = y;
    ds_x1 = x1;
    ds_x2 = x2;

    // high or low detail
    spanfunc ();	
}


//
// R_ClearPlanes
// At begining of frame.
//
void R_ClearPlanes (void)
{
    int		i;
    angle_t	angle;
    
    // opening / clipping determination
    for (i=0 ; i<viewwidth ; i++)
    {
	floorclip[i] = viewheight;
	ceilingclip[i] = -1;
    }

    numvisplanes = 0;
    memset (hashhead, 0, sizeof(hashhead));
    memset (hashtail, 0, sizeof(hashtail));
    if (!openings)
	openings = M_Grow (openings, &maxopenings, sizeof(*openings),
			   LIMIT_START(SCREENWIDTH*64));
    lastopening = openings;
    
    // texture calculation
    memset (cachedheight, 0, sizeof(cachedheight));

    // left to right mapping
    angle = (viewangle-ANG90)>>ANGLETOFINESHIFT;
	
    // scale will be unit scale at SCREENWIDTH/2 distance
    basexscale = FixedDiv (finecosine[angle],centerxfrac);
    baseyscale = -FixedDiv (finesine[angle],centerxfrac);
}




//
// RDOOM: the next free visplane, allocating one if this frame needs more
// than any frame before it.
//
static visplane_t* NewVisplane (void)
{
    if (numvisplanes == allocvisplanes)
    {
	visplanes = M_Grow (visplanes, &maxvisplanes, sizeof(*visplanes),
			    allocvisplanes + 1);
	// zeroed, as the original static array was: R_DrawPlanes reads the
	// pad bytes around bottom[] (bottom[minx-1], bottom[maxx+1]) and
	// relies on them being 0 (it only resets the ones around top[])
	visplanes[allocvisplanes] = calloc (1, sizeof(visplane_t));
	if (!visplanes[allocvisplanes])
	    I_Error ("NewVisplane: out of memory");
	allocvisplanes++;
    }
    return visplanes[numvisplanes++];
}

//
// RDOOM: room for `need` more openings. The array may move: rebase
// lastopening and the drawsegs' pointers into it (sprtopclip,
// sprbottomclip and maskedtexturecol, which are stored offset by up to
// SCREENWIDTH entries before the data, as in R_StoreWallRange).
//
void R_OpeningRoom (int need)
{
    int		used = lastopening - openings;
    int		oldmax = maxopenings;
    uintptr_t	lo, hi, delta;
    short*	old = openings;
    drawseg_t*	ds;

    if (used + need <= maxopenings)
	return;
    openings = M_Grow (openings, &maxopenings, sizeof(*openings), used + need);
    lastopening = openings + used;
    if (openings == old)
	return;
    lo = (uintptr_t)old - SCREENWIDTH * sizeof(short);
    hi = (uintptr_t)old + (size_t)oldmax * sizeof(short);
    delta = (uintptr_t)openings - (uintptr_t)old;
#define REBASE(p) \
    if ((uintptr_t)(p) >= lo && (uintptr_t)(p) <= hi) \
	(p) = (short*)((uintptr_t)(p) + delta)
    for (ds = drawsegs; ds < ds_p; ds++)
    {
	REBASE (ds->sprtopclip);
	REBASE (ds->sprbottomclip);
	REBASE (ds->maskedtexturecol);
    }
#undef REBASE
}


//
// R_FindPlane
//
visplane_t*
R_FindPlane
( fixed_t	height,
  int		picnum,
  int		lightlevel,
  fixed_t	xoffs,
  fixed_t	yoffs )
{
    visplane_t*	check;
	
    if (picnum == skyflatnum || (picnum & PL_SKYFLAT))	// RDOOM: Boom's skies
    {
	height = 0;			// all skys map together
	lightlevel = 0;
    }
	
    for (check = hashhead[PlaneHash (height, picnum, lightlevel)];
	 check; check = check->hashnext)
    {
	if (height == check->height
	    && picnum == check->picnum
	    && lightlevel == check->lightlevel
	    && xoffs == check->xoffs
	    && yoffs == check->yoffs)
	{
	    return check;
	}
    }

    check = NewVisplane ();
    check->height = height;
    check->picnum = picnum;
    check->lightlevel = lightlevel;
    check->xoffs = xoffs;
    check->yoffs = yoffs;
    HashPlane (check);
    check->minx = SCREENWIDTH;
    check->maxx = -1;
    
    memset (check->top,0xff,SCREENWIDTH*sizeof(check->top[0]));	// (VP_NONE)
		
    return check;
}


//
// R_CheckPlane
//
visplane_t*
R_CheckPlane
( visplane_t*	pl,
  int		start,
  int		stop )
{
    int		intrl;
    int		intrh;
    int		unionl;
    int		unionh;
    int		x;
	
    if (start < pl->minx)
    {
	intrl = pl->minx;
	unionl = start;
    }
    else
    {
	unionl = pl->minx;
	intrl = start;
    }
	
    if (stop > pl->maxx)
    {
	intrh = pl->maxx;
	unionh = stop;
    }
    else
    {
	unionh = pl->maxx;
	intrh = stop;
    }

    for (x=intrl ; x<= intrh ; x++)
	if (pl->top[x] != VP_NONE)
	    break;

    if (x > intrh)
    {
	pl->minx = unionl;
	pl->maxx = unionh;

	// use the same one
	return pl;		
    }
	
    return R_DupPlane (pl, start, stop);	// make a new visplane
}

//
// R_DupPlane (cph 2003/04/18, from PrBoom+): a new, empty visplane with
// pl's key, for the columns start..stop
//
visplane_t* R_DupPlane (visplane_t* pl, int start, int stop)
{
    visplane_t*	np = NewVisplane ();

    np->height = pl->height;
    np->picnum = pl->picnum;
    np->lightlevel = pl->lightlevel;
    np->xoffs = pl->xoffs;
    np->yoffs = pl->yoffs;
    HashPlane (np);
    np->minx = start;
    np->maxx = stop;
    memset (np->top,0xff,SCREENWIDTH*sizeof(np->top[0]));	// (VP_NONE)
    return np;
}


//
// R_MakeSpans
//
void
R_MakeSpans
( int		x,
  int		t1,
  int		b1,
  int		t2,
  int		b2 )
{
    while (t1 < t2 && t1<=b1)
    {
	R_MapPlane (t1,spanstart[t1],x-1);
	t1++;
    }
    while (b1 > b2 && b1>=t1)
    {
	R_MapPlane (b1,spanstart[b1],x-1);
	b1--;
    }
	
    while (t2 < t1 && t2<=b2)
    {
	spanstart[t2] = x;
	t2++;
    }
    while (b2 > b1 && b2>=t2)
    {
	spanstart[b2] = x;
	b2--;
    }
}



//
// R_DrawPlanes
// At the end of each frame.
//
void R_DrawPlanes (void)
{
    visplane_t*		pl;
    int			light;
    int			x;
    int			stop;
    int			angle;
				
    // RDOOM: the overflow checks that were here are gone with the limits
    for (int i = 0 ; i < numvisplanes ; i++)
    {
	pl = visplanes[i];
	if (pl->minx > pl->maxx)
	    continue;

	
	// sky flat
	if (pl->picnum == skyflatnum || (pl->picnum & PL_SKYFLAT))
	{
	    int		texture = skytexture;
	    angle_t	an = viewangle, flip = 0;

	    dc_iscale = pspriteiscale>>detailshift;
	    
	    // Sky is allways drawn full bright,
	    //  i.e. colormaps[0] is used.
	    // Because of this hack, sky is not affected
	    //  by INVUL inverse mapping.
	    dc_colormap = fullcolormap;	// RDOOM: Boom's colormap (242)
	    dc_texturemid = skytexturemid;

	    // RDOOM: Boom's sky transfers (MBF, killough 10/98): the sky
	    // is the upper texture of a type 271/272 line's first side,
	    // its offsets turn and raise it; 271 flips it as Doom does
	    if (pl->picnum & PL_SKYFLAT)
	    {
		const line_t* l = &lines[pl->picnum & ~PL_SKYFLAT];
		const side_t* sd = &sides[l->sidenum[0]];

		texture = texturetranslation[sd->toptexture];
		an += sd->textureoffset;
		dc_texturemid = sd->rowoffset - 28*FRACUNIT;
		flip = l->special == 272 ? 0u : ~0u;
	    }
	    dc_texheight = textureheight[texture]>>FRACBITS;	// RDOOM: tall skies
	    for (x=pl->minx ; x <= pl->maxx ; x++)
	    {
		dc_yl = pl->top[x];
		dc_yh = pl->bottom[x];

		if (dc_yl <= dc_yh)
		{
		    angle = ((an + xtoviewangle[x])^flip)>>ANGLETOSKYSHIFT;
		    dc_x = x;
		    dc_source = R_GetColumn(texture, angle);
		    colfunc ();
		}
	    }
	    continue;
	}
	
	// regular flat
	ds_source = W_CacheLumpNum(firstflat +
				   flattranslation[pl->picnum],
				   PU_STATIC);
	// RDOOM (v1.9.0): flats larger than 64x64, square, a power of
	// two up to 1024 (their size from the lump's length)
	{
	    int len = W_LumpLength (firstflat + flattranslation[pl->picnum]);
	    ds_flatbits = 6;
	    while (ds_flatbits < 10 && len >= (4 << (2 * ds_flatbits)))
		ds_flatbits++;
	}
	
	planeheight = abs(pl->height-viewz);
	plane_xoffs = pl->xoffs;	// RDOOM: Boom's scrolling flats
	plane_yoffs = pl->yoffs;
	light = (pl->lightlevel >> LIGHTSEGSHIFT)+extralight;

	if (light >= LIGHTLEVELS)
	    light = LIGHTLEVELS-1;

	if (light < 0)
	    light = 0;

	planezlight = zlight[light];

	pl->top[pl->maxx+1] = VP_NONE;
	pl->top[pl->minx-1] = VP_NONE;
		
	stop = pl->maxx + 1;

	for (x=pl->minx ; x<= stop ; x++)
	{
	    R_MakeSpans(x,pl->top[x-1],
			pl->bottom[x-1],
			pl->top[x],
			pl->bottom[x]);
	}
	
	Z_ChangeTag (ds_source, PU_CACHE);
    }
}

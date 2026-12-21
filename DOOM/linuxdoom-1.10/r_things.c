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
//	Refresh of things, i.e. objects represented by sprites.
//
//-----------------------------------------------------------------------------


static const char
rcsid[] = "$Id: r_things.c,v 1.5 1997/02/03 16:47:56 b1 Exp $";


#include <stdio.h>
#include <limits.h>
#include <stdlib.h>


#include "doomdef.h"
#include "m_grow.h"
#include "m_swap.h"

#include "i_system.h"
#include "z_zone.h"
#include "w_wad.h"

#include "r_local.h"
#include "p_boom.h"	// RDOOM: demo_compatibility

#include "doomstat.h"



#define MINZ				(FRACUNIT*4)
#define BASEYCENTER			100

//void R_DrawColumn (void);
//void R_DrawFuzzColumn (void);



typedef struct
{
    int		x1;
    int		x2;
	
    int		column;
    int		topclip;
    int		bottomclip;

} maskdraw_t;



//
// Sprite rotation 0 is facing the viewer,
//  rotation 1 is one angle turn CLOCKWISE around the axis.
// This is not the same as the angle,
//  which increases counter clockwise (protractor).
// There was a lot of stuff grabbed wrong, so I changed it...
//
fixed_t		pspritescale;
fixed_t		pspriteiscale;

lighttable_t**	spritelights;

// constant arrays
//  used for psprite clipping and initializing clipping
short		negonearray[MAXSCREENWIDTH];
short		screenheightarray[MAXSCREENWIDTH];


//
// INITIALIZATION FUNCTIONS
//

// variables used to look up
//  and range check thing_t sprites patches
spritedef_t*	sprites;
int		numsprites;

spriteframe_t	sprtemp[29];
int		maxframe;
char*		spritename;




//
// R_InstallSpriteLump
// Local function for R_InitSprites.
//
void
R_InstallSpriteLump
( int		lump,
  unsigned	frame,
  unsigned	rotation,
  boolean	flipped )
{
    int		r;
	
    // RDOOM: the lumps come newest first (see R_InitSpriteDefs): what an
    // add-on replaced is already in place, so an older lump for the same
    // frame and rotation, or of the other kind (one picture for all
    // rotations vs one per rotation), is skipped instead of an error.
    // A lump with bad frame characters is skipped too.
    if (frame >= 29 || rotation > 8)
    {
	printf ("R_InitSprites: lump %.8s skipped (bad frame characters)\n",
		lumpinfo[lump].name);
	return;
    }
	
    if (rotation == 0)
    {
	if (sprtemp[frame].rotate != -1)
	    return;
	if ((int)frame > maxframe)
	    maxframe = frame;

	// the lump should be used for all rotations

	sprtemp[frame].rotate = false;
	for (r=0 ; r<8 ; r++)
	{
	    sprtemp[frame].lump[r] = lump - firstspritelump;
	    sprtemp[frame].flip[r] = (byte)flipped;
	}
	return;
    }
	
    // the lump is only used for one rotation
    if (sprtemp[frame].rotate == false)
	return;
    if (sprtemp[frame].lump[rotation-1] != -1)
	return;
    if ((int)frame > maxframe)
	maxframe = frame;
		
    sprtemp[frame].rotate = true;

    // make 0 based
    rotation--;		

    sprtemp[frame].lump[rotation] = lump - firstspritelump;
    sprtemp[frame].flip[rotation] = (byte)flipped;
}




//
// R_InitSpriteDefs
// Pass a null terminated list of sprite names
//  (4 chars exactly) to be used.
// Builds the sprite rotation matrixes to account
//  for horizontally flipped sprites.
// Will report an error if the lumps are inconsistant. 
// Only called at startup.
//
// Sprite lump names are 4 characters for the actor,
//  a letter for the frame, and a number for the rotation.
// A sprite that is flippable will have an additional
//  letter/number appended.
// The rotation character can be 0 to signify no rotations.
//
void R_InitSpriteDefs (char** namelist) 
{ 
    char**	check;
    int		i;
    int		l;
    int		intname;
    int		frame;
    int		rotation;
    int		start;
    int		end;
    int		patched;
		
    // RDOOM: the table's size (it grows with patches, and a patch's new
    // sprites may be unnamed: skipped below)
    (void) check;
    numsprites = num_sprites;
	
    if (!numsprites)
	return;
		
    sprites = Z_Malloc(numsprites *sizeof(*sprites), PU_STATIC, NULL);
	
    start = firstspritelump-1;
    end = lastspritelump+1;
	
    // scan all the lump names for each of the names,
    //  noting the highest frame letter.
    // Just compare 4 characters as ints
    for (i=0 ; i<numsprites ; i++)
    {
	spritename = namelist[i];
	memset (sprtemp,-1, sizeof(sprtemp));
	if (!spritename || strlen (spritename) != 4)
	{
	    sprites[i].numframes = 0;
	    continue;
	}
		
	maxframe = -1;
	intname = *(int *)namelist[i];
	
	// scan the lumps,
	//  filling in the frames for whatever is found
	// RDOOM: newest first (see R_InstallSpriteLump); vanilla went
	// forwards and looked each name up again (W_GetNumForName) for
	// -file replacements, which W_Coalesce now merges
	for (l=end-1 ; l>start ; l--)
	{
	    if (*(int *)lumpinfo[l].name == intname)
	    {
		frame = lumpinfo[l].name[4] - 'A';
		rotation = lumpinfo[l].name[5] - '0';
		patched = l;

		R_InstallSpriteLump (patched, frame, rotation, false);

		if (lumpinfo[l].name[6])
		{
		    frame = lumpinfo[l].name[6] - 'A';
		    rotation = lumpinfo[l].name[7] - '0';
		    R_InstallSpriteLump (l, frame, rotation, true);
		}
	    }
	}
	
	// check the frames that were found for completeness
	if (maxframe == -1)
	{
	    sprites[i].numframes = 0;
	    continue;
	}
		
	maxframe++;
	
	for (frame = 0 ; frame < maxframe ; frame++)
	{
	    switch ((int)sprtemp[frame].rotate)
	    {
	      case -1:
		// no rotations were found for that frame at all.
		// RDOOM (v1.9.0): a gap in a sprite's frames (Eviternity II's
		// SP06: A, then E to S) is no error, as in today's ports: a
		// state showing that frame draws nothing (was I_Error)
		printf ("R_InitSprites: %s has no frame %c\n", namelist[i], frame+'A');
		break;
		
	      case 0:
		// only the first rotation is needed
		break;
			
	      case 1:
		// must have all 8 frames
		for (rotation=0 ; rotation<8 ; rotation++)
		    if (sprtemp[frame].lump[rotation] == -1)
			I_Error ("R_InitSprites: Sprite %s frame %c "
				 "is missing rotations",
				 namelist[i], frame+'A');
		break;
	    }
	}
	
	// allocate space for the frames present and copy sprtemp to it
	sprites[i].numframes = maxframe;
	sprites[i].spriteframes = 
	    Z_Malloc (maxframe * sizeof(spriteframe_t), PU_STATIC, NULL);
	memcpy (sprites[i].spriteframes, sprtemp, maxframe*sizeof(spriteframe_t));
    }

}




//
// GAME FUNCTIONS
//
vissprite_t*	vissprites;	// RDOOM: grows as needed (was
vissprite_t*	vissprite_p;	//  [MAXVISSPRITES]: sprites past 128 vanished)
static int	maxvissprites;
int		newvissprite;



//
// R_InitSprites
// Called at program start.
//
void R_InitSprites (char** namelist)
{
    int		i;
	
    for (i=0 ; i<SCREENWIDTH ; i++)
    {
	negonearray[i] = -1;
    }
	
    R_InitSpriteDefs (namelist);
}



//
// R_ClearSprites
// Called at frame start.
//
void R_ClearSprites (void)
{
    if (!vissprites)
	vissprites = M_Grow (vissprites, &maxvissprites, sizeof(*vissprites), LIMIT_START(MAXVISSPRITES));
    vissprite_p = vissprites;
}


//
// R_NewVisSprite
//
vissprite_t	overflowsprite;

vissprite_t* R_NewVisSprite (void)
{
    if (vissprite_p == vissprites + maxvissprites)
    {
	// RDOOM: grow (was: return &overflowsprite, i.e. not drawn). The
	// list is only filled while walking the BSP and sorted afterwards,
	// so nothing points into it yet.
	int used = vissprite_p - vissprites;
	vissprites = M_Grow (vissprites, &maxvissprites, sizeof(*vissprites), used + 1);
	vissprite_p = vissprites + used;
    }
    
    vissprite_p++;
    return vissprite_p-1;
}



//
// R_DrawMaskedColumn
// Used for sprites and masked mid textures.
// Masked means: partly transparent, i.e. stored
//  in posts/runs of opaque pixels.
//
short*		mfloorclip;
short*		mceilingclip;

fixed_t		spryscale;
fixed_t		sprtopscreen;

void R_DrawMaskedColumn (column_t* column)
{
    dc_texheight = 128;	// RDOOM: posts: vanilla's wrapping
    int		topscreen;
    int 	bottomscreen;
    fixed_t	basetexturemid;
	
    basetexturemid = dc_texturemid;
	
    for ( ; column->topdelta != 0xff ; ) 
    {
	// calculate unclipped screen coordinates
	//  for post
	topscreen = sprtopscreen + spryscale*column->topdelta;
	bottomscreen = topscreen + spryscale*column->length;

	dc_yl = (topscreen+FRACUNIT-1)>>FRACBITS;
	dc_yh = (bottomscreen-1)>>FRACBITS;
		
	if (dc_yh >= mfloorclip[dc_x])
	    dc_yh = mfloorclip[dc_x]-1;
	if (dc_yl <= mceilingclip[dc_x])
	    dc_yl = mceilingclip[dc_x]+1;

	if (dc_yl <= dc_yh)
	{
	    dc_source = (byte *)column + 3;
	    dc_texturemid = basetexturemid - (column->topdelta<<FRACBITS);
	    // dc_source = (byte *)column + 3 - column->topdelta;

	    // Drawn by either R_DrawColumn
	    //  or (SHADOW) R_DrawFuzzColumn.
	    colfunc ();	
	}
	column = (column_t *)(  (byte *)column + column->length + 4);
    }
	
    dc_texturemid = basetexturemid;
}



//
// R_DrawVisSprite
//  mfloorclip and mceilingclip should also be set.
//
void
R_DrawVisSprite
( vissprite_t*		vis,
  int			x1,
  int			x2 )
{
    column_t*		column;
    int			texturecolumn;
    fixed_t		frac;
    patch_t*		patch;
	
	
    patch = W_CacheLumpNum (vis->patch+firstspritelump, PU_CACHE);

    dc_colormap = vis->colormap;
    
    if (!dc_colormap)
    {
	// NULL colormap = shadow draw
	colfunc = fuzzcolfunc;
    }
    else if (vis->mobjflags & MF_TRANSLATION)
    {
	colfunc = R_DrawTranslatedColumn;
	dc_translation = translationtables - 256 +
	    ( (vis->mobjflags & MF_TRANSLATION) >> (MF_TRANSSHIFT-8) );
    }
    else if ((vis->mobjflags & MF_TRANSLUCENT) && !demo_compatibility)
    {
	// RDOOM: Boom's translucent things (killough 4/11/98)
	colfunc = tlcolfunc;
	tranmap = R_MainTranmap ();
    }
	
    dc_iscale = abs(vis->xiscale)>>detailshift;
    dc_texturemid = vis->texturemid;
    frac = vis->startfrac;
    spryscale = vis->scale;
    sprtopscreen = centeryfrac - FixedMul(dc_texturemid,spryscale);
	
    for (dc_x=vis->x1 ; dc_x<=vis->x2 ; dc_x++, frac += vis->xiscale)
    {
	texturecolumn = frac>>FRACBITS;
	// RDOOM: a sprite far away (many picture columns per screen
	// column) can step past its picture's last column; vanilla (without
	// RANGECHECK) read the bytes after the column table as a column and
	// drew whatever they described: a 1-pixel line from the top of the
	// view (Deus Vult MAP04's distant torches). Such columns are skipped.
	if (texturecolumn < 0 || texturecolumn >= SHORT(patch->width))
	    continue;
	column = (column_t *) ((byte *)patch +
			       LONG(patch->columnofs[texturecolumn]));
	R_DrawMaskedColumn (column);
    }

    colfunc = basecolfunc;
}



//
// R_ProjectSprite
// Generates a vissprite for a thing
//  if it might be visible.

//
// RDOOM: Boom draws these things translucent by default (killough
// 2/21/98, PrBoom+'s predefined_translucency, on unless comp_translucency);
// a DEHACKED patch that sets a thing's Bits has the last word on it
//
// (grown with the table: deh.c)
boolean*	deh_bitsset;
int	deh_bitsset_n;

static boolean R_BoomTranslucent (int type)
{
    switch (type)
    {
      case MT_FIRE: case MT_SMOKE: case MT_FATSHOT: case MT_BRUISERSHOT:
      case MT_SPAWNFIRE: case MT_TROOPSHOT: case MT_HEADSHOT: case MT_PLASMA:
      case MT_BFG: case MT_ARACHPLAZ: case MT_PUFF: case MT_TFOG: case MT_IFOG:
      case MT_MISC12: case MT_INV: case MT_INS: case MT_MEGA:
	return !(type < deh_bitsset_n && deh_bitsset[type]);
      default:
	return false;
    }
}

//
void R_ProjectSprite (mobj_t* thing)
{
    fixed_t		tr_x;
    fixed_t		tr_y;
    
    fixed_t		gxt;
    fixed_t		gyt;
    
    fixed_t		tx;
    fixed_t		tz;

    fixed_t		xscale;
    
    int			x1;
    int			x2;

    spritedef_t*	sprdef;
    spriteframe_t*	sprframe;
    int			lump;
    
    unsigned		rot;
    boolean		flip;
    
    int			index;

    vissprite_t*	vis;
    
    angle_t		ang;
    fixed_t		iscale;
    
    // transform the origin point
    tr_x = thing->x - viewx;
    tr_y = thing->y - viewy;
	
    gxt = FixedMul(tr_x,viewcos); 
    gyt = -FixedMul(tr_y,viewsin);
    
    tz = gxt-gyt; 

    // thing is behind view plane?
    if (tz < MINZ)
	return;
    
    xscale = FixedDiv(projection, tz);
	
    gxt = -FixedMul(tr_x,viewsin); 
    gyt = FixedMul(tr_y,viewcos); 
    tx = -(gyt+gxt); 

    // too far off the side?
    if (abs(tx)>(tz<<2))
	return;
    
    // decide which patch to use for sprite relative to player
#ifdef RANGECHECK
    if ((unsigned)thing->sprite >= numsprites)
	I_Error ("R_ProjectSprite: invalid sprite number %i ",
		 thing->sprite);
#endif
    sprdef = &sprites[thing->sprite];
    // RDOOM: a sprite with no pictures (Boom's invisible TNT1, or one a
    // DEHACKED patch names but no WAD has) isn't drawn (vanilla read past
    // the end, or stopped with RANGECHECK)
    if ( (thing->frame&FF_FRAMEMASK) >= sprdef->numframes )
	return;
    sprframe = &sprdef->spriteframes[ thing->frame & FF_FRAMEMASK];

    if (sprframe->rotate)
    {
	// choose a different rotation based on player view
	ang = R_PointToAngle (thing->x, thing->y);
	rot = (ang-thing->angle+(unsigned)(ANG45/2)*9)>>29;
	lump = sprframe->lump[rot];
	flip = (boolean)sprframe->flip[rot];
    }
    else
    {
	// use single rotation for all views
	lump = sprframe->lump[0];
	flip = (boolean)sprframe->flip[0];
    }
    if (lump < 0)
	return;		// RDOOM: a frame with no pictures (see R_InitSprites)
    
    // calculate edges of the shape
    tx -= spriteoffset[lump];	
    x1 = (centerxfrac + FixedMul (tx,xscale) ) >>FRACBITS;

    // off the right side?
    if (x1 > viewwidth)
	return;
    
    tx +=  spritewidth[lump];
    x2 = ((centerxfrac + FixedMul (tx,xscale) ) >>FRACBITS) - 1;

    // off the left side
    if (x2 < 0)
	return;
    
    // RDOOM: Boom's deep water and fake ceilings (killough 4/11/98):
    // things on the far side of the surface aren't drawn
    {
	int heightsec = thing->subsector->sector->heightsec;
	fixed_t gzt = thing->z + spritetopoffset[lump];

	if (heightsec != -1)
	{
	    int phs = viewplayer->mo->subsector->sector->heightsec;

	    if (phs != -1 && viewz < sectors[phs].floorheight ?
		thing->z >= sectors[heightsec].floorheight :
		gzt < sectors[heightsec].floorheight)
		return;
	    if (phs != -1 && viewz > sectors[phs].ceilingheight ?
		gzt < sectors[heightsec].ceilingheight
		&& viewz >= sectors[heightsec].ceilingheight :
		thing->z >= sectors[heightsec].ceilingheight)
		return;
	}
    }

    // store information in a vissprite
    vis = R_NewVisSprite ();
    vis->heightsec = thing->subsector->sector->heightsec;	// RDOOM
    vis->mobjflags = thing->flags;
    if (!demo_compatibility && R_BoomTranslucent (thing->type))
	vis->mobjflags |= MF_TRANSLUCENT;
    vis->scale = xscale<<detailshift;
    vis->gx = thing->x;
    vis->gy = thing->y;
    vis->gz = thing->z;
    vis->gzt = thing->z + spritetopoffset[lump];
    vis->texturemid = vis->gzt - viewz;
    vis->x1 = x1 < 0 ? 0 : x1;
    vis->x2 = x2 >= viewwidth ? viewwidth-1 : x2;	
    iscale = FixedDiv (FRACUNIT, xscale);

    if (flip)
    {
	vis->startfrac = spritewidth[lump]-1;
	vis->xiscale = -iscale;
    }
    else
    {
	vis->startfrac = 0;
	vis->xiscale = iscale;
    }

    if (vis->x1 > x1)
	vis->startfrac += vis->xiscale*(vis->x1-x1);
    vis->patch = lump;
    
    // get light level
    if (thing->flags & MF_SHADOW)
    {
	// shadow draw
	vis->colormap = NULL;
    }
    else if (fixedcolormap)
    {
	// fixed map
	vis->colormap = fixedcolormap;
    }
    else if (thing->frame & FF_FULLBRIGHT)
    {
	// full bright
	vis->colormap = fullcolormap;	// RDOOM: Boom's colormap
    }
    
    else
    {
	// diminished light
	index = xscale>>(LIGHTSCALESHIFT-detailshift);

	if (index >= MAXLIGHTSCALE) 
	    index = MAXLIGHTSCALE-1;

	vis->colormap = spritelights[index];
    }	
}




//
// R_AddSprites
// During BSP traversal, this adds sprites by sector.
//
void R_AddSprites (sector_t* sec, int lightlevel)	// RDOOM: Boom's light
{
    mobj_t*		thing;
    int			lightnum;

    // BSP is traversed by subsector.
    // A sector might have been split into several
    //  subsectors during BSP building.
    // Thus we check whether its already added.
    if (sec->validcount == validcount)
	return;		

    // Well, now it will be done.
    sec->validcount = validcount;
	
    lightnum = (lightlevel >> LIGHTSEGSHIFT)+extralight;

    if (lightnum < 0)		
	spritelights = scalelight[0];
    else if (lightnum >= LIGHTLEVELS)
	spritelights = scalelight[LIGHTLEVELS-1];
    else
	spritelights = scalelight[lightnum];

    // Handle all things in sector.
    for (thing = sec->thinglist ; thing ; thing = thing->snext)
	R_ProjectSprite (thing);
}


//
// R_DrawPSprite
//
void R_DrawPSprite (pspdef_t* psp)
{
    fixed_t		tx;
    int			x1;
    int			x2;
    spritedef_t*	sprdef;
    spriteframe_t*	sprframe;
    int			lump;
    boolean		flip;
    vissprite_t*	vis;
    vissprite_t		avis;
    
    // decide which patch to use
#ifdef RANGECHECK
    if ( (unsigned)psp->state->sprite >= numsprites)
	I_Error ("R_ProjectSprite: invalid sprite number %i ",
		 psp->state->sprite);
#endif
    sprdef = &sprites[psp->state->sprite];
#ifdef RANGECHECK
    if ( (psp->state->frame & FF_FRAMEMASK)  >= sprdef->numframes)
	I_Error ("R_ProjectSprite: invalid sprite frame %i : %i ",
		 psp->state->sprite, psp->state->frame);
#endif
    // RDOOM: a frame the sprite hasn't got (a patch's weapon whose
    // pictures no WAD has): not drawn, as a thing's (was read past the end)
    if ( (psp->state->frame & FF_FRAMEMASK) >= sprdef->numframes )
	return;
    sprframe = &sprdef->spriteframes[ psp->state->frame & FF_FRAMEMASK ];

    lump = sprframe->lump[0];
    flip = (boolean)sprframe->flip[0];
    if (lump < 0)
	return;		// RDOOM: a frame with no pictures (see R_InitSprites)
    
    // calculate edges of the shape
    tx = psp->sx-160*FRACUNIT;
	
    tx -= spriteoffset[lump];	
    x1 = (centerxfrac + FixedMul (tx,pspritescale) ) >>FRACBITS;

    // off the right side
    if (x1 > viewwidth)
	return;		

    tx +=  spritewidth[lump];
    x2 = ((centerxfrac + FixedMul (tx, pspritescale) ) >>FRACBITS) - 1;

    // off the left side
    if (x2 < 0)
	return;
    
    // store information in a vissprite
    vis = &avis;
    vis->mobjflags = 0;
    vis->heightsec = -1;	// RDOOM
    vis->texturemid = (BASEYCENTER<<FRACBITS)+FRACUNIT/2-(psp->sy-spritetopoffset[lump]);
    vis->x1 = x1 < 0 ? 0 : x1;
    vis->x2 = x2 >= viewwidth ? viewwidth-1 : x2;	
    vis->scale = pspritescale<<detailshift;
    
    if (flip)
    {
	vis->xiscale = -pspriteiscale;
	vis->startfrac = spritewidth[lump]-1;
    }
    else
    {
	vis->xiscale = pspriteiscale;
	vis->startfrac = 0;
    }
    
    if (vis->x1 > x1)
	vis->startfrac += vis->xiscale*(vis->x1-x1);

    vis->patch = lump;

    if (viewplayer->powers[pw_invisibility] > 4*32
	|| viewplayer->powers[pw_invisibility] & 8)
    {
	// shadow draw
	vis->colormap = NULL;
    }
    else if (fixedcolormap)
    {
	// fixed color
	vis->colormap = fixedcolormap;
    }
    else if (psp->state->frame & FF_FULLBRIGHT)
    {
	// full bright
	vis->colormap = fullcolormap;
    }
    else
    {
	// local light
	vis->colormap = spritelights[MAXLIGHTSCALE-1];
    }
	
    R_DrawVisSprite (vis, vis->x1, vis->x2);
}



//
// R_DrawPlayerSprites
//
void R_DrawPlayerSprites (void)
{
    int		i;
    int		lightnum;
    pspdef_t*	psp;
    
    // get light level
    lightnum =
	(viewplayer->mo->subsector->sector->lightlevel >> LIGHTSEGSHIFT) 
	+extralight;

    if (lightnum < 0)		
	spritelights = scalelight[0];
    else if (lightnum >= LIGHTLEVELS)
	spritelights = scalelight[LIGHTLEVELS-1];
    else
	spritelights = scalelight[lightnum];
    
    // clip to screen bounds
    mfloorclip = screenheightarray;
    mceilingclip = negonearray;
    
    // add all active psprites
    for (i=0, psp=viewplayer->psprites;
	 i<NUMPSPRITES;
	 i++,psp++)
    {
	if (psp->state)
	    R_DrawPSprite (psp);
    }
}




//
// R_SortVisSprites
//
vissprite_t	vsprsortedhead;


//
// RDOOM: vanilla pulled out the farthest remaining sprite again and again
// (count squared steps: 7% of a frame with hundreds of monsters in view).
// That is a stable sort by scale (the first of equal scales came first),
// so a stable sort here gives the same order, in count * log(count).
//
static int CompareVis (const void* a, const void* b)
{
    const vissprite_t* x = *(vissprite_t* const*)a;
    const vissprite_t* y = *(vissprite_t* const*)b;

    if (x->scale != y->scale)
	return x->scale < y->scale ? -1 : 1;
    return x < y ? -1 : x > y;		// equal scales: in the order made
}

void R_SortVisSprites (void)
{
    static vissprite_t**	order;
    static int			maxorder;
    int				i, count;

    count = vissprite_p - vissprites;
    vsprsortedhead.next = vsprsortedhead.prev = &vsprsortedhead;
    if (!count)
	return;
    if (count > maxorder)
    {
	maxorder = count * 2;
	order = realloc (order, maxorder * sizeof(*order));
	if (!order)
	    I_Error ("R_SortVisSprites: out of memory");
    }
    for (i = 0; i < count; i++)
	order[i] = &vissprites[i];
    qsort (order, count, sizeof(*order), CompareVis);
    for (i = 0; i < count; i++)
    {
	vissprite_t* best = order[i];

	best->next = &vsprsortedhead;
	best->prev = vsprsortedhead.prev;
	vsprsortedhead.prev->next = best;
	vsprsortedhead.prev = best;
    }
}



//
// R_DrawSprite
//
//
// RDOOM: the drawsegs that can clip a sprite (a silhouette or a masked
// texture: vanilla's R_DrawSprite skipped the rest), with their spans,
// gathered once per frame (as PrBoom+'s drawsegs_xrange, e6y): hundreds
// of sprites each scanned every drawseg of the frame.
//
typedef struct
{
    int		x1, x2;
    fixed_t	lowscale, scale;	// the drawseg's scales, low and high
    drawseg_t*	ds;
} clipseg_t;

static clipseg_t*	clipsegs;
static int		numclipsegs, maxclipsegs;

// ...and filed by screen column, in strips (8 columns at classic detail,
// 16 in hi-res: the same slice of the view): each strip lists the
// clipsegs that reach into it, in drawseg order. A sprite visits only its
// strips' clipsegs (big maps have a thousand clipsegs a frame, of which a
// sprite overlaps a few dozen).
#define MINCLIPSHIFT	3
#define MAXSTRIPS	((MAXSCREENWIDTH + (1 << MINCLIPSHIFT) - 1) >> MINCLIPSHIFT)
static int		clipshift;
static int		stripstart[MAXSTRIPS + 1];
static int*		striplist;
static int		maxstriplist;
static int*		candlist;	// a wide sprite's strips, merged

static void R_GatherClipSegs (void)
{
    drawseg_t*	ds;

    numclipsegs = 0;
    for (ds = drawsegs ; ds < ds_p ; ds++)
    {
	if (!ds->silhouette && !ds->maskedtexturecol)
	    continue;
	if (numclipsegs == maxclipsegs)
	{
	    maxclipsegs = maxclipsegs ? maxclipsegs * 2 : 512;
	    clipsegs = realloc (clipsegs, maxclipsegs * sizeof(*clipsegs));
	    if (!clipsegs)
		I_Error ("R_GatherClipSegs: out of memory");
	}
	clipsegs[numclipsegs].x1 = ds->x1;
	clipsegs[numclipsegs].x2 = ds->x2;
	clipsegs[numclipsegs].lowscale = ds->scale1 < ds->scale2 ? ds->scale1 : ds->scale2;
	clipsegs[numclipsegs].scale = ds->scale1 < ds->scale2 ? ds->scale2 : ds->scale1;
	clipsegs[numclipsegs].ds = ds;
	numclipsegs++;
    }

    // file them by strip (a counting sort: each strip's list stays in
    // drawseg order)
    {
	int	count[MAXSTRIPS + 1];
	int	k, b, total = 0;

	clipshift = viewwidth > 320 ? MINCLIPSHIFT + 1 : MINCLIPSHIFT;
	memset (count, 0, sizeof(count));
	for (k = 0 ; k < numclipsegs ; k++)
	    for (b = clipsegs[k].x1 >> clipshift ; b <= clipsegs[k].x2 >> clipshift ; b++)
		count[b]++;
	for (b = 0 ; b < MAXSTRIPS ; b++)
	{
	    stripstart[b] = total;
	    total += count[b];
	    count[b] = stripstart[b];
	}
	stripstart[MAXSTRIPS] = total;
	if (total > maxstriplist)
	{
	    maxstriplist = total * 2;
	    striplist = realloc (striplist, maxstriplist * sizeof(*striplist));
	    candlist = realloc (candlist, maxstriplist * sizeof(*candlist));
	    if (!striplist || !candlist)
		I_Error ("R_GatherClipSegs: out of memory");
	}
	for (k = 0 ; k < numclipsegs ; k++)
	    for (b = clipsegs[k].x1 >> clipshift ; b <= clipsegs[k].x2 >> clipshift ; b++)
		striplist[count[b]++] = k;
    }
}

void R_DrawSprite (vissprite_t* spr)
{
    drawseg_t*		ds;
    short		clipbot[MAXSCREENWIDTH];
    short		cliptop[MAXSCREENWIDTH];
    int			x;
    int			r1;
    int			r2;
    fixed_t		scale;
    fixed_t		lowscale;
    int			silhouette;
		
    for (x = spr->x1 ; x<=spr->x2 ; x++)
	clipbot[x] = cliptop[x] = -2;
    
    // Scan drawsegs from end to start for obscuring segs.
    // The first drawseg that has a greater scale
    //  is the clip seg.
    // RDOOM: only those that can clip a sprite, from the compact list
    // R_DrawMasked made (same drawsegs, same order)
    // (RDOOM: in that order, but only the clipsegs filed in the sprite's
    // strips: the strips' lists merged, latest first, each once)
    // (a sprite can be empty, x1 = x2 + 1: the clipsegs it meets then
    // span both columns, so the strips run from the lower one)
    int		b1 = (spr->x1 < spr->x2 ? spr->x1 : spr->x2) >> clipshift;
    int		b2 = (spr->x1 > spr->x2 ? spr->x1 : spr->x2) >> clipshift;
    int		head[MAXSTRIPS];

    if (b2 > MAXSTRIPS - 1)
	b2 = MAXSTRIPS - 1;

    const int*	cand;		// the clipsegs to visit, latest first...
    int		ncand;		// ...backwards from cand[ncand-1]

    if (b1 == b2)
    {
	// (most sprites: one strip, its list as it is)
	cand = striplist + stripstart[b1];
	ncand = stripstart[b1+1] - stripstart[b1];
    }
    else
    {
	// merge the strips' lists, earliest first, each clipseg once
	int	n = 0;

	for (int b = b1 ; b <= b2 ; b++)
	    head[b] = stripstart[b];
	for (;;)
	{
	    int	k = INT_MAX;

	    for (int b = b1 ; b <= b2 ; b++)
		if (head[b] < stripstart[b+1] && striplist[head[b]] < k)
		    k = striplist[head[b]];
	    if (k == INT_MAX)
		break;
	    for (int b = b1 ; b <= b2 ; b++)
		if (head[b] < stripstart[b+1] && striplist[head[b]] == k)
		    head[b]++;
	    candlist[n++] = k;
	}
	cand = candlist;
	ncand = n;
    }
    for (int c = ncand - 1 ; c >= 0 ; c--)
    {
	int	k = cand[c];

	// determine if the drawseg obscures the sprite
	if (clipsegs[k].x1 > spr->x2
	    || clipsegs[k].x2 < spr->x1)
	{
	    // does not cover sprite
	    continue;
	}
	r1 = clipsegs[k].x1 < spr->x1 ? spr->x1 : clipsegs[k].x1;
	r2 = clipsegs[k].x2 > spr->x2 ? spr->x2 : clipsegs[k].x2;
	lowscale = clipsegs[k].lowscale;
	scale = clipsegs[k].scale;
	ds = clipsegs[k].ds;
		
	if (scale < spr->scale
	    || ( lowscale < spr->scale
		 && !R_PointOnSegSide (spr->gx, spr->gy, ds->curline) ) )
	{
	    // masked mid texture?
	    if (ds->maskedtexturecol)	
		R_RenderMaskedSegRange (ds, r1, r2);
	    // seg is behind sprite
	    continue;			
	}

	
	// clip this piece of the sprite
	silhouette = ds->silhouette;
	
	if (spr->gz >= ds->bsilheight)
	    silhouette &= ~SIL_BOTTOM;

	if (spr->gzt <= ds->tsilheight)
	    silhouette &= ~SIL_TOP;
			
	if (silhouette == 1)
	{
	    // bottom sil
	    for (x=r1 ; x<=r2 ; x++)
		if (clipbot[x] == -2)
		    clipbot[x] = ds->sprbottomclip[x];
	}
	else if (silhouette == 2)
	{
	    // top sil
	    for (x=r1 ; x<=r2 ; x++)
		if (cliptop[x] == -2)
		    cliptop[x] = ds->sprtopclip[x];
	}
	else if (silhouette == 3)
	{
	    // both
	    for (x=r1 ; x<=r2 ; x++)
	    {
		if (clipbot[x] == -2)
		    clipbot[x] = ds->sprbottomclip[x];
		if (cliptop[x] == -2)
		    cliptop[x] = ds->sprtopclip[x];
	    }
	}
		
    }
    
    // RDOOM: Boom's: clip the sprite against deep water and fake ceilings
    // (PrBoom+, killough 3/27/98, 4/9/98, 4/11/98, 11/98)
    if (spr->heightsec != -1)
    {
	fixed_t	h, mh;
	int	phs = viewplayer->mo->subsector->sector->heightsec;

	if ((mh = sectors[spr->heightsec].floorheight) > spr->gz
	    && (h = centeryfrac - FixedMul (mh -= viewz, spr->scale)) >= 0
	    && (h >>= FRACBITS) < viewheight)
	{
	    if (mh <= 0 || (phs != -1 && viewz > sectors[phs].floorheight))
	    {			// clip bottom
		for (x = spr->x1 ; x <= spr->x2 ; x++)
		    if (clipbot[x] == -2 || h < clipbot[x])
			clipbot[x] = h;
	    }
	    else if (phs != -1 && viewz <= sectors[phs].floorheight)
	    {			// clip top
		for (x = spr->x1 ; x <= spr->x2 ; x++)
		    if (cliptop[x] == -2 || h > cliptop[x])
			cliptop[x] = h;
	    }
	}

	if ((mh = sectors[spr->heightsec].ceilingheight) < spr->gzt
	    && (h = centeryfrac - FixedMul (mh - viewz, spr->scale)) >= 0
	    && (h >>= FRACBITS) < viewheight)
	{
	    if (phs != -1 && viewz >= sectors[phs].ceilingheight)
	    {			// clip bottom
		for (x = spr->x1 ; x <= spr->x2 ; x++)
		    if (clipbot[x] == -2 || h < clipbot[x])
			clipbot[x] = h;
	    }
	    else		// clip top
		for (x = spr->x1 ; x <= spr->x2 ; x++)
		    if (cliptop[x] == -2 || h > cliptop[x])
			cliptop[x] = h;
	}
    }

    // all clipping has been performed, so draw the sprite

    // check for unclipped columns
    for (x = spr->x1 ; x<=spr->x2 ; x++)
    {
	if (clipbot[x] == -2)		
	    clipbot[x] = viewheight;

	if (cliptop[x] == -2)
	    cliptop[x] = -1;
    }
		
    mfloorclip = clipbot;
    mceilingclip = cliptop;
    R_DrawVisSprite (spr, spr->x1, spr->x2);
}




//
// R_DrawMasked
//
void R_DrawMasked (void)
{
    vissprite_t*	spr;
    drawseg_t*		ds;
	
    R_SortVisSprites ();
    R_GatherClipSegs ();	// RDOOM

    if (vissprite_p > vissprites)
    {
	// draw all vissprites back to front
	for (spr = vsprsortedhead.next ;
	     spr != &vsprsortedhead ;
	     spr=spr->next)
	{
	    
	    R_DrawSprite (spr);
	}
    }
    
    // render any remaining masked mid textures
    for (ds=ds_p-1 ; ds >= drawsegs ; ds--)
	if (ds->maskedtexturecol)
	    R_RenderMaskedSegRange (ds, ds->x1, ds->x2);
    
    // draw the psprites on top of everything
    //  but does not draw on side views
    if (!viewangleoffset)		
	R_DrawPlayerSprites ();
}




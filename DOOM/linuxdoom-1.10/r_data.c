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
// Revision 1.3  1997/01/29 20:10
// DESCRIPTION:
//	Preparation of data for rendering,
//	generation of lookups, caching, retrieval by name.
//
//-----------------------------------------------------------------------------


static const char
rcsid[] = "$Id: r_data.c,v 1.4 1997/02/03 16:47:55 b1 Exp $";

#include <strings.h>
#include <stdlib.h>
#include "i_system.h"
#include "z_zone.h"

#include "m_swap.h"

#include "w_wad.h"

#include "doomdef.h"
#include "r_local.h"
#include "p_local.h"

#include "doomstat.h"
#include "r_sky.h"

#ifdef LINUX
#include  <alloca.h>
#endif


#include "r_data.h"
#include "p_boom.h"	// RDOOM: P_WadCounts

//
// Graphics.
// DOOM graphics for walls and sprites
// is stored in vertical runs of opaque pixels (posts).
// A column is composed of zero or more posts,
// a patch or sprite is composed of zero or more columns.
// 



//
// Texture definition.
// Each texture is composed of one or more patches,
// with patches being lumps stored in the WAD.
// The lumps are referenced by number, and patched
// into the rectangular texture space using origin
// and possibly other attributes.
//
typedef struct
{
    short	originx;
    short	originy;
    short	patch;
    short	stepdir;
    short	colormap;
} mappatch_t;


//
// Texture definition.
// A DOOM wall texture is a list of patches
// which are to be combined in a predefined order.
//
typedef struct
{
    char		name[8];
    boolean		masked;	
    short		width;
    short		height;
    int			columndirectory;	// OBSOLETE (RDOOM: was void**, but this is an on-disk 32-bit field)
    short		patchcount;
    mappatch_t	patches[1];
} __attribute__((packed)) maptexture_t;
// RDOOM: packed because entries sit at arbitrary offsets inside the
// TEXTURE1/2 lumps; the layout (32 bytes) is unchanged.


// A single patch from a texture definition,
//  basically a rectangular area within
//  the texture rectangle.
typedef struct
{
    // Block origin (allways UL),
    // which has allready accounted
    // for the internal origin of the patch.
    int		originx;	
    int		originy;
    int		patch;
} texpatch_t;


// A maptexturedef_t describes a rectangular texture,
//  which is composed of one or more mappatch_t structures
//  that arrange graphic patches.
typedef struct
{
    // Keep name for switch changing, etc.
    char	name[8];		
    short	width;
    short	height;
    
    // All the patches[patchcount]
    //  are drawn back to front into the cached texture.
    short	patchcount;
    texpatch_t	patches[1];		
    
} texture_t;



static void	R_InitEpisodeTextures (void);

int		firstflat;
int		lastflat;
int		numflats;

int		firstpatch;
int		lastpatch;
int		numpatches;

int		firstspritelump;
int		lastspritelump;
int		numspritelumps;

int		numtextures;
texture_t**	textures;


int*			texturewidthmask;
// needed for texture pegging
fixed_t*		textureheight;		
int*			texturecompositesize;
short**			texturecolumnlump;
unsigned int**		texturecolumnofs;	// RDOOM: int (vanilla's 64KB limit)
byte**			texturecomposite;

// for global animation
int*		flattranslation;
int*		texturetranslation;

// needed for pre rendering
fixed_t*	spritewidth;	
fixed_t*	spriteoffset;
fixed_t*	spritetopoffset;

lighttable_t	*colormaps;


//
// MAPTEXTURE_T CACHING
// When a texture is first needed,
//  it counts the number of composite columns
//  required in the texture and allocates space
//  for a column directory and any new columns.
// The directory will simply point inside other patches
//  if there is only one patch in a given column,
//  but any columns with multiple patches
//  will have new column_ts generated.
//



//
// R_DrawColumnInCache
// Clip and draw a column
//  from a patch into a cached post.
//
void
R_DrawColumnInCache
( column_t*	patch,
  byte*		cache,
  int		originy,
  int		cacheheight )
{
    int		count;
    int		position;
    byte*	source;
    byte*	dest;
	
    int		top = -1;	// RDOOM: tall patches (see below)

    dest = (byte *)cache + 3;
	
    while (patch->topdelta != 0xff)
    {
	// RDOOM: DeePsea's tall patches: a post starting at or above the
	// previous one continues from it (rows past 254)
	top = patch->topdelta <= top ? top + patch->topdelta : patch->topdelta;
	source = (byte *)patch + 3;
	count = patch->length;
	position = originy + top;

	if (position < 0)
	{
	    count += position;
	    position = 0;
	}

	if (position + count > cacheheight)
	    count = cacheheight - position;

	if (count > 0)
	    memcpy (cache + position, source, count);
		
	patch = (column_t *)(  (byte *)patch + patch->length + 4); 
    }
}



//
// RDOOM: is this lump a usable patch? (width, column offsets and every
// post inside the lump.) Add-ons can name lumps that aren't patches (a
// PNG, a flat) in their textures; vanilla read wherever their bytes
// pointed. Checked once per lump.
//
static byte*	patchvalid;	// per lump: 0 unchecked, 1 good, 2 bad

static boolean R_PatchValid (int lump)
{
    patch_t*	p;
    int		size, w, x;

    if (!patchvalid)
    {
	patchvalid = calloc (numlumps, 1);
	if (!patchvalid)
	    I_Error ("R_PatchValid: out of memory");
    }
    if (patchvalid[lump])
	return patchvalid[lump] == 1;
    patchvalid[lump] = 2;
    size = W_LumpLength (lump);
    if (size < 8)
	goto bad;
    p = W_CacheLumpNum (lump, PU_CACHE);
    w = SHORT(p->width);
    if (w <= 0 || SHORT(p->height) <= 0 || 8 + w * 4 > size)
	goto bad;
    for (x = 0; x < w; x++)
    {
	int	ofs = LONG(p->columnofs[x]);

	for (;;)
	{
	    if (ofs < 8 || ofs >= size)
		goto bad;
	    if (((byte *)p)[ofs] == 0xff)
		break;
	    if (ofs + 4 > size)
		goto bad;
	    ofs += ((byte *)p)[ofs + 1] + 4;
	}
    }
    patchvalid[lump] = 1;
    return true;
  bad:
    printf ("R_PatchValid: %.8s is not a usable picture; left out\n",
	    lumpinfo[lump].name);
    return false;
}

//
// R_GenerateComposite
// Using the texture definition,
//  the composite texture is created from the patches,
//  and each column is cached.
//
void R_GenerateComposite (int texnum)
{
    byte*		block;
    texture_t*		texture;
    texpatch_t*		patch;	
    patch_t*		realpatch;
    int			x;
    int			x1;
    int			x2;
    int			i;
    column_t*		patchcol;
    short*		collump;
    unsigned int*	colofs;
	
    texture = textures[texnum];

    block = Z_Malloc (texturecompositesize[texnum],
		      PU_STATIC, 
		      &texturecomposite[texnum]);	
    memset (block, 0, texturecompositesize[texnum]);	// RDOOM: blank rows

    collump = texturecolumnlump[texnum];
    colofs = texturecolumnofs[texnum];
    
    // Composite the columns together.
    patch = texture->patches;
		
    for (i=0 , patch = texture->patches;
	 i<texture->patchcount;
	 i++, patch++)
    {
	if (!R_PatchValid (patch->patch))	// RDOOM
	    continue;
	realpatch = W_CacheLumpNum (patch->patch, PU_CACHE);
	x1 = patch->originx;
	x2 = x1 + SHORT(realpatch->width);

	if (x1<0)
	    x = 0;
	else
	    x = x1;
	
	if (x2 > texture->width)
	    x2 = texture->width;

	for ( ; x<x2 ; x++)
	{
	    // Column does not have multiple patches?
	    if (collump[x] >= 0)
		continue;
	    
	    patchcol = (column_t *)((byte *)realpatch
				    + LONG(realpatch->columnofs[x-x1]));
	    R_DrawColumnInCache (patchcol,
				 block + colofs[x],
				 patch->originy,
				 texture->height);
	}
						
    }

    // Now that the texture has been built in column cache,
    //  it is purgable from zone memory.
    Z_ChangeTag (block, PU_CACHE);
}



//
// R_GenerateLookup
//
void R_GenerateLookup (int texnum)
{
    texture_t*		texture;
    byte*		patchcount;	// patchcount[texture->width]
    texpatch_t*		patch;	
    patch_t*		realpatch;
    int			x;
    int			x1;
    int			x2;
    int			i;
    short*		collump;
    unsigned int*	colofs;
	
    texture = textures[texnum];

    // Composited texture not created yet.
    texturecomposite[texnum] = 0;
    
    texturecompositesize[texnum] = 0;
    collump = texturecolumnlump[texnum];
    colofs = texturecolumnofs[texnum];
    
    // Now count the number of columns
    //  that are covered by more than one patch.
    // Fill in the lump / offset, so columns
    //  with only a single patch are all done.
    patchcount = (byte *)alloca (texture->width);
    memset (patchcount, 0, texture->width);
    patch = texture->patches;
		
    for (i=0 , patch = texture->patches;
	 i<texture->patchcount;
	 i++, patch++)
    {
	if (!R_PatchValid (patch->patch))	// RDOOM
	    continue;
	realpatch = W_CacheLumpNum (patch->patch, PU_CACHE);
	x1 = patch->originx;
	x2 = x1 + SHORT(realpatch->width);
	
	if (x1 < 0)
	    x = 0;
	else
	    x = x1;

	if (x2 > texture->width)
	    x2 = texture->width;
	for ( ; x<x2 ; x++)
	{
	    column_t*	pc = (column_t *)((byte *)realpatch
					  + LONG(realpatch->columnofs[x-x1]));

	    patchcount[x]++;
	    collump[x] = patch->patch;
	    colofs[x] = LONG(realpatch->columnofs[x-x1])+3;
	    // RDOOM: drawn straight from the patch only if its column is one
	    // post covering the whole texture height; otherwise the drawer
	    // reads past the post (vanilla's "tutti-frutti", which can run
	    // off the end of the lump: Speed of Doom's TILE): composited
	    if (patch->originy > 0 || pc->topdelta != 0
		|| patch->originy + pc->length < texture->height)
		patchcount[x]++;
	}
    }
	
    for (x=0 ; x<texture->width ; x++)
    {
	// RDOOM: a column no (usable) patch covers is a blank composited
	// one, with a note; vanilla returned here and left the rest of the
	// texture's columns pointing at random lumps
	if (!patchcount[x])
	{
	    static int warned;

	    if (warned++ < 10)
		printf ("R_GenerateLookup: column without a patch (%.8s)\n",
			texture->name);
	    patchcount[x] = 2;
	}
	// I_Error ("R_GenerateLookup: column without a patch");
	
	// RDOOM: also every column of a texture taller than 128 rows:
	// drawing straight from a patch reads its column as one post, which
	// vanilla's 128-row wrap kept within the patch; now that textures
	// wrap at their own height, a taller one would read past it
	if (patchcount[x] > 1 || texture->height > 128)
	{
	    // Use the cached block.
	    collump[x] = -1;	
	    colofs[x] = texturecompositesize[texnum];
	    
	    texturecompositesize[texnum] += texture->height;
	}
    }	
}




//
// RDOOM: a texture column in patch format (posts), for see-through middle
// textures. Vanilla took any column as one patch's, so a column where
// patches overlap (composited, no posts) drew garbage or read past the
// cache; Boom-era maps use multi-patch see-through textures. Those
// columns are built here once per texture: the composited pixels, as
// posts over the rows some patch covers (as PrBoom+ does).
//
static byte**		maskedcomposite;	// [numtextures], built on demand
static unsigned**	maskedcolofs;

static void R_GenerateMaskedComposite (int tex)
{
    texture_t*	texture = textures[tex];
    int		h = texture->height, w = texture->width;
    int		x, i, size = 0, n = 0;
    byte*	covered = alloca (h + 1);
    byte*	block;
    byte*	p;

    if (!texturecomposite[tex])
	R_GenerateComposite (tex);
    Z_ChangeTag (texturecomposite[tex], PU_STATIC);

    for (x = 0; x < w; x++)
	if (texturecolumnlump[tex][x] < 0)
	    n++;
    // worst case: a post (4 bytes + 1 pixel) every other row, plus the end
    size = n * (h / 2 + 1) * 5 + n + 8;
    block = Z_Malloc (size, PU_STATIC, 0);
    maskedcolofs[tex] = Z_Malloc (w * sizeof(unsigned), PU_STATIC, 0);
    p = block;

    for (x = 0; x < w; x++)
    {
	texpatch_t*	patch;
	byte*		src;
	int		y;

	if (texturecolumnlump[tex][x] >= 0)
	    continue;
	maskedcolofs[tex][x] = p - block;
	src = texturecomposite[tex] + texturecolumnofs[tex][x];

	// the rows the patches cover in this column
	memset (covered, 0, h);
	for (i = 0, patch = texture->patches; i < texture->patchcount; i++, patch++)
	{
	    patch_t*	realpatch;

	    if (!R_PatchValid (patch->patch))
		continue;
	    realpatch = W_CacheLumpNum (patch->patch, PU_CACHE);
	    int		px = x - patch->originx;
	    column_t*	col;

	    if (px < 0 || px >= SHORT(realpatch->width))
		continue;
	    col = (column_t *)((byte *)realpatch + LONG(realpatch->columnofs[px]));
	    while (col->topdelta != 0xff)
	    {
		int top = patch->originy + col->topdelta;
		int bot = top + col->length;

		if (top < 0)
		    top = 0;
		if (bot > h)
		    bot = h;
		for (y = top; y < bot; y++)
		    covered[y] = 1;
		col = (column_t *)((byte *)col + col->length + 4);
	    }
	}

	// one post per run of covered rows (posts can start up to row 254)
	for (y = 0; y < h && y < 255; )
	{
	    int len;

	    if (!covered[y])
	    {
		y++;
		continue;
	    }
	    for (len = 0; y + len < h && covered[y + len] && len < 255; len++)
		;
	    *p++ = y;
	    *p++ = len;
	    *p++ = src[y];			// pad
	    memcpy (p, src + y, len);
	    p += len;
	    *p++ = src[y + len - 1];		// pad
	    y += len;
	}
	*p++ = 0xff;
    }
    maskedcomposite[tex] = block;
    Z_ChangeTag (texturecomposite[tex], PU_CACHE);
}

column_t* R_GetMaskedColumn (int tex, int col)
{
    col &= texturewidthmask[tex];
    if (texturecolumnlump[tex][col] > 0)
	return (column_t *)(R_GetColumn (tex, col) - 3);

    if (!maskedcomposite)
    {
	maskedcomposite = calloc (numtextures, sizeof(*maskedcomposite));
	maskedcolofs = calloc (numtextures, sizeof(*maskedcolofs));
	if (!maskedcomposite || !maskedcolofs)
	    I_Error ("R_GetMaskedColumn: out of memory");
    }
    if (!maskedcomposite[tex])
	R_GenerateMaskedComposite (tex);
    return (column_t *)(maskedcomposite[tex] + maskedcolofs[tex][col]);
}

//
// R_GetColumn
//
byte*
R_GetColumn
( int		tex,
  int		col )
{
    int		lump;
    int		ofs;
	
    col &= texturewidthmask[tex];
    lump = texturecolumnlump[tex][col];
    ofs = texturecolumnofs[tex][col];
    
    if (lump > 0)
	return (byte *)W_CacheLumpNum(lump,PU_CACHE)+ofs;

    if (!texturecomposite[tex])
	R_GenerateComposite (tex);

    return texturecomposite[tex] + ofs;
}




//
// RDOOM: a wall patch's lump, or -1. A flat with a patch's name (Speed of
// Doom has a TILE and a GATE3 flat besides its patches) isn't taken for
// it: the newest lump of that name outside the flats, as PrBoom+ does.
//
static int R_PatchLump (char* name)
{
    int		fstart = W_CheckNumForName ("F_START");	// (merged: W_Coalesce)
    int		fend = W_CheckNumForName ("F_END");
    int		lump = W_CheckNumForName (name);
    int		l;

    if (fstart < 0 || fend < fstart || lump <= fstart || lump >= fend)
	return lump;
    for (l = numlumps - 1; l >= 0; l--)
	if ((l <= fstart || l >= fend) && !strncasecmp (lumpinfo[l].name, name, 8))
	    return l;
    return lump;
}

//
// R_InitTextures
// Initializes the texture list
//  with the textures from the world map.
//
void R_InitTextures (void)
{
    maptexture_t*	mtexture;
    texture_t*		texture;
    mappatch_t*		mpatch;
    texpatch_t*		patch;

    int			i;
    int			j;

    int*		maptex;
    int*		maptex2;
    int*		maptex1;
    
    char		name[9];
    char*		names;
    char*		name_p;
    
    int*		patchlookup;
    
    int			totalwidth;
    int			nummappatches;
    int			offset;
    int			maxoff;
    int			maxoff2;
    int			numtextures1;
    int			numtextures2;

    int*		directory;
    
    int			temp1;
    int			temp2;
    int			temp3;

    
    // Load the patch names from pnames.lmp.
    name[8] = 0;	
    names = W_CacheLumpName ("PNAMES", PU_STATIC);
    nummappatches = LONG ( *((int *)names) );
    name_p = names+4;
    patchlookup = alloca (nummappatches*sizeof(*patchlookup));
    
    for (i=0 ; i<nummappatches ; i++)
    {
	strncpy (name,name_p+i*8, 8);
	patchlookup[i] = R_PatchLump (name);
    }
    Z_Free (names);
    
    // Load the map texture definitions from textures.lmp.
    // The data is contained in one or two lumps,
    //  TEXTURE1 for shareware, plus TEXTURE2 for commercial.
    maptex = maptex1 = W_CacheLumpName ("TEXTURE1", PU_STATIC);
    numtextures1 = LONG(*maptex);
    maxoff = W_LumpLength (W_GetNumForName ("TEXTURE1"));
    directory = maptex+1;
	
    if (W_CheckNumForName ("TEXTURE2") != -1)
    {
	maptex2 = W_CacheLumpName ("TEXTURE2", PU_STATIC);
	numtextures2 = LONG(*maptex2);
	maxoff2 = W_LumpLength (W_GetNumForName ("TEXTURE2"));
    }
    else
    {
	maptex2 = NULL;
	numtextures2 = 0;
	maxoff2 = 0;
    }
    numtextures = numtextures1 + numtextures2;
	
    textures = Z_Malloc ((numtextures)*sizeof(*textures), PU_STATIC, 0);
    texturecolumnlump = Z_Malloc ((numtextures)*sizeof(*texturecolumnlump), PU_STATIC, 0);
    texturecolumnofs = Z_Malloc ((numtextures)*sizeof(*texturecolumnofs), PU_STATIC, 0);
    texturecomposite = Z_Malloc ((numtextures)*sizeof(*texturecomposite), PU_STATIC, 0);
    texturecompositesize = Z_Malloc ((numtextures)*sizeof(*texturecompositesize), PU_STATIC, 0);
    texturewidthmask = Z_Malloc ((numtextures)*sizeof(*texturewidthmask), PU_STATIC, 0);
    textureheight = Z_Malloc ((numtextures)*sizeof(*textureheight), PU_STATIC, 0);

    totalwidth = 0;
    
    //	Really complex printing shit...
    temp1 = W_GetNumForName ("S_START");  // P_???????
    temp2 = W_GetNumForName ("S_END") - 1;
    temp3 = ((temp2-temp1+63)/64) + ((numtextures+63)/64);
    printf("[");
    for (i = 0; i < temp3; i++)
	printf(" ");
    printf("         ]");
    for (i = 0; i < temp3; i++)
	printf("\x8");
    printf("\x8\x8\x8\x8\x8\x8\x8\x8\x8\x8");	
	
    for (i=0 ; i<numtextures ; i++, directory++)
    {
	if (!(i&63))
	    printf (".");

	if (i == numtextures1)
	{
	    // Start looking in second texture file.
	    maptex = maptex2;
	    maxoff = maxoff2;
	    directory = maptex+1;
	}
		
	offset = LONG(*directory);

	if (offset > maxoff)
	    I_Error ("R_InitTextures: bad texture directory");
	
	mtexture = (maptexture_t *) ( (byte *)maptex + offset);

	texture = textures[i] =
	    Z_Malloc (sizeof(texture_t)
		      + sizeof(texpatch_t)*(SHORT(mtexture->patchcount)-1),
		      PU_STATIC, 0);
	
	texture->width = SHORT(mtexture->width);
	texture->height = SHORT(mtexture->height);
	texture->patchcount = SHORT(mtexture->patchcount);

	memcpy (texture->name, mtexture->name, sizeof(texture->name));
	mpatch = &mtexture->patches[0];
	patch = &texture->patches[0];

	for (j=0 ; j<texture->patchcount ; j++, mpatch++, patch++)
	{
	    patch->originx = SHORT(mpatch->originx);
	    patch->originy = SHORT(mpatch->originy);
	    patch->patch = patchlookup[SHORT(mpatch->patch)];
	    if (patch->patch == -1)
	    {
		I_Error ("R_InitTextures: Missing patch in texture %s",
			 texture->name);
	    }
	}		
	texturecolumnlump[i] = Z_Malloc (texture->width*2, PU_STATIC,0);
	texturecolumnofs[i] = Z_Malloc (texture->width*sizeof(**texturecolumnofs), PU_STATIC,0);

	j = 1;
	while (j*2 <= texture->width)
	    j<<=1;

	texturewidthmask[i] = j-1;
	textureheight[i] = texture->height<<FRACBITS;
		
	totalwidth += texture->width;
    }

    Z_Free (maptex1);
    if (maptex2)
	Z_Free (maptex2);
    
    // Precalculate whatever possible.	
    for (i=0 ; i<numtextures ; i++)
	R_GenerateLookup (i);
    
    // Create translation table for global animation.
    texturetranslation = Z_Malloc ((numtextures+1)*sizeof(*texturetranslation), PU_STATIC, 0);
    
    for (i=0 ; i<numtextures ; i++)
	texturetranslation[i] = i;
    R_InitEpisodeTextures ();
}



//
// RDOOM: textures an episode-only add-on redefines (v2.0.0). SIGIL II
// makes BIGDOOR1, BIGDOOR6, BIGDOOR7 and GRAYPOIS 128 high for its own
// maps: in episodes 1 to 4 their doors hung wrong (the UAC doors lost
// their tops). Such an add-on's definitions count in its own episodes;
// elsewhere, and for textures it doesn't have, the last WAD's that do.
//
typedef struct
{
    int		tex;
    int		handle;		// the WAD
    texture_t*	def;
} texdef_t;

static texdef_t*	texdefs;	// in load order
static int		numtexdefs;

static void R_ReadTexDefs (int lump, int pnames)
{
    byte*	dir = W_CacheLumpNum (lump, PU_STATIC);
    byte*	names = W_CacheLumpNum (pnames, PU_STATIC);
    int		len = W_LumpLength (lump);
    int		n = len >= 4 ? LONG(*(int *)dir) : 0;
    int		numnames = W_LumpLength (pnames) >= 4 ? LONG(*(int *)names) : 0;
    int		i, j, ofs, tex;
    char	name[9];

    if (numnames > (W_LumpLength (pnames) - 4) / 8)
	numnames = (W_LumpLength (pnames) - 4) / 8;
    for (i = 0; i < n && 8 + 4 * i <= len; i++)
    {
	maptexture_t*	m;
	texture_t*	t;
	int		count;

	ofs = LONG(((int *)dir)[1 + i]);
	if (ofs < 0 || ofs > len - (int)sizeof(maptexture_t) + (int)sizeof(mappatch_t))
	    continue;
	m = (maptexture_t *)(dir + ofs);
	count = SHORT(m->patchcount);
	if (count < 1 || SHORT(m->width) < 1 || SHORT(m->height) < 1
	    || ofs + sizeof(maptexture_t) + (count - 1) * sizeof(mappatch_t) > len)
	    continue;
	memcpy (name, m->name, 8);
	name[8] = 0;
	// (a name twice in one directory: the first counts, as in play)
	tex = R_CheckTextureNumForName (name);
	for (j = numtexdefs - 1; j >= 0 && texdefs[j].handle == lumpinfo[lump].handle; j--)
	    if (texdefs[j].tex == tex)
		tex = -1;
	if (tex <= 0)
	    continue;
	t = Z_Malloc (sizeof(texture_t) + sizeof(texpatch_t) * (count - 1), PU_STATIC, 0);
	memset (t, 0, sizeof(texture_t) + sizeof(texpatch_t) * (count - 1));
	memcpy (t->name, m->name, 8);
	t->width = SHORT(m->width);
	t->height = SHORT(m->height);
	t->patchcount = count;
	for (j = 0; j < count; j++)
	{
	    int		p = SHORT(m->patches[j].patch);

	    t->patches[j].originx = SHORT(m->patches[j].originx);
	    t->patches[j].originy = SHORT(m->patches[j].originy);
	    t->patches[j].patch = -1;
	    if (p >= 0 && p < numnames)
	    {
		memcpy (name, names + 4 + 8 * p, 8);
		t->patches[j].patch = R_PatchLump (name);
	    }
	}
	texdefs = realloc (texdefs, (numtexdefs + 1) * sizeof(*texdefs));
	texdefs[numtexdefs].tex = tex;
	texdefs[numtexdefs].handle = lumpinfo[lump].handle;
	texdefs[numtexdefs++].def = t;
    }
    Z_Free (names);
    Z_Free (dir);
}

static boolean R_SameTexture (const texture_t* a, const texture_t* b)
{
    int		i;

    if (a->width != b->width || a->height != b->height || a->patchcount != b->patchcount)
	return false;
    for (i = 0; i < a->patchcount; i++)
	if (a->patches[i].originx != b->patches[i].originx
	    || a->patches[i].originy != b->patches[i].originy
	    || a->patches[i].patch != b->patches[i].patch)
	    return false;
    return true;
}

static void R_InitEpisodeTextures (void)
{
    int		i, k, l, pnames;
    boolean	scoped = false;

    for (k = 1; k <= 2; k++)
	if ((l = W_CheckNumForName (k == 1 ? "TEXTURE1" : "TEXTURE2")) >= 0)
	    scoped |= !P_WadCounts (lumpinfo[l].handle, 0);
    if (!scoped)
	return;		// (nearly always)
    for (i = 0; i < numlumps; i++)
	if (!strncasecmp (lumpinfo[i].name, "TEXTURE1", 8)
	    || !strncasecmp (lumpinfo[i].name, "TEXTURE2", 8))
	{
	    // (its own PNAMES, else the one before it)
	    pnames = -1;
	    for (l = 0; l < numlumps; l++)
		if (!strncasecmp (lumpinfo[l].name, "PNAMES", 8)
		    && (l < i || lumpinfo[l].handle == lumpinfo[i].handle))
		    pnames = l;
	    if (pnames >= 0)
		R_ReadTexDefs (i, pnames);
	}
}

void R_SetEpisodeTextures (int episode)
{
    int		i, j, n = 0;

    for (i = 0; i < numtexdefs; i++)
    {
	texture_t*	t = texdefs[i].def;
	int		tex = texdefs[i].tex;

	if (!P_WadCounts (texdefs[i].handle, episode))
	    continue;
	for (j = i + 1; j < numtexdefs; j++)
	    if (texdefs[j].tex == tex && P_WadCounts (texdefs[j].handle, episode))
		break;
	if (j < numtexdefs || R_SameTexture (t, textures[tex]))
	    continue;		// (a later one counts; or it's in use)

	if (texturecomposite[tex])
	    Z_Free (texturecomposite[tex]);
	Z_Free (texturecolumnlump[tex]);
	Z_Free (texturecolumnofs[tex]);
	textures[tex] = t;
	texturecolumnlump[tex] = Z_Malloc (t->width*sizeof(**texturecolumnlump), PU_STATIC,0);
	texturecolumnofs[tex] = Z_Malloc (t->width*sizeof(**texturecolumnofs), PU_STATIC,0);
	for (j = 1; j*2 <= t->width; j <<= 1)
	    ;
	texturewidthmask[tex] = j - 1;
	textureheight[tex] = t->height << FRACBITS;
	R_GenerateLookup (tex);
	n++;
    }
    if (n)
	printf ("R_SetEpisodeTextures: %d texture%s as episode %d has %s\n", n,
		n == 1 ? "" : "s", episode, n == 1 ? "it" : "them");
}


//
// R_InitFlats
//
void R_InitFlats (void)
{
    int		i;
	
    firstflat = W_GetNumForName ("F_START") + 1;
    lastflat = W_GetNumForName ("F_END") - 1;
    numflats = lastflat - firstflat + 1;
	
    // Create translation table for global animation.
    flattranslation = Z_Malloc ((numflats+1)*sizeof(*flattranslation), PU_STATIC, 0);
    
    for (i=0 ; i<numflats ; i++)
	flattranslation[i] = i;
}


//
// R_InitSpriteLumps
// Finds the width and hoffset of all sprites in the wad,
//  so the sprite does not need to be cached completely
//  just for having the header info ready during rendering.
//
void R_InitSpriteLumps (void)
{
    int		i;
    patch_t	*patch;
	
    firstspritelump = W_GetNumForName ("S_START") + 1;
    lastspritelump = W_GetNumForName ("S_END") - 1;
    
    numspritelumps = lastspritelump - firstspritelump + 1;
    spritewidth = Z_Malloc ((numspritelumps)*sizeof(*spritewidth), PU_STATIC, 0);
    spriteoffset = Z_Malloc ((numspritelumps)*sizeof(*spriteoffset), PU_STATIC, 0);
    spritetopoffset = Z_Malloc ((numspritelumps)*sizeof(*spritetopoffset), PU_STATIC, 0);
	
    for (i=0 ; i< numspritelumps ; i++)
    {
	if (!(i&63))
	    printf (".");

	patch = W_CacheLumpNum (firstspritelump+i, PU_CACHE);
	spritewidth[i] = SHORT(patch->width)<<FRACBITS;
	spriteoffset[i] = SHORT(patch->leftoffset)<<FRACBITS;
	spritetopoffset[i] = SHORT(patch->topoffset)<<FRACBITS;
    }
}



//
// R_InitColormaps
//
//
// RDOOM: Boom's extra colormaps (killough 4/4/98): the lumps between
// C_START and C_END markers, used by type 242 lines (water and the like
// tinting the view). Number 0 is COLORMAP.
//
int		numcolormaps = 1;
lighttable_t**	colormaplist;			// [numcolormaps]
static int*	colormaplumps;			// [numcolormaps]: lump, or -1
lighttable_t*	fullcolormap;			// the one in use

static lighttable_t* R_LoadColormap (int lump)
{
    // 256-byte aligned, all 34 maps even if the lump is short
    int		length = W_LumpLength (lump);
    byte*	p = Z_Malloc (34*256 + 255, PU_STATIC, 0);

    p = (byte *)(((intptr_t)p + 255) & ~(intptr_t)0xff);
    memset (p, 0, 34*256);
    if (length > 34*256)
	length = 34*256;
    memcpy (p, W_CacheLumpNum (lump, PU_CACHE), length);
    return p;
}

void R_InitColormaps (void)
{
    int	lump, length, i, in = 0, n = 0;
    
    // Load in the light tables, 
    //  256 byte align tables.
    lump = W_GetNumForName("COLORMAP"); 
    length = W_LumpLength (lump) + 255; 
    colormaps = Z_Malloc (length, PU_STATIC, 0); 
    colormaps = (byte *)( ((intptr_t)colormaps + 255)&~(intptr_t)0xff); 
    W_ReadLump (lump,colormaps); 
    fullcolormap = colormaps;

    // RDOOM: Boom's, from every WAD's C_START/C_END range
    for (i = 0; i < numlumps; i++)
	if (!strncasecmp (lumpinfo[i].name, "C_START", 8))
	    in = 1;
	else if (!strncasecmp (lumpinfo[i].name, "C_END", 8))
	    in = 0;
	else if (in && lumpinfo[i].size >= 256)
	    n++;
    colormaplist = malloc ((n + 1) * sizeof(*colormaplist));
    colormaplumps = malloc ((n + 1) * sizeof(*colormaplumps));
    if (!colormaplist || !colormaplumps)
	I_Error ("R_InitColormaps: out of memory");
    colormaplist[0] = colormaps;
    colormaplumps[0] = -1;
    for (i = 0, in = 0; i < numlumps; i++)
	if (!strncasecmp (lumpinfo[i].name, "C_START", 8))
	    in = 1;
	else if (!strncasecmp (lumpinfo[i].name, "C_END", 8))
	    in = 0;
	else if (in && lumpinfo[i].size >= 256)
	{
	    colormaplumps[numcolormaps] = i;
	    colormaplist[numcolormaps++] = R_LoadColormap (i);
	}
}

//
// RDOOM: a colormap's number (Boom's R_ColormapNumForName), -1 if none
//
int R_ColormapNumForName (const char* name)
{
    int		i;

    if (!strncasecmp (name, "COLORMAP", 8))
	return 0;
    for (i = numcolormaps - 1; i > 0; i--)	// newest first
	if (!strncasecmp (lumpinfo[colormaplumps[i]].name, name, 8))
	    return i;
    return -1;
}



//
// R_InitData
// Locates all the lumps
//  that will be used by all views
// Must be called after W_Init.
//
void R_InitData (void)
{
    R_InitTextures ();
    printf ("\nInitTextures");
    R_InitFlats ();
    printf ("\nInitFlats");
    R_InitSpriteLumps ();
    printf ("\nInitSprites");
    R_InitColormaps ();
    printf ("\nInitColormaps");
}



//
// RDOOM: a flat's number, or -1 (no warning)
//
int R_CheckFlatNumForName (const char* name)
{
    int		i;

    for (i = lastflat; i >= firstflat; i--)
	if (!strncasecmp (lumpinfo[i].name, name, 8))
	    return i - firstflat;
    return -1;
}

//
// R_FlatNumForName
// Retrieval, get a flat number for a flat name.
//
int R_FlatNumForName (char* name)
{
    int		i;
    char	namet[9];

    // RDOOM: looked up among the flats only (newest first), so a patch or
    // sound with a flat's name can't be taken for it
    for (i = lastflat; i >= firstflat; i--)
	if (!strncasecmp (lumpinfo[i].name, name, 8))
	    break;

    // RDOOM: a missing (or non-flat) name draws the first flat, with a
    // warning, as limit-removing ports do (vanilla quit; add-on maps can
    // name flats from a texture pack the author had loaded)
    if (i < firstflat || i > lastflat)
    {
	namet[8] = 0;
	memcpy (namet, name,8);
	printf ("R_FlatNumForName: %s not found\n", namet);
	return 0;
    }
    return i - firstflat;
}




//
// R_CheckTextureNumForName
// Check whether texture is available.
// Filter out NoTexture indicator.
//
int	R_CheckTextureNumForName (char *name)
{
    int		i;

    // "NoTexture" marker.
    if (name[0] == '-')		
	return 0;
		
    for (i=0 ; i<numtextures ; i++)
	if (!strncasecmp (textures[i]->name, name, 8) )
	    return i;
		
    return -1;
}



//
// R_TextureNumForName
// Calls R_CheckTextureNumForName,
//  aborts with error message.
//
int	R_TextureNumForName (char* name)
{
    int		i;
	
    i = R_CheckTextureNumForName (name);

    // RDOOM: a missing texture is "no texture", with a warning (vanilla
    // quit; Deus Vult's MAP05 names one its WAD doesn't define)
    if (i==-1)
    {
	printf ("R_TextureNumForName: %.8s not found\n", name);
	return 0;
    }
    return i;
}




//
// R_PrecacheLevel
// Preloads all relevant graphics for the level.
//
int		flatmemory;
int		texturememory;
int		spritememory;

void R_PrecacheLevel (void)
{
    char*		flatpresent;
    char*		texturepresent;
    char*		spritepresent;

    int			i;
    int			j;
    int			k;
    int			lump;
    
    texture_t*		texture;
    thinker_t*		th;
    spriteframe_t*	sf;

    if (demoplayback)
	return;
    
    // Precache flats.
    flatpresent = alloca(numflats);
    memset (flatpresent,0,numflats);	

    for (i=0 ; i<numsectors ; i++)
    {
	flatpresent[sectors[i].floorpic] = 1;
	flatpresent[sectors[i].ceilingpic] = 1;
    }
    P_PrecacheAnims (flatpresent, NULL);	// RDOOM: every frame
	
    flatmemory = 0;

    for (i=0 ; i<numflats ; i++)
    {
	if (flatpresent[i])
	{
	    lump = firstflat + i;
	    flatmemory += lumpinfo[lump].size;
	    W_CacheLumpNum(lump, PU_CACHE);
	}
    }
    
    // Precache textures.
    texturepresent = alloca(numtextures);
    memset (texturepresent,0, numtextures);
	
    for (i=0 ; i<numsides ; i++)
    {
	texturepresent[sides[i].toptexture] = 1;
	texturepresent[sides[i].midtexture] = 1;
	texturepresent[sides[i].bottomtexture] = 1;
    }

    // RDOOM: animation frames and the other half of switches too
    P_PrecacheAnims (NULL, texturepresent);
    P_PrecacheSwitches (texturepresent);

    // Sky texture is always present.
    // Note that F_SKY1 is the name used to
    //  indicate a sky floor/ceiling as a flat,
    //  while the sky texture is stored like
    //  a wall texture, with an episode dependend
    //  name.
    texturepresent[skytexture] = 1;
	
    texturememory = 0;
    for (i=0 ; i<numtextures ; i++)
    {
	if (!texturepresent[i])
	    continue;

	texture = textures[i];
	
	for (j=0 ; j<texture->patchcount ; j++)
	{
	    lump = texture->patches[j].patch;
	    texturememory += lumpinfo[lump].size;
	    W_CacheLumpNum(lump , PU_CACHE);
	}
	// RDOOM: and the composite, if it has columns of several patches
	// (built now, not mid-play the first time the wall is seen)
	for (j=0 ; j<texture->width ; j++)
	    if (texturecolumnlump[i][j] <= 0)
	    {
		if (!texturecomposite[i])
		    R_GenerateComposite (i);
		break;
	    }
    }
    
    // Precache sprites.
    spritepresent = alloca(numsprites);
    memset (spritepresent,0, numsprites);
	
    for (th = thinkercap.next ; th != &thinkercap ; th=th->next)
    {
	if (th->function.acp1 == (actionf_p1)P_MobjThinker)
	    spritepresent[((mobj_t *)th)->sprite] = 1;
    }
	
    spritememory = 0;
    for (i=0 ; i<numsprites ; i++)
    {
	if (!spritepresent[i])
	    continue;

	for (j=0 ; j<sprites[i].numframes ; j++)
	{
	    sf = &sprites[i].spriteframes[j];
	    for (k=0 ; k<8 ; k++)
	    {
		if (sf->lump[k] < 0)
		    continue;	// RDOOM: a frame with no pictures
		lump = firstspritelump + sf->lump[k];
		spritememory += lumpinfo[lump].size;
		W_CacheLumpNum(lump , PU_CACHE);
	    }
	}
    }
}





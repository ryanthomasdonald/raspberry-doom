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
//	Mission begin melt/wipe screen special effect.
//
//-----------------------------------------------------------------------------


static const char rcsid[] = "$Id: f_wipe.c,v 1.2 1997/02/03 22:45:09 b1 Exp $";



#include "z_zone.h"
#include "i_video.h"
#include "v_video.h"
#include "m_random.h"

#include "doomdef.h"

#include "f_wipe.h"

//
//                       SCREEN WIPE PACKAGE
//

// when zero, stop the wipe
static boolean	go = 0;

static byte*	wipe_scr_start;
static byte*	wipe_scr_end;
static byte*	wipe_scr;


void
wipe_shittyColMajorXform
( short*	array,
  int		width,
  int		height )
{
    int		x;
    int		y;
    short*	dest;

    dest = (short*) Z_Malloc(width*height*2, PU_STATIC, 0);

    for(y=0;y<height;y++)
	for(x=0;x<width;x++)
	    dest[x*height+y] = array[y*width+x];

    memcpy(array, dest, width*height*2);

    Z_Free(dest);

}

int
wipe_initColorXForm
( int	width,
  int	height,
  int	ticks )
{
    memcpy(wipe_scr, wipe_scr_start, width*height);
    return 0;
}

int
wipe_doColorXForm
( int	width,
  int	height,
  int	ticks )
{
    boolean	changed;
    byte*	w;
    byte*	e;
    int		newval;

    changed = false;
    w = wipe_scr;
    e = wipe_scr_end;
    
    while (w!=wipe_scr+width*height)
    {
	if (*w != *e)
	{
	    if (*w > *e)
	    {
		newval = *w - ticks;
		if (newval < *e)
		    *w = *e;
		else
		    *w = newval;
		changed = true;
	    }
	    else if (*w < *e)
	    {
		newval = *w + ticks;
		if (newval > *e)
		    *w = *e;
		else
		    *w = newval;
		changed = true;
	    }
	}
	w++;
	e++;
    }

    return !changed;

}

int
wipe_exitColorXForm
( int	width,
  int	height,
  int	ticks )
{
    return 0;
}


static int*	y;

int
wipe_initMelt
( int	width,
  int	height,
  int	ticks )
{
    int i, r;
    
    // copy start screen to main screen
    memcpy(wipe_scr, wipe_scr_start, width*height);
    
    // RDOOM: hi-res runs the melt on DOOM's own 320x200 grid (the same
    // columns, speed and random start) and draws it scaled, row-major
    // (wipe_MeltFrame); the screens stay as they are
    if (hires)
	width = ORIGWIDTH;
    else
    {
    // makes this wipe faster (in theory)
    // to have stuff in column-major format
    wipe_shittyColMajorXform((short*)wipe_scr_start, width/2, height);
    wipe_shittyColMajorXform((short*)wipe_scr_end, width/2, height);
    }
    
    // setup initial column positions
    // (y<0 => not ready to scroll yet)
    y = (int *) Z_Malloc(width*sizeof(int), PU_STATIC, 0);
    y[0] = -(M_Random()%16);
    for (i=1;i<width;i++)
    {
	r = (M_Random()%3) - 1;
	y[i] = y[i-1] + r;
	if (y[i] > 0) y[i] = 0;
	else if (y[i] == -16) y[i] = -15;
    }

    return 0;
}

int
wipe_doMelt
( int	width,
  int	height,
  int	ticks )
{
    int		i;
    int		j;
    int		dy;
    int		idx;
    
    short*	s;
    short*	d;
    boolean	done = true;

    // RDOOM: hi-res: the melt's steps only, on the 320x200 grid (drawn by
    // wipe_MeltFrame)
    if (hires)
    {
	width = ORIGWIDTH/2;
	height = ORIGHEIGHT;
	while (ticks--)
	    for (i=0;i<width;i++)
	    {
		if (y[i]<0)
		{
		    y[i]++; done = false;
		}
		else if (y[i] < height)
		{
		    dy = (y[i] < 16) ? y[i]+1 : 8;
		    if (y[i]+dy >= height) dy = height - y[i];
		    y[i] += dy;
		    done = false;
		}
	    }
	return done;
    }

    width/=2;

    while (ticks--)
    {
	for (i=0;i<width;i++)
	{
	    if (y[i]<0)
	    {
		y[i]++; done = false;
	    }
	    else if (y[i] < height)
	    {
		dy = (y[i] < 16) ? y[i]+1 : 8;
		if (y[i]+dy >= height) dy = height - y[i];
		s = &((short *)wipe_scr_end)[i*height+y[i]];
		d = &((short *)wipe_scr)[y[i]*width+i];
		idx = 0;
		for (j=dy;j;j--)
		{
		    d[idx] = *(s++);
		    idx += width;
		}
		y[i] += dy;
		s = &((short *)wipe_scr_start)[i*height];
		d = &((short *)wipe_scr)[y[i]*width+i];
		idx = 0;
		for (j=height-y[i];j;j--)
		{
		    d[idx] = *(s++);
		    idx += width;
		}
		done = false;
	    }
	}
    }

    return done;

}

//
// RDOOM: hi-res: the 320x200 melt drawn into the 640x400 buffer. Each of
// its 160 columns is 4 pixels wide here, and its drop (in 320x200 rows,
// interpolated to the frame) counts twice.
//
static void MeltFrameHires (int width, fixed_t frac)
{
    int		i, r, x, y0, y1, yy, dy;
    const int	h = ORIGHEIGHT, rows = ORIGHEIGHT << 1;

    for (i = 0 ; i < ORIGWIDTH/2 ; i++)
    {
	y0 = y[i] < 0 ? 0 : y[i];
	if (y[i] < 0)
	    y1 = 0;
	else if (y[i] < h)
	{
	    dy = (y[i] < 16) ? y[i]+1 : 8;
	    y1 = y[i] + dy < h ? y[i] + dy : h;
	}
	else
	    y1 = h;
	yy = (y0 << 1) + (int)(((long long)((y1 - y0) << 1) * frac) >> FRACBITS);
	x = i * 4;
	for (r = 0 ; r < yy ; r++)
	    memcpy (wipe_scr + r*width + x, wipe_scr_end + r*width + x, 4);
	for ( ; r < rows ; r++)
	    memcpy (wipe_scr + r*width + x, wipe_scr_start + (r-yy)*width + x, 4);
    }
}

//
// RDOOM: the melt between two tics, for drawing at the display's rate.
// Each column of the picture is the end screen's top rows over the start
// screen pushed down (what wipe_doMelt builds a step at a time); here a
// column's drop is interpolated between where it is after the last tic and
// where the next tic will put it. Drawing only: the melt itself (its
// random start, its speed, when it ends) is unchanged.
//
void
wipe_MeltFrame
( int		width,
  int		height,
  fixed_t	frac )
{
    int		i, r, y0, y1, yy, dy;
    short*	d;
    short*	e;
    short*	s;

    if (!go || !y)
	return;
    if (hires)
    {
	MeltFrameHires (width, frac);
	return;
    }
    width /= 2;
    for (i = 0 ; i < width ; i++)
    {
	y0 = y[i] < 0 ? 0 : y[i];
	if (y[i] < 0)
	    y1 = 0;			// still waiting to start
	else if (y[i] < height)
	{
	    dy = (y[i] < 16) ? y[i]+1 : 8;
	    y1 = y[i] + dy < height ? y[i] + dy : height;
	}
	else
	    y1 = height;
	yy = y0 + (int)(((long long)(y1 - y0) * frac) >> FRACBITS);
	d = &((short *)wipe_scr)[i];
	e = &((short *)wipe_scr_end)[i*height];
	s = &((short *)wipe_scr_start)[i*height];
	for (r = 0 ; r < yy ; r++)
	    d[r*width] = e[r];
	for ( ; r < height ; r++)
	    d[r*width] = s[r-yy];
    }
}

int
wipe_exitMelt
( int	width,
  int	height,
  int	ticks )
{
    Z_Free(y);
    y = NULL;
    if (hires)		// RDOOM: (the hi-res melt only drew in-between frames)
	memcpy (wipe_scr, wipe_scr_end, width*height);
    return 0;
}

int
wipe_StartScreen
( int	x,
  int	y,
  int	width,
  int	height )
{
    wipe_scr_start = screens[2];
    I_ReadScreen(wipe_scr_start);
    return 0;
}

int
wipe_EndScreen
( int	x,
  int	y,
  int	width,
  int	height )
{
    wipe_scr_end = screens[3];
    I_ReadScreen(wipe_scr_end);
    V_DrawBlock(x, y, 0, width, height, wipe_scr_start); // restore start scr.
    return 0;
}

int
wipe_ScreenWipe
( int	wipeno,
  int	x,
  int	y,
  int	width,
  int	height,
  int	ticks )
{
    int rc;
    static int (*wipes[])(int, int, int) =
    {
	wipe_initColorXForm, wipe_doColorXForm, wipe_exitColorXForm,
	wipe_initMelt, wipe_doMelt, wipe_exitMelt
    };

    void V_MarkRect(int, int, int, int);

    // initial stuff
    if (!go)
    {
	go = 1;
	// wipe_scr = (byte *) Z_Malloc(width*height, PU_STATIC, 0); // DEBUG
	wipe_scr = screens[0];
	(*wipes[wipeno*3])(width, height, ticks);
    }

    // do a piece of wipe-in
    V_MarkRect(0, 0, width, height);
    rc = (*wipes[wipeno*3+1])(width, height, ticks);
    //  V_DrawBlock(x, y, 0, width, height, wipe_scr); // DEBUG

    // final stuff
    if (rc)
    {
	go = 0;
	(*wipes[wipeno*3+2])(width, height, ticks);
    }

    return !go;

}

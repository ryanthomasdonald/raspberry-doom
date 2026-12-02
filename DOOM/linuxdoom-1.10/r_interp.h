// Emacs style mode select   -*- C++ -*-
//-----------------------------------------------------------------------------
//
// DESCRIPTION:
//	RDOOM: frame interpolation ("uncapped" framerate).
//
//	The game still runs at 35 tics per second. When frames are drawn
//	more often than that (e.g. at 60 Hz), each frame shows the world part
//	of the way between the previous tic and the current one.
//
//-----------------------------------------------------------------------------

#ifndef __R_INTERP__
#define __R_INTERP__

#include "doomtype.h"
#include "m_fixed.h"

// Config "uncapped" / RDOOM_UNCAPPED: 1 = draw every display refresh,
// interpolating between tics; 0 = classic, one frame per tic (35 FPS).
extern int	uncapped;

// Called at the start of every game tic that actually runs the world
// (from P_Ticker): remember where everything is.
void R_InterpSnapshot (void);

// Called when a level is (re)started or a game is loaded: there is no
// previous tic to interpolate from until the next snapshot.
void R_InterpReset (void);

// Bracket the drawing of one frame. R_InterpBegin moves things to their
// interpolated positions (frac: 0 = previous tic, FRACUNIT = current);
// R_InterpEnd restores the real values. Game code must not run between
// the two.
void R_InterpBegin (fixed_t frac);
void R_InterpEnd (void);

#endif

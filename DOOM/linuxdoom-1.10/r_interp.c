// Emacs style mode select   -*- C++ -*-
//-----------------------------------------------------------------------------
//
// DESCRIPTION:
//	RDOOM: frame interpolation ("uncapped" framerate). See r_interp.h.
//
//	How it works: at the start of each tic, R_InterpSnapshot() copies the
//	current position of every thing, the floor/ceiling height of every
//	sector, the player's view height and the weapon sprite offsets into
//	the old* fields. To draw a frame, R_InterpBegin() temporarily replaces
//	the live values with old + (new - old) * frac, the renderer draws as
//	usual, and R_InterpEnd() puts the live values back. The simulation
//	itself never sees an interpolated value, so gameplay, demos and
//	savegames are exactly as in the original.
//
//	Big jumps (teleports, respawns) are not interpolated: they snap.
//
//-----------------------------------------------------------------------------

#include <stdlib.h>
#include <math.h>
#include <string.h>

#include "doomdef.h"
#include "doomstat.h"
#include "d_player.h"
#include "p_local.h"
#include "r_state.h"
#include "i_system.h"
#include "r_interp.h"

int		uncapped = 1;
boolean		r_mouseturn;
int		r_mouseapplied;

// Anything that moved further than this in one tic jumped (teleport,
// respawn, level start) and is shown at its new position immediately.
#define SNAPDIST	(128*FRACUNIT)

static boolean	snapshot_valid;		// old* values belong to this level
static int	snapshot_leveltime;	// leveltime when they were taken

// RDOOM: the console player's position a tic before its old one, for
// drawing its path between tics as a curve (Curve, below)
static mobj_t*	prevmo;
static fixed_t	prevx, prevy;
static int	prevtime = -1;		// leveltime it belongs to

// Live values saved by R_InterpBegin, restored by R_InterpEnd.
typedef struct
{
    mobj_t*	mo;
    fixed_t	x, y, z;
    angle_t	angle;
} savedmobj_t;

static savedmobj_t*	savedmobjs;
static int		numsavedmobjs;
static int		maxsavedmobjs;

static fixed_t*		savedsectors;	// floor, ceiling pairs
static int		numsavedsectors;
static int		maxsavedsectors;

// Scrolling walls and flats (Boom's scrollers, and vanilla's line type
// 48, all T_Scroll thinkers now): the surfaces they move, each once.
typedef struct
{
    int		kind;		// sc_side, sc_floor or sc_ceiling
    int		index;		// side or sector
    fixed_t	x, y;		// live offsets, while drawing
} scrolled_t;

static scrolled_t*	scrolled;
static int		numscrolled;
static int		maxscrolled;
static int*		scrollmark;	// per side, then per sector: serial
static int		maxscrollmark;
static int		scrollserial;

static void AddScrolled (int kind, int index)
{
    int		m = kind == sc_side ? index : numsides + index * 2 + (kind == sc_ceiling);

    if (m >= maxscrollmark)
	return;
    if (scrollmark[m] == scrollserial)
	return;				// already listed
    scrollmark[m] = scrollserial;
    if (numscrolled == maxscrolled)
    {
	maxscrolled = maxscrolled ? maxscrolled * 2 : 64;
	scrolled = realloc (scrolled, maxscrolled * sizeof(*scrolled));
	if (!scrolled)
	    I_Error ("R_InterpSnapshot: out of memory");
    }
    scrolled[numscrolled].kind = kind;
    scrolled[numscrolled].index = index;
    numscrolled++;
    if (kind == sc_side)
    {
	sides[index].oldtextureoffset = sides[index].textureoffset;
	sides[index].oldrowoffset = sides[index].rowoffset;
    }
    else if (kind == sc_floor)
    {
	sectors[index].oldfloor_xoffs = sectors[index].floor_xoffs;
	sectors[index].oldfloor_yoffs = sectors[index].floor_yoffs;
    }
    else
    {
	sectors[index].oldceiling_xoffs = sectors[index].ceiling_xoffs;
	sectors[index].oldceiling_yoffs = sectors[index].ceiling_yoffs;
    }
}

static fixed_t		savedviewz[MAXPLAYERS];
static fixed_t		savedpsp[MAXPLAYERS][NUMPSPRITES][2];
static boolean		active;


static inline fixed_t Lerp (fixed_t old, fixed_t cur, fixed_t frac)
{
    return old + FixedMul (cur - old, frac);
}

static inline angle_t LerpAngle (angle_t old, angle_t cur, fixed_t frac)
{
    // Go the short way round: the difference as a signed 32-bit angle.
    int diff = (int)(cur - old);
    return old + (angle_t)(int)(((long long)diff * frac) >> FRACBITS);
}

static inline boolean Jumped (fixed_t old, fixed_t cur)
{
    return abs (cur - old) > SNAPDIST;
}

//
// RDOOM: the console player's position between tics, on a curve. The game
// moves things in straight steps, one a tic; drawn as straight lines, the
// path of a player turning while moving (strafe turning above all) bends
// at every tic, 35 times a second, which shows at 60 frames a second as a
// faint stutter in the view. Drawn instead as a cubic (Hermite) through
// the tics' positions, with the direction at each estimated from the
// steps either side (the next one extrapolated: steady turning bends the
// same way every tic), the bends join smoothly. It passes through every
// tic's real position and strays from the straight line by a fraction of
// a unit. Not when the last two steps differ much (stopping, a sharp turn,
// a bump): there the straight line is truer.
//
static void Curve (mobj_t* mo, fixed_t frac)
{
    double	ax = mo->oldx, ay = mo->oldy;		// this tic's start
    double	d1x = mo->x - ax, d1y = mo->y - ay;	// its step
    double	d0x = ax - prevx, d0y = ay - prevy;	// the step before
    double	l0 = sqrt (d0x * d0x + d0y * d0y);
    double	l1 = sqrt (d1x * d1x + d1y * d1y);
    double	t = frac / (double)FRACUNIT, t2 = t * t, t3 = t2 * t;
    double	m0x, m0y, m1x, m1y, x, y;

    if (l0 < FRACUNIT || l1 < FRACUNIT
	|| (d0x * d1x + d0y * d1y) < 0.8 * l0 * l1	// more than ~37 degrees
	|| fabs (l1 - l0) > 0.5 * l1)
    {
	mo->x = Lerp (mo->oldx, mo->x, frac);
	mo->y = Lerp (mo->oldy, mo->y, frac);
	return;
    }
    // directions at the start (between the two steps) and the end (the
    // next step guessed as this one turned as much again)
    m0x = (d0x + d1x) / 2;
    m0y = (d0y + d1y) / 2;
    m1x = (3 * d1x - d0x) / 2;
    m1y = (3 * d1y - d0y) / 2;
    x = (2 * t3 - 3 * t2 + 1) * ax + (t3 - 2 * t2 + t) * m0x
	+ (-2 * t3 + 3 * t2) * (ax + d1x) + (t3 - t2) * m1x;
    y = (2 * t3 - 3 * t2 + 1) * ay + (t3 - 2 * t2 + t) * m0y
	+ (-2 * t3 + 3 * t2) * (ay + d1y) + (t3 - t2) * m1y;
    mo->x = (fixed_t)x;
    mo->y = (fixed_t)y;
}


//
// The console player's view angle with per-frame mouse turning. Turning
// with the mouse shows at once, in every frame: the last tic's turn minus
// its mouse part is interpolated as usual (keyboard turning stays smooth),
// then the mouse part is added whole, and so is everything the mouse has
// turned since (in ticcmds built but not yet run, and still being
// collected). When the next tic runs it turns the player by exactly that
// much, so nothing jumps. The game itself only ever sees the ticcmds:
// demos, savegames and netgames are unaffected.
//
static angle_t MouseAngle (player_t* pl, fixed_t frac)
{
    mobj_t*	mo = pl->mo;
    angle_t	applied = (angle_t)r_mouseapplied << 16;
    angle_t	a = LerpAngle (mo->oldangle, mo->angle - applied, frac) + applied;
    int		t, pending = 0;

    // only if the next tic will turn the player (not while dead, or
    // frozen for a moment after a teleport)
    if (pl->playerstate != PST_LIVE || mo->reactiontime)
	return a;
    for (t = gametic ; t < maketic ; t++)
	pending += mouseturn[t % BACKUPTICS];
    pending += G_PendingMouseTurn ();
    return a + ((angle_t)pending << 16);
}


//
// RDOOM: a thing that just teleported (Boom's silent teleporters can
// move it a short way) is drawn at its new place at once
//
void R_InterpSnapMobj (mobj_t* mo)
{
    mo->oldx = mo->x;
    mo->oldy = mo->y;
    mo->oldz = mo->z;
    mo->oldangle = mo->angle;
    if (mo->player && mo->player->mo == mo)
	mo->player->oldviewz = mo->player->viewz;
}


void R_InterpReset (void)
{
    snapshot_valid = false;
}


void R_InterpSnapshot (void)
{
    thinker_t*	th;
    int		i, p, s;

    // the scrolled surfaces (marks: one per side, two per sector)
    if (numsides + numsectors * 2 > maxscrollmark)
    {
	maxscrollmark = numsides + numsectors * 2;
	scrollmark = realloc (scrollmark, maxscrollmark * sizeof(*scrollmark));
	if (!scrollmark)
	    I_Error ("R_InterpSnapshot: out of memory");
	memset (scrollmark, 0, maxscrollmark * sizeof(*scrollmark));
    }
    scrollserial++;
    numscrolled = 0;

    // see-through doors on their way up (p_spec.c): their sides, as
    // scrolling walls
    {
	int	n, k, j;
	line_t**	l = P_SeeThruDoors_List (&n);

	for (k = 0 ; k < n ; k++)
	    if (!(l[k]->flags & ML_BLOCKING))
		for (j = 0 ; j < 2 ; j++)
		    if (l[k]->sidenum[j] != -1 && sides[l[k]->sidenum[j]].midtexture)
			AddScrolled (sc_side, l[k]->sidenum[j]);
    }

    for (th = thinkercap.next ; th != &thinkercap ; th = th->next)
    {
	if (th->function.acp1 == (actionf_p1) T_Scroll)
	{
	    scroll_t* sc = (scroll_t *) th;
	    if (sc->type == sc_side || sc->type == sc_floor
		|| sc->type == sc_ceiling)
		AddScrolled (sc->type, sc->affectee);
	    continue;
	}
	if (th->function.acp1 != (actionf_p1) P_MobjThinker)
	    continue;
	mobj_t* mo = (mobj_t *) th;
	if (mo == players[consoleplayer].mo)
	{
	    // (the start of the tic before this one, if there was one)
	    prevtime = (prevmo == mo && snapshot_valid
			&& snapshot_leveltime == leveltime - 1) ? leveltime - 1 : -1;
	    prevmo = mo;
	    prevx = mo->oldx;
	    prevy = mo->oldy;
	}
	mo->oldx = mo->x;
	mo->oldy = mo->y;
	mo->oldz = mo->z;
	mo->oldangle = mo->angle;
    }

    for (i = 0 ; i < numsectors ; i++)
    {
	sectors[i].oldfloorheight = sectors[i].floorheight;
	sectors[i].oldceilingheight = sectors[i].ceilingheight;
    }

    for (p = 0 ; p < MAXPLAYERS ; p++)
    {
	if (!playeringame[p])
	    continue;
	players[p].oldviewz = players[p].viewz;
	for (s = 0 ; s < NUMPSPRITES ; s++)
	{
	    players[p].oldpsp_sx[s] = players[p].psprites[s].sx;
	    players[p].oldpsp_sy[s] = players[p].psprites[s].sy;
	}
    }

    snapshot_valid = true;
    snapshot_leveltime = leveltime;
}


void R_InterpBegin (fixed_t frac)
{
    thinker_t*	th;
    int		i, p, s;

    active = false;
    // Only when the snapshot is from the start of the tic just run, and
    // not on a level's first tic: that snapshot was taken before the
    // player was set up (viewz is still a placeholder at floor level and
    // the weapon sprite still holds the previous level's position), which
    // made the view rise from the floor as the level appeared.
    if (!snapshot_valid || snapshot_leveltime != leveltime - 1
	|| snapshot_leveltime == 0 || frac >= FRACUNIT)
	return;
    if (frac < 0)
	frac = 0;
    active = true;

    // things
    numsavedmobjs = 0;
    for (th = thinkercap.next ; th != &thinkercap ; th = th->next)
    {
	if (th->function.acp1 != (actionf_p1) P_MobjThinker)
	    continue;
	mobj_t* mo = (mobj_t *) th;

	if (numsavedmobjs == maxsavedmobjs)
	{
	    maxsavedmobjs = maxsavedmobjs ? maxsavedmobjs * 2 : 1024;
	    savedmobjs = realloc (savedmobjs,
				  maxsavedmobjs * sizeof(*savedmobjs));
	    if (!savedmobjs)
		I_Error ("R_InterpBegin: out of memory");
	}
	savedmobj_t* sv = &savedmobjs[numsavedmobjs++];
	sv->mo = mo;
	sv->x = mo->x;
	sv->y = mo->y;
	sv->z = mo->z;
	sv->angle = mo->angle;

	if (Jumped (mo->oldx, mo->x) || Jumped (mo->oldy, mo->y))
	    continue;	// teleported: show it where it is now
	if (mo == prevmo && prevtime == leveltime - 2 && !getenv ("RDOOM_NOCURVE"))
	    Curve (mo, frac);
	else
	{
	    mo->x = Lerp (mo->oldx, mo->x, frac);
	    mo->y = Lerp (mo->oldy, mo->y, frac);
	}
	// (a jump in height alone, e.g. onto a tall lift, is shown at once,
	// but the movement across still goes smoothly)
	if (!Jumped (mo->oldz, mo->z))
	    mo->z = Lerp (mo->oldz, mo->z, frac);
	if (r_mouseturn && mo == players[consoleplayer].mo)
	    mo->angle = MouseAngle (&players[consoleplayer], frac);
	else
	    mo->angle = LerpAngle (mo->oldangle, mo->angle, frac);
    }

    // sectors (moving floors, ceilings, doors, lifts)
    if (numsectors > maxsavedsectors)
    {
	maxsavedsectors = numsectors;
	savedsectors = realloc (savedsectors,
				maxsavedsectors * 2 * sizeof(*savedsectors));
	if (!savedsectors)
	    I_Error ("R_InterpBegin: out of memory");
    }
    numsavedsectors = numsectors;
    for (i = 0 ; i < numsectors ; i++)
    {
	sector_t* sec = &sectors[i];
	savedsectors[i*2] = sec->floorheight;
	savedsectors[i*2+1] = sec->ceilingheight;
	if (!Jumped (sec->oldfloorheight, sec->floorheight))
	    sec->floorheight = Lerp (sec->oldfloorheight, sec->floorheight,
				     frac);
	if (!Jumped (sec->oldceilingheight, sec->ceilingheight))
	    sec->ceilingheight = Lerp (sec->oldceilingheight,
				       sec->ceilingheight, frac);
    }

    // scrolling walls and flats: drawn where they are between tics
    for (i = 0 ; i < numscrolled ; i++)
    {
	scrolled_t* sc = &scrolled[i];
	fixed_t	*x, *y, ox, oy;

	if (sc->kind == sc_side)
	{
	    x = &sides[sc->index].textureoffset;
	    y = &sides[sc->index].rowoffset;
	    ox = sides[sc->index].oldtextureoffset;
	    oy = sides[sc->index].oldrowoffset;
	}
	else if (sc->kind == sc_floor)
	{
	    x = &sectors[sc->index].floor_xoffs;
	    y = &sectors[sc->index].floor_yoffs;
	    ox = sectors[sc->index].oldfloor_xoffs;
	    oy = sectors[sc->index].oldfloor_yoffs;
	}
	else
	{
	    x = &sectors[sc->index].ceiling_xoffs;
	    y = &sectors[sc->index].ceiling_yoffs;
	    ox = sectors[sc->index].oldceiling_xoffs;
	    oy = sectors[sc->index].oldceiling_yoffs;
	}
	sc->x = *x;
	sc->y = *y;
	if (!Jumped (ox, *x) && !Jumped (oy, *y))
	{
	    *x = Lerp (ox, *x, frac);
	    *y = Lerp (oy, *y, frac);
	}
    }

    // view height (bobbing, stairs) and weapon sprites (bob, raise/lower)
    for (p = 0 ; p < MAXPLAYERS ; p++)
    {
	player_t* pl = &players[p];
	if (!playeringame[p])
	    continue;
	savedviewz[p] = pl->viewz;
	if (!Jumped (pl->oldviewz, pl->viewz))
	    pl->viewz = Lerp (pl->oldviewz, pl->viewz, frac);
	for (s = 0 ; s < NUMPSPRITES ; s++)
	{
	    pspdef_t* psp = &pl->psprites[s];
	    savedpsp[p][s][0] = psp->sx;
	    savedpsp[p][s][1] = psp->sy;
	    if (!Jumped (pl->oldpsp_sx[s], psp->sx)
		&& !Jumped (pl->oldpsp_sy[s], psp->sy))
	    {
		psp->sx = Lerp (pl->oldpsp_sx[s], psp->sx, frac);
		psp->sy = Lerp (pl->oldpsp_sy[s], psp->sy, frac);
	    }
	}
    }
}


void R_InterpEnd (void)
{
    int		i, p, s;

    if (!active)
	return;
    active = false;

    for (i = 0 ; i < numsavedmobjs ; i++)
    {
	savedmobj_t* sv = &savedmobjs[i];
	sv->mo->x = sv->x;
	sv->mo->y = sv->y;
	sv->mo->z = sv->z;
	sv->mo->angle = sv->angle;
    }
    for (i = 0 ; i < numsavedsectors ; i++)
    {
	sectors[i].floorheight = savedsectors[i*2];
	sectors[i].ceilingheight = savedsectors[i*2+1];
    }
    for (i = 0 ; i < numscrolled ; i++)
    {
	scrolled_t* sc = &scrolled[i];

	if (sc->kind == sc_side)
	{
	    sides[sc->index].textureoffset = sc->x;
	    sides[sc->index].rowoffset = sc->y;
	}
	else if (sc->kind == sc_floor)
	{
	    sectors[sc->index].floor_xoffs = sc->x;
	    sectors[sc->index].floor_yoffs = sc->y;
	}
	else
	{
	    sectors[sc->index].ceiling_xoffs = sc->x;
	    sectors[sc->index].ceiling_yoffs = sc->y;
	}
    }
    for (p = 0 ; p < MAXPLAYERS ; p++)
    {
	if (!playeringame[p])
	    continue;
	players[p].viewz = savedviewz[p];
	for (s = 0 ; s < NUMPSPRITES ; s++)
	{
	    players[p].psprites[s].sx = savedpsp[p][s][0];
	    players[p].psprites[s].sy = savedpsp[p][s][1];
	}
    }
}

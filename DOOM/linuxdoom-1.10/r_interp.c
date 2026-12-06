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

// Scrolling walls (line special 48): their texture offsets.
extern int		numlinespecials;
extern line_t**		linespeciallist;
static fixed_t*		savedscroll;
static int		numsavedscroll;
static int		maxsavedscroll;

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


void R_InterpReset (void)
{
    snapshot_valid = false;
}


void R_InterpSnapshot (void)
{
    thinker_t*	th;
    int		i, p, s;

    for (th = thinkercap.next ; th != &thinkercap ; th = th->next)
    {
	if (th->function.acp1 != (actionf_p1) P_MobjThinker)
	    continue;
	mobj_t* mo = (mobj_t *) th;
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

	if (Jumped (mo->oldx, mo->x) || Jumped (mo->oldy, mo->y)
	    || Jumped (mo->oldz, mo->z))
	    continue;	// teleported: show it where it is now
	mo->x = Lerp (mo->oldx, mo->x, frac);
	mo->y = Lerp (mo->oldy, mo->y, frac);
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

    // scrolling walls: P_UpdateSpecials moves them a texel a tic; draw
    // them the part of that texel back that the frame is short of the tic
    if (numlinespecials > maxsavedscroll)
    {
	maxsavedscroll = numlinespecials;
	savedscroll = realloc (savedscroll, maxsavedscroll * sizeof(*savedscroll));
	if (!savedscroll)
	    I_Error ("R_InterpBegin: out of memory");
    }
    numsavedscroll = numlinespecials;
    for (i = 0 ; i < numlinespecials ; i++)
    {
	side_t* side = &sides[linespeciallist[i]->sidenum[0]];
	savedscroll[i] = side->textureoffset;
	if (linespeciallist[i]->special == 48)
	    side->textureoffset -= FRACUNIT - frac;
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
    for (i = numsavedscroll - 1 ; i >= 0 ; i--)	// (a side may repeat)
	sides[linespeciallist[i]->sidenum[0]].textureoffset = savedscroll[i];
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

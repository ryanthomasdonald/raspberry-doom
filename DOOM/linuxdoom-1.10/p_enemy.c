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
//	Enemy thinking, AI.
//	Action Pointer Functions
//	that are associated with states/frames. 
//
//-----------------------------------------------------------------------------

static const char
rcsid[] = "$Id: p_enemy.c,v 1.5 1997/02/03 22:45:11 b1 Exp $";

#include <stdlib.h>

#include "m_random.h"
#include "i_system.h"

#include "doomdef.h"
#include "p_local.h"

#include "s_sound.h"

#include "g_game.h"

// State.
#include "doomstat.h"
#include "r_state.h"

// Data.
#include "sounds.h"
#include "umapinfo.h"	// RDOOM
#include "p_boom.h"	// RDOOM
#include "m_bbox.h"	// RDOOM: MBF
#include "p_spec.h"
#include "d_items.h"
void A_FaceTarget (mobj_t* actor);




typedef enum
{
    DI_EAST,
    DI_NORTHEAST,
    DI_NORTH,
    DI_NORTHWEST,
    DI_WEST,
    DI_SOUTHWEST,
    DI_SOUTH,
    DI_SOUTHEAST,
    DI_NODIR,
    NUMDIRS
    
} dirtype_t;


//
// P_NewChaseDir related LUT.
//
dirtype_t opposite[] =
{
  DI_WEST, DI_SOUTHWEST, DI_SOUTH, DI_SOUTHEAST,
  DI_EAST, DI_NORTHEAST, DI_NORTH, DI_NORTHWEST, DI_NODIR
};

dirtype_t diags[] =
{
    DI_NORTHWEST, DI_NORTHEAST, DI_SOUTHWEST, DI_SOUTHEAST
};





void A_Fall (mobj_t *actor);


//
// ENEMY THINKING
// Enemies are allways spawned
// with targetplayer = -1, threshold = 0
// Most monsters are spawned unaware of all players,
// but some can be made preaware
//


//
// Called by P_NoiseAlert.
// Recursively traverse adjacent sectors,
// sound blocking lines cut off traversal.
//

mobj_t*		soundtarget;

void
P_RecursiveSound
( sector_t*	sec,
  int		soundblocks )
{
    int		i;
    line_t*	check;
    sector_t*	other;
	
    // wake up all monsters in this sector
    if (sec->validcount == validcount
	&& sec->soundtraversed <= soundblocks+1)
    {
	return;		// already flooded
    }
    
    sec->validcount = validcount;
    sec->soundtraversed = soundblocks+1;
    sec->soundtarget = soundtarget;
	
    for (i=0 ;i<sec->linecount ; i++)
    {
	check = sec->lines[i];
	if (! (check->flags & ML_TWOSIDED) )
	    continue;
	
	P_LineOpening (check);

	if (openrange <= 0)
	    continue;	// closed door
	
	if ( sides[ check->sidenum[0] ].sector == sec)
	    other = sides[ check->sidenum[1] ] .sector;
	else
	    other = sides[ check->sidenum[0] ].sector;
	
	if (check->flags & ML_SOUNDBLOCK)
	{
	    if (!soundblocks)
		P_RecursiveSound (other, 1);
	}
	else
	    P_RecursiveSound (other, soundblocks);
    }
}



//
// P_NoiseAlert
// If a monster yells at a player,
// it will alert other monsters to the player.
//
void
P_NoiseAlert
( mobj_t*	target,
  mobj_t*	emmiter )
{
    soundtarget = target;
    validcount++;
    P_RecursiveSound (emmiter->subsector->sector, 0);
}




//
// P_CheckMeleeRange
//
// RDOOM: MBF21's P_CheckRange (any range); friends don't attack
// friends (MBF, killough 7/18/98)
boolean P_CheckRange (mobj_t* actor, fixed_t range)
{
    mobj_t*	pl = actor->target;

    if (!pl)
	return false;
    if (mbf_features && (actor->flags & pl->flags & MF_FRIEND))
	return false;
    if (P_AproxDistance (pl->x-actor->x, pl->y-actor->y) >= range)
	return false;
    return P_CheckSight (actor, pl);
}

// (RDOOM: the melee range is MBF21's field: 64 unless a patch says)
boolean P_CheckMeleeRange (mobj_t*	actor)
{
    if (!actor->target)
	return false;
    return P_CheckRange (actor, actor->info->meleerange - 20*FRACUNIT
			 + actor->target->info->radius);
}

//
// P_CheckMissileRange
//
// RDOOM: MBF's: would a shot at the target hit a friend first?
// (killough 12/98)
static boolean P_HitFriend (mobj_t* actor)
{
    if (!actor->target)
	return false;
    P_AimLineAttack (actor, R_PointToAngle2 (actor->x, actor->y,
					     actor->target->x, actor->target->y),
		     P_AproxDistance (actor->x - actor->target->x,
				      actor->y - actor->target->y));
    return linetarget && linetarget != actor->target
	&& !((linetarget->flags ^ actor->flags) & MF_FRIEND);
}

// (RDOOM: the type checks are MBF21's flags, set for the same monsters
// unless a patch says otherwise; MBF's friends, killough 7/18/98)
boolean P_CheckMissileRange (mobj_t* actor)
{
    fixed_t	dist;
	
    if (! P_CheckSight (actor, actor->target) )
	return false;
	
    if ( actor->flags & MF_JUSTHIT )
    {
	// the target just hit the enemy,
	// so fight back!
	actor->flags &= ~MF_JUSTHIT;
	// MBF: no friendly fire at corpses, and not too much among friends
	if (mbf_features && (actor->flags & MF_FRIEND))
	    return actor->target->health > 0
		&& (!(actor->target->flags & MF_FRIEND)
		    || (actor->target->player
			? monster_infighting || P_Random () > 128
			: !(actor->target->flags & MF_JUSTHIT) && P_Random () > 128));
	return true;
    }

    // MBF: friends don't attack friends (unless attacked, above)
    if (mbf_features && (actor->flags & actor->target->flags & MF_FRIEND))
	return false;
	
    if (actor->reactiontime)
	return false;	// do not attack yet
		
    // OPTIMIZE: get this from a global checksight
    dist = P_AproxDistance ( actor->x-actor->target->x,
			     actor->y-actor->target->y) - 64*FRACUNIT;
    
    if (!actor->info->meleestate)
	dist -= 128*FRACUNIT;	// no melee attack, so fire more

    dist >>= 16;

    if (actor->flags2 & MF2_SHORTMRANGE)	// the Arch-vile
    {
	if (dist > 14*64)	
	    return false;	// too far away
    }

    if (actor->flags2 & MF2_LONGMELEE)		// the Revenant
    {
	if (dist < 196)	
	    return false;	// close for fist attack
    }

    if (actor->flags2 & MF2_RANGEHALF)	// Revenant, bosses, Lost Soul
	dist >>= 1;
    
    if (dist > 200)
	dist = 200;
		
    if ((actor->flags2 & MF2_HIGHERMPROB) && dist > 160)	// the Cyberdemon
	dist = 160;
		
    if (P_Random () < dist)
	return false;

    if (mbf_features && (actor->flags & MF_FRIEND) && P_HitFriend (actor))
	return false;
		
    return true;
}


//
// P_Move
// Move in the current direction,
// returns false if the move is blocked.
//
fixed_t	xspeed[8] = {FRACUNIT,47000,0,-47000,-FRACUNIT,-47000,0,47000};
fixed_t yspeed[8] = {0,47000,FRACUNIT,47000,0,-47000,-FRACUNIT,-47000};

#define MAXSPECIALCROSS	8

extern	line_t**	spechit;	// RDOOM: grows (p_map.c)
extern	int	numspechit;

boolean P_Move (mobj_t*	actor)
{
    fixed_t	tryx;
    fixed_t	tryy;
    
    line_t*	ld;
    
    // warning: 'catch', 'throw', and 'try'
    // are all C++ reserved words
    boolean	try_ok;
    boolean	good;
		
    if (actor->movedir == DI_NODIR)
	return false;
		
    if ((unsigned)actor->movedir >= 8)
	I_Error ("Weird actor->movedir!");
		
    tryx = actor->x + actor->info->speed*xspeed[actor->movedir];
    tryy = actor->y + actor->info->speed*yspeed[actor->movedir];

    try_ok = P_TryMove (actor, tryx, tryy);

    if (!try_ok)
    {
	// open any specials
	if (actor->flags & MF_FLOAT && floatok)
	{
	    // must adjust height
	    if (actor->z < tmfloorz)
		actor->z += FLOATSPEED;
	    else
		actor->z -= FLOATSPEED;

	    actor->flags |= MF_INFLOAT;
	    return true;
	}
		
	if (!numspechit)
	    return false;
			
	actor->movedir = DI_NODIR;
	good = false;
	while (numspechit--)
	{
	    ld = spechit[numspechit];
	    // if the special is not a door
	    // that can be opened,
	    // return false
	    if (P_UseSpecialLine (actor, ld, 0, false))
		good = true;
	}
	// RDOOM: Boom 2.02 (jff 8/13/98): a monster that opened a door
	// doesn't always count it as a move, so it can't get stuck in
	// the door track (comp_doorstuck)
	if (good && !demo_compatibility)
	    return P_Random() & 3;
	return good;
    }
    else
    {
	actor->flags &= ~MF_INFLOAT;
    }
	
	
    if (! (actor->flags & MF_FLOAT) )	
	actor->z = actor->floorz;
    return true; 
}


//
// TryWalk
// Attempts to move actor on
// in its current (ob->moveangle) direction.
// If blocked by either a wall or an actor
// returns FALSE
// If move is either clear or blocked only by a door,
// returns TRUE and sets...
// If a door is in the way,
// an OpenDoor call is made to start it opening.
//
boolean P_TryWalk (mobj_t* actor)
{	
    if (!P_Move (actor))
    {
	return false;
    }

    actor->movecount = P_Random()&15;
    return true;
}




void P_NewChaseDir (mobj_t*	actor)
{
    fixed_t	deltax;
    fixed_t	deltay;
    
    dirtype_t	d[3];
    
    int		tdir;
    dirtype_t	olddir;
    
    dirtype_t	turnaround;

    if (!actor->target)
	I_Error ("P_NewChaseDir: called with no target");
		
    olddir = actor->movedir;
    turnaround=opposite[olddir];

    deltax = actor->target->x - actor->x;
    deltay = actor->target->y - actor->y;

    if (deltax>10*FRACUNIT)
	d[1]= DI_EAST;
    else if (deltax<-10*FRACUNIT)
	d[1]= DI_WEST;
    else
	d[1]=DI_NODIR;

    if (deltay<-10*FRACUNIT)
	d[2]= DI_SOUTH;
    else if (deltay>10*FRACUNIT)
	d[2]= DI_NORTH;
    else
	d[2]=DI_NODIR;

    // try direct route
    if (d[1] != DI_NODIR
	&& d[2] != DI_NODIR)
    {
	actor->movedir = diags[((deltay<0)<<1)+(deltax>0)];
	if (actor->movedir != turnaround && P_TryWalk(actor))
	    return;
    }

    // try other directions
    if (P_Random() > 200
	||  abs(deltay)>abs(deltax))
    {
	tdir=d[1];
	d[1]=d[2];
	d[2]=tdir;
    }

    if (d[1]==turnaround)
	d[1]=DI_NODIR;
    if (d[2]==turnaround)
	d[2]=DI_NODIR;
	
    if (d[1]!=DI_NODIR)
    {
	actor->movedir = d[1];
	if (P_TryWalk(actor))
	{
	    // either moved forward or attacked
	    return;
	}
    }

    if (d[2]!=DI_NODIR)
    {
	actor->movedir =d[2];

	if (P_TryWalk(actor))
	    return;
    }

    // there is no direct path to the player,
    // so pick another direction.
    if (olddir!=DI_NODIR)
    {
	actor->movedir =olddir;

	if (P_TryWalk(actor))
	    return;
    }

    // randomly determine direction of search
    if (P_Random()&1) 	
    {
	for ( tdir=DI_EAST;
	      tdir<=DI_SOUTHEAST;
	      tdir++ )
	{
	    if (tdir!=turnaround)
	    {
		actor->movedir =tdir;
		
		if ( P_TryWalk(actor) )
		    return;
	    }
	}
    }
    else
    {
	for ( tdir=DI_SOUTHEAST;
	      tdir != (DI_EAST-1);
	      tdir-- )
	{
	    if (tdir!=turnaround)
	    {
		actor->movedir =tdir;
		
		if ( P_TryWalk(actor) )
		    return;
	    }
	}
    }

    if (turnaround !=  DI_NODIR)
    {
	actor->movedir =turnaround;
	if ( P_TryWalk(actor) )
	    return;
    }

    actor->movedir = DI_NODIR;	// can not move
}



//
// P_LookForPlayers
// If allaround is false, only look 180 degrees in front.
// Returns true if a player is targeted.
//
boolean
P_LookForPlayers
( mobj_t*	actor,
  boolean	allaround )
{
    int		c;
    int		stop;
    player_t*	player;
    sector_t*	sector;
    angle_t	an;
    fixed_t	dist;
		
    sector = actor->subsector->sector;
	
    c = 0;
    stop = (actor->lastlook-1)&3;
	
    for ( ; ; actor->lastlook = (actor->lastlook+1)&3 )
    {
	if (!playeringame[actor->lastlook])
	    continue;
			
	// RDOOM: Boom rules look at every player (killough 2/15/98,
	// 9/9/98), and fall back on the last enemy (as PrBoom+)
	if (c++ == (demo_compatibility || !monsters_remember ? 2 : MAXPLAYERS)
	    || actor->lastlook == stop)
	{
	    // done looking
	    if (!demo_compatibility && monsters_remember && actor->lastenemy
		&& actor->lastenemy->health > 0)
	    {
		actor->target = actor->lastenemy;
		actor->lastenemy = NULL;
		return true;
	    }
	    return false;	
	}
	
	player = &players[actor->lastlook];

	if (player->health <= 0)
	    continue;		// dead

	if (!P_CheckSight (actor, player->mo))
	    continue;		// out of sight
			
	if (!allaround)
	{
	    an = R_PointToAngle2 (actor->x,
				  actor->y, 
				  player->mo->x,
				  player->mo->y)
		- actor->angle;
	    
	    if (an > ANG90 && an < ANG270)
	    {
		dist = P_AproxDistance (player->mo->x - actor->x,
					player->mo->y - actor->y);
		// if real close, react anyway
		if (dist > MELEERANGE)
		    continue;	// behind back
	    }
	}
		
	actor->target = player->mo;
	return true;
    }

    return false;
}


//
// A_KeenDie
// DOOM II special, map 32.
// Uses special tag 666.
//
void A_KeenDie (mobj_t* mo)
{
    thinker_t*	th;
    mobj_t*	mo2;
    line_t	junk;

    A_Fall (mo);
    
    // scan the remaining thinkers
    // to see if all Keens are dead
    for (th = thinkercap.next ; th != &thinkercap ; th=th->next)
    {
	if (th->function.acp1 != (actionf_p1)P_MobjThinker)
	    continue;

	mo2 = (mobj_t *)th;
	if (mo2 != mo
	    && mo2->type == mo->type
	    && mo2->health > 0)
	{
	    // other Keen not dead
	    return;		
	}
    }

    junk.tag = 666;
    EV_DoDoor(&junk,openDoor);
}


//
// RDOOM: MBF's monster AI (v1.9.0; killough 1998, from Woof! and
// PrBoom+): friends and the helper dog, monsters that keep off lifts and
// out of crushers, back away from melee, help their friends, and step
// back from ledges. Played under MBF's rules only (A_Look and A_Chase
// call it); the original and Boom's rules use the code above, unchanged.
//
// MBF keeps friends and enemies in lists of their own to search; here
// the thinker list is searched, once a tic for how many there are (a map
// with no friends costs nothing).
//

extern fixed_t	tmbbox[4];		// p_map.c
extern boolean	tm_dropoff;
void		T_PlatRaise (plat_t* plat);
void		T_MoveCeiling (ceiling_t* ceiling);

#define STEP_HEIGHT	(24*FRACUNIT)
#define WAKEUPRANGE	MELEERANGE

static mobj_t*	current_actor;
static boolean	current_allaround;

// living monsters on each side (not players), counted once a tic
static int	count_tic = -1;
static int	count_friends, count_enemies;

static boolean P_IsTargetable (mobj_t* mo)
{
    return mo->health > 0 && ((mo->flags & MF_COUNTKILL) || mo->type == MT_SKULL)
	&& !mo->player;
}

static void P_CountSides (void)
{
    thinker_t*	th;

    if (count_tic == leveltime)
	return;
    count_tic = leveltime;
    count_friends = count_enemies = 0;
    for (th = thinkercap.next; th != &thinkercap; th = th->next)
	if (th->function.acp1 == (actionf_p1) P_MobjThinker
	    && P_IsTargetable ((mobj_t *) th))
	{
	    if (((mobj_t *) th)->flags & MF_FRIEND)
		count_friends++;
	    else
		count_enemies++;
	}
}

// on a lift, or in a sector a lift switch moves (killough 9/9/98)
static boolean P_IsOnLift (const mobj_t* actor)
{
    const sector_t*	sec = actor->subsector->sector;
    line_t		line;
    int			l;

    if (sec->floordata
	&& ((thinker_t *) sec->floordata)->function.acp1 == (actionf_p1) T_PlatRaise)
	return true;
    memset (&line, 0, sizeof(line));
    if ((line.tag = sec->tag))
	for (l = -1; (l = P_FindLineFromLineTag (&line, l)) >= 0; )
	    switch (lines[l].special)
	    {
	      case  10: case  14: case  15: case  20: case  21: case  22:
	      case  47: case  53: case  62: case  66: case  67: case  68:
	      case  87: case  88: case  95: case 120: case 121: case 122:
	      case 123: case 143: case 162: case 163: case 181: case 182:
	      case 144: case 148: case 149: case 211: case 227: case 228:
	      case 231: case 232: case 235: case 236:
		return true;
	    }
    return false;
}

// under a crusher: its direction (killough 9/9/98)
static int P_IsUnderDamage (mobj_t* actor)
{
    const struct msecnode_s*	seclist;
    const ceiling_t*		cl;
    int				dir = 0;

    for (seclist = actor->touching_sectorlist; seclist; seclist = seclist->m_tnext)
	if ((cl = seclist->m_sector->ceilingdata)
	    && cl->thinker.function.acp1 == (actionf_p1) T_MoveCeiling)
	    dir |= cl->direction;
    return dir;
}

// P_Move with MBF's ice and mud for monsters and its door logic
static boolean P_MoveMBF (mobj_t* actor, int dropoff)
{
    fixed_t	tryx, tryy, deltax, deltay;
    boolean	try_ok;
    int		movefactor = ORIG_FRICTION_FACTOR;
    int		friction = ORIG_FRICTION;
    int		speed;

    if (actor->movedir == DI_NODIR)
	return false;
    if ((unsigned) actor->movedir >= 8)
	I_Error ("Weird actor->movedir!");

    // monsters on ice and in mud too (killough 10/98)
    if (monster_friction && variable_friction)
    {
	friction = actor->friction;
	movefactor = actor->movefactor;
    }
    speed = actor->info->speed;
    if (friction < ORIG_FRICTION
	&& !(speed = ((ORIG_FRICTION_FACTOR - (ORIG_FRICTION_FACTOR - movefactor) / 2)
		      * speed) / ORIG_FRICTION_FACTOR))
	speed = 1;		// always a little speed
    tryx = actor->x + (deltax = speed * xspeed[actor->movedir]);
    tryy = actor->y + (deltay = speed * yspeed[actor->movedir]);

    tm_dropoff = dropoff;
    if (friction <= ORIG_FRICTION)
	try_ok = P_TryMove (actor, tryx, tryy);
    else
    {
	fixed_t x = actor->x, y = actor->y;

	try_ok = P_TryMove (actor, tryx, tryy);
	// on ice, momentum carries them (no stepping across)
	if (try_ok)
	{
	    actor->x = x;
	    actor->y = y;
	    movefactor *= FRACUNIT / ORIG_FRICTION_FACTOR / 4;
	    actor->momx += FixedMul (deltax, movefactor);
	    actor->momy += FixedMul (deltay, movefactor);
	}
    }
    tm_dropoff = false;

    if (!try_ok)
    {
	int good;

	if ((actor->flags & MF_FLOAT) && floatok)
	{
	    if (actor->z < tmfloorz)
		actor->z += FLOATSPEED;
	    else
		actor->z -= FLOATSPEED;
	    actor->flags |= MF_INFLOAT;
	    return true;
	}
	if (!numspechit)
	    return false;
	actor->movedir = DI_NODIR;
	// a line in the way opened: a move most of the time; another
	// line opened: not, most of the time (killough 9/9/98)
	for (good = false; numspechit--; )
	    if (P_UseSpecialLine (actor, spechit[numspechit], 0, false))
		good |= spechit[numspechit] == blockline ? 1 : 2;
	numspechit = 0;
	return good && (comp[comp_doorstuck]
			|| ((P_Random () >= 230) ^ (good & 1)));
    }
    actor->flags &= ~MF_INFLOAT;
    if (!(actor->flags & MF_FLOAT))
	actor->z = actor->floorz;
    return true;
}

static boolean P_SmartMove (mobj_t* actor)
{
    mobj_t*	target = actor->target;
    int		on_lift, dropoff = false, under_damage;

    // stay on a lift if the target is on one (killough 9/12/98)
    on_lift = !comp[comp_staylift] && target && target->health > 0
	&& target->subsector->sector->tag == actor->subsector->sector->tag
	&& P_IsOnLift (actor);
    under_damage = monster_avoid_hazards && P_IsUnderDamage (actor);

    // dogs drop off taller ledges after their target (killough 10/98)
    if (actor->type == MT_DOGS && target && dog_jumping
	&& !((target->flags ^ actor->flags) & MF_FRIEND)
	&& P_AproxDistance (actor->x - target->x, actor->y - target->y) < FRACUNIT * 144
	&& P_Random () < 235)
	dropoff = 2;

    if (!P_MoveMBF (actor, dropoff))
	return false;

    // keep off the lift's edge and out from under crushers
    if ((on_lift && P_Random () < 230 && !P_IsOnLift (actor))
	|| (monster_avoid_hazards && !under_damage
	    && (under_damage = P_IsUnderDamage (actor))
	    && (under_damage < 0 || P_Random () < 200)))
	actor->movedir = DI_NODIR;
    return true;
}

static boolean P_TryWalkMBF (mobj_t* actor)
{
    if (!P_SmartMove (actor))
	return false;
    actor->movecount = P_Random () & 15;
    return true;
}

static void P_DoNewChaseDir (mobj_t* actor, fixed_t deltax, fixed_t deltay)
{
    dirtype_t	xdir, ydir, tdir;
    dirtype_t	olddir = actor->movedir;
    dirtype_t	turnaround = olddir;

    if (turnaround != DI_NODIR)
	turnaround ^= 4;
    xdir = deltax > 10*FRACUNIT ? DI_EAST : deltax < -10*FRACUNIT ? DI_WEST : DI_NODIR;
    ydir = deltay < -10*FRACUNIT ? DI_SOUTH : deltay > 10*FRACUNIT ? DI_NORTH : DI_NODIR;

    // try the direct route
    if (xdir != DI_NODIR && ydir != DI_NODIR)
    {
	actor->movedir = deltay < 0 ? deltax > 0 ? DI_SOUTHEAST : DI_SOUTHWEST
				    : deltax > 0 ? DI_NORTHEAST : DI_NORTHWEST;
	if (actor->movedir != turnaround && P_TryWalkMBF (actor))
	    return;
    }
    // try the other directions
    if (P_Random () > 200 || abs (deltay) > abs (deltax))
	tdir = xdir, xdir = ydir, ydir = tdir;
    if (xdir == turnaround)
	xdir = DI_NODIR;
    if (xdir != DI_NODIR && (actor->movedir = xdir, P_TryWalkMBF (actor)))
	return;
    if (ydir == turnaround)
	ydir = DI_NODIR;
    if (ydir != DI_NODIR && (actor->movedir = ydir, P_TryWalkMBF (actor)))
	return;
    // no direct path: another way
    if (olddir != DI_NODIR && (actor->movedir = olddir, P_TryWalkMBF (actor)))
	return;
    if (P_Random () & 1)
    {
	for (tdir = DI_EAST; tdir <= DI_SOUTHEAST; tdir++)
	    if (tdir != turnaround && (actor->movedir = tdir, P_TryWalkMBF (actor)))
		return;
    }
    else
	for (tdir = DI_SOUTHEAST; tdir != DI_EAST - 1; tdir--)
	    if (tdir != turnaround && (actor->movedir = tdir, P_TryWalkMBF (actor)))
		return;
    if ((actor->movedir = turnaround) != DI_NODIR && !P_TryWalkMBF (actor))
	actor->movedir = DI_NODIR;
}

// stepping back from tall dropoffs (killough 11/98)
static fixed_t	dropoff_deltax, dropoff_deltay, dropoff_floorz;

static boolean PIT_AvoidDropoff (line_t* line)
{
    if (line->backsector
	&& tmbbox[BOXRIGHT] > line->bbox[BOXLEFT]
	&& tmbbox[BOXLEFT] < line->bbox[BOXRIGHT]
	&& tmbbox[BOXTOP] > line->bbox[BOXBOTTOM]
	&& tmbbox[BOXBOTTOM] < line->bbox[BOXTOP]
	&& P_BoxOnLineSide (tmbbox, line) == -1)
    {
	fixed_t	front = line->frontsector->floorheight;
	fixed_t	back = line->backsector->floorheight;
	angle_t	angle;

	if (back == dropoff_floorz && front < dropoff_floorz - STEP_HEIGHT)
	    angle = R_PointToAngle2 (0, 0, line->dx, line->dy);
	else if (front == dropoff_floorz && back < dropoff_floorz - STEP_HEIGHT)
	    angle = R_PointToAngle2 (line->dx, line->dy, 0, 0);
	else
	    return true;
	dropoff_deltax -= finesine[angle >> ANGLETOFINESHIFT] * 32;
	dropoff_deltay += finecosine[angle >> ANGLETOFINESHIFT] * 32;
    }
    return true;
}

static fixed_t P_AvoidDropoff (mobj_t* actor)
{
    int yh = ((tmbbox[BOXTOP] = actor->y + actor->radius) - bmaporgy) >> MAPBLOCKSHIFT;
    int yl = ((tmbbox[BOXBOTTOM] = actor->y - actor->radius) - bmaporgy) >> MAPBLOCKSHIFT;
    int xh = ((tmbbox[BOXRIGHT] = actor->x + actor->radius) - bmaporgx) >> MAPBLOCKSHIFT;
    int xl = ((tmbbox[BOXLEFT] = actor->x - actor->radius) - bmaporgx) >> MAPBLOCKSHIFT;
    int bx, by;

    dropoff_floorz = actor->z;
    dropoff_deltax = dropoff_deltay = 0;
    validcount++;
    for (bx = xl; bx <= xh; bx++)
	for (by = yl; by <= yh; by++)
	    P_BlockLinesIterator (bx, by, PIT_AvoidDropoff);
    return dropoff_deltax | dropoff_deltay;
}

static void P_NewChaseDirMBF (mobj_t* actor)
{
    mobj_t*	target = actor->target;
    fixed_t	deltax = target->x - actor->x;
    fixed_t	deltay = target->y - actor->y;

    actor->strafecount = 0;
    if (actor->floorz - actor->dropoffz > STEP_HEIGHT
	&& actor->z <= actor->floorz && !(actor->flags & (MF_DROPOFF | MF_FLOAT))
	&& !comp[comp_dropoff] && P_AvoidDropoff (actor))
    {
	// step away from the ledge, in small steps
	P_DoNewChaseDir (actor, dropoff_deltax, dropoff_deltay);
	actor->movecount = 1;
	return;
    }
    else
    {
	fixed_t dist = P_AproxDistance (deltax, deltay);

	// friends keep out of each other's way, except on a crowded lift
	if ((actor->flags & target->flags & MF_FRIEND)
	    && (friend_distance << FRACBITS) > dist
	    && !P_IsOnLift (target) && !P_IsUnderDamage (actor))
	    deltax = -deltax, deltay = -deltay;
	else if (target->health > 0 && ((actor->flags ^ target->flags) & MF_FRIEND))
	{
	    // back away from a melee attacker
	    if (monster_backing && actor->info->missilestate && actor->type != MT_SKULL
		&& ((!target->info->missilestate && dist < target->info->meleerange * 2)
		    || (target->player && dist < target->info->meleerange * 3
			&& (weaponinfo[target->player->readyweapon].flags & WPF_FLEEMELEE))))
	    {
		actor->strafecount = P_Random () & 15;
		deltax = -deltax, deltay = -deltay;
	    }
	}
    }
    P_DoNewChaseDir (actor, deltax, deltay);
    if (actor->strafecount)
	actor->movecount = actor->strafecount;
}

static boolean P_IsVisible (mobj_t* actor, mobj_t* mo, boolean allaround)
{
    if (!allaround)
    {
	angle_t an = R_PointToAngle2 (actor->x, actor->y, mo->x, mo->y) - actor->angle;
	if (an > ANG90 && an < ANG270
	    && P_AproxDistance (mo->x - actor->x, mo->y - actor->y) > WAKEUPRANGE)
	    return false;
    }
    return P_CheckSight (actor, mo);
}

// a monster on the other side, worth going after (killough 9/5/98)
static boolean PIT_FindTarget (mobj_t* mo)
{
    mobj_t*	actor = current_actor;
    mobj_t*	targ;

    if (!(((mo->flags ^ actor->flags) & MF_FRIEND) && mo->health > 0
	  && ((mo->flags & MF_COUNTKILL) || mo->type == MT_SKULL)))
	return true;
    // already fighting a healthy friend one-on-one: often left alone
    targ = mo->target;
    if (targ && targ->target == mo && P_Random () > 100
	&& ((targ->flags ^ mo->flags) & MF_FRIEND)
	&& targ->health * 2 >= targ->info->spawnhealth)
	return true;
    if (!P_IsVisible (actor, mo, current_allaround))
	return true;
    actor->lastenemy = actor->target;
    actor->target = mo;
    return false;
}

static boolean P_LookForPlayersMBF (mobj_t* actor, boolean allaround)
{
    int		c, stop, stopc;
    player_t*	player;

    if (actor->flags & MF_FRIEND)
    {
	// friends go back to a player, seen or not (killough 9/9/98)
	int anyone;

	for (anyone = 0; anyone <= 1; anyone++)
	    for (c = 0; c < MAXPLAYERS; c++)
		if (playeringame[c] && players[c].playerstate == PST_LIVE
		    && (anyone || P_IsVisible (actor, players[c].mo, allaround)))
		{
		    actor->target = players[c].mo;
		    // out of a refiring loop, not to hit the player
		    if (actor->info->missilestate)
		    {
			P_SetMobjState (actor, actor->info->seestate);
			actor->flags &= ~MF_JUSTHIT;
		    }
		    return true;
		}
	return false;
    }

    stop = (actor->lastlook - 1) & (MAXPLAYERS - 1);
    c = 0;
    stopc = 2;
    for ( ; ; actor->lastlook = (actor->lastlook + 1) & (MAXPLAYERS - 1))
    {
	if (!playeringame[actor->lastlook])
	    continue;
	if (c++ == stopc || actor->lastlook == stop)
	    return false;
	player = &players[actor->lastlook];
	if (player->health <= 0)
	    continue;
	if (!P_IsVisible (actor, player->mo, allaround))
	    continue;
	actor->target = player->mo;
	// a threshold towards players (killough 9/9/98)
	if (!comp[comp_pursuit])
	    actor->threshold = 60;
	return true;
    }
}

static boolean P_LookForMonsters (mobj_t* actor, boolean allaround)
{
    thinker_t*	th;
    static thinker_t* resume;	// where the last search stopped
    int		x, y, d, n;

    if (actor->lastenemy && actor->lastenemy->health > 0 && monsters_remember
	&& !(actor->lastenemy->flags & actor->flags & MF_FRIEND))
    {
	actor->target = actor->lastenemy;
	actor->lastenemy = NULL;
	return true;
    }

    P_CountSides ();
    if (!((actor->flags & MF_FRIEND) ? count_enemies : count_friends))
	return false;		// no one to look for

    current_actor = actor;
    current_allaround = allaround;

    // first nearby (five rings of blocks)
    x = (actor->x - bmaporgx) >> MAPBLOCKSHIFT;
    y = (actor->y - bmaporgy) >> MAPBLOCKSHIFT;
    if (!P_BlockThingsIterator (x, y, PIT_FindTarget))
	return true;
    for (d = 1; d < 5; d++)
    {
	int i = 1 - d;
	do
	    if (!P_BlockThingsIterator (x + i, y - d, PIT_FindTarget)
		|| !P_BlockThingsIterator (x + i, y + d, PIT_FindTarget))
		return true;
	while (++i < d);
	do
	    if (!P_BlockThingsIterator (x - d, y + i, PIT_FindTarget)
		|| !P_BlockThingsIterator (x + d, y + i, PIT_FindTarget))
		return true;
	while (--i + d >= 0);
    }

    // then a random number of the rest, starting past the ones the last
    // search looked at (MBF moves those to the end of its list)
    {
	static int	skip;
	int		k = 0, want, total = (actor->flags & MF_FRIEND) ? count_enemies
							     : count_friends;

	want = n = (P_Random () & 31) + 15;

	if (skip >= total)
	    skip = 0;
	for (th = thinkercap.next; th != &thinkercap && n > 0; th = th->next)
	{
	    mobj_t* mo = (mobj_t *) th;

	    if (th->function.acp1 != (actionf_p1) P_MobjThinker
		|| !P_IsTargetable (mo)
		|| !((mo->flags ^ actor->flags) & MF_FRIEND)
		|| k++ < skip)
		continue;
	    n--;
	    if (!PIT_FindTarget (mo))
		return true;
	}
	skip += want - n;
    }
    return false;
}

static boolean P_LookForTargetsMBF (mobj_t* actor, boolean allaround)
{
    return actor->flags & MF_FRIEND
	? P_LookForMonsters (actor, allaround) || P_LookForPlayersMBF (actor, allaround)
	: P_LookForPlayersMBF (actor, allaround) || P_LookForMonsters (actor, allaround);
}

// help a friend in danger of dying (killough 9/8/98)
static boolean P_HelpFriend (mobj_t* actor)
{
    thinker_t*	th;

    if (actor->health * 3 < actor->info->spawnhealth)
	return false;		// self-preservation first
    current_actor = actor;
    current_allaround = true;
    for (th = thinkercap.next; th != &thinkercap; th = th->next)
    {
	mobj_t* mo = (mobj_t *) th;

	if (th->function.acp1 != (actionf_p1) P_MobjThinker
	    || !P_IsTargetable (mo) || ((mo->flags ^ actor->flags) & MF_FRIEND))
	    continue;
	if (mo->health * 2 >= mo->info->spawnhealth)
	{
	    if (P_Random () < 180)
		break;
	}
	else if ((mo->flags & MF_JUSTHIT) && mo->target
		 && mo->target != actor->target && !PIT_FindTarget (mo->target))
	{
	    actor->threshold = BASETHRESHOLD;
	    return true;
	}
    }
    return false;
}

static void P_SeeSound (mobj_t* actor);

static void A_LookMBF (mobj_t* actor)
{
    mobj_t*	targ = actor->subsector->sector->soundtarget;

    // friends go after monsters first, then back to a player
    actor->threshold = actor->pursuecount = 0;
    if (!((actor->flags & MF_FRIEND) && P_LookForTargetsMBF (actor, false))
	&& !(targ && (targ->flags & MF_SHOOTABLE)
	     && (actor->target = targ,
		 !(actor->flags & MF_AMBUSH) || P_CheckSight (actor, targ)))
	&& ((actor->flags & MF_FRIEND) || !P_LookForTargetsMBF (actor, false)))
	return;
    P_SeeSound (actor);
    P_SetMobjState (actor, actor->info->seestate);
}

static void A_ChaseMBF (mobj_t* actor)
{
    if (actor->reactiontime)
	actor->reactiontime--;
    if (actor->threshold)
    {
	if (!actor->target || actor->target->health <= 0)
	    actor->threshold = 0;
	else
	    actor->threshold--;
    }

    // keep facing the target while strafing or backing away
    if (actor->strafecount)
	A_FaceTarget (actor);
    else if (actor->movedir < 8)
    {
	int delta = (actor->angle &= (7u << 29)) - ((unsigned) actor->movedir << 29);
	if (delta > 0)
	    actor->angle -= ANG90/2;
	else if (delta < 0)
	    actor->angle += ANG90/2;
    }

    if (!actor->target || !(actor->target->flags & MF_SHOOTABLE))
    {
	if (!P_LookForTargetsMBF (actor, true))
	    P_SetMobjState (actor, actor->info->spawnstate);
	return;
    }

    if (actor->flags & MF_JUSTATTACKED)
    {
	actor->flags &= ~MF_JUSTATTACKED;
	if (gameskill != sk_nightmare && !fastparm)
	    P_NewChaseDirMBF (actor);
	return;
    }

    if (actor->info->meleestate && P_CheckMeleeRange (actor))
    {
	if (actor->info->attacksound)
	    S_StartSound (actor, actor->info->attacksound);
	P_SetMobjState (actor, actor->info->meleestate);
	if (!actor->info->missilestate)
	    actor->flags |= MF_JUSTHIT;	// remember an attack (killough 8/98)
	return;
    }

    if (actor->info->missilestate
	&& (!actor->movecount || gameskill >= sk_nightmare || fastparm)
	&& P_CheckMissileRange (actor))
    {
	P_SetMobjState (actor, actor->info->missilestate);
	actor->flags |= MF_JUSTATTACKED;
	return;
    }

    if (!actor->threshold)
    {
	if (help_friends && P_HelpFriend (actor))
	    return;
	else if (actor->pursuecount)
	    actor->pursuecount--;
	else
	{
	    actor->pursuecount = BASETHRESHOLD;
	    // a bad target, and a new one found
	    if (!(actor->target && actor->target->health > 0
		  && ((comp[comp_pursuit] && !netgame)
		      || ((((actor->target->flags ^ actor->flags) & MF_FRIEND)
			   || (!(actor->flags & MF_FRIEND) && monster_infighting))
			  && P_CheckSight (actor, actor->target))))
		&& P_LookForTargetsMBF (actor, true))
		return;
	    // a friend with no missiles goes back to the player when
	    // nothing has happened lately
	    if (!actor->info->missilestate && (actor->flags & MF_FRIEND))
	    {
		if (actor->flags & MF_JUSTHIT)
		    actor->flags &= ~MF_JUSTHIT;
		else if (P_LookForPlayersMBF (actor, true))
		    return;
	    }
	}
    }

    if (actor->strafecount)
	actor->strafecount--;

    if (--actor->movecount < 0 || !P_SmartMove (actor))
	P_NewChaseDirMBF (actor);

    if (actor->info->activesound && P_Random () < 3)
	S_StartSound (actor, actor->info->activesound);
}


//
// ACTION ROUTINES
//

//
// RDOOM: Boom's P_LookForTargets (killough 9/5/98, without MBF's
// friends): the players, else the last enemy if it still lives
//
boolean P_LookForTargets (mobj_t* actor, boolean allaround)
{
    if (P_LookForPlayers (actor, allaround))
	return true;
    if (!demo_compatibility && monsters_remember && actor->lastenemy
	&& actor->lastenemy->health > 0)
    {
	actor->target = actor->lastenemy;
	actor->lastenemy = NULL;
	return true;
    }
    return false;
}

// RDOOM: a monster's sight sound, at full volume for bosses (MBF21's
// flags: the Spider Mastermind and the Cyberdemon unless a patch says)
static void P_SeeSound (mobj_t* actor)
{
    int		sound;

    if (!actor->info->seesound)
	return;
    switch (actor->info->seesound)
    {
      case sfx_posit1:
      case sfx_posit2:
      case sfx_posit3:
	sound = sfx_posit1+P_Random()%3;
	break;

      case sfx_bgsit1:
      case sfx_bgsit2:
	sound = sfx_bgsit1+P_Random()%2;
	break;

      default:
	sound = actor->info->seesound;
	break;
    }
    if (actor->flags2 & (MF2_BOSS | MF2_FULLVOLSOUNDS))
	S_StartSound (NULL, sound);	// full volume
    else
	S_StartSound (actor, sound);
}

//
// A_Look
// Stay in state until a player is sighted.
//
void A_Look (mobj_t* actor)
{
    mobj_t*	targ;

    if (mbf_features)	// RDOOM: MBF's AI (above)
    {
	A_LookMBF (actor);
	return;
    }
	
    actor->threshold = 0;	// any shot will wake up
    targ = actor->subsector->sector->soundtarget;

    if (targ
	&& (targ->flags & MF_SHOOTABLE) )
    {
	actor->target = targ;

	if ( actor->flags & MF_AMBUSH )
	{
	    if (P_CheckSight (actor, actor->target))
		goto seeyou;
	}
	else
	    goto seeyou;
    }
	
	
    if (!P_LookForTargets (actor, false) )	// RDOOM: Boom's
	return;
		
    // go into chase state
  seeyou:
    P_SeeSound (actor);

    P_SetMobjState (actor, actor->info->seestate);
}


//
// A_Chase
// Actor has a melee attack,
// so it tries to close as fast as possible
//
void A_Chase (mobj_t*	actor)
{
    int		delta;

    if (mbf_features)	// RDOOM: MBF's AI (above)
    {
	A_ChaseMBF (actor);
	return;
    }

    if (actor->reactiontime)
	actor->reactiontime--;
				

    // modify target threshold
    if  (actor->threshold)
    {
	if (!actor->target
	    || actor->target->health <= 0)
	{
	    actor->threshold = 0;
	}
	else
	    actor->threshold--;
    }
    
    // turn towards movement direction if not there yet
    if (actor->movedir < 8)
    {
	actor->angle &= (7<<29);
	delta = actor->angle - (actor->movedir << 29);
	
	if (delta > 0)
	    actor->angle -= ANG90/2;
	else if (delta < 0)
	    actor->angle += ANG90/2;
    }

    if (!actor->target
	|| !(actor->target->flags&MF_SHOOTABLE))
    {
	// look for a new target
	if (P_LookForTargets(actor,true))	// RDOOM: Boom's
	    return; 	// got a new target
	
	P_SetMobjState (actor, actor->info->spawnstate);
	return;
    }
    
    // do not attack twice in a row
    if (actor->flags & MF_JUSTATTACKED)
    {
	actor->flags &= ~MF_JUSTATTACKED;
	if (gameskill != sk_nightmare && !fastparm)
	    P_NewChaseDir (actor);
	return;
    }
    
    // check for melee attack
    if (actor->info->meleestate
	&& P_CheckMeleeRange (actor))
    {
	if (actor->info->attacksound)
	    S_StartSound (actor, actor->info->attacksound);

	P_SetMobjState (actor, actor->info->meleestate);
	return;
    }
    
    // check for missile attack
    if (actor->info->missilestate)
    {
	if (gameskill < sk_nightmare
	    && !fastparm && actor->movecount)
	{
	    goto nomissile;
	}
	
	if (!P_CheckMissileRange (actor))
	    goto nomissile;
	
	P_SetMobjState (actor, actor->info->missilestate);
	actor->flags |= MF_JUSTATTACKED;
	return;
    }

    // ?
  nomissile:
    // possibly choose another target
    if (netgame
	&& !actor->threshold
	&& !P_CheckSight (actor, actor->target) )
    {
	if (P_LookForPlayers(actor,true))
	    return;	// got a new target
    }
    
    // chase towards player
    if (--actor->movecount<0
	|| !P_Move (actor))
    {
	P_NewChaseDir (actor);
    }
    
    // make active sound
    if (actor->info->activesound
	&& P_Random () < 3)
    {
	S_StartSound (actor, actor->info->activesound);
    }
}


//
// A_FaceTarget
//
void A_FaceTarget (mobj_t* actor)
{	
    if (!actor->target)
	return;
    
    actor->flags &= ~MF_AMBUSH;
	
    actor->angle = R_PointToAngle2 (actor->x,
				    actor->y,
				    actor->target->x,
				    actor->target->y);
    
    if (actor->target->flags & MF_SHADOW)
	actor->angle += (P_Random()-P_Random())<<21;
}


//
// A_PosAttack
//
void A_PosAttack (mobj_t* actor)
{
    int		angle;
    int		damage;
    int		slope;
	
    if (!actor->target)
	return;
		
    A_FaceTarget (actor);
    angle = actor->angle;
    slope = P_AimLineAttack (actor, angle, MISSILERANGE);

    S_StartSound (actor, sfx_pistol);
    angle += (P_Random()-P_Random())<<20;
    damage = ((P_Random()%5)+1)*3;
    P_LineAttack (actor, angle, MISSILERANGE, slope, damage);
}

void A_SPosAttack (mobj_t* actor)
{
    int		i;
    int		angle;
    int		bangle;
    int		damage;
    int		slope;
	
    if (!actor->target)
	return;

    S_StartSound (actor, sfx_shotgn);
    A_FaceTarget (actor);
    bangle = actor->angle;
    slope = P_AimLineAttack (actor, bangle, MISSILERANGE);

    for (i=0 ; i<3 ; i++)
    {
	angle = bangle + ((P_Random()-P_Random())<<20);
	damage = ((P_Random()%5)+1)*3;
	P_LineAttack (actor, angle, MISSILERANGE, slope, damage);
    }
}

void A_CPosAttack (mobj_t* actor)
{
    int		angle;
    int		bangle;
    int		damage;
    int		slope;
	
    if (!actor->target)
	return;

    S_StartSound (actor, sfx_shotgn);
    A_FaceTarget (actor);
    bangle = actor->angle;
    slope = P_AimLineAttack (actor, bangle, MISSILERANGE);

    angle = bangle + ((P_Random()-P_Random())<<20);
    damage = ((P_Random()%5)+1)*3;
    P_LineAttack (actor, angle, MISSILERANGE, slope, damage);
}

void A_CPosRefire (mobj_t* actor)
{	
    // keep firing unless target got out of sight
    A_FaceTarget (actor);

    if (P_Random () < 40)
	return;

    if (!actor->target
	|| actor->target->health <= 0
	|| !P_CheckSight (actor, actor->target) )
    {
	P_SetMobjState (actor, actor->info->seestate);
    }
}


void A_SpidRefire (mobj_t* actor)
{	
    // keep firing unless target got out of sight
    A_FaceTarget (actor);

    if (P_Random () < 10)
	return;

    if (!actor->target
	|| actor->target->health <= 0
	|| !P_CheckSight (actor, actor->target) )
    {
	P_SetMobjState (actor, actor->info->seestate);
    }
}

void A_BspiAttack (mobj_t *actor)
{	
    if (!actor->target)
	return;
		
    A_FaceTarget (actor);

    // launch a missile
    P_SpawnMissile (actor, actor->target, MT_ARACHPLAZ);
}


//
// A_TroopAttack
//
void A_TroopAttack (mobj_t* actor)
{
    int		damage;
	
    if (!actor->target)
	return;
		
    A_FaceTarget (actor);
    if (P_CheckMeleeRange (actor))
    {
	S_StartSound (actor, sfx_claw);
	damage = (P_Random()%8+1)*3;
	P_DamageMobj (actor->target, actor, actor, damage);
	return;
    }

    
    // launch a missile
    P_SpawnMissile (actor, actor->target, MT_TROOPSHOT);
}


void A_SargAttack (mobj_t* actor)
{
    int		damage;

    if (!actor->target)
	return;
		
    A_FaceTarget (actor);
    if (P_CheckMeleeRange (actor))
    {
	damage = ((P_Random()%10)+1)*4;
	P_DamageMobj (actor->target, actor, actor, damage);
    }
}

void A_HeadAttack (mobj_t* actor)
{
    int		damage;
	
    if (!actor->target)
	return;
		
    A_FaceTarget (actor);
    if (P_CheckMeleeRange (actor))
    {
	damage = (P_Random()%6+1)*10;
	P_DamageMobj (actor->target, actor, actor, damage);
	return;
    }
    
    // launch a missile
    P_SpawnMissile (actor, actor->target, MT_HEADSHOT);
}

void A_CyberAttack (mobj_t* actor)
{	
    if (!actor->target)
	return;
		
    A_FaceTarget (actor);
    P_SpawnMissile (actor, actor->target, MT_ROCKET);
}


void A_BruisAttack (mobj_t* actor)
{
    int		damage;
	
    if (!actor->target)
	return;
		
    if (P_CheckMeleeRange (actor))
    {
	S_StartSound (actor, sfx_claw);
	damage = (P_Random()%8+1)*10;
	P_DamageMobj (actor->target, actor, actor, damage);
	return;
    }
    
    // launch a missile
    P_SpawnMissile (actor, actor->target, MT_BRUISERSHOT);
}


//
// A_SkelMissile
//
void A_SkelMissile (mobj_t* actor)
{	
    mobj_t*	mo;
	
    if (!actor->target)
	return;
		
    A_FaceTarget (actor);
    actor->z += 16*FRACUNIT;	// so missile spawns higher
    mo = P_SpawnMissile (actor, actor->target, MT_TRACER);
    actor->z -= 16*FRACUNIT;	// back to normal

    mo->x += mo->momx;
    mo->y += mo->momy;
    mo->tracer = actor->target;
}

int	TRACEANGLE = 0xc000000;

void A_Tracer (mobj_t* actor)
{
    angle_t	exact;
    fixed_t	dist;
    fixed_t	slope;
    mobj_t*	dest;
    mobj_t*	th;
		
    // RDOOM: vanilla tested gametic, which starts anywhere for the title
    // screen's demos (a Revenant put them out of sync); counted from the
    // demo's start instead, as PrBoom+ does (and from each level's
    // start under Boom rules)
    if ((gametic - basetic) & 3)
	return;
    
    // spawn a puff of smoke behind the rocket		
    P_SpawnPuff (actor->x, actor->y, actor->z);
	
    th = P_SpawnMobj (actor->x-actor->momx,
		      actor->y-actor->momy,
		      actor->z, MT_SMOKE);
    
    th->momz = FRACUNIT;
    th->tics -= P_Random()&3;
    if (th->tics < 1)
	th->tics = 1;
    
    // adjust direction
    dest = actor->tracer;
	
    if (!dest || dest->health <= 0)
	return;
    
    // change angle	
    exact = R_PointToAngle2 (actor->x,
			     actor->y,
			     dest->x,
			     dest->y);

    if (exact != actor->angle)
    {
	if (exact - actor->angle > 0x80000000)
	{
	    actor->angle -= TRACEANGLE;
	    if (exact - actor->angle < 0x80000000)
		actor->angle = exact;
	}
	else
	{
	    actor->angle += TRACEANGLE;
	    if (exact - actor->angle > 0x80000000)
		actor->angle = exact;
	}
    }
	
    exact = actor->angle>>ANGLETOFINESHIFT;
    actor->momx = FixedMul (actor->info->speed, finecosine[exact]);
    actor->momy = FixedMul (actor->info->speed, finesine[exact]);
    
    // change slope
    dist = P_AproxDistance (dest->x - actor->x,
			    dest->y - actor->y);
    
    dist = dist / actor->info->speed;

    if (dist < 1)
	dist = 1;
    slope = (dest->z+40*FRACUNIT - actor->z) / dist;

    if (slope < actor->momz)
	actor->momz -= FRACUNIT/8;
    else
	actor->momz += FRACUNIT/8;
}


void A_SkelWhoosh (mobj_t*	actor)
{
    if (!actor->target)
	return;
    A_FaceTarget (actor);
    S_StartSound (actor,sfx_skeswg);
}

void A_SkelFist (mobj_t*	actor)
{
    int		damage;

    if (!actor->target)
	return;
		
    A_FaceTarget (actor);
	
    if (P_CheckMeleeRange (actor))
    {
	damage = ((P_Random()%10)+1)*6;
	S_StartSound (actor, sfx_skepch);
	P_DamageMobj (actor->target, actor, actor, damage);
    }
}



//
// PIT_VileCheck
// Detect a corpse that could be raised.
//
mobj_t*		corpsehit;
mobj_t*		vileobj;
fixed_t		viletryx;
fixed_t		viletryy;
static int	viletryradius;	// RDOOM: MBF21: the healer's radius

boolean PIT_VileCheck (mobj_t*	thing)
{
    int		maxdist;
    boolean	check;
	
    if (!(thing->flags & MF_CORPSE) )
	return true;	// not a monster
    
    if (thing->tics != -1)
	return true;	// not lying still yet
    
    if (thing->info->raisestate == S_NULL)
	return true;	// monster doesn't have a raise state
    
    maxdist = thing->info->radius + viletryradius;
	
    if ( abs(thing->x - viletryx) > maxdist
	 || abs(thing->y - viletryy) > maxdist )
	return true;		// not actually touching
		
    corpsehit = thing;
    corpsehit->momx = corpsehit->momy = 0;
    if (comp[comp_vile])
    {
	corpsehit->height <<= 2;
	check = P_CheckPosition (corpsehit, corpsehit->x, corpsehit->y);
	corpsehit->height >>= 2;
    }
    else
    {
	// RDOOM: Boom rules test the monster's real size (no "ghosts"
	// raised from crushed gibs)
	int	height = corpsehit->height;
	int	radius = corpsehit->radius;

	corpsehit->height = corpsehit->info->height;
	corpsehit->radius = corpsehit->info->radius;
	corpsehit->flags |= MF_SOLID;
	check = P_CheckPosition (corpsehit, corpsehit->x, corpsehit->y);
	corpsehit->height = height;
	corpsehit->radius = radius;
	corpsehit->flags &= ~MF_SOLID;
    }

    if (!check)
	return true;		// doesn't fit here
		
    return false;		// got one, so stop checking
}



//
// A_VileChase
// Check for ressurecting a body
//
// RDOOM: MBF21's P_HealCorpse: A_VileChase's search, for any healer,
// radius, state and sound (A_HealChase). True if it raised one.
boolean P_HealCorpse (mobj_t* actor, int radius, int healstate, int healsound)
{
    int			xl;
    int			xh;
    int			yl;
    int			yh;
    
    int			bx;
    int			by;

    mobjinfo_t*		info;
    mobj_t*		temp;
	
    if (actor->movedir != DI_NODIR)
    {
	// check for corpses to raise
	viletryx =
	    actor->x + actor->info->speed*xspeed[actor->movedir];
	viletryy =
	    actor->y + actor->info->speed*yspeed[actor->movedir];

		viletryradius = radius;
	xl = (viletryx - bmaporgx - MAXRADIUS*2)>>MAPBLOCKSHIFT;
	xh = (viletryx - bmaporgx + MAXRADIUS*2)>>MAPBLOCKSHIFT;
	yl = (viletryy - bmaporgy - MAXRADIUS*2)>>MAPBLOCKSHIFT;
	yh = (viletryy - bmaporgy + MAXRADIUS*2)>>MAPBLOCKSHIFT;
	
	vileobj = actor;
	for (bx=xl ; bx<=xh ; bx++)
	{
	    for (by=yl ; by<=yh ; by++)
	    {
		// Call PIT_VileCheck to check
		// whether object is a corpse
		// that canbe raised.
		if (!P_BlockThingsIterator(bx,by,PIT_VileCheck))
		{
		    // got one!
		    temp = actor->target;
		    actor->target = corpsehit;
		    A_FaceTarget (actor);
		    actor->target = temp;
					
		    		    P_SetMobjState (actor, healstate);
		    S_StartSound (corpsehit, healsound);
		    info = corpsehit->info;
		    
		    P_SetMobjState (corpsehit,info->raisestate);
		    if (comp[comp_vile])
			corpsehit->height <<= 2;
		    else
		    {
			corpsehit->height = info->height;	// RDOOM: Boom
			corpsehit->radius = info->radius;
		    }
		    		    corpsehit->flags = info->flags;
		    // RDOOM: MBF's: it comes back on its healer's side
		    if (mbf_features)
		    {
			corpsehit->flags = (info->flags & ~MF_FRIEND)
			    | (actor->flags & MF_FRIEND);
			corpsehit->lastenemy = NULL;
			corpsehit->flags &= ~MF_JUSTHIT;
		    }
		    corpsehit->flags2 = info->flags2;
		    corpsehit->health = info->spawnhealth;
		    corpsehit->target = NULL;

		    return true;
		}
	    }
	}
    }
    return false;
}

void A_VileChase (mobj_t* actor)
{
    // (the Arch-vile's radius, whoever calls it: as DOOM did)
    if (!P_HealCorpse (actor, mobjinfo[MT_VILE].radius, S_VILE_HEAL1, sfx_slop))
	A_Chase (actor);	// Return to normal attack.
}


//
// A_VileStart
//
void A_VileStart (mobj_t* actor)
{
    S_StartSound (actor, sfx_vilatk);
}


//
// A_Fire
// Keep fire in front of player unless out of sight
//
void A_Fire (mobj_t* actor);

void A_StartFire (mobj_t* actor)
{
    S_StartSound(actor,sfx_flamst);
    A_Fire(actor);
}

void A_FireCrackle (mobj_t* actor)
{
    S_StartSound(actor,sfx_flame);
    A_Fire(actor);
}

void A_Fire (mobj_t* actor)
{
    mobj_t*	dest;
    unsigned	an;
		
    dest = actor->tracer;
    if (!dest)
	return;
		
    // don't move it if the vile lost sight
    if (!P_CheckSight (actor->target, dest) )
	return;

    an = dest->angle >> ANGLETOFINESHIFT;

    P_UnsetThingPosition (actor);
    actor->x = dest->x + FixedMul (24*FRACUNIT, finecosine[an]);
    actor->y = dest->y + FixedMul (24*FRACUNIT, finesine[an]);
    actor->z = dest->z;
    P_SetThingPosition (actor);
}



//
// A_VileTarget
// Spawn the hellfire
//
void A_VileTarget (mobj_t*	actor)
{
    mobj_t*	fog;
	
    if (!actor->target)
	return;

    A_FaceTarget (actor);

    fog = P_SpawnMobj (actor->target->x,
		       actor->target->x,
		       actor->target->z, MT_FIRE);
    
    actor->tracer = fog;
    fog->target = actor;
    fog->tracer = actor->target;
    A_Fire (fog);
}




//
// A_VileAttack
//
void A_VileAttack (mobj_t* actor)
{	
    mobj_t*	fire;
    int		an;
	
    if (!actor->target)
	return;
    
    A_FaceTarget (actor);

    if (!P_CheckSight (actor, actor->target) )
	return;

    S_StartSound (actor, sfx_barexp);
    P_DamageMobj (actor->target, actor, actor, 20);
    actor->target->momz = 1000*FRACUNIT/actor->target->info->mass;
	
    an = actor->angle >> ANGLETOFINESHIFT;

    fire = actor->tracer;

    if (!fire)
	return;
		
    // move the fire between the vile and the player
    fire->x = actor->target->x - FixedMul (24*FRACUNIT, finecosine[an]);
    fire->y = actor->target->y - FixedMul (24*FRACUNIT, finesine[an]);	
    P_RadiusAttack (fire, actor, 70 );
}




//
// Mancubus attack,
// firing three missiles (bruisers)
// in three different directions?
// Doesn't look like it. 
//
#define	FATSPREAD	(ANG90/8)

void A_FatRaise (mobj_t *actor)
{
    A_FaceTarget (actor);
    S_StartSound (actor, sfx_manatk);
}


void A_FatAttack1 (mobj_t* actor)
{
    mobj_t*	mo;
    int		an;
	
    A_FaceTarget (actor);
    // Change direction  to ...
    actor->angle += FATSPREAD;
    P_SpawnMissile (actor, actor->target, MT_FATSHOT);

    mo = P_SpawnMissile (actor, actor->target, MT_FATSHOT);
    mo->angle += FATSPREAD;
    an = mo->angle >> ANGLETOFINESHIFT;
    mo->momx = FixedMul (mo->info->speed, finecosine[an]);
    mo->momy = FixedMul (mo->info->speed, finesine[an]);
}

void A_FatAttack2 (mobj_t* actor)
{
    mobj_t*	mo;
    int		an;

    A_FaceTarget (actor);
    // Now here choose opposite deviation.
    actor->angle -= FATSPREAD;
    P_SpawnMissile (actor, actor->target, MT_FATSHOT);

    mo = P_SpawnMissile (actor, actor->target, MT_FATSHOT);
    mo->angle -= FATSPREAD*2;
    an = mo->angle >> ANGLETOFINESHIFT;
    mo->momx = FixedMul (mo->info->speed, finecosine[an]);
    mo->momy = FixedMul (mo->info->speed, finesine[an]);
}

void A_FatAttack3 (mobj_t*	actor)
{
    mobj_t*	mo;
    int		an;

    A_FaceTarget (actor);
    
    mo = P_SpawnMissile (actor, actor->target, MT_FATSHOT);
    mo->angle -= FATSPREAD/2;
    an = mo->angle >> ANGLETOFINESHIFT;
    mo->momx = FixedMul (mo->info->speed, finecosine[an]);
    mo->momy = FixedMul (mo->info->speed, finesine[an]);

    mo = P_SpawnMissile (actor, actor->target, MT_FATSHOT);
    mo->angle += FATSPREAD/2;
    an = mo->angle >> ANGLETOFINESHIFT;
    mo->momx = FixedMul (mo->info->speed, finecosine[an]);
    mo->momy = FixedMul (mo->info->speed, finesine[an]);
}


//
// SkullAttack
// Fly at the player like a missile.
//
#define	SKULLSPEED		(20*FRACUNIT)

void A_SkullAttack (mobj_t* actor)
{
    mobj_t*		dest;
    angle_t		an;
    int			dist;

    if (!actor->target)
	return;
		
    dest = actor->target;	
    actor->flags |= MF_SKULLFLY;

    S_StartSound (actor, actor->info->attacksound);
    A_FaceTarget (actor);
    an = actor->angle >> ANGLETOFINESHIFT;
    actor->momx = FixedMul (SKULLSPEED, finecosine[an]);
    actor->momy = FixedMul (SKULLSPEED, finesine[an]);
    dist = P_AproxDistance (dest->x - actor->x, dest->y - actor->y);
    dist = dist / SKULLSPEED;
    
    if (dist < 1)
	dist = 1;
    actor->momz = (dest->z+(dest->height>>1) - actor->z) / dist;
}


//
// A_PainShootSkull
// Spawn a lost soul and launch it at the target
//
void
A_PainShootSkull
( mobj_t*	actor,
  angle_t	angle )
{
    fixed_t	x;
    fixed_t	y;
    fixed_t	z;
    
    mobj_t*	newmobj;
    angle_t	an;
    int		prestep;
    int		count;
    thinker_t*	currentthinker;

    // RDOOM: Boom rules have no 20-skull limit
    if (comp[comp_pain])
    {
    // count total number of skull currently on the level
    count = 0;

    currentthinker = thinkercap.next;
    while (currentthinker != &thinkercap)
    {
	if (   (currentthinker->function.acp1 == (actionf_p1)P_MobjThinker)
	    && ((mobj_t *)currentthinker)->type == MT_SKULL)
	    count++;
	currentthinker = currentthinker->next;
    }

    // if there are allready 20 skulls on the level,
    // don't spit another one
    if (count > 20)
	return;
    }


    // okay, there's playe for another one
    an = angle >> ANGLETOFINESHIFT;
    
    prestep =
	4*FRACUNIT
	+ 3*(actor->info->radius + mobjinfo[MT_SKULL].radius)/2;
    
    x = actor->x + FixedMul (prestep, finecosine[an]);
    y = actor->y + FixedMul (prestep, finesine[an]);
    z = actor->z + 8*FRACUNIT;
		
    if (comp[comp_skull])
	newmobj = P_SpawnMobj (x , y, z, MT_SKULL);
    else
    {
	// RDOOM: Boom rules don't spit a Lost Soul through a wall or a
	// blocking line, and kill one that lands outside its sector's
	// floor-to-ceiling span.
	if (Check_Sides (actor, x, y))
	    return;

	newmobj = P_SpawnMobj (x, y, z, MT_SKULL);

	if (newmobj->z > newmobj->subsector->sector->ceilingheight
	    - newmobj->height
	    || newmobj->z < newmobj->subsector->sector->floorheight)
	{
	    P_DamageMobj (newmobj, actor, actor, 10000);
	    return;
	}
    }

    // Check for movements.
    if (!P_TryMove (newmobj, newmobj->x, newmobj->y))
    {
	// kill it immediately
	P_DamageMobj (newmobj,actor,actor,10000);	
	return;
    }
		
    newmobj->target = actor->target;
    A_SkullAttack (newmobj);
}


//
// A_PainAttack
// Spawn a lost soul and launch it at the target
// 
void A_PainAttack (mobj_t* actor)
{
    if (!actor->target)
	return;

    A_FaceTarget (actor);
    A_PainShootSkull (actor, actor->angle);
}


void A_PainDie (mobj_t* actor)
{
    A_Fall (actor);
    A_PainShootSkull (actor, actor->angle+ANG90);
    A_PainShootSkull (actor, actor->angle+ANG180);
    A_PainShootSkull (actor, actor->angle+ANG270);
}






void A_Scream (mobj_t* actor)
{
    int		sound;
	
    switch (actor->info->deathsound)
    {
      case 0:
	return;
		
      case sfx_podth1:
      case sfx_podth2:
      case sfx_podth3:
	sound = sfx_podth1 + P_Random ()%3;
	break;
		
      case sfx_bgdth1:
      case sfx_bgdth2:
	sound = sfx_bgdth1 + P_Random ()%2;
	break;
	
      default:
	sound = actor->info->deathsound;
	break;
    }

    // Check for bosses.
    if (actor->flags2 & (MF2_BOSS | MF2_FULLVOLSOUNDS))	// RDOOM: MBF21's
    {
	// full volume
	S_StartSound (NULL, sound);
    }
    else
	S_StartSound (actor, sound);
}


void A_XScream (mobj_t* actor)
{
    S_StartSound (actor, sfx_slop);	
}

void A_Pain (mobj_t* actor)
{
    if (actor->info->painsound)
	S_StartSound (actor, actor->info->painsound);	
}



void A_Fall (mobj_t *actor)
{
    // actor is on ground, it can be walked over
    actor->flags &= ~MF_SOLID;

    // So change this if corpse objects
    // are meant to be obstacles.
}


//
// A_Explode
//
void A_Explode (mobj_t* thingy)
{
    P_RadiusAttack ( thingy, thingy->target, 128 );
}


//
// A_BossDeath
// Possibly trigger special effects
// if on first boss level
//
//
// RDOOM: UMAPINFO's bossaction: when the last monster of a listed type
// dies, the listed line special runs with its tag (run as line 0, by the
// first living player, so DOOM's own code checks and runs it as usual);
// "bossaction = clear" means none at all, not even DOOM's own.
//
static void A_UmiBossDeath (mobj_t* mo, const umi_map_t* umi)
{
    thinker_t*	th;
    mobj_t*	mo2;
    int		i, k, found = 0;

    for (k = 0; k < umi->numboss; k++)
	if (umi->boss[k].type == mo->type)
	    found = 1;
    if (!found || !numlines)
	return;
    for (i=0 ; i<MAXPLAYERS ; i++)
	if (playeringame[i] && players[i].health > 0 && players[i].mo)
	    break;
    if (i==MAXPLAYERS)
	return;
    for (th = thinkercap.next ; th != &thinkercap ; th=th->next)
    {
	if (th->function.acp1 != (actionf_p1)P_MobjThinker)
	    continue;
	mo2 = (mobj_t *)th;
	if (mo2 != mo && mo2->type == mo->type && mo2->health > 0)
	    return;
    }
    for (k = 0; k < umi->numboss; k++)
	if (umi->boss[k].type == mo->type)
	{
	    short special = lines[0].special, tag = lines[0].tag;
	    lines[0].special = umi->boss[k].special;
	    lines[0].tag = umi->boss[k].tag;
	    if (!P_UseSpecialLine (players[i].mo, &lines[0], 0, true))
		P_CrossSpecialLine (&lines[0], 0, players[i].mo, true);
	    lines[0].special = special;
	    lines[0].tag = tag;
	}
}

// (RDOOM: the bosses are MBF21's flags, set on DOOM's own bosses unless
// a patch says otherwise)
void A_BossDeath (mobj_t* mo)
{
    thinker_t*	th;
    mobj_t*	mo2;
    line_t	junk;
    int		i;

    {
	umi_map_t *umi = UMI_Current (gameepisode, gamemap);
	if (umi && umi->numboss >= 0)
	{
	    A_UmiBossDeath (mo, umi);
	    return;
	}
    }
		
    if ( gamemode == commercial)
    {
	if (gamemap != 7)
	    return;
		
	if (!(mo->flags2 & (MF2_MAP07BOSS1 | MF2_MAP07BOSS2)))
	    return;
    }
    else
    {
	switch(gameepisode)
	{
	  case 1:
	    if (gamemap != 8)
		return;

	    if (!(mo->flags2 & MF2_E1M8BOSS))
		return;
	    break;
	    
	  case 2:
	    if (gamemap != 8)
		return;

	    if (!(mo->flags2 & MF2_E2M8BOSS))
		return;
	    break;
	    
	  case 3:
	    if (gamemap != 8)
		return;
	    
	    if (!(mo->flags2 & MF2_E3M8BOSS))
		return;
	    
	    break;
	    
	  case 4:
	    switch(gamemap)
	    {
	      case 6:
		if (!(mo->flags2 & MF2_E4M6BOSS))
		    return;
		break;
		
	      case 8: 
		if (!(mo->flags2 & MF2_E4M8BOSS))
		    return;
		break;
		
	      default:
		return;
		break;
	    }
	    break;
	    
	  default:
	    if (gamemap != 8)
		return;
	    break;
	}
		
    }

    
    // make sure there is a player alive for victory
    for (i=0 ; i<MAXPLAYERS ; i++)
	if (playeringame[i] && players[i].health > 0)
	    break;
    
    if (i==MAXPLAYERS)
	return;	// no one left alive, so do not end game
    
    // scan the remaining thinkers to see
    // if all bosses are dead
    for (th = thinkercap.next ; th != &thinkercap ; th=th->next)
    {
	if (th->function.acp1 != (actionf_p1)P_MobjThinker)
	    continue;
	
	mo2 = (mobj_t *)th;
	if (mo2 != mo
	    && mo2->type == mo->type
	    && mo2->health > 0)
	{
	    // other boss not dead
	    return;
	}
    }
	
    // victory!
    if ( gamemode == commercial)
    {
	if (gamemap == 7)
	{
	    if (mo->flags2 & MF2_MAP07BOSS1)
	    {
		junk.tag = 666;
		EV_DoFloor(&junk,lowerFloorToLowest);
		return;
	    }
	    
	    if (mo->flags2 & MF2_MAP07BOSS2)
	    {
		junk.tag = 667;
		EV_DoFloor(&junk,raiseToTexture);
		return;
	    }
	}
    }
    else
    {
	switch(gameepisode)
	{
	  case 1:
	    junk.tag = 666;
	    EV_DoFloor (&junk, lowerFloorToLowest);
	    return;
	    break;
	    
	  case 4:
	    switch(gamemap)
	    {
	      case 6:
		junk.tag = 666;
		EV_DoDoor (&junk, blazeOpen);
		return;
		break;
		
	      case 8:
		junk.tag = 666;
		EV_DoFloor (&junk, lowerFloorToLowest);
		return;
		break;
	    }
	}
    }
	
    G_ExitLevel ();
}


void A_Hoof (mobj_t* mo)
{
    S_StartSound (mo, sfx_hoof);
    A_Chase (mo);
}

void A_Metal (mobj_t* mo)
{
    S_StartSound (mo, sfx_metal);
    A_Chase (mo);
}

void A_BabyMetal (mobj_t* mo)
{
    S_StartSound (mo, sfx_bspwlk);
    A_Chase (mo);
}

void
A_OpenShotgun2
( player_t*	player,
  pspdef_t*	psp )
{
    S_StartSound (player->mo, sfx_dbopn);
}

void
A_LoadShotgun2
( player_t*	player,
  pspdef_t*	psp )
{
    S_StartSound (player->mo, sfx_dbload);
}

void
A_ReFire
( player_t*	player,
  pspdef_t*	psp );

void
A_CloseShotgun2
( player_t*	player,
  pspdef_t*	psp )
{
    S_StartSound (player->mo, sfx_dbcls);
    A_ReFire(player,psp);
}



mobj_t*		braintargets[32];
int		numbraintargets;
int		braintargeton;

void A_BrainAwake (mobj_t* mo)
{
    thinker_t*	thinker;
    mobj_t*	m;
	
    // find all the target spots
    numbraintargets = 0;
    braintargeton = 0;
	
    thinker = thinkercap.next;
    for (thinker = thinkercap.next ;
	 thinker != &thinkercap ;
	 thinker = thinker->next)
    {
	if (thinker->function.acp1 != (actionf_p1)P_MobjThinker)
	    continue;	// not a mobj

	m = (mobj_t *)thinker;

	if (m->type == MT_BOSSTARGET )
	{
	    braintargets[numbraintargets] = m;
	    numbraintargets++;
	}
    }
	
    S_StartSound (NULL,sfx_bossit);
}


void A_BrainPain (mobj_t*	mo)
{
    S_StartSound (NULL,sfx_bospn);
}


void A_BrainScream (mobj_t*	mo)
{
    int		x;
    int		y;
    int		z;
    mobj_t*	th;
	
    for (x=mo->x - 196*FRACUNIT ; x< mo->x + 320*FRACUNIT ; x+= FRACUNIT*8)
    {
	y = mo->y - 320*FRACUNIT;
	z = 128 + P_Random()*2*FRACUNIT;
	th = P_SpawnMobj (x,y,z, MT_ROCKET);
	th->momz = P_Random()*512;

	P_SetMobjState (th, S_BRAINEXPLODE1);

	th->tics -= P_Random()&7;
	if (th->tics < 1)
	    th->tics = 1;
    }
	
    S_StartSound (NULL,sfx_bosdth);
}



void A_BrainExplode (mobj_t* mo)
{
    int		x;
    int		y;
    int		z;
    mobj_t*	th;
	
    x = mo->x + (P_Random () - P_Random ())*2048;
    y = mo->y;
    z = 128 + P_Random()*2*FRACUNIT;
    th = P_SpawnMobj (x,y,z, MT_ROCKET);
    th->momz = P_Random()*512;

    P_SetMobjState (th, S_BRAINEXPLODE1);

    th->tics -= P_Random()&7;
    if (th->tics < 1)
	th->tics = 1;
}


void A_BrainDie (mobj_t*	mo)
{
    G_ExitLevel ();
}

void A_BrainSpit (mobj_t*	mo)
{
    mobj_t*	targ;
    mobj_t*	newmobj;
    
    static int	easy = 0;
	
    easy ^= 1;
    if (gameskill <= sk_easy && (!easy))
	return;
		
    // shoot a cube at current target
    targ = braintargets[braintargeton];
    braintargeton = (braintargeton+1)%numbraintargets;

    // spawn brain missile
    newmobj = P_SpawnMissile (mo, targ, MT_SPAWNSHOT);
    newmobj->target = targ;
    newmobj->reactiontime =
	((targ->y - mo->y)/newmobj->momy) / newmobj->state->tics;

    S_StartSound(NULL, sfx_bospit);
}



void A_SpawnFly (mobj_t* mo);

// travelling cube sound
void A_SpawnSound (mobj_t* mo)	
{
    S_StartSound (mo,sfx_boscub);
    A_SpawnFly(mo);
}

void A_SpawnFly (mobj_t* mo)
{
    mobj_t*	newmobj;
    mobj_t*	fog;
    mobj_t*	targ;
    int		r;
    mobjtype_t	type;
	
    if (--mo->reactiontime)
	return;	// still flying
	
    targ = mo->target;

    // First spawn teleport fog.
    fog = P_SpawnMobj (targ->x, targ->y, targ->z, MT_SPAWNFIRE);
    S_StartSound (fog, sfx_telept);

    // Randomly select monster to spawn.
    r = P_Random ();

    // Probability distribution (kind of :),
    // decreasing likelihood.
    if ( r<50 )
	type = MT_TROOP;
    else if (r<90)
	type = MT_SERGEANT;
    else if (r<120)
	type = MT_SHADOWS;
    else if (r<130)
	type = MT_PAIN;
    else if (r<160)
	type = MT_HEAD;
    else if (r<162)
	type = MT_VILE;
    else if (r<172)
	type = MT_UNDEAD;
    else if (r<192)
	type = MT_BABY;
    else if (r<222)
	type = MT_FATSO;
    else if (r<246)
	type = MT_KNIGHT;
    else
	type = MT_BRUISER;		

    newmobj	= P_SpawnMobj (targ->x, targ->y, targ->z, type);
    if (P_LookForTargets (newmobj, true) )	// RDOOM: Boom's
	P_SetMobjState (newmobj, newmobj->info->seestate);
	
    // telefrag anything in this spot
    P_TeleportMove (newmobj, newmobj->x, newmobj->y);

    // remove self (i.e., cube).
    P_RemoveMobj (mo);
}



void A_PlayerScream (mobj_t* mo)
{
    // Default death sound.
    int		sound = sfx_pldeth;
	
    if ( (gamemode == commercial)
	&& 	(mo->health < -50))
    {
	// IF THE PLAYER DIES
	// LESS THAN -50% WITHOUT GIBBING
	sound = sfx_pdiehi;
    }
    
    S_StartSound (mo, sound);
}

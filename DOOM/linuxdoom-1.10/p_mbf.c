//
// p_mbf.c - RDOOM: MBF's and MBF21's code pointers (v1.9.0).
//
// The actions DEHACKED patches give frames beyond DOOM's own: MBF's
// (killough 1998: A_Spawn, A_RandomJump, A_LineEffect, ... "inspired by
// Len Pitre") with their two numbers in the frame's Unknown 1 and 2
// (misc1, misc2), and MBF21's (2021: parameterized attacks, jumps and
// flags) with up to eight arguments (args). Ported from Woof! and
// dsda-doom (GPL-2.0-or-later; MBF by Lee Killough, MBF21 by the
// kraflab/dsda-doom, Woof! and Eternity contributors).
//
// MBF's act only in games played by MBF's rules (mbf_features), MBF21's
// by MBF21's (mbf21), as in those ports: a patch for an older game that
// happened to name one plays as it did there.
//

#include <stdlib.h>
#include <stdint.h>

#include "doomdef.h"
#include "doomstat.h"
#include "d_player.h"
#include "m_random.h"
#include "i_system.h"
#include "p_local.h"
#include "p_spec.h"
#include "p_inter.h"
#include "r_main.h"
#include "r_state.h"
#include "s_sound.h"
#include "sounds.h"
#include "tables.h"
#include "info.h"
#include "p_boom.h"
#include "deh.h"
#include "p_mbf.h"

extern mobj_t*	linetarget;		// p_map.c
extern fixed_t	bulletslope;		// p_pspr.c
void	P_BulletSlope (mobj_t* mo);	// p_pspr.c
boolean	P_CheckAmmo (player_t* player);	// p_pspr.c
void	A_FaceTarget (mobj_t* actor);	// p_enemy.c
void	A_Chase (mobj_t* actor);
void	A_Explode (mobj_t* actor);
boolean	P_CheckMeleeRange (mobj_t* actor);
boolean	P_CheckRange (mobj_t* actor, fixed_t range);
boolean	P_HealCorpse (mobj_t* actor, int radius, int healstate, int healsound);
void	P_CheckMissileSpawn (mobj_t* th);	// p_mobj.c
void	P_SetPsprite (player_t* player, int position, statenum_t stnum);

#define ANG1		(ANG45 / 45)
#define ANGLE_MAX	0xffffffffu


//
// Helpers
//

// MBF21 writes angles as degrees in fixed point
angle_t FixedToAngle (fixed_t a)
{
    return (angle_t) (((uint64_t) (uint32_t) a * ANG1) >> FRACBITS);
}

static fixed_t AngleToSlope (int a)
{
    if (a > (int) ANG90)
	return finetangent[0];
    else if (-a > (int) ANG90)
	return finetangent[FINEANGLES/2 - 1];
    else
	return finetangent[(ANG90 - a) >> ANGLETOFINESHIFT];
}

fixed_t DegToSlope (fixed_t a)
{
    if (a >= 0)
	return AngleToSlope (FixedToAngle (a));
    else
	return AngleToSlope (-(int) FixedToAngle (-a));
}

// a random angle in (-spread, spread), spread in degrees (fixed point)
static int P_RandomHitscanAngle (fixed_t spread)
{
    int64_t	spread_bam;
    int		t;

    spread_bam = spread < 0 ? FixedToAngle (-spread) : FixedToAngle (spread);
    t = P_Random ();
    return (int) ((spread_bam * (t - P_Random ())) / 255);
}

static int P_RandomHitscanSlope (fixed_t spread)
{
    int angle = P_RandomHitscanAngle (spread);

    return AngleToSlope (angle);
}

// is t2 inside t1's field of view?
boolean P_CheckFov (mobj_t* t1, mobj_t* t2, angle_t fov)
{
    angle_t angle = R_PointToAngle2 (t1->x, t1->y, t2->x, t2->y);
    angle_t minang = t1->angle - fov / 2;
    angle_t maxang = t1->angle + fov / 2;

    return minang > maxang ? angle >= minang || angle <= maxang
			   : angle >= minang && angle <= maxang;
}

// which way source turns to face target (1 clockwise), and how far
static int P_FaceMobj (mobj_t* source, mobj_t* target, angle_t* delta)
{
    angle_t	angle1 = source->angle;
    angle_t	angle2 = R_PointToAngle2 (source->x, source->y, target->x, target->y);
    angle_t	diff;

    if (angle2 > angle1)
    {
	diff = angle2 - angle1;
	if (diff > ANG180)
	{
	    *delta = ANGLE_MAX - diff;
	    return 0;
	}
	*delta = diff;
	return 1;
    }
    diff = angle1 - angle2;
    if (diff > ANG180)
    {
	*delta = ANGLE_MAX - diff;
	return 1;
    }
    *delta = diff;
    return 0;
}

static boolean P_SeekerMissile (mobj_t* actor, mobj_t** seekTarget,
				angle_t thresh, angle_t turnMax, boolean seekcenter)
{
    int		dir, dist;
    angle_t	delta, angle;
    mobj_t*	target = *seekTarget;

    if (!target)
	return false;
    if (!(target->flags & MF_SHOOTABLE))
    {
	*seekTarget = NULL;		// target died
	return false;
    }
    dir = P_FaceMobj (actor, target, &delta);
    if (delta > thresh)
    {
	delta >>= 1;
	if (delta > turnMax)
	    delta = turnMax;
    }
    if (dir)
	actor->angle += delta;
    else
	actor->angle -= delta;
    angle = actor->angle >> ANGLETOFINESHIFT;
    actor->momx = FixedMul (actor->info->speed, finecosine[angle]);
    actor->momy = FixedMul (actor->info->speed, finesine[angle]);
    if (actor->z + actor->height < target->z
	|| target->z + target->height < actor->z || seekcenter)
    {
	dist = P_AproxDistance (target->x - actor->x, target->y - actor->y);
	dist = actor->info->speed ? dist / actor->info->speed : 1;
	if (dist < 1)
	    dist = 1;
	actor->momz = (target->z + (seekcenter ? target->height / 2 : 0)
		       - actor->z) / dist;
    }
    return true;
}

// a shootable thing in one blockmap block, worth seeking (Hexen's)
static mobj_t* RoughBlockCheck (mobj_t* mo, int index, angle_t fov)
{
    mobj_t*	link;

    for (link = blocklinks[index]; link; link = link->bnext)
    {
	if (!(link->flags & MF_SHOOTABLE))
	    continue;
	if (link == mo->target)
	    continue;
	// not its own side, unless infighting or deathmatch
	if (mo->target && !((link->flags ^ mo->target->flags) & MF_FRIEND)
	    && mo->target->target != link
	    && !(deathmatch && link->player && mo->target->player))
	    continue;
	if (fov > 0 && !P_CheckFov (mo, link, fov))
	    continue;
	if (!P_CheckSight (mo, link))
	    continue;
	return link;
    }
    return NULL;
}

// the nearest worthy target in rings of blocks around mo, distance in
// blocks (128 units)
static mobj_t* P_RoughTargetSearch (mobj_t* mo, angle_t fov, int distance)
{
    int		startX = (mo->x - bmaporgx) >> MAPBLOCKSHIFT;
    int		startY = (mo->y - bmaporgy) >> MAPBLOCKSHIFT;
    int		count, bx, by;
    mobj_t*	target;

    if (startX >= 0 && startX < bmapwidth && startY >= 0 && startY < bmapheight
	&& (target = RoughBlockCheck (mo, startY * bmapwidth + startX, fov)))
	return target;
    for (count = 1; count <= distance; count++)
    {
	int x0 = startX - count, x1 = startX + count;
	int y0 = startY - count, y1 = startY + count;

	// the ring's blocks: top and bottom rows, then the sides
	for (by = y0; by <= y1; by++)
	{
	    if (by < 0 || by >= bmapheight)
		continue;
	    for (bx = x0; bx <= x1; bx++)
	    {
		if (bx < 0 || bx >= bmapwidth)
		    continue;
		if (by != y0 && by != y1 && bx != x0 && bx != x1)
		    continue;
		if ((target = RoughBlockCheck (mo, by * bmapwidth + bx, fov)))
		    return target;
	    }
	}
    }
    return NULL;
}


//
// MBF's (killough 1998)
//

// A_Die: kill itself
void A_Die (mobj_t* actor)
{
    if (!mbf_features)
	return;
    P_DamageMobj (actor, NULL, NULL, actor->health);
}

// A_Detonate: A_Explode with the thing's damage as damage and radius
void A_Detonate (mobj_t* mo)
{
    if (!mbf_features)
	return;
    P_RadiusAttackMBF (mo, mo->target, mo->info->damage, mo->info->damage);
}

// A_Mushroom: an explosion that throws fireballs up and around
// (Linguica's idea); misc1 how high, misc2 how fast
void A_Mushroom (mobj_t* actor)
{
    int		i, j, n = actor->info->damage;
    fixed_t	misc1 = actor->state->misc1 ? actor->state->misc1 : FRACUNIT * 4;
    fixed_t	misc2 = actor->state->misc2 ? actor->state->misc2 : FRACUNIT / 2;

    if (!mbf_features)
	return;
    A_Explode (actor);
    for (i = -n; i <= n; i += 8)
	for (j = -n; j <= n; j += 8)
	{
	    mobj_t	target = *actor, *mo;

	    target.x += i << FRACBITS;
	    target.y += j << FRACBITS;
	    target.z += P_AproxDistance (i, j) * misc1;
	    mo = P_SpawnMissile (actor, &target, MT_FATSHOT);
	    mo->momx = FixedMul (mo->momx, misc2);
	    mo->momy = FixedMul (mo->momy, misc2);
	    mo->momz = FixedMul (mo->momz, misc2);
	    mo->flags &= ~MF_NOGRAVITY;
	}
}

// A_Spawn: a thing of type misc1 (1-based), misc2 units up
void A_Spawn (mobj_t* mo)
{
    if (!mbf_features)
	return;
    if (mo->state->misc1 > 0 && mo->state->misc1 <= num_mobj_types)
    {
	mobj_t* newmobj = P_SpawnMobj (mo->x, mo->y,
				       (mo->state->misc2 << FRACBITS) + mo->z,
				       mo->state->misc1 - 1);
	// MBF's: the spawn is on its spawner's side (comp_friendlyspawn:
	// on in MBF, off from MBF21)
	if (!mbf21)
	    newmobj->flags = (newmobj->flags & ~MF_FRIEND)
		| (mo->flags & MF_FRIEND);
    }
}

// A_Turn, A_Face: turn by / to misc1 degrees
void A_Turn (mobj_t* mo)
{
    if (!mbf_features)
	return;
    mo->angle += (angle_t) (((uint64_t) mo->state->misc1 << 32) / 360);
}

void A_Face (mobj_t* mo)
{
    if (!mbf_features)
	return;
    mo->angle = (angle_t) (((uint64_t) mo->state->misc1 << 32) / 360);
}

// A_Scratch: a melee attack of misc1 damage, sound misc2
void A_Scratch (mobj_t* mo)
{
    if (!mbf_features || !mo->target)
	return;
    A_FaceTarget (mo);
    if (P_CheckMeleeRange (mo))
    {
	if (mo->state->misc2)
	    S_StartSound (mo, mo->state->misc2);
	P_DamageMobj (mo->target, mo, mo, mo->state->misc1);
    }
}

// A_PlaySound: sound misc1; everywhere (full volume) if misc2
void A_PlaySound (mobj_t* mo)
{
    if (!mbf_features)
	return;
    if (mo->state->misc1 > 0 && mo->state->misc1 < num_sfx)
	S_StartSound (mo->state->misc2 ? NULL : mo, mo->state->misc1);
}

// A_RandomJump: to frame misc1, with a chance of misc2 in 256
void A_RandomJump (mobj_t* mo)
{
    if (!mbf_features)
	return;
    if (P_Random () < mo->state->misc2)
	P_SetMobjState (mo, mo->state->misc1);
}

// A_LineEffect: a linedef special (misc1) as if this thing used or
// crossed a line tagged misc2; once, if the special is used up
void A_LineEffect (mobj_t* mo)
{
    static player_t	player;	// a stand-in, alive
    line_t		junk;
    player_t*		oldplayer;

    if (!mbf_features || (mo->intflags & MIF_LINEDONE) || !numlines)
	return;
    junk = *lines;
    if (!(junk.special = (short) mo->state->misc1))
	return;
    oldplayer = mo->player;
    mo->player = &player;
    player.health = 100;
    junk.tag = (short) mo->state->misc2;
    if (!P_UseSpecialLine (mo, &junk, 0, false))
	P_CrossSpecialLine (&junk, 0, mo, false);
    if (!junk.special)
	mo->intflags |= MIF_LINEDONE;
    mo->player = oldplayer;
}

// A_BetaSkullAttack: the beta's lost soul attack, from where it is
void A_BetaSkullAttack (mobj_t* actor)
{
    int damage;

    if (!mbf_features || !actor->target || actor->target->type == MT_SKULL)
	return;
    if (actor->info->attacksound)
	S_StartSound (actor, actor->info->attacksound);
    A_FaceTarget (actor);
    damage = (P_Random () % 8 + 1) * actor->info->damage;
    P_DamageMobj (actor->target, actor, actor, damage);
}

// A_Stop: stop moving
void A_Stop (mobj_t* actor)
{
    if (!mbf_features)
	return;
    actor->momx = actor->momy = actor->momz = 0;
}

// A_FireOldBFG: the beta's BFG, a stream of plasma balls
void A_FireOldBFG (player_t* player, pspdef_t* psp)
{
    int		type = MT_PLASMA1;
    void	P_Thrust (player_t* player, angle_t angle, fixed_t move);

    (void) psp;
    if (!mbf_features)
	return;
    if (weapon_recoil && !(player->mo->flags & MF_NOCLIP))
	P_Thrust (player, ANG180 + player->mo->angle, 512 * 20);	// the plasma gun's recoil, a quarter
    player->ammo[weaponinfo[player->readyweapon].ammo]--;
    player->extralight = 2;
    do
    {
	mobj_t*	th;
	mobj_t*	mo = player->mo;
	angle_t	an = mo->angle;
	angle_t	an1 = ((P_Random () & 127) - 64) * (ANG90 / 768) + an;
	angle_t	an2 = ((P_Random () & 127) - 64) * (ANG90 / 640) + ANG90;

	th = P_SpawnMobj (mo->x, mo->y,
			  mo->z + 62 * FRACUNIT - player->psprites[ps_weapon].sy, type);
	th->target = mo;
	th->angle = an1;
	th->momx = finecosine[an1 >> ANGLETOFINESHIFT] * 25;
	th->momy = finesine[an1 >> ANGLETOFINESHIFT] * 25;
	th->momz = finetangent[an2 >> ANGLETOFINESHIFT] * 25;
	P_CheckMissileSpawn (th);
    } while (type != MT_PLASMA2 && (type = MT_PLASMA2));
}


//
// MBF21's
//

// A_SpawnObject: args: type (1-based), angle, x, y, z offsets, x, y, z
// velocities
void A_SpawnObject (mobj_t* actor)
{
    const int*	a = actor->state->args;
    angle_t	an;
    int		fan, dx, dy;
    mobj_t*	mo;

    if (!mbf21 || a[0] <= 0 || a[0] > num_mobj_types)
	return;
    an = actor->angle + (angle_t) (((int64_t) a[1] << 16) / 360);
    fan = an >> ANGLETOFINESHIFT;
    dx = FixedMul (a[2], finecosine[fan]) - FixedMul (a[3], finesine[fan]);
    dy = FixedMul (a[2], finesine[fan]) + FixedMul (a[3], finecosine[fan]);
    mo = P_SpawnMobj (actor->x + dx, actor->y + dy, actor->z + a[4], a[0] - 1);
    if (!mo)
	return;
    mo->angle = an;
    mo->momx = FixedMul (a[5], finecosine[fan]) - FixedMul (a[6], finesine[fan]);
    mo->momy = FixedMul (a[5], finesine[fan]) + FixedMul (a[6], finecosine[fan]);
    mo->momz = a[7];
    if (mo->info->flags & (MF_MISSILE | MF_BOUNCES))
    {
	if (actor->info->flags & (MF_MISSILE | MF_BOUNCES))
	{
	    mo->target = actor->target;
	    mo->tracer = actor->tracer;
	}
	else
	{
	    mo->target = actor;
	    mo->tracer = actor->target;
	}
    }
}

// A_MonsterProjectile: type, angle, pitch, x/y offset, z offset
void A_MonsterProjectile (mobj_t* actor)
{
    const int*	a = actor->state->args;
    mobj_t*	mo;
    int		an;

    if (!mbf21 || !actor->target || a[0] <= 0 || a[0] > num_mobj_types)
	return;
    A_FaceTarget (actor);
    mo = P_SpawnMissile (actor, actor->target, a[0] - 1);
    if (!mo)
	return;
    mo->angle += (angle_t) (((int64_t) a[1] << 16) / 360);
    an = mo->angle >> ANGLETOFINESHIFT;
    mo->momx = FixedMul (mo->info->speed, finecosine[an]);
    mo->momy = FixedMul (mo->info->speed, finesine[an]);
    mo->momz += FixedMul (mo->info->speed, DegToSlope (a[2]));
    an = (actor->angle - ANG90) >> ANGLETOFINESHIFT;
    mo->x += FixedMul (a[3], finecosine[an]);
    mo->y += FixedMul (a[3], finesine[an]);
    mo->z += a[4];
    mo->tracer = actor->target;
}

// A_MonsterBulletAttack: h spread, v spread, bullets, damage base, mod
void A_MonsterBulletAttack (mobj_t* actor)
{
    const int*	a = actor->state->args;
    int		aimslope, i, damage, slope;

    if (!mbf21 || !actor->target)
	return;
    A_FaceTarget (actor);
    S_StartSound (actor, actor->info->attacksound);
    aimslope = P_AimLineAttack (actor, actor->angle, MISSILERANGE);
    for (i = 0; i < a[2]; i++)
    {
	angle_t angle;
	damage = (P_Random () % (a[4] ? a[4] : 1) + 1) * a[3];
	angle = actor->angle + (angle_t) P_RandomHitscanAngle (a[0]);
	slope = aimslope + P_RandomHitscanSlope (a[1]);
	P_LineAttack (actor, angle, MISSILERANGE, slope, damage);
    }
}

// A_MonsterMeleeAttack: damage base, mod, hit sound, range
void A_MonsterMeleeAttack (mobj_t* actor)
{
    const int*	a = actor->state->args;
    int		range, damage;

    if (!mbf21 || !actor->target)
	return;
    range = a[3] ? a[3] : actor->info->meleerange;
    range += actor->target->info->radius - 20 * FRACUNIT;
    A_FaceTarget (actor);
    if (!P_CheckRange (actor, range))
	return;
    if (a[2] > 0 && a[2] < num_sfx)
	S_StartSound (actor, a[2]);
    damage = (P_Random () % (a[1] ? a[1] : 1) + 1) * a[0];
    P_DamageMobj (actor->target, actor, actor, damage);
}

// A_RadiusDamage: damage, radius
void A_RadiusDamage (mobj_t* actor)
{
    if (!mbf21 || !actor->state)
	return;
    P_RadiusAttackMBF (actor, actor->target, actor->state->args[0],
		       actor->state->args[1]);
}

// A_NoiseAlert: wake the monsters that hear it, at its target
void A_NoiseAlert (mobj_t* actor)
{
    if (!mbf21 || !actor->target)
	return;
    P_NoiseAlert (actor->target, actor);
}

// A_HealChase: A_VileChase with its own heal state and sound
void A_HealChase (mobj_t* actor)
{
    if (!mbf21)
	return;
    if (!P_HealCorpse (actor, actor->info->radius, actor->state->args[0],
		       actor->state->args[1]))
	A_Chase (actor);
}

// A_SeekTracer: threshold angle, maximum turn
void A_SeekTracer (mobj_t* actor)
{
    if (!mbf21)
	return;
    P_SeekerMissile (actor, &actor->tracer,
		     FixedToAngle (actor->state->args[0]),
		     FixedToAngle (actor->state->args[1]), true);
}

// A_FindTracer: field of view, distance in blocks
void A_FindTracer (mobj_t* actor)
{
    if (!mbf21 || actor->tracer)
	return;
    actor->tracer = P_RoughTargetSearch (actor, FixedToAngle (actor->state->args[0]),
					 actor->state->args[1]);
}

void A_ClearTracer (mobj_t* actor)
{
    if (!mbf21)
	return;
    actor->tracer = NULL;
}

void A_JumpIfHealthBelow (mobj_t* actor)
{
    if (!mbf21)
	return;
    if (actor->health < actor->state->args[1])
	P_SetMobjState (actor, actor->state->args[0]);
}

static void P_JumpIfInSight (mobj_t* actor, mobj_t* who)
{
    angle_t fov = FixedToAngle (actor->state->args[1]);

    if (fov > 0 && !P_CheckFov (actor, who, fov))
	return;
    if (P_CheckSight (actor, who))
	P_SetMobjState (actor, actor->state->args[0]);
}

void A_JumpIfTargetInSight (mobj_t* actor)
{
    if (!mbf21 || !actor->target)
	return;
    P_JumpIfInSight (actor, actor->target);
}

void A_JumpIfTracerInSight (mobj_t* actor)
{
    if (!mbf21 || !actor->tracer)
	return;
    P_JumpIfInSight (actor, actor->tracer);
}

void A_JumpIfTargetCloser (mobj_t* actor)
{
    if (!mbf21 || !actor->target)
	return;
    if (actor->state->args[1] > P_AproxDistance (actor->x - actor->target->x,
						 actor->y - actor->target->y))
	P_SetMobjState (actor, actor->state->args[0]);
}

void A_JumpIfTracerCloser (mobj_t* actor)
{
    if (!mbf21 || !actor->tracer)
	return;
    if (actor->state->args[1] > P_AproxDistance (actor->x - actor->tracer->x,
						 actor->y - actor->tracer->y))
	P_SetMobjState (actor, actor->state->args[0]);
}

void A_JumpIfFlagsSet (mobj_t* actor)
{
    unsigned	flags, flags2;

    if (!mbf21)
	return;
    flags = actor->state->args[1];
    flags2 = actor->state->args[2];
    if (((unsigned) actor->flags & flags) == flags
	&& ((unsigned) actor->flags2 & flags2) == flags2)
	P_SetMobjState (actor, actor->state->args[0]);
}

// A_AddFlags, A_RemoveFlags: flags, MBF21 flags (relinked if the
// blockmap or sector links change)
static void P_ChangeFlags (mobj_t* actor, unsigned flags, unsigned flags2, boolean add)
{
    unsigned	newflags = add ? (unsigned) actor->flags | flags
			       : (unsigned) actor->flags & ~flags;
    boolean	relink = ((newflags ^ (unsigned) actor->flags)
			  & (MF_NOBLOCKMAP | MF_NOSECTOR)) != 0;

    if (relink)
	P_UnsetThingPosition (actor);
    actor->flags = (int) newflags;
    actor->flags2 = add ? actor->flags2 | (int) flags2 : actor->flags2 & ~(int) flags2;
    if (relink)
	P_SetThingPosition (actor);
}

void A_AddFlags (mobj_t* actor)
{
    if (!mbf21)
	return;
    P_ChangeFlags (actor, actor->state->args[0], actor->state->args[1], true);
}

void A_RemoveFlags (mobj_t* actor)
{
    if (!mbf21)
	return;
    P_ChangeFlags (actor, actor->state->args[0], actor->state->args[1], false);
}


//
// MBF21's weapon actions
//

// A_WeaponProjectile: type, angle, pitch, x/y offset, z offset
void A_WeaponProjectile (player_t* player, pspdef_t* psp)
{
    const int*	a;
    mobj_t*	mo;
    int		an;

    if (!mbf21 || !psp->state)
	return;
    a = psp->state->args;
    if (a[0] <= 0 || a[0] > num_mobj_types)
	return;
    mo = P_SpawnPlayerMissile (player->mo, a[0] - 1);
    if (!mo)
	return;
    mo->angle += (angle_t) (((int64_t) a[1] << 16) / 360);
    an = mo->angle >> ANGLETOFINESHIFT;
    mo->momx = FixedMul (mo->info->speed, finecosine[an]);
    mo->momy = FixedMul (mo->info->speed, finesine[an]);
    mo->momz += FixedMul (mo->info->speed, DegToSlope (a[2]));
    an = (player->mo->angle - ANG90) >> ANGLETOFINESHIFT;
    mo->x += FixedMul (a[3], finecosine[an]);
    mo->y += FixedMul (a[3], finesine[an]);
    mo->z += a[4];
    mo->tracer = linetarget;	// the autoaim target, for seekers
}

// A_WeaponBulletAttack: h spread, v spread, bullets, damage base, mod
void A_WeaponBulletAttack (player_t* player, pspdef_t* psp)
{
    const int*	a;
    int		i, damage, slope;

    if (!mbf21 || !psp->state)
	return;
    a = psp->state->args;
    P_BulletSlope (player->mo);
    for (i = 0; i < a[2]; i++)
    {
	angle_t angle;
	damage = (P_Random () % (a[4] ? a[4] : 1) + 1) * a[3];
	angle = player->mo->angle + (angle_t) P_RandomHitscanAngle (a[0]);
	slope = bulletslope + P_RandomHitscanSlope (a[1]);
	P_LineAttack (player->mo, angle, MISSILERANGE, slope, damage);
    }
}

// A_WeaponMeleeAttack: damage base, mod, berserk factor, hit sound, range
void A_WeaponMeleeAttack (player_t* player, pspdef_t* psp)
{
    const int*	a;
    int		range, damage, slope, t;
    angle_t	angle;

    if (!mbf21 || !psp->state)
	return;
    a = psp->state->args;
    range = a[4] ? a[4] : player->mo->info->meleerange;
    damage = (P_Random () % (a[1] ? a[1] : 1) + 1) * a[0];
    if (player->powers[pw_strength])
	damage = (damage * a[2]) >> FRACBITS;
    angle = player->mo->angle;
    t = P_Random ();
    angle += (t - P_Random ()) << 18;
    slope = P_AimLineAttack (player->mo, angle, range);
    P_LineAttack (player->mo, angle, range, slope, damage);
    if (!linetarget)
	return;
    if (a[3] > 0 && a[3] < num_sfx)
	S_StartSound (player->mo, a[3]);
    player->mo->angle = R_PointToAngle2 (player->mo->x, player->mo->y,
					 linetarget->x, linetarget->y);
}

// A_WeaponSound: sound, full volume if args[1]
void A_WeaponSound (player_t* player, pspdef_t* psp)
{
    if (!mbf21 || !psp->state)
	return;
    if (psp->state->args[0] > 0 && psp->state->args[0] < num_sfx)
	S_StartSound (psp->state->args[1] ? NULL : player->mo, psp->state->args[0]);
}

void A_WeaponAlert (player_t* player, pspdef_t* psp)
{
    (void) psp;
    if (!mbf21)
	return;
    P_NoiseAlert (player->mo, player->mo);
}

// a weapon frame jump: the psprite moves to frame st
static void P_PspJump (player_t* player, pspdef_t* psp, int st)
{
    P_SetPsprite (player, psp - player->psprites, st);
}

void A_WeaponJump (player_t* player, pspdef_t* psp)
{
    if (!mbf21 || !psp->state)
	return;
    if (P_Random () < psp->state->args[1])
	P_PspJump (player, psp, psp->state->args[0]);
}

// the ammo a weapon uses per shot: MBF21's field if a patch set it
int P_AmmoPerShot (weapontype_t w)
{
    if (weaponinfo[w].intflags & WIF_ENABLEAPS)
	return weaponinfo[w].ammopershot;
    if (w == wp_bfg)
	return deh_bfg_cells_per_shot;
    if (w == wp_supershotgun)
	return 2;
    return weaponinfo[w].ammo == am_noammo ? 0 : 1;
}

void A_ConsumeAmmo (player_t* player, pspdef_t* psp)
{
    int		amount;
    ammotype_t	type;

    if (!mbf21)
	return;
    type = weaponinfo[player->readyweapon].ammo;
    if (!psp->state || type == am_noammo)
	return;
    amount = psp->state->args[0] ? psp->state->args[0]
	: P_AmmoPerShot (player->readyweapon);
    player->ammo[type] = player->ammo[type] >= amount ? player->ammo[type] - amount : 0;
}

void A_CheckAmmo (player_t* player, pspdef_t* psp)
{
    int		amount;
    ammotype_t	type;

    if (!mbf21)
	return;
    type = weaponinfo[player->readyweapon].ammo;
    if (!psp->state || type == am_noammo)
	return;
    amount = psp->state->args[1] ? psp->state->args[1]
	: P_AmmoPerShot (player->readyweapon);
    if (player->ammo[type] < amount)
	P_PspJump (player, psp, psp->state->args[0]);
}

void A_RefireTo (player_t* player, pspdef_t* psp)
{
    if (!mbf21 || !psp->state)
	return;
    if ((psp->state->args[1] || P_CheckAmmo (player))
	&& (player->cmd.buttons & BT_ATTACK)
	&& player->pendingweapon == wp_nochange && player->health)
	P_PspJump (player, psp, psp->state->args[0]);
}

void A_GunFlashTo (player_t* player, pspdef_t* psp)
{
    if (!mbf21 || !psp->state)
	return;
    if (!psp->state->args[1])
	P_SetMobjState (player->mo, S_PLAY_ATK2);
    P_SetPsprite (player, ps_flash, psp->state->args[0]);
}

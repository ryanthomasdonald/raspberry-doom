//
// p_mbf.h - RDOOM: MBF's and MBF21's code pointers and helpers (p_mbf.c)
//
#ifndef __P_MBF__
#define __P_MBF__

#include "doomtype.h"
#include "m_fixed.h"
#include "tables.h"
#include "p_mobj.h"
#include "d_items.h"

angle_t	FixedToAngle (fixed_t a);	// degrees (fixed point) to an angle
fixed_t	DegToSlope (fixed_t a);
boolean	P_CheckFov (mobj_t* t1, mobj_t* t2, angle_t fov);
int	P_AmmoPerShot (weapontype_t w);

// p_map.c: P_RadiusAttack with its own radius (MBF's; MBF21's groups)
void	P_RadiusAttackMBF (mobj_t* spot, mobj_t* source, int damage, int distance);

#endif

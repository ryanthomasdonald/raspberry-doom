// RDOOM: names the PrBoom+ special code (p_spec.c and friends) uses,
// mapped onto this engine's.
#ifndef __P_BOOMSHIM__
#define __P_BOOMSHIM__

#include <limits.h>
#include <stdlib.h>
#include <string.h>
#include <stdint.h>
#include "z_zone.h"
#include "w_wad.h"
#include "i_system.h"
#include "m_swap.h"
#include "p_boom.h"
#include "m_random.h"
#include "r_data.h"
#include "deh.h"

// PrBoom+'s "zero tag means manual" option (off; Boom's own rules apply)
#define ProcessNoTagLines(line, sec, secnum)	0
#define zerotag_manual				0
#define comperr(x)		0
#define comperr_zerotag		0

#define NO_INDEX		(-1)	// a missing sidedef (int here)
#define P_CheckSector		P_ChangeSector
#define D_abs			abs
#define int_64_t		int64_t
#define uint_64_t		uint64_t
#define LittleShort(x)		SHORT(x)
#define LittleLong(x)		LONG(x)
#define compatibility		demo_compatibility	// Boom's name
#define variable_friction	1	// Boom's options: on
#define allow_pushers		1
#define P_GetSafeBlockX(c)	((c) >> MAPBLOCKSHIFT)
#define P_GetSafeBlockY(c)	((c) >> MAPBLOCKSHIFT)
extern fixed_t	tmbbox[4];		// p_map.c

// PrBoom+'s own options (all off: Boom's or vanilla's rules apply)
enum
{
    PC_FORCE_BOOM_FINDNEXTHIGHESTFLOOR,
    PC_FORCE_CORRECT_CODE_FOR_3_KEYS_DOORS_IN_MBF,
    PC_PRBOOM_FRICTION,
    PC_TRUNCATED_SECTOR_SPECIALS,
    PC_UNINITIALIZE_CRUSH_FIELD_FOR_STAIRS,
    PC_NUM
};
static const struct { int state; } prboom_comp[PC_NUM];

#endif

// Emacs style mode select   -*- C++ -*-
//-----------------------------------------------------------------------------
//
// RDOOM: Boom compatibility switches (see p_boom.h), and the check that
// picks them: a game is played by Boom's rules when its add-on WADs
// hold Boom maps.
//
//-----------------------------------------------------------------------------

#include <string.h>
#include <ctype.h>

#include "doomdef.h"
#include "doomdata.h"
#include "m_swap.h"
#include "m_argv.h"
#include "w_wad.h"
#include "z_zone.h"
#include "p_boom.h"

int	compatibility_level = ultdoom_compatibility;
int	demo_compatibility = 1;
int	mbf_features;
int	comp[COMP_TOTAL];
int	game_boom;
int	boom_demo;

// The level (in PrBoom+'s list) at which each comp[] fix appeared:
// below it, the switch is on (original behaviour). From PrBoom+'s
// G_Compatibility.
static const complevel_t comp_fixed_at[COMP_NUM] =
{
    mbf_compatibility,			// telefrag
    mbf_compatibility,			// dropoff
    boom_compatibility,			// vile
    boom_compatibility,			// pain
    boom_compatibility,			// skull
    boom_compatibility,			// blazing
    boom_compatibility,			// doorlight
    boom_compatibility,			// model
    boom_compatibility,			// god
    mbf_compatibility,			// falloff
    boom_compatibility_compatibility,	// floors
    mbf_compatibility,			// skymap
    mbf_compatibility,			// pursuit
    boom_202_compatibility,		// doorstuck
    mbf_compatibility,			// staylift
    lxdoom_1_compatibility,		// zombie
    boom_202_compatibility,		// stairs
    mbf_compatibility,			// infcheat
    boom_compatibility,			// zerotags
    lxdoom_1_compatibility,		// moveblock
    prboom_2_compatibility,		// respawn
    boom_compatibility_compatibility,	// sound
    ultdoom_compatibility,		// 666
    prboom_4_compatibility,		// soul
    doom_1666_compatibility,		// maskedanim
    prboom_1_compatibility,		// ouchface
    boom_compatibility_compatibility,	// maxhealth
    boom_compatibility_compatibility,	// translucency
};

int	monsters_remember = 1, variable_friction = 1, allow_pushers = 1;
int	weapon_recoil = 0, player_bobbing = 1, demo_insurance = 0;

void P_BoomDefaultOptions (void)
{
    monsters_remember = variable_friction = allow_pushers = 1;
    player_bobbing = 1;
    weapon_recoil = demo_insurance = 0;
}

// boom: 0 the original rules, 1 Boom 2.02's, 201 Boom 2.00/2.01's (demos)
void G_SetBoomCompatibility (int boom)
{
    int		i;

    compatibility_level = boom == 201 ? boom_201_compatibility
			: boom ? boom_202_compatibility : ultdoom_compatibility;
    demo_compatibility = !boom;
    mbf_features = 0;
    for (i = 0; i < COMP_NUM; i++)
	comp[i] = compatibility_level < comp_fixed_at[i];
}

static const char* W_LumpName (int lump)
{
    static char	name[9];

    memcpy (name, lumpinfo[lump].name, 8);
    name[8] = 0;
    return name;
}

//
// P_DetectBoom: does any map in the add-on WADs use Boom features?
// Line specials past vanilla's (142 and up, generalized types at 0x2f80
// and up; 78 and 85 vanilla left unused), sector types with Boom's
// flag bits (32 and up), or Boom's thing flags (not in deathmatch /
// not in co-op, 0x20 / 0x40, unless 0x100 marks them as junk).
//
static int MapUsesBoom (int marker)
{
    int		i, n;
    const byte*	p;

    // LINEDEFS
    if (strncasecmp (lumpinfo[marker + ML_LINEDEFS].name, "LINEDEFS", 8))
	return 0;
    p = W_CacheLumpNum (marker + ML_LINEDEFS, PU_STATIC);
    n = W_LumpLength (marker + ML_LINEDEFS) / sizeof(maplinedef_t);
    for (i = 0; i < n; i++)
    {
	int sp = (unsigned short)SHORT (((const maplinedef_t*)p)[i].special);

	if (sp >= 142 || sp == 78 || sp == 85)
	    break;
    }
    Z_Free ((void*)p);
    if (i < n)
	return 1;

    // SECTORS
    p = W_CacheLumpNum (marker + ML_SECTORS, PU_STATIC);
    n = W_LumpLength (marker + ML_SECTORS) / sizeof(mapsector_t);
    for (i = 0; i < n; i++)
	if ((unsigned short)SHORT (((const mapsector_t*)p)[i].special) >= 32)
	    break;
    Z_Free ((void*)p);
    if (i < n)
	return 1;

    // THINGS
    p = W_CacheLumpNum (marker + ML_THINGS, PU_STATIC);
    n = W_LumpLength (marker + ML_THINGS) / sizeof(mapthing_t);
    for (i = 0; i < n; i++)
    {
	int fl = SHORT (((const mapthing_t*)p)[i].options);

	if ((fl & 0x60) && !(fl & 0x100))
	    break;
    }
    Z_Free ((void*)p);
    return i < n;
}

void P_DetectBoom (void)
{
    int		i, boom = 0;
    int		iwad = numlumps ? lumpinfo[0].handle : -1;
    const char*	why = "";

    if (M_CheckParm ("-vanilla"))
	why = " (-vanilla)";
    else if (M_CheckParm ("-boom"))
	boom = 1, why = " (-boom)";
    else
	for (i = 0; i + ML_BLOCKMAP < numlumps && !boom; i++)
	    if (lumpinfo[i].handle != iwad
		&& !strncasecmp (lumpinfo[i + ML_THINGS].name, "THINGS", 6)
		&& MapUsesBoom (i))
	    {
		boom = 1;
		printf ("P_DetectBoom: %.8s uses Boom features\n",
			W_LumpName (i));
	    }
    game_boom = boom;
    G_SetBoomCompatibility (boom);
    printf ("P_DetectBoom: %s rules%s\n", boom ? "Boom" : "original", why);
}

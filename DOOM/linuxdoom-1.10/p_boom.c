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
#include <stdlib.h>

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
int	mbf21;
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

int	monster_infighting = 1, monster_backing = 0, monster_avoid_hazards = 1;
int	monster_friction = 1, monkeys = 0, help_friends = 0;
int	friend_distance = 128, dog_jumping = 1;

void P_BoomDefaultOptions (void)
{
    monster_infighting = 1;
    monster_backing = 0;
    monster_avoid_hazards = 1;
    monster_friction = 1;
    monkeys = 0;
    help_friends = 0;
    friend_distance = 128;
    dog_jumping = 1;
    monsters_remember = variable_friction = allow_pushers = 1;
    player_bobbing = 1;
    weapon_recoil = demo_insurance = 0;
}

// boom: 0 the original rules, 1 Boom 2.02's, 201 Boom 2.00/2.01's (demos)
void G_SetBoomCompatibility (int boom)
{
    int		i;

        compatibility_level = boom == RULES_MBF21 ? mbf21_compatibility
			: boom == RULES_MBF ? mbf_compatibility
			: boom == 201 ? boom_201_compatibility
			: boom ? boom_202_compatibility : ultdoom_compatibility;
    demo_compatibility = !boom;
    mbf_features = compatibility_level >= mbf_compatibility;
    mbf21 = compatibility_level == mbf21_compatibility;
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

// RDOOM: a map that places MBF's helper dog (888)
static int MapUsesMBF (int marker)
{
    int		i, n;
    const byte*	p;

    p = W_CacheLumpNum (marker + ML_THINGS, PU_STATIC);
    n = W_LumpLength (marker + ML_THINGS) / sizeof(mapthing_t);
    for (i = 0; i < n; i++)
	if (SHORT (((const mapthing_t*)p)[i].type) == 888)
	    break;
    Z_Free ((void*)p);
    return i < n;
}

// RDOOM: a COMPLVL lump ("vanilla", "boom", "mbf", "mbf21": the rules an
// add-on asks for, as dsda-doom and Woof! read it); -1 if none
static int P_ComplvlLump (void)
{
    int		lump = W_CheckNumForName ("COMPLVL");
    char	text[16];
    int		n, i;
    const char*	p;

    if (lump < 0)
	return -1;
    n = W_LumpLength (lump);
    p = W_CacheLumpNum (lump, PU_STATIC);
    for (i = 0; i < n && i < 15 && !isspace ((unsigned char) p[i]); i++)
	text[i] = tolower ((unsigned char) p[i]);
    text[i] = 0;
    Z_Free ((void*)p);
    return !strcmp (text, "vanilla") ? 0
	 : !strcmp (text, "boom") ? 1
	 : !strcmp (text, "mbf") ? RULES_MBF
	 : !strcmp (text, "mbf21") ? RULES_MBF21 : -1;
}

static const char* P_RulesName (int rules)
{
    return rules == RULES_MBF21 ? "MBF21" : rules == RULES_MBF ? "MBF"
	 : rules ? "Boom" : "original";
}

//
// P_DetectBoom: the game's rules (v1.9.0: MBF's and MBF21's too). A
// COMPLVL lump says; else the most an add-on uses: MBF21's or MBF's
// DEHACKED features (deh.c), MBF's OPTIONS lump or helper dog, Boom's
// map features.
//
void P_DetectBoom (void)
{
    int		i, boom = 0, lvl;
    int		iwad = numlumps ? lumpinfo[0].handle : -1;
    const char*	why = "";
    extern int	deh_rules;	// deh.c

    if (M_CheckParm ("-vanilla"))
	why = " (-vanilla)";
    else if (M_CheckParm ("-boom"))
	boom = 1, why = " (-boom)";
    else if (M_CheckParm ("-mbf"))
	boom = RULES_MBF, why = " (-mbf)";
    else if (M_CheckParm ("-mbf21"))
	boom = RULES_MBF21, why = " (-mbf21)";
    else if ((lvl = P_ComplvlLump ()) >= 0)
	boom = lvl, why = " (its COMPLVL lump)";
    else
    {
	boom = deh_rules;
	if (boom)
	    why = " (its DEHACKED patch)";
	if (boom < RULES_MBF && W_CheckNumForName ("OPTIONS") >= 0)
	    boom = RULES_MBF, why = " (its OPTIONS lump)";
	for (i = 0; i + ML_BLOCKMAP < numlumps && boom < RULES_MBF; i++)
	    if (lumpinfo[i].handle != iwad
		&& !strncasecmp (lumpinfo[i + ML_THINGS].name, "THINGS", 6)
		&& MapUsesMBF (i))
	    {
		boom = RULES_MBF;
		printf ("P_DetectBoom: %.8s has MBF's helper dog\n", W_LumpName (i));
	    }
	for (i = 0; i + ML_BLOCKMAP < numlumps && !boom; i++)
	    if (lumpinfo[i].handle != iwad
		&& !strncasecmp (lumpinfo[i + ML_THINGS].name, "THINGS", 6)
		&& MapUsesBoom (i))
	    {
		boom = 1;
		printf ("P_DetectBoom: %.8s uses Boom features\n",
			W_LumpName (i));
	    }
    }
    game_boom = boom;
    G_SetBoomCompatibility (boom);
    printf ("P_DetectBoom: %s rules%s\n", P_RulesName (boom), why);
}


//
// RDOOM: MBF's OPTIONS lump (v1.9.0): "name value" lines that set the
// game options for the WAD (killough 10/98; PrBoom+'s G_ReadOptions as
// text). The last OPTIONS lump loaded wins; unknown names are skipped.
//
void P_ReadOptionsLump (void)
{
    static const struct { const char *name; int *var; } opts[] = {
	{ "monsters_remember", &monsters_remember },
	{ "monster_infighting", &monster_infighting },
	{ "monster_backing", &monster_backing },
	{ "monster_avoid_hazards", &monster_avoid_hazards },
	{ "monster_friction", &monster_friction },
	{ "monkeys", &monkeys },
	{ "help_friends", &help_friends },
	{ "friend_distance", &friend_distance },
	{ "dog_jumping", &dog_jumping },
	{ "weapon_recoil", &weapon_recoil },
	{ "player_bobbing", &player_bobbing },
	{ "variable_friction", &variable_friction },
	{ "allow_pushers", &allow_pushers },
    };
    int		lump = W_CheckNumForName ("OPTIONS");
    const char*	p;
    const char*	end;

    if (lump < 0 || !mbf_features)
	return;
    p = W_CacheLumpNum (lump, PU_STATIC);
    end = p + W_LumpLength (lump);
    while (p < end)
    {
	char	name[64];
	int	n = 0, value, i;

	while (p < end && isspace ((unsigned char) *p))
	    p++;
	while (p < end && !isspace ((unsigned char) *p) && n < 63)
	    name[n++] = *p++;
	name[n] = 0;
	while (p < end && (*p == ' ' || *p == '\t'))
	    p++;
	if (n && name[0] != ';' && name[0] != '#' && p < end
	    && (isdigit ((unsigned char) *p) || *p == '-'))
	{
	    value = atoi (p);
	    for (i = 0; i < (int) (sizeof(opts) / sizeof(*opts)); i++)
		if (!strcasecmp (name, opts[i].name))
		{
		    *opts[i].var = value;
		    break;
		}
	}
	while (p < end && *p != '\n')
	    p++;
    }
    Z_Free ((void*)(end - W_LumpLength (lump)));
}

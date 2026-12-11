// Emacs style mode select   -*- C++ -*-
//-----------------------------------------------------------------------------
//
// RDOOM: Boom compatibility switches.
//
// The special-effects code (p_spec.c, p_floor.c, p_ceilng.c, p_doors.c,
// p_plats.c, p_lights.c, p_switch.c, p_telept.c, p_genlin.c) is ported
// from PrBoom+ (GPL-2.0-or-later; BOOM by Lee Killough, Jim Flynn, Rand
// Phares, Ty Halderman et al.; PrBoom by Colin Phipps, Florian Schulze et
// al.; PrBoom+ by Andrey Budko et al.). PrBoom+ keeps both behaviours,
// the original game's and Boom's, behind a "compatibility level"; so does
// this port, with two levels only:
//
//  - vanilla: every game without Boom maps. Exactly the original
//    behaviour (the shareware demos in scripts/host-regress.sh must stay
//    in sync).
//  - Boom 2.02: a game whose add-on WADs use Boom features (line or
//    sector specials past vanilla's, Boom thing flags). What Boom-format
//    maps ("complevel 9") are made for.
//
// PrBoom+'s finer levels (Doom 1.2, Final Doom, MBF...) aren't offered.
//
//-----------------------------------------------------------------------------

#ifndef __P_BOOM__
#define __P_BOOM__

#include <stdio.h>

typedef int dboolean;
#define PUREFUNC
#define CONSTFUNC
#define PACKEDATTR	__attribute__((packed))

// PrBoom+'s compatibility levels, in order (only two are used here)
typedef enum
{
    doom_12_compatibility,
    doom_1666_compatibility,
    doom2_19_compatibility,
    ultdoom_compatibility,
    finaldoom_compatibility,
    dosdoom_compatibility,
    tasdoom_compatibility,
    boom_compatibility_compatibility,
    boom_201_compatibility,
    boom_202_compatibility,
    lxdoom_1_compatibility,
    mbf_compatibility,
    prboom_1_compatibility,
    prboom_2_compatibility,
    prboom_3_compatibility,
    prboom_4_compatibility,
    prboom_5_compatibility,
    prboom_6_compatibility,
    MAX_COMPATIBILITY_LEVEL
} complevel_t;

#define boom_compatibility	boom_201_compatibility

// The comp[] switches (1 = original behaviour), PrBoom+'s order
enum
{
    comp_telefrag, comp_dropoff, comp_vile, comp_pain, comp_skull,
    comp_blazing, comp_doorlight, comp_model, comp_god, comp_falloff,
    comp_floors, comp_skymap, comp_pursuit, comp_doorstuck, comp_staylift,
    comp_zombie, comp_stairs, comp_infcheat, comp_zerotags, comp_moveblock,
    comp_respawn, comp_sound, comp_666, comp_soul, comp_maskedanim,
    comp_ouchface, comp_maxhealth, comp_translucency,
    COMP_NUM,
    COMP_TOTAL = 32
};

extern int	compatibility_level;	// vanilla: ultdoom; Boom: boom_202
extern int	demo_compatibility;	// 1 = the original game's rules
extern int	mbf_features;		// always 0 here
extern int	comp[COMP_TOTAL];

// The game's level: 1 Boom, 0 vanilla. Sets everything above.
void		G_SetBoomCompatibility (int boom);	// 0, 1 (= 2.02) or 201

// RDOOM: Boom's game options, as a Boom-format demo's header sets them
// (G_DoPlayDemo); Boom's defaults otherwise (P_BoomDefaultOptions)
extern int	monsters_remember;	// monsters go back to their last enemy
extern int	variable_friction;	// ice and mud
extern int	allow_pushers;		// wind, currents, push/pull things
extern int	weapon_recoil;		// firing pushes the player back
extern int	player_bobbing;		// the view bobs when moving
extern int	demo_insurance;		// Boom's extra random shuffle
void		P_BoomDefaultOptions (void);
extern int	game_boom;	// the game's (P_DetectBoom)
extern int	boom_demo;	// a Boom-format demo is playing

// Boom's friction (p_spec.c, p_mobj.c, p_user.c)
#define ORIG_FRICTION		0xE800	// original value
#define ORIG_FRICTION_FACTOR	2048	// original value
#define FRICTION_FLY		0xeb00	// (MBF; unused)
#define MORE_FRICTION_MOMENTUM	15000	// mud factor based on momentum

// PrBoom+'s message helpers
#define LO_INFO		0
#define LO_WARN		1
#define LO_ERROR	2
#define lprintf(lvl, ...)	printf (__VA_ARGS__)

#endif

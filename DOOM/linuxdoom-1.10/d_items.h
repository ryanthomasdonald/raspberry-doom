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
// DESCRIPTION:
//	Items: key cards, artifacts, weapon, ammunition.
//
//-----------------------------------------------------------------------------


#ifndef __D_ITEMS__
#define __D_ITEMS__

#include "doomdef.h"

#ifdef __GNUG__
#pragma interface
#endif


// Weapon info: sprite frames, ammunition use.
typedef struct
{
    ammotype_t	ammo;
    int		upstate;
    int		downstate;
    int		readystate;
    int		atkstate;
    int		flashstate;
    // RDOOM: MBF21's (v1.9.0): ammo per shot (when a patch sets it:
    // WIF_ENABLEAPS) and flags (WPF_)
    int		ammopershot;
    int		intflags;
    int		flags;

} weaponinfo_t;

#define WIF_ENABLEAPS		1	// "Ammo per shot" set by a patch

#define WPF_NOTHRUST		0x01	// doesn't push its target
#define WPF_SILENT		0x02	// doesn't wake monsters
#define WPF_NOAUTOFIRE		0x04	// doesn't fire when switched to
#define WPF_FLEEMELEE		0x08	// monsters flee it (MBF's backing)
#define WPF_AUTOSWITCHFROM	0x10	// switched from on picking up ammo
#define WPF_NOAUTOSWITCHTO	0x20	// never switched to on pick-up

extern  weaponinfo_t    weaponinfo[NUMWEAPONS];

#endif
//-----------------------------------------------------------------------------
//
// $Log:$
//
//-----------------------------------------------------------------------------

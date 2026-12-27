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
// DESCRIPTION:  none
//
//-----------------------------------------------------------------------------


static const char
rcsid[] = "$Id: g_game.c,v 1.8 1997/02/03 22:45:09 b1 Exp $";

#include <string.h>
#include <stdlib.h>

#include "doomdef.h" 
#include "stats.h"	// RDOOM (src/platform)
#include "doomstat.h"
#include "deh.h"	// RDOOM

#include "z_zone.h"
#include "f_finale.h"
#include "m_argv.h"
#include "m_misc.h"
#include "m_menu.h"
#include "m_random.h"
#include "i_system.h"

#include "p_setup.h"
#include "p_saveg.h"
#include "p_tick.h"

#include "d_main.h"

#include "wi_stuff.h"
#include "hu_stuff.h"
#include "st_stuff.h"
#include "am_map.h"

// Needs access to LFB.
#include "v_video.h"

#include "w_wad.h"

#include "p_local.h" 
#include "r_interp.h"

#include "s_sound.h"

// Data.
#include "dstrings.h"
#include "sounds.h"

// SKY handling - still the wrong place.
#include "r_data.h"
#include "r_sky.h"



#include "d_lan.h"
#include "g_game.h"
#include "umapinfo.h"	// RDOOM
#include "p_boom.h"	// RDOOM: Boom demos
static int demo_rules = -1;	// RDOOM: the next G_InitNew's (a demo's)
#include "m_random.h"


// RDOOM: the savegame buffer is sized for the level (P_ArchiveSize): the
// original fixed 180KB (carved out of screens[1]!) was too small for 64-bit
// structures, and any fixed size can be overrun by a big map. This covers
// the header and the consistency marker.
void M_StartMessage (char* string, void* routine, boolean input);

#define SAVEHEADERSIZE	(SAVESTRINGSIZE + VERSIONSIZE + 3 + MAXPLAYERS + 3 + 1)
#define SAVESTRINGSIZE	24
// RDOOM: savegames hold raw 64-bit structures; bump this whenever their
// layout changes so that older saves are refused instead of misread.
// (Was "version 110".) Must fit VERSIONSIZE (16) bytes.
#define RDOOM_SAVEVERSION	"rdoom save 6"	// 6: MBF's thing fields (v1.9.0)
#define RDOOM_SAVEVERSION5	"rdoom save 5"	// still read (5: v1.7, v1.8)
						// 5: Boom (v1.7; 4 was
						// its development images')
#define RDOOM_SAVEVERSION3	"rdoom save 3"	// still read (p_saveg.c)



boolean	G_CheckDemoStatus (void); 
void	G_ReadDemoTiccmd (ticcmd_t* cmd); 
void	G_WriteDemoTiccmd (ticcmd_t* cmd); 
void	G_PlayerReborn (int player); 
void	G_InitNew (skill_t skill, int episode, int map); 
 
void	G_DoReborn (int playernum); 
 
void	G_DoLoadLevel (void); 
void	G_DoNewGame (void); 
void	G_DoLoadGame (void); 
void	G_DoPlayDemo (void); 
void	G_DoCompleted (void); 
void	G_DoVictory (void); 
void	G_DoWorldDone (void); 
void	G_DoSaveGame (void); 
 
 
gameaction_t    gameaction; 
gamestate_t     gamestate; 
skill_t         gameskill; 
boolean		respawnmonsters;
int             gameepisode; 
int             gamemap; 
 
boolean         paused; 
boolean         sendpause;             	// send a pause event next tic 
boolean         sendsave;             	// send a save event next tic 
boolean         usergame;               // ok to save / end game 
 
boolean         timingdemo;             // if true, exit with report on completion 
boolean         nodrawers;              // for comparative timing purposes 
boolean         noblit;                 // for comparative timing purposes 
int             starttime;          	// for comparative timing purposes  	 
 
boolean         viewactive; 
 
boolean         deathmatch;           	// only if started as net death 
boolean         netgame;                // only true if packets are broadcast 
boolean         playeringame[MAXPLAYERS]; 
player_t        players[MAXPLAYERS]; 
 
int             consoleplayer;          // player taking events and displaying 
int             displayplayer;          // view being displayed 
int             gametic; 
int             levelstarttic;          // gametic at level start 
int             basetic;                // RDOOM: see A_Tracer
int             totalkills, totalitems, totalsecret;    // for intermission 
 
char            demoname[32]; 
boolean         demorecording; 
boolean         demoplayback; 
boolean		netdemo; 
byte*		demobuffer;
byte*		demo_p;
byte*		demoend; 
boolean         singledemo;            	// quit after playing a demo from cmdline 
 
boolean         precache = true;        // if true, load all graphics at start 
 
wbstartstruct_t wminfo;               	// parms for world map / intermission 
 
short		consistancy[MAXPLAYERS][BACKUPTICS]; 
 
byte*		savebuffer;
 
 
// 
// controls (have defaults) 
// 
int             key_right;
int		key_left;

int		key_up;
int		key_down; 
int             key_strafeleft;
int		key_straferight; 
int             key_fire;
int		key_use;
int		key_strafe;
int		key_speed; 
 
int             mousebfire; 
int             mousebstrafe; 
int             mousebforward; 
int		mousebuse;	// RDOOM: any mouse button can use or run
int		mousebspeed;	//  (-1: none)

// RDOOM: every gameplay key is a setting (.doomrc; the boot menu's
// Controls page): the weapon keys (8 = the chainsaw, as in vanilla), the
// automap's and the screen size's
int		key_weapon[8];
int		key_map_toggle, key_map_zoomin, key_map_zoomout, key_map_maxzoom;
int		key_map_follow, key_map_grid, key_map_mark, key_map_clearmark;
int		key_map_up, key_map_down, key_map_left, key_map_right;
int		key_screen_smaller, key_screen_larger;
int		key_chat;
 
int             joybfire; 
int             joybstrafe; 
int             joybuse; 
int             joybspeed; 
int		alwaysrun;	// RDOOM: run unless the run key is held
 
 
 
#define MAXPLMOVE		(forwardmove[1]) 
 
#define TURBOTHRESHOLD	0x32

fixed_t		forwardmove[2] = {0x19, 0x32}; 
fixed_t		sidemove[2] = {0x18, 0x28}; 
fixed_t		angleturn[3] = {640, 1280, 320};	// + slow turn 

#define SLOWTURNTICS	6 
 
#define NUMKEYS		256 

boolean         gamekeydown[NUMKEYS]; 
int             turnheld;				// for accelerative turning 
 
boolean		mousearray[4]; 
boolean*	mousebuttons = &mousearray[1];		// allow [-1]

//
// RDOOM: what was pressed since the last ticcmd, even if it's up again
// (v2.0.1). A ticcmd is built 35 times a second: a tap or a click shorter
// than that could come and go in between, and nothing happened. Now it
// counts for one tic.
//
static boolean	keytapped[NUMKEYS];
static boolean	mousetaparray[4];
static boolean*	mousetapped = &mousetaparray[1];	// allow [-1]

#define KEYON(k)	(gamekeydown[k] || keytapped[k])
#define MOUSEON(b)	(mousebuttons[b] || mousetapped[b])

void G_ForgetTaps (void)
{
    memset (keytapped, 0, sizeof(keytapped));
    memset (mousetaparray, 0, sizeof(mousetaparray));
}

// mouse values are used once 
// RDOOM: per-frame mouse turning. The mouse's part of the turn of the
// ticcmd built at each maketic, and the turn the mouse movement collected
// so far will give the next one. Drawing only: see R_InterpBegin.
int		mouseturn[BACKUPTICS];

int             mousex;
int		mousey;         

// RDOOM: the mouse resampled at the tics' own times. The mouse is read
// once a frame (60 a second), and a ticcmd took all the movement read
// since the last one: one frame's worth for some tics, two for others, so
// a steady turn came out as uneven steps (472, 472, 232...) and the path
// of a player turning while moving wobbled. Each reading is kept with its
// time (the movement spread evenly over the time since the reading
// before), and a tic takes the movement up to its own time: the same for
// every tic of a steady turn. The total is unchanged.
#define MSAMPLES	32
static long long	msample_t[MSAMPLES];	// microseconds
static long long	msample_x[MSAMPLES], msample_y[MSAMPLES];	// running totals
static int		msamples;		// readings kept (oldest dropped)
static long long	mtotal_x, mtotal_y;	// all movement so far
static long long	mtenths_x, mtenths_y;	// the same, times ten
static long long	mtaken_x, mtaken_y;	// given to ticcmds so far
long long		g_tictime = -1;		// the tic being built: its time (d_net.c)

static void MouseSample (void)
{
    long long	now = I_GetTimeUSPublic ();
    int		i = msamples < MSAMPLES ? msamples : MSAMPLES - 1;

    if (msamples && msample_t[i - (msamples < MSAMPLES)] == now)
	i = i - (msamples < MSAMPLES);		// (same reading)
    else if (msamples == MSAMPLES)
    {
	memmove (msample_t, msample_t + 1, sizeof(msample_t[0]) * (MSAMPLES - 1));
	memmove (msample_x, msample_x + 1, sizeof(msample_x[0]) * (MSAMPLES - 1));
	memmove (msample_y, msample_y + 1, sizeof(msample_y[0]) * (MSAMPLES - 1));
    }
    else
	msamples++;
    msample_t[i] = now;
    msample_x[i] = mtotal_x;
    msample_y[i] = mtotal_y;
}

// The total movement up to time t: each reading's movement spread evenly
// over the time since the reading before it
static void MouseTotalAt (long long t, long long* x, long long* y)
{
    int		i;
    long long	t0, t1;
    double	f;

    if (!msamples || t >= msample_t[msamples - 1])
    {
	*x = mtotal_x;
	*y = mtotal_y;
	return;
    }
    if (t <= msample_t[0])
    {
	*x = msample_x[0];
	*y = msample_y[0];
	return;
    }
    for (i = msamples - 1; msample_t[i - 1] >= t; i--)
	;
    t0 = msample_t[i - 1];
    t1 = msample_t[i];
    f = (double)(t - t0) / (t1 - t0);
    *x = msample_x[i - 1] + (long long)((msample_x[i] - msample_x[i - 1]) * f);
    *y = msample_y[i - 1] + (long long)((msample_y[i] - msample_y[i - 1]) * f);
}

// mousex/mousey for the ticcmd being built: the movement up to its time
static void MouseForTic (void)
{
    long long	x = mtotal_x, y = mtotal_y;

    if (g_tictime >= 0 && msamples > 1)
	MouseTotalAt (g_tictime, &x, &y);
    mousex = (int)(x - mtaken_x);
    mousey = (int)(y - mtaken_y);
    mtaken_x = x;
    mtaken_y = y;
}

int             dclicktime;
int		dclickstate;
int		dclicks; 
int             dclicktime2;
int		dclickstate2;
int		dclicks2;

// joystick values are repeated 
int             joyxmove;
int		joyymove;
boolean         joyarray[5]; 
boolean*	joybuttons = &joyarray[1];		// allow [-1] 
 
int		savegameslot; 
char		savedescription[32]; 
 
 
#define	BODYQUESIZE	32

mobj_t*		bodyque[BODYQUESIZE]; 
int		bodyqueslot; 
 
void*		statcopy;				// for statistics driver
 
 
 
int G_CmdChecksum (ticcmd_t* cmd) 
{ 
    int		i;
    int		sum = 0; 
	 
    for (i=0 ; i< sizeof(*cmd)/4 - 1 ; i++) 
	sum += ((int *)cmd)[i]; 
		 
    return sum; 
} 
 

// RDOOM: the turn the mouse movement collected so far will give the
// next ticcmd (angleturn units), for drawing (r_interp.c).
int G_PendingMouseTurn (void)
{
    boolean strafe = gamekeydown[key_strafe] || mousebuttons[mousebstrafe]
		     || joybuttons[joybstrafe];
    return strafe ? 0 : -(int)(mtotal_x - mtaken_x)*0x8;
}

//
// G_BuildTiccmd
// Builds a ticcmd from all of the available inputs
// or reads it from the demo buffer. 
// If recording a demo, write it out 
// 
void G_BuildTiccmd (ticcmd_t* cmd) 
{ 
    int		i; 
    boolean	strafe;
    boolean	bstrafe; 
    int		speed;
    int		tspeed; 
    int		forward;
    int		side;
    
    ticcmd_t*	base;

    base = I_BaseTiccmd ();		// empty, or external driver
    memcpy (cmd,base,sizeof(*cmd)); 
	
    cmd->consistancy = 
	consistancy[consoleplayer][maketic%BACKUPTICS]; 

 
    strafe = gamekeydown[key_strafe] || mousebuttons[mousebstrafe] 
	|| joybuttons[joybstrafe]; 
    // RDOOM: "always run". With it on, holding the run key walks instead.
    // The old vanilla trick of an out-of-range joyb_speed (e.g. 29), which
    // read past the end of joybuttons[] to fake a held button, is treated
    // as always-run rather than reading arbitrary memory.
    {
	boolean joyrange = joybspeed >= 0 && joybspeed < 4;
	boolean held = gamekeydown[key_speed] || mousebuttons[mousebspeed]
		       || (joyrange && joybuttons[joybspeed]);
	boolean always = alwaysrun || !joyrange;

	speed = always ? !held : held;
    }
 
    forward = side = 0;
    
    // use two stage accelerative turning
    // on the keyboard and joystick
    if (joyxmove < 0
	|| joyxmove > 0  
	|| KEYON (key_right)
	|| KEYON (key_left)) 
	turnheld += ticdup; 
    else 
	turnheld = 0; 

    if (turnheld < SLOWTURNTICS) 
	tspeed = 2;             // slow turn 
    else 
	tspeed = speed;
    
    // let movement keys cancel each other out
    if (strafe) 
    { 
	if (KEYON (key_right)) 
	{
	    // fprintf(stderr, "strafe right\n");
	    side += sidemove[speed]; 
	}
	if (KEYON (key_left)) 
	{
	    //	fprintf(stderr, "strafe left\n");
	    side -= sidemove[speed]; 
	}
	if (joyxmove > 0) 
	    side += sidemove[speed]; 
	if (joyxmove < 0) 
	    side -= sidemove[speed]; 
 
    } 
    else 
    { 
	if (KEYON (key_right)) 
	    cmd->angleturn -= angleturn[tspeed]; 
	if (KEYON (key_left)) 
	    cmd->angleturn += angleturn[tspeed]; 
	if (joyxmove > 0) 
	    cmd->angleturn -= angleturn[tspeed]; 
	if (joyxmove < 0) 
	    cmd->angleturn += angleturn[tspeed]; 
    } 
 
    if (KEYON (key_up)) 
    {
	// fprintf(stderr, "up\n");
	forward += forwardmove[speed]; 
    }
    if (KEYON (key_down)) 
    {
	// fprintf(stderr, "down\n");
	forward -= forwardmove[speed]; 
    }
    if (joyymove < 0) 
	forward += forwardmove[speed]; 
    if (joyymove > 0) 
	forward -= forwardmove[speed]; 
    if (KEYON (key_straferight)) 
	side += sidemove[speed]; 
    if (KEYON (key_strafeleft)) 
	side -= sidemove[speed];
    
    // buttons
    cmd->chatchar = HU_dequeueChatChar(); 
 
    if (KEYON (key_fire) || MOUSEON (mousebfire) 
	|| joybuttons[joybfire]) 
	cmd->buttons |= BT_ATTACK; 
 
    if (KEYON (key_use) || joybuttons[joybuse] || MOUSEON (mousebuse)) 
    { 
	cmd->buttons |= BT_USE;
	// clear double clicks if hit use button 
	dclicks = 0;                   
    } 

    // chainsaw overrides 
    for (i=0 ; i<NUMWEAPONS-1 ; i++)        
 	if (KEYON (key_weapon[i])) 	// RDOOM: was '1'+i
	{ 
	    cmd->buttons |= BT_CHANGE; 
	    cmd->buttons |= i<<BT_WEAPONSHIFT; 
	    break; 
	}
    
    // mouse
    if (mousebuttons[mousebforward]) 
	forward += forwardmove[speed];
    
    // forward double click
    if (mousebuttons[mousebforward] != dclickstate && dclicktime > 1 ) 
    { 
	dclickstate = mousebuttons[mousebforward]; 
	if (dclickstate) 
	    dclicks++; 
	if (dclicks == 2) 
	{ 
	    cmd->buttons |= BT_USE; 
	    dclicks = 0; 
	} 
	else 
	    dclicktime = 0; 
    } 
    else 
    { 
	dclicktime += ticdup; 
	if (dclicktime > 20) 
	{ 
	    dclicks = 0; 
	    dclickstate = 0; 
	} 
    }
    
    // strafe double click
    bstrafe =
	mousebuttons[mousebstrafe] 
	|| joybuttons[joybstrafe]; 
    if (bstrafe != dclickstate2 && dclicktime2 > 1 ) 
    { 
	dclickstate2 = bstrafe; 
	if (dclickstate2) 
	    dclicks2++; 
	if (dclicks2 == 2) 
	{ 
	    cmd->buttons |= BT_USE; 
	    dclicks2 = 0; 
	} 
	else 
	    dclicktime2 = 0; 
    } 
    else 
    { 
	dclicktime2 += ticdup; 
	if (dclicktime2 > 20) 
	{ 
	    dclicks2 = 0; 
	    dclickstate2 = 0; 
	} 
    } 
 
    G_ForgetTaps ();		// RDOOM: (they've had their tic)

    MouseForTic ();
    forward += mousey; 
    if (strafe) 
	side += mousex*2; 
    else 
	cmd->angleturn -= mousex*0x8; 
    // RDOOM: the mouse's part of this tic's turn (see R_InterpBegin)
    mouseturn[maketic % BACKUPTICS] = strafe ? 0 : -mousex*0x8;

    mousex = mousey = 0; 
	 
    if (forward > MAXPLMOVE) 
	forward = MAXPLMOVE; 
    else if (forward < -MAXPLMOVE) 
	forward = -MAXPLMOVE; 
    if (side > MAXPLMOVE) 
	side = MAXPLMOVE; 
    else if (side < -MAXPLMOVE) 
	side = -MAXPLMOVE; 
 
    cmd->forwardmove += forward; 
    cmd->sidemove += side;
    
    // special buttons
    if (sendpause) 
    { 
	sendpause = false; 
	cmd->buttons = BT_SPECIAL | BTS_PAUSE; 
    } 
 
    if (sendsave) 
    { 
	sendsave = false; 
	cmd->buttons = BT_SPECIAL | BTS_SAVEGAME | (savegameslot<<BTS_SAVESHIFT); 
    } 
} 
 

//
// RDOOM: the sky for gamemode/gameepisode/gamemap. DOOM II: by map; DOOM 1:
// by episode, episode 5 being SIGIL. SIGIL's SKY5 is 240 tall (for ports
// with tall skies) and this renderer wraps at 128, so its 128-tall SKY5_ZD
// is used when there; missing skies fall back rather than stop the game.
//
void G_SetSky (void)
{
    // RDOOM: UMAPINFO's sky; a tall one (SIGIL's 240-high SKY5/SKY6) as
    // its 128-high _ZD version when there is one, as for SIGIL below
    umi_map_t *umi = UMI_Current (gameepisode, gamemap);
    if (umi && umi->skytexture[0] && R_CheckTextureNumForName (umi->skytexture) >= 0)
    {
	char zd[16];
	snprintf (zd, sizeof(zd), "%s_ZD", umi->skytexture);
	skytexture = R_TextureNumForName (umi->skytexture);
	if (textureheight[skytexture] > 128*FRACUNIT
	    && R_CheckTextureNumForName (zd) >= 0)
	    skytexture = R_TextureNumForName (zd);
	return;
    }

    if (gamemode == commercial)
    {
	if (gamemap < 12)
	    skytexture = R_TextureNumForName ("SKY1");
	else if (gamemap < 21)
	    skytexture = R_TextureNumForName ("SKY2");
	else
	    skytexture = R_TextureNumForName ("SKY3");
	return;
    }
    switch (gameepisode)
    {
      case 2:
	skytexture = R_TextureNumForName ("SKY2");
	break;
      case 3:
	skytexture = R_TextureNumForName ("SKY3");
	break;
      case 4:	// Special Edition sky
	skytexture = R_TextureNumForName ("SKY4");
	break;
      case 5:	// SIGIL: the first of these that exists
	{
	    static char* sky5[] = { "SKY5_ZD", "SKY5", "SKY4", "SKY1" };
	    int		i;
	    for (i = 0; i < 3 && R_CheckTextureNumForName (sky5[i]) < 0; i++)
		;
	    skytexture = R_TextureNumForName (sky5[i]);
	}
	break;
      default:
	skytexture = R_TextureNumForName ("SKY1");
	break;
    }
}

//
// G_DoLoadLevel 
//
extern  gamestate_t     wipegamestate; 
 
void G_DoLoadLevel (void) 
{ 
    int             i; 

    rst_loading ();	// RDOOM: stats: the next frame carries the load
    // RDOOM: an episode-only add-on's DEHACKED changes, or the base game's
    DEH_SetEpisode (gamemode == commercial ? 0 : gameepisode);
    R_SetEpisodeTextures (gamemode == commercial ? 0 : gameepisode);
    // (and its rules: UMAPINFO can lead from one episode into another)
    i = gamemode == commercial ? 0 : gameepisode;
    if (!demoplayback && P_GameRules (i) != game_boom)
	P_UseGameRules (i);

    // Set the sky map.
    // First thing, we have a dummy sky texture name,
    //  a flat. The data is in the WAD only because
    //  we look for an actual index, instead of simply
    //  setting one.
    skyflatnum = R_FlatNumForName ( SKYFLATNAME );

    // DOOM determines the sky texture to be used
    // depending on the current episode, and the game version.
    // RDOOM: this compared gamemode with pack_tnt/pack_plut, which belong to
    // GameMission_t: retail (3) == pack_plut (3), so The Ultimate Doom took
    // DOOM II's rule (sky by map number) here and its episode 4 levels
    // showed the wrong sky after the first one. One rule for both places:
    G_SetSky ();

    levelstarttic = gametic;        // for time calculation

    // RDOOM: Boom counts the Revenant tracer's tic from each level start
    if (!demo_compatibility)
	basetic = gametic;
    
    if (wipegamestate == GS_LEVEL) 
	wipegamestate = -1;             // force a wipe 

    gamestate = GS_LEVEL; 

    for (i=0 ; i<MAXPLAYERS ; i++) 
    { 
	if (playeringame[i] && players[i].playerstate == PST_DEAD) 
	    players[i].playerstate = PST_REBORN; 
	memset (players[i].frags,0,sizeof(players[i].frags)); 
    } 
		 
    P_SetupLevel (gameepisode, gamemap, 0, gameskill);    
    displayplayer = consoleplayer;		// view the guy you are playing    
    starttime = I_GetTime (); 
    gameaction = ga_nothing; 
    Z_CheckHeap ();

    // RDOOM test hook: RDOOM_BENCH=x,y,angle puts the player there in god
    // mode at each level start (a fixed scene for frame-rate benchmarks;
    // a demo can't carry a cheat)
    {
	const char*	e = getenv ("RDOOM_BENCH");
	int		x, y, a;
	player_t*	pl = &players[consoleplayer];

	if (e && sscanf (e, "%d,%d,%d", &x, &y, &a) == 3 && pl->mo)
	{
	    P_TeleportMove (pl->mo, x << FRACBITS, y << FRACBITS);
	    pl->mo->z = pl->mo->floorz;
	    pl->mo->angle = (angle_t)((long long)a * ANG45 / 45);
	    pl->viewz = pl->mo->z + VIEWHEIGHT;
	    pl->cheats |= CF_GODMODE;
	    R_InterpSnapMobj (pl->mo);
	}
    }
    
    // clear cmd building stuff
    memset (gamekeydown, 0, sizeof(gamekeydown)); 
    G_ForgetTaps ();		// RDOOM
    joyxmove = joyymove = 0; 
    mousex = mousey = 0; 
    mtaken_x = mtotal_x;		// RDOOM: (and what's pending)
    mtaken_y = mtotal_y;
    sendpause = sendsave = paused = false; 
    memset (mousearray, 0, sizeof(mousearray));	// RDOOM: was sizeof(pointer)
    memset (joyarray, 0, sizeof(joyarray));
} 
 
 
//
// G_Responder  
// Get info needed to make ticcmd_ts for the players.
// 
boolean G_Responder (event_t* ev) 
{ 
    int		i;

    // allow spy mode changes even during the demo
    if (gamestate == GS_LEVEL && ev->type == ev_keydown 
	&& ev->data1 == KEY_F12 && (singledemo || !deathmatch) )
    {
	// spy mode 
	do 
	{ 
	    displayplayer++; 
	    if (displayplayer == MAXPLAYERS) 
		displayplayer = 0; 
	} while (!playeringame[displayplayer] && displayplayer != consoleplayer); 
	return true; 
    }
    
    // any other key pops up menu if in demos
    if (gameaction == ga_nothing && !singledemo && 
	(demoplayback || gamestate == GS_DEMOSCREEN) 
	) 
    { 
	if (ev->type == ev_keydown ||  
	    (ev->type == ev_mouse && ev->data1) || 
	    (ev->type == ev_joystick && ev->data1) ) 
	{ 
	    M_StartControlPanel (); 
	    return true; 
	} 
	return false; 
    } 
 
    if (gamestate == GS_LEVEL) 
    { 
#if 0 
	if (devparm && ev->type == ev_keydown && ev->data1 == ';') 
	{ 
	    G_DeathMatchSpawnPlayer (0); 
	    return true; 
	} 
#endif 
	if (HU_Responder (ev)) 
	    return true;	// chat ate the event 
	if (ST_Responder (ev)) 
	    return true;	// status window ate it 
	if (AM_Responder (ev)) 
	    return true;	// automap ate it 
    } 
	 
    if (gamestate == GS_FINALE) 
    { 
	if (F_Responder (ev)) 
	    return true;	// finale ate the event 
    } 
	 
    switch (ev->type) 
    { 
      case ev_keydown: 
	if (ev->data1 == KEY_PAUSE) 
	{ 
	    sendpause = true; 
	    return true; 
	} 
	if (ev->data1 <NUMKEYS) 
	{
	    keytapped[ev->data1] |= !gamekeydown[ev->data1];	// RDOOM
	    gamekeydown[ev->data1] = true; 
	}
	return true;    // eat key down events 
 
      case ev_keyup: 
	if (ev->data1 <NUMKEYS) 
	    gamekeydown[ev->data1] = false; 
	return false;   // always let key up events filter down 
		 
      case ev_mouse: 
	for (i=0 ; i<3 ; i++)		// RDOOM
	    mousetapped[i] |= (ev->data1 >> i & 1) && !mousebuttons[i];
	mousebuttons[0] = ev->data1 & 1; 
	mousebuttons[1] = ev->data1 & 2; 
	mousebuttons[2] = ev->data1 & 4; 
	// RDOOM: add up every motion report until the next tic is built
	// (as DOS DOOM's mouse driver did); keeping only the last one lost
	// most of the movement of a mouse that reports often.
	// (in tenths, so that no event loses its remainder: small steps lost
	// up to a sixth)
	mtenths_x += ev->data2*(mouseSensitivity+5);
	mtenths_y += ev->data3*(mouseSensitivity+5);
	mtotal_x = mtenths_x/10;
	mtotal_y = mtenths_y/10;
	MouseSample ();
	return true;    // eat events 
 
      case ev_joystick: 
	joybuttons[0] = ev->data1 & 1; 
	joybuttons[1] = ev->data1 & 2; 
	joybuttons[2] = ev->data1 & 4; 
	joybuttons[3] = ev->data1 & 8; 
	joyxmove = ev->data2; 
	joyymove = ev->data3; 
	return true;    // eat events 
 
      default: 
	break; 
    } 
 
    return false; 
} 
 
 
 
//
// G_Ticker
// Make ticcmd_ts for the players.
//
void G_Ticker (void) 
{ 
    short	check = 0;
    int		i;
    int		buf; 
    ticcmd_t*	cmd;
    
    // do player reborns if needed
    for (i=0 ; i<MAXPLAYERS ; i++) 
	if (playeringame[i] && players[i].playerstate == PST_REBORN) 
	    G_DoReborn (i);
    
    // do things to change the game state
    while (gameaction != ga_nothing) 
    { 
	switch (gameaction) 
	{ 
	  case ga_loadlevel: 
	    G_DoLoadLevel (); 
	    break; 
	  case ga_newgame: 
	    G_DoNewGame (); 
	    break; 
	  case ga_loadgame: 
	    G_DoLoadGame (); 
	    break; 
	  case ga_savegame: 
	    G_DoSaveGame (); 
	    break; 
	  case ga_playdemo: 
	    G_DoPlayDemo (); 
	    break; 
	  case ga_completed: 
	    G_DoCompleted (); 
	    break; 
	  case ga_victory: 
	    F_StartFinale (); 
	    break; 
	  case ga_worlddone: 
	    G_DoWorldDone (); 
	    break; 
	  case ga_screenshot: 
	    M_ScreenShot (); 
	    gameaction = ga_nothing; 
	    break; 
	  case ga_nothing: 
	    break; 
	} 
    }
    
    // get commands, check consistancy,
    // and build new consistancy check
    buf = (gametic/ticdup)%BACKUPTICS; 
    // RDOOM: in a network game, the world so far in 16 bits (d_lan.c)
    if (lan_game)
	check = LAN_Check ();
 
    for (i=0 ; i<MAXPLAYERS ; i++)
    {
	if (playeringame[i]) 
	{ 
	    cmd = &players[i].cmd; 
 
	    memcpy (cmd, &netcmds[i][buf], sizeof(ticcmd_t)); 
 
	    if (demoplayback) 
		G_ReadDemoTiccmd (cmd); 
	    if (demorecording) 
		G_WriteDemoTiccmd (cmd);
	    
	    // check for turbo cheats
	    if (cmd->forwardmove > TURBOTHRESHOLD 
		&& !(gametic&31) && ((gametic>>5)&3) == i )
	    {
		static char turbomessage[80];
		extern char *player_names[4];
		sprintf (turbomessage, "%s is turbo!",player_names[i]);
		players[consoleplayer].message = turbomessage;
	    }
			
	    if (netgame && !netdemo && !(gametic%ticdup) ) 
	    { 
		if (gametic > BACKUPTICS 
		    && consistancy[i][buf] != cmd->consistancy) 
		{ 
		    if (lan_game)
			LAN_OutOfStep (i, gametic);
		    else
		    I_Error ("consistency failure (%i should be %i)",
			     cmd->consistancy, consistancy[i][buf]); 
		} 
		if (lan_game)
		    consistancy[i][buf] = check;
		else if (players[i].mo) 
		    consistancy[i][buf] = players[i].mo->x; 
		else 
		    consistancy[i][buf] = rndindex; 
	    } 
	}
    }
    
    // check for special buttons
    for (i=0 ; i<MAXPLAYERS ; i++)
    {
	if (playeringame[i]) 
	{ 
	    if (players[i].cmd.buttons & BT_SPECIAL) 
	    { 
		switch (players[i].cmd.buttons & BT_SPECIALMASK) 
		{ 
		  case BTS_PAUSE: 
		    paused ^= 1; 
		    if (paused) 
			S_PauseSound (); 
		    else 
			S_ResumeSound (); 
		    break; 
					 
		  case BTS_SAVEGAME: 
		    if (lan_game)
			break;	// (m_menu.c, M_NoNetSave)
		    if (!savedescription[0]) 
			strcpy (savedescription, "NET GAME"); 
		    savegameslot =  
			(players[i].cmd.buttons & BTS_SAVEMASK)>>BTS_SAVESHIFT; 
		    gameaction = ga_savegame; 
		    break; 
		} 
	    } 
	}
    }
    
    // do main actions
    switch (gamestate) 
    { 
      case GS_LEVEL: 
	P_Ticker (); 
	ST_Ticker (); 
	AM_Ticker (); 
	HU_Ticker ();            
	break; 
	 
      case GS_INTERMISSION: 
	WI_Ticker (); 
	break; 
			 
      case GS_FINALE: 
	F_Ticker (); 
	break; 
 
      case GS_DEMOSCREEN: 
	D_PageTicker (); 
	break; 
    }        
} 
 
 
//
// PLAYER STRUCTURE FUNCTIONS
// also see P_SpawnPlayer in P_Things
//

//
// G_InitPlayer 
// Called at the start.
// Called by the game initialization functions.
//
void G_InitPlayer (int player) 
{ 
    player_t*	p; 
 
    // set up the saved info         
    p = &players[player]; 
	 
    // clear everything else to defaults 
    G_PlayerReborn (player); 
	 
} 
 
 

//
// G_PlayerFinishLevel
// Can when a player completes a level.
//
void G_PlayerFinishLevel (int player) 
{ 
    player_t*	p; 
	 
    p = &players[player]; 
	 
    memset (p->powers, 0, sizeof (p->powers)); 
    memset (p->cards, 0, sizeof (p->cards)); 
    p->mo->flags &= ~MF_SHADOW;		// cancel invisibility 
    p->extralight = 0;			// cancel gun flashes 
    p->fixedcolormap = 0;		// cancel ir gogles 
    p->damagecount = 0;			// no palette changes 
    p->bonuscount = 0; 
} 
 

//
// G_PlayerReborn
// Called after a player dies 
// almost everything is cleared and initialized 
//
void G_PlayerReborn (int player) 
{ 
    player_t*	p; 
    int		i; 
    int		frags[MAXPLAYERS]; 
    int		killcount;
    int		itemcount;
    int		secretcount; 
	 
    memcpy (frags,players[player].frags,sizeof(frags)); 
    killcount = players[player].killcount; 
    itemcount = players[player].itemcount; 
    secretcount = players[player].secretcount; 
	 
    p = &players[player]; 
    memset (p, 0, sizeof(*p)); 
 
    memcpy (players[player].frags, frags, sizeof(players[player].frags)); 
    players[player].killcount = killcount; 
    players[player].itemcount = itemcount; 
    players[player].secretcount = secretcount; 
 
    p->usedown = p->attackdown = true;	// don't do anything immediately 
    p->playerstate = PST_LIVE;       
    p->health = deh_initial_health;	// RDOOM: DEHACKED (100)
    p->readyweapon = p->pendingweapon = wp_pistol; 
    p->weaponowned[wp_fist] = true; 
    p->weaponowned[wp_pistol] = true; 
    p->ammo[am_clip] = deh_initial_bullets;	// RDOOM: DEHACKED (50)
	 
    for (i=0 ; i<NUMAMMO ; i++) 
	p->maxammo[i] = maxammo[i]; 
		 
}

//
// G_CheckSpot  
// Returns false if the player cannot be respawned
// at the given mapthing_t spot  
// because something is occupying it 
//
void P_SpawnPlayer (mapthing_t* mthing); 
 
boolean
G_CheckSpot
( int		playernum,
  mapthing_t*	mthing ) 
{ 
    fixed_t		x;
    fixed_t		y; 
    subsector_t*	ss; 
    unsigned		an; 
    mobj_t*		mo; 
    int			i;
	
    if (!players[playernum].mo)
    {
	// first spawn of level, before corpses
	// (RDOOM: not those who left the game: theirs is long freed)
	for (i=0 ; i<playernum ; i++)
	    if (playeringame[i] && players[i].mo
		&& players[i].mo->x == mthing->x << FRACBITS
		&& players[i].mo->y == mthing->y << FRACBITS)
		return false;	
	return true;
    }
		
    x = mthing->x << FRACBITS; 
    y = mthing->y << FRACBITS; 
	 
    if (!P_CheckPosition (players[playernum].mo, x, y) ) 
	return false; 
 
    // flush an old corpse if needed 
    if (bodyqueslot >= BODYQUESIZE) 
	P_RemoveMobj (bodyque[bodyqueslot%BODYQUESIZE]); 
    bodyque[bodyqueslot%BODYQUESIZE] = players[playernum].mo; 
    bodyqueslot++; 
	
    // spawn a teleport fog 
    ss = R_PointInSubsector (x,y); 
    // RDOOM: unsigned. The product was a signed int: facing 180 degrees or
    // more it went negative, and the fog's place was read from outside the
    // tables (1993: some other memory; today: a crash). Demos don't mind
    // where the fog is.
    an = ( (unsigned)ANG45 * (mthing->angle/45) ) >> ANGLETOFINESHIFT; 
 
    mo = P_SpawnMobj (x+20*finecosine[an], y+20*finesine[an] 
		      , ss->sector->floorheight 
		      , MT_TFOG); 
	 
    if (players[consoleplayer].viewz != 1) 
	S_StartSound (mo, sfx_telept);	// don't start sound on first frame 
 
    return true; 
} 


//
// G_DeathMatchSpawnPlayer 
// Spawns a player at one of the random death match spots 
// called at level load and each death 
//
void G_DeathMatchSpawnPlayer (int playernum) 
{ 
    int             i,j; 
    int				selections; 
	 
    selections = deathmatch_p - deathmatchstarts; 
    if (selections < 4) 
	I_Error ("Only %i deathmatch spots, 4 required", selections); 
 
    for (j=0 ; j<20 ; j++) 
    { 
	i = P_Random() % selections; 
	if (G_CheckSpot (playernum, &deathmatchstarts[i]) ) 
	{ 
	    deathmatchstarts[i].type = playernum+1; 
	    P_SpawnPlayer (&deathmatchstarts[i]); 
	    return; 
	} 
    } 
 
    // no good spot, so the player will probably get stuck 
    P_SpawnPlayer (&playerstarts[playernum]); 
} 

//
// G_DoReborn 
// 
void G_DoReborn (int playernum) 
{ 
    int                             i; 
	 
    if (!netgame)
    {
	// reload the level from scratch
	gameaction = ga_loadlevel;  
    }
    else 
    {
	// respawn at the start

	// first dissasociate the corpse 
	players[playernum].mo->player = NULL;   
		 
	// spawn at random spot if in death match 
	if (deathmatch) 
	{ 
	    G_DeathMatchSpawnPlayer (playernum); 
	    return; 
	} 
		 
	if (G_CheckSpot (playernum, &playerstarts[playernum]) ) 
	{ 
	    P_SpawnPlayer (&playerstarts[playernum]); 
	    return; 
	}
	
	// try to spawn at one of the other players spots 
	for (i=0 ; i<MAXPLAYERS ; i++)
	{
	    if (G_CheckSpot (playernum, &playerstarts[i]) ) 
	    { 
		playerstarts[i].type = playernum+1;	// fake as other player 
		P_SpawnPlayer (&playerstarts[i]); 
		playerstarts[i].type = i+1;		// restore 
		return; 
	    }	    
	    // he's going to be inside something.  Too bad.
	}
	P_SpawnPlayer (&playerstarts[playernum]); 
    } 
} 
 
 
void G_ScreenShot (void) 
{ 
    gameaction = ga_screenshot; 
} 
 


// DOOM Par Times
// RDOOM: [6]: episode 4 read past the end of the old [4] (unseen: the
// intermission shows no par for it); episode 5 is SIGIL's, from its
// DEHACKED lump.
int pars[7][10] = 
{ 
    {0}, 
    {0,30,75,120,90,165,180,180,30,165}, 
    {0,90,90,90,120,90,360,240,30,170}, 
    {0,90,45,90,150,90,90,165,30,135},
    {0},
    {0,90,150,360,420,780,420,780,300,660},
    {0}		// episode 6 (SIGIL II): from its UMAPINFO / DEHACKED
}; 

// DOOM II Par Times
int cpars[32] =
{
    30,90,120,120,90,150,120,120,270,90,	//  1-10
    210,150,150,150,210,150,420,150,210,150,	// 11-20
    240,150,180,150,150,300,330,420,300,180,	// 21-30
    120,30					// 31-32
};
 

//
// G_DoCompleted 
//
boolean		secretexit; 
extern char*	pagename; 
 
void G_ExitLevel (void) 
{ 
    secretexit = false; 
    gameaction = ga_completed; 
} 

// Here's for the german edition.
void G_SecretExitLevel (void) 
{ 
    // IF NO WOLF3D LEVELS, NO SECRET EXIT!
    if ( (gamemode == commercial)
      && (W_CheckNumForName("map31")<0))
	secretexit = false;
    else
	secretexit = true; 
    gameaction = ga_completed; 
} 
 
int		umi_nextepisode;	// RDOOM: UMAPINFO's next map's episode, 0: same

void G_DoCompleted (void) 
{ 
    int             i; 
    umi_map_t*	    umi;
	 
    gameaction = ga_nothing; 
 
    for (i=0 ; i<MAXPLAYERS ; i++) 
	if (playeringame[i]) 
	    G_PlayerFinishLevel (i);        // take away cards and stuff 
	 
    if (automapactive) 
	AM_Stop (); 

    // RDOOM: UMAPINFO: this map's exits, ending and pictures
    umi = UMI_Current (gameepisode, gamemap);
    umi_nextepisode = 0;
    memset (wminfo.lastpic, 0, sizeof(wminfo.lastpic));
    memset (wminfo.nextpic, 0, sizeof(wminfo.nextpic));
    memset (wminfo.exitpic, 0, sizeof(wminfo.exitpic));
    memset (wminfo.enterpic, 0, sizeof(wminfo.enterpic));
    wminfo.nonext = false;
    wminfo.nextother = false;
    if (umi)
    {
	const char *target = secretexit && umi->nextsecret[0] ? umi->nextsecret
			   : umi->next[0] ? umi->next : NULL;
	int ep, mp;

	if (target && UMI_MapNumbers (target, &ep, &mp))
	{
	    umi_map_t *n = UMI_Find (target);
	    wminfo.next = mp - 1;
	    umi_nextepisode = ep;
	    wminfo.nextother = gamemode != commercial && ep != gameepisode;
	    if (n)
	    {
		memcpy (wminfo.nextpic, n->levelpic, 9);
		memcpy (wminfo.enterpic, n->enterpic, 9);
	    }
	}
	else if (UMI_IsEnding (umi))
	{
	    if (umi->nointermission)
	    {
		gameaction = ga_victory;
		return;
	    }
	    wminfo.nonext = true;
	}
	memcpy (wminfo.lastpic, umi->levelpic, 9);
	memcpy (wminfo.exitpic, umi->exitpic, 9);
	if (gamemap == 9 && gamemode != commercial)
	    for (i=0 ; i<MAXPLAYERS ; i++) 
		players[i].didsecret = true; 
	if (umi_nextepisode || wminfo.nonext)
	    goto umi_done;
    }
	
    if ( gamemode != commercial)
	switch(gamemap)
	{
	  case 8:
	    gameaction = ga_victory;
	    return;
	  case 9: 
	    for (i=0 ; i<MAXPLAYERS ; i++) 
		players[i].didsecret = true; 
	    break;
	}
		
//#if 0  Hmmm - why?
    if ( (gamemap == 8)
	 && (gamemode != commercial) ) 
    {
	// victory 
	gameaction = ga_victory; 
	return; 
    } 
	 
    if ( (gamemap == 9)
	 && (gamemode != commercial) ) 
    {
	// exit secret level 
	for (i=0 ; i<MAXPLAYERS ; i++) 
	    players[i].didsecret = true; 
    } 
//#endif
    
	 
    wminfo.didsecret = players[consoleplayer].didsecret; 
    wminfo.epsd = gameepisode -1; 
    wminfo.last = gamemap -1;
    
    // wminfo.next is 0 biased, unlike gamemap
    if ( gamemode == commercial)
    {
	if (secretexit)
	    switch(gamemap)
	    {
	      case 15: wminfo.next = 30; break;
	      case 31: wminfo.next = 31; break;
	    }
	else
	    switch(gamemap)
	    {
	      case 31:
	      case 32: wminfo.next = 15; break;
	      default: wminfo.next = gamemap;
	    }
    }
    else
    {
	if (secretexit) 
	    wminfo.next = 8; 	// go to secret level 
	else if (gamemap == 9) 
	{
	    // returning from secret level 
	    switch (gameepisode) 
	    { 
	      case 1: 
		wminfo.next = 3; 
		break; 
	      case 2: 
		wminfo.next = 5; 
		break; 
	      case 3: 
		wminfo.next = 6; 
		break; 
	      case 4:
		wminfo.next = 2;
		break;
	      case 5:		// RDOOM: SIGIL, E5M9 returns to E5M7
		wminfo.next = 6;
		break;
	    }                
	} 
	else 
	    wminfo.next = gamemap;          // go to next level 
    }
    // RDOOM: the next map's UMAPINFO pictures, if it has an entry
    {
	umi_map_t *n = UMI_Current (gameepisode, wminfo.next + 1);
	if (n)
	{
	    memcpy (wminfo.nextpic, n->levelpic, 9);
	    memcpy (wminfo.enterpic, n->enterpic, 9);
	}
    }

  umi_done:
    wminfo.didsecret = players[consoleplayer].didsecret; 
    wminfo.epsd = gameepisode -1; 
    wminfo.last = gamemap -1;
		 
    wminfo.maxkills = totalkills; 
    wminfo.maxitems = totalitems; 
    wminfo.maxsecret = totalsecret; 
    wminfo.maxfrags = 0; 
    if ( gamemode == commercial )
	wminfo.partime = 35*cpars[gamemap-1]; 
    else
	wminfo.partime = 35*pars[gameepisode][gamemap]; 
    // RDOOM: a DEHACKED [PARS] entry wins
    i = DEH_Par (gamemode == commercial ? 0 : gameepisode, gamemap);
    if (i >= 0)
	wminfo.partime = 35*i;
    if (umi && umi->partime > 0)	// RDOOM: and UMAPINFO's over both
	wminfo.partime = 35*umi->partime;
    wminfo.pnum = consoleplayer; 
 
    for (i=0 ; i<MAXPLAYERS ; i++) 
    { 
	wminfo.plyr[i].in = playeringame[i]; 
	wminfo.plyr[i].skills = players[i].killcount; 
	wminfo.plyr[i].sitems = players[i].itemcount; 
	wminfo.plyr[i].ssecret = players[i].secretcount; 
	wminfo.plyr[i].stime = leveltime; 
	memcpy (wminfo.plyr[i].frags, players[i].frags 
		, sizeof(wminfo.plyr[i].frags)); 
    } 
 
    gamestate = GS_INTERMISSION; 
    viewactive = false; 
    automapactive = false; 
 
    if (statcopy)
	memcpy (statcopy, &wminfo, sizeof(wminfo));
	
    WI_Start (&wminfo); 
} 


//
// G_WorldDone 
//
void G_WorldDone (void) 
{ 
    gameaction = ga_worlddone; 

    if (secretexit) 
	players[consoleplayer].didsecret = true; 

    // RDOOM: UMAPINFO: story text after this map, or the game's ending
    {
	umi_map_t *umi = UMI_Current (gameepisode, gamemap);
	if (umi)
	{
	    char *text = secretexit ? umi->intertextsecret : umi->intertext;
	    if (!umi_nextepisode && UMI_IsEnding (umi))
	    {
		F_StartFinale ();
		return;
	    }
	    if (text && text[0])
	    {
		F_StartFinale ();
		return;
	    }
	    if (text)		// "clear": no story text here
		return;
	}
    }

    if ( gamemode == commercial )
    {
	switch (gamemap)
	{
	  case 15:
	  case 31:
	    if (!secretexit)
		break;
	  case 6:
	  case 11:
	  case 20:
	  case 30:
	    F_StartFinale ();
	    break;
	}
    }
} 
 
void G_DoWorldDone (void) 
{        
    gamestate = GS_LEVEL; 
    gamemap = wminfo.next+1; 
    if (umi_nextepisode && gamemode != commercial)	// RDOOM: UMAPINFO
	gameepisode = umi_nextepisode;
    G_DoLoadLevel (); 
    gameaction = ga_nothing; 
    viewactive = true; 
} 
 


//
// G_InitFromSavegame
// Can be called by the startup code or the menu task. 
//
extern boolean setsizeneeded;
void R_ExecuteSetViewSize (void);

char	savename[256];

void G_LoadGame (char* name) 
{ 
    strcpy (savename, name); 
    gameaction = ga_loadgame; 
} 
 
#define VERSIONSIZE		16 


void G_DoLoadGame (void) 
{ 
    int		length; 
    int		i; 
    int		a,b,c; 
    char	vcheck[VERSIONSIZE]; 
	 
    gameaction = ga_nothing; 
	 
    length = M_ReadFile (savename, &savebuffer); 
    save_p = savebuffer + SAVESTRINGSIZE;
    
    // skip the description field 
    memset (vcheck,0,sizeof(vcheck)); 
    sprintf (vcheck,RDOOM_SAVEVERSION); 
    // RDOOM: vanilla returned silently on a bad version (the menu just
    // closed, and the buffer was never freed) and read a too-short file
    // past its end. Say why instead.
    // RDOOM: version 3 saves (v1.1 to v1.6) still load: their structures
    // are those of today without the Boom fields (see p_saveg.c)
        // (and version 5 saves, v1.7 and v1.8: without MBF's fields)
    savegame_version = 6;
    if (length >= SAVEHEADERSIZE && memcmp (save_p, vcheck, VERSIONSIZE))
    {
	memset (vcheck,0,sizeof(vcheck));
	sprintf (vcheck,RDOOM_SAVEVERSION5);
	savegame_version = 5;
    }
    if (length >= SAVEHEADERSIZE && memcmp (save_p, vcheck, VERSIONSIZE))
    {
	memset (vcheck,0,sizeof(vcheck));
	sprintf (vcheck,RDOOM_SAVEVERSION3);
	savegame_version = 3;
    }
    if (length < SAVEHEADERSIZE
	|| memcmp (save_p, vcheck, VERSIONSIZE)) 
    {
	Z_Free (savebuffer);
	savebuffer = NULL;
	// started with -loadgame: no level or title is running yet
	if (gamestate == GS_LEVEL && !usergame && !demoplayback)
	{
	    D_StartTitle ();
	    D_DoAdvanceDemo ();	// the title screen, right away
	}
	M_StartMessage ("THIS SAVE CAN'T BE LOADED:\n"
			"IT IS FROM AN OLDER VERSION OF\n"
			"RASPBERRY DOOM, OR DAMAGED.\n\n"
			"PRESS A KEY.", NULL, false);
	return;
    }
    save_p += VERSIONSIZE; 
    save_end = savebuffer + length;	// RDOOM: reads are checked against it
			 
    gameskill = *save_p++; 
    gameepisode = *save_p++; 
    gamemap = *save_p++; 
    for (i=0 ; i<MAXPLAYERS ; i++) 
	playeringame[i] = *save_p++; 

    // load a base level 
    G_InitNew (gameskill, gameepisode, gamemap); 
 
    // get the times 
    a = *save_p++; 
    b = *save_p++; 
    c = *save_p++; 
    leveltime = (a<<16) + (b<<8) + c; 
	 
    // dearchive all the modifications
    P_UnArchivePlayers (); 
    P_UnArchiveWorld (); 
    P_UnArchiveWorldBoom ();	// RDOOM: version 4
    P_UnArchiveThinkers (); 
    P_UnArchiveSpecials (); 
 
    if (save_p >= save_end || *save_p != 0x1d) 
	I_Error ("This save is damaged and can't be loaded.");
    save_end = NULL;
    
    // done 
    Z_Free (savebuffer); 
    savebuffer = NULL;
 
    if (setsizeneeded)
	R_ExecuteSetViewSize ();
    
    // draw the pattern into the back screen
    R_FillBackScreen ();   
} 
 

//
// G_SaveGame
// Called by the menu task.
// Description is a 24 byte text string 
//
void
G_SaveGame
( int	slot,
  char*	description ) 
{ 
    savegameslot = slot; 
    strcpy (savedescription, description); 
    sendsave = true; 
} 
 
void G_DoSaveGame (void) 
{ 
    char	name[100]; 
    char	name2[VERSIONSIZE]; 
    char*	description; 
    int		length; 
    int		i; 
    size_t	savesize;
    boolean	saved;
	
    if (M_CheckParm("-cdrom"))
	sprintf(name,"c:\\doomdata\\"SAVEGAMENAME"%d.dsg",savegameslot);
    else
	sprintf (name,SAVEGAMENAME"%d.dsg",savegameslot); 
    description = savedescription; 
	 
    savesize = SAVEHEADERSIZE + P_ArchiveSize ();
    save_p = savebuffer = malloc(savesize);
    if (!savebuffer)
	I_Error ("Out of memory for savegame buffer");
	 
    memcpy (save_p, description, SAVESTRINGSIZE); 
    save_p += SAVESTRINGSIZE; 
    memset (name2,0,sizeof(name2)); 
    sprintf (name2,RDOOM_SAVEVERSION); 
    memcpy (save_p, name2, VERSIONSIZE); 
    save_p += VERSIONSIZE; 
	 
    *save_p++ = gameskill; 
    *save_p++ = gameepisode; 
    *save_p++ = gamemap; 
    for (i=0 ; i<MAXPLAYERS ; i++) 
	*save_p++ = playeringame[i]; 
    *save_p++ = leveltime>>16; 
    *save_p++ = leveltime>>8; 
    *save_p++ = leveltime; 
 
    P_ArchivePlayers (); 
    P_ArchiveWorld (); 
    P_ArchiveWorldBoom ();	// RDOOM
    P_ArchiveThinkers (); 
    P_ArchiveSpecials (); 
	 
    *save_p++ = 0x1d;		// consistancy marker 
	 
    length = save_p - savebuffer; 
    if (length > savesize) 
	I_Error ("Savegame buffer overrun"); 
    saved = M_WriteFile (name, savebuffer, length); 
    free (savebuffer);
    savebuffer = NULL;
    gameaction = ga_nothing; 
    savedescription[0] = 0;		 
	 
    // RDOOM: vanilla said "game saved" even when the write failed
    players[consoleplayer].message = saved ? DEH_String (GGSAVED) : (char*)"GAME NOT SAVED: CAN'T WRITE TO THE SD CARD";

    // draw the pattern into the back screen
    R_FillBackScreen ();	
} 
 

//
// G_InitNew
// Can be called by the startup code or the menu task,
// consoleplayer, displayplayer, playeringame[] should be set. 
//
skill_t	d_skill; 
int     d_episode; 
int     d_map; 
 
void
G_DeferedInitNew
( skill_t	skill,
  int		episode,
  int		map) 
{ 
    d_skill = skill; 
    d_episode = episode; 
    d_map = map; 
    gameaction = ga_newgame; 
} 


void G_DoNewGame (void) 
{
    demoplayback = false; 
    netdemo = false;
    netgame = false;
    deathmatch = false;
    playeringame[1] = playeringame[2] = playeringame[3] = 0;
    respawnparm = false;
    fastparm = false;
    nomonsters = false;
    consoleplayer = 0;
    G_InitNew (d_skill, d_episode, d_map); 
    gameaction = ga_nothing; 
} 

// The sky texture to be used instead of the F_SKY1 dummy.
extern  int	skytexture; 


void
G_InitNew
( skill_t	skill,
  int		episode,
  int		map ) 
{ 
    int             i; 
	 
    if (paused) 
    { 
	paused = false; 
	S_ResumeSound (); 
    } 
	

    if (skill > sk_nightmare) 
	skill = sk_nightmare;


    // This was quite messy with SPECIAL and commented parts.
    // Supposedly hacks to make the latest edition work.
    // It might not work properly.
    if (episode < 1)
      episode = 1; 

    if ( gamemode == retail )
    {
      if (episode > gameepisodes)	// RDOOM: 4, or 5 with SIGIL
	episode = gameepisodes;
    }
    else if ( gamemode == shareware )
    {
      if (episode > 1) 
	   episode = 1;	// only start episode 1 on shareware
    }  
    else
    {
      if (episode > 3)
	episode = 3;
    }
    

  
    if (map < 1) 
	map = 1;
    
    if ( (map > 9)
	 && ( gamemode != commercial) )
      map = 9; 
		 
    // RDOOM: the rules: a demo's (set by G_DoPlayDemo), else the game's
    if (demo_rules >= 0)
	G_SetBoomCompatibility (demo_rules);
    else
    {
	P_UseGameRules (gamemode == commercial ? 0 : episode);
	boom_demo = 0;
	rngseed = 1993;
    }
    demo_rules = -1;
    M_ClearRandom (); 
	 
    if (skill == sk_nightmare || respawnparm )
	respawnmonsters = true;
    else
	respawnmonsters = false;
		
    // RDOOM: MBF21 makes Nightmare's speed-ups table fields (frames
    // flagged SKILL5FAST, things' "Fast speed"), switched on and off
    // as the skill changes; DOOM's own code below otherwise
    if (mbf21)
    {
	static int	fast = 0;
	int		want = fastparm || skill == sk_nightmare;

	if (fast != want)
	{
	    for (i = 0; i < num_mobj_types; i++)
		if (mobjinfo[i].altspeed != NO_ALTSPEED)
		{
		    int swap = mobjinfo[i].speed;
		    mobjinfo[i].speed = mobjinfo[i].altspeed;
		    mobjinfo[i].altspeed = swap;
		}
	    for (i = 0; i < num_states; i++)
		if (states[i].flags & STATEF_SKILL5FAST)
		{
		    if (want && states[i].tics != 1)
			states[i].tics >>= 1;	// (1 -> 0 would loop)
		    else if (!want)
			states[i].tics <<= 1;
		}
	    fast = want;
	}
    }
    else if (fastparm || (skill == sk_nightmare && gameskill != sk_nightmare) )
    { 
	for (i=S_SARG_RUN1 ; i<=S_SARG_PAIN2 ; i++) 
	    states[i].tics >>= 1; 
	mobjinfo[MT_BRUISERSHOT].speed = 20*FRACUNIT; 
	mobjinfo[MT_HEADSHOT].speed = 20*FRACUNIT; 
	mobjinfo[MT_TROOPSHOT].speed = 20*FRACUNIT; 
    } 
    else if (skill != sk_nightmare && gameskill == sk_nightmare) 
    { 
	for (i=S_SARG_RUN1 ; i<=S_SARG_PAIN2 ; i++) 
	    states[i].tics <<= 1; 
	mobjinfo[MT_BRUISERSHOT].speed = 15*FRACUNIT; 
	mobjinfo[MT_HEADSHOT].speed = 10*FRACUNIT; 
	mobjinfo[MT_TROOPSHOT].speed = 10*FRACUNIT; 
    } 
	 
			 
    // force players to be initialized upon first level load         
    for (i=0 ; i<MAXPLAYERS ; i++) 
	players[i].playerstate = PST_REBORN; 
 
    usergame = true;                // will be set false if a demo 
    paused = false; 
    demoplayback = false; 
    automapactive = false; 
    viewactive = true; 
    gameepisode = episode; 
    gamemap = map; 
    gameskill = skill; 
 
    viewactive = true;
    
    // set the sky map for the episode
    G_SetSky ();	// RDOOM: shared with G_DoLoadLevel

    G_DoLoadLevel (); 
} 
 

//
// DEMO RECORDING 
// 
#define DEMOMARKER		0x80


void G_ReadDemoTiccmd (ticcmd_t* cmd) 
{ 
    if (*demo_p == DEMOMARKER) 
    {
	// end of demo data stream 
	G_CheckDemoStatus (); 
	return; 
    } 
    cmd->forwardmove = ((signed char)*demo_p++); 
    cmd->sidemove = ((signed char)*demo_p++); 
    cmd->angleturn = ((unsigned char)*demo_p++)<<8; 
    cmd->buttons = (unsigned char)*demo_p++; 
} 


void G_WriteDemoTiccmd (ticcmd_t* cmd) 
{ 
    if (gamekeydown['q'])           // press q to end demo recording 
	G_CheckDemoStatus (); 
    *demo_p++ = cmd->forwardmove; 
    *demo_p++ = cmd->sidemove; 
    *demo_p++ = (cmd->angleturn+128)>>8; 
    *demo_p++ = cmd->buttons; 
    demo_p -= 4; 
    if (demo_p > demoend - 16)
    {
	// no more space 
	G_CheckDemoStatus (); 
	return; 
    } 
	
    G_ReadDemoTiccmd (cmd);         // make SURE it is exactly the same 
} 
 
 
 
//
// G_RecordDemo 
// 
void G_RecordDemo (char* name) 
{ 
    int             i; 
    int				maxsize;
	
    // RDOOM: a recording is written in the original format, which plays
    // back by the original rules: a game played by Boom's isn't recorded
    // (writing Boom's own format may come later)
    if (P_GameRules (gamemode == commercial ? 0 : startepisode))
    {
	fprintf (stderr, "G_RecordDemo: this game is played by Boom's rules; "
		 "recording them isn't supported yet (not recording)\n");
	return;
    }

    usergame = false; 
    strcpy (demoname, name); 
    strcat (demoname, ".lmp"); 
    maxsize = 0x20000;
    i = M_CheckParm ("-maxdemo");
    if (i && i<myargc-1)
	maxsize = atoi(myargv[i+1])*1024;
    demobuffer = Z_Malloc (maxsize,PU_STATIC,NULL); 
    demoend = demobuffer + maxsize;
	
    demorecording = true; 
} 
 
 
void G_BeginRecording (void) 
{
    int             i; 

    basetic = gametic;	// RDOOM: see A_Tracer
		
    demo_p = demobuffer;
	
    *demo_p++ = VERSION;
    *demo_p++ = gameskill; 
    *demo_p++ = gameepisode; 
    *demo_p++ = gamemap; 
    *demo_p++ = deathmatch; 
    *demo_p++ = respawnparm;
    *demo_p++ = fastparm;
    *demo_p++ = nomonsters;
    *demo_p++ = consoleplayer;
	 
    for (i=0 ; i<MAXPLAYERS ; i++) 
	*demo_p++ = playeringame[i]; 		 
} 
 

//
// G_PlayDemo 
//

char*	defdemoname; 
 
void G_DeferedPlayDemo (char* name) 
{ 
    defdemoname = name; 
    gameaction = ga_playdemo; 
} 
 
void G_DoPlayDemo (void) 
{ 
    skill_t skill; 
    int             i, episode, map; 
	 
    gameaction = ga_nothing; 
    // RDOOM: the title screen skips a demo the IWAD hasn't got (v1.9.0:
    // DOOM: The Gallery Experience's has none), as it skips ones it can't
    // play
    if (W_CheckNumForName (defdemoname) < 0 && !singledemo && !timingdemo)
    {
	D_AdvanceDemo ();
	return;
    }
    demobuffer = demo_p = W_CacheLumpName (defdemoname, PU_STATIC); 
    basetic = gametic;	// RDOOM: see A_Tracer
    // RDOOM: the released 1.9 IWADs carry v1.9 demos (version byte 109).
    // linuxdoom 1.10 plays them identically, so accept both; otherwise the
    // title-screen attract demos never run.
    i = *demo_p++;
    boom_demo = 0;
    // RDOOM: the title screen skips demos of versions it can't play
    // (MBF's 203 and later ports'), rather than stopping on them
    if (i != VERSION && i != 109 && (i < 200 || i > 202)
	&& !singledemo && !timingdemo)
    {
      gameaction = ga_nothing;
      Z_ChangeTag (demobuffer, PU_CACHE);
      D_AdvanceDemo ();
      return;
    }
    if (i >= 200 && i <= 202)
    {
	// RDOOM: Boom's demos (versions 2.00 to 2.02, PrBoom+'s
	// G_ReadDemoHeader): a signature, whether old rules were on, the
	// usual fields, 64 bytes of options (the random seed among them),
	// then 32 players
	int compat, j;
	const byte* opt;

	demo_p += 6;			// signature
	compat = *demo_p++;
	skill = *demo_p++;
	episode = *demo_p++;
	map = *demo_p++;
	deathmatch = *demo_p++;
	consoleplayer = *demo_p++;
	opt = demo_p;
	// Boom's options (PrBoom+'s G_ReadOptions)
	monsters_remember = opt[0];
	variable_friction = opt[1];
	weapon_recoil = opt[2];
	allow_pushers = opt[3];
	player_bobbing = opt[5];
	demo_insurance = opt[9];
	if (demo_insurance)
	    fprintf (stderr, "G_DoPlayDemo: this demo uses Boom's \"demo "
		     "insurance\" (a random number stream per kind of roll),\n"
		     "which isn't supported: it will go out of sync\n");
	respawnparm = opt[6];
	fastparm = opt[7];
	nomonsters = opt[8];
	rngseed = (unsigned)opt[10] << 24 | opt[11] << 16 | opt[12] << 8 | opt[13];
	demo_p += 64;
	if (i == 200)
	    demo_p += 256 - 64;		// (killough 6/3/98)
	for (j = 0; j < 32; j++)
	{
	    if (j < MAXPLAYERS)
		playeringame[j] = demo_p[j];
	}
	demo_p += 32;
	boom_demo = 1;
	// Boom 2.00 and 2.01 had slightly different rules (PrBoom+'s
	// boom_201_compatibility: stuck doors and stairs)
	demo_rules = compat ? 0 : i < 202 ? 201 : 1;
    }
    else if (i != VERSION && i != 109)
    {
      fprintf( stderr, "Demo is from a different game version (%d)!\n", i);
      gameaction = ga_nothing;
      return;
    }
    else
    {
    demo_rules = 0;	// RDOOM: vanilla demos, vanilla rules (as PrBoom+)
    skill = *demo_p++; 
    episode = *demo_p++; 
    map = *demo_p++; 
    deathmatch = *demo_p++;
    respawnparm = *demo_p++;
    fastparm = *demo_p++;
    nomonsters = *demo_p++;
    consoleplayer = *demo_p++;
	
    for (i=0 ; i<MAXPLAYERS ; i++) 
	playeringame[i] = *demo_p++; 
    }
    if (playeringame[1]) 
    { 
	netgame = true; 
	netdemo = true; 
    }

    // don't spend a lot of time in loadlevel 
    precache = false;
    G_InitNew (skill, episode, map); 
    precache = true; 

    usergame = false; 
    demoplayback = true; 
} 

//
// G_TimeDemo 
//
void G_TimeDemo (char* name) 
{ 	 
    nodrawers = M_CheckParm ("-nodraw"); 
    noblit = M_CheckParm ("-noblit"); 
    timingdemo = true; 
    singletics = true; 

    defdemoname = name; 
    gameaction = ga_playdemo; 
} 
 
 
/* 
=================== 
= 
= G_CheckDemoStatus 
= 
= Called after a death or level completion to allow demos to be cleaned up 
= Returns true if a new demo loop action will take place 
=================== 
*/ 
 
boolean G_CheckDemoStatus (void) 
{ 
    int             endtime; 
	 
    if (timingdemo) 
    { 
	endtime = I_GetTime (); 
	I_Error ("timed %i gametics in %i realtics",gametic 
		 , endtime-starttime); 
    } 
	 
    if (demoplayback) 
    { 
	if (singledemo) 
	    I_Quit (); 
			 
	Z_ChangeTag (demobuffer, PU_CACHE); 
	demoplayback = false; 
	// RDOOM: a demo had its own rules (and Boom's seed): the game's again
	boom_demo = 0;
	P_UseGameRules (gamemode == commercial ? 0 : gameepisode);
	rngseed = 1993;
	netdemo = false;
	netgame = false;
	deathmatch = false;
	playeringame[1] = playeringame[2] = playeringame[3] = 0;
	respawnparm = false;
	fastparm = false;
	nomonsters = false;
	consoleplayer = 0;
	D_AdvanceDemo (); 
	return true; 
    } 
 
    if (demorecording) 
    { 
	*demo_p++ = DEMOMARKER; 
	M_WriteFile (demoname, demobuffer, demo_p - demobuffer); 
	Z_Free (demobuffer); 
	demorecording = false; 
	I_Error ("Demo %s recorded",demoname); 
    } 
	 
    return false; 
} 
 
 
 

//
// d_lan.h - RDOOM: network games (v2.0.0). See d_lan.c.
//
#ifndef __D_LAN__
#define __D_LAN__

#include "doomtype.h"
#include "d_ticcmd.h"

extern const char* const lan_names[];	// "GREEN"...
extern boolean	lan_game;	// a network game (always netgame too)

// From D_CheckNetGame: -lanhost / -lanjoin on the command line? Waits for
// every player, settles the game's settings, sets consoleplayer and
// playeringame. False: no network game asked for.
boolean LAN_Start (void);

// The game's clock (microseconds): this machine's own, on a client moved
// to run in step with the host's.
long long LAN_TimeUS (void);

// NetUpdate: this player's ticcmd for <tic> is built (it fell due at
// <due>, this machine's microseconds)...
void LAN_MadeTic (int tic, const ticcmd_t* cmd, long long due);
// ... send what's new, take in what's arrived.
void LAN_Update (void);
int  LAN_Tics (void);		// complete tics here: 0..n-1 can be run

// Just before a tic is run: its ticcmds into netcmds, who's in the game
void LAN_BeginTic (int tic);

// Drawing between tics
void    LAN_NoteWait (int tic);	// <tic> is due and not here yet
fixed_t LAN_FracTic (int tic);	// how far past <tic> to draw

short LAN_Check (void);		// this machine's world in 16 bits, every tic
void  LAN_OutOfStep (int player, int tic);

void LAN_Leave (void);		// quitting: tell the others

// For the stats panel and messages: how long the game has waited for
// someone (ms, 0: it isn't), who (player number, -1 unknown), and the
// delay between a ticcmd being built and played
typedef struct
{
    int		waiting_ms, waiting_for;
    int		delay_us;
    int		resent;
    int		ping_us;	// there and back, the host's: its slowest player's (-1: not known yet)
} lan_status_t;
void LAN_Status (lan_status_t* s);

// Before the game: the screen while the others load (d_main.c). <who> to
// wait for, a bit each; true: the player has had enough
boolean D_LanWait (int who);

void LAN_TestInput (int tic, ticcmd_t* cmd);	// tests: RDOOM_RANDINPUT

#endif

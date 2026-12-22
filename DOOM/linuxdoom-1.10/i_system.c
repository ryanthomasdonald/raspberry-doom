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
//
//-----------------------------------------------------------------------------

static const char
rcsid[] = "$Id: m_bbox.c,v 1.1 1997/02/03 22:45:10 b1 Exp $";


#include <stdlib.h>
#ifdef __linux__
#include <sys/sysinfo.h>
#endif
#include <stdio.h>
#include <string.h>

#include <stdarg.h>
#include <sys/time.h>
#include <time.h>
#include <unistd.h>

#include "doomdef.h"
#include "m_misc.h"
#include "i_video.h"
#include "i_sound.h"

#include "d_net.h"
#include "g_game.h"

#ifdef __GNUG__
#pragma implementation "i_system.h"
#endif
#include "i_system.h"




int	mb_used = 64;	// RDOOM: was 6; 64-bit structures are larger, and Boom-era maps
			//  (Ancient Aliens MAP29) need 48MB; the zone touches RAM as used


void
I_Tactile
( int	on,
  int	off,
  int	total )
{
  // UNUSED.
  on = off = total = 0;
}

ticcmd_t	emptycmd;
ticcmd_t*	I_BaseTiccmd(void)
{
    return &emptycmd;
}


int  I_GetHeapSize (void)
{
    return mb_used*1024*1024;
}

byte* I_ZoneBase (int*	size)
{
    // RDOOM (v1.9.0): the zone as large as today's largest maps need
    // (Eviternity II's MAP33 alone: a 50 MB sight table): a third of the
    // RAM, 64 to 512 MB (the Pi 4's 1 GB: about 330 MB). The zone touches
    // RAM only as it's used. Elsewhere (rdoom-sight on a Mac or Windows):
    // 256 MB.
#ifdef __linux__
    struct sysinfo	si;

    if (sysinfo (&si) == 0)
    {
	unsigned long long	mb = (unsigned long long)si.totalram * si.mem_unit
				     / (3ull << 20);
	mb_used = mb < 64 ? 64 : mb > 512 ? 512 : (int)mb;
    }
#else
    mb_used = 256;
#endif
    *size = mb_used*1024*1024;
    return (byte *) malloc (*size);
}



//
// I_GetTime
// returns time in 1/70th second tics
//
// RDOOM: monotonic microsecond clock (gettimeofday can jump when the
// system time is set, e.g. by NTP), shared with I_GetFracTic.
static long long I_GetTimeUS (void)
{
    struct timespec	ts;
    static long long	base = -1;
    long long		now;

    clock_gettime (CLOCK_MONOTONIC, &ts);
    now = (long long)ts.tv_sec * 1000000 + ts.tv_nsec / 1000;
    if (base < 0)
	base = now;
    return now - base;
}

long long I_GetTimeUSPublic (void)	// RDOOM: test hooks
{
    return I_GetTimeUS ();
}

int  I_GetTime (void)
{
    return (int)(I_GetTimeUS () * TICRATE / 1000000);
}

//
// RDOOM: how far we are into the current tic, 0..FRACUNIT-1.
// Used to draw frames in between tics.
//
fixed_t I_GetFracTic (void)
{
    long long	t = I_GetTimeUS () * TICRATE;	// in 1/1000000 tics

    return (fixed_t)((t % 1000000) * FRACUNIT / 1000000);
}



//
// I_Init
//
void I_Init (void)
{
    I_InitSound();
    //  I_InitGraphics();
}

#ifdef __EMSCRIPTEN__
#include <emscripten.h>

extern int	rdoom_web_running;	// platform/video_web.c

//
// RDOOM: a browser has no process to end: no more frames, the page told
// (Module.rdoomQuit(), or Module.rdoomError(message)), and the C stack
// unwound without running any more of the game. Doesn't return.
//
static void WebLeave (const char* message)
{
    rdoom_web_running = 0;
    emscripten_cancel_main_loop ();
    EM_ASM ({
	if ($0) {
	    if (Module['rdoomError']) Module['rdoomError'](UTF8ToString($0));
	} else if (Module['rdoomQuit'])
	    Module['rdoomQuit']();
    }, message);
    emscripten_exit_with_live_runtime ();
}

static void QuitNow (void* arg)
{
    if (rdoom_web_running)	// (not closed by the page meanwhile)
	I_Quit ();
}

//
// I_QuitAfter
// RDOOM: quit in <count> 70ths of a second, the picture still and the quit
// sound playing. Sleeping (I_WaitVBL) would stop the page, and the sound
// with it: the page's own timer feeds the audio.
//
void I_QuitAfter (int count)
{
    emscripten_pause_main_loop ();
    emscripten_async_call (QuitNow, NULL, count * 1000 / 70);
}
#endif

//
// I_Quit
//
void I_Quit (void)
{
    D_QuitNetGame ();
    I_ShutdownSound();
    I_ShutdownMusic();
    M_SaveDefaults ();
    I_ShutdownGraphics();
#ifdef __EMSCRIPTEN__
    WebLeave (NULL);
#endif
    exit(0);
}

void I_Sleep (void)
{
    usleep (1000);
}

void I_WaitVBL(int count)
{
#ifdef SGI
    sginap(1);                                           
#else
#ifdef SUN
    sleep(0);
#else
    usleep (count * (1000000/70) );                                
#endif
#endif
}

void I_BeginRead(void)
{
}

void I_EndRead(void)
{
}

byte*	I_AllocLow(int length)
{
    byte*	mem;
        
    mem = (byte *)malloc (length);
    memset (mem,0,length);
    return mem;
}


//
// I_Error
//
extern boolean demorecording;

void I_Error (char *error, ...)
{
    va_list	argptr;

    // Message first.
    va_start (argptr,error);
    fprintf (stderr, "Error: ");
    vfprintf (stderr,error,argptr);
    fprintf (stderr, "\n");
    va_end (argptr);

    fflush( stderr );

    // Shutdown. Here might be other errors.
    if (demorecording)
	G_CheckDemoStatus();

    D_QuitNetGame ();
    I_ShutdownGraphics();
#ifdef __EMSCRIPTEN__
    {
	static char	message[512];

	va_start (argptr,error);
	vsnprintf (message, sizeof(message), error, argptr);
	va_end (argptr);
	I_ShutdownSound ();
	WebLeave (message);
    }
#endif
    
    exit(-1);
}

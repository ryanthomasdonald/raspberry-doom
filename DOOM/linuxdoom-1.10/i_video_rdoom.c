// Emacs style mode select   -*- C++ -*-
//-----------------------------------------------------------------------------
//
// DESCRIPTION:
//	RDOOM: video and input for Raspberry DOOM.
//
//	Replaces the X11 i_video.c. DOOM still renders into its 320x200
//	8-bit screens[0]; here that buffer is handed to the platform layer
//	(src/platform), which integer-scales and rotates it straight into a
//	DRM/KMS scanout buffer. Keyboard and mouse come from evdev.
//
//-----------------------------------------------------------------------------

#include <signal.h>
#include <stdlib.h>
#include <string.h>

#include "doomstat.h"
#include "i_system.h"
#include "i_video.h"
#include "v_video.h"
#include "d_main.h"
#include "r_interp.h"
#include "doomdef.h"

#include "input.h"	// src/platform
#include "video.h"
#include "stats.h"	// src/platform

static boolean	graphics_up;
static int	mouse_buttons;		// DOOM bitmask: 1 left, 2 right, 4 middle
static boolean	novert;			// ignore vertical mouse motion
static int	mouse_shift = 1;	// x2 (linuxdoom: <<2, which with only the last
					// motion report per tic counting felt right)
static volatile sig_atomic_t quit_requested;

static void on_signal (int sig)
{
    (void)sig;
    quit_requested = 1;
}

// Linux evdev code -> DOOM code; see i_keymap_rdoom.c (kept separate
// because Linux and DOOM both define KEY_ENTER, KEY_TAB, KEY_F1, ...).
int RDOOM_TranslateKey (int code);
int RDOOM_MouseButtonBit (int code);

void I_InitGraphics (void)
{
    rv_config	cfg;
    rv_info	info;
    char*	e;

    if (graphics_up)
	return;

    rv_default_config (&cfg, SCREENWIDTH, SCREENHEIGHT);
    // RDOOM: "buffered" scaling (v1.8.0, Options > Video, hi-res only):
    // each frame is scaled on a presenter thread while the next is drawn
    // (a frame costs the longer of drawing and scaling, not their sum; one
    // frame more of latency)
    e = getenv ("RDOOM_BUFFERED");
    cfg.buffered = hires && e && *e && atoi (e) != 0;
    if (rv_init (&cfg) < 0)
	I_Error ("I_InitGraphics: could not open a display");
    graphics_up = true;

    rv_get_info (&info);
    if (info.filtered)
	printf ("I_InitGraphics: %s %dx%d@%dHz, rotation %d, scale %.2fx%.2f "
		"(area-filtered) -> %dx%d\n", info.connector, info.phys_w,
		info.phys_h, info.refresh_hz, info.rotation,
		(double)info.img_w / SCREENWIDTH, (double)info.img_h / SCREENHEIGHT,
		info.img_w, info.img_h);
    else
	printf ("I_InitGraphics: %s %dx%d@%dHz, rotation %d, scale %dx%d "
		"-> %dx%d\n", info.connector, info.phys_w, info.phys_h,
		info.refresh_hz, info.rotation, info.scale_x, info.scale_y,
		info.img_w, info.img_h);

    ri_init ();
    // RDOOM: stats, judged against the frame rate aimed for (classic
    // mode draws at DOOM's 35 Hz whatever the display's refresh)
    rst_start (rst_level_from_env (), uncapped ? info.refresh_hz : TICRATE);

    // Mouse only turns, never walks forward/back ("novert"). On by default;
    // RDOOM_NOVERT=0 restores the original behaviour.
    e = getenv ("RDOOM_NOVERT");
    novert = !(e && *e && atoi (e) == 0);
    if ((e = getenv ("RDOOM_MOUSE_SHIFT")) && *e)
	mouse_shift = atoi (e);

    signal (SIGINT, on_signal);
    signal (SIGTERM, on_signal);
}

void I_ShutdownGraphics (void)
{
    if (!graphics_up)
	return;
    graphics_up = false;
    rst_stop ();
    ri_shutdown ();
    rv_set_overlay (NULL, 0, 0);
    rv_shutdown ();
}

void I_SetPalette (byte* palette)
{
    byte	rgb[768];
    int		i;

    for (i = 0; i < 768; i++)
	rgb[i] = gammatable[usegamma][palette[i]];
    rv_set_palette (rgb);
}

//
// Called by D_DoomLoop before processing each tic in a frame.
//
void I_StartFrame (void)
{
    // RDOOM: wait for the previous frame to reach the screen *before*
    // building and drawing this one, so what we draw is as fresh as
    // possible when it is shown (one refresh of latency instead of two).
    rv_wait_ready ();
}

static void PostMouse (int dx, int dy)
{
    event_t	ev;

    ev.type = ev_mouse;
    ev.data1 = mouse_buttons;
    ev.data2 = dx << mouse_shift;
    ev.data3 = novert ? 0 : (-dy) << mouse_shift;	// evdev +y is down
    D_PostEvent (&ev);
}

//
// Called by D_DoomLoop before each tic: turn pending input into events.
//
void I_StartTic (void)
{
    ri_event	in;
    event_t	ev;
    int		bit;

    if (quit_requested)
	I_Quit ();

    while (ri_poll (&in))
    {
	switch (in.type)
	{
	  case RI_KEY_DOWN:
	  case RI_KEY_REPEAT:
	  case RI_KEY_UP:
	    ev.data1 = RDOOM_TranslateKey (in.code);
	    if (!ev.data1)
		break;
	    ev.type = in.type == RI_KEY_UP ? ev_keyup : ev_keydown;
	    ev.data2 = ev.data3 = 0;
	    D_PostEvent (&ev);
	    break;

	  case RI_MOUSE_BUTTON:
	    bit = RDOOM_MouseButtonBit (in.code);
	    if (!bit)
		break;
	    if (in.value)
		mouse_buttons |= bit;
	    else
		mouse_buttons &= ~bit;
	    PostMouse (0, 0);
	    break;

	  case RI_MOUSE_MOTION:
	    PostMouse (in.dx, in.dy);
	    break;

	  default:
	    break;
	}
    }
}

void I_UpdateNoBlit (void)
{
}

void I_FinishUpdate (void)
{
    // RDOOM: the verbose stats panel goes over the image's top-right
    // corner (blended in by the scaler, in square screen pixels)
    if (rst_level () == RST_VERBOSE)
    {
	int		w, h;
	const uint32_t*	panel = rst_panel (&w, &h);
	rv_set_overlay (panel, w, h);
    }
    rv_present (screens[0]);
    rst_frame ();
}

void I_ReadScreen (byte* scr)
{
    memcpy (scr, screens[0], SCREENWIDTH * SCREENHEIGHT);
}

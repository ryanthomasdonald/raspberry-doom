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
#include "d_net.h"
#include "d_lan.h"
#include "r_interp.h"
#include "doomdef.h"

#include "input.h"	// src/platform
#include "motion.h"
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

// RDOOM: a scale factor as it reads best: "5", "2.5", "1.33"
static void ScaleText (char* out, size_t n, int img, int src)
{
    if (img % src == 0)
	snprintf (out, n, "%d", img / src);
    else
    {
	int h = (int)((img * 100LL + src / 2) / src);	// hundredths
	if (h % 10 == 0)
	    snprintf (out, n, "%d.%d", h / 100, h / 10 % 10);
	else
	    snprintf (out, n, "%d.%02d", h / 100, h % 100);
    }
}

// RDOOM: the stats panel's video lines (and the log's): the display, its
// mode, and how the game is put on it, for telling what a screen does
// from a photo of the verbose panel
static void I_VideoLines (const rv_info* info)
{
    static boolean	logged;		// (the log needs them once)
    rst_line	l[RST_MAX_VIDEO];
    rv_timing	t;
    char	sx[16], sy[16];
    int		n = 0, i;
    const unsigned	white = 0xffffff, grey = 0xaaaaaa, yellow = 0xffd23c;

#define LINE(lab, col, ...) \
    (l[n].label = lab, l[n].colour = col, \
     snprintf (l[n].value, sizeof(l[n].value), __VA_ARGS__), n++)
    rv_get_timing (&t);
    LINE ("MONITOR", info->monitor[0] ? white : grey, "%s",
	  info->monitor[0] ? info->monitor : "UNKNOWN");
    if (ri_mouse_hz ())
	LINE ("MOUSE", white, "%d HZ", ri_mouse_hz ());
    LINE ("OUTPUT", white, "%s", info->connector);
    // (yellow: not the display's own preferred mode, e.g. a 4K screen
    // driven at 1080p, or RDOOM_MODE)
    LINE ("MODE", info->preferred ? white : yellow, "%dX%d %d.%02dHZ",
	  info->phys_w, info->phys_h, info->refresh_mhz / 1000,
	  info->refresh_mhz % 1000 / 10);
    LINE ("NATIVE", info->preferred ? white : yellow, "%s, %d MODE%s",
	  info->preferred ? "YES" : "NO", info->modes, info->modes == 1 ? "" : "S");
    if (info->clock_khz)
	LINE ("CLOCK", white, "%d.%02d MHZ", info->clock_khz / 1000,
	      info->clock_khz % 1000 / 10);
    if (info->rotation)
	LINE ("ROTATE", white, "%d", info->rotation);
    LINE ("GAME", white, "%dX%d %s", SCREENWIDTH, SCREENHEIGHT,
	  hires ? "HIGH" : "NORMAL");
    LINE ("RATE", white, "%s %d", uncapped ? "SMOOTH" : "CLASSIC",
	  uncapped ? info->refresh_hz : TICRATE);
    // 4:3 when the image has DOOM's 4:3 shape (tall pixels), else square
    LINE ("FIT", white, "%s",
	  info->img_w * 3 == info->img_h * 4 ? "4:3" : "SQUARE PIXELS");
    ScaleText (sx, sizeof(sx), info->img_w, SCREENWIDTH);
    ScaleText (sy, sizeof(sy), info->img_h, SCREENHEIGHT);
    LINE ("SCALE", white, "%.7sX%.7s %s", sx, sy,
	  info->filtered ? "BLENDED" : "INTEGER");
    LINE ("IMAGE", white, "%dX%d AT %d,%d", info->img_w, info->img_h,
	  info->off_x, info->off_y);
    LINE ("PRESENT", white, "%s, %s",
	  info->hardware ? "HARDWARE" : t.buffered ? "BUFFERED" : "DIRECT",
	  info->vsync ? "VSYNC" : "NO VSYNC");
#undef LINE
    rst_set_video (l, n);
    if (logged)
	return;
    logged = true;
    printf ("video:");
    for (i = 0; i < n; i++)
    {
	const char* c;
	printf (" %s=", l[i].label);
	for (c = l[i].value; *c; c++)
	    putchar (*c == ' ' ? '_' : *c);
    }
    printf ("\n");
}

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
    I_VideoLines (&info);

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
    // (In a network game the wait keeps the packets and ticcmds going, as
    // drawing does: NetUpdate, R_RenderPlayerView.)
    rv_set_idle (lan_game && uncapped ? NetUpdate : NULL);
    rv_wait_ready ();
}

static void PostMouse (int dx, int dy)	// (times the mouse speed already)
{
    event_t	ev;

    ev.type = ev_mouse;
    ev.data1 = mouse_buttons;
    ev.data2 = dx;
    ev.data3 = novert ? 0 : -dy;		// evdev +y is down
    D_PostEvent (&ev);
}

//
// Called by D_DoomLoop before each tic: turn pending input into events.
//
// RDOOM: test hook (RDOOM_FAKEINPUT=forward,side,mouse): hold the move
// keys (forward 1/-1, side 1/-1 for right/left) and move the mouse at a
// steady `mouse` counts per second, fed in as real time passes (as a
// real mouse does), for measuring smoothness (RDOOM_VIEWLOG).
// With RDOOM_FAKEINPUT=forward,side,mouse,ms, as a mouse that reports
// every so many milliseconds: through motion.c, or as the reports come
// in with RDOOM_MOUSE_SMOOTH=0
extern int key_up, key_down, key_strafeleft, key_straferight;	// g_game.c

//
// Tests: RDOOM_TYPE=<tic>,<keys>: from that tic on, a key every other tic
// (\r Enter, \x1b Escape, as they come)
//
static void FakeTyping (void)
{
    static const char*	keys;
    static int		from = -1, last = -2;
    const char*		e;
    event_t		ev;
    int			i;

    if (from < 0)
    {
	from = 0;
	if ((e = getenv ("RDOOM_TYPE")) && (keys = strchr (e, ',')))
	{
	    from = atoi (e);
	    keys++;
	}
    }
    if (!keys || !*keys || gametic < from || gametic < last + 2)
	return;
    last = gametic;
    ev.data1 = (byte)*keys++;
    ev.data2 = ev.data3 = 0;
    for (i = 0; i < 2; i++)
    {
	ev.type = i ? ev_keyup : ev_keydown;
	D_PostEvent (&ev);
    }
}

static void FakeInput (void)
{
    static int		state = -1, fwd, side;
    static double	rate, every;
    static long long	t0, sent, reports, reported;
    static motion	m;
    const char*		e;
    event_t		ev;

    if (state < 0)
    {
	state = 0;
	if (!(e = getenv ("RDOOM_FAKEINPUT")) || sscanf (e, "%d,%d,%lf,%lf", &fwd, &side, &rate, &every) < 3)
	    return;
	state = 1;
    }
    if (state == 0 || gamestate != GS_LEVEL || !gametic)
	return;
    if (state == 1)
    {
	state = 2;
	ev.data2 = ev.data3 = 0;
	ev.type = ev_keydown;
	if (fwd)
	{
	    ev.data1 = fwd > 0 ? key_up : key_down;
	    D_PostEvent (&ev);
	}
	if (side)
	{
	    ev.data1 = side > 0 ? key_straferight : key_strafeleft;
	    D_PostEvent (&ev);
	}
	t0 = I_GetTimeUSPublic ();
	sent = 0;
	// (no clipping: walls and things don't get in the way of the test)
	if (players[consoleplayer].mo)
	{
	    players[consoleplayer].cheats |= CF_NOCLIP;
	    players[consoleplayer].mo->flags |= MF_NOCLIP;
	}
	return;
    }
    {
	long long	now = I_GetTimeUSPublic () - t0;
	long long	want = (long long)(rate * now / 1e6);
	int		dx = (int)(want - sent);

	if (every > 0)
	{
	    static double	shared;
	    float		x, y;

	    while ((reports + 1) * every * 1000 <= now)
	    {
		reports++;
		want = (long long)(rate * reports * every / 1000);
		motion_report (&m, reports * every / 1000, (int)(want - reported), 0);
		reported = want;
	    }
	    motion_take (&m, now / 1e6, &x, &y);
	    shared += x;
	    e = getenv ("RDOOM_MOUSE_SMOOTH");
	    want = !e || !*e || atoi (e) ? (long long)shared : reported;
	    dx = (int)(want - sent);
	}

	if (dx)
	{
	    sent += dx;
	    ev.type = ev_mouse;
	    ev.data1 = 0;
	    ev.data2 = dx;
	    ev.data3 = 0;
	    D_PostEvent (&ev);
	}
    }
}

void I_StartTic (void)
{
    static float	left_x, left_y;	// less than one: for the next time
    ri_event	in;
    event_t	ev;
    int		bit, dx, dy;
    float	x, y;

    if (quit_requested)
	I_Quit ();
    FakeInput ();
    FakeTyping ();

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

	  default:
	    break;
	}
    }

    // The mouse, in even shares of time (motion.h), and as one event: a
    // mouse can report a thousand times a second, and there is room for
    // 64 events (keys too)
    ri_motion (&x, &y);
    left_x += x * (1 << mouse_shift);
    left_y += y * (1 << mouse_shift);
    dx = (int)left_x;
    dy = (int)left_y;
    left_x -= dx;
    left_y -= dy;
    if (dx || dy)
	PostMouse (dx, dy);
}

void I_UpdateNoBlit (void)
{
}

void I_FinishUpdate (void)
{
    static int	mouse_hz, frames;	// as the panel says
    int		hz = ri_mouse_hz ();

    // (measured, and never quite the same)
    if (++frames % 32 == 0 && abs (hz - mouse_hz) * 5 > mouse_hz)
    {
	rv_info	info;

	mouse_hz = hz;
	rv_get_info (&info);
	I_VideoLines (&info);
    }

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

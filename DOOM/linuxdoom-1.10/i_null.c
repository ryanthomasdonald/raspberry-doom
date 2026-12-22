// RDOOM: no display, no sound: "make VIDEO=none".
//
// The build that only builds sight tables (rdoom -buildreject, d_main.c),
// for rdoom-sight (tools/rdoom-sight): the same map loading and REJECT
// builder as on the Pi, on any computer, without libdrm, ALSA or
// FluidSynth. Building tables exits before graphics or sound start;
// anything else stops with a message.

#include <string.h>

#include "doomdef.h"
#include "i_system.h"
#include "i_video.h"
#include "i_sound.h"
#include "stats.h"

static void NoGame (void)
{
    I_Error ("This DOOM only builds sight tables (-buildreject MAP01 ...)");
}

// video
void I_InitGraphics (void)		{ NoGame (); }
void I_ShutdownGraphics (void)		{}
void I_SetPalette (byte* palette)	{}
void I_UpdateNoBlit (void)		{}
void I_FinishUpdate (void)		{}
void I_ReadScreen (byte* scr)		{}
void I_StartFrame (void)		{}
void I_StartTic (void)			{}

// sound and music
void I_InitSound (void)			{}
void I_UpdateSound (void)		{}
void I_SubmitSound (void)		{}
void I_ShutdownSound (void)		{}
void I_SetChannels (void)		{}
int  I_GetSfxLumpNum (sfxinfo_t* sfx)	{ return -1; }
int  I_StartSound (int id, int vol, int sep, int pitch, int priority)
					{ return -1; }
void I_StopSound (int handle)		{}
int  I_SoundIsPlaying (int handle)	{ return 0; }
void I_UpdateSoundParams (int handle, int vol, int sep, int pitch) {}
void I_InitMusic (void)			{}
void I_ShutdownMusic (void)		{}
void I_SetMusicVolume (int volume)	{}
void I_PauseSong (int handle)		{}
void I_ResumeSong (int handle)		{}
int  I_RegisterSong (void* data, int length) { return 0; }
void I_PlaySong (int handle, int looping) {}
void I_StopSong (int handle)		{}
void I_UnRegisterSong (int handle)	{}

// the stats panel
int    rst_level (void)			{ return 0; }
void   rst_loading (void)		{}
void   rst_add_logic (double s)		{}
void   rst_add_display (double s)	{}
void   rst_set_net (int us, int n)	{}
int    rst_simple_lines (const char** lines) { return 0; }

double rst_now (void)
{
    return I_GetTime () / (double)TICRATE;
}

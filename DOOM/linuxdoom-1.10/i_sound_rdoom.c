// Emacs style mode select   -*- C++ -*-
//-----------------------------------------------------------------------------
//
// DESCRIPTION:
//	RDOOM: silent sound/music backend.
//
//	Replaces i_sound.c (OSS /dev/dsp + external sndserver) until the
//	audio phase, when in-process mixing to the chosen audio HAT will
//	live here. i_sound.c is kept in the tree as a reference for its
//	mixer but is no longer compiled.
//
//-----------------------------------------------------------------------------

#include <stdio.h>

#include "z_zone.h"
#include "i_system.h"
#include "i_sound.h"
#include "w_wad.h"
#include "doomdef.h"
#include "sounds.h"

//
// Pre-cache every sound effect lump, as the original i_sound.c did:
// s_sound.c expects sfx->data to be filled in. Sounds missing from the
// IWAD (e.g. registered-only ones in the shareware WAD) fall back to the
// pistol, again like the original.
//
void I_InitSound (void)
{
    int		i;
    int		lump;
    char	name[9];

    for (i = 1; i < NUMSFX; i++)
    {
	if (S_sfx[i].link)
	    continue;
	snprintf (name, sizeof(name), "ds%s", S_sfx[i].name);
	lump = W_CheckNumForName (name);
	if (lump < 0)
	    lump = W_GetNumForName ("dspistol");
	S_sfx[i].lumpnum = lump;
	S_sfx[i].data = W_CacheLumpNum (lump, PU_STATIC);
    }
    for (i = 1; i < NUMSFX; i++)
	if (S_sfx[i].link)
	    S_sfx[i].data = S_sfx[i].link->data;

    fprintf (stderr, "I_InitSound: no audio output yet (silent)\n");
}

void I_UpdateSound (void) {}
void I_SubmitSound (void) {}
void I_ShutdownSound (void) {}
void I_SetChannels (void) {}

int I_GetSfxLumpNum (sfxinfo_t* sfx)
{
    char namebuf[9];
    snprintf (namebuf, sizeof(namebuf), "ds%s", sfx->name);
    return W_CheckNumForName (namebuf);
}

int I_StartSound (int id, int vol, int sep, int pitch, int priority)
{
    (void)vol; (void)sep; (void)pitch; (void)priority;
    return id;
}

void I_StopSound (int handle) { (void)handle; }
int  I_SoundIsPlaying (int handle) { (void)handle; return 0; }
void I_UpdateSoundParams (int handle, int vol, int sep, int pitch)
{
    (void)handle; (void)vol; (void)sep; (void)pitch;
}

void I_InitMusic (void) {}
void I_ShutdownMusic (void) {}
void I_SetMusicVolume (int volume) { (void)volume; }
void I_PauseSong (int handle) { (void)handle; }
void I_ResumeSong (int handle) { (void)handle; }
int  I_RegisterSong (void* data) { (void)data; return 1; }
void I_PlaySong (int handle, int looping) { (void)handle; (void)looping; }
void I_StopSong (int handle) { (void)handle; }
void I_UnRegisterSong (int handle) { (void)handle; }

// Emacs style mode select   -*- C++ -*-
//-----------------------------------------------------------------------------
//
// DESCRIPTION:
//	RDOOM: sound effects through the platform mixer (src/platform/audio.h).
//
//	Replaces i_sound.c (OSS /dev/dsp + external sndserver). The game-side
//	logic (channels, priorities, distance and stereo) is unchanged in
//	s_sound.c; this file turns its I_StartSound() calls into mixer voices.
//	The mixer runs on its own thread (on the device: ALSA via alsa-lib,
//	the Pi 4's 3.5 mm jack by default), so I_UpdateSound/I_SubmitSound
//	have nothing to do. Music (MUS lumps) plays through FluidSynth and a
//	General MIDI soundfont, mixed into the same stream (music.h).
//
//	i_sound.c is kept in the tree for reference but is not compiled.
//
//-----------------------------------------------------------------------------

#include <stdio.h>
#include <stdlib.h>

#include "z_zone.h"
#include "i_system.h"
#include "i_sound.h"
#include "w_wad.h"
#include "doomdef.h"
#include "sounds.h"
#include "doomstat.h"

#include "audio.h"	// src/platform
#include "music.h"

static boolean	audio_ok;
static boolean	music_ok;

// Decoded view of a sound lump.
typedef struct
{
    const byte*	samples;	// unsigned 8-bit mono
    int		length;
    int		rate;
} sfxdata_t;

static sfxdata_t*	sfxdata;	// RDOOM: num_sfx entries (patches add sounds)

//
// A DOOM sound lump (DMX format 3): u16 format = 3, u16 sample rate,
// u32 sample count, then the samples. The count includes 16 bytes of
// padding at each end, which DMX skipped; so do we.
//
static boolean DecodeSfx (int lump, sfxdata_t* out)
{
    const byte*	data = W_CacheLumpNum (lump, PU_STATIC);
    int		size = W_LumpLength (lump);
    int		rate, length;

    if (size < 8 || data[0] != 3 || data[1] != 0)
	return false;
    rate = data[2] | (data[3] << 8);
    length = data[4] | (data[5] << 8) | (data[6] << 16) | (data[7] << 24);
    if (length > size - 8)
	length = size - 8;
    out->samples = data + 8;
    if (length > 32)
    {
	out->samples += 16;
	length -= 32;
    }
    out->length = length;
    out->rate = rate ? rate : 11025;
    return length > 0;
}

//
// Pre-cache every sound effect, as the original i_sound.c did (s_sound.c
// expects sfx->data to be set). Sounds missing from the IWAD (e.g. the
// registered-only ones in the shareware WAD) fall back to the pistol,
// again like the original. Then open the audio output.
//
void I_InitSound (void)
{
    int		i;
    int		lump;
    char	name[9];

    sfxdata = calloc (num_sfx, sizeof(*sfxdata));
    if (!sfxdata)
	I_Error ("I_InitSound: out of memory");
    for (i = 1; i < num_sfx; i++)
    {
	if (S_sfx[i].link)
	    continue;
	// RDOOM: a sound past the game's own (MBF's dog, a patch's new
	// one) without its lump is silent; the game's own fall back to
	// the pistol, as before
	if (!S_sfx[i].name)
	    continue;
	snprintf (name, sizeof(name), "ds%s", S_sfx[i].name);
	lump = W_CheckNumForName (name);
	if (lump < 0 && i >= sfx_dgsit)
	    continue;
	if (lump < 0)
	    lump = W_GetNumForName ("dspistol");
	S_sfx[i].lumpnum = lump;
	S_sfx[i].data = W_CacheLumpNum (lump, PU_STATIC);
	if (!DecodeSfx (lump, &sfxdata[i]))
	    fprintf (stderr, "I_InitSound: can't decode %s\n", name);
    }
    for (i = 1; i < num_sfx; i++)
	if (S_sfx[i].link)
	{
	    S_sfx[i].data = S_sfx[i].link->data;
	    sfxdata[i] = sfxdata[S_sfx[i].link - S_sfx];
	}

    audio_ok = ra_init () == 0;
    if (!audio_ok)
	fprintf (stderr, "I_InitSound: no audio output (silent)\n");
    else
	music_ok = rm_init () == 0;
}

void I_UpdateSound (void) {}	// mixing happens on the audio thread
void I_SubmitSound (void) {}
void I_SetChannels (void) {}

void I_ShutdownSound (void)
{
    if (music_ok)
	rm_shutdown ();
    music_ok = false;
    if (audio_ok)
	ra_shutdown ();
    audio_ok = false;
}

int I_GetSfxLumpNum (sfxinfo_t* sfx)
{
    char namebuf[9];
    if (!sfx->name)
	return -1;		// RDOOM: a patch's unnamed new sound
    snprintf (namebuf, sizeof(namebuf), "ds%s", sfx->name);
    return W_CheckNumForName (namebuf);
}

//
// Stereo: vol is 0..127, sep is 0 (hard left) .. 255 (hard right) with
// 128 centred. Same x^2 law as linuxdoom's i_sound.c.
//
static void StereoVolumes (int vol, int sep, int* left, int* right)
{
    sep += 1;				// 1..256
    *left = vol - ((vol * sep * sep) >> 16);
    sep -= 257;				// -256..-1
    *right = vol - ((vol * sep * sep) >> 16);
}

int I_StartSound (int id, int vol, int sep, int pitch, int priority)
{
    int		left, right;
    sfxdata_t*	s;

    (void)pitch;	// v1.9 played every sound at its normal pitch
    (void)priority;	// channel priorities are handled in s_sound.c
    if (!audio_ok || id <= 0 || id >= num_sfx || !sfxdata)
	return 0;
    s = &sfxdata[id];
    if (!s->samples)
	return 0;
    StereoVolumes (vol, sep, &left, &right);

    // The grinding of moving floors and ceilings (stairs, lifts, crushers)
    // plays one at a time, as in id's own Linux sound code (i_sound.c):
    // every moving sector starts it on the same tic, so a staircase of N
    // steps played N copies at once, starting loud and fading step by
    // step as they finished. The loudest of each tic's starts plays.
    if (id == sfx_stnmov)
    {
	static int	handle, tic = -1, level;

	if (handle && ra_playing (handle))
	{
	    if (tic == gametic && left + right <= level)
		return 0;	// a louder one already started this tic
	    ra_stop (handle);
	}
	handle = ra_play (s->samples, s->length, s->rate, left, right);
	tic = gametic;
	level = left + right;
	return handle;
    }
    return ra_play (s->samples, s->length, s->rate, left, right);
}

void I_StopSound (int handle)
{
    if (audio_ok)
	ra_stop (handle);
}

int I_SoundIsPlaying (int handle)
{
    return audio_ok && ra_playing (handle);
}

void I_UpdateSoundParams (int handle, int vol, int sep, int pitch)
{
    int		left, right;

    (void)pitch;
    if (!audio_ok)
	return;
    StereoVolumes (vol, sep, &left, &right);
    ra_set_volume (handle, left, right);
}

//
// Music. s_sound.c plays one song at a time, so the handle is just 1.
// I_InitMusic has nothing to do: the synth starts with the audio output
// in I_InitSound (it is rendered by the mixer).
//
static const void*	song_data;
static int		song_len;

void I_InitMusic (void) {}
void I_ShutdownMusic (void) {}	// done in I_ShutdownSound

void I_SetMusicVolume (int volume)
{
    if (music_ok)
	rm_set_volume (volume);
}

void I_PauseSong (int handle)
{
    (void)handle;
    if (music_ok)
	rm_pause (1);
}

void I_ResumeSong (int handle)
{
    (void)handle;
    if (music_ok)
	rm_pause (0);
}

int I_RegisterSong (void* data, int length)
{
    song_data = data;
    song_len = length;
    return 1;
}

void I_PlaySong (int handle, int looping)
{
    (void)handle;
    if (music_ok && song_data)
	rm_play (song_data, song_len, looping);
}

void I_StopSong (int handle)
{
    (void)handle;
    if (music_ok)
	rm_stop ();
}

void I_UnRegisterSong (int handle)
{
    (void)handle;
    song_data = NULL;
    song_len = 0;
}

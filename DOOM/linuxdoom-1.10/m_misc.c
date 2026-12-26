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
//
// $Log:$
//
// DESCRIPTION:
//	Main loop menu stuff.
//	Default Config File.
//	PCX Screenshots.
//
//-----------------------------------------------------------------------------

static const char
rcsid[] = "$Id: m_misc.c,v 1.6 1997/02/03 22:45:10 b1 Exp $";

#include <sys/stat.h>
#include <sys/types.h>
#include <fcntl.h>
#include <stdlib.h>
#include <unistd.h>

#include <ctype.h>
#include <string.h>


#include "bootrw.h"	// RDOOM (src/platform)
#include "doomdef.h"

#include "z_zone.h"

#include "m_swap.h"
#include "m_argv.h"

#include "w_wad.h"

#include "i_system.h"
#include "i_video.h"
#include "v_video.h"

#include "hu_stuff.h"

// State.
#include "doomstat.h"

// Data.
#include "dstrings.h"

#include "m_misc.h"

//
// M_DrawText
// Returns the final X coordinate
// HU_Init must have been called to init the font
//
extern patch_t*		hu_font[HU_FONTSIZE];

int
M_DrawText
( int		x,
  int		y,
  boolean	direct,
  char*		string )
{
    int 	c;
    int		w;

    while (*string)
    {
	c = toupper(*string) - HU_FONTSTART;
	string++;
	if (c < 0 || c> HU_FONTSIZE)
	{
	    x += 4;
	    continue;
	}
		
	w = SHORT (hu_font[c]->width);
	if (x+w > ORIGWIDTH)
	    break;
	if (direct)
	    V_DrawPatchDirect(x, y, 0, hu_font[c]);
	else
	    V_DrawPatch(x, y, 0, hu_font[c]);
	x+=w;
    }

    return x;
}




#ifdef __EMSCRIPTEN__
#include <emscripten.h>
#endif

//
// M_WriteFile
//
#ifndef O_BINARY
#define O_BINARY 0
#endif

boolean
M_WriteFile
( char const*	name,
  void*		source,
  int		length )
{
    // RDOOM: written safely. Savegames live on the SD card's FAT
    // partition, and the power can be pulled at any moment: write a
    // temporary file, flush it to the card, then rename it over the old
    // one. A cut mid-write leaves the previous file whole (and at worst a
    // stray .tmp file), never a half-written save.
    char	tmp[1024];
    char	dir[1024];
    char*	slash;
    int		handle;
    int		count;
    int		ok;

    if (snprintf (tmp, sizeof(tmp), "%s.tmp", name) >= (int)sizeof(tmp))
	return false;

    // RDOOM: the card is read-only except while writing (bootrw.h)
    rb_writable (1);
    handle = open (tmp, O_WRONLY | O_CREAT | O_TRUNC | O_BINARY, 0666);
    if (handle == -1)
    {
	rb_writable (0);
	return false;
    }

    count = write (handle, source, length);
    ok = count == length && fsync (handle) == 0;
    if (close (handle) != 0)
	ok = 0;
    if (!ok || rename (tmp, name) != 0)
    {
	unlink (tmp);
	rb_writable (0);
	return false;
    }

    // and the directory entry too
    snprintf (dir, sizeof(dir), "%s", name);
    slash = strrchr (dir, '/');
    if (slash)
	*(slash == dir ? slash + 1 : slash) = 0;
    else
	strcpy (dir, ".");
#ifndef _WIN32	// (Windows can't open a folder to flush it)
    handle = open (dir, O_RDONLY);
    if (handle != -1)
    {
	fsync (handle);
	close (handle);
    }
#endif
    rb_writable (0);	// read-only again: flushed, and the card is clean
#ifdef __EMSCRIPTEN__
    // the page's file system goes with the page: keep the file in the
    // browser (web/rdoom-web.js)
    EM_ASM ({
	if (Module['rdoomStoreFile']) Module['rdoomStoreFile'](UTF8ToString($0));
    }, name);
#endif
    return true;
}


//
// M_ReadFile
//
int
M_ReadFile
( char const*	name,
  byte**	buffer )
{
    int	handle, count, length;
    struct stat	fileinfo;
    byte		*buf;
	
    handle = open (name, O_RDONLY | O_BINARY, 0666);
    if (handle == -1)
	I_Error ("Couldn't read file %s", name);
    if (fstat (handle,&fileinfo) == -1)
	I_Error ("Couldn't read file %s", name);
    length = fileinfo.st_size;
    buf = Z_Malloc (length, PU_STATIC, NULL);
    count = read (handle, buf, length);
    close (handle);
	
    if (count < length)
	I_Error ("Couldn't read file %s", name);
		
    *buffer = buf;
    return length;
}


//
// DEFAULTS
//
int		usemouse;
int		usejoystick;

extern int	key_right;
extern int	key_left;
extern int	key_up;
extern int	key_down;

extern int	key_strafeleft;
extern int	key_straferight;

extern int	key_fire;
extern int	key_use;
extern int	key_strafe;
extern int	key_speed;

extern int	mousebfire;
extern int	mousebuse, mousebspeed;			// RDOOM
extern int	key_weapon[8];
extern int	key_map_toggle, key_map_zoomin, key_map_zoomout, key_map_maxzoom;
extern int	key_map_follow, key_map_grid, key_map_mark, key_map_clearmark;
extern int	key_map_up, key_map_down, key_map_left, key_map_right;
extern int	key_screen_smaller, key_screen_larger;
extern int	key_chat;
extern int	mousebstrafe;
extern int	mousebforward;

extern int	joybfire;
extern int	joybstrafe;
extern int	joybuse;
extern int	joybspeed;
extern int	alwaysrun;
extern int	uncapped;

extern int	viewwidth;
extern int	viewheight;

extern int	mouseSensitivity;
extern int	showMessages;

extern int	detailLevel;

extern int	screenblocks;

extern int	showMessages;

// machine-independent sound params
extern	int	numChannels;


// UNIX hack, to be removed.
#ifdef SNDSERV
extern char*	sndserver_filename;
extern int	mb_used;
#endif

#ifdef LINUX
char*		mousetype;
char*		mousedev;
#endif

extern char*	chat_macros[];



// RDOOM: the original stored string pointers in the int fields below,
// which cannot work with 64-bit pointers. String settings now have their
// own field: an entry is a string if defaultstring is non-NULL, in which
// case location really points at a char*.
typedef struct
{
    char*	name;
    void*	location;
    int		defaultvalue;
    char*	defaultstring;
} default_t;

#define DEFAULT_INT(n, loc, v)	{ n, loc, v, NULL }
#define DEFAULT_STR(n, loc, v)	{ n, loc, 0, v }

default_t	defaults[] =
{
    DEFAULT_INT("mouse_sensitivity", &mouseSensitivity, 7),	// RDOOM: was 5 (tuned with RDOOM_MOUSE_SHIFT=1)
    // RDOOM: both at the top (15; vanilla 8). The levels are set so that
    // full volume is clean, so the sliders can only turn things down.
    DEFAULT_INT("sfx_volume", &snd_SfxVolume, 15),
    DEFAULT_INT("music_volume", &snd_MusicVolume, 15),
    DEFAULT_INT("show_messages", &showMessages, 1),
    

#ifdef NORMALUNIX
    // RDOOM: modern FPS layout. W/S walk, A/D strafe, E uses; the mouse
    // (or the arrow keys) turns. Originally: arrows walk/turn, ',' and '.'
    // strafe, space uses. Everything can still be rebound in .doomrc.
    DEFAULT_INT("key_right", &key_right, KEY_RIGHTARROW),
    DEFAULT_INT("key_left", &key_left, KEY_LEFTARROW),
    DEFAULT_INT("key_up", &key_up, 'w'),
    DEFAULT_INT("key_down", &key_down, 's'),
    DEFAULT_INT("key_strafeleft", &key_strafeleft, 'a'),
    DEFAULT_INT("key_straferight", &key_straferight, 'd'),

    DEFAULT_INT("key_fire", &key_fire, KEY_RCTRL),
    DEFAULT_INT("key_use", &key_use, 'e'),
    DEFAULT_INT("key_strafe", &key_strafe, KEY_RALT),
    DEFAULT_INT("key_speed", &key_speed, KEY_RSHIFT),

    // RDOOM: the keys vanilla hard-wired, now settings too (the boot
    // menu's Controls page edits them all). Defaults as before.
    DEFAULT_INT("key_weapon1", &key_weapon[0], '1'),
    DEFAULT_INT("key_weapon2", &key_weapon[1], '2'),
    DEFAULT_INT("key_weapon3", &key_weapon[2], '3'),
    DEFAULT_INT("key_weapon4", &key_weapon[3], '4'),
    DEFAULT_INT("key_weapon5", &key_weapon[4], '5'),
    DEFAULT_INT("key_weapon6", &key_weapon[5], '6'),
    DEFAULT_INT("key_weapon7", &key_weapon[6], '7'),
    DEFAULT_INT("key_weapon8", &key_weapon[7], '8'),	// the chainsaw
    DEFAULT_INT("key_chat", &key_chat, 't'),
    DEFAULT_INT("key_map_toggle", &key_map_toggle, KEY_TAB),
    DEFAULT_INT("key_map_zoomin", &key_map_zoomin, '='),
    DEFAULT_INT("key_map_zoomout", &key_map_zoomout, '-'),
    DEFAULT_INT("key_map_maxzoom", &key_map_maxzoom, '0'),
    DEFAULT_INT("key_map_follow", &key_map_follow, 'f'),
    DEFAULT_INT("key_map_grid", &key_map_grid, 'g'),
    DEFAULT_INT("key_map_mark", &key_map_mark, 'm'),
    DEFAULT_INT("key_map_clearmark", &key_map_clearmark, 'c'),
    DEFAULT_INT("key_map_up", &key_map_up, KEY_UPARROW),
    DEFAULT_INT("key_map_down", &key_map_down, KEY_DOWNARROW),
    DEFAULT_INT("key_map_left", &key_map_left, KEY_LEFTARROW),
    DEFAULT_INT("key_map_right", &key_map_right, KEY_RIGHTARROW),
    DEFAULT_INT("key_screen_smaller", &key_screen_smaller, KEY_MINUS),
    DEFAULT_INT("key_screen_larger", &key_screen_larger, KEY_EQUALS),

// UNIX hack, to be removed. 
#ifdef SNDSERV
    DEFAULT_STR("sndserver", &sndserver_filename, "sndserver"),
    DEFAULT_INT("mb_used", &mb_used, 2),
#endif
    
#endif

#ifdef LINUX
    DEFAULT_STR("mousedev", &mousedev, "/dev/ttyS0"),
    DEFAULT_STR("mousetype", &mousetype, "microsoft"),
#endif

    DEFAULT_INT("use_mouse", &usemouse, 1),
    DEFAULT_INT("mouseb_fire", &mousebfire, 0),
    DEFAULT_INT("mouseb_strafe", &mousebstrafe, 1),
    DEFAULT_INT("mouseb_forward", &mousebforward, 2),
    DEFAULT_INT("mouseb_use", &mousebuse, -1),		// RDOOM: -1 = none
    DEFAULT_INT("mouseb_speed", &mousebspeed, -1),

    DEFAULT_INT("use_joystick", &usejoystick, 0),
    DEFAULT_INT("joyb_fire", &joybfire, 0),
    DEFAULT_INT("joyb_strafe", &joybstrafe, 1),
    DEFAULT_INT("joyb_use", &joybuse, 3),
    DEFAULT_INT("joyb_speed", &joybspeed, 2),
    DEFAULT_INT("always_run", &alwaysrun, 1),	// RDOOM
    DEFAULT_INT("uncapped", &uncapped, 1),	// RDOOM: interpolated framerate

    DEFAULT_INT("screenblocks", &screenblocks, 10),	// RDOOM: was 9 (bordered); 10 = full width above the status bar
    DEFAULT_INT("detaillevel", &detailLevel, 0),

    DEFAULT_INT("snd_channels", &numChannels, 8),	// RDOOM: 8 as in DOS DOOM (linuxdoom: 3)



    DEFAULT_INT("usegamma", &usegamma, 0),

    DEFAULT_STR("chatmacro0", &chat_macros[0], HUSTR_CHATMACRO0),
    DEFAULT_STR("chatmacro1", &chat_macros[1], HUSTR_CHATMACRO1),
    DEFAULT_STR("chatmacro2", &chat_macros[2], HUSTR_CHATMACRO2),
    DEFAULT_STR("chatmacro3", &chat_macros[3], HUSTR_CHATMACRO3),
    DEFAULT_STR("chatmacro4", &chat_macros[4], HUSTR_CHATMACRO4),
    DEFAULT_STR("chatmacro5", &chat_macros[5], HUSTR_CHATMACRO5),
    DEFAULT_STR("chatmacro6", &chat_macros[6], HUSTR_CHATMACRO6),
    DEFAULT_STR("chatmacro7", &chat_macros[7], HUSTR_CHATMACRO7),
    DEFAULT_STR("chatmacro8", &chat_macros[8], HUSTR_CHATMACRO8),
    DEFAULT_STR("chatmacro9", &chat_macros[9], HUSTR_CHATMACRO9)

};

int	numdefaults;

//
// RDOOM: does this key do anything in play (or, map, with the automap up)?
//
boolean M_KeyIsBound (int key, boolean map)
{
    int		i;

    for (i = 0; i < (int)(sizeof(defaults)/sizeof(defaults[0])); i++)
    {
	const char*	n = defaults[i].name;

	if (strncmp (n, "key_", 4) || *(int *)defaults[i].location != key)
	    continue;
	if (map || strncmp (n, "key_map_", 8) || !strcmp (n, "key_map_toggle"))
	    return true;
    }
    return false;
}
char*	defaultfile;


//
// M_SaveDefaults
//
void M_SaveDefaults (void)
{
    int		i;
    int		v;
    FILE*	f;
    char*	text = NULL;
    size_t	size = 0;
    byte*	old;
    int		oldlen;

    // RDOOM: built in memory and written with M_WriteFile (safe against
    // a power cut), and only when it changed (fewer SD card writes)
    // (v1.9.0: in a buffer of our own, not open_memstream: Windows has none)
    for (i=0 ; i<numdefaults ; i++)
    {
	char	line[512];
	int	n;

	if (!defaults[i].defaultstring)
	{
	    v = *(int *) defaults[i].location;
	    n = snprintf (line, sizeof(line), "%s\t\t%i\n",defaults[i].name,v);
	} else {
	    n = snprintf (line, sizeof(line), "%s\t\t\"%s\"\n",defaults[i].name,
			  * (char **) (defaults[i].location));
	}
	if (n < 0)
	    continue;
	if (n >= (int)sizeof(line))
	    n = sizeof(line) - 1;
	{
	    char* grown = realloc (text, size + n + 1);
	    if (!grown)
	    {
		free (text);
		return;
	    }
	    text = grown;
	}
	memcpy (text + size, line, n + 1);
	size += n;
    }
    if (!text)
	return;

    // the old file, read without M_ReadFile (which stops DOOM with
    // I_Error on a read problem: quitting must not fail over this)
    old = NULL;
    oldlen = -1;
    {
	int	fd = open (defaultfile, O_RDONLY | O_BINARY);
	if (fd != -1)
	{
	    old = malloc (size + 1);
	    if (old)
		oldlen = read (fd, old, size + 1);	// size+1: longer = changed
	    close (fd);
	}
    }
    if (oldlen != (int)size || memcmp (old, text, size) != 0)
	M_WriteFile (defaultfile, text, size);	// can't write: don't complain
    free (old);
    free (text);
}


//
// M_LoadDefaults
//
extern byte	scantokey[128];

void M_LoadDefaults (void)
{
    int		i;
    int		len;
    FILE*	f;
    char	def[80];
    char	strparm[100];
    char*	newstring;
    int		parm;
    boolean	isstring;
    
    // set everything to base values
    numdefaults = sizeof(defaults)/sizeof(defaults[0]);
    for (i=0 ; i<numdefaults ; i++)
    {
	if (defaults[i].defaultstring)
	    *(char **) defaults[i].location = defaults[i].defaultstring;
	else
	    *(int *) defaults[i].location = defaults[i].defaultvalue;
    }
    
    // check for a custom default file
    i = M_CheckParm ("-config");
    if (i && i<myargc-1)
    {
	defaultfile = myargv[i+1];
	printf ("	default file: %s\n",defaultfile);
    }
    else
	defaultfile = basedefault;
    
    // read the file in, overriding any set defaults
    f = fopen (defaultfile, "r");
    if (f)
    {
	while (!feof(f))
	{
	    isstring = false;
	    if (fscanf (f, "%79s %[^\n]\n", def, strparm) == 2)
	    {
		if (strparm[0] == '"')
		{
		    // get a string default
		    isstring = true;
		    len = strlen(strparm);
		    newstring = (char *) malloc(len);
		    strparm[len-1] = 0;
		    strcpy(newstring, strparm+1);
		}
		else if (strparm[0] == '0' && strparm[1] == 'x')
		    sscanf(strparm+2, "%x", &parm);
		else
		    sscanf(strparm, "%i", &parm);
		for (i=0 ; i<numdefaults ; i++)
		    if (!strcmp(def, defaults[i].name))
		    {
			if (!isstring && !defaults[i].defaultstring)
			    *(int *) defaults[i].location = parm;
			else if (isstring && defaults[i].defaultstring)
			    *(char **) defaults[i].location = newstring;
			break;
		    }
	    }
	}
		
	fclose (f);
    }

    // RDOOM: a mouse button out of range (hand-edited .doomrc) would be
    // read past mousebuttons[]: none instead
    {
	int* mb[] = { &mousebfire, &mousebstrafe, &mousebforward, &mousebuse, &mousebspeed };
	unsigned k;
	for (k = 0; k < sizeof(mb) / sizeof(mb[0]); k++)
	    if (*mb[k] < -1 || *mb[k] > 2)
		*mb[k] = -1;
    }

    // RDOOM: settings in /boot/rdoom.env (exported by rdoom-launch) take
    // precedence over .doomrc.
    {
	char* e = getenv ("RDOOM_ALWAYS_RUN");
	if (e && *e)
	    alwaysrun = atoi (e) != 0;
	e = getenv ("RDOOM_UNCAPPED");
	if (e && *e)
	    uncapped = atoi (e) != 0;
	// (the loop never waiting, as a browser drives it: for tests here)
	e = getenv ("RDOOM_NONBLOCKING");
	if (e && *e)
	{
	    extern boolean d_nonblocking;	// d_main.c
	    d_nonblocking = atoi (e) != 0;
	}
    }
}


//
// SCREEN SHOTS
//


typedef struct
{
    char		manufacturer;
    char		version;
    char		encoding;
    char		bits_per_pixel;

    unsigned short	xmin;
    unsigned short	ymin;
    unsigned short	xmax;
    unsigned short	ymax;
    
    unsigned short	hres;
    unsigned short	vres;

    unsigned char	palette[48];
    
    char		reserved;
    char		color_planes;
    unsigned short	bytes_per_line;
    unsigned short	palette_type;
    
    char		filler[58];
    unsigned char	data;		// unbounded
} pcx_t;


//
// WritePCXfile
//
void
WritePCXfile
( char*		filename,
  byte*		data,
  int		width,
  int		height,
  byte*		palette )
{
    int		i;
    int		length;
    pcx_t*	pcx;
    byte*	pack;
	
    pcx = Z_Malloc (width*height*2+1000, PU_STATIC, NULL);

    pcx->manufacturer = 0x0a;		// PCX id
    pcx->version = 5;			// 256 color
    pcx->encoding = 1;			// uncompressed
    pcx->bits_per_pixel = 8;		// 256 color
    pcx->xmin = 0;
    pcx->ymin = 0;
    pcx->xmax = SHORT(width-1);
    pcx->ymax = SHORT(height-1);
    pcx->hres = SHORT(width);
    pcx->vres = SHORT(height);
    memset (pcx->palette,0,sizeof(pcx->palette));
    pcx->color_planes = 1;		// chunky image
    pcx->bytes_per_line = SHORT(width);
    pcx->palette_type = SHORT(2);	// not a grey scale
    memset (pcx->filler,0,sizeof(pcx->filler));


    // pack the image
    pack = &pcx->data;
	
    for (i=0 ; i<width*height ; i++)
    {
	if ( (*data & 0xc0) != 0xc0)
	    *pack++ = *data++;
	else
	{
	    *pack++ = 0xc1;
	    *pack++ = *data++;
	}
    }
    
    // write the palette
    *pack++ = 0x0c;	// palette ID byte
    for (i=0 ; i<768 ; i++)
	*pack++ = *palette++;
    
    // write output file
    length = pack - (byte *)pcx;
    M_WriteFile (filename, pcx, length);

    Z_Free (pcx);
}


//
// M_ScreenShot
//
void M_ScreenShot (void)
{
    int		i;
    byte*	linear;
    char	lbmname[12];
    
    // munge planar buffer to linear
    linear = screens[2];
    I_ReadScreen (linear);
    
    // find a file name to save it to
    strcpy(lbmname,"DOOM00.pcx");
		
    for (i=0 ; i<=99 ; i++)
    {
	lbmname[4] = i/10 + '0';
	lbmname[5] = i%10 + '0';
	if (access(lbmname,0) == -1)
	    break;	// file doesn't exist
    }
    if (i==100)
	I_Error ("M_ScreenShot: Couldn't create a PCX");
    
    // save the pcx file
    WritePCXfile (lbmname, linear,
		  SCREENWIDTH, SCREENHEIGHT,
		  W_CacheLumpName ("PLAYPAL",PU_CACHE));
	
    players[consoleplayer].message = "screen shot";
}



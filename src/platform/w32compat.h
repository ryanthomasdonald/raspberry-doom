/*
 * w32compat.h - RDOOM: what Windows lacks of the POSIX calls DOOM, the
 * boot menu's game list and rdoom-sight use (v1.9.0: rdoom-sight for
 * Windows). Force-included in Windows builds only (tools/rdoom-sight's
 * Makefile, "make windows"), so the Pi's and the other computers' builds
 * never see it. No <windows.h> here: its "boolean" would clash with
 * DOOM's (w32compat.c has the Windows parts).
 */
#ifndef RDOOM_W32COMPAT_H
#define RDOOM_W32COMPAT_H
#ifdef _WIN32

#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <malloc.h>
#include <io.h>
#include <direct.h>
#include <fcntl.h>
#include <sys/stat.h>
#include <sys/types.h>

/* DOOM's own strupr and filelength (w_wad.c), not Windows' */
#define strupr		rdoom_strupr
#define filelength	rdoom_filelength

/* mkdir has no mode */
#define mkdir(path, mode)	_mkdir (path)
/* the flush to the disk */
#define fsync(fd)		_commit (fd)
/* rename over an existing file (Windows' rename won't) */
int	w32_rename (const char *from, const char *to);
#define rename(from, to)	w32_rename (from, to)
/* the full path */
#define realpath(path, out)	_fullpath ((out), (path), 4096)

char*	strcasestr (const char *haystack, const char *needle);
int	setenv (const char *name, const char *value, int overwrite);
int	unsetenv (const char *name);

/* the number of cores: sysconf (_SC_NPROCESSORS_ONLN) */
long	w32_cores (void);
#define _SC_NPROCESSORS_ONLN	84
#define sysconf(what)		w32_cores ()

void	w32_sleep_ms (unsigned ms);
#include <unistd.h>		/* (mingw-w64's has usleep, isatty...) */

#endif
#endif

// Emacs style mode select   -*- C++ -*-
//-----------------------------------------------------------------------------
//
// DESCRIPTION:
//	RDOOM: arrays that grow instead of DOOM's static limits.
//
//	The original engine kept many lists in fixed arrays (128 visplanes,
//	30 moving floors, 64 scrolling walls...). Maps made for modern
//	"limit-removing" ports go past them: some limits stop the game with
//	an I_Error ("no more visplanes"), others silently write past the end
//	of the array and corrupt memory. These lists now start at the old
//	size and double when full.
//
//-----------------------------------------------------------------------------

#ifndef __M_GROW__
#define __M_GROW__

#include <stdlib.h>
#include <string.h>
#include "i_system.h"

// Tests build with -DRDOOM_SMALL_LIMITS: every list then starts at one
// element and grows all the time, so the growth (and the rebasing of
// pointers into moved arrays) runs constantly under the sanitizers.
#ifdef RDOOM_SMALL_LIMITS
#define M_GROW_FIRST	1
#define LIMIT_START(n)	1
#else
#define M_GROW_FIRST	16
#define LIMIT_START(n)	(n)
#endif

// Make room for at least `need` elements of `elem` bytes in *p, whose
// capacity is *cap (updated). New elements are zeroed. Returns the
// (possibly moved) array: anything pointing into it must be rebased.
static inline void* M_Grow (void* p, int* cap, size_t elem, int need)
{
    int		n;

    if (need <= *cap && p)
	return p;
    n = *cap > 0 ? *cap : M_GROW_FIRST;
    while (n < need)
	n *= 2;
    p = realloc (p, elem * (size_t)n);
    if (!p)
	I_Error ("M_Grow: out of memory (%d x %d bytes)", n, (int)elem);
    memset ((char*)p + elem * (size_t)*cap, 0, elem * (size_t)(n - *cap));
    *cap = n;
    return p;
}

#endif

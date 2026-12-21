// Emacs style mode select   -*- C++ -*-
//-----------------------------------------------------------------------------
//
// DESCRIPTION:
//  RDOOM: a REJECT table for maps that ship without one (v1.8.0).
//
//  REJECT says, for each pair of sectors, "a thing in this one can never
//  see a thing in that one", so P_CheckSight can answer no at once instead
//  of walking the BSP. Many big community maps ship an empty (all-zero) or
//  missing table: Deus Vult's MAP05 runs about 20,000 sight checks a
//  second, all of them failing, and each walks the map.
//
//  The table built here is conservative: it only rejects a pair when no
//  straight line can pass from one sector to the other without crossing a
//  one-sided line (every two-sided line counts as open, whatever its
//  heights now: doors open and lifts move). A sight check that the table
//  turns down would have failed anyway, so every check answers exactly as
//  without the table, and demos stay in sync.
//
//  The cells are the map's subsectors (convex: a straight line crosses
//  each at most once), cut down to their own segs; the "portals" are the
//  stretches of their edges that aren't one-sided walls. Visibility flows
//  through chains of portals, as Quake's vis does in 3D: a line that
//  enters a cell through one portal and leaves through the next must stay
//  inside the region the earlier ones let through (the anti-penumbra). A
//  sector sees another if any of its subsectors sees any of the other's:
//  the same subsector P_CheckSight takes a thing's sector from.
//
//  Building takes a while on a big map, so it runs on a thread from a copy
//  of the geometry while the level plays (sight checks work as before
//  until it's ready), and the result is kept on the card
//  (RDOOM_SAVEDIR/../cache), keyed by a hash of the map's geometry: build
//  once, use many.
//
//  Tests: RDOOM_REJECT=0 turns it off, =sync builds before the level
//  starts (timing, host tests); RDOOM_REJECTCHECK=1 checks every rejection
//  against a full sight check and reports any that would have seen.
//
//-----------------------------------------------------------------------------

#ifndef _GNU_SOURCE
#define _GNU_SOURCE	// SCHED_IDLE

// The same tables, to the bit, on every computer (the Pi's ARM, a PC's
// x86, a Mac): no fused multiply-adds, which ARM compilers otherwise use
// and which round differently (GCC reads the first pragma, clang the
// second). With +-*/ and sqrt only, IEEE doubles then agree everywhere.
#if defined(__GNUC__) && !defined(__clang__)
#pragma GCC optimize ("fp-contract=off")
#endif
#ifdef __clang__
#pragma STDC FP_CONTRACT OFF
#endif
#endif
#include <math.h>
#include <pthread.h>
#include <sched.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>
#include <time.h>

#include "doomdef.h"
#include "doomstat.h"
#include "d_main.h"
#include "i_system.h"
#include "m_misc.h"
#include "p_local.h"
#include "r_state.h"
#include "z_zone.h"
#include "bootrw.h"

#define REJ_MAGIC	"RDOOMREJ"
#define REJ_VERSION	3	// bump when the algorithm changes
#define REJ_EPS		1e-3	// clipping slack, in map units (numerics only)
#define REJ_GROW	2.0	// each portal lengthened by this at both ends:
				//  the engine's sight trace rounds to whole
				//  units (P_DivlineSide), so it can cross a
				//  line a unit or so past its exact end
#define REJ_MAXDEPTH	16384	// deeper chains: flood instead (conservative)
#define REJ_BUDGET	50000000 // clip steps per source sector, then flood

extern byte*	rejectmatrix;	// p_setup.c

typedef struct { double x, y; } pt_t;
typedef struct { pt_t a, b; } seg2_t;

typedef struct
{
    seg2_t	s;		// the stretch of edge, grown
    double	len;		// its length
    int		to;		// the subsector beyond it
    double	beyond;		// +1: `to` is left of s.a->s.b, -1: right
} lportal_t;

// the builder's own copy of what it needs (the level can end meanwhile)
typedef struct
{
    int		numsectors;
    int		numleaves;
    int*	leafsector;	// per subsector: its sector
    int*	first;		// per subsector: its portals,
    int*	count;		//  portals[first[l] .. first[l]+count[l]-1]
    int		numportals;
    lportal_t*	portals;
    byte*	vis;		// numsectors x numsectors bits, 1 = may see
    volatile int cancel;
    volatile int done;
    int		idle;		// a background build: its threads at idle priority
    int		progress;	// print "REJECT progress <percent>" lines
    int		sectorsdone;	// (atomic) for progress
    double	seconds;
    long long	clips;
    int		floods;		// source sectors that hit a limit
    int		threads;	// workers (the game keeps playing meanwhile)
} rejbuild_t;

static rejbuild_t*	job;
static pthread_t	jobthread;
static int		jobrunning;
static char		cachepath[1100];
static char		legacypath[1100];	// where v1.8 dev builds kept it
static int		needsize;	// bytes of the table
static int		checkmode = -1;
static int		wrongs;

// The y of every horizontal partition line, sorted, while the table in
// use is one built here (see P_RejectSkip).
static fixed_t*		hys;
static int		numhys;
static int		ours;
static int		status;		// P_RejectStatus

#define BIT(row, n)	((row)[(n) >> 3] & (1 << ((n) & 7)))
#define SETBIT(row, n)	((row)[(n) >> 3] |= (1 << ((n) & 7)))

// ------------------------------------------------------------------ geometry

static double Side (pt_t o, pt_t d, pt_t p)	// > 0: p left of o->d
{
    double dx = d.x - o.x, dy = d.y - o.y;
    double len = sqrt (dx*dx + dy*dy);

    if (len == 0)
	return 0;
    return (dx * (p.y - o.y) - dy * (p.x - o.x)) / len;
}

// keep the part of s where Side (o, d, .) * sign >= -REJ_EPS
static int ClipHalf (seg2_t* s, pt_t o, pt_t d, double sign)
{
    double	da = Side (o, d, s->a) * sign;
    double	db = Side (o, d, s->b) * sign;
    pt_t	m;
    double	t;

    if (da >= -REJ_EPS && db >= -REJ_EPS)
	return 1;
    if (da < -REJ_EPS && db < -REJ_EPS)
	return 0;
    t = (da + REJ_EPS) / (da - db);	// where the slackened side is 0
    m.x = s->a.x + (s->b.x - s->a.x) * t;
    m.y = s->a.y + (s->b.y - s->a.y) * t;
    if (da < -REJ_EPS)
	s->a = m;
    else
	s->b = m;
    return 1;
}

static int Same (pt_t a, pt_t b)
{
    return fabs (a.x - b.x) < 1e-9 && fabs (a.y - b.y) < 1e-9;
}

static pt_t Pt (vertex_t* v)
{
    pt_t p = { v->x / 65536.0, v->y / 65536.0 };
    return p;
}

static double SegLen (const seg2_t* s)
{
    double dx = s->b.x - s->a.x, dy = s->b.y - s->a.y;

    return sqrt (dx*dx + dy*dy);
}

static seg2_t Grow (pt_t a, pt_t b)
{
    seg2_t	s = { a, b };
    double	dx = b.x - a.x, dy = b.y - a.y;
    double	len = sqrt (dx*dx + dy*dy);

    if (len > 0)
    {
	dx *= REJ_GROW / len;
	dy *= REJ_GROW / len;
	s.a.x -= dx; s.a.y -= dy;
	s.b.x += dx; s.b.y += dy;
    }
    return s;
}

//
// Clip q to what can be reached from src through pass: beyond pass (on
// its `beyond` side: +1 left of pass's a->b, -1 right), and inside the
// separating lines through one end of src and one end of pass (src on
// one side, pass on the other; what's reachable lies on pass's side).
//
// The lines depend only on src and pass, so they're worked out once
// (PrepClip) and applied to each q (ApplyClip): the same lines, in the
// same order, with the same arithmetic as working them out per q.
//
typedef struct { pt_t o; double dx, dy, len; } cline_t;

static void MkLine (cline_t* l, pt_t o, pt_t d)
{
    l->o = o;
    l->dx = d.x - o.x;
    l->dy = d.y - o.y;
    l->len = sqrt (l->dx*l->dx + l->dy*l->dy);
}

static double SideL (const cline_t* l, pt_t p)	// = Side (o, d, p)
{
    if (l->len == 0)
	return 0;
    return (l->dx * (p.y - l->o.y) - l->dy * (p.x - l->o.x)) / l->len;
}

// = ClipHalf (s, o, d, sign)
static int ClipHalfL (seg2_t* s, const cline_t* l, double sign)
{
    double	da = SideL (l, s->a) * sign;
    double	db = SideL (l, s->b) * sign;
    pt_t	m;
    double	t;

    if (da >= -REJ_EPS && db >= -REJ_EPS)
	return 1;
    if (da < -REJ_EPS && db < -REJ_EPS)
	return 0;
    t = (da + REJ_EPS) / (da - db);
    m.x = s->a.x + (s->b.x - s->a.x) * t;
    m.y = s->a.y + (s->b.y - s->a.y) * t;
    if (da < -REJ_EPS)
	s->a = m;
    else
	s->b = m;
    return 1;
}

typedef struct
{
    cline_t	pass;
    double	beyond;
    int		n;		// separators
    cline_t	sep[4];
    double	sign[4];
} clipper_t;

static void PrepClip (clipper_t* c, const seg2_t* src, const seg2_t* pass,
		      double beyond)
{
    pt_t	s[2] = { src->a, src->b };
    pt_t	p[2] = { pass->a, pass->b };
    int		i, j;

    MkLine (&c->pass, p[0], p[1]);
    c->beyond = beyond;
    c->n = 0;
    for (i = 0; i < 2; i++)
	for (j = 0; j < 2; j++)
	{
	    cline_t	l;
	    double	a, b, sign;

	    if (Same (s[i], p[j]))
		continue;
	    MkLine (&l, s[i], p[j]);
	    a = SideL (&l, s[i^1]);		// src's other end
	    b = SideL (&l, p[j^1]);		// pass's other end
	    if (fabs (b) > REJ_EPS)
		sign = b > 0 ? 1 : -1;		// keep pass's side
	    else if (fabs (a) > REJ_EPS)
		sign = a > 0 ? -1 : 1;		// keep the side away from src
	    else
		continue;			// all in a line: no limit
	    // a separator only if src doesn't reach into pass's side
	    if (a * sign > REJ_EPS)
		continue;
	    c->sep[c->n] = l;
	    c->sign[c->n++] = sign;
	}
}

// Returns 0 when nothing of q is left.
static int ApplyClip (seg2_t* q, const clipper_t* c)
{
    int		k;

    if (!ClipHalfL (q, &c->pass, c->beyond))
	return 0;
    for (k = 0; k < c->n; k++)
	if (!ClipHalfL (q, &c->sep[k], c->sign[k]))
	    return 0;
    return 1;
}

// ------------------------------------------------------------------- the flow

//
// The windows already followed from the current first portal, per portal:
// a state (q's span on its portal, src's span on the first portal) inside
// one already followed reaches nothing new (every sight line through it
// was followed before), so it's skipped.
//
#define MEMO	8

typedef struct { float t0, t1, u0, u1; } memo_t;

typedef struct
{
    rejbuild_t*	b;
    byte*	row;		// the source sector's row
    byte*	onpath;		// per subsector: in the current chain
    int*	memogen;	// per portal: memo valid for this first portal
    byte*	memon;
    memo_t*	memo;
    int		gen;
    seg2_t	first;		// the first portal (src lies on it)
    double	firstlen;	// its length
    long long	steps;
    int		overflow;
} flow_t;

static double Param (const seg2_t* on, pt_t p)
{
    double dx = on->b.x - on->a.x, dy = on->b.y - on->a.y;
    double len2 = dx*dx + dy*dy;

    return len2 > 0 ? ((p.x - on->a.x) * dx + (p.y - on->a.y) * dy) / len2 : 0;
}

static int Followed (flow_t* f, int k, const seg2_t* full, const seg2_t* q,
		     const seg2_t* src)
{
    double	t0 = Param (full, q->a), t1 = Param (full, q->b);
    double	u0 = Param (&f->first, src->a), u1 = Param (&f->first, src->b);
    memo_t*	m = &f->memo[(size_t)k * MEMO];
    int		i, n;

    if (t0 > t1) { double t = t0; t0 = t1; t1 = t; }
    if (u0 > u1) { double t = u0; u0 = u1; u1 = t; }
    if (f->memogen[k] != f->gen)
    {
	f->memogen[k] = f->gen;
	f->memon[k] = 0;
    }
    n = f->memon[k];
    for (i = 0; i < n; i++)
	if (m[i].t0 <= t0 + 1e-6 && m[i].t1 >= t1 - 1e-6
	    && m[i].u0 <= u0 + 1e-6 && m[i].u1 >= u1 - 1e-6)
	    return 1;
    for (i = 0; i < n; i++)
	if (t0 <= m[i].t0 && t1 >= m[i].t1 && u0 <= m[i].u0 && u1 >= m[i].u1)
	    break;
    if (i == n)
    {
	if (n < MEMO)
	    f->memon[k] = ++n;
	else
	    i = (f->steps & 0x7fffffff) % MEMO;
    }
    m[i].t0 = t0; m[i].t1 = t1; m[i].u0 = u0; m[i].u1 = u1;
    return 0;
}

//
// Widen w (a stretch of `on`) outwards to whole steps of REJ_QUANT map
// units along `on`: wider windows only add visibility (conservative), and
// windows that nearly match become equal, so the memo catches them.
//
#define REJ_QUANT	4.0

static void Snap (seg2_t* w, const seg2_t* on, double len)	// len: on's
{
    double	dx = on->b.x - on->a.x, dy = on->b.y - on->a.y;
    double	t0, t1, q;

    if (len < REJ_QUANT * 2)
	return;
    t0 = Param (on, w->a);
    t1 = Param (on, w->b);
    q = REJ_QUANT / len;
    if (t0 <= t1)
    {
	t0 = floor (t0 / q) * q;
	t1 = ceil (t1 / q) * q;
    }
    else
    {
	t0 = ceil (t0 / q) * q;
	t1 = floor (t1 / q) * q;
    }
    if (t0 < 0) t0 = 0;
    if (t0 > 1) t0 = 1;
    if (t1 < 0) t1 = 0;
    if (t1 > 1) t1 = 1;
    w->a.x = on->a.x + dx * t0;	w->a.y = on->a.y + dy * t0;
    w->b.x = on->a.x + dx * t1;	w->b.y = on->a.y + dy * t1;
}

static void Flow (flow_t* f, seg2_t src, seg2_t pass, double beyond,
		  int leaf, int depth)
{
    rejbuild_t*	b = f->b;
    int		k;

    if (f->overflow || b->cancel)
	return;
    if (depth > REJ_MAXDEPTH)
    {
	f->overflow = 1;
	return;
    }
    clipper_t	clip;		// src through pass, for every q here

    PrepClip (&clip, &src, &pass, beyond);
    f->onpath[leaf] = 1;
    for (k = b->first[leaf]; k < b->first[leaf] + b->count[leaf]; k++)
    {
	const lportal_t* q = &b->portals[k];
	seg2_t		qs = q->s;
	seg2_t		ns;

	if (f->onpath[q->to])	// convex cells: a line crosses each once
	    continue;
	if (++f->steps > REJ_BUDGET)
	{
	    f->overflow = 1;
	    break;
	}
	if (!ApplyClip (&qs, &clip))
	    continue;
	SETBIT (f->row, b->leafsector[q->to]);
	Snap (&qs, &q->s, q->len);
	// the part of src that can see the clipped q through pass
	ns = src;
	{
	    clipper_t	back;

	    PrepClip (&back, &qs, &pass, -beyond);
	    if (!ApplyClip (&ns, &back))
		ns = src;	// numerically lost: keep it all (conservative)
	}
	Snap (&ns, &f->first, f->firstlen);
	if (Followed (f, k, &q->s, &qs, &ns))
	    continue;
	Flow (f, ns, qs, q->beyond, q->to, depth + 1);
	if (f->overflow)
	    break;
    }
    f->onpath[leaf] = 0;
}

// a source that hit a limit: every sector it can reach at all
static void FloodRow (rejbuild_t* b, byte* row, int from)
{
    int*	stack = malloc (sizeof(int) * (b->numleaves + 1));
    byte*	seen = calloc (b->numleaves, 1);
    int		n = 0, k;

    if (!stack || !seen)
	I_Error ("P_BuildReject: out of memory");
    stack[n++] = from;
    seen[from] = 1;
    while (n)
    {
	int l = stack[--n];

	SETBIT (row, b->leafsector[l]);
	for (k = b->first[l]; k < b->first[l] + b->count[l]; k++)
	{
	    int t = b->portals[k].to;

	    if (!seen[t])
	    {
		seen[t] = 1;
		stack[n++] = t;
	    }
	}
    }
    free (stack);
    free (seen);
}

//
// One worker: the sectors a, a+step, a+2*step... Sources are a sector's
// outer windows (from one of its cells into another sector's): a sight
// line from inside the sector to anywhere else leaves it through one of
// them (after its last time inside), so starting there covers it.
//
typedef struct
{
    rejbuild_t*	b;
    int		start, step;
    int*	leavesof;	// cells, grouped by sector
    int*	leaffirst;	// per sector: into leavesof
    long long	clips;
    int		floods;
} worker_t;

// The build runs at the lowest priority there is: it only gets CPU time
// that the game, the scaler bands and the sound leave free.
static void IdlePriority (void)
{
#if defined(SCHED_IDLE) && !defined(__EMSCRIPTEN__)
    struct sched_param	sp = { 0 };
    pthread_setschedparam (pthread_self (), SCHED_IDLE, &sp);
#endif
}

static void* Worker (void* arg)
{
    worker_t*	w = arg;
    rejbuild_t*	b = w->b;
    int		rowbytes = (b->numsectors + 7) / 8;
    flow_t	f;
    int		a, i, k;

    memset (&f, 0, sizeof(f));
    f.b = b;
    f.onpath = calloc (b->numleaves + 1, 1);
    f.memogen = calloc (b->numportals + 1, sizeof(int));
    f.memon = calloc (b->numportals + 1, 1);
    f.memo = calloc ((size_t)(b->numportals + 1) * MEMO, sizeof(memo_t));
    if (!f.onpath || !f.memogen || !f.memon || !f.memo)
	I_Error ("P_BuildReject: out of memory");

    for (a = w->start; a < b->numsectors && !b->cancel; a += w->step)
    {
	f.row = b->vis + (size_t)a * rowbytes;
	f.steps = 0;
	f.overflow = 0;
	SETBIT (f.row, a);
	for (i = w->leaffirst[a]; i < w->leaffirst[a + 1] && !f.overflow; i++)
	{
	    int l = w->leavesof[i];

	    for (k = b->first[l]; k < b->first[l] + b->count[l] && !f.overflow; k++)
	    {
		const lportal_t* s = &b->portals[k];

		if (b->leafsector[s->to] == a)
		    continue;		// inside the sector: not a source
		SETBIT (f.row, b->leafsector[s->to]);
		f.gen++;
		f.first = s->s;
		f.firstlen = s->len;
		f.onpath[l] = 1;
		Flow (&f, s->s, s->s, s->beyond, s->to, 1);
		f.onpath[l] = 0;
	    }
	}
	w->clips += f.steps;
	if (getenv ("RDOOM_REJECTDEBUG") && f.steps > 20000000)
	    printf ("P_Reject: sector %d: %lld steps%s\n", a, f.steps,
		    f.overflow ? " (flood)" : "");
	if (f.overflow)
	{
	    memset (f.onpath, 0, b->numleaves + 1);
	    w->floods++;
	    for (i = w->leaffirst[a]; i < w->leaffirst[a + 1]; i++)
		FloodRow (b, f.row, w->leavesof[i]);
	}
	if (b->progress)
	{
	    // (the boot menu's build: a line each time the percentage moves)
	    int n = __atomic_add_fetch (&b->sectorsdone, 1, __ATOMIC_RELAXED);
	    if (n * 100 / b->numsectors != (n - 1) * 100 / b->numsectors)
	    {
		printf ("REJECT progress %d\n", n * 100 / b->numsectors);
		fflush (stdout);
	    }
	}
    }
    free (f.onpath);
    free (f.memogen);
    free (f.memon);
    free (f.memo);
    return NULL;
}

// a worker of a background build: only the CPU time the game leaves
static void* IdleWorker (void* arg)
{
    IdlePriority ();
    return Worker (arg);
}

static void* BuildThread (void* arg)
{
    rejbuild_t*	b = arg;
    int		rowbytes = (b->numsectors + 7) / 8;
    int		nthreads = b->threads > 0 ? b->threads : 1;
    pthread_t	th[16];
    worker_t	w[16];
    int*	leavesof = malloc ((b->numleaves + 1) * sizeof(int));
    int*	leaffirst = calloc (b->numsectors + 2, sizeof(int));
    int		i, j, l;
    struct timespec t0, t1;

    clock_gettime (CLOCK_MONOTONIC, &t0);
    if (!leavesof || !leaffirst)
	I_Error ("P_BuildReject: out of memory");
    for (l = 0; l < b->numleaves; l++)
	leaffirst[b->leafsector[l] + 1]++;
    for (i = 0; i < b->numsectors; i++)
	leaffirst[i + 1] += leaffirst[i];
    {
	int* fill = calloc (b->numsectors + 1, sizeof(int));
	if (!fill)
	    I_Error ("P_BuildReject: out of memory");
	for (l = 0; l < b->numleaves; l++)
	{
	    int s = b->leafsector[l];
	    leavesof[leaffirst[s] + fill[s]++] = l;
	}
	free (fill);
    }

    if (nthreads > 16)
	nthreads = 16;
    for (i = 0; i < nthreads; i++)
    {
	w[i].b = b;
	w[i].start = i;
	w[i].step = nthreads;
	w[i].leavesof = leavesof;
	w[i].leaffirst = leaffirst;
	w[i].clips = 0;
	w[i].floods = 0;
	if (i > 0)
	{
	    pthread_attr_t attr;
	    pthread_attr_init (&attr);
	    pthread_attr_setstacksize (&attr, 64 << 20);
	    if (pthread_create (&th[i], &attr, b->idle ? IdleWorker : Worker, &w[i]) != 0)
		w[i].step = 0;		// (not started)
	    pthread_attr_destroy (&attr);
	}
    }
    Worker (&w[0]);
    for (i = 1; i < nthreads; i++)
	if (w[i].step)
	    pthread_join (th[i], NULL);
	else
	{
	    w[i].step = nthreads;	// do its share here
	    Worker (&w[i]);
	}
    for (i = 0; i < nthreads; i++)
    {
	b->clips += w[i].clips;
	b->floods += w[i].floods;
    }
    free (leavesof);
    free (leaffirst);

    // a sight line runs both ways: each row on its own already overstates
    // what its sector can see, so a pair either row rules out can't see
    // each other (and a row that fell back to a flood doesn't spoil the
    // precise rows of the sectors it pairs with)
    for (i = 0; i < b->numsectors && !b->cancel; i++)
	for (j = i + 1; j < b->numsectors; j++)
	{
	    byte* ri = b->vis + (size_t)i * rowbytes;
	    byte* rj = b->vis + (size_t)j * rowbytes;

	    if (!BIT (ri, j) || !BIT (rj, i))
	    {
		ri[j >> 3] &= ~(1 << (j & 7));
		rj[i >> 3] &= ~(1 << (i & 7));
	    }
	}

    clock_gettime (CLOCK_MONOTONIC, &t1);
    b->seconds = (t1.tv_sec - t0.tv_sec) + (t1.tv_nsec - t0.tv_nsec) / 1e9;
    __atomic_store_n (&b->done, 1, __ATOMIC_RELEASE);
    return NULL;
}

// ------------------------------------------------------ the cells and portals

//
// Each subsector's region: its BSP cell (the partitions above it), cut
// down by its own segs (it lies on their front, right-hand side). Built
// on the main thread, from the level's data.
//
#define MAXPOLY	256

typedef struct
{
    pt_t*	pts;		// all the polygons' corners
    int		numpts, maxpts;
    int*	first;		// per subsector
    int*	n;
} polys_t;

static int ClipPoly (const pt_t* in, int n, pt_t* out, pt_t o, pt_t d, double sign)
{
    int		i, m = 0;

    for (i = 0; i < n && m < MAXPOLY - 1; i++)
    {
	pt_t	p = in[i], q = in[(i + 1) % n];
	double	sp = Side (o, d, p) * sign, sq = Side (o, d, q) * sign;

	if (sp >= 0)
	    out[m++] = p;
	if ((sp >= 0) != (sq >= 0) && m < MAXPOLY - 1)
	{
	    double t = sp / (sp - sq);
	    out[m].x = p.x + (q.x - p.x) * t;
	    out[m].y = p.y + (q.y - p.y) * t;
	    m++;
	}
    }
    return m;
}

static void AddPoly (polys_t* P, int leaf, const pt_t* poly, int n)
{
    const subsector_t*	ss = &subsectors[leaf];
    pt_t		a[MAXPOLY], b[MAXPOLY];
    int			i;

    memcpy (a, poly, n * sizeof(pt_t));
    for (i = 0; i < ss->numlines && n >= 3; i++)
    {
	const seg_t* sg = &segs[ss->firstline + i];

	n = ClipPoly (a, n, b, Pt (sg->v1), Pt (sg->v2), -1);
	memcpy (a, b, n * sizeof(pt_t));
    }
    if (n < 3)
	n = 0;
    if (P->numpts + n > P->maxpts)
    {
	P->maxpts = (P->numpts + n) * 2;
	P->pts = realloc (P->pts, P->maxpts * sizeof(pt_t));
	if (!P->pts)
	    I_Error ("P_RejectLevel: out of memory");
    }
    P->first[leaf] = P->numpts;
    P->n[leaf] = n;
    memcpy (P->pts + P->numpts, a, n * sizeof(pt_t));
    P->numpts += n;
}

static void WalkNode (polys_t* P, int num, const pt_t* poly, int n)
{
    pt_t	front[MAXPOLY], back[MAXPOLY];
    int		nf, nb;
    node_t*	no;
    pt_t	o, d;

    if (num & NF_SUBSECTOR)
    {
	int leaf = num == -1 ? 0 : num & ~NF_SUBSECTOR;

	if (leaf < numsubsectors)
	    AddPoly (P, leaf, poly, n < 3 ? 0 : n);
	return;
    }
    no = &nodes[num];
    o.x = no->x / 65536.0;
    o.y = no->y / 65536.0;
    d.x = o.x + no->dx / 65536.0;
    d.y = o.y + no->dy / 65536.0;
    nf = n >= 3 ? ClipPoly (poly, n, front, o, d, -1) : 0;	// front: right
    nb = n >= 3 ? ClipPoly (poly, n, back, o, d, 1) : 0;
    WalkNode (P, no->children[0], front, nf);
    WalkNode (P, no->children[1], back, nb);
}

// a stretch of a subsector's edge lying on one of its one-sided segs
static int OnWall (int leaf, pt_t p)
{
    const subsector_t*	ss = &subsectors[leaf];
    int			i;

    for (i = 0; i < ss->numlines; i++)
    {
	const seg_t*	sg = &segs[ss->firstline + i];
	pt_t		a = Pt (sg->v1), b = Pt (sg->v2);
	double		dx = b.x - a.x, dy = b.y - a.y;
	double		len2 = dx*dx + dy*dy, t;

	if (sg->backsector && (sg->linedef->flags & ML_TWOSIDED))
	    continue;			// two-sided: open
	if (len2 == 0 || fabs (Side (a, b, p)) > 0.05)
	    continue;
	t = ((p.x - a.x) * dx + (p.y - a.y) * dy) / len2;
	if (t > 0 && t < 1)
	    return 1;
    }
    return 0;
}

// the split points along each edge: every polygon corner (any subsector)
// and every seg end lying on it, found through a grid
#define GRID	64.0

typedef struct
{
    pt_t*	p;
    int*	cellstart;	// per cell
    int		cols, rows;
    double	x0, y0;
} grid_t;

static int CellOf (const grid_t* g, pt_t p, int* cx, int* cy)
{
    *cx = (int)floor ((p.x - g->x0) / GRID);
    *cy = (int)floor ((p.y - g->y0) / GRID);
    return *cx >= 0 && *cy >= 0 && *cx < g->cols && *cy < g->rows;
}

static int cmpd (const void* a, const void* b)
{
    double x = *(const double*)a, y = *(const double*)b;
    return x < y ? -1 : x > y;
}

static void BuildPortals (rejbuild_t* b, const polys_t* P)
{
    grid_t	g;
    pt_t*	all;
    int		nall, i, l, cx, cy;
    int*	cnt;
    int		maxp = 0, np = 0;
    double	x1, y1;

    // the points: polygon corners and seg ends
    nall = P->numpts + 2 * numsegs;
    all = malloc ((nall + 1) * sizeof(pt_t));
    if (!all)
	I_Error ("P_RejectLevel: out of memory");
    memcpy (all, P->pts, P->numpts * sizeof(pt_t));
    for (i = 0; i < numsegs; i++)
    {
	all[P->numpts + 2*i] = Pt (segs[i].v1);
	all[P->numpts + 2*i + 1] = Pt (segs[i].v2);
    }
    g.x0 = g.y0 = 1e30;
    x1 = y1 = -1e30;
    for (i = 0; i < nall; i++)
    {
	if (all[i].x < g.x0) g.x0 = all[i].x;
	if (all[i].y < g.y0) g.y0 = all[i].y;
	if (all[i].x > x1) x1 = all[i].x;
	if (all[i].y > y1) y1 = all[i].y;
    }
    g.x0 -= GRID; g.y0 -= GRID;
    g.cols = (int)((x1 - g.x0) / GRID) + 2;
    g.rows = (int)((y1 - g.y0) / GRID) + 2;
    cnt = calloc ((size_t)g.cols * g.rows + 1, sizeof(int));
    g.cellstart = calloc ((size_t)g.cols * g.rows + 1, sizeof(int));
    g.p = malloc ((nall + 1) * sizeof(pt_t));
    if (!cnt || !g.cellstart || !g.p)
	I_Error ("P_RejectLevel: out of memory");
    for (i = 0; i < nall; i++)
	if (CellOf (&g, all[i], &cx, &cy))
	    cnt[cy * g.cols + cx]++;
    for (i = 0; i < g.cols * g.rows; i++)
	g.cellstart[i + 1] = g.cellstart[i] + cnt[i];
    memset (cnt, 0, (size_t)g.cols * g.rows * sizeof(int));
    for (i = 0; i < nall; i++)
	if (CellOf (&g, all[i], &cx, &cy))
	{
	    int c = cy * g.cols + cx;
	    g.p[g.cellstart[c] + cnt[c]++] = all[i];
	}
    free (cnt);
    free (all);

    b->portals = NULL;
    for (l = 0; l < numsubsectors; l++)
    {
	const pt_t*	poly = P->pts + P->first[l];
	int		n = P->n[l], e;
	double		area = 0;

	b->first[l] = np;
	b->count[l] = 0;
	if (n < 3)
	    continue;
	for (e = 0; e < n; e++)
	    area += poly[e].x * poly[(e+1)%n].y - poly[(e+1)%n].x * poly[e].y;
	for (e = 0; e < n; e++)
	{
	    pt_t	a = poly[e], c = poly[(e + 1) % n];
	    double	dx = c.x - a.x, dy = c.y - a.y;
	    double	len = sqrt (dx*dx + dy*dy);
	    double	ts[512];
	    int		nt = 0, x0, y0, xa, ya, xx, yy, t;
	    double	ox, oy, beyond;

	    if (len < 0.01)
		continue;
	    // outwards: right of a->c for a counter-clockwise polygon
	    if (area > 0)
	    {
		ox = dy / len; oy = -dx / len; beyond = -1;
	    }
	    else
	    {
		ox = -dy / len; oy = dx / len; beyond = 1;
	    }
	    ts[nt++] = 0;
	    ts[nt++] = 1;
	    CellOf (&g, a, &x0, &y0);
	    CellOf (&g, c, &xa, &ya);
	    if (x0 > xa) { t = x0; x0 = xa; xa = t; }
	    if (y0 > ya) { t = y0; y0 = ya; ya = t; }
	    for (yy = y0 - 1; yy <= ya + 1; yy++)
		for (xx = x0 - 1; xx <= xa + 1; xx++)
		{
		    int c2, k2;

		    if (xx < 0 || yy < 0 || xx >= g.cols || yy >= g.rows)
			continue;
		    c2 = yy * g.cols + xx;
		    for (k2 = g.cellstart[c2]; k2 < g.cellstart[c2 + 1] && nt < 510; k2++)
		    {
			pt_t	p = g.p[k2];
			double	tt;

			if (fabs (Side (a, c, p)) > 0.05)
			    continue;
			tt = ((p.x - a.x) * dx + (p.y - a.y) * dy) / (len * len);
			if (tt > 1e-4 && tt < 1 - 1e-4)
			    ts[nt++] = tt;
		    }
		}
	    qsort (ts, nt, sizeof(double), cmpd);
	    for (t = 0; t + 1 < nt; t++)
	    {
		pt_t	pa, pb, m, out;
		int	to;

		if ((ts[t + 1] - ts[t]) * len < 0.01)
		    continue;
		pa.x = a.x + dx * ts[t];	pa.y = a.y + dy * ts[t];
		pb.x = a.x + dx * ts[t + 1];	pb.y = a.y + dy * ts[t + 1];
		m.x = (pa.x + pb.x) / 2;	m.y = (pa.y + pb.y) / 2;
		if (OnWall (l, m))
		    continue;
		out.x = m.x + ox * 0.5;
		out.y = m.y + oy * 0.5;
		to = R_PointInSubsector ((fixed_t)(out.x * 65536.0),
					 (fixed_t)(out.y * 65536.0)) - subsectors;
		if (to == l || to < 0 || to >= numsubsectors || P->n[to] < 3)
		    continue;
		if (np == maxp)
		{
		    maxp = maxp ? maxp * 2 : 4096;
		    b->portals = realloc (b->portals, maxp * sizeof(lportal_t));
		    if (!b->portals)
			I_Error ("P_RejectLevel: out of memory");
		}
		b->portals[np].s = Grow (pa, pb);
		b->portals[np].len = SegLen (&b->portals[np].s);
		b->portals[np].to = to;
		b->portals[np].beyond = beyond;
		np++;
		b->count[l]++;
	    }
	}
    }
    b->numportals = np;
    free (g.cellstart);
    free (g.p);
}

// ---------------------------------------------------------------- the cache

static unsigned long long GeometryHash (void)
{
    unsigned long long	h = 1469598103934665603ULL;
    int			i;

#define MIX(v)	(h = (h ^ (unsigned long long)(unsigned)(v)) * 1099511628211ULL)
    MIX (REJ_VERSION);
    MIX (numsectors);
    MIX (numlines);
    MIX (numsubsectors);
    MIX (numsegs);
    for (i = 0; i < numlines; i++)
    {
	const line_t* l = &lines[i];

	MIX (l->v1->x); MIX (l->v1->y); MIX (l->v2->x); MIX (l->v2->y);
	MIX (l->flags & ML_TWOSIDED);
	MIX (l->frontsector ? l->frontsector - sectors : -1);
	MIX (l->backsector ? l->backsector - sectors : -1);
    }
    for (i = 0; i < numsegs; i++)
    {
	MIX (segs[i].v1->x); MIX (segs[i].v1->y);
	MIX (segs[i].v2->x); MIX (segs[i].v2->y);
	MIX (segs[i].frontsector ? segs[i].frontsector - sectors : -1);
    }
    for (i = 0; i < numsubsectors; i++)
    {
	MIX (subsectors[i].firstline); MIX (subsectors[i].numlines);
	MIX (subsectors[i].sector - sectors);
    }
#undef MIX
    return h;
}

//
// The tables are kept per game, in a folder named like its savegames':
// RDOOM_SAVEDIR/../cache/sight/<game>/ (cache/sight/doom2 + aaliens_v1_2/
// on the card), so a game's tables are easy to find and keep (before
// reflashing, say). RDOOM_REJECTCACHE (tests) replaces cache/sight.
//
static void CachePath (unsigned long long hash)
{
    const char*	base = getenv ("RDOOM_REJECTCACHE");
    const char*	saves = getenv ("RDOOM_SAVEDIR");
    char	dir[768], game[256];

    cachepath[0] = legacypath[0] = 0;
    if (base && *base)
	snprintf (dir, sizeof(dir), "%s", base);
    else if (saves && *saves)
	snprintf (dir, sizeof(dir), "%s/../cache/sight", saves);
    else
	return;
    D_GameName (game, sizeof(game));
    snprintf (cachepath, sizeof(cachepath), "%s/%s/reject-%016llx.bin", dir, game, hash);
    // (development builds of v1.8.0 kept them all in one folder)
    if (base && *base)
	snprintf (legacypath, sizeof(legacypath), "%s/reject-%016llx.bin", base, hash);
    else
	snprintf (legacypath, sizeof(legacypath), "%s/../cache/reject-%016llx.bin",
		  saves, hash);
}

// mkdir -p for the folders of path (on the writable card)
static void MakeDirs (const char* path)
{
    char	dir[1024];
    char*	p;

    if (snprintf (dir, sizeof(dir), "%s", path) >= (int)sizeof(dir))
	return;		// (too long a path: its save fails and says so)
    p = strrchr (dir, '/');
    if (!p)
	return;
    *p = 0;
    for (p = dir + 1; *p; p++)
	if (*p == '/')
	{
	    *p = 0;
	    mkdir (dir, 0777);
	    *p = '/';
	}
    mkdir (dir, 0777);
}

// header: magic, numsectors, size; then the table as P_CheckSight reads it
static int CacheRead (const char* path, byte* out)
{
    FILE*	f;
    char	magic[8];
    int		ns, size, ok;

    if (!path[0] || !(f = fopen (path, "rb")))
	return 0;
    ok = fread (magic, 8, 1, f) == 1 && !memcmp (magic, REJ_MAGIC, 8)
	&& fread (&ns, sizeof(ns), 1, f) == 1 && ns == numsectors
	&& fread (&size, sizeof(size), 1, f) == 1 && size == needsize
	&& fread (out, needsize, 1, f) == 1;
    fclose (f);
    return ok;
}

static int CacheLoad (byte* out)
{
    if (CacheRead (cachepath, out))
	return 1;
    if (!CacheRead (legacypath, out))
	return 0;
    // one from a v1.8 development build: into its game's folder
    rb_writable (1);
    MakeDirs (cachepath);
    if (rename (legacypath, cachepath) == 0)
	printf ("P_Reject: moved %s to %s\n", legacypath, cachepath);
    rb_writable (0);
    return 1;
}

static void CacheSave (const byte* table)
{
    byte*	buf;
    int		len = 8 + 2 * sizeof(int) + needsize;

    if (!cachepath[0])
	return;
    rb_writable (1);
    MakeDirs (cachepath);
    rb_writable (0);
    buf = malloc (len);
    if (!buf)
	return;
    memcpy (buf, REJ_MAGIC, 8);
    memcpy (buf + 8, &numsectors, sizeof(int));
    memcpy (buf + 8 + sizeof(int), &needsize, sizeof(int));
    memcpy (buf + 8 + 2 * sizeof(int), table, needsize);
    if (!M_WriteFile (cachepath, buf, len))
	printf ("P_Reject: couldn't save %s\n", cachepath);
    free (buf);
}

// ------------------------------------------------------------------ the level

// the background build's thread
static void* BuildEntry (void* arg)
{
    IdlePriority ();
    return BuildThread (arg);
}

static void Install (rejbuild_t* b)
{
    byte*	table = Z_Malloc (needsize, PU_LEVEL, 0);
    int		rowbytes = (b->numsectors + 7) / 8;
    int		i, j;

    memset (table, 0, needsize);
    for (i = 0; i < b->numsectors; i++)
    {
	const byte* row = b->vis + (size_t)i * rowbytes;

	for (j = 0; j < b->numsectors; j++)
	    if (!BIT (row, j))
	    {
		int pnum = i * b->numsectors + j;
		table[pnum >> 3] |= 1 << (pnum & 7);
	    }
    }
    rejectmatrix = table;
    ours = 1;
    CacheSave (table);
}

static void FreeJob (void)
{
    if (!job)
	return;
    free (job->leafsector);
    free (job->portals);
    free (job->first);
    free (job->count);
    free (job->vis);
    free (job);
    job = NULL;
}

// at a level's end (or the program's): let a build go
void P_RejectStop (void)
{
    if (jobrunning)
    {
	job->cancel = 1;
	pthread_join (jobthread, NULL);
	jobrunning = 0;
    }
    FreeJob ();
}

static int CompareFixed (const void* a, const void* b)
{
    fixed_t x = *(const fixed_t*)a, y = *(const fixed_t*)b;
    return x < y ? -1 : x > y;
}

static void HorizontalNodes (void)
{
    int i;

    free (hys);
    hys = malloc ((numnodes + 1) * sizeof(*hys));
    numhys = 0;
    if (!hys)
	return;
    for (i = 0; i < numnodes; i++)
	if (!nodes[i].dy && nodes[i].dx)
	    hys[numhys++] = nodes[i].y;
    qsort (hys, numhys, sizeof(*hys), CompareFixed);
}

//
// P_RejectSkip
// DOOM's P_DivlineSide tests a horizontal partition line with
// "x == node->y" (it means y): a looker whose x is exactly a horizontal
// partition's y counts as standing on that line, and the sight check then
// skips the looker's side of it, walls and all. Boom and PrBoom+ keep
// that for demos, and so does RDOOM. Such a looker can see past walls the
// table counts on, so for it the table built here is not consulted (a
// map's own table always is, as in DOOM).
//
int P_RejectStatus (void)
{
    return status;
}

boolean P_RejectSkip (fixed_t x)
{
    int lo = 0, hi = numhys - 1;

    if (!ours)
	return false;
    while (lo <= hi)
    {
	int mid = (lo + hi) / 2;

	if (hys[mid] == x)
	    return true;
	if (hys[mid] < x)
	    lo = mid + 1;
	else
	    hi = mid - 1;
    }
    return false;
}

static int TableEmpty (void)
{
    int i;

    for (i = 0; i < needsize; i++)
	if (rejectmatrix[i])
	    return 0;
    return 1;
}

//
// Called by P_SetupLevel once the map is loaded.
//
void P_RejectLevel (void)
{
    const char*	mode = getenv ("RDOOM_REJECT");
    unsigned long long hash;
    byte*	table;
    int		force;
    polys_t	P;
    int		i;
    double	box = 40000;
    pt_t	start[4] = { {-box, -box}, {-box, box}, {box, box}, {box, -box} };
    struct timespec t0, t1;

    P_RejectStop ();
    ours = 0;
    status = REJ_NOTNEEDED;
    needsize = (numsectors * numsectors + 7) / 8;
    if (checkmode < 0)
	checkmode = getenv ("RDOOM_REJECTCHECK") != NULL;
    // (RDOOM_REJECT=force, for testing the builder: build, at once, even
    // over the map's own table; check mode then verifies every rejection)
    force = mode && !strcmp (mode, "force");
    if ((mode && !strcmp (mode, "0")) || (!force && !TableEmpty ()) || numsectors < 2
	|| numsubsectors < 2 || !numnodes)
	return;

    HorizontalNodes ();
    hash = GeometryHash ();
    CachePath (hash);
    table = Z_Malloc (needsize, PU_LEVEL, 0);
    if (CacheLoad (table))
    {
	rejectmatrix = table;
	ours = 1;
	status = REJ_CACHED;
	printf ("P_Reject: table from %s\n", cachepath);
	return;
    }
    Z_Free (table);

    clock_gettime (CLOCK_MONOTONIC, &t0);
    job = calloc (1, sizeof(*job));
    if (!job)
	return;
    job->numsectors = numsectors;
    job->numleaves = numsubsectors;
    job->progress = getenv ("RDOOM_REJECTPROGRESS") != NULL;
    status = REJ_BUILDING;
    // workers: RDOOM_REJECTTHREADS, else 3: they run at idle priority,
    // so the game, the scaler's bands and the sound still come first
    {
	const char* t = getenv ("RDOOM_REJECTTHREADS");
	job->threads = t ? atoi (t) : 3;
    }
    job->leafsector = malloc (numsubsectors * sizeof(int));
    job->first = calloc (numsubsectors + 1, sizeof(int));
    job->count = calloc (numsubsectors + 1, sizeof(int));
    job->vis = calloc ((size_t)numsectors * ((numsectors + 7) / 8), 1);
    memset (&P, 0, sizeof(P));
    P.first = calloc (numsubsectors, sizeof(int));
    P.n = calloc (numsubsectors, sizeof(int));
    if (!job->leafsector || !job->first || !job->count || !job->vis
	|| !P.first || !P.n)
    {
	free (P.first);
	free (P.n);
	FreeJob ();
	return;
    }
    for (i = 0; i < numsubsectors; i++)
	job->leafsector[i] = subsectors[i].sector - sectors;
    WalkNode (&P, numnodes - 1, start, 4);
    BuildPortals (job, &P);
    free (P.pts);
    free (P.first);
    free (P.n);
    clock_gettime (CLOCK_MONOTONIC, &t1);
    if (getenv ("RDOOM_REJECTDEBUG"))
	printf ("P_Reject: %d cells, %d portals, set up in %.2f s\n",
		numsubsectors, job->numportals,
		(t1.tv_sec - t0.tv_sec) + (t1.tv_nsec - t0.tv_nsec) / 1e9);

    if (force || (mode && !strcmp (mode, "sync")))
    {
	BuildThread (job);
	P_RejectTicker ();
	return;
    }
    {
	pthread_attr_t	attr;

	// deep chains recurse deeply: a big stack (touched only as used)
	pthread_attr_init (&attr);
	pthread_attr_setstacksize (&attr, 64 << 20);
	job->idle = 1;
	if (pthread_create (&jobthread, &attr, BuildEntry, job) == 0)
	    jobrunning = 1;
	else
	    FreeJob ();
	pthread_attr_destroy (&attr);
    }
}

// each tic: a finished build goes into use (and onto the card)
void P_RejectTicker (void)
{
    if (!job || !__atomic_load_n (&job->done, __ATOMIC_ACQUIRE))
	return;
    if (jobrunning)
    {
	pthread_join (jobthread, NULL);
	jobrunning = 0;
    }
    Install (job);
    // (v1.8 testing: say so on screen, to know when it's in use)
    if (!demoplayback)
        players[consoleplayer].message = "SIGHT TABLE READY";
    {
	long long	rejected = 0;
	int		i;

	for (i = 0; i < needsize; i++)
	    rejected += __builtin_popcount (rejectmatrix[i]);
	printf ("P_Reject: built in %.1f s: %d sectors, %d cells, %d portals, "
		"%.1f%% of pairs rejected, %d floods, %lld clip steps\n",
		job->seconds, job->numsectors, job->numleaves, job->numportals,
		100.0 * rejected / ((double)numsectors * numsectors),
		job->floods, job->clips);
    }
    FreeJob ();
}

//
// RDOOM_REJECTCHECK: P_CheckSight asks this when the table says no
// (`seen`: what the full check found); a "yes" there is a wrong table
//
void P_RejectCheck (int s1, int s2, boolean seen)
{
    if (seen && wrongs++ < 50)
	printf ("P_Reject: WRONG: sector %d can see sector %d (tic %d)\n",
		s1, s2, leveltime);
}

boolean P_RejectChecking (void)
{
    if (checkmode < 0)
	checkmode = getenv ("RDOOM_REJECTCHECK") != NULL;
    return checkmode;
}

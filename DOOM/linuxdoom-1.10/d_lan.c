//
// d_lan.c - RDOOM: network games (v2.0.0), in place of id's 1993 driver.
//
// DOOM's netplay is lockstep: every machine runs the same tics on the same
// ticcmds, so the worlds stay identical. That is kept to the letter. What
// is new is how the ticcmds travel.
//
// id's peers each sent their own ticcmds to every other peer, and each
// decided for itself when another had gone: with three or four players
// the survivors could drop someone at different tics, and their worlds
// parted. Here the host (player 1) collects everyone's ticcmds for a tic
// and sends out the complete set; everyone, the host included, plays
// exactly the sets. Who is in the game is part of each set, so a player
// leaves at the same tic everywhere. On a cable the trip through the host
// takes a fraction of a millisecond. (The host leaving ends the game.)
//
//   rdoom ... -lanhost <players>              player 1
//   rdoom ... -lanjoin <host's address> <player number, from 2>
//   both: [-lanport <port>] [-lansession <number>]
//
// The boot menu's lobby starts every machine with the same WADs and
// options; -skill, -warp, -deathmatch and the rest are the host's, sent to
// everyone at the start (a machine whose WADs or rules differ is refused).
//
// UDP. Everything unacknowledged goes in every packet, so a lost one costs
// at most a few milliseconds, and there's no order to restore. Each packet
// has a checksum and the session's number, and is checked before use: it
// may have come from anywhere.
//
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <stdint.h>

#include "doomdef.h"
#include "doomstat.h"
#include "d_event.h"
#include "d_lan.h"
#include "d_net.h"
#include "g_game.h"
#include "hu_stuff.h"
#include "i_system.h"
#include "m_argv.h"
#include "m_random.h"
#include "p_boom.h"
#include "w_wad.h"

// (as the lobby and DOOM's chat call them, by their colours)
const char* const	lan_names[MAXPLAYERS] = { "GREEN", "INDIGO", "BROWN", "RED" };

boolean		lan_game;

extern ticcmd_t	netcmds[MAXPLAYERS][BACKUPTICS];
extern int	maketic;
extern int	skiptics;
extern int	prndindex;		// m_random.c
extern boolean	autostart;

#define TIC_US	(1000000LL / TICRATE)

//
// Tests: a player who does a bit of everything, the same for the same
// seed (RDOOM_RANDINPUT=<seed>): runs, turns, shoots, opens, respawns
//
void LAN_TestInput (int tic, ticcmd_t* cmd)
{
    static int		on = -1;
    static uint32_t	seed;
    uint32_t		r;

    if (on < 0)
    {
	const char* e = getenv ("RDOOM_RANDINPUT");
	on = e && *e;
	seed = on ? (uint32_t)atoi (e) : 0;
    }
    if (!on)
	return;
    r = (uint32_t)(tic / 18) * 2654435761u ^ seed * 40503u;	// a new mood every half second
    r ^= r >> 15; r *= 2246822519u; r ^= r >> 13;
    cmd->forwardmove = (r & 7) < 5 ? 50 : (r & 7) < 6 ? -50 : 0;
    cmd->sidemove = (r >> 3 & 3) == 0 ? 40 : (r >> 3 & 3) == 1 ? -40 : 0;
    cmd->angleturn = (short)(((int)(r >> 5 & 15) - 8) * 96);
    cmd->buttons = ((r >> 9 & 3) == 0 ? BT_ATTACK : 0) | (tic % 16 == 0 ? BT_USE : 0);
}


#if defined(_WIN32) || defined(__EMSCRIPTEN__)

// No network games in rdoom-sight for Windows or in the browser
boolean LAN_Start (void)
{
    if (M_CheckParm ("-lanhost") || M_CheckParm ("-lanjoin"))
	I_Error ("No network games in this build");
    return false;
}
long long LAN_TimeUS (void) { return I_GetTimeUSPublic (); }
void LAN_MadeTic (int tic, const ticcmd_t* cmd, long long due) {}
void LAN_Update (void) {}
int  LAN_Tics (void) { return 0; }
void LAN_BeginTic (int tic) {}
void LAN_NoteWait (int tic) {}
fixed_t LAN_FracTic (int tic) { return 0; }
short LAN_Check (void) { return 0; }
void LAN_OutOfStep (int player, int tic) {}
void LAN_Leave (void) {}
void LAN_Status (lan_status_t* s) { memset (s, 0, sizeof(*s)); }

#else

#include <arpa/inet.h>
#include <errno.h>
#include <fcntl.h>
#include <netinet/in.h>
#include <poll.h>
#include <pthread.h>
#include <sys/socket.h>
#include <sys/time.h>
#include <time.h>
#include <unistd.h>

#define LAN_PROTO	2
#define LAN_MAGIC	0x4e4c4452u	// "RDLN"
#define LAN_PORT	5029		// (id's DOOMPORT)
#define RING		128		// tics kept; no one is ever near this far apart
#define PERPACKET	16		// tics in a packet at most
#define HEADER		14		// magic, protocol, type, session, checksum
#define MAXPACKET	1024

#define JOIN_MS		90000		// for everyone to load and turn up
#define SILENT_MS	5000		// not a word from someone: the cable, the power
#define STUCK_MS	60000		// there, but not playing: stopped somehow
#define RESEND_US	12000		// a client still waiting asks again
#define REMIND_US	60000		// host: nothing heard to say a set arrived
#define MARGIN_US	3000		// how early a client's ticcmds should reach the host

enum
{
    P_HELLO = 1,	// client: player, game's hash
    P_START,		// host: players, settings
    P_REFUSED,		// host: the client's game isn't the same
    P_CMDS,		// client: sets received; its ticcmds from the first not acknowledged
    P_SETS,		// host: ticcmds received; complete sets from the first not acknowledged
    P_ALIVE,		// both: still here (from a thread: also while loading a level)
    P_BYE		// both: leaving (1: because the games went out of step)
};

static const char	outofstep[] = "THE GAMES WENT OUT OF STEP";

typedef struct
{
    byte	in;			// who's in the game, a bit each
    ticcmd_t	cmd[MAXPLAYERS];
} ticset_t;

typedef struct
{
    struct sockaddr_in	addr;
    boolean		known;
    int			got;		// host: ticcmds received from it: 0..got-1
    int			acked;		// host: sets it has: 0..acked-1
    long long		heard;		// last packet
    long long		sent;
    boolean		behind;		// host: it asked again: sets went missing
    // the ping: each beat carries its time, and the last one heard back
    uint32_t		stamp;		// its last beat's time (its clock)
    long long		stamp_at;	// when that came (ours)
    int			ping, ping_n;	// us: the lowest of the last few beats...
    int			low[2];		// ...(a frame being drawn delays some)
    int			waits;		// a client's host: who it waits for (1..; 0 no one)
} peer_t;

static struct
{
    boolean		host;
    int			sock;
    uint32_t		session;
    int			players;
    int			me;
    byte		in;			// host: who's in the next set
    peer_t		peer[MAXPLAYERS];	// a client knows only [0], the host

    ticset_t		set[RING];
    int			have;			// complete sets: 0..have-1
    ticcmd_t		cmd[MAXPLAYERS][RING];	// host: everyone's; client: [me] its own
    long long		arrived[MAXPLAYERS][RING];
    long long		due[RING], made[RING];	// this machine's tics
    int			margin[MAXPLAYERS];	// host: how early the last set's came (us)
    int			taken;			// client: the host has ticcmds 0..taken-1
    long long		progress;		// when <have> last grew

    // client: its clock against the host's
    long long		offset, offset_want, offset_at, clock;
    int			margin_tic, margin_from, margin_n, margin_min;

    // drawing: how late sets come after their tic falls due
    int			late[2], late_tic;
    double		delay;
    long long		delay_at;

    int			resent;
    volatile int	waits;			// host: who everyone waits for (1..; 0 no one)
    boolean		over, broken;
    pthread_mutex_t	lock;			// the beat thread and the rest: peers, tx
} L = { .sock = -1, .lock = PTHREAD_MUTEX_INITIALIZER };

static const int	NOMARGIN = 1 << 30;

static long long Now (void)
{
    return I_GetTimeUSPublic ();
}

//
// Bytes: little-endian whatever the machine
//
typedef struct { byte b[MAXPACKET]; int n; int at; boolean bad; } packet_t;

static void Put (packet_t* p, uint32_t v, int bytes)
{
    while (bytes--)
    {
	if (p->n < MAXPACKET)
	    p->b[p->n++] = (byte)v;
	v >>= 8;
    }
}

static uint32_t Get (packet_t* p, int bytes)
{
    uint32_t	v = 0;
    int		i;

    if (p->at + bytes > p->n)
    {
	p->bad = true;
	p->at = p->n;
	return 0;
    }
    for (i = 0; i < bytes; i++)
	v |= (uint32_t)p->b[p->at++] << (8 * i);
    return v;
}

static void PutCmd (packet_t* p, const ticcmd_t* c)
{
    Put (p, (byte)c->forwardmove, 1);
    Put (p, (byte)c->sidemove, 1);
    Put (p, (uint16_t)c->angleturn, 2);
    Put (p, (uint16_t)c->consistancy, 2);
    Put (p, c->chatchar, 1);
    Put (p, c->buttons, 1);
}

static ticcmd_t GetCmd (packet_t* p)
{
    ticcmd_t	c;

    c.forwardmove = (signed char)Get (p, 1);
    c.sidemove = (signed char)Get (p, 1);
    c.angleturn = (short)Get (p, 2);
    c.consistancy = (short)Get (p, 2);
    c.chatchar = Get (p, 1);
    c.buttons = Get (p, 1);
    return c;
}

static uint32_t Hash (uint32_t h, const void* data, size_t n)
{
    const byte*	d = data;

    while (n--)
	h = (h ^ *d++) * 16777619u;
    return h;
}

//
// Sending. Tests can spoil the network: RDOOM_LANFAULT=<loss %>,<delay
// ms>,<extra 0..ms> (each packet lost, or held back by the beat thread)
//
#define HELD	256
static struct { long long at; struct sockaddr_in to; int n; byte b[MAXPACKET]; } held[HELD];
static int		fault = -1, fault_loss, fault_delay, fault_jitter;
static uint32_t		fault_rnd;

static uint32_t FaultRnd (void)
{
    fault_rnd = fault_rnd * 1664525u + 1013904223u;
    return fault_rnd >> 12;
}

// (with the lock held)
static void Transmit (const struct sockaddr_in* to, const byte* b, int n)
{
    int		i;

    if (fault > 0)
    {
	if ((int)(FaultRnd () % 100) < fault_loss)
	    return;
	if (fault_delay || fault_jitter)
	{
	    for (i = 0; i < HELD; i++)
		if (!held[i].n)
		{
		    held[i].at = Now () + fault_delay * 1000
			+ (fault_jitter ? FaultRnd () % (fault_jitter * 1000) : 0);
		    held[i].to = *to;
		    held[i].n = n;
		    memcpy (held[i].b, b, n);
		    break;
		}
	    return;
	}
    }
    sendto (L.sock, b, n, MSG_DONTWAIT, (const struct sockaddr *)to, sizeof(*to));
}

static void Begin (packet_t* p, int type)
{
    p->n = p->at = 0;
    p->bad = false;
    Put (p, LAN_MAGIC, 4);
    Put (p, LAN_PROTO, 1);
    Put (p, type, 1);
    Put (p, L.session, 4);
    Put (p, 0, 4);
}

static void Send (int who, packet_t* p)
{
    uint32_t	sum = Hash (2166136261u, p->b, 10);
    int		i;

    sum = Hash (sum, p->b + HEADER, p->n - HEADER);
    for (i = 0; i < 4; i++)
	p->b[10 + i] = (byte)(sum >> (8 * i));
    pthread_mutex_lock (&L.lock);
    if (L.peer[who].known)
	Transmit (&L.peer[who].addr, p->b, p->n);
    pthread_mutex_unlock (&L.lock);
}

static void SendTo (int who, packet_t* p)
{
    Send (who, p);
    L.peer[who].sent = Now ();		// (the beat doesn't count: RESEND_US)
}

//
// The next packet: false when none is waiting (or, wait_ms > 0, comes in
// that time). <when>: its arrival, by the kernel's clock: we may only be
// looking a frame later.
//
static boolean Receive (packet_t* p, struct sockaddr_in* from, long long* when, int wait_ms)
{
    struct pollfd	pf = { L.sock, POLLIN, 0 };

    if (wait_ms)
	poll (&pf, 1, wait_ms);
    for (;;)
    {
	char		control[128];
	struct iovec	iov = { p->b, MAXPACKET };
	struct msghdr	m = { 0 };
	struct cmsghdr*	c;
	uint32_t	sum;
	int		n;

	m.msg_name = from;
	m.msg_namelen = sizeof(*from);
	m.msg_iov = &iov;
	m.msg_iovlen = 1;
	m.msg_control = control;
	m.msg_controllen = sizeof(control);
	n = recvmsg (L.sock, &m, MSG_DONTWAIT);
	if (n < 0)
	{
	    if (errno == EINTR)
		continue;
	    return false;
	}
	*when = Now ();
#ifdef SO_TIMESTAMP
	for (c = CMSG_FIRSTHDR (&m); c; c = CMSG_NXTHDR (&m, c))
	    if (c->cmsg_level == SOL_SOCKET && c->cmsg_type == SCM_TIMESTAMP)
	    {
		struct timeval	tv, now;
		long long	ago;

		memcpy (&tv, CMSG_DATA (c), sizeof(tv));
		gettimeofday (&now, NULL);
		ago = (now.tv_sec - tv.tv_sec) * 1000000LL + now.tv_usec - tv.tv_usec;
		if (ago > 0 && ago < 1000000)
		    *when -= ago;
	    }
#endif
	p->n = n;
	p->at = 0;
	p->bad = false;
	if (n < HEADER || Get (p, 4) != LAN_MAGIC || Get (p, 1) != LAN_PROTO)
	    continue;
	p->at = 6;
	if (Get (p, 4) != L.session)
	    continue;
	sum = Hash (Hash (2166136261u, p->b, 10), p->b + HEADER, n - HEADER);
	if (Get (p, 4) != sum)
	    continue;
	return true;
    }
}

static int From (const struct sockaddr_in* a)
{
    int		i;

    for (i = 0; i < MAXPLAYERS; i++)
	if (L.peer[i].known && L.peer[i].addr.sin_addr.s_addr == a->sin_addr.s_addr
	    && L.peer[i].addr.sin_port == a->sin_port)
	    return i;
    return -1;
}

//
// The beat: a word five times a second whatever DOOM is busy with (a big
// map can take seconds to load), so silence means the other machine or
// the cable is gone.
//
static void* Beat (void* arg)
{
    long long	next = 0;
    int		i;

    for (;;)
    {
	usleep (fault > 0 ? 500 : 50000);
	if (fault > 0)
	{
	    pthread_mutex_lock (&L.lock);
	    for (i = 0; i < HELD; i++)
		if (held[i].n && held[i].at <= Now ())
		{
		    sendto (L.sock, held[i].b, held[i].n, MSG_DONTWAIT,
			    (struct sockaddr *)&held[i].to, sizeof(held[i].to));
		    held[i].n = 0;
		}
	    pthread_mutex_unlock (&L.lock);
	}
	if (Now () >= next)
	{
	    packet_t	p;

	    next = Now () + 200000;
	    for (i = 0; i < MAXPLAYERS; i++)
		if (L.peer[i].known)
		{
		    long long	now, at;
		    uint32_t	stamp;

		    pthread_mutex_lock (&L.lock);
		    stamp = L.peer[i].stamp;
		    at = L.peer[i].stamp_at;
		    pthread_mutex_unlock (&L.lock);
		    now = Now ();
		    Begin (&p, P_ALIVE);
		    Put (&p, (uint32_t)now, 4);
		    Put (&p, stamp, 4);
		    Put (&p, at ? (uint32_t)(now - at) : 0xffffffffu, 4);
		    Put (&p, L.waits, 1);
		    Send (i, &p);
		}
	}
    }
    return NULL;
}

//
// What must be the same on every machine: the WADs' lumps, the rules, the
// options that change the game
//
static uint32_t GameHash (void)
{
    static char*	opts[] = { "-timer", "-frags", "-avg", "-doom95" };
    uint32_t		h = 2166136261u;
    int			i, p;

    for (i = 0; i < numlumps; i++)
    {
	uint32_t	size = lumpinfo[i].size;
	byte		s[4] = { size, size >> 8, size >> 16, size >> 24 };
	char		name[8] = { 0 };
	int		c;

	for (c = 0; c < 8 && lumpinfo[i].name[c]; c++)
	    name[c] = lumpinfo[i].name[c];
	h = Hash (Hash (h, name, 8), s, 4);
    }
    for (i = 0; i <= COMP_TOTAL + 1; i++)
    {
	int	v = i < COMP_TOTAL ? comp[i] : i == COMP_TOTAL ? compatibility_level
			: demo_compatibility;
	byte	s[2] = { v, v >> 8 };

	h = Hash (h, s, 2);
    }
    for (i = 0; i < 10; i++)		// (each episode's rules)
    {
	byte	r = P_GameRules (i);

	h = Hash (h, &r, 1);
    }
    for (i = 0; i < 4; i++)
	if ((p = M_CheckParm (opts[i])))
	{
	    h = Hash (h, opts[i], strlen (opts[i]));
	    if (i < 2 && p < myargc - 1)
		h = Hash (h, myargv[p + 1], strlen (myargv[p + 1]));
	}
    return h;
}

//
// It's over, for a reason worth telling: kept for the boot menu
// (RDOOM_LANRESULT names the file), then DOOM quits
//
static void End (const char* why)
{
    const char*	path = getenv ("RDOOM_LANRESULT");
    FILE*	f;

    if (L.over)
	return;
    L.over = true;
    printf ("LAN: %s\n", why);
    if (path && *path && (f = fopen (path, "w")))
    {
	fprintf (f, "%s\n", why);
	fclose (f);
    }
    I_Quit ();
}

static void SendStart (int who)
{
    packet_t	p;

    Begin (&p, P_START);
    Put (&p, L.players, 1);
    Put (&p, startskill, 1);
    Put (&p, startepisode, 1);
    Put (&p, startmap, 1);
    Put (&p, deathmatch, 1);
    Put (&p, (nomonsters ? 1 : 0) | (respawnparm ? 2 : 0) | (fastparm ? 4 : 0), 1);
    SendTo (who, &p);
}

//
// LAN_Start
//
boolean LAN_Start (void)
{
    int			h = M_CheckParm ("-lanhost");
    int			j = M_CheckParm ("-lanjoin");
    int			p, i, port = LAN_PORT, on = 1, here = 1, told = 0;
    uint32_t		hash;
    long long		give_up, began, next = 0;
    struct sockaddr_in	a;
    pthread_t		t;
    packet_t		pk;
    const char*		e = getenv ("RDOOM_LANFAULT");

    if (!h && !j)
	return false;

    if ((p = M_CheckParm ("-lanport")) && p < myargc - 1)
	port = atoi (myargv[p + 1]);
    if ((p = M_CheckParm ("-lansession")) && p < myargc - 1)
	L.session = strtoul (myargv[p + 1], NULL, 0);
    fault = e && sscanf (e, "%d,%d,%d", &fault_loss, &fault_delay, &fault_jitter) == 3;
    fault_rnd = (uint32_t)Now () ^ getpid ();

    L.sock = socket (AF_INET, SOCK_DGRAM, 0);
    if (L.sock < 0)
	I_Error ("No network: %s", strerror (errno));
    fcntl (L.sock, F_SETFD, FD_CLOEXEC);
#ifdef SO_TIMESTAMP
    setsockopt (L.sock, SOL_SOCKET, SO_TIMESTAMP, &on, sizeof(on));
#endif
    memset (&a, 0, sizeof(a));
    a.sin_family = AF_INET;
    a.sin_addr.s_addr = htonl (INADDR_ANY);

    if (h)
    {
	L.host = true;
	L.players = h < myargc - 1 ? atoi (myargv[h + 1]) : 2;
	if (L.players < 1 || L.players > MAXPLAYERS)
	    I_Error ("-lanhost: 1 to %d players", MAXPLAYERS);
	a.sin_port = htons (port);
	if (bind (L.sock, (struct sockaddr *)&a, sizeof(a)) != 0)
	    I_Error ("Can't host a game: port %d: %s", port, strerror (errno));
    }
    else
    {
	L.me = j < myargc - 2 ? atoi (myargv[j + 2]) - 1 : 0;
	if (L.me < 1 || L.me >= MAXPLAYERS)
	    I_Error ("-lanjoin <address> <player number, from 2>");
	L.peer[0].addr = a;
	L.peer[0].addr.sin_port = htons (port);
	if (inet_pton (AF_INET, myargv[j + 1], &L.peer[0].addr.sin_addr) != 1)
	    I_Error ("-lanjoin: %s isn't an address", myargv[j + 1]);
	L.peer[0].known = true;
	if (bind (L.sock, (struct sockaddr *)&a, sizeof(a)) != 0)	// (any port)
	    I_Error ("No network: %s", strerror (errno));
    }

    hash = GameHash ();
    printf ("LAN: %s, player %d, game %08x\n", L.host ? "hosting" : "joining", L.me + 1, hash);
    if (pthread_create (&t, NULL, Beat, NULL) == 0)
	pthread_detach (t);

    // everyone says hello once loaded; then the host starts them all
    began = Now ();
    give_up = began + JOIN_MS * 1000LL;
    while (!L.host || here < L.players)
    {
	struct sockaddr_in	from;
	long long		when;
	int			type;

	if (Now () > give_up)
	    End (L.host ? "NOT EVERYONE TURNED UP" : "THE HOST DIDN'T ANSWER");
	// (a moment is normal: no screen for that)
	if (Now () > began + 700000)
	{
	    int	who = L.host ? 0 : 1;

	    for (i = 1; L.host && i < L.players; i++)
		who |= !L.peer[i].known << i;
	    if (D_LanWait (who))
		I_Quit ();
	}
	if (!L.host && Now () >= next)
	{
	    next = Now () + 100000;
	    Begin (&pk, P_HELLO);
	    Put (&pk, L.me, 1);
	    Put (&pk, hash, 4);
	    SendTo (0, &pk);
	}
	if (!Receive (&pk, &from, &when, 20))
	    continue;
	type = pk.b[5];
	if (L.host && type == P_HELLO)
	{
	    int		who = Get (&pk, 1);

	    if (Get (&pk, 4) != hash || who < 1 || who >= L.players || pk.bad)
	    {
		peer_t	was = L.peer[MAXPLAYERS - 1];
		boolean	differs = !pk.bad && who >= 1 && who < L.players;

		// (tell it, whoever it is)
		L.peer[MAXPLAYERS - 1].addr = from;
		L.peer[MAXPLAYERS - 1].known = true;
		Begin (&pk, P_REFUSED);
		SendTo (MAXPLAYERS - 1, &pk);
		L.peer[MAXPLAYERS - 1] = was;
		if (differs && !(told & 1 << who))
		    printf ("LAN: player %d's game isn't the same\n", who + 1);
		told |= 1 << (who & 7);
		continue;
	    }
	    if (!L.peer[who].known)
	    {
		pthread_mutex_lock (&L.lock);
		L.peer[who].addr = from;
		L.peer[who].known = true;
		pthread_mutex_unlock (&L.lock);
		here++;
		printf ("LAN: player %d is here (%s)\n", who + 1, inet_ntoa (from.sin_addr));
	    }
	}
	else if (L.host && type == P_BYE && From (&from) > 0)
	    End ("SOMEONE LEFT BEFORE THE START");
	else if (!L.host && From (&from) == 0)
	{
	    if (type == P_REFUSED)
	    {
		printf ("LAN: the host's game isn't the same: its WADs or rules differ\n");
		End ("THE HOST'S GAME ISN'T THE SAME");
	    }
	    if (type == P_BYE)
		End ("THE HOST LEFT THE GAME");
	    if (type == P_START)
	    {
		int	players = Get (&pk, 1), skill = Get (&pk, 1);
		int	episode = Get (&pk, 1), map = Get (&pk, 1);
		int	dm = Get (&pk, 1), flags = Get (&pk, 1);

		if (pk.bad || players <= L.me || players > MAXPLAYERS || skill > sk_nightmare)
		    continue;
		L.players = players;
		startskill = skill;
		startepisode = episode;
		startmap = map;
		deathmatch = dm;
		nomonsters = (flags & 1) != 0;
		respawnparm = (flags & 2) != 0;
		fastparm = (flags & 4) != 0;
		break;
	    }
	}
    }
    if (L.host)
	for (i = 1; i < L.players; i++)
	    SendStart (i);

    L.in = (1 << L.players) - 1;
    for (i = 0; i < MAXPLAYERS; i++)
    {
	L.peer[i].heard = Now ();
	playeringame[i] = i < L.players;
    }
    L.progress = Now ();
    L.margin_min = NOMARGIN;
    consoleplayer = displayplayer = L.me;
    netgame = lan_game = autostart = true;
    return true;
}


//
// The clock. A client's runs in step with the host's, a little ahead, so
// its ticcmds arrive just before the host needs them: any later and
// everyone waits, any earlier and the player's own moves show late. The
// host says how early each one came (Steer).
//
long long LAN_TimeUS (void)
{
    long long	now = Now ();

    if (L.offset > L.offset_want)
    {
	// never backwards: at most a tenth slower
	long long	most = (now - L.offset_at) / 10;

	L.offset -= L.offset - L.offset_want < most ? L.offset - L.offset_want : most;
    }
    else
	L.offset = L.offset_want;
    L.offset_at = now;
    if (now + L.offset > L.clock)
	L.clock = now + L.offset;
    return L.clock;
}

static void Steer (int tic, int margin)
{
    int		err;

    if (tic <= L.margin_tic || tic < L.margin_from)
	return;
    L.margin_tic = tic;
    if (margin < L.margin_min)
	L.margin_min = margin;
    L.margin_n++;
    if (L.margin_n < 24 && !(L.margin_n >= 3 && L.margin_min < 0))
	return;
    err = MARGIN_US - L.margin_min;
    if (err > 0)
    {
	if (err > 10 * TIC_US)
	    err = 10 * TIC_US;
	L.offset_want = L.offset + err;
    }
    else if (err < -2000)
    {
	err = -err;
	// whole tics too early: build none for that long
	if (err > TIC_US + 4000)
	{
	    skiptics += err / TIC_US;
	    err %= TIC_US;
	}
	else
	    L.offset_want = L.offset - err / 4;
    }
    L.margin_n = 0;
    L.margin_min = NOMARGIN;
    L.margin_from = maketic;	// those already on their way don't count
}


void LAN_MadeTic (int tic, const ticcmd_t* cmd, long long due)
{
    L.cmd[L.me][tic % RING] = *cmd;
    L.due[tic % RING] = due;
    L.made[tic % RING] = Now ();
    if (L.host)
	L.peer[0].got = tic + 1;
}

int LAN_Tics (void)
{
    return L.have;
}

//
// Host: a set for each tic everyone's ticcmds are here for
//
static void Assemble (void)
{
    int		i;

    for (;;)
    {
	ticset_t*	s = &L.set[L.have % RING];

	for (i = 0; i < L.players; i++)
	    if ((L.in >> i & 1) && L.peer[i].got <= L.have)
		return;
	memset (s, 0, sizeof(*s));
	s->in = L.in;
	for (i = 0; i < L.players; i++)
	    if (L.in >> i & 1)
	    {
		s->cmd[i] = L.cmd[i][L.have % RING];
		L.margin[i] = (int)(L.made[L.have % RING] - L.arrived[i][L.have % RING]);
	    }
	L.have++;
	L.progress = Now ();
    }
}

static void SendSets (int who)
{
    peer_t*	pr = &L.peer[who];
    packet_t	p;
    int		n = L.have - pr->acked, i, t;

    if (n > PERPACKET)
	n = PERPACKET;
    Begin (&p, P_SETS);
    Put (&p, pr->got, 4);
    Put (&p, L.have - 1, 4);
    Put (&p, (uint32_t)L.margin[who], 4);
    Put (&p, pr->acked, 4);
    Put (&p, n, 1);
    for (t = pr->acked; t < pr->acked + n; t++)
    {
	const ticset_t*	s = &L.set[t % RING];

	Put (&p, s->in, 1);
	for (i = 0; i < MAXPLAYERS; i++)
	    if (s->in >> i & 1)
		PutCmd (&p, &s->cmd[i]);
    }
    SendTo (who, &p);
}

static void SendCmds (void)
{
    packet_t	p;
    int		n = maketic - L.taken, t;

    if (n > PERPACKET)
	n = PERPACKET;
    Begin (&p, P_CMDS);
    Put (&p, L.have, 4);
    Put (&p, L.taken, 4);
    Put (&p, n, 1);
    for (t = L.taken; t < L.taken + n; t++)
	PutCmd (&p, &L.cmd[L.me][t % RING]);
    SendTo (0, &p);
}

static void Drop (int who, const char* why)
{
    if (!(L.in >> who & 1))
	return;
    printf ("LAN: player %d is out at tic %d: %s\n", who + 1, L.have, why);
    L.in &= ~(1 << who);
    pthread_mutex_lock (&L.lock);
    L.peer[who].known = false;
    pthread_mutex_unlock (&L.lock);
}

static void Take (packet_t* p, int who, long long when)
{
    int		type = p->b[5], first, n, i, t;

    L.peer[who].heard = Now ();
    switch (type)
    {
      case P_HELLO:	// it missed the start
	if (L.host)
	    SendStart (who);
	break;

      case P_ALIVE:
	{
	    uint32_t	stamp = Get (p, 4), echo = Get (p, 4), held = Get (p, 4);
	    int		waits = Get (p, 1), ping = (int)((uint32_t)when - echo - held);
	    peer_t*	pr = &L.peer[who];

	    if (p->bad)
		break;
	    pthread_mutex_lock (&L.lock);
	    pr->stamp = stamp;
	    pr->stamp_at = when;
	    pthread_mutex_unlock (&L.lock);
	    pr->waits = waits;
	    if (held != 0xffffffffu && ping >= 0 && ping < 5000000)
	    {
		if (pr->ping_n++ % 5 == 0)
		{
		    pr->low[1] = pr->ping_n > 1 ? pr->low[0] : ping;
		    pr->low[0] = ping;
		}
		if (ping < pr->low[0])
		    pr->low[0] = ping;
		pr->ping = pr->low[0] < pr->low[1] ? pr->low[0] : pr->low[1];
	    }
	}
	break;

      case P_BYE:
	if (Get (p, 1) == 1 && !p->bad)
	{
	    L.broken = true;		// (pass it on)
	    End (outofstep);
	}
	else if (L.host)
	    Drop (who, "left");
	else
	    End ("THE HOST LEFT THE GAME");
	break;

      case P_CMDS:
	if (!L.host)
	    break;
	i = (int)Get (p, 4);
	first = (int)Get (p, 4);
	n = Get (p, 1);
	if (p->bad || n > PERPACKET || p->n - p->at != n * 8 || first < 0
	    || first > L.peer[who].got || i < 0 || i > L.have)
	    break;
	if (i > L.peer[who].acked)
	    L.peer[who].acked = i;
	if (i < L.have && first + n <= L.peer[who].got)
	    L.peer[who].behind = true;	// (nothing new to say, and waiting)
	for (t = first; t < first + n; t++)
	{
	    ticcmd_t	c = GetCmd (p);

	    // (no further ahead than the ring holds)
	    if (t == L.peer[who].got && t < L.have + RING - PERPACKET)
	    {
		L.cmd[who][t % RING] = c;
		L.arrived[who][t % RING] = when;
		L.peer[who].got++;
	    }
	}
	break;

      case P_SETS:
	if (L.host)
	    break;
	{
	    int	taken = (int)Get (p, 4);
	    int	mtic = (int)Get (p, 4);
	    int	margin = (int)Get (p, 4);

	    first = (int)Get (p, 4);
	    n = Get (p, 1);
	    if (p->bad || n > PERPACKET || first < 0 || first > L.have
		|| taken < 0 || taken > maketic)
		break;
	    if (taken > L.taken)
		L.taken = taken;
	    for (t = first; t < first + n; t++)
	    {
		ticset_t	s;

		memset (&s, 0, sizeof(s));
		s.in = Get (p, 1);
		for (i = 0; i < MAXPLAYERS; i++)
		    if (s.in >> i & 1)
			s.cmd[i] = GetCmd (p);
		if (p->bad)
		    break;
		if (t == L.have && t < gametic + RING - PERPACKET)
		{
		    L.set[t % RING] = s;
		    L.have++;
		    L.progress = Now ();
		}
	    }
	    Steer (mtic, margin);
	}
	break;
    }
}

void LAN_Update (void)
{
    static int		sent_make;
    static int		sent_have[MAXPLAYERS];
    packet_t		p;
    struct sockaddr_in	from;
    long long		when, now;
    int			i, who;

    if (L.over)
	return;
    while (Receive (&p, &from, &when, 0))
	if ((who = From (&from)) >= 0)
	{
	    Take (&p, who, when);
	    if (L.over)
		return;
	}
    now = Now ();

    if (L.host)
    {
	for (i = 1; i < L.players; i++)
	{
	    if (!(L.in >> i & 1))
		continue;
	    if (now - L.peer[i].heard > SILENT_MS * 1000LL)
		Drop (i, "no word from it");
	    else if (L.peer[i].got <= L.have && L.peer[0].got > L.have
		     && now - L.progress > STUCK_MS * 1000LL)
		Drop (i, "it stopped playing");
	}
	Assemble ();
	{
	    int	who = 0;

	    if (maketic > L.have && now - L.progress > 300000)
		for (i = 1; i < L.players; i++)
		    if ((L.in >> i & 1) && L.peer[i].got <= L.have)
			who = i + 1;
	    L.waits = who;
	}
	for (i = 1; i < L.players; i++)
	    if (L.in >> i & 1)
	    {
		boolean	fresh = L.have > sent_have[i];

		if (fresh || L.peer[i].behind
		    || (L.have > L.peer[i].acked && now - L.peer[i].sent > REMIND_US))
		{
		    L.peer[i].behind = false;
		    L.resent += !fresh;
		    sent_have[i] = L.have;
		    SendSets (i);
		}
	    }
    }
    else
    {
	boolean	fresh = maketic > sent_make;

	if (now - L.peer[0].heard > SILENT_MS * 1000LL)
	    End ("LOST THE CONNECTION TO THE HOST");
	else if (fresh || (maketic > L.have && now - L.peer[0].sent > RESEND_US))
	{
	    L.resent += !fresh;
	    sent_make = maketic;
	    SendCmds ();
	}
    }
}


//
// A tic is about to run
//
void LAN_BeginTic (int tic)
{
    const ticset_t*	s = &L.set[tic % RING];
    const char*		e;
    int			i;

    // (tests: RDOOM_LANBREAK=<tic>, a machine that goes wrong there; -1:
    // one that doesn't mind if another does; RDOOM_LANEXIT=<tic>, on every
    // machine: the level is done)
    if (!(tic % 50) && (e = getenv ("RDOOM_LANBREAK")) && atoi (e) == tic)
	P_Random ();
    if (!(tic % 50) && tic && (e = getenv ("RDOOM_LANEXIT")) && atoi (e) == tic)
	G_ExitLevel ();

    for (i = 0; i < MAXPLAYERS; i++)
    {
	netcmds[i][tic % BACKUPTICS] = s->cmd[i];
	if (playeringame[i] && !(s->in >> i & 1))
	{
	    static char	msg[40];

	    playeringame[i] = false;
	    sprintf (msg, "%s LEFT THE GAME", lan_names[i]);
	    HU_Notice (msg);
	    if (demorecording)
		G_CheckDemoStatus ();
	    if (i == consoleplayer)
		End ("LOST THE CONNECTION TO THE GAME");
	}
    }
}

//
// 16 bits of the world, sent with every ticcmd (its consistancy field) and
// compared on every machine 12 tics later (G_Ticker)
//
short LAN_Check (void)
{
    int		v[2 + MAXPLAYERS * 8], n = 0, i;
    uint32_t	h;

    memset (v, 0, sizeof(v));
    v[n++] = prndindex;
    v[n++] = leveltime;
    for (i = 0; i < MAXPLAYERS; i++)
	if (playeringame[i] && players[i].mo)
	{
	    const mobj_t*	m = players[i].mo;

	    v[n++] = m->x; v[n++] = m->y; v[n++] = m->z; v[n++] = m->angle;
	    v[n++] = m->momx; v[n++] = m->momy; v[n++] = m->health;
	    v[n++] = players[i].killcount;
	}
    h = Hash (2166136261u, v, sizeof(v));
    return (short)(h ^ h >> 16);
}

void LAN_OutOfStep (int player, int tic)
{
    const char*	e = getenv ("RDOOM_LANBREAK");

    if (e && atoi (e) < 0)
	return;			// (tests: play on regardless)
    printf ("LAN: player %d's game went out of step before tic %d\n", player + 1, tic);
    L.broken = true;
    End (outofstep);
}


//
// Drawing between tics. A tic's set comes some time after the tic fell due
// (on a client: the lead its clock has, and the trip), and only a frame
// that found it missing had to do without. The world is drawn that much
// behind the clock, so it moves evenly instead of stopping short and
// jumping.
//
void LAN_NoteWait (int tic)
{
    int		late;

    if (tic >= maketic)
	return;			// (not even due)
    late = (int)(Now () - L.due[tic % RING]);
    if (late > TIC_US * 3)
	late = TIC_US * 3;	// (a stall: nothing to smooth)
    if (late > L.late[0])
	L.late[0] = late;
}

fixed_t LAN_FracTic (int tic)
{
    long long	now = Now (), f;
    double	most = (now - L.delay_at) * 0.03, want;

    L.delay_at = now;
    if (tic - L.late_tic >= TICRATE)
    {
	L.late_tic = tic;
	L.late[1] = L.late[0];
	L.late[0] = 0;
    }
    want = L.late[0] > L.late[1] ? L.late[0] : L.late[1];
    if (want)
	want += 500;
    L.delay += want - L.delay > most ? most : want - L.delay < -most ? -most : want - L.delay;

    f = (now - (long long)L.delay - L.due[tic % RING]) * FRACUNIT / TIC_US;
    return f < 0 ? 0 : f >= FRACUNIT ? FRACUNIT - 1 : (fixed_t)f;
}

void LAN_Status (lan_status_t* s)
{
    int		i, t = L.have;

    memset (s, 0, sizeof(*s));
    s->waiting_for = -1;
    s->ping_us = -1;
    for (i = 0; i < MAXPLAYERS; i++)
	if (L.peer[i].known && L.peer[i].ping_n && L.peer[i].ping > s->ping_us)
	    s->ping_us = L.peer[i].ping;
    s->delay_us = (int)L.delay;
    s->resent = L.resent;
    if (maketic <= t)
	return;
    s->waiting_ms = (int)((Now () - L.progress) / 1000);
    if (L.host)
    {
	for (i = 1; i < L.players; i++)
	    if ((L.in >> i & 1) && L.peer[i].got <= t)
		s->waiting_for = i;
    }
    else	// the host, or whom it's waiting for itself
	s->waiting_for = L.peer[0].waits && L.peer[0].waits <= MAXPLAYERS
			 && L.peer[0].waits != L.me + 1 ? L.peer[0].waits - 1 : 0;
}

void LAN_Leave (void)
{
    packet_t	p;
    int		i, n;

    if (L.sock < 0)
	return;
    if (lan_game)
	printf ("LAN: %d tics, %d resent, drawn %.1f ms behind\n", L.have, L.resent,
		L.delay / 1000);
    Begin (&p, P_BYE);
    Put (&p, L.broken, 1);
    for (n = 0; n < 4; n++)
    {
	for (i = 0; i < MAXPLAYERS; i++)
	    if (L.peer[i].known)
		SendTo (i, &p);
	usleep (fault > 0 ? 20000 : 3000);
    }
}

#endif

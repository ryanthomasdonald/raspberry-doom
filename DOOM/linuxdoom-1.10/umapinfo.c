//
// umapinfo.c - RDOOM: UMAPINFO (see umapinfo.h).
//
// Written for Raspberry DOOM from the UMAPINFO specification:
//
//   map E6M1
//   {
//       levelname = "Cursed Darkness"
//       next = "E6M2"
//       intertext = "line one", "line two"
//       episode = "M_EPI6", "SIGIL II", "S"
//       bossaction = BaronOfHell, 23, 666
//   }
//
// Keys are case-insensitive; values are quoted strings, numbers or words
// (true, false, clear), several separated by commas. Unknown keys are
// skipped with a note. A syntax error stops that lump, keeping what was
// read before it.
//

#include <ctype.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <strings.h>

#include "doomdef.h"
#include "doomstat.h"
#include "i_system.h"
#include "info.h"
#include "w_wad.h"
#include "z_zone.h"

#include "umapinfo.h"


umi_episode_t	umi_episodes[UMI_MAXEPISODES];
int		umi_numepisodes;
int		umi_episodes_cleared;

static umi_map_t*	umi_maps;
static int		umi_nummaps, umi_maxmaps;


//
// Tokens
//
enum { T_END, T_STRING, T_WORD, T_SYMBOL };

typedef struct
{
    const char*	p;
    const char*	end;
    const char*	source;
    int		line;
    int		type;
    char	text[1024];
} umi_lex_t;

static int UMI_Next (umi_lex_t *x)
{
    int		n = 0;

    for (;;)
    {
	while (x->p < x->end && isspace ((unsigned char) *x->p))
	{
	    if (*x->p == '\n')
		x->line++;
	    x->p++;
	}
	if (x->p + 1 < x->end && x->p[0] == '/' && x->p[1] == '/')
	{
	    while (x->p < x->end && *x->p != '\n')
		x->p++;
	    continue;
	}
	if (x->p + 1 < x->end && x->p[0] == '/' && x->p[1] == '*')
	{
	    x->p += 2;
	    while (x->p + 1 < x->end && !(x->p[0] == '*' && x->p[1] == '/'))
	    {
		if (*x->p == '\n')
		    x->line++;
		x->p++;
	    }
	    x->p = x->p + 2 < x->end ? x->p + 2 : x->end;
	    continue;
	}
	break;
    }
    x->text[0] = 0;
    if (x->p >= x->end)
	return x->type = T_END;
    if (*x->p == '"')
    {
	x->p++;
	while (x->p < x->end && *x->p != '"')
	{
	    char c = *x->p++;
	    if (c == '\\' && x->p < x->end)
	    {
		c = *x->p++;
		if (c == 'n')
		    c = '\n';
	    }
	    if (c == '\n')
		x->line++;
	    if (c != '\r' && n < (int) sizeof(x->text) - 1)
		x->text[n++] = c;
	}
	if (x->p < x->end)
	    x->p++;
	x->text[n] = 0;
	return x->type = T_STRING;
    }
    if (strchr ("{}=,", *x->p))
    {
	x->text[0] = *x->p++;
	x->text[1] = 0;
	return x->type = T_SYMBOL;
    }
    while (x->p < x->end && !isspace ((unsigned char) *x->p)
	   && !strchr ("{}=,\"", *x->p))
    {
	if (n < (int) sizeof(x->text) - 1)
	    x->text[n++] = *x->p;
	x->p++;
    }
    x->text[n] = 0;
    return x->type = T_WORD;
}

static boolean UMI_Is (umi_lex_t *x, const char *sym)
{
    return x->type == T_SYMBOL && !strcmp (x->text, sym);
}


//
// Values
//
#define MAXVALUES	64

typedef struct
{
    int		n;
    int		type[MAXVALUES];
    char*	text[MAXVALUES];
} umi_values_t;

static void UMI_FreeValues (umi_values_t *v)
{
    for (int i = 0; i < v->n; i++)
	free (v->text[i]);
    v->n = 0;
}

// the values after '=' (x is on the first); leaves x on the next token
static boolean UMI_Values (umi_lex_t *x, umi_values_t *v)
{
    v->n = 0;
    for (;;)
    {
	if (x->type != T_STRING && x->type != T_WORD)
	    return false;
	if (v->n < MAXVALUES)
	{
	    v->type[v->n] = x->type;
	    v->text[v->n] = strdup (x->text);
	    v->n++;
	}
	UMI_Next (x);
	if (!UMI_Is (x, ","))
	    return true;
	UMI_Next (x);
    }
}

static void UMI_Lump (char dst[9], const char *s)
{
    int		i;

    for (i = 0; i < 8 && s[i]; i++)
	dst[i] = toupper ((unsigned char) s[i]);
    dst[i] = 0;
}

static boolean UMI_Bool (const umi_values_t *v)
{
    return v->n && (!strcasecmp (v->text[0], "true") || atoi (v->text[0]));
}

static boolean UMI_Clear (const umi_values_t *v)
{
    return v->n == 1 && v->type[0] == T_WORD && !strcasecmp (v->text[0], "clear");
}

// ZDoom actor class names of DOOM's monsters, as bossaction uses them
static const struct { const char *name; int type; } umi_actors[] = {
    {"DoomPlayer", MT_PLAYER}, {"ZombieMan", MT_POSSESSED},
    {"ShotgunGuy", MT_SHOTGUY}, {"Archvile", MT_VILE}, {"Revenant", MT_UNDEAD},
    {"Fatso", MT_FATSO}, {"ChaingunGuy", MT_CHAINGUY}, {"DoomImp", MT_TROOP},
    {"Demon", MT_SERGEANT}, {"Spectre", MT_SHADOWS}, {"Cacodemon", MT_HEAD},
    {"BaronOfHell", MT_BRUISER}, {"HellKnight", MT_KNIGHT},
    {"LostSoul", MT_SKULL}, {"SpiderMastermind", MT_SPIDER},
    {"Arachnotron", MT_BABY}, {"Cyberdemon", MT_CYBORG},
    {"PainElemental", MT_PAIN}, {"WolfensteinSS", MT_WOLFSS},
    {"CommanderKeen", MT_KEEN}, {"BossBrain", MT_BOSSBRAIN},
    {"BossEye", MT_BOSSSPIT}, {"BossTarget", MT_BOSSTARGET},
};

static char *UMI_JoinLines (const umi_values_t *v)
{
    int		len = 1, i;
    char*	s;

    for (i = 0; i < v->n; i++)
	len += strlen (v->text[i]) + 1;
    s = malloc (len);
    if (!s)
	I_Error ("UMAPINFO: out of memory");
    s[0] = 0;
    for (i = 0; i < v->n; i++)
    {
	if (i)
	    strcat (s, "\n");
	strcat (s, v->text[i]);
    }
    return s;
}

static void UMI_Note (umi_lex_t *x, const char *what, const char *s)
{
    printf ("UMAPINFO: %s line %d: %s %s\n", x->source, x->line, what, s);
}

static void UMI_Key (umi_lex_t *x, umi_map_t *m, const char *key, umi_values_t *v)
{
    const char *s = v->n ? v->text[0] : "";
    int		i;

#define LUMPKEY(k, f)	if (!strcasecmp (key, k)) { UMI_Lump (m->f, s); return; }
    LUMPKEY("levelpic", levelpic)
    LUMPKEY("music", music)
    LUMPKEY("skytexture", skytexture)
    LUMPKEY("next", next)
    LUMPKEY("nextsecret", nextsecret)
    LUMPKEY("enterpic", enterpic)
    LUMPKEY("exitpic", exitpic)
    LUMPKEY("endpic", endpic)
    LUMPKEY("interbackdrop", interbackdrop)
    LUMPKEY("intermusic", intermusic)
#undef LUMPKEY

    if (!strcasecmp (key, "levelname"))
    {
	free (m->levelname);
	m->levelname = strdup (s);
    }
    else if (!strcasecmp (key, "label"))
    {
	free (m->label);
	m->label = NULL;
	m->nolabel = UMI_Clear (v);
	if (!m->nolabel)
	    m->label = strdup (s);
    }
    else if (!strcasecmp (key, "author"))
    {
	free (m->author);
	m->author = strdup (s);
    }
    else if (!strcasecmp (key, "intertext") || !strcasecmp (key, "intertextsecret"))
    {
	char **t = !strcasecmp (key, "intertext") ? &m->intertext : &m->intertextsecret;
	free (*t);
	*t = UMI_Clear (v) ? strdup ("") : UMI_JoinLines (v);
    }
    else if (!strcasecmp (key, "partime"))
	m->partime = atoi (s);
    else if (!strcasecmp (key, "nointermission"))
	m->nointermission = UMI_Bool (v);
    else if (!strcasecmp (key, "endgame"))
	m->endgame = UMI_Bool (v);
    else if (!strcasecmp (key, "endbunny"))
	m->endbunny = UMI_Bool (v);
    else if (!strcasecmp (key, "endcast"))
	m->endcast = UMI_Bool (v);
    else if (!strcasecmp (key, "episode"))
    {
	if (UMI_Clear (v))
	{
	    umi_numepisodes = 0;
	    umi_episodes_cleared = 1;
	}
	else if (v->n >= 2 && umi_numepisodes < UMI_MAXEPISODES)
	{
	    umi_episode_t *e = &umi_episodes[umi_numepisodes++];
	    UMI_Lump (e->pic, v->text[0]);
	    snprintf (e->name, sizeof(e->name), "%s", v->text[1]);
	    e->key = v->n >= 3 ? tolower ((unsigned char) v->text[2][0]) : 0;
	    memcpy (e->map, m->mapname, 9);
	}
    }
    else if (!strcasecmp (key, "bossaction"))
    {
	if (UMI_Clear (v))
	    m->numboss = 0;
	else if (v->n == 3)
	{
	    for (i = 0; i < (int) (sizeof(umi_actors) / sizeof(*umi_actors)); i++)
		if (!strcasecmp (s, umi_actors[i].name))
		    break;
	    if (i == (int) (sizeof(umi_actors) / sizeof(*umi_actors)))
		UMI_Note (x, "bossaction: unknown monster", s);
	    else
	    {
		if (m->numboss < 0)
		    m->numboss = 0;
		if (m->numboss < UMI_MAXBOSS)
		{
		    m->boss[m->numboss].type = umi_actors[i].type;
		    m->boss[m->numboss].special = atoi (v->text[1]);
		    m->boss[m->numboss].tag = atoi (v->text[2]);
		    m->numboss++;
		}
	    }
	}
    }
    else
	UMI_Note (x, "unknown key (skipped):", key);
}

static void UMI_FreeMap (umi_map_t *m)
{
    free (m->levelname);
    free (m->label);
    free (m->author);
    free (m->intertext);
    free (m->intertextsecret);
}

static void UMI_Store (umi_map_t *m)
{
    int		i;

    for (i = 0; i < umi_nummaps; i++)
	if (!strcmp (umi_maps[i].mapname, m->mapname))
	{
	    UMI_FreeMap (&umi_maps[i]);
	    umi_maps[i] = *m;
	    return;
	}
    if (umi_nummaps == umi_maxmaps)
    {
	umi_maxmaps = umi_maxmaps ? umi_maxmaps * 2 : 32;
	umi_maps = realloc (umi_maps, umi_maxmaps * sizeof(*umi_maps));
	if (!umi_maps)
	    I_Error ("UMAPINFO: out of memory");
    }
    umi_maps[umi_nummaps++] = *m;
}

void UMI_Parse (const char *text, int len, const char *source)
{
    umi_lex_t	x;
    umi_values_t v = { 0 };
    char	key[64];

    memset (&x, 0, sizeof(x));
    x.p = text;
    x.end = text + len;
    x.source = source;
    x.line = 1;

    UMI_Next (&x);
    while (x.type != T_END)
    {
	umi_map_t m;
	int ep, mp;

	if (x.type != T_WORD || strcasecmp (x.text, "map"))
	{
	    UMI_Note (&x, "expected 'map', got", x.text);
	    return;
	}
	UMI_Next (&x);
	memset (&m, 0, sizeof(m));
	m.endgame = -1;
	m.numboss = -1;
	UMI_Lump (m.mapname, x.text);
	if ((x.type != T_WORD && x.type != T_STRING)
	    || !UMI_MapNumbers (m.mapname, &ep, &mp))
	{
	    UMI_Note (&x, "not a map name:", x.text);
	    return;
	}
	UMI_Next (&x);
	if (!UMI_Is (&x, "{"))
	{
	    UMI_Note (&x, "expected '{' after", m.mapname);
	    return;
	}
	UMI_Next (&x);
	while (!UMI_Is (&x, "}"))
	{
	    if (x.type != T_WORD)
	    {
		UMI_Note (&x, "expected a key, got", x.text);
		UMI_FreeMap (&m);
		return;
	    }
	    snprintf (key, sizeof(key), "%.*s", (int)sizeof(key) - 1, x.text);
	    UMI_Next (&x);
	    if (!UMI_Is (&x, "="))
	    {
		UMI_Note (&x, "expected '=' after", key);
		UMI_FreeMap (&m);
		return;
	    }
	    UMI_Next (&x);
	    if (!UMI_Values (&x, &v))
	    {
		UMI_Note (&x, "bad value for", key);
		UMI_FreeValues (&v);
		UMI_FreeMap (&m);
		return;
	    }
	    UMI_Key (&x, &m, key, &v);
	    UMI_FreeValues (&v);
	}
	UMI_Next (&x);
	UMI_Store (&m);
    }
}

int UMI_MapNumbers (const char *name, int *episode, int *map)
{
    char	n[9];

    UMI_Lump (n, name);
    if (n[0] == 'E' && isdigit ((unsigned char) n[1]) && n[2] == 'M'
	&& isdigit ((unsigned char) n[3]) && !n[4])
    {
	*episode = n[1] - '0';
	*map = n[3] - '0';
	return *episode >= 1 && *map >= 1;
    }
    if (!strncmp (n, "MAP", 3) && isdigit ((unsigned char) n[3])
	&& isdigit ((unsigned char) n[4]) && !n[5])
    {
	*episode = 1;
	*map = (n[3] - '0') * 10 + n[4] - '0';
	return *map >= 1;
    }
    return 0;
}

umi_map_t* UMI_Find (const char *mapname)
{
    char	n[9];
    int		i;

    UMI_Lump (n, mapname);
    for (i = 0; i < umi_nummaps; i++)
	if (!strcmp (umi_maps[i].mapname, n))
	    return &umi_maps[i];
    return NULL;
}

umi_map_t* UMI_Current (int episode, int map)
{
    char	n[9];

    if (!umi_nummaps)
	return NULL;
    if (gamemode == commercial)
	snprintf (n, sizeof(n), "MAP%02d", map);
    else
	snprintf (n, sizeof(n), "E%dM%d", episode, map);
    return UMI_Find (n);
}

int UMI_IsEnding (const umi_map_t *m)
{
    return m && ((m->endpic[0] && strcmp (m->endpic, "-")) || m->endgame == 1
		 || m->endbunny || m->endcast);
}

void UMI_Init (void)
{
    int		i;

    for (i = 0; i < numlumps; i++)
    {
	char	src[32];
	char*	text;

	if (strncasecmp (lumpinfo[i].name, "UMAPINFO", 8))
	    continue;
	text = W_CacheLumpNum (i, PU_STATIC);
	snprintf (src, sizeof(src), "lump %d", i);
	UMI_Parse (text, W_LumpLength (i), src);
	Z_Free (text);
    }
    if (umi_nummaps)
	printf ("UMAPINFO: %d map%s, %d episode%s\n", umi_nummaps,
		umi_nummaps == 1 ? "" : "s", umi_numepisodes,
		umi_numepisodes == 1 ? "" : "s");
}

//
// umapinfo.h - RDOOM: UMAPINFO (v1.6.0), the map-information lump modern
// ports share (spec revision 2.2): per map its name, music, sky, exits,
// par time, intermission pictures, story text and ending, and new
// episode-menu entries. Every WAD's UMAPINFO is read, in load order; a
// later entry for the same map replaces the earlier one.
//
#ifndef __UMAPINFO__
#define __UMAPINFO__

#define UMI_MAXBOSS	16

typedef struct
{
    int		type;		// mobjtype_t (from the DoomEd thing type)
    int		special;
    int		tag;
} umi_boss_t;

typedef struct
{
    char	mapname[9];
    char*	levelname;	// NULL: not given
    char*	label;		// NULL: the map's lump name
    int		nolabel;	// "label = clear"
    char*	author;
    char	levelpic[9];
    char	music[9];
    char	skytexture[9];
    char	next[9];
    char	nextsecret[9];
    char	enterpic[9];
    char	exitpic[9];
    char	endpic[9];
    char	interbackdrop[9];
    char	intermusic[9];
    char*	intertext;	// NULL: none; "" after "clear"
    char*	intertextsecret;
    int		partime;	// seconds, 0: not given
    int		nointermission;
    int		endgame;	// -1 not given, 0 false, 1 true
    int		endbunny;
    int		endcast;
    int		numboss;	// -1: not given; 0: "clear"
    umi_boss_t	boss[UMI_MAXBOSS];
} umi_map_t;

typedef struct
{
    char	pic[9];
    char	name[33];
    int		key;
    char	map[9];		// where it starts
} umi_episode_t;

#define UMI_MAXEPISODES	8

extern umi_episode_t	umi_episodes[UMI_MAXEPISODES];
extern int		umi_numepisodes;
extern int		umi_episodes_cleared;	// "episode = clear" was seen

// read every UMAPINFO lump (after W_Init)
void		UMI_Init (void);

// parse one lump's text (exported for the parser tests)
void		UMI_Parse (const char *text, int len, const char *source);

// the entry for a map lump name ("E6M1", "MAP07"), or NULL
umi_map_t*	UMI_Find (const char *mapname);

// the entry for the current game's episode/map, or NULL
umi_map_t*	UMI_Current (int episode, int map);

// a map lump name to episode and map (E6M1 -> 6,1; MAP07 -> 1,7);
// false if not a map name this game uses
int		UMI_MapNumbers (const char *name, int *episode, int *map);

// the map ends the game (endpic, endgame, endbunny or endcast given)
int		UMI_IsEnding (const umi_map_t *m);

#endif

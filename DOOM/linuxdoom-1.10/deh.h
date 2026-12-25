//
// deh.h - RDOOM: DEHACKED and BEX patches (v1.6.0).
//
// Read from every WAD's DEHACKED lump (in load order) and then from each
// -deh file. Supported: Thing, Frame, Pointer, Weapon, Ammo, Misc and Text
// blocks (DeHackEd 3.0, "Patch format = 6"), and BEX's [STRINGS], [PARS],
// [CODEPTR] (DOOM's own code pointers), [SPRITES], [SOUNDS], [MUSIC].
// Sound, Sprite and Cheat blocks and MBF additions are skipped with a note.
//
// An add-on that only adds episodes to The Ultimate Doom (all its maps in
// episodes 5 and up, like SIGIL II) gets its Thing/Frame/Pointer/Weapon/
// Ammo/Misc changes in its own episodes only, so the base game plays as
// before (SIGIL II's 9000-HP Spider Mastermind is E6M8's, not E3M8's).
// Text, names and pars apply everywhere.
//
#ifndef __DEH__
#define __DEH__

// apply every patch (after W_Init, before R_Init)
void	DEH_Init (void);

// the tables for this episode (from G_DoLoadLevel)
void	DEH_SetEpisode (int episode);

// the rules the patches need in this episode (0: what applies everywhere)
int	DEH_Rules (int episode);

// the episodes (a bit each) of a WAD that only adds some, else 0
int	DEH_WadScope (int handle);

// a printed string, replaced if a patch replaced it
char*	DEH_String (const char *s);

// a par time from a patch in seconds, or -1 (episode 0: DOOM II's MAPxx)
int	DEH_Par (int episode, int map);

// parse one patch (exported for the parser tests); scope 0 = everywhere,
// else a bit per episode
void	DEH_Parse (const char *text, int len, const char *source, int scope);

// "Misc" values (DOOM's own numbers unless patched)
extern int deh_initial_health;
extern int deh_initial_bullets;
extern int deh_max_health;		// health bonus / soulsphere cap
extern int deh_max_armor;		// armor bonus cap
extern int deh_green_armor_class;
extern int deh_blue_armor_class;
extern int deh_max_soulsphere;
extern int deh_soulsphere_health;
extern int deh_megasphere_health;
extern int deh_god_mode_health;
extern int deh_idfa_armor;
extern int deh_idfa_armor_class;
extern int deh_idkfa_armor;
extern int deh_idkfa_armor_class;
extern int deh_bfg_cells_per_shot;
extern int deh_monsters_infight;	// RDOOM: MBF's Misc "Monsters Infight" (-1 unset)

#endif

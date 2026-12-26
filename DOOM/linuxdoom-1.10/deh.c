//
// deh.c - RDOOM: DEHACKED and BEX patches (see deh.h).
//
// Written for Raspberry DOOM from the DeHackEd 3.0 and BEX formats as
// add-ons use them. A patch is text: blocks headed "Thing 12 (Imp)",
// "Frame 5", "Text 4 5" ... with "Field = value" lines, or BEX sections
// "[STRINGS]" with "MNEMONIC = text" lines. Unknown lines are skipped:
// a patch for a richer port still gets what DOOM can do.
//

#define _GNU_SOURCE
#include <ctype.h>
#include <stddef.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <strings.h>

#include "doomdef.h"
#include "i_system.h"
#include "doomstat.h"
#include "dstrings.h"
#include "d_items.h"
#include "info.h"
#include "sounds.h"
#include "m_argv.h"
#include "m_misc.h"
#include "w_wad.h"
#include "z_zone.h"
#include "p_local.h"

#include "deh.h"


int deh_initial_health = 100;
int deh_initial_bullets = 50;
int deh_max_health = 200;
int deh_max_armor = 200;
int deh_green_armor_class = 1;
int deh_blue_armor_class = 2;
int deh_max_soulsphere = 200;
int deh_soulsphere_health = 100;
int deh_megasphere_health = 200;
int deh_god_mode_health = 100;
int deh_idfa_armor = 200;
int deh_idfa_armor_class = 2;
int deh_idkfa_armor = 200;
int deh_idkfa_armor_class = 2;
int deh_bfg_cells_per_shot = 40;


//
// Code pointers: DOOM's own, by name (BEX [CODEPTR]) and as they were
// at startup (DeHackEd "Pointer" blocks copy another frame's original)
//
#define DEH_ACTIONS(X) \
    X(Light0) X(WeaponReady) X(Lower) X(Raise) X(Punch) X(ReFire) \
    X(FirePistol) X(Light1) X(FireShotgun) X(Light2) X(FireShotgun2) \
    X(CheckReload) X(OpenShotgun2) X(LoadShotgun2) X(CloseShotgun2) \
    X(FireCGun) X(GunFlash) X(FireMissile) X(Saw) X(FirePlasma) \
    X(BFGsound) X(FireBFG) X(BFGSpray) X(Explode) X(Pain) X(PlayerScream) \
    X(Fall) X(XScream) X(Look) X(Chase) X(FaceTarget) X(PosAttack) \
    X(Scream) X(SPosAttack) X(VileChase) X(VileStart) X(VileTarget) \
    X(VileAttack) X(StartFire) X(Fire) X(FireCrackle) X(Tracer) \
    X(SkelWhoosh) X(SkelFist) X(SkelMissile) X(FatRaise) X(FatAttack1) \
    X(FatAttack2) X(FatAttack3) X(BossDeath) X(CPosAttack) X(CPosRefire) \
    X(TroopAttack) X(SargAttack) X(HeadAttack) X(BruisAttack) \
    X(SkullAttack) X(Metal) X(SpidRefire) X(BabyMetal) X(BspiAttack) \
    X(Hoof) X(CyberAttack) X(PainAttack) X(PainDie) X(KeenDie) \
    X(BrainPain) X(BrainScream) X(BrainDie) X(BrainAwake) X(BrainSpit) \
        X(SpawnSound) X(SpawnFly) X(BrainExplode) \
    /* MBF's */ \
    X(Detonate) X(Mushroom) X(Die) X(Spawn) X(Turn) X(Face) X(Scratch) \
    X(PlaySound) X(RandomJump) X(LineEffect) X(FireOldBFG) \
    X(BetaSkullAttack) X(Stop)

// MBF21's, with how many arguments each takes and their defaults
#define DEH_ACTIONS21(X) \
    X(SpawnObject, 8, 0,0,0,0,0,0,0,0) \
    X(MonsterProjectile, 5, 0,0,0,0,0,0,0,0) \
    X(MonsterBulletAttack, 5, 0,0,1,3,5,0,0,0) \
    X(MonsterMeleeAttack, 4, 3,8,0,0,0,0,0,0) \
    X(RadiusDamage, 2, 0,0,0,0,0,0,0,0) \
    X(NoiseAlert, 0, 0,0,0,0,0,0,0,0) \
    X(HealChase, 2, 0,0,0,0,0,0,0,0) \
    X(SeekTracer, 2, 0,0,0,0,0,0,0,0) \
    X(FindTracer, 2, 0,10,0,0,0,0,0,0) \
    X(ClearTracer, 0, 0,0,0,0,0,0,0,0) \
    X(JumpIfHealthBelow, 2, 0,0,0,0,0,0,0,0) \
    X(JumpIfTargetInSight, 2, 0,0,0,0,0,0,0,0) \
    X(JumpIfTargetCloser, 2, 0,0,0,0,0,0,0,0) \
    X(JumpIfTracerInSight, 2, 0,0,0,0,0,0,0,0) \
    X(JumpIfTracerCloser, 2, 0,0,0,0,0,0,0,0) \
    X(JumpIfFlagsSet, 3, 0,0,0,0,0,0,0,0) \
    X(AddFlags, 2, 0,0,0,0,0,0,0,0) \
    X(RemoveFlags, 2, 0,0,0,0,0,0,0,0) \
    X(WeaponProjectile, 5, 0,0,0,0,0,0,0,0) \
    X(WeaponBulletAttack, 5, 0,0,1,5,3,0,0,0) \
    X(WeaponMeleeAttack, 5, 2,10,FRACUNIT,0,0,0,0,0) \
    X(WeaponSound, 2, 0,0,0,0,0,0,0,0) \
    X(WeaponAlert, 0, 0,0,0,0,0,0,0,0) \
    X(WeaponJump, 2, 0,0,0,0,0,0,0,0) \
    X(ConsumeAmmo, 1, 0,0,0,0,0,0,0,0) \
    X(CheckAmmo, 2, 0,0,0,0,0,0,0,0) \
    X(RefireTo, 2, 0,0,0,0,0,0,0,0) \
    X(GunFlashTo, 2, 0,0,0,0,0,0,0,0)

#define DEH_PROTO(n)	void A_##n ();
#define DEH_PROTO21(n, ...)	void A_##n ();
DEH_ACTIONS(DEH_PROTO)
DEH_ACTIONS21(DEH_PROTO21)

typedef struct
{
    const char*	name;
    actionf_p1	fn;
    int		argcount;
    int		args[MAXSTATEARGS];	// defaults
} deh_action_t;

static const deh_action_t deh_actions[] = {
#define DEH_ENTRY(n)	{ #n, (actionf_p1) A_##n, 0, {0} },
#define DEH_ENTRY21(n, c, ...)	{ #n, (actionf_p1) A_##n, c, { __VA_ARGS__ } },
    DEH_ACTIONS(DEH_ENTRY)
    DEH_ACTIONS21(DEH_ENTRY21)
    { "NULL", NULL, 0, {0} }
};

static actionf_t	deh_origaction[NUMSTATES];
static boolean		deh_started;

// RDOOM: MBF21: which of a frame's arguments a patch set (one bit each):
// the others take the code pointer's defaults (DEH_DefaultArgs)
static byte*		deh_argsset;
static int		deh_argsset_n;

static void DEH_ArgSet (int state, int arg)
{
    if (state >= deh_argsset_n)
    {
	int n = num_states > state + 1 ? num_states : state + 1;
	deh_argsset = realloc (deh_argsset, n);
	if (!deh_argsset)
	    I_Error ("DEH: out of memory");
	memset (deh_argsset + deh_argsset_n, 0, n - deh_argsset_n);
	deh_argsset_n = n;
    }
    deh_argsset[state] |= 1 << arg;
}

static void DEH_DefaultArgs (void)
{
    int		i, j, k;

    for (i = 0; i < num_states; i++)
	for (j = 0; j < (int) (sizeof(deh_actions) / sizeof(*deh_actions)); j++)
	    if (deh_actions[j].argcount
		&& states[i].action.acp1 == deh_actions[j].fn)
	    {
		for (k = 0; k < MAXSTATEARGS; k++)
		    if (!(i < deh_argsset_n && (deh_argsset[i] & (1 << k))))
			states[i].args[k] = deh_actions[j].args[k];
		break;
	    }
}

// RDOOM: MBF's "Monsters Infight" (221 on, 202 off; -1 not set)
int		deh_monsters_infight = -1;

// RDOOM: the rules the patches need: 11 for MBF's features, 21 for
// MBF21's (p_boom.c's P_DetectBoom; 0 neither). An episode-only patch's
// count in its episodes only.
static int	deh_rules;
static int	deh_eprules[32];
static int	deh_scope;		// of the patch being read

static void DEH_Needs (int rules)
{
    int		i;

    if (!deh_scope && rules > deh_rules)
	deh_rules = rules;
    for (i = 0; i < 32; i++)
	if ((deh_scope >> i & 1) && rules > deh_eprules[i])
	    deh_eprules[i] = rules;
}

int DEH_Rules (int episode)
{
    int		own = episode > 0 && episode < 32 ? deh_eprules[episode] : 0;

    return own > deh_rules ? own : deh_rules;
}

static int DEH_ActionRules (int i)
{
    int k;

    for (k = 0; k <= i; k++)
	if (!strcmp (deh_actions[k].name, "SpawnObject"))
	    return 21;
    for (k = 0; k <= i; k++)
	if (!strcmp (deh_actions[k].name, "Detonate"))
	    return 11;
    return 0;
}



//
// Text replacements: the original text and its replacement
//
typedef struct { const char *from; char *to; } deh_text_t;

static deh_text_t*	deh_text;
static int		deh_numtext, deh_maxtext;

static const struct { const char *name; const char *text; } deh_mnemonics[] = {
#define DEHS(n)	{ #n, n },
#include "deh_names.h"
#undef DEHS
};

static void DEH_AddText (const char *from, const char *to)
{
    int		i;

    for (i = 0; i < deh_numtext; i++)
	if (!strcmp (deh_text[i].from, from))
	{
	    free (deh_text[i].to);
	    deh_text[i].to = strdup (to);
	    return;
	}
    if (deh_numtext == deh_maxtext)
    {
	deh_maxtext = deh_maxtext ? deh_maxtext * 2 : 64;
	deh_text = realloc (deh_text, deh_maxtext * sizeof(*deh_text));
	if (!deh_text)
	    I_Error ("DEH: out of memory");
    }
    deh_text[deh_numtext].from = strdup (from);
    deh_text[deh_numtext].to = strdup (to);
    deh_numtext++;
}

char* DEH_String (const char *s)
{
    int		i;

    if (s)
	for (i = 0; i < deh_numtext; i++)
	    if (!strcmp (deh_text[i].from, s))
		return deh_text[i].to;
    return (char *) s;
}

// A Text block or a BEX name entry may rename a sprite, sound or music:
// replace it in place (names are 4, up to 6 and up to 6 characters)
static boolean DEH_RenameTable (char **names, int n, int stride,
				const char *from, const char *to)
{
    int		i;
    boolean	done = false;

    for (i = 0; i < n; i++)
    {
	char **p = (char **) ((byte *) names + i * stride);
	if (*p && !strcasecmp (*p, from))
	{
	    *p = strdup (to);
	    done = true;
	}
    }
    return done;
}

static boolean DEH_Rename (const char *from, const char *to, int which)
{
    boolean	done = false;
    int		fl = strlen (from), tl = strlen (to);

    if ((which & 1) && fl == 4 && tl == 4)
	done |= DEH_RenameTable (sprnames, num_sprites, sizeof(char *), from, to);
    if ((which & 2) && fl <= 6 && tl <= 6)
	done |= DEH_RenameTable (&S_sfx[1].name, num_sfx - 1, sizeof(sfxinfo_t),
				 from, to);
    if ((which & 4) && fl <= 6 && tl <= 6)
	done |= DEH_RenameTable (&S_music[1].name, NUMMUSIC - 1,
				 sizeof(musicinfo_t), from, to);
    return done;
}


//
// Par times from [PARS]
//
static short	deh_epar[10][10];	// [episode][map], -1 = not set
static short	deh_cpar[100];

int DEH_Par (int episode, int map)
{
    if (episode == 0)
	return map >= 0 && map < 100 ? deh_cpar[map] : -1;
    if (episode > 0 && episode < 10 && map >= 0 && map < 10)
	return deh_epar[episode][map];
    return -1;
}


//
// The tables a scoped (episode-only) patch changes, saved per scope
//
typedef struct
{
    state_t*		states;		// RDOOM: the tables' sizes then
    int			num_states;
    mobjinfo_t*		mobjinfo;
    int			num_mobj_types;
    weaponinfo_t	weaponinfo[NUMWEAPONS];
    int			maxammo[NUMAMMO];
    int			clipammo[NUMAMMO];
    int			misc[15];
} deh_tables_t;

#define DEH_MISC(X) \
    X(deh_initial_health) X(deh_initial_bullets) X(deh_max_health) \
    X(deh_max_armor) X(deh_green_armor_class) X(deh_blue_armor_class) \
    X(deh_max_soulsphere) X(deh_soulsphere_health) X(deh_megasphere_health) \
    X(deh_god_mode_health) X(deh_idfa_armor) X(deh_idfa_armor_class) \
    X(deh_idkfa_armor) X(deh_idkfa_armor_class) X(deh_bfg_cells_per_shot)

static void DEH_Save (deh_tables_t *t)
{
        int		k = 0;

    t->states = realloc (t->states, num_states * sizeof(*states));
    t->mobjinfo = realloc (t->mobjinfo, num_mobj_types * sizeof(*mobjinfo));
    if (!t->states || !t->mobjinfo)
	I_Error ("DEH: out of memory");
    t->num_states = num_states;
    t->num_mobj_types = num_mobj_types;
    memcpy (t->states, states, num_states * sizeof(*states));
    memcpy (t->mobjinfo, mobjinfo, num_mobj_types * sizeof(*mobjinfo));
    memcpy (t->weaponinfo, weaponinfo, sizeof(weaponinfo));
    memcpy (t->maxammo, maxammo, sizeof(maxammo));
    memcpy (t->clipammo, clipammo, sizeof(clipammo));
#define DEH_SAVE1(v)	t->misc[k++] = v;
    DEH_MISC(DEH_SAVE1)
}

static void DEH_Load (const deh_tables_t *t)
{
        int		k = 0;

    // (entries a later patch added past these keep that patch's values:
    // nothing here refers to them)
    memcpy (states, t->states, t->num_states * sizeof(*states));
    memcpy (mobjinfo, t->mobjinfo, t->num_mobj_types * sizeof(*mobjinfo));
    memcpy (weaponinfo, t->weaponinfo, sizeof(weaponinfo));
    memcpy (maxammo, t->maxammo, sizeof(maxammo));
    memcpy (clipammo, t->clipammo, sizeof(clipammo));
#define DEH_LOAD1(v)	v = t->misc[k++];
    DEH_MISC(DEH_LOAD1)
}

#define MAXSCOPES	4
static deh_tables_t*	deh_base;		// NULL: nothing scoped
static deh_tables_t*	deh_scoped[MAXSCOPES];
static int		deh_scopemask[MAXSCOPES];
static int		deh_numscopes;
static int		deh_current = -1;	// -1 base, else a scope

void DEH_SetEpisode (int episode)
{
    int		want = -1, i;

    if (!deh_base)
	return;
    for (i = 0; i < deh_numscopes; i++)
	if (episode >= 0 && episode < 32 && (deh_scopemask[i] & (1 << episode)))
	    want = i;
    if (want == deh_current)
	return;
    DEH_Load (want < 0 ? deh_base : deh_scoped[want]);
    deh_current = want;
    if (want >= 0)
	printf ("DEH: episode %d's own patch\n", episode);
}


//
// The parser
//
typedef struct
{
    const char*	p;
    const char*	end;
    const char*	source;
    int		line;
} deh_reader_t;

// one line without its end (CR LF or LF); false at the end
static boolean DEH_Line (deh_reader_t *r, char *buf, int size)
{
    int		n = 0;

    if (r->p >= r->end)
	return false;
    while (r->p < r->end && *r->p != '\n')
    {
	if (*r->p != '\r' && n < size - 1)
	    buf[n++] = *r->p;
	r->p++;
    }
    if (r->p < r->end)
	r->p++;
    buf[n] = 0;
    r->line++;
    return true;
}

static char *DEH_Trim (char *s)
{
    char	*e;

    while (isspace ((unsigned char) *s))
	s++;
    e = s + strlen (s);
    while (e > s && isspace ((unsigned char) e[-1]))
	*--e = 0;
    return s;
}

// "Key = value": key and value trimmed; false if no '='
static boolean DEH_Split (char *line, char **key, char **val)
{
    char	*eq = strchr (line, '=');

    if (!eq)
	return false;
    *eq = 0;
    *key = DEH_Trim (line);
    *val = DEH_Trim (eq + 1);
    return true;
}

static void DEH_Warn (deh_reader_t *r, const char *what, const char *s)
{
    printf ("DEH: %s line %d: %s %s\n", r->source, r->line, what, s);
}

// Thing "Bits": a number or BEX mnemonics joined by + | , or spaces
static const struct { const char *name; int bit; } deh_bits[] = {
    {"SPECIAL", MF_SPECIAL}, {"SOLID", MF_SOLID}, {"SHOOTABLE", MF_SHOOTABLE},
    {"NOSECTOR", MF_NOSECTOR}, {"NOBLOCKMAP", MF_NOBLOCKMAP},
    {"AMBUSH", MF_AMBUSH}, {"JUSTHIT", MF_JUSTHIT},
    {"JUSTATTACKED", MF_JUSTATTACKED}, {"SPAWNCEILING", MF_SPAWNCEILING},
    {"NOGRAVITY", MF_NOGRAVITY}, {"DROPOFF", MF_DROPOFF},
    {"PICKUP", MF_PICKUP}, {"NOCLIP", MF_NOCLIP}, {"SLIDE", MF_SLIDE},
    {"FLOAT", MF_FLOAT}, {"TELEPORT", MF_TELEPORT}, {"MISSILE", MF_MISSILE},
    {"DROPPED", MF_DROPPED}, {"SHADOW", MF_SHADOW}, {"NOBLOOD", MF_NOBLOOD},
    {"TRANSLUCENT", MF_TRANSLUCENT},	// RDOOM: Boom's
    {"CORPSE", MF_CORPSE}, {"INFLOAT", MF_INFLOAT},
    {"COUNTKILL", MF_COUNTKILL}, {"COUNTITEM", MF_COUNTITEM},
    {"SKULLFLY", MF_SKULLFLY}, {"NOTDMATCH", MF_NOTDMATCH},
    {"TRANSLATION", 0x04000000}, {"TRANSLATION1", 0x04000000},
        {"TRANSLATION2", 0x08000000}, {"UNUSED1", 0x08000000},
    {"UNUSED2", 0x10000000}, {"UNUSED3", 0x20000000},
    {"UNUSED4", 0x40000000},
    // RDOOM: MBF's (v1.9.0)
    {"TOUCHY", MF_TOUCHY}, {"BOUNCES", MF_BOUNCES}, {"FRIEND", MF_FRIEND},
};

// RDOOM: MBF21's thing flags ("MBF21 Bits")
static const struct { const char *name; int bit; } deh_bits21[] = {
    {"LOGRAV", MF2_LOGRAV}, {"SHORTMRANGE", MF2_SHORTMRANGE},
    {"DMGIGNORED", MF2_DMGIGNORED}, {"NORADIUSDMG", MF2_NORADIUSDMG},
    {"FORCERADIUSDMG", MF2_FORCERADIUSDMG}, {"HIGHERMPROB", MF2_HIGHERMPROB},
    {"RANGEHALF", MF2_RANGEHALF}, {"NOTHRESHOLD", MF2_NOTHRESHOLD},
    {"LONGMELEE", MF2_LONGMELEE}, {"BOSS", MF2_BOSS},
    {"MAP07BOSS1", MF2_MAP07BOSS1}, {"MAP07BOSS2", MF2_MAP07BOSS2},
    {"E1M8BOSS", MF2_E1M8BOSS}, {"E2M8BOSS", MF2_E2M8BOSS},
    {"E3M8BOSS", MF2_E3M8BOSS}, {"E4M6BOSS", MF2_E4M6BOSS},
    {"E4M8BOSS", MF2_E4M8BOSS}, {"RIP", MF2_RIP},
    {"FULLVOLSOUNDS", MF2_FULLVOLSOUNDS},
};

// ... and frame and weapon flags
static const struct { const char *name; int bit; } deh_framebits[] = {
    {"SKILL5FAST", STATEF_SKILL5FAST},
};
static const struct { const char *name; int bit; } deh_weaponbits[] = {
    {"NOTHRUST", WPF_NOTHRUST}, {"SILENT", WPF_SILENT},
    {"NOAUTOFIRE", WPF_NOAUTOFIRE}, {"FLEEMELEE", WPF_FLEEMELEE},
    {"AUTOSWITCHFROM", WPF_AUTOSWITCHFROM},
    {"NOAUTOSWITCHTO", WPF_NOAUTOSWITCHTO},
};

typedef struct { const char *name; int bit; } deh_bit_t;

static int DEH_BitsIn (deh_reader_t *r, char *v, const deh_bit_t *table, int n)
{
    char	*tok;
    int		bits = 0, i;

    if (isdigit ((unsigned char) *v) || *v == '-')
	return atoi (v);
    for (tok = strtok (v, "+|, \t"); tok; tok = strtok (NULL, "+|, \t"))
    {
	for (i = 0; i < n; i++)
	    if (!strcasecmp (tok, table[i].name))
		break;
		if (i < n)
	{
	    bits |= table[i].bit;
	    // MBF's flags, and MBF21's
	    if (table == (const deh_bit_t *) deh_bits
		&& (table[i].bit & (MF_TOUCHY | MF_BOUNCES | MF_FRIEND))
		&& strncasecmp (tok, "UNUSED", 6))
		DEH_Needs (11);
	    else if (table != (const deh_bit_t *) deh_bits)
		DEH_Needs (21);
	}
	else
	    DEH_Warn (r, "unknown flag (skipped):", tok);
    }
    return bits;
}

#define DEH_BITS(r, v, t)	DEH_BitsIn (r, v, (const deh_bit_t *) t, \
					    (int) (sizeof(t) / sizeof(*t)))

static int DEH_Bits (deh_reader_t *r, char *v)
{
    return DEH_BITS (r, v, deh_bits);
}

static const struct { const char *key; int offset; } deh_thing[] = {
#define T(k, f)	{ k, (int) offsetof (mobjinfo_t, f) }
    T("ID #", doomednum), T("Initial frame", spawnstate),
    T("Hit points", spawnhealth), T("First moving frame", seestate),
    T("Alert sound", seesound), T("Reaction time", reactiontime),
    T("Attack sound", attacksound), T("Injury frame", painstate),
    T("Pain chance", painchance), T("Pain sound", painsound),
    T("Close attack frame", meleestate), T("Far attack frame", missilestate),
    T("Death frame", deathstate), T("Exploding frame", xdeathstate),
    T("Death sound", deathsound), T("Speed", speed), T("Width", radius),
    T("Height", height), T("Mass", mass), T("Missile damage", damage),
    T("Action sound", activesound), T("Bits", flags),
        T("Respawn frame", raisestate),
    // RDOOM: DEHEXTRA's and MBF21's (v1.9.0; converted below)
    T("Dropped item", droppeditem), T("MBF21 Bits", flags2),
    T("Infighting group", infighting_group),
    T("Projectile group", projectile_group),
    T("Splash group", splash_group), T("Fast speed", altspeed),
    T("Melee range", meleerange), T("Rip sound", ripsound),
#undef T
};

static const struct { const char *key; int *value; } deh_misc[] = {
    {"Initial Health", &deh_initial_health},
    {"Initial Bullets", &deh_initial_bullets},
    {"Max Health", &deh_max_health},
    {"Max Armor", &deh_max_armor},
    {"Green Armor Class", &deh_green_armor_class},
    {"Blue Armor Class", &deh_blue_armor_class},
    {"Max Soulsphere", &deh_max_soulsphere},
    {"Soulsphere Health", &deh_soulsphere_health},
    {"Megasphere Health", &deh_megasphere_health},
    {"God Mode Health", &deh_god_mode_health},
    {"IDFA Armor", &deh_idfa_armor},
    {"IDFA Armor Class", &deh_idfa_armor_class},
    {"IDKFA Armor", &deh_idkfa_armor},
    {"IDKFA Armor Class", &deh_idkfa_armor_class},
    {"BFG Cells/Shot", &deh_bfg_cells_per_shot},
};

#define COUNT(a)	((int) (sizeof(a) / sizeof(*(a))))

static boolean DEH_ValidState (deh_reader_t *r, int v)
{
    // RDOOM: a frame past the table is made (DEHEXTRA, DSDHacked)
    if (INFO_State (v) >= 0)
	return true;
    char n[16];
    snprintf (n, sizeof(n), "%d", v);
    DEH_Warn (r, "frame out of range (skipped):", n);
    return false;
}

static int DEH_StateField (const char *key)
{
    return !strcasecmp (key, "Initial frame") || !strcasecmp (key, "First moving frame")
	|| !strcasecmp (key, "Injury frame") || !strcasecmp (key, "Close attack frame")
	|| !strcasecmp (key, "Far attack frame") || !strcasecmp (key, "Death frame")
		|| !strcasecmp (key, "Exploding frame") || !strcasecmp (key, "Respawn frame");
}

static int DEH_SoundField (const char *key)
{
    return !strcasecmp (key, "Alert sound") || !strcasecmp (key, "Attack sound")
	|| !strcasecmp (key, "Pain sound") || !strcasecmp (key, "Death sound")
	|| !strcasecmp (key, "Action sound") || !strcasecmp (key, "Rip sound");
}

enum { B_NONE, B_THING, B_FRAME, B_POINTER, B_WEAPON, B_AMMO, B_MISC,
       B_SKIP, B_STRINGS, B_PARS, B_CODEPTR, B_SPRITES, B_SOUNDS, B_MUSIC };

// a BEX string value, with "\n" escapes and lines continued by '\'
static void DEH_BexValue (deh_reader_t *r, char *val, char *out, int size)
{
    char	line[1024];
    int		n = 0;
    boolean	more;

    do
    {
	int len = strlen (val);
	more = len && val[len - 1] == '\\';
	if (more)
	    val[--len] = 0;
	for (char *c = val; *c && n < size - 1; c++)
	{
	    if (c[0] == '\\' && c[1] == 'n')
	    {
		out[n++] = '\n';
		c++;
	    }
	    else if (c[0] == '\\' && c[1] == '"')
	    {
		out[n++] = '"';
		c++;
	    }
	    else
		out[n++] = *c;
	}
	if (more && DEH_Line (r, line, sizeof(line)))
	    val = DEH_Trim (line);
	else
	    more = false;
    } while (more);
    out[n] = 0;
}

void DEH_Parse (const char *text, int len, const char *source, int scope)
{
    deh_reader_t r = { text, text + len, source, 0 };
    char	line[1024];
    char	big[4096];
    int		block = B_NONE, index = 0, i;
    char	*key, *val;
    int		unknown_strings = 0;
    char	first_unknown[32] = "";

    deh_scope = scope;
    while (DEH_Line (&r, line, sizeof(line)))
    {
	char *s = DEH_Trim (line);
	char word[32];
	int a, b;

	if (!*s || *s == '#')
	    continue;

	// BEX [PARS]: "par E M T" / "par M T"
	if (block == B_PARS)
	{
	    int c, n = sscanf (s, "%31s %d %d %d", word, &a, &b, &c);
	    if (n >= 1 && !strcasecmp (word, "par"))
	    {
		if (n == 4 && a > 0 && a < 10 && b > 0 && b < 10)
		    deh_epar[a][b] = c;
		else if (n == 3 && a > 0 && a < 100)
		    deh_cpar[a] = b;
		continue;
	    }
	    // else: a new block or section
	}

	// a new block?
	if (*s == '[')
	{
	    char *e = strchr (s, ']');
	    if (e)
		*e = 0;
	    s++;
	    block = !strcasecmp (s, "STRINGS") ? B_STRINGS
		  : !strcasecmp (s, "PARS") ? B_PARS
		  : !strcasecmp (s, "CODEPTR") ? B_CODEPTR
		  : !strcasecmp (s, "SPRITES") ? B_SPRITES
		  : !strcasecmp (s, "SOUNDS") ? B_SOUNDS
		  : !strcasecmp (s, "MUSIC") ? B_MUSIC : B_SKIP;
	    if (block == B_SKIP)
		DEH_Warn (&r, "section not supported (skipped):", s);
	    continue;
	}
	if (sscanf (s, "%31s %d", word, &a) == 2 && !strchr (s, '='))
	{
	    block = B_NONE;
	    if (!strcasecmp (word, "Thing"))
	    {
		if (a >= 1 && INFO_Thing (a - 1) >= 0)
		    block = B_THING, index = a - 1;
	    }
	    else if (!strcasecmp (word, "Frame"))
	    {
		if (INFO_State (a) >= 0)
		    block = B_FRAME, index = a;
	    }
	    else if (!strcasecmp (word, "Pointer"))
	    {
		// "Pointer 5 (Frame 17)": the frame is what counts
		char *f = strcasestr (s, "Frame");
		if (f && sscanf (f + 5, "%d", &b) == 1 && INFO_State (b) >= 0)
		    block = B_POINTER, index = b;
	    }
	    else if (!strcasecmp (word, "Weapon"))
	    {
		if (a >= 0 && a < NUMWEAPONS)
		    block = B_WEAPON, index = a;
	    }
	    else if (!strcasecmp (word, "Ammo"))
	    {
		if (a >= 0 && a < NUMAMMO)
		    block = B_AMMO, index = a;
	    }
	    else if (!strcasecmp (word, "Misc"))
		block = B_MISC;
	    else if (!strcasecmp (word, "Text")
		     && sscanf (s, "%31s %d %d", word, &a, &b) == 3
		     && a > 0 && b >= 0 && a < 65536 && b < 65536)
	    {
		// the old text, then the new, right after the header line
		// (line ends count, as LF: DOS patches have CR LF)
		char *from = malloc (a + 1), *to = malloc (b + 1);
		int n = 0;
		if (!from || !to)
		    I_Error ("DEH: out of memory");
		while (n < a + b && r.p < r.end)
		{
		    char c = *r.p++;
		    if (c == '\r')
			continue;
		    if (c == '\n')
			r.line++;
		    if (n < a)
			from[n] = c;
		    else
			to[n - a] = c;
		    n++;
		}
		from[a] = 0;
		to[b] = 0;
		if (n < a + b)
		    DEH_Warn (&r, "text block cut short:", word);
		else if (!DEH_Rename (from, to, 7))
		    DEH_AddText (from, to);
		free (from);
		free (to);
		block = B_NONE;
	    }
	    else if (!strcasecmp (word, "Sound") || !strcasecmp (word, "Sprite")
		     || !strcasecmp (word, "Cheat"))
		block = B_SKIP;
	    else
		DEH_Warn (&r, "unknown block (skipped):", s);
	    if (block == B_NONE && strcasecmp (word, "Text"))
		block = B_SKIP;
	    continue;
	}
	if (!strncasecmp (s, "Misc", 4) || !strncasecmp (s, "Cheat", 5))
	{
	    block = !strncasecmp (s, "Misc", 4) ? B_MISC : B_SKIP;
	    continue;
	}

	if (!DEH_Split (s, &key, &val))
	    continue;

	switch (block)
	{
	  case B_THING:
	    for (i = 0; i < COUNT(deh_thing); i++)
		if (!strcasecmp (key, deh_thing[i].key))
		{
		    int v = !strcasecmp (key, "Bits") ? DEH_Bits (&r, val)
			  : !strcasecmp (key, "MBF21 Bits") ? DEH_BITS (&r, val, deh_bits21)
			  : atoi (val);
		    if (DEH_StateField (key) && !DEH_ValidState (&r, v))
			break;
		    if (DEH_SoundField (key) && v && INFO_Sound (v) < 0)
			break;
		    // the numbers as patches write them, as the tables hold them
		    if (!strcasecmp (key, "Dropped item"))
		    {
			v = v > 0 ? v - 1 : MT_NULL;	// 1-based; 0: none
			if (v >= 0 && INFO_Thing (v) < 0)
			    break;
		    }
		    else if (!strcasecmp (key, "Infighting group"))
			v = v < 0 ? IG_DEFAULT : v + IG_END;
		    else if (!strcasecmp (key, "Splash group"))
			v = v < 0 ? SG_DEFAULT : v + SG_END;
		    else if (!strcasecmp (key, "Projectile group"))
			v = v < 0 ? PG_GROUPLESS : v + PG_END;
		    if (!strcasecmp (key, "MBF21 Bits") || !strcasecmp (key, "Infighting group")
			|| !strcasecmp (key, "Projectile group") || !strcasecmp (key, "Splash group")
			|| !strcasecmp (key, "Fast speed") || !strcasecmp (key, "Melee range")
			|| !strcasecmp (key, "Rip sound"))
			DEH_Needs (21);
		    *(int *) ((byte *) &mobjinfo[index] + deh_thing[i].offset) = v;
		    // (only patches for every episode: a scoped one's
		    // changes are undone outside its episodes)
		    if (!strcasecmp (key, "Bits") && !scope)
		    {
			    extern boolean *deh_bitsset;
			    extern int deh_bitsset_n;
			    if (index >= deh_bitsset_n)
			    {
				int n = num_mobj_types;
				deh_bitsset = realloc (deh_bitsset, n * sizeof(*deh_bitsset));
				if (!deh_bitsset)
				    I_Error ("DEH: out of memory");
				memset (deh_bitsset + deh_bitsset_n, 0,
					(n - deh_bitsset_n) * sizeof(*deh_bitsset));
				deh_bitsset_n = n;
			    }
			    deh_bitsset[index] = true;	// RDOOM: see r_things.c
		    }
		    break;
		}
	    if (i == COUNT(deh_thing))
		DEH_Warn (&r, "unknown thing field (skipped):", key);
	    break;

	  case B_FRAME:
	    a = atoi (val);
		if (!strcasecmp (key, "Sprite number"))
		{
		    if (INFO_Sprite (a) >= 0)
			states[index].sprite = a;
		}
	    else if (!strcasecmp (key, "Sprite subnumber"))
		states[index].frame = a;
	    else if (!strcasecmp (key, "Duration"))
		states[index].tics = a;
	    else if (!strcasecmp (key, "Next frame"))
	    {
		if (DEH_ValidState (&r, a))
		    states[index].nextstate = a;
	    }
	    else if (!strcasecmp (key, "Unknown 1"))
		states[index].misc1 = a;
	    else if (!strcasecmp (key, "Unknown 2"))
		states[index].misc2 = a;
		else if (!strcasecmp (key, "Codep Frame"))
		{
		    if (DEH_ValidState (&r, a))
			states[index].action = a < NUMSTATES ? deh_origaction[a]
			    : states[a].action;
		}
		// RDOOM: MBF21's
				else if (!strcasecmp (key, "MBF21 Bits"))
		{
		    states[index].flags = DEH_BITS (&r, val, deh_framebits);
		    DEH_Needs (21);
		}
		else if (!strncasecmp (key, "Args", 4) && key[4] >= '1' && key[4] <= '8'
			 && !key[5])
		{
		    states[index].args[key[4] - '1'] = a;
		    DEH_ArgSet (index, key[4] - '1');
		    DEH_Needs (21);
		}
		else
		    DEH_Warn (&r, "frame field not supported (skipped):", key);
	    break;

	  case B_POINTER:
		if (!strcasecmp (key, "Codep Frame") && DEH_ValidState (&r, a = atoi (val)))
			states[index].action = a < NUMSTATES ? deh_origaction[a]
			    : states[a].action;
	    break;

	  case B_WEAPON:
	    a = atoi (val);
		if (!strcasecmp (key, "Ammo type"))
		{
		    if (a >= 0 && a <= am_noammo)
			weaponinfo[index].ammo = a;
		}
		// RDOOM: MBF21's
				else if (!strcasecmp (key, "MBF21 Bits"))
		{
		    weaponinfo[index].flags = DEH_BITS (&r, val, deh_weaponbits);
		    DEH_Needs (21);
		}
		else if (!strcasecmp (key, "Ammo per shot"))
		{
		    DEH_Needs (21);
		    weaponinfo[index].ammopershot = a;
		    weaponinfo[index].intflags |= WIF_ENABLEAPS;
		}
	    else if (!DEH_ValidState (&r, a))
		;
	    else if (!strcasecmp (key, "Deselect frame"))
		weaponinfo[index].upstate = a;
	    else if (!strcasecmp (key, "Select frame"))
		weaponinfo[index].downstate = a;
	    else if (!strcasecmp (key, "Bobbing frame"))
		weaponinfo[index].readystate = a;
	    else if (!strcasecmp (key, "Shooting frame"))
		weaponinfo[index].atkstate = a;
	    else if (!strcasecmp (key, "Firing frame"))
		weaponinfo[index].flashstate = a;
	    break;

	  case B_AMMO:
	    if (!strcasecmp (key, "Max ammo"))
		maxammo[index] = atoi (val);
	    else if (!strcasecmp (key, "Per ammo"))
		clipammo[index] = atoi (val);
	    break;

	  case B_MISC:
	    for (i = 0; i < COUNT(deh_misc); i++)
		if (!strcasecmp (key, deh_misc[i].key))
		{
		    *deh_misc[i].value = atoi (val);
		    break;
		}
		    if (i < COUNT(deh_misc))
			;
		    else if (!strcasecmp (key, "Monsters Infight"))
			deh_monsters_infight = atoi (val);	// RDOOM: MBF's
		    else
			DEH_Warn (&r, "misc field not supported (skipped):", key);
	    break;

	  case B_STRINGS:
	    for (i = 0; i < COUNT(deh_mnemonics); i++)
		if (!strcasecmp (key, deh_mnemonics[i].name))
		    break;
	    DEH_BexValue (&r, val, big, sizeof(big));
	    if (i < COUNT(deh_mnemonics))
		DEH_AddText (deh_mnemonics[i].text, big);
	    else if (!unknown_strings++)	// newer ports' strings: one note
		snprintf (first_unknown, sizeof(first_unknown), "%s", key);
	    break;

	  case B_CODEPTR:
	    // "FRAME 123 = PosAttack" (with or without A_)
		if (sscanf (key, "%31s %d", word, &a) == 2 && !strcasecmp (word, "FRAME")
		&& INFO_State (a) >= 0)
	    {
		const char *name = !strncasecmp (val, "A_", 2) ? val + 2 : val;
		for (i = 0; i < COUNT(deh_actions); i++)
		    if (!strcasecmp (name, deh_actions[i].name))
			    {
				states[a].action.acp1 = deh_actions[i].fn;
				DEH_Needs (DEH_ActionRules (i));
				break;
			    }
		if (i == COUNT(deh_actions))
		    DEH_Warn (&r, "code pointer not in this DOOM (skipped):", val);
	    }
	    break;

	  case B_SPRITES:
		    // RDOOM: DSDHacked names a sprite by number: "145 = ABCD"
		    if (isdigit ((unsigned char) *key))
		    {
			a = atoi (key);
			if (strlen (val) == 4 && INFO_Sprite (a) >= 0)
			    sprnames[a] = strdup (val);
			else
			    DEH_Warn (&r, "bad sprite number or name:", key);
		    }
		    else if (!DEH_Rename (key, val, 1))
			DEH_Warn (&r, "sprite name not found:", key);
		    break;
		  case B_SOUNDS:
		    if (isdigit ((unsigned char) *key))
		    {
			a = atoi (key);
			if (strlen (val) <= 6 && INFO_Sound (a) >= 0)
			    S_sfx[a].name = strdup (val);
			else
			    DEH_Warn (&r, "bad sound number or name:", key);
		    }
		    else if (!DEH_Rename (key, val, 2))
			DEH_Warn (&r, "sound name not found:", key);
		    break;
	  case B_MUSIC:
	    if (!DEH_Rename (key, val, 4))
		DEH_Warn (&r, "music name not found:", key);
	    break;

	  default:
	    break;
	}
    }
        if (unknown_strings)
	printf ("DEH: %s: %d [STRINGS] entries for other ports skipped (%s...)\n",
		source, unknown_strings, first_unknown);
    DEH_DefaultArgs ();		// RDOOM: MBF21
}


// one patch, scoped or not
static void DEH_Apply (const char *text, int len, const char *source, int scope)
{
    if (!scope)
    {
	DEH_Parse (text, len, source, 0);
	return;
    }
    if (deh_numscopes == MAXSCOPES)
    {
	printf ("DEH: %s: too many episode patches, applied everywhere\n", source);
	DEH_Parse (text, len, source, 0);
	return;
    }
    if (!deh_base)
    {
	deh_base = calloc (1, sizeof(*deh_base));
	if (!deh_base)
	    I_Error ("DEH: out of memory");
    }
    DEH_Save (deh_base);
    DEH_Parse (text, len, source, scope);
        deh_scoped[deh_numscopes] = calloc (1, sizeof(deh_tables_t));
    if (!deh_scoped[deh_numscopes])
	I_Error ("DEH: out of memory");
    DEH_Save (deh_scoped[deh_numscopes]);
    deh_scopemask[deh_numscopes++] = scope;
    DEH_Load (deh_base);
}

// The episodes a WAD adds, if it only adds episodes to The Ultimate Doom
// (all its maps in episodes 5 and up), else 0
int DEH_WadScope (int handle)
{
    int		i, mask = 0;

    if (gamemode != retail)
	return 0;
    for (i = 0; i + 1 < numlumps; i++)
    {
	const char *n = lumpinfo[i].name;
	if (lumpinfo[i].handle != handle || strncasecmp (lumpinfo[i + 1].name, "THINGS", 8))
	    continue;
	if (toupper (n[0]) == 'E' && isdigit (n[1]) && toupper (n[2]) == 'M'
	    && isdigit (n[3]) && (n[4] == 0 || (isdigit (n[4]) && !n[5]))
	    && n[1] >= '5')
	    mask |= 1 << (n[1] - '0');
	else
	    return 0;		// a map of the base game, or a DOOM II map
    }
    return mask;
}

void DEH_Init (void)
{
    int		i, p, n = 0;

    if (deh_started)
	return;
        deh_started = true;
    INFO_Init ();		// RDOOM: the tables patches grow
    for (i = 0; i < NUMSTATES; i++)
	deh_origaction[i] = states[i].action;
    memset (deh_epar, -1, sizeof(deh_epar));
    memset (deh_cpar, -1, sizeof(deh_cpar));

    // Every WAD's DEHACKED lump, in load order, then each -deh file: the
    // ones that apply everywhere first, then the episode-only ones (each
    // is the base game's tables plus its own changes)
    for (int pass = 0; pass < 2; pass++)
    {
	for (i = 0; i < numlumps; i++)
	{
	    char	src[32];
	    int		scope;
	    char*	text;

	    if (strncasecmp (lumpinfo[i].name, "DEHACKED", 8))
		continue;
	    scope = DEH_WadScope (lumpinfo[i].handle);
	    if ((scope != 0) != pass)
		continue;
	    text = W_CacheLumpNum (i, PU_STATIC);
	    snprintf (src, sizeof(src), "DEHACKED lump %d", i);
	    printf ("DEH: %s%s\n", src, scope ? " (its own episodes only)" : "");
	    DEH_Apply (text, W_LumpLength (i), src, scope);
	    Z_Free (text);
	    n++;
	}

	// -deh file ... (each applies everywhere)
	p = M_CheckParm ("-deh");
	if (p && pass == 0)
	    for (p++; p < myargc && myargv[p][0] != '-'; p++)
	    {
		byte *buf;
		int len = M_ReadFile (myargv[p], &buf);
		printf ("DEH: %s\n", myargv[p]);
		DEH_Apply ((const char *) buf, len, myargv[p], 0);
		Z_Free (buf);
		n++;
	    }
    }
    if (n)
	printf ("DEH: %d patch%s, %d text replacement%s\n", n, n == 1 ? "" : "es",
		deh_numtext, deh_numtext == 1 ? "" : "s");
}

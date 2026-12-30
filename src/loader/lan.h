/*
 * lan.h - finding network games and agreeing on them (v2.0.0): the boot
 * menu's lobby without its screens (lobby.c draws them).
 *
 * The host calls its game out on every network the machine is on (a
 * broadcast once a second); whoever is looking lists the games heard. A
 * player who joins says twice a second who and how it is (its frame rate,
 * whether it has the game's WADs, ready or not), and the host answers with
 * the whole lobby: the players and the game's settings. Nothing is
 * remembered that isn't said again, so lost packets don't matter and
 * silence means gone.
 *
 * When the host starts, everyone gets their player number and confirms;
 * then each machine starts DOOM (-lanhost / -lanjoin, d_lan.c). The
 * session's number stays the same through the games of an evening, so
 * players coming back from DOOM find the lobby again.
 */
#ifndef RDOOM_LAN_H
#define RDOOM_LAN_H

#include <netinet/in.h>
#include <stddef.h>
#include <stdint.h>

#define LAN_PLAYERS   4
#define LAN_FILES     12
#define LAN_FOUND     8
#define LAN_GAMEPORT  5029      /* DOOM's (d_lan.c) */
#define LAN_LOBBYPORT 5030      /* the call: RDOOM_LAN_PORT changes both (+1) */

typedef struct {
    char kind;                  /* 'i' the IWAD, 'w' a WAD on it, 'd' a DeHackEd patch */
    uint32_t size;
    uint64_t sig;               /* lan_sign: what's in it, whatever its name */
    char name[40];              /* the host's name for it */
} lan_file;

enum { LAN_COOP, LAN_DM, LAN_ALTDM };
enum { LAN_ANYRATE, LAN_CLASSIC, LAN_SMOOTH };

typedef struct {
    char label[64];             /* as the WADs menu shows it */
    lan_file file[LAN_FILES];   /* in load order */
    int nfiles;
    char map[9];
    int mode, skill;            /* skill 0..4 */
    int nomonsters, fast, respawn;
    int frags, minutes;         /* deathmatch: the level's limits (0: none) */
    int rate;                   /* the frame rate everyone plays at */
} lan_game;

enum { LAN_CHECKING, LAN_HAS, LAN_HASNOT };

typedef struct {
    int here;
    char name[24];              /* the machine: "PI 5" */
    int smooth;                 /* its own frame rate setting */
    int has;                    /* the game's files */
    int ready;
    /* the host's: */
    uint32_t id;
    struct sockaddr_in addr;
    double heard;
    int went;                   /* confirmed the start */
} lan_player;

typedef struct {                /* a game heard */
    uint32_t session;
    struct sockaddr_in addr;    /* its lobby */
    char name[24], label[64], version[40];
    int mode, players;
    int open;                   /* 0: playing just now */
    double heard;
} lan_found;

/* What the lobby compares: the last version in which the game or its network
 * play changed (DOOM/linuxdoom-1.10 but for its i_*.c, or a protocol). Later
 * ones play the same game, so they can play together; two that don't would
 * drift apart, so the host refuses them. Raise it with such a change
 * (scripts/release.sh reminds one). */
#define LAN_GAME_VERSION "v2.0.1"

typedef enum { LAN_OFF, LAN_LOOKING, LAN_HOSTING, LAN_JOINING, LAN_JOINED,
               LAN_STARTING,    /* host: waiting for everyone to confirm */
               LAN_GO           /* start DOOM: me, nplayers, host_addr */
} lan_state;

typedef struct {
    lan_state state;
    uint32_t session;
    lan_game game;              /* host: ours; joined: the host's */
    int game_rev;               /* grows when the game changes */
    lan_player player[LAN_PLAYERS];   /* [0] the host */
    int me;                     /* our place in player[]; LAN_GO: player number - 1 */
    int nplayers;               /* LAN_GO */
    uint32_t match;             /* LAN_GO: this game's own number, so nothing
                                 * late from the last one can touch it */
    struct in_addr host_addr;   /* LAN_GO, joined: the host */
    lan_found found[LAN_FOUND];
    int nfound;
    char why[64];               /* back in LAN_LOOKING: why ("" we left) */
    lan_player self;            /* what we say of ourselves: name, smooth, has, ready */
    char version[40];
} lan_lobby;

/* Our own names, once. Returns 0, or -1 without a network at all. */
int  lan_open(lan_lobby *l, const char *name, const char *version);
void lan_close(lan_lobby *l);           /* leaves or shuts the lobby first */

void lan_look(lan_lobby *l);            /* leave what we're in; list games */
int  lan_host(lan_lobby *l, uint32_t session, const lan_game *g);   /* session 0: a new one */
void lan_change(lan_lobby *l, const lan_game *g);   /* host: everyone unready */
int  lan_can_start(const lan_lobby *l); /* host: 1, or 0: someone isn't ready or alone */
void lan_start(lan_lobby *l);           /* host */
void lan_join(lan_lobby *l, uint32_t session, const struct sockaddr_in *at);
                                        /* at NULL: when it's heard (back from a game) */
void lan_poll(lan_lobby *l);            /* every frame */

/* A file's size and signature. Files up to 32 MB in full, larger ones the
 * start, the end and 512 pieces between. Returns 0, -1 if it can't be read. */
int  lan_sign(const char *path, uint32_t *size, uint64_t *sig);

/* The cable: 2 a network, 1 a socket but no cable, 0 no Ethernet. */
int  lan_link(void);

#endif

/*
 * lobby.h - the boot menu's Multiplayer screens (v2.0.0): host or join, the
 * game's settings, the lobby. lan.c does the talking.
 *
 *   Multiplayer -> Host Game -> a WAD -> its settings -> the lobby
 *               -> Find Game -> the games heard       -> the lobby
 *
 * After a game everyone comes back to the lobby it started from (kept in
 * RDOOM_LOADER_LANSTATE, default /tmp/rdoom-lan: gone with the power).
 *
 * Environment: RDOOM_NET_CMD, a command run with "up" on entering
 * Multiplayer and "down" on leaving it (the launcher: /usr/sbin/rdoom-net);
 * RDOOM_LANRESULT, a file with why DOOM ended a network game (d_lan.c).
 */
#ifndef RDOOM_LOBBY_H
#define RDOOM_LOBBY_H

#include "ui.h"
#include <stdio.h>

enum { LOBBY_STAY, LOBBY_LEAVE, LOBBY_START };

/* Back from a network game? Then 1, and the lobby is up. */
int  lobby_resume(void);
void lobby_enter(void);
/* A key; every frame; what's on screen. LOBBY_LEAVE: back to the main
 * menu; LOBBY_START: start DOOM (lobby_write_choice). */
int  lobby_key(key k);
int  lobby_frame(void);
void lobby_draw(double t);
/* The launcher's choice file for the game agreed on. Returns 0, -1. */
int  lobby_write_choice(const char *path);
void lobby_quit(void);          /* the menu is closing */

#endif

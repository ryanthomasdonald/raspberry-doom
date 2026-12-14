/*
 * strip.h - the boot menu's own credit line, in the band at the bottom of
 * the title picture.
 *
 * The shareware TITLEPIC ends in a black band with id's 1993 credit line
 * ("PROVIDED BY id FREE OF CHARGE ..."), which says nothing about this
 * menu. strip_draw() clears that band and writes our line ("PROVIDED BY
 * GITHUB.COM/RYANTHOMASDONALD FREE OF CHARGE - VERSION 1.0.0 - (c) 2026",
 * worded after the original's) in the same
 * style: 3x5 gold letters (1 wide for I and 1, 5 wide for M, N and W),
 * their corners shaded darker like the original's. The letters are this
 * project's own pixel font, not cut from id's picture.
 */
#ifndef RDOOM_STRIP_H
#define RDOOM_STRIP_H

#include <stddef.h>
#include <stdint.h>

/* The band: rows STRIP_Y0..ART_H-1 of the 320x200 picture. */
#define STRIP_Y0 191

/* Width in pixels of text drawn by strip_draw (letters, digits, space,
 * . / - and the specials below; other characters count as spaces). */
int strip_width(const char *s);

/* Clear the band of the 320x200 0xRRGGBB picture and draw s centred in
 * it. "\x01" in s is a bullet, "\x02" the copyright sign. A picture
 * without a dark band there (other IWADs' titles) keeps its art: s goes
 * over it, with a shadow. */
void strip_draw(uint32_t *pic, const char *s);

/* The badge in the bottom-right corner, where the title has id's logo:
 * a pixel raspberry over "POWERED", in a frame like the logo's (navy, blue
 * border; clear of the shotgun). Its top is the logo's (row 150 in DOOM's,
 * Ultimate DOOM's and DOOM II's titles): one row lower and the logo
 * would show above it. */
#define BADGE_X0 270
#define BADGE_X1 317
#define BADGE_Y0 150
#define BADGE_Y1 190
void badge_draw(uint32_t *pic);

/* The line for version (from /etc/rdoom-version, e.g. "v1.0.0": "VERSION
 * 1.0.0"; a commit for development builds: "BUILD 1444438") and year. */
void strip_text(char *out, size_t n, const char *version, int year);

#endif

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
 * it. "\x01" in s is a bullet, "\x02" the copyright sign. */
void strip_draw(uint32_t *pic, const char *s);

/* The line for version (from /etc/rdoom-version, e.g. "v1.0.0", or a
 * commit for development builds) and year: into out. */
void strip_text(char *out, size_t n, const char *version, int year);

#endif

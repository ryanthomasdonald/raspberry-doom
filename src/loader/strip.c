/*
 * strip.c - see strip.h.
 */
#include "strip.h"
#include "art.h"

#include <ctype.h>
#include <stdio.h>
#include <string.h>

/* Shades: '#' full gold, 'o' and '-' the darker steps the original uses
 * to round letters' corners, '_' the darkest (the bullets' corners, as in
 * the original's). */
#define GOLD 0xc39b2fu
#define GOLD_O 0xaf7b1fu
#define GOLD_D 0x9b5b13u
#define GOLD_DD 0x874307u       /* the bullets' corners */

typedef struct {
    char c;
    const char *rows[7];        /* top to bottom; all rows the same width */
    int top;                    /* first row, relative to the letters' top */
} glyph;

/* 5 rows tall from the letters' top, unless noted. */
static const glyph FONT[] = {
    { 'A', { "-#-", "#.#", "###", "#.#", "#.#" }, 0 },
    { 'B', { "##-", "#.#", "##-", "#.#", "##-" }, 0 },
    { 'C', { "-##", "#..", "#..", "#..", "-##" }, 0 },
    { 'D', { "##-", "#.#", "#.#", "#.#", "##-" }, 0 },
    { 'E', { "###", "#..", "##.", "#..", "###" }, 0 },
    { 'F', { "###", "#..", "##.", "#..", "#.." }, 0 },
    { 'G', { "-##", "#..", "#.#", "#.#", "-##" }, 0 },
    { 'H', { "#.#", "#.#", "###", "#.#", "#.#" }, 0 },
    { 'I', { "#", "#", "#", "#", "#" }, 0 },
    { 'J', { "..#", "..#", "..#", "#.#", "-#-" }, 0 },
    { 'K', { "#.#", "#.#", "##-", "#.#", "#.#" }, 0 },
    { 'L', { "#..", "#..", "#..", "#..", "###" }, 0 },
    { 'M', { "#...#", "##-##", "#.#.#", "#...#", "#...#" }, 0 },
    { 'N', { "#...#", "##..#", "#.#.#", "#..##", "#...#" }, 0 },
    { 'O', { "-#-", "#.#", "#.#", "#.#", "-#-" }, 0 },
    { 'P', { "##-", "#.#", "##-", "#..", "#.." }, 0 },
    { 'Q', { "-#-", "#.#", "#.#", "#o#", "-##" }, 0 },
    { 'R', { "##-", "#.#", "##-", "#.#", "#.#" }, 0 },
    { 'S', { "-##", "#..", "-#-", "..#", "##-" }, 0 },
    { 'T', { "###", ".#.", ".#.", ".#.", ".#." }, 0 },
    { 'U', { "#.#", "#.#", "#.#", "#.#", "-#-" }, 0 },
    { 'V', { "#.#", "#.#", "#.#", "o#o", ".#." }, 0 },
    { 'W', { "#...#", "#...#", "#.#.#", "##-##", "#...#" }, 0 },
    { 'X', { "#.#", "#.#", "-#-", "#.#", "#.#" }, 0 },
    { 'Y', { "#.#", "#.#", "-#-", ".#.", ".#." }, 0 },
    { 'Z', { "###", "..#", "-#-", "#..", "###" }, 0 },
    { '0', { "###", "#.#", "#.#", "#.#", "###" }, 0 },
    { '1', { "#", "#", "#", "#", "#" }, 0 },
    { '2', { "###", "..#", "###", "#..", "###" }, 0 },
    { '3', { "###", "..#", ".##", "..#", "###" }, 0 },
    { '4', { "#.#", "#.#", "###", "..#", "..#" }, 0 },
    { '5', { "###", "#..", "###", "..#", "###" }, 0 },
    { '6', { "###", "#..", "###", "#.#", "###" }, 0 },
    { '7', { "###", "..#", "..#", "..#", "..#" }, 0 },
    { '8', { "###", "#.#", "###", "#.#", "###" }, 0 },
    { '9', { "###", "#.#", "###", "..#", "###" }, 0 },
    { '.', { "#" }, 4 },
    { '/', { "..#", "..#", ".#.", "#..", "#.." }, 0 },
    { '-', { "###" }, 2 },
    { '\x01', { "_oo_", "o##o", "_oo_" }, 1 },             /* bullet */
    { '\x02', { "-#####-", "#.....#", "#.-##.#", "#.#...#", /* (c), 7 tall */
                "#.-##.#", "#.....#", "-#####-" }, -1 },
};

#define SPACE_W 2               /* + the 1-pixel gap: words 4 apart */
#define LETTER_Y (STRIP_Y0 + 2) /* the letters' top row */

static const glyph *find(char c)
{
    c = (char)toupper((unsigned char)c);
    for (size_t i = 0; i < sizeof(FONT) / sizeof(FONT[0]); i++)
        if (FONT[i].c == c)
            return &FONT[i];
    return NULL;
}

static int advance(const glyph *g)
{
    return (g ? (int)strlen(g->rows[0]) : SPACE_W) + 1;
}

int strip_width(const char *s)
{
    int w = 0;
    for (; *s; s++)
        w += advance(find(*s));
    return w > 0 ? w - 1 : 0;   /* no gap after the last one */
}

void strip_draw(uint32_t *pic, const char *s)
{
    for (int y = STRIP_Y0; y < ART_H; y++)
        for (int x = 0; x < ART_W; x++)
            pic[y * ART_W + x] = 0;
    int x = (ART_W - strip_width(s)) / 2;
    for (; *s; s++) {
        const glyph *g = find(*s);
        if (g)
            for (int r = 0; r < 7 && g->rows[r]; r++) {
                int y = LETTER_Y + g->top + r;
                for (int c = 0; g->rows[r][c]; c++) {
                    char p = g->rows[r][c];
                    int px = x + c;
                    if (p == '.' || px < 0 || px >= ART_W || y < STRIP_Y0 || y >= ART_H)
                        continue;
                    pic[y * ART_W + px] = p == '#' ? GOLD : p == 'o' ? GOLD_O :
                                          p == '-' ? GOLD_D : GOLD_DD;
                }
            }
        x += advance(g);
    }
}

void strip_text(char *out, size_t n, const char *version, int year)
{
    char v[64];
    const char *label = "VERSION";
    if (version && version[0] == 'v' && isdigit((unsigned char)version[1])) {
        snprintf(v, sizeof(v), "%s", version + 1);      /* a release tag */
        /* commits after a tag ("1.0.0-3-g1444438-dirty"): a build, shown
         * without the hash ("1.0.0-3-dirty") */
        char *g = strstr(v, "-g");
        if (g) {
            label = "BUILD";
            char *end = strchr(g + 1, '-');
            if (end)
                memmove(g, end, strlen(end) + 1);
            else
                *g = 0;
        }
    } else if (version && *version) {
        snprintf(v, sizeof(v), "%s", version);           /* a commit */
        label = "BUILD";
    } else {
        snprintf(v, sizeof(v), "DEV");
        label = "BUILD";
    }
    /* shortened until it fits the 320-pixel band */
    for (;;) {
        snprintf(out, n, "PROVIDED BY GITHUB.COM/RYANTHOMASDONALD FREE OF CHARGE "
                 "\x01 %s %s \x01 \x02 %d", label, v, year);
        if (strip_width(out) <= ART_W - 4 || strlen(v) <= 1)
            break;
        /* first without git's "-dirty" (uncommitted changes: development
         * builds only), then a character at a time */
        char *dirty = strstr(v, "-dirty");
        if (dirty && dirty[6] == 0)
            *dirty = 0;
        else
            v[strlen(v) - 1] = 0;
    }
}

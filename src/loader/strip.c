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

/* 5 rows tall from the letters' top, unless noted. Every glyph that id's
 * original line has (marked *) is shaded exactly as there, measured pixel
 * by pixel: 'o' and '-' soften curves and diagonals. The others follow the
 * same rules (M is the original's W upside down). The digits keep this
 * font's own 3-wide shapes (1 is 1 wide), shaded the same way. */
static const glyph FONT[] = {
    { 'A', { "-#-", "o.o", "###", "#.#", "#.#" }, 0 },              /* * */
    { 'B', { "#o-", "#.#", "##.", "#.#", "#o-" }, 0 },              /* * */
    { 'C', { "-o#", "o..", "#..", "o..", "-o#" }, 0 },              /* * */
    { 'D', { "#o-", "#.o", "#.#", "#.o", "#o-" }, 0 },              /* * */
    { 'E', { "###", "#..", "##.", "#..", "###" }, 0 },              /* * */
    { 'F', { "###", "#..", "##.", "#..", "#.." }, 0 },              /* * */
    { 'G', { "-o#", "o..", "#.#", "o.#", "-#-" }, 0 },              /* * */
    { 'H', { "#.#", "#.#", "###", "#.#", "#.#" }, 0 },              /* * */
    { 'I', { "#", "#", "#", "#", "#" }, 0 },                        /* * */
    { 'J', { "..#", "..#", "..#", "o.o", "-#-" }, 0 },
    { 'K', { "#.#", "#.o", "##.", "#.o", "#.#" }, 0 },
    { 'L', { "#..", "#..", "#..", "#..", "###" }, 0 },              /* * */
    { 'M', { "-#.#-", "o.#.o", "#.#.#", "#...#", "#...#" }, 0 },
    { 'N', { "#o..#", "#-o.#", "#.#.#", "#.o-#", "#..o#" }, 0 },
    { 'O', { "-#-", "o.o", "#.#", "o.o", "-#-" }, 0 },              /* * */
    { 'P', { "#o-", "#.#", "#o-", "#..", "#.." }, 0 },              /* * */
    { 'Q', { "-#-", "o.o", "#.#", "o#o", "-##" }, 0 },
    { 'R', { "#o-", "#.#", "##.", "#.#", "#.#" }, 0 },              /* * */
    { 'S', { "-o#", "#..", "-o-", "..#", "#o-" }, 0 },              /* * */
    { 'T', { "###", ".#.", ".#.", ".#.", ".#." }, 0 },              /* * */
    { 'U', { "#.#", "#.#", "#.#", "o.o", "-#-" }, 0 },              /* * */
    { 'V', { "#.#", "#.#", "#.#", "#-#", ".#." }, 0 },              /* * */
    { 'W', { "#...#", "#...#", "#.#.#", "o.#.o", "-#.#-" }, 0 },    /* * */
    { 'X', { "#.#", "o.o", ".#.", "o.o", "#.#" }, 0 },
    { 'Y', { "#.#", "#.#", "#-#", ".#.", ".#." }, 0 },              /* * */
    { 'Z', { "###", "..o", ".#.", "o..", "###" }, 0 },
    { '0', { "-#-", "#.#", "#.#", "#.#", "-#-" }, 0 },
    { '1', { "#", "#", "#", "#", "#" }, 0 },
    { '2', { "##-", "..#", "-#-", "#..", "###" }, 0 },
    { '3', { "##-", "..#", ".##", "..#", "##-" }, 0 },
    { '4', { "#.#", "#.#", "###", "..#", "..#" }, 0 },
    { '5', { "###", "#..", "##-", "..#", "##-" }, 0 },
    { '6', { "-##", "#..", "##-", "#.#", "-#-" }, 0 },
    { '7', { "###", "..#", "..#", "..#", "..#" }, 0 },
    { '8', { "-#-", "#.#", "-#-", "#.#", "-#-" }, 0 },
    { '9', { "-#-", "#.#", "-##", "..#", "##-" }, 0 },
    { '.', { "#" }, 4 },                                            /* * */
    { '/', { "..#", ".o#", ".#.", "#o.", "#.." }, 0 },
    { '-', { "###" }, 2 },
    { '\x01', { "_oo_", "o##o", "_oo_" }, 1 },                      /* * bullet */
    { '\x02', { "-o###o-", "o.....o", "#.###.#", "#.#...#",          /* * (c), */
                "#.###.#", "o.....o", "-o###o-" }, -1 },            /* 7 tall */
};

#define SPACE_W 2               /* + the 1-pixel gap: words 4 apart */
#define LETTER_Y (STRIP_Y0 + 2) /* the letters' top row */

/* The badge's word keeps the shading it was approved with (only its '-'
 * corners darker), rather than the credit line's id-matched shades. */
static const glyph BADGE_FONT[] = {
    { 'P', { "##-", "#.#", "##-", "#..", "#.." }, 0 },
    { 'O', { "-#-", "#.#", "#.#", "#.#", "-#-" }, 0 },
    { 'W', { "#...#", "#...#", "#.#.#", "##-##", "#...#" }, 0 },
    { 'E', { "###", "#..", "##.", "#..", "###" }, 0 },
    { 'R', { "##-", "#.#", "##-", "#.#", "#.#" }, 0 },
    { 'D', { "##-", "#.#", "#.#", "#.#", "##-" }, 0 },
};

static const glyph *find_in(const glyph *font, size_t n, char c)
{
    c = (char)toupper((unsigned char)c);
    for (size_t i = 0; i < n; i++)
        if (font[i].c == c)
            return &font[i];
    return NULL;
}

static const glyph *find(char c)
{
    return find_in(FONT, sizeof(FONT) / sizeof(FONT[0]), c);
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

/* Draw s with its top-left letter pixel at (x, y), the four shades from
 * shade[] ('#', 'o', '-', '_'), clipped to the picture. */
static void draw_text(uint32_t *pic, int x, int y, const char *s, const uint32_t shade[4],
                      int badge)
{
    for (; *s; s++) {
        const glyph *g = badge ? find_in(BADGE_FONT, sizeof(BADGE_FONT) / sizeof(BADGE_FONT[0]), *s)
                               : find(*s);
        if (g)
            for (int r = 0; r < 7 && g->rows[r]; r++) {
                int py = y + g->top + r;
                for (int c = 0; g->rows[r][c]; c++) {
                    char p = g->rows[r][c];
                    int px = x + c;
                    if (p == '.' || px < 0 || px >= ART_W || py < 0 || py >= ART_H)
                        continue;
                    pic[py * ART_W + px] = shade[p == '#' ? 0 : p == 'o' ? 1 : p == '-' ? 2 : 3];
                }
            }
        x += advance(g);
    }
}

/* Has the picture a dark band at the bottom (the shareware title's, with
 * id's credit line in it)? Its first and last rows are dark through (the
 * letters are between them); art there wouldn't be. */
static int dark_row(const uint32_t *pic, int y)
{
    int light = 0;
    for (int x = 0; x < ART_W; x++) {
        uint32_t c = pic[y * ART_W + x];
        light += (((c >> 16) & 255) * 3 + ((c >> 8) & 255) * 6 + (c & 255)) / 10 > 48;
    }
    return light <= ART_W / 32;
}

static int has_band(const uint32_t *pic)
{
    return dark_row(pic, STRIP_Y0) && dark_row(pic, ART_H - 1);
}

void strip_draw(uint32_t *pic, const char *s)
{
    static const uint32_t gold[4] = { GOLD, GOLD_O, GOLD_D, GOLD_DD };
    static const uint32_t black[4] = { 0, 0, 0, 0 };
    int x = (ART_W - strip_width(s)) / 2;
    if (has_band(pic))
        for (int y = STRIP_Y0; y < ART_H; y++)
            for (int i = 0; i < ART_W; i++)
                pic[y * ART_W + i] = 0;
    else
        /* another IWAD's title (Ultimate DOOM's, DOOM II's) has art
         * there: the line goes over it with a shadow, the art kept */
        for (int d = 0; d < 3; d++)
            draw_text(pic, x + (d != 1), LETTER_Y + (d != 0), s, black, 0);
    draw_text(pic, x, LETTER_Y, s, gold, 0);
}

/* ------------------------------------------------------------- the badge */

/* A raspberry (the fruit), drawn for this project: five staggered rows
 * of round drupelets (4-5-4-3-2), lit from above, brightest under the
 * leaves and deepest red at the tip; pale sepals, and a centre leaf in
 * place of a stem, its point exactly over the middle of the widest row.
 * 0 outline, 1 dark, 5 deep, 2 mid, 3 light, 4 shine; p/P sepals. */
static const char *const BERRY[] = {
    "..............P..............",
    "..............P..............",
    ".....pp......pPp......pp.....",
    "......pPp....pPp....pPp......",
    ".......pPPp.pPPPp.pPPp.......",
    "..pp....pPPpPPPPPpPPp....pp..",
    "...pPPppPPPPPPPPPPPPPppPPp...",
    "....03440034400344003440.....",
    "....03321033210332103321.....",
    "....02211022110221102211.....",
    "...00011000110001100011000...",
    "..0342003420034200342003420..",
    "..0322103221032210322103221..",
    "..0221102211022110221102211..",
    "...01000010000100001000011...",
    "....03420034200342003420.....",
    "....03221032210322103221.....",
    "....02211022110221102211.....",
    ".....011000110001100011......",
    ".......023200232002320.......",
    ".......022510225102251.......",
    ".......055110551105511.......",
    "........0100001000011........",
    ".........0532005320..........",
    ".........0555105551..........",
    ".........0551105511..........",
    "..........011..011...........",
};

static uint32_t berry_colour(char c)
{
    switch (c) {
    case '0': return 0x4f0017u;
    case '1': return 0x8b0b2fu;
    case '5': return 0xab173bu;
    case '2': return 0xcb234bu;
    case '3': return 0xeb5373u;
    case '4': return 0xffabbbu;
    case 'p': return 0x6f8347u;
    case 'P': return 0xabbb77u;
    default:  return 0;
    }
}

void badge_draw(uint32_t *pic)
{
    /* the frame: id's logo colours, a navy box with a blue border */
    static const uint32_t yellow[4] = { 0xffff00u, 0x5fcf57u, 0x5fcf57u, 0x5fcf57u };
    for (int y = BADGE_Y0; y <= BADGE_Y1; y++)
        for (int x = BADGE_X0; x <= BADGE_X1; x++)
            pic[y * ART_W + x] = (x == BADGE_X0 || x == BADGE_X1 || y == BADGE_Y0 ||
                                  y == BADGE_Y1) ? 0x000083u : 0x000047u;
    int bw = BADGE_X1 - BADGE_X0 + 1;
    draw_text(pic, BADGE_X0 + (bw - strip_width("POWERED")) / 2, BADGE_Y1 - 6,
              "POWERED", yellow, 1);
    int h = (int)(sizeof(BERRY) / sizeof(BERRY[0])), w = (int)strlen(BERRY[0]);
    int bx = BADGE_X0 + (bw - w) / 2;
    int top = BADGE_Y0 + 2, bottom = BADGE_Y1 - 6 - 1;  /* above the word, centred */
    int by = top + (bottom - top - h) / 2;
    for (int y = 0; y < h; y++)
        for (int x = 0; x < w; x++)
            if (BERRY[y][x] != '.')
                pic[(by + y) * ART_W + bx + x] = berry_colour(BERRY[y][x]);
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
    /* shortened until it fits the 320-pixel band, with a pixel to spare at
     * each end as id's line has */
    for (;;) {
        if (strcmp(label, "V") == 0)            /* "V1.10.12", no space */
            snprintf(out, n, "PROVIDED BY GITHUB.COM/RYANTHOMASDONALD FREE OF CHARGE "
                     "\x01 V%s \x01 \x02 %d", v, year);
        else
            snprintf(out, n, "PROVIDED BY GITHUB.COM/RYANTHOMASDONALD FREE OF CHARGE "
                     "\x01 %s %s \x01 \x02 %d", label, v, year);
        if (strip_width(out) <= ART_W - 2 || strlen(v) <= 1)
            break;
        /* first without git's "-dirty" (uncommitted changes: development
         * builds only), then "VERSION" as "V", then a character at a time */
        char *dirty = strstr(v, "-dirty");
        if (dirty && dirty[6] == 0)
            *dirty = 0;
        else if (strcmp(label, "VERSION") == 0)
            label = "V";
        else
            v[strlen(v) - 1] = 0;
    }
}

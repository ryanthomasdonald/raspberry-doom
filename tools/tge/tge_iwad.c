/*
 * tge_iwad.c - DOOM: The Gallery Experience as an IWAD of its own
 * (tge_iwad.h): DOOM's basics from the shareware doom1.wad, moved onto a
 * palette made for TGE's art, with TGE's level, textures, flats and sky.
 */
#include "tge_iwad.h"

#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "art.h"
#include "png.h"
#include "sha256.h"
#include "tge_files.h"
#include "tge_map.h"
#include "wadout.h"

#define SCALE 2                 /* DOOM units per TGE unit (tge_map.c's) */
#define SCALE_Z 2.1             /* ...up */

/* ---- TGE's pictures ---- */

typedef struct {
    image img;                  /* (rgba NULL: couldn't be read) */
    char wall[9], flat[9], patch[9], fname[9];
    int used_wall, used_flat;
} tgepic;

static tgepic pics[TGE_NTYPES];

static int type_of(double sid)
{
    for (int i = 0; i < TGE_NTYPES; i++)
        if ((double)tge_types[i].sid == sid)
            return i;
    return -1;
}

static const char *wall_name(double sid, void *ctx)
{
    (void)ctx;
    int i = type_of(sid);
    if (i < 0 || tge_types[i].kind != 'T' || !pics[i].img.rgba)
        return NULL;
    pics[i].used_wall = 1;
    return pics[i].wall;
}

static const char *flat_name(double sid, void *ctx)
{
    (void)ctx;
    int i = type_of(sid);
    if (i < 0 || tge_types[i].kind != 'T' || !pics[i].img.rgba)
        return NULL;
    pics[i].used_flat = 1;
    return pics[i].flat;
}

/* the size of type i's flat: square, a power of two (64 to 1024), at 2x */
static int flat_size(int i)
{
    const image *im = &pics[i].img;
    int S = 1;
    while (S < (im->w > im->h ? im->w : im->h) * SCALE)
        S <<= 1;
    return S < 64 ? 64 : S > 1024 ? 1024 : S;
}

/* A flat whose picture starts at TGE's (ax, ay), as TGE's box faces start
 * theirs at the box's corner (DOOM's flats all start at 0, 0): the flat
 * shifted, a copy per shift (made with the rest, below) */
static struct { int type, dx, dy; char name[9]; } shifted[256];
static int nshifted;

static const char *flat_at(double sid, double ax, double ay, void *ctx)
{
    const char *base = flat_name(sid, ctx);
    if (!base)
        return NULL;
    int i = type_of(sid), S = flat_size(i);
    /* (only the patterned ones, up to 256 square: the big ones are TGE's
     * plain grounds, where nothing shows the shift, at up to a megabyte
     * a copy) */
    if (S > 256)
        return base;
    /* (DOOM's flats: column x, row -y; ours are 2 DOOM units a TGE unit,
     * y down) */
    int dx = (int)(((long)lrint(ax * SCALE) % S + S) % S), dy = (int)(((long)lrint(ay * SCALE) % S + S) % S);
    if (!dx && !dy)
        return base;
    for (int k = 0; k < nshifted; k++)
        if (shifted[k].type == i && shifted[k].dx == dx && shifted[k].dy == dy)
            return shifted[k].name;
    if (nshifted == 256)
        return base;
    shifted[nshifted].type = i, shifted[nshifted].dx = dx, shifted[nshifted].dy = dy;
    snprintf(shifted[nshifted].name, 9, "FTGE%03u", (unsigned)nshifted % 1000);
    return shifted[nshifted++].name;
}

/* ---- names: 8 characters, not one DOOM's lumps or textures have ---- */

static char (*taken)[9];
static int ntaken, captaken;

static int is_taken(const char *n)
{
    for (int i = 0; i < ntaken; i++)
        if (!strcmp(taken[i], n))
            return 1;
    return 0;
}

static void take(const char *n)
{
    if (ntaken == captaken) {
        captaken = captaken ? captaken * 2 : 1024;
        taken = realloc(taken, sizeof(*taken) * (size_t)captaken);
    }
    snprintf(taken[ntaken++], 9, "%s", n);
}

/* prefix + the type's name, upper case, 8 at most; a number if taken */
static void make_name(char out[9], char prefix, const char *name)
{
    char n[9];
    int k = 0;
    n[k++] = prefix;
    for (const char *s = name; *s && k < 8; s++)
        if ((*s >= 'A' && *s <= 'Z') || (*s >= 'a' && *s <= 'z') || (*s >= '0' && *s <= '9'))
            n[k++] = (char)(*s >= 'a' && *s <= 'z' ? *s - 32 : *s);
    n[k] = 0;
    for (int i = 1; is_taken(n) && i < 1000; i++) {
        char t[32];
        snprintf(t, sizeof(t), "%.4s%03d", n, i);     /* (n: upper case already) */
        memcpy(n, t, 8);
        n[8] = 0;
    }
    take(n);
    memcpy(out, n, 9);
}

/* ---- DOOM's lumps ---- */

static int lump_is(const lump *l, const char *n)
{
    return !strncmp(l->name, n, 8) && (strlen(n) >= 8 || !l->name[strlen(n)]);
}

static void lump_name(const lump *l, char out[9])
{
    memcpy(out, l->name, 8);
    out[8] = 0;
}

/* a patch's pixels, gathered (for counting colours); their number */
static size_t patch_pixels(const uint8_t *d, size_t len, uint8_t *out, size_t cap)
{
    if (len < 8)
        return 0;
    int w = d[0] | d[1] << 8;
    size_t n = 0;
    if (w <= 0 || w > 4096 || len < 8 + 4 * (size_t)w)
        return 0;
    for (int x = 0; x < w; x++) {
        size_t p = le32(d + 8 + 4 * x);
        while (p < len && d[p] != 0xff) {
            if (p + 4 > len)
                return n;
            int k = d[p + 1];
            if (p + 4 + (size_t)k > len)
                return n;
            for (int i = 0; i < k && n < cap; i++)
                out[n++] = d[p + 3 + i];
            p += 4 + (size_t)k;
        }
    }
    return n;
}

static int sound_or_music(const char *n)
{
    return !strncmp(n, "DS", 2) || !strncmp(n, "DP", 2) || !strncmp(n, "D_", 2)
        || !strcmp(n, "GENMIDI") || !strncmp(n, "DMX", 3) || !strcmp(n, "ENDOOM")
        || !strcmp(n, "PLAYPAL") || !strcmp(n, "COLORMAP") || !strncmp(n, "TEXTURE", 7)
        || !strcmp(n, "PNAMES");
}

/* the weapons' sprites (the rest of DOOM's sprites don't show here) */
static int weapon_sprite(const char *n)
{
    static const char *const w[] = { "PUNG", "PISG", "PISF", "SHTG", "SHTF", "CHGG",
                                     "CHGF", "MISG", "MISF", "SAWG", "PLSG", "PLSF",
                                     "BFGG", "BFGF" };
    for (size_t i = 0; i < sizeof(w) / sizeof(*w); i++)
        if (!strncmp(n, w[i], 4))
            return 1;
    return 0;
}

static int pow2_at_least(int v)
{
    int p = 1;
    while (p < v)
        p <<= 1;
    return p;
}

/* ---- output buffers ---- */

typedef struct {
    uint8_t *d;
    size_t n, cap;
} obuf;

static void ob_put(obuf *b, const void *p, size_t n)
{
    if (b->n + n > b->cap) {
        b->cap = (b->n + n) * 2;
        b->d = realloc(b->d, b->cap);
    }
    memcpy(b->d + b->n, p, n);
    b->n += n;
}

static void ob16(obuf *b, int v)
{
    uint8_t x[2] = { (uint8_t)v, (uint8_t)(v >> 8) };
    ob_put(b, x, 2);
}

static void ob32(obuf *b, uint32_t v)
{
    uint8_t x[4] = { (uint8_t)v, (uint8_t)(v >> 8), (uint8_t)(v >> 16), (uint8_t)(v >> 24) };
    ob_put(b, x, 4);
}

static void ob8s(obuf *b, const char *s)
{
    char n[8] = { 0 };
    memcpy(n, s, strlen(s) < 8 ? strlen(s) : 8);
    ob_put(b, n, 8);
}

/* ---- what's made: patches, and TEXTURE1 entries of one patch each ---- */

static obuf mine;               /* the entries */
static lump *patches;
static int npatches, ntexout, npat_base;     /* (npat_base: DOOM's PNAMES) */

static int pow2_at_least(int v);

/* a texture of one patch, w x h (the texture as wide as the patch, or
 * wider: tw) */
static void add_texture(const char *name, const char *pname, uint8_t *pd, size_t plen,
                        int w, int h, int tw)
{
    (void)w;
    patches[npatches++] = L(pname, pd, plen);
    ob8s(&mine, name);
    ob32(&mine, 0);
    ob16(&mine, tw);
    ob16(&mine, h);
    ob32(&mine, 0);
    ob16(&mine, 1);
    ob16(&mine, 0);
    ob16(&mine, 0);
    ob16(&mine, npat_base + npatches - 1);
    ob16(&mine, 1);
    ob16(&mine, 0);
    ntexout++;
}

/* DOOM's pixels are 1.2 times as tall as wide (320 x 200 shown at 4:3), so
 * a picture a units wide and b high in the world looks a / 1.2b. TGE (square
 * pixels) stretched each picture to its face; here it keeps its own
 * shape: a picture's w x h in the world for its looks. */
#define PIXEL_ASPECT 1.2

/* rgba im drawn at its own shape, as large as fits W x H and centred in
 * it (see-through around it): indices and mask, W x H */
static uint8_t *fit_art(const image *im, int W, int H, uint8_t **mask)
{
    double a = (double)im->w / im->h;
    int dw = W, dh = H;
    if (W > PIXEL_ASPECT * a * H)
        dw = (int)lrint(PIXEL_ASPECT * a * H);
    else
        dh = (int)lrint(W / (PIXEL_ASPECT * a));
    dw = dw < 1 ? 1 : dw > W ? W : dw;
    dh = dh < 1 ? 1 : dh > H ? H : dh;
    uint8_t *m0, *ix0 = art_index_to(im->rgba, im->w, im->h, dw, dh, &m0);
    uint8_t *ix = calloc((size_t)W * H, 1), *m = calloc((size_t)W * H, 1);
    int ox = (W - dw) / 2, oy = (H - dh) / 2;
    for (int y = 0; y < dh; y++) {
        memcpy(ix + (size_t)(oy + y) * W + ox, ix0 + (size_t)y * dw, (size_t)dw);
        memcpy(m + (size_t)(oy + y) * W + ox, m0 + (size_t)y * dw, (size_t)dw);
    }
    free(ix0);
    free(m0);
    *mask = m;
    return ix;
}

/* (fittings, not art: stretched to their faces as in TGE) */
static int stretches(const char *name)
{
    return !strcmp(name, "Rail") || !strcmp(name, "Switch");
}

/* the art on a wall: its picture in a w x h face, see-through around it */
static const char *decal_name(double sid, int w, int h, void *ctx)
{
    (void)ctx;
    int i = type_of(sid);
    if (i < 0 || !pics[i].img.rgba || w < 1 || h < 1 || w > 2048 || h > 382)
        return NULL;
    static char names[512][9];
    static int n;
    if (n == 512)
        return NULL;
    char *tn = names[n++], pn[9];
    make_name(tn, 'A', tge_types[i].name);
    make_name(pn, 'Q', tge_types[i].name);
    uint8_t *mask, *ix = stretches(tge_types[i].name)
        ? art_index_to(pics[i].img.rgba, pics[i].img.w, pics[i].img.h, w, h, &mask)
        : fit_art(&pics[i].img, w, h, &mask);
    size_t plen;
    uint8_t *pd = art_patch(ix, mask, w, h, 0, 0, &plen);
    free(ix);
    free(mask);
    /* (DOOM wraps a texture's columns at a power of two: the texture is
     * one, its picture as wide as the line, so the rest never shows) */
    add_texture(tn, pn, pd, plen, w, h, pow2_at_least(w));
    return tn;
}

/* TGE's glass (its panes and glass doors): a texture of the picture
 * tiled at 2x over w x h, see-through where it's clear. (w < 1: only
 * whether the face is glass.) */
static const char *glass_name(double sid, int w, int h, void *ctx)
{
    (void)ctx;
    int i = type_of(sid);
    if (i < 0 || !pics[i].img.rgba
        || (strcmp(tge_types[i].name, "Glass") && strcmp(tge_types[i].name, "DoorGlass")))
        return NULL;
    if (w < 1)
        return "";
    if (h < 1 || w > 2048 || h > 382)
        return NULL;
    static char names[100][9];
    static int n;
    if (n == 100)
        return NULL;
    char *tn = names[n], pn[9];
    snprintf(tn, 9, "GLASS%02d", n);
    snprintf(pn, 9, "QGLASS%02d", n);
    n++;
    const image *im = &pics[i].img;
    int tw = im->w * SCALE, th = (int)lrint(im->h * SCALE_Z);
    uint8_t *m0, *t0 = art_index_to(im->rgba, im->w, im->h, tw, th, &m0);
    uint8_t *ix = malloc((size_t)w * h), *mask = malloc((size_t)w * h);
    for (int y = 0; y < h; y++)
        for (int x = 0; x < w; x++) {
            size_t k = (size_t)(y % th) * tw + x % tw;
            ix[(size_t)y * w + x] = t0[k];
            mask[(size_t)y * w + x] = m0[k];
        }
    free(t0);
    free(m0);
    size_t plen;
    uint8_t *pd = art_patch(ix, mask, w, h, 0, 0, &plen);
    free(ix);
    free(mask);
    add_texture(tn, pn, pd, plen, w, h, pow2_at_least(w));
    return tn;
}

/* a door's face: its picture stretched to w x h (as TGE's boxes stretch
 * theirs); where it's clear (the wide doors' windows), glass_sid's
 * picture stretched over the hole. TGE's doors are sprites' pictures
 * ("Door...": not the pane, DoorGlass) */
static const char *door_name(double sid, int w, int h, double glass_sid, int *seethru, void *ctx)
{
    (void)ctx;
    int i = type_of(sid);
    if (i < 0 || !pics[i].img.rgba || tge_types[i].kind != 'S'
        || strncmp(tge_types[i].name, "Door", 4) || !strcmp(tge_types[i].name, "DoorGlass"))
        return NULL;
    const image *im = &pics[i].img;
    int clear = 0;
    for (size_t k = 0; k < (size_t)im->w * im->h; k++)
        clear |= im->rgba[k * 4 + 3] < 128;
    if (seethru)
        *seethru = clear;
    if (w < 1)
        return "";
    if (h < 1 || w > 2048 || h > 382)
        return NULL;
    /* (each face once) */
    static struct { double sid, glass; int w, h; char name[9]; } made[64];
    static int nmade;
    for (int k = 0; k < nmade; k++)
        if (made[k].sid == sid && made[k].glass == glass_sid && made[k].w == w && made[k].h == h)
            return made[k].name;
    if (nmade == 64)
        return NULL;
    char *tn = made[nmade].name, pn[9];
    snprintf(tn, 9, "DOOR%02u", (unsigned)nmade % 100);
    snprintf(pn, 9, "QDOOR%02u", (unsigned)nmade % 100);
    made[nmade].sid = sid, made[nmade].glass = glass_sid, made[nmade].w = w, made[nmade].h = h;
    nmade++;
    uint8_t *mask, *ix = art_index_to(im->rgba, im->w, im->h, w, h, &mask);
    int g = glass_sid >= 0 ? type_of(glass_sid) : -1;
    if (clear && g >= 0 && pics[g].img.rgba) {
        /* the hole's bounds, and the pane stretched over them */
        int x0 = w, y0 = h, x1 = -1, y1 = -1;
        for (int y = 0; y < h; y++)
            for (int x = 0; x < w; x++)
                if (!mask[(size_t)y * w + x]) {
                    x0 = x < x0 ? x : x0, x1 = x > x1 ? x : x1;
                    y0 = y < y0 ? y : y0, y1 = y > y1 ? y : y1;
                }
        if (x1 >= x0) {
            int gw = x1 - x0 + 1, gh = y1 - y0 + 1;
            uint8_t *gm, *gx = art_index_to(pics[g].img.rgba, pics[g].img.w, pics[g].img.h, gw, gh, &gm);
            for (int y = 0; y < gh; y++)
                for (int x = 0; x < gw; x++) {
                    size_t d = (size_t)(y0 + y) * w + x0 + x, k = (size_t)y * gw + x;
                    if (!mask[d] && gm[k])
                        ix[d] = gx[k], mask[d] = 1;
                }
            free(gx);
            free(gm);
        }
    }
    size_t plen;
    uint8_t *pd = art_patch(ix, clear ? mask : NULL, w, h, 0, 0, &plen);
    free(ix);
    free(mask);
    add_texture(tn, pn, pd, plen, w, h, pow2_at_least(w));
    return tn;
}

/* ---- the objects: things of DEHEXTRA's spare numbers, a sprite frame
 * each (SP00A0, SP00B0...: DEHEXTRA's spare sprites) ---- */

#define MAXOBJ 100              /* (DEHEXTRA's spare things: 151 to 250) */
#define OBJ_ID 15000            /* their map numbers: 15000... */

typedef struct {
    double sid;
    int w, h, dz, pickup;
} objkind;

static objkind objs[MAXOBJ];
static int nobjs;
static lump sprites[MAXOBJ];
static obuf deh;                /* the DEHACKED lump */

static int thing_type(double sid, int w, int h, int dz, const char *what, void *ctx)
{
    (void)ctx;
    int pickup = what && *what;
    for (int k = 0; k < nobjs; k++)
        if (objs[k].sid == sid && objs[k].w == w && objs[k].h == h && objs[k].dz == dz
            && objs[k].pickup == pickup)
            return OBJ_ID + k;
    int i = type_of(sid);
    if (i < 0 || !pics[i].img.rgba || nobjs == MAXOBJ || w < 1 || h < 1 || h > 382)
        return -1;
    int k = nobjs++;
    objs[k] = (objkind){ sid, w, h, dz, pickup };
    /* its sprite: the picture as tall as TGE's (h), as wide as its own
     * shape makes it (not TGE's w: TGE stretched it to its box), standing
     * dz above the floor */
    int sw = (int)lrint(PIXEL_ASPECT * pics[i].img.w * h / pics[i].img.h);
    sw = sw < 1 ? 1 : sw > 1024 ? 1024 : sw;
    uint8_t *mask, *ix = art_index_to(pics[i].img.rgba, pics[i].img.w, pics[i].img.h, sw, h, &mask);
    size_t plen;
    uint8_t *pd = art_patch(ix, mask, sw, h, sw / 2, h + dz, &plen);
    free(ix);
    free(mask);
    char name[9] = { 'S', 'P', (char)('0' + k / 26 / 10), (char)('0' + k / 26 % 10),
                     (char)('A' + k % 26), '0', 0 };
    sprites[k] = L(name, pd, plen);
    /* its thing and frame */
    char t[512];
    snprintf(t, sizeof(t),
             "Thing %d (%s)\n"
             "ID # = %d\n"
             "Initial frame = %d\n"
             "Width = %d\n"
             "Height = %d\n"
             "Hit points = 1000\n"
             "Mass = 100\n"
             "Bits = 0\n\n"
             "Frame %d\n"
             "Sprite number = %d\n"
             "Sprite subnumber = %d\n"
             "Duration = -1\n"
             "Next frame = 0\n\n",
             151 + k, tge_types[i].name, OBJ_ID + k, 1089 + k, (w / 2) << 16, h << 16,
             1089 + k, 145 + k / 26, k % 26);
    ob_put(&deh, t, strlen(t));
    return OBJ_ID + k;
}

/* TGE's collision boxes (the objects' footprints, solid where the art
 * isn't: statues, posts, pots): an invisible solid thing, its square
 * w wide (DOOM units). (Its frame: the first object's, never drawn.) */
static int collider_type(int w, void *ctx)
{
    (void)ctx;
    for (int k = 0; k < nobjs; k++)
        if (objs[k].sid == -2 && objs[k].w == w)
            return OBJ_ID + k;
    if (nobjs == MAXOBJ || !nobjs || w < 2)
        return -1;
    int k = nobjs++;
    objs[k] = (objkind){ -2, w, 0, 0, 0 };
    char t[256];
    snprintf(t, sizeof(t),
             "Thing %d (collision %d)\n"
             "ID # = %d\n"
             "Initial frame = %d\n"
             "Width = %d\n"
             "Height = %d\n"
             "Bits = SOLID+NOSECTOR\n\n",
             151 + k, w, OBJ_ID + k, 1089, (w / 2) << 16, 128 << 16);
    ob_put(&deh, t, strlen(t));
    return OBJ_ID + k;
}

/* ---- the IWAD ---- */

int tge_iwad(const zip_t *z, const jnode *level, const uint8_t *ogg, size_t olen,
             uint8_t *base, size_t blen, const char *out, tge_map *m)
{
    /* 1. DOOM's basics */
    lump *l = malloc(sizeof(lump) * (blen / 16 + 4 * TGE_NTYPES + 64));
    int nl = basics(base, blen, l);
    if (nl < 0) {
        fprintf(stderr, "rdoom-tge: that isn't DOOM's IWAD (the shareware doom1.wad is what's needed)\n");
        return -1;
    }
    const lump *pp = NULL, *tex1 = NULL, *pnames = NULL;
    for (int i = 0; i < nl; i++) {
        char n[9];
        lump_name(&l[i], n);
        take(n);
        if (!strcmp(n, "PLAYPAL")) pp = &l[i];
        if (!strcmp(n, "TEXTURE1")) tex1 = &l[i];
        if (!strcmp(n, "PNAMES")) pnames = &l[i];
    }
    if (!pp || pp->len < 768 || !tex1 || !pnames) {
        fprintf(stderr, "rdoom-tge: the IWAD has no PLAYPAL, TEXTURE1 or PNAMES\n");
        return -1;
    }
    /* (DOOM's texture names are taken too) */
    uint32_t ntex = le32(tex1->data);
    for (uint32_t i = 0; i < ntex && 4 + 4 * i + 4 <= tex1->len; i++) {
        uint32_t o = le32(tex1->data + 4 + 4 * i);
        if (o + 8 <= tex1->len) {
            char n[9];
            memcpy(n, tex1->data + o, 8);
            n[8] = 0;
            take(n);
        }
    }
    uint8_t doompal[768];
    memcpy(doompal, pp->data, 768);

    /* 2. TGE's pictures: read, checked, named */
    int bad = 0;
    for (int i = 0; i < TGE_NTYPES; i++) {
        const tge_type *t = &tge_types[i];
        size_t len;
        uint8_t *d = zip_read(z, t->path, &len);
        char h[65];
        if (!d || png_decode(d, len, &pics[i].img)) {
            fprintf(stderr, "rdoom-tge: %s: can't be read\n", t->path);
            free(d);
            continue;
        }
        sha256_hex(d, len, h);
        if (strcmp(h, t->sha256))
            bad++;
        free(d);
        make_name(pics[i].wall, 'T', t->name);
        make_name(pics[i].patch, 'P', t->name);
        make_name(pics[i].flat, 'F', t->name);
    }
    if (bad)
        fprintf(stderr, "rdoom-tge: warning: %d of TGE's pictures aren't the version "
                "this builder knows\n", bad);

    /* 3. the palette: TGE's pictures (small ones count more, so each
     * painting gets its colours), then DOOM's status bar, menus, fonts
     * and weapons, as about an eighth of it all */
    double tge_weight = 0;
    for (int i = 0; i < TGE_NTYPES; i++) {
        const image *im = &pics[i].img;
        if (!im->rgba)
            continue;
        size_t np = (size_t)im->w * im->h;
        int w = (int)(65536 / (np ? np : 1));
        w = w < 1 ? 1 : w > 16 ? 16 : w;
        art_count(im->rgba, np, w);
        tge_weight += (double)w * np;
    }
    size_t cap = 4 << 20, ndoom = 0;
    uint8_t *px = malloc(cap);
    int range = 0;              /* 'S' sprites, 'P' patches, 'F' flats */
    for (int i = 0; i < nl; i++) {
        char n[9];
        lump_name(&l[i], n);
        if (strstr(n, "_START")) { range = n[0] == 'S' ? 'S' : n[0] == 'P' ? 'P' : n[0] == 'F' ? 'F' : 0; continue; }
        if (strstr(n, "_END")) { range = 0; continue; }
        if (range == 'P' || range == 'F' || sound_or_music(n) || (range == 'S' && !weapon_sprite(n)))
            continue;
        ndoom += patch_pixels(l[i].data, l[i].len, px + ndoom, cap - ndoom);
    }
    int dw = (int)(tge_weight / 7 / (ndoom ? ndoom : 1));
    art_count_indexed(px, ndoom, doompal, dw < 1 ? 1 : dw);
    free(px);
    art_build(doompal);

    /* 4. DOOM's graphics and flats, moved onto it (in place: base is
     * ours) */
    uint8_t lut[256];
    art_remap_lut(doompal, lut);
    range = 0;
    for (int i = 0; i < nl; i++) {
        char n[9];
        lump_name(&l[i], n);
        if (strstr(n, "_START")) { range = n[0] == 'F' ? 'F' : 1; continue; }
        if (strstr(n, "_END")) { range = 0; continue; }
        if (sound_or_music(n))
            continue;
        uint8_t *d = (uint8_t *)l[i].data;
        if (range == 'F') {
            for (size_t k = 0; k < l[i].len; k++)
                d[k] = lut[d[k]];
        } else
            art_remap_patch(d, l[i].len, lut);
    }
    static uint8_t playpal[14 * 768], colormap[34 * 256];
    art_playpal(playpal);
    art_colormap(colormap);
    for (int i = 0; i < nl; i++) {
        if (lump_is(&l[i], "PLAYPAL"))
            l[i].data = playpal, l[i].len = sizeof(playpal);
        else if (lump_is(&l[i], "COLORMAP"))
            l[i].data = colormap, l[i].len = sizeof(colormap);
    }

    /* 5. the level, its textures named by the faces */
    npat_base = (int)le32(pnames->data);
    patches = malloc(sizeof(lump) * (TGE_NTYPES + 1 + 512));
    static const char head[] = "Patch File for DeHackEd v3.0\n"
        "# DOOM: The Gallery Experience's objects (rdoom-tge)\n"
        "Doom version = 19\nPatch format = 6\n\n";
    ob_put(&deh, head, sizeof(head) - 1);
    tge_textures tx = { .wall = wall_name, .flat = flat_name, .decal = decal_name, .glass = glass_name, .flat_at = flat_at,
                        .door = door_name, .collider = collider_type,
                        .thing = thing_type };
    int iwall = -1;
    for (int i = 0; i < TGE_NTYPES; i++)
        if (!strcmp(tge_types[i].name, "Wallpaper") && pics[i].img.rgba)
            iwall = i;
    tx.wall_default = iwall >= 0 ? (pics[iwall].used_wall = 1, pics[iwall].wall) : "STARTAN3";
    tx.flat_default = iwall >= 0 ? (pics[iwall].used_flat = 1, pics[iwall].flat) : "FLOOR4_8";
    if (tge_build_map(level, &tx, m))
        return -1;

    /* 6. the textures and flats it uses, and the sky */
    obuf T = { 0 }, P = { 0 };
    int npat = npat_base;
    lump *flats = malloc(sizeof(lump) * (TGE_NTYPES + 256));
    int nflats = 0;
    int sky = -1;
    for (int i = 0; i < TGE_NTYPES; i++)
        if (!strcmp(tge_types[i].name, "Sky") && pics[i].img.rgba)
            sky = i;
    int mountains = -1;
    for (int i = 0; i < TGE_NTYPES; i++)
        if (!strcmp(tge_types[i].name, "Mountains") && pics[i].img.rgba)
            mountains = i;
    for (int i = 0; i < TGE_NTYPES; i++) {
        const image *im = &pics[i].img;
        int is_sky = i == sky;
        if (!im->rgba || (!pics[i].used_wall && !pics[i].used_flat && !is_sky))
            continue;
        if (pics[i].used_wall || is_sky) {
            /* a wall texture: the picture at 2x (one pixel a TGE unit),
             * power-of-two wide so DOOM tiles it, at most 1024 x 256 (its
             * top part, if taller). The sky: TGE's, twice round. */
            int W, H, sw = im->w, sh = im->h;
            if (is_sky) {
                W = 512, H = 240;
            } else {
                if (sw * SCALE > 1024) sw = 1024 / SCALE;
                if (sh * SCALE_Z > 256) sh = (int)(256 / SCALE_Z);
                W = pow2_at_least(sw * SCALE), H = (int)lrint(sh * SCALE_Z);
            }
            /* (the part of the picture used: its top-left sw x sh) */
            uint8_t *sub = malloc((size_t)sw * sh * 4);
            for (int y = 0; y < sh; y++)
                memcpy(sub + (size_t)y * sw * 4, im->rgba + (size_t)y * im->w * 4, (size_t)sw * 4);
            if (is_sky && mountains >= 0) {
                /* TGE's mountains: a ring of walls round the level, a copy
                 * of their picture to each quarter turn, from about 4
                 * degrees under the horizon to 7 over. Painted into the
                 * sky (DOOM's: 1024 columns round, the horizon at row 100,
                 * a row about a third of a degree): each copy 256 columns
                 * wide, the strip of mountains (the picture's lower part)
                 * rows 80 to 112 */
                uint8_t *big = malloc((size_t)W * H * 4);
                for (int y = 0; y < H; y++)     /* (the sky at W x H first) */
                    for (int x = 0; x < W; x++)
                        memcpy(big + ((size_t)y * W + x) * 4,
                               sub + ((size_t)(y * sh / H) * sw + x * sw / W) * 4, 4);
                free(sub);
                const image *mi = &pics[mountains].img;
                int top = mi->h, bot = 0;       /* (its opaque rows) */
                for (int y = 0; y < mi->h; y++)
                    for (int x = 0; x < mi->w; x++)
                        if (mi->rgba[((size_t)y * mi->w + x) * 4 + 3] >= 128)
                            top = y < top ? y : top, bot = y + 1 > bot ? y + 1 : bot;
                const int r0 = 80, r1 = 112, cw = 256;
                for (int y = r0; bot > top && y < r1 && y < H; y++)
                    for (int x = 0; x < W; x++) {
                        int my = top + (y - r0) * (bot - top) / (r1 - r0), mx = (x % cw) * mi->w / cw;
                        const uint8_t *m = mi->rgba + ((size_t)my * mi->w + mx) * 4;
                        if (m[3] >= 128)
                            memcpy(big + ((size_t)y * W + x) * 4, m, 4);
                    }
                sub = big, sw = W, sh = H;
            }
            uint8_t *ix = art_index_to(sub, sw, sh, W, H, NULL);
            free(sub);
            size_t plen;
            uint8_t *pd = art_patch(ix, NULL, W, H, 0, 0, &plen);
            free(ix);
            add_texture(is_sky ? "SKY1" : pics[i].wall, is_sky ? "PTGESKY" : pics[i].patch,
                        pd, plen, W, H, W);
        }
        if (pics[i].used_flat && !is_sky) {
            /* a flat: square, a power of two (64 to 1024), at 2x */
            int S = flat_size(i);
            uint8_t *fx = art_index_to(im->rgba, im->w, im->h, S, S, NULL);
            flats[nflats++] = L(pics[i].flat, fx, (size_t)S * S);
            /* ...and its shifted copies */
            for (int k = 0; k < nshifted; k++) {
                if (shifted[k].type != i)
                    continue;
                uint8_t *sx = malloc((size_t)S * S);
                for (int y = 0; y < S; y++)
                    for (int x = 0; x < S; x++)
                        sx[(size_t)((y + shifted[k].dy) % S) * S + (x + shifted[k].dx) % S] = fx[(size_t)y * S + x];
                flats[nflats++] = L(shifted[k].name, sx, (size_t)S * S);
            }
        }
    }
    /* TEXTURE1: DOOM's (less its SKY1), then ours */
    {
        uint32_t n = le32(tex1->data);
        obuf body = { 0 };
        uint32_t *offs = malloc(sizeof(uint32_t) * (n + (size_t)ntexout));
        int k = 0;
        for (uint32_t i = 0; i < n; i++) {
            uint32_t o = le32(tex1->data + 4 + 4 * i);
            if (!strncmp((const char *)tex1->data + o, "SKY1", 8))
                continue;
            int np = tex1->data[o + 20] | tex1->data[o + 21] << 8;
            offs[k++] = (uint32_t)body.n;
            ob_put(&body, tex1->data + o, 22 + 10 * (size_t)np);
        }
        for (size_t p = 0; p < mine.n;) {
            offs[k++] = (uint32_t)body.n;
            ob_put(&body, mine.d + p, 32);
            p += 32;
        }
        ob32(&T, (uint32_t)k);
        for (int i = 0; i < k; i++)
            ob32(&T, 4 + 4 * (uint32_t)k + offs[i]);
        ob_put(&T, body.d, body.n);
        free(body.d);
        free(offs);
        free(mine.d);
    }
    /* PNAMES: DOOM's, then ours */
    ob32(&P, (uint32_t)(npat + npatches));
    ob_put(&P, pnames->data + 4, 8 * (size_t)npat);
    for (int i = 0; i < npatches; i++) {
        char n[9];
        lump_name(&patches[i], n);
        ob8s(&P, n);
    }
    for (int i = 0; i < nl; i++) {
        if (lump_is(&l[i], "TEXTURE1"))
            l[i].data = T.d, l[i].len = T.n;
        else if (lump_is(&l[i], "PNAMES"))
            l[i].data = P.d, l[i].len = P.n;
    }

    /* 7. the WAD: DOOM's lumps with our flats before F_END, our patches,
     * the level and its music */
    lump *w = malloc(sizeof(lump) * ((size_t)nl + nflats + npatches + nobjs + 16));
    int nw = 0;
    for (int i = 0; i < nl; i++) {
        if (lump_is(&l[i], "F_END"))
            for (int k = 0; k < nflats; k++)
                w[nw++] = flats[k];
        if (lump_is(&l[i], "S_END"))
            for (int k = 0; k < nobjs; k++)
                if (objs[k].sid != -2)      /* (colliders have no sprite) */
                    w[nw++] = sprites[k];
        w[nw++] = l[i];
    }
    w[nw++] = L("DEHACKED", deh.d, deh.n);
    /* the level's name, and the end: TGE's switch out ends the game */
    static char umapinfo[1024];
    snprintf(umapinfo, sizeof(umapinfo),
             "MAP E1M1\n{\n"
             "    levelname = \"The Gallery Experience\"\n"
             "    label = clear\n"
             "    author = \"SCUM DOG\"\n"
             "    intertext = \"Thank you for visiting\",\n"
             "                \"DOOM: The Gallery Experience.\",\n"
             "                \"\",\n"
             "                \"An art piece by SCUM DOG:\",\n"
             "                \"scum.dog\"\n"
             "    interbackdrop = \"%s\"\n"
             "    endgame = true\n"
             "}\n", iwall >= 0 ? pics[iwall].flat : "FLOOR4_8");
    w[nw++] = L("UMAPINFO", umapinfo, strlen(umapinfo));
    /* the rules: MBF21's (Boom's see-through glass, and what the gallery
     * may use next); DOOM looks only at add-ons' maps for them */
    static const char complvl[] = "mbf21";
    w[nw++] = L("COMPLVL", (uint8_t *)complvl, strlen(complvl));
    for (int k = 0; k < npatches; k++)
        w[nw++] = patches[k];
    w[nw++] = L("E1M1", NULL, 0);
    w[nw++] = L("THINGS", m->things, m->nthings);
    w[nw++] = L("LINEDEFS", m->linedefs, m->nlinedefs);
    w[nw++] = L("SIDEDEFS", m->sidedefs, m->nsidedefs);
    w[nw++] = L("VERTEXES", m->vertexes, m->nvertexes);
    w[nw++] = L("SEGS", NULL, 0);
    w[nw++] = L("SSECTORS", NULL, 0);
    w[nw++] = L("NODES", NULL, 0);
    w[nw++] = L("SECTORS", m->sectors, m->nsectors);
    w[nw++] = L("REJECT", NULL, 0);
    w[nw++] = L("BLOCKMAP", NULL, 0);
    w[nw++] = L("D_E1M1", ogg, olen);
    int rc = write_wad(out, "IWAD", w, nw);
    printf("rdoom-tge: %d textures (%d pictures on walls; %d not placed), %d flats, "
           "%d objects (%d kinds; %d not placed), %d exit, %d panes of glass, %d sky edges, "
           "%d solid footprints\n",
           ntexout, m->decals, m->decals_skipped, nflats, m->objects, nobjs, m->things_skipped, m->exits,
           m->glass, m->sky_edges, m->colliders);
    free(w);
    free(l);
    return rc;
}

/*
 * art.c - see art.h.
 *
 * DOOM has no big font: every menu item is a pre-drawn picture (M_NGAME
 * "NEW GAME", M_OPTION "OPTIONS", ...). Neighbouring letters share a dark
 * outline column (palette 191), so the pictures are cut into letters at
 * columns that hold only outline; letters that touch are split at their
 * thinnest column. A cut can still go wrong where one split and one merge
 * cancel out, so each letter is the *medoid* of its candidates: the one
 * whose shape is closest to all the others. Each word in the menus starts
 * with a taller capital; both sizes are kept. The menus have no B, so a B
 * is assembled from the top of a P and the bottom of a D. Each cut is
 * cleaned of its neighbours' outline and slivers (clean_glyph).
 */
#include "art.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#define OUTLINE 191

/* ---------------------------------------------------------------- pics */

static int decode_patch(const uint8_t *d, size_t n, art_pic *p)
{
    memset(p, 0, sizeof(*p));
    if (!d || n < 8)
        return -1;
    int w = (int16_t)(d[0] | d[1] << 8), h = (int16_t)(d[2] | d[3] << 8);
    if (w <= 0 || h <= 0 || w > 4096 || h > 4096 || 8 + 4 * (size_t)w > n)
        return -1;
    p->w = w;
    p->h = h;
    p->left = (int16_t)(d[4] | d[5] << 8);
    p->top = (int16_t)(d[6] | d[7] << 8);
    p->px = malloc(sizeof(int16_t) * (size_t)w * h);
    for (int i = 0; i < w * h; i++)
        p->px[i] = -1;
    for (int x = 0; x < w; x++) {
        const uint8_t *c = d + 8 + 4 * x;
        size_t off = c[0] | c[1] << 8 | c[2] << 16 | (size_t)c[3] << 24;
        while (off < n && d[off] != 0xff) {
            if (off + 2 > n)
                break;
            int top = d[off], len = d[off + 1];
            if (off + 3 + (size_t)len > n)
                break;
            for (int j = 0; j < len; j++)
                if (top + j < h)
                    p->px[(top + j) * w + x] = d[off + 3 + j];
            off += (size_t)len + 4;
        }
    }
    return 0;
}

static int load_pic(const wad_file *w, const char *name, art_pic *p)
{
    size_t n;
    const uint8_t *d = wad_find(w, name, &n);
    return d ? decode_patch(d, n, p) : -1;
}

static void pic_free(art_pic *p)
{
    free(p->px);
    memset(p, 0, sizeof(*p));
}

/* rows [y0, y1) and columns [x0, x1) of p, as a new picture */
static art_pic crop(const art_pic *p, int x0, int x1, int y0, int y1)
{
    art_pic c = { .w = x1 - x0, .h = y1 - y0 };
    c.px = malloc(sizeof(int16_t) * (size_t)c.w * c.h);
    for (int y = 0; y < c.h; y++)
        for (int x = 0; x < c.w; x++)
            c.px[y * c.w + x] = p->px[(y0 + y) * p->w + x0 + x];
    return c;
}

/* ---------------------------------------------------------------- cleaning */

/*
 * A cut letter can carry bits of its neighbours: the shared outline
 * column on each side holds their outline too, and a split between
 * touching letters can leave a sliver of the neighbour's fill. A letter's
 * own outline always touches its own fill (8-neighbourhood), so:
 *  1. fill = the 8-connected areas of non-outline colour; drop small ones
 *     that touch the left or right edge (neighbours' slivers)
 *  2. keep outline pixels only where they touch the remaining fill
 *  3. trim rows/columns left empty
 */
static void clean_glyph(art_pic *p)
{
    int w = p->w, h = p->h, n = w * h;
    int *comp = malloc(sizeof(int) * (size_t)n), *stack = malloc(sizeof(int) * (size_t)n);
    int *size = calloc((size_t)n + 1, sizeof(int)), *edge = calloc((size_t)n + 1, sizeof(int));
    int ncomp = 0, largest = 0;
    for (int i = 0; i < n; i++)
        comp[i] = 0;
    for (int i = 0; i < n; i++) {
        if (comp[i] || p->px[i] < 0 || p->px[i] == OUTLINE)
            continue;
        int c = ++ncomp, sp = 0;
        comp[i] = c;
        stack[sp++] = i;
        while (sp) {
            int q = stack[--sp], qx = q % w, qy = q / w;
            size[c]++;
            if (qx == 0 || qx == w - 1)
                edge[c] = 1;
            for (int dy = -1; dy <= 1; dy++)
                for (int dx = -1; dx <= 1; dx++) {
                    int x = qx + dx, y = qy + dy;
                    if (x < 0 || y < 0 || x >= w || y >= h)
                        continue;
                    int r = y * w + x;
                    if (!comp[r] && p->px[r] >= 0 && p->px[r] != OUTLINE) {
                        comp[r] = c;
                        stack[sp++] = r;
                    }
                }
        }
        if (size[c] > largest)
            largest = size[c];
    }
    /* 1. neighbours' slivers: small fill areas on the cut edges */
    for (int i = 0; i < n; i++)
        if (comp[i] && edge[comp[i]] && size[comp[i]] * 5 < largest) {
            p->px[i] = -1;
            comp[i] = 0;
        }
    /* 2. outline only where it touches the letter's fill */
    int16_t *keep = malloc(sizeof(int16_t) * (size_t)n);
    for (int i = 0; i < n; i++) {
        keep[i] = p->px[i];
        if (p->px[i] != OUTLINE)
            continue;
        int x0 = i % w, y0 = i / w, touch = 0;
        for (int dy = -1; dy <= 1 && !touch; dy++)
            for (int dx = -1; dx <= 1; dx++) {
                int x = x0 + dx, y = y0 + dy;
                if (x >= 0 && y >= 0 && x < w && y < h && comp[y * w + x]) {
                    touch = 1;
                    break;
                }
            }
        if (!touch)
            keep[i] = -1;
    }
    memcpy(p->px, keep, sizeof(int16_t) * (size_t)n);
    free(keep);
    free(comp);
    free(stack);
    free(size);
    free(edge);
    /* 3. trim */
    int x0 = w, x1 = -1, y0 = h, y1 = -1;
    for (int y = 0; y < h; y++)
        for (int x = 0; x < w; x++)
            if (p->px[y * w + x] >= 0) {
                if (x < x0) x0 = x;
                if (x > x1) x1 = x;
                if (y < y0) y0 = y;
                if (y > y1) y1 = y;
            }
    if (x1 < 0 || (x0 == 0 && y0 == 0 && x1 == w - 1 && y1 == h - 1))
        return;
    art_pic t = crop(p, x0, x1 + 1, y0, y1 + 1);
    free(p->px);
    *p = t;
}

/* ---------------------------------------------------------------- cutting */

static const struct { const char *lump, *text; } MENU_TEXT[] = {
    { "M_NGAME", "NEW GAME" }, { "M_OPTION", "OPTIONS" },
    { "M_LOADG", "LOAD GAME" }, { "M_SAVEG", "SAVE GAME" },
    { "M_RDTHIS", "READ THIS!" }, { "M_QUITG", "QUIT GAME" },
    { "M_ENDGAM", "END GAME" }, { "M_MESSG", "MESSAGES:" },
    { "M_MSGON", "ON" }, { "M_MSGOFF", "OFF" },
    { "M_EPISOD", "WHICH EPISODE?" }, { "M_EPI1", "KNEE-DEEP IN THE DEAD" },
    { "M_EPI2", "THE SHORES OF HELL" }, { "M_EPI3", "INFERNO" },
    { "M_EPI4", "THY FLESH CONSUMED" },
    { "M_JKILL", "I'M TOO YOUNG TO DIE." }, { "M_ROUGH", "HEY, NOT TOO ROUGH." },
    { "M_HURT", "HURT ME PLENTY." }, { "M_ULTRA", "ULTRA-VIOLENCE." },
    { "M_NMARE", "NIGHTMARE!" }, { "M_SKILL", "CHOOSE SKILL LEVEL:" },
    { "M_NEWG", "NEW GAME" }, { "M_SVOL", "SOUND VOLUME" },
    { "M_OPTTTL", "OPTIONS" }, { "M_DISP", "DISPLAY" },
    { "M_MSENS", "MOUSE SENSITIVITY" }, { "M_GDHIGH", "HIGH" },
    { "M_GDLOW", "LOW" }, { "M_DETAIL", "GRAPHIC DETAIL:" },
    { "M_DISOPT", "DISPLAY OPTIONS" }, { "M_SCRNSZ", "SCREEN SIZE" },
    { "M_SGTTL", "SAVE GAME" }, { "M_LGTTL", "LOAD GAME" },
    { "M_SFXVOL", "SFX VOLUME" }, { "M_MUSVOL", "MUSIC VOLUME" },
    { "M_PAUSE", "PAUSE" },
};

#define MAXC 64
typedef struct { art_pic g[MAXC]; int n; } cand_list;

static void cut_letters(const wad_file *w, cand_list *cands /* [128] */)
{
    for (size_t t = 0; t < sizeof(MENU_TEXT) / sizeof(MENU_TEXT[0]); t++) {
        art_pic p;
        if (load_pic(w, MENU_TEXT[t].lump, &p))
            continue;
        int *kind = calloc((size_t)p.w, sizeof(int));
        int *fill = calloc((size_t)p.w, sizeof(int));
        for (int x = 0; x < p.w; x++) {
            int ink = 0;
            for (int y = 0; y < p.h; y++) {
                int v = p.px[y * p.w + x];
                if (v < 0)
                    continue;
                ink = 1;
                if (v != OUTLINE)
                    fill[x]++;
            }
            kind[x] = !ink ? 0 : fill[x] ? 2 : 1;
        }
        int seg[64][2], ns = 0;
        for (int x = 0; x < p.w && ns < 64;) {
            if (kind[x] == 2) {
                int s = x;
                while (x < p.w && kind[x] == 2)
                    x++;
                seg[ns][0] = s > 0 ? s - 1 : 0;      /* + shared outline */
                seg[ns][1] = x < p.w ? x + 1 : p.w;
                ns++;
            } else {
                x++;
            }
        }
        char chars[64];
        int nc = 0;
        for (const char *c = MENU_TEXT[t].text; *c && nc < 64; c++)
            if (*c != ' ')
                chars[nc++] = *c;
        while (ns < nc && ns < 64) {                 /* touching letters */
            int wi = 0;
            for (int i = 1; i < ns; i++)
                if (seg[i][1] - seg[i][0] > seg[wi][1] - seg[wi][0])
                    wi = i;
            int a = seg[wi][0], b = seg[wi][1];
            if (b - a < 12)
                break;
            int cut = a + 4;
            for (int x = a + 4; x < b - 4; x++)
                if (fill[x] < fill[cut])
                    cut = x;
            memmove(&seg[wi + 1], &seg[wi], sizeof(seg[0]) * (size_t)(ns - wi));
            seg[wi][1] = cut + 1;
            seg[wi + 1][0] = cut;
            ns++;
        }
        if (ns == nc) {
            for (int i = 0; i < nc; i++) {
                unsigned char ch = (unsigned char)chars[i];
                if (ch >= 128 || cands[ch].n >= MAXC)
                    continue;
                int y0 = p.h, y1 = 0;
                for (int y = 0; y < p.h; y++)
                    for (int x = seg[i][0]; x < seg[i][1]; x++)
                        if (p.px[y * p.w + x] >= 0) {
                            if (y < y0) y0 = y;
                            if (y + 1 > y1) y1 = y + 1;
                        }
                if (y1 > y0) {
                    art_pic g = crop(&p, seg[i][0], seg[i][1], y0, y1);
                    clean_glyph(&g);
                    cands[ch].g[cands[ch].n++] = g;
                }
            }
        }
        free(kind);
        free(fill);
        pic_free(&p);
    }
}

/* pixels where one glyph has ink and the other not, aligned bottom-left */
static int mask_dist(const art_pic *a, const art_pic *b)
{
    int h = a->h > b->h ? a->h : b->h, w = a->w > b->w ? a->w : b->w, d = 0;
    for (int y = 0; y < h; y++)
        for (int x = 0; x < w; x++) {
            int ya = y - (h - a->h), yb = y - (h - b->h);
            int ia = ya >= 0 && x < a->w && a->px[ya * a->w + x] >= 0;
            int ib = yb >= 0 && x < b->w && b->px[yb * b->w + x] >= 0;
            d += ia != ib;
        }
    return d;
}

/* medoid of the candidates with height == h (h < 0: taller than -h).
 * (Cuts from pictures that needed no guessing are not more reliable: in
 * some, a merge and a split cancel out and every letter is shifted.) */
static const art_pic *medoid(const cand_list *c, int h)
{
    const art_pic *best = NULL;
    long bestd = 0;
    for (int i = 0; i < c->n; i++) {
        const art_pic *g = &c->g[i];
        if (h >= 0 ? g->h != h : g->h <= -h)
            continue;
        long d = 0;
        for (int j = 0; j < c->n; j++) {
            const art_pic *o = &c->g[j];
            if (h >= 0 ? o->h == h : o->h > -h)
                d += mask_dist(g, o);
        }
        if (!best || d < bestd) {
            best = g;
            bestd = d;
        }
    }
    return best;
}

static art_pic copy_pic(const art_pic *p)
{
    return crop(p, 0, p->w, 0, p->h);
}

/* B = the top `cut` rows of P on the bottom of D (whose counter stays
 * open, as in DOOM's own D). Where D's bowl is
 * wider than P's, columns of D's counter (just right of the stem) are
 * dropped so the two bowls line up instead of the lower one jutting out.
 * With `mirror`, the lower bowl's right side is then P's upper bowl
 * upside down, so its corner is as square as the one above it rather than
 * D's long slant (the small letters, where the slant showed). */
static art_pic make_b(const art_pic *P, const art_pic *D, int cut, int mirror)
{
    int drop = D->w > P->w ? D->w - P->w : 0;
    int stem = 0;                           /* first column after P's stem */
    for (int x = 0; x < P->w; x++)
        if (P->px[(P->h - 1) * P->w + x] >= 0)
            stem = x + 1;
    art_pic b = { .w = P->w > D->w - drop ? P->w : D->w - drop, .h = D->h };
    b.px = malloc(sizeof(int16_t) * (size_t)b.w * b.h);
    for (int i = 0; i < b.w * b.h; i++)
        b.px[i] = -1;
    int off = P->h - D->h;              /* align bottoms if heights differ */
    for (int y = 0; y < b.h; y++) {
        if (y < cut) {
            int py = y + off;
            for (int x = 0; x < P->w; x++)
                if (py >= 0 && py < P->h)
                    b.px[y * b.w + x] = P->px[py * P->w + x];
        } else {
            for (int x = 0, bx = 0; x < D->w; x++) {
                if (x >= stem && x < stem + drop)
                    continue;
                b.px[y * b.w + bx++] = D->px[y * D->w + x];
            }
        }
    }
    int top = b.h - 1 - cut;                /* P's row for the lower bowl's top */
    if (mirror && P->h == b.h && top >= 0) {
        /* the right stroke: from the first column after P's outline there */
        int edge = P->px[0], xr = 1;
        while (xr < P->w && P->px[top * P->w + xr] == edge)
            xr++;
        for (int y = cut; y < b.h; y++) {
            int py = b.h - 1 - y;
            for (int x = xr; x < b.w; x++)
                b.px[y * b.w + x] = x < P->w ? P->px[py * P->w + x] : -1;
            /* (the counter's inner corner square too, as above) */
            if (P->px[py * P->w + xr - 1] == edge && b.px[y * b.w + xr - 1] >= 0)
                b.px[y * b.w + xr - 1] = edge;
        }
    }
    return b;
}

/* The tall F: DOOM's menus only have a small one ("Off"). E down to just
 * under its middle bar, then its stem alone, with the foot of P's. */
static art_pic make_f(const art_pic *E, const art_pic *P)
{
    int cut = E->h * 10 / 15, stem = 0;
    while (stem < P->w && P->px[(P->h - 1) * P->w + stem] >= 0)
        stem++;
    art_pic f = copy_pic(E);
    for (int y = cut; y < f.h; y++)
        for (int x = 0; x < f.w; x++)
            f.px[y * f.w + x] = x >= stem ? -1
                : y < f.h - 2 ? E->px[(cut - 1) * E->w + x] : P->px[y * P->w + x];
    return f;
}

/* ---------------------------------------------------------------- load */

int art_load(art_set *a, const wad_file *w)
{
    memset(a, 0, sizeof(*a));
    size_t n;
    const uint8_t *pal = wad_find(w, "PLAYPAL", &n);
    if (!pal || n < 768)
        return -1;
    for (int i = 0; i < 256; i++)
        a->pal[i] = 0xff000000u | (uint32_t)pal[3 * i] << 16 |
                    (uint32_t)pal[3 * i + 1] << 8 | pal[3 * i + 2];

    art_pic t;
    if (load_pic(w, "TITLEPIC", &t) || t.w != ART_W || t.h != ART_H) {
        pic_free(&t);
        return -1;
    }
    a->title = malloc(sizeof(uint32_t) * ART_W * ART_H);
    for (int i = 0; i < ART_W * ART_H; i++)
        a->title[i] = t.px[i] >= 0 ? a->pal[t.px[i]] : 0xff000000u;
    pic_free(&t);

    for (int c = 33; c <= 95; c++) {
        char name[16];
        snprintf(name, sizeof(name), "STCFN%03d", c);
        load_pic(w, name, &a->hu[c]);
    }
    if (load_pic(w, "M_SKULL1", &a->skull[0]) || load_pic(w, "M_SKULL2", &a->skull[1]))
        return -1;

    static cand_list cands[128];
    for (int c = 0; c < 128; c++)
        cands[c].n = 0;
    cut_letters(w, cands);
    int hist[64] = { 0 };
    for (int c = 0; c < 128; c++)
        for (int i = 0; i < cands[c].n; i++)
            if (cands[c].g[i].h < 64)
                hist[cands[c].g[i].h]++;
    for (int h = 1; h < 64; h++)
        if (hist[h] > hist[a->body])
            a->body = h;
    if (!a->body)
        return -1;
    for (int c = 0; c < 128; c++) {
        const art_pic *s = medoid(&cands[c], a->body);
        const art_pic *b = medoid(&cands[c], -a->body);
        if (!s && b)
            s = b;
        if (s)
            a->small[c] = copy_pic(s);
        /* a "capital" much narrower than its small letter is a mis-cut */
        if (b && s && b->w >= s->w - 2)
            a->big[c] = copy_pic(b);
        else if (s)
            a->big[c] = copy_pic(s);
    }
    if (!a->big['B'].px && a->big['P'].px && a->big['D'].px)
        a->big['B'] = make_b(&a->big['P'], &a->big['D'], a->big['D'].h * 8 / 15, 0);
    if (!a->small['B'].px && a->small['P'].px && a->small['D'].px)
        a->small['B'] = make_b(&a->small['P'], &a->small['D'], a->small['D'].h * 7 / 12, 1);
    const art_pic *E = &a->big['E'], *P = &a->big['P'];
    if (a->big['F'].h <= a->body && E->px && P->px && E->h > a->body && E->h == P->h) {
        art_pic f = make_f(E, P);
        pic_free(&a->big['F']);
        a->big['F'] = f;
    }
    for (int c = 0; c < 128; c++)
        for (int i = 0; i < cands[c].n; i++)
            pic_free(&cands[c].g[i]);
    return a->big['O'].px ? 0 : -1;
}

void art_free(art_set *a)
{
    free(a->title);
    for (int c = 0; c < 128; c++) {
        pic_free(&a->big[c]);
        pic_free(&a->small[c]);
        pic_free(&a->hu[c]);
    }
    pic_free(&a->skull[0]);
    pic_free(&a->skull[1]);
    memset(a, 0, sizeof(*a));
}

/* ---------------------------------------------------------------- drawing */

static uint32_t scale_rgb(uint32_t c, float k)
{
    if (k >= 1.0f)
        return c;
    if (k <= 0.0f)
        return 0xff000000u;
    int r = (c >> 16) & 255, g = (c >> 8) & 255, b = c & 255;
    return 0xff000000u | (uint32_t)(r * k + 0.5f) << 16 |
           (uint32_t)(g * k + 0.5f) << 8 | (uint32_t)(b * k + 0.5f);
}

void art_background(const art_set *a, uint32_t *fb, float bright)
{
    for (int i = 0; i < ART_W * ART_H; i++)
        fb[i] = scale_rgb(a->title[i], bright);
}

void art_fade(uint32_t *fb, float bright)
{
    if (bright >= 1.0f)
        return;
    for (int i = 0; i < ART_W * ART_H; i++)
        fb[i] = scale_rgb(fb[i], bright);
}

static void blit_pic(const art_set *a, uint32_t *fb, const art_pic *p, int x,
                     int y, float bright)
{
    for (int yy = 0; yy < p->h; yy++) {
        int sy = y + yy;
        if (sy < 0 || sy >= ART_H)
            continue;
        for (int xx = 0; xx < p->w; xx++) {
            int sx = x + xx, v = p->px[yy * p->w + xx];
            if (v >= 0 && sx >= 0 && sx < ART_W)
                fb[sy * ART_W + sx] = scale_rgb(a->pal[v], bright);
        }
    }
}

void art_pic_draw(const art_set *a, uint32_t *fb, const art_pic *p, int x,
                  int y, float bright)
{
    blit_pic(a, fb, p, x, y, bright);
}

static const art_pic *big_glyph(const art_set *a, char ch)
{
    unsigned char c = (unsigned char)ch;
    if (c >= 'a' && c <= 'z')
        return a->small[c - 32].px ? &a->small[c - 32] : NULL;
    if (c < 128 && a->big[c].px)
        return &a->big[c];
    return NULL;
}

int art_big_width(const art_set *a, const char *s)
{
    int x = 0;
    for (; *s; s++) {
        const art_pic *g = big_glyph(a, *s);
        x += g ? g->w - 1 : 7;          /* letters share an outline column */
    }
    return x + 1;
}

int art_big_text(const art_set *a, uint32_t *fb, int x, int y, const char *s,
                 float bright)
{
    for (; *s; s++) {
        const art_pic *g = big_glyph(a, *s);
        if (!g) {
            x += 7;
            continue;
        }
        blit_pic(a, fb, g, x, y - g->h + 1, bright);
        x += g->w - 1;
    }
    return x;
}

static const art_pic *hu_glyph(const art_set *a, char ch)
{
    unsigned char c = (unsigned char)ch;
    if (c >= 'a' && c <= 'z')
        c -= 32;
    return c < 128 && a->hu[c].px ? &a->hu[c] : NULL;
}

int art_small_width(const art_set *a, const char *s)
{
    int x = 0;
    for (; *s; s++) {
        const art_pic *g = hu_glyph(a, *s);
        x += g ? g->w : 4;
    }
    return x;
}

int art_small_text(const art_set *a, uint32_t *fb, int x, int y,
                   const char *s, float bright)
{
    for (; *s; s++) {
        const art_pic *g = hu_glyph(a, *s);
        if (!g) {
            x += 4;
            continue;
        }
        /* the patch offsets place short characters (. , - _ + =) on the
         * line, as DOOM's V_DrawPatch does */
        blit_pic(a, fb, g, x - g->left, y - g->top, bright);
        x += g->w;
    }
    return x;
}

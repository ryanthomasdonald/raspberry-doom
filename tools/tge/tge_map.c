/*
 * tge_map.c - see tge_map.h. (tools/tge/proto/ holds the same steps in
 * Python, where they were worked out.)
 */
#include "tge_map.h"

#include <limits.h>
#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#define SCALE       2           /* DOOM units per TGE unit (across) */
/* ...and up: a little more, so DOOM's 24-unit step lets the player up what
 * TGE does and no more. TGE blocks anything over 10 units (a box blocks if
 * its top is that far over the feet) and its floors step by 4s: 8 is 16.8
 * here, climbed; 12 (its alcoves' counters, window sills) 25 or more, not;
 * and down any. */
#define SCALE_Z     2.1
#define SKY_H       128         /* TGE height of an open sky */
#define SIMPLIFY    1.0         /* straightening tolerance, cells */
#define NEG         (-1e9)
#define POS         (1e9)

enum { L_FLOOR, L_WALLS, L_CEILING, L_DOORS, L_SECRET, L_OBJECTS, L_COLLISION, L_COUNT };
static const char *layer_names[L_COUNT] = {
    "Floor", "Walls", "Ceiling", "Doors", "Secret", "Objects", "Collision" };

enum { F_BACK, F_FRONT, F_LEFT, F_RIGHT, F_TOP, F_BOTTOM };

typedef struct {
    int layer;
    const char *tags;
    const char *what;           /* its instance variable "type" ("cheese"...) */
    double x, y, w, h, a, ox, oy, z0, z1;
    double face[6];             /* the faces' object types (sid; -1: not drawn) */
} box_t;

/* ------------------------------------------------------------ the boxes */

static const jnode *find_layer(const jnode *l, const char *name)
{
    if (!strcmp(json_getstr(l, "name", ""), name))
        return l;
    const jnode *subs = json_get(l, "subLayers");
    for (int i = 0; subs && i < subs->count; i++) {
        const jnode *r = find_layer(json_at(subs, i), name);
        if (r)
            return r;
    }
    return NULL;
}

static int load_boxes(const jnode *level, const char *want, box_t **out, double *px, double *py)
{
    const jnode *top = json_at(json_get(level, "layers"), 0);
    int n = 0, cap = 0;
    box_t *b = NULL;
    static const char *fk[6] = { "object-back", "object-front", "object-left",
                                 "object-right", "object-top", "object-bottom" };
    static const char *fs[6] = { "face-back", "face-front", "face-left",
                                 "face-right", "face-top", "face-bottom" };
    *px = *py = NAN;
    for (int L = 0; L < L_COUNT; L++) {
        const jnode *layer = find_layer(top, layer_names[L]);
        const jnode *inst = json_get(layer, "instances");
        for (int i = 0; inst && i < inst->count; i++) {
            const jnode *in = json_at(inst, i), *w = json_get(in, "world"),
                        *p = json_get(in, "properties");
            const char *type = json_getstr(in, "type", "");
            if (L == L_OBJECTS && !strcmp(type, "Player")) {
                *px = json_getnum(w, "x", 0);
                *py = json_getnum(w, "y", 0);
            }
            if (strcmp(type, want))
                continue;
            if (n == cap) {
                cap = cap ? cap * 2 : 256;
                b = realloc(b, sizeof(*b) * (size_t)cap);
                if (!b)
                    return -1;
            }
            box_t *x = &b[n++];
            x->layer = L;
            x->tags = json_getstr(in, "tags", "");
            x->what = json_getstr(json_get(in, "instanceVariables"), "type", "");
            x->x = json_getnum(w, "x", 0);
            x->y = json_getnum(w, "y", 0);
            x->w = json_getnum(w, "width", 0);
            x->h = json_getnum(w, "height", 0);
            x->a = json_getnum(w, "angle", 0);
            x->ox = json_getnum(w, "originX", 0);
            x->oy = json_getnum(w, "originY", 0);
            x->z0 = json_getnum(w, "zElevation", 0);
            x->z1 = x->z0 + json_getnum(p, "z-height", 0);
            for (int k = 0; k < 6; k++)     /* (only the faces it draws) */
                x->face[k] = json_bool(json_get(p, fs[k]), 0) ? json_getnum(p, fk[k], -1) : -1;
            /* a mirrored box (TGE has 41: a negative width or height)
             * covers the same ground as its unmirrored twin with the
             * origin on the other side, and its faces on those sides
             * swapped. (Left as they were, they covered no cells at all:
             * walls went missing, and the pictures on them hung in the
             * air.) */
            if (x->w < 0) {
                double t = x->face[F_LEFT];
                x->w = -x->w, x->ox = 1 - x->ox;
                x->face[F_LEFT] = x->face[F_RIGHT], x->face[F_RIGHT] = t;
            }
            if (x->h < 0) {
                double t = x->face[F_TOP];
                x->h = -x->h, x->oy = 1 - x->oy;
                x->face[F_TOP] = x->face[F_BOTTOM], x->face[F_BOTTOM] = t;
            }
        }
    }
    *out = b;
    return n;
}

static void corners(const box_t *b, double c[4][2])
{
    double pts[4][2] = { { -b->ox * b->w, -b->oy * b->h }, { (1 - b->ox) * b->w, -b->oy * b->h },
                         { (1 - b->ox) * b->w, (1 - b->oy) * b->h },
                         { -b->ox * b->w, (1 - b->oy) * b->h } };
    double co = cos(b->a), si = sin(b->a);
    for (int i = 0; i < 4; i++) {
        c[i][0] = b->x + pts[i][0] * co - pts[i][1] * si;
        c[i][1] = b->y + pts[i][0] * si + pts[i][1] * co;
    }
}

/* ------------------------------------------------------------- the grid */

typedef struct {
    int W, H, x0, y0;
    double *floor, *ceil;
    int *floorbox, *ceilbox, *door;
} grid_t;

/* call fn(g, cell index, arg) for every cell whose centre is in box b */
static void cover(const grid_t *g, const box_t *b,
                  void (*fn)(grid_t *, int, const box_t *, void *), void *arg)
{
    double c[4][2], minx = POS, miny = POS, maxx = NEG, maxy = NEG;
    corners(b, c);
    for (int i = 0; i < 4; i++) {
        minx = fmin(minx, c[i][0]), maxx = fmax(maxx, c[i][0]);
        miny = fmin(miny, c[i][1]), maxy = fmax(maxy, c[i][1]);
    }
    int ix0 = (int)floor(minx) - g->x0 - 1, ix1 = (int)ceil(maxx) - g->x0 + 1;
    int iy0 = (int)floor(miny) - g->y0 - 1, iy1 = (int)ceil(maxy) - g->y0 + 1;
    double co = cos(b->a), si = sin(b->a);
    for (int iy = iy0 < 0 ? 0 : iy0; iy <= iy1 && iy < g->H; iy++)
        for (int ix = ix0 < 0 ? 0 : ix0; ix <= ix1 && ix < g->W; ix++) {
            double dx = g->x0 + ix + 0.5 - b->x, dy = g->y0 + iy + 0.5 - b->y;
            double u = dx * co + dy * si, v = -dx * si + dy * co;
            if (u >= -b->ox * b->w && u < (1 - b->ox) * b->w
                && v >= -b->oy * b->h && v < (1 - b->oy) * b->h)
                fn((grid_t *)g, iy * g->W + ix, b, arg);
        }
}

static void put_floor(grid_t *g, int i, const box_t *b, void *idx)
{
    if (b->z1 > g->floor[i]) {
        g->floor[i] = b->z1;
        g->floorbox[i] = *(int *)idx;
    }
}

static void put_wall(grid_t *g, int i, const box_t *b, void *idx)
{
    /* on the ground, or with no floor under it (TGE's pedestals and
     * shelves stand on nothing): raises the floor */
    if (g->floor[i] <= NEG || b->z0 <= g->floor[i] + 4) {
        if (b->z1 > g->floor[i]) {
            g->floor[i] = b->z1;
            g->floorbox[i] = *(int *)idx;
        }
    } else if (b->z0 < g->ceil[i]) {    /* hanging: a ceiling */
        g->ceil[i] = b->z0;
        g->ceilbox[i] = *(int *)idx;
    }
}

static void put_ceiling(grid_t *g, int i, const box_t *b, void *idx)
{
    if (b->z0 > g->floor[i] + 1 && b->z0 < g->ceil[i]) {
        g->ceil[i] = b->z0;
        g->ceilbox[i] = *(int *)idx;
    }
}

static void put_door(grid_t *g, int i, const box_t *b, void *id)
{
    if (g->floor[i] > NEG)
        g->door[i] = *(int *)id;
}

static int cmp_z0(const void *a, const void *b)
{
    const box_t *x = *(box_t *const *)a, *y = *(box_t *const *)b;
    return x->z0 < y->z0 ? -1 : x->z0 > y->z0;
}

/* Do boxes a and b overlap (seen from above)? A corner of one in the
 * other, or their middles in each other */
static int in_box(const box_t *b, double x, double y)
{
    double dx = x - b->x, dy = y - b->y, co = cos(b->a), si = sin(b->a);
    double u = dx * co + dy * si, v = -dx * si + dy * co;
    return u >= -b->ox * b->w - 0.5 && u <= (1 - b->ox) * b->w + 0.5
        && v >= -b->oy * b->h - 0.5 && v <= (1 - b->oy) * b->h + 0.5;
}

static int boxes_overlap(const box_t *a, const box_t *b)
{
    double ca[4][2], cb[4][2];
    corners(a, ca);
    corners(b, cb);
    for (int k = 0; k < 4; k++)
        if (in_box(b, ca[k][0], ca[k][1]) || in_box(a, cb[k][0], cb[k][1]))
            return 1;
    double ma[2] = { (ca[0][0] + ca[2][0]) / 2, (ca[0][1] + ca[2][1]) / 2 };
    double mb[2] = { (cb[0][0] + cb[2][0]) / 2, (cb[0][1] + cb[2][1]) / 2 };
    return in_box(b, ma[0], ma[1]) || in_box(a, mb[0], mb[1]);
}

/* ---------------------------------------------------------- the textures */

/* the object type a face of b shows (-1: none) */
static double face_sid(const box_t *b, int f)
{
    return b->face[f];
}

/* a box's glass face (TGE's see-through panes): its sid, or -1 */
static double glass_sid(const tge_textures *tx, const box_t *b)
{
    if (!tx || !tx->glass)
        return -1;
    for (int f = 0; f < 6; f++)
        if (b->face[f] >= 0 && tx->glass(b->face[f], 0, 0, tx->ctx))
            return b->face[f];
    return -1;
}

/* The wall texture of box b seen from direction (nx, ny) (grid/TGE
 * coordinates, pointing from the box to the viewer): its face turned that
 * way, else another side face it has. */
static const char *box_wall_face(const tge_textures *tx, const box_t *b, double nx, double ny, int *face)
{
    double co = cos(b->a), si = sin(b->a);
    double u = nx * co + ny * si, v = -nx * si + ny * co;
    int f = fabs(u) > fabs(v) ? (u > 0 ? F_RIGHT : F_LEFT) : (v > 0 ? F_BOTTOM : F_TOP);
    int order[6] = { f, F_LEFT, F_RIGHT, F_TOP, F_BOTTOM, F_FRONT };
    if (face)
        *face = f;
    for (int i = 0; i < 6; i++) {
        double sid = face_sid(b, order[i]);
        const char *t = sid >= 0 ? tx->wall(sid, tx->ctx) : NULL;
        if (t)
            return t;
    }
    return tx->wall_default;
}

static const char *box_wall(const tge_textures *tx, const box_t *b, double nx, double ny)
{
    return box_wall_face(tx, b, nx, ny, NULL);
}

/* Where along its face a wall's picture is at TGE point (x, y), going
 * (dx, dy): TGE's faces start their pictures at the face's start (its
 * box's corner); DOOM starts a line's at its first vertex, plus the side's
 * x offset. The offset that carries the picture on across the lines a face
 * was traced into (DOOM units). */
static int face_offset(const box_t *b, int face, double x, double y, double dx, double dy)
{
    double co = cos(b->a), si = sin(b->a), ax, ay, start;
    if (face == F_LEFT || face == F_RIGHT)
        ax = -si, ay = co, start = -b->oy * b->h;      /* (along the box's y) */
    else
        ax = co, ay = si, start = -b->ox * b->w;       /* (along its x) */
    double t = (x - b->x) * ax + (y - b->y) * ay - start;
    long off = lrint((dx * ax + dy * ay >= 0 ? t : -t) * SCALE);
    return (int)(((off % 1024) + 1024) % 1024);
}

/* The face of box b turned toward (nx, ny), and the order to try the
 * others in */
static void face_order(const box_t *b, double nx, double ny, int order[6])
{
    double co = cos(b->a), si = sin(b->a);
    double u = nx * co + ny * si, v = -nx * si + ny * co;
    int f = fabs(u) > fabs(v) ? (u > 0 ? F_RIGHT : F_LEFT) : (v > 0 ? F_BOTTOM : F_TOP);
    int o[6] = { f, F_LEFT, F_RIGHT, F_TOP, F_BOTTOM, F_FRONT };
    memcpy(order, o, sizeof(o));
}

/* A door's face seen from (nx, ny): its picture at the face's size, else
 * its wall texture */
static const char *box_door(const tge_textures *tx, const box_t *b, double nx, double ny)
{
    int order[6];
    face_order(b, nx, ny, order);
    for (int i = 0; tx->door && i < 6; i++) {
        double sid = face_sid(b, order[i]);
        int fw = order[i] == F_LEFT || order[i] == F_RIGHT ? (int)lrint(b->h * SCALE)
                                                           : (int)lrint(b->w * SCALE);
        const char *t = sid >= 0 ? tx->door(sid, fw, (int)lrint((b->z1 - b->z0) * SCALE_Z), -1, NULL, tx->ctx)
                                 : NULL;
        if (t)
            return t;
    }
    return box_wall(tx, b, nx, ny);
}

/* The flat of box b: its top (front) or underside (back), else any face */
static const char *box_flat(const tge_textures *tx, const box_t *b, int top)
{
    int order[6] = { top ? F_FRONT : F_BACK, top ? F_BACK : F_FRONT,
                     F_LEFT, F_RIGHT, F_TOP, F_BOTTOM };
    for (int i = 0; i < 6; i++) {
        double sid = face_sid(b, order[i]);
        /* (its picture from the box's corner, when the box is square to
         * the world: DOOM's flats don't turn) */
        const char *t = sid < 0 ? NULL
            : tx->flat_at && fabs(sin(b->a)) < 1e-6 && cos(b->a) > 0
            ? tx->flat_at(sid, b->x - b->ox * b->w, b->y - b->oy * b->h, tx->ctx)
            : tx->flat(sid, tx->ctx);
        if (t)
            return t;
    }
    return tx->flat_default;
}

/* ---------------------------------------------------------- the sectors */

typedef struct {
    int floor, ceil;            /* DOOM units */
    int ftex, ctex;             /* their flats (with textures: which; else the
                                 * boxes giving them) (-1 none; -2 sky) */
    int door;                   /* 0, or which door */
    int fbox, cbox;             /* the boxes giving them (not in the key) */
} cellkey_t;

/* a flat's name as a number (the same name, the same number) */
static int flat_id(const char *name)
{
    static const char *seen[1024];
    static int n;
    for (int i = 0; i < n; i++)
        if (!strcmp(seen[i], name))
            return i;
    if (n == 1024)
        return 1023;
    seen[n] = name;
    return n++;
}

typedef struct {
    cellkey_t k;
    int secret;
} sector_info;

static int key_eq(const cellkey_t *a, const cellkey_t *b)
{
    return a->floor == b->floor && a->ceil == b->ceil && a->ftex == b->ftex
        && a->ctex == b->ctex && a->door == b->door;
}

/* A line's textures (upper, lower, middle; "-" none) on its front side
 * (ft) and back side (bt): the boxes behind it, seen from each side. The
 * line runs from grid point (ax, ay) to (bx, by), between sectors front
 * and back (0: solid). tx NULL: the shareware's (stage 1). */
/* Is there nothing at all (no floor, no wall: TGE's void) behind the
 * boundary from cell grid (ax, ay)-(bx, by), seen from region front? */
static int void_behind(const grid_t *g, const int *lab, int ax, int ay, int bx, int by, int front)
{
    double mx = (ax + bx) * 0.5, my = (ay + by) * 0.5, len = hypot(bx - ax, by - ay);
    if (len <= 0)
        return 0;
    double qx = -(by - ay) / len, qy = (bx - ax) / len;
    static const double reach[4] = { 0.5, 1.0, 1.7, 2.5 };
    for (int r = 0; r < 4; r++)
        for (int s = -1; s <= 1; s += 2) {
            int i1 = (int)floor(mx + s * reach[r] * qx), j1 = (int)floor(my + s * reach[r] * qy);
            int i2 = (int)floor(mx - s * reach[r] * qx), j2 = (int)floor(my - s * reach[r] * qy);
            if (i1 < 0 || j1 < 0 || i1 >= g->W || j1 >= g->H)
                return 1;               /* (off the grid: nothing there) */
            if (i2 < 0 || j2 < 0 || i2 >= g->W || j2 >= g->H)
                continue;
            if (lab[j1 * g->W + i1] == 0 && lab[j2 * g->W + i2] == front)
                return g->floor[j1 * g->W + i1] <= NEG;
        }
    return 0;
}

/* box's wall texture seen from (nx, ny) (the default with no box); the
 * first one a side takes is its anchor (box, face), for its x offset */
static const char *wall_at(const tge_textures *tx, const box_t *boxes, int box, double nx, double ny,
                           int anchor[2])
{
    if (box < 0)
        return tx->wall_default;
    int f;
    const char *t = box_wall_face(tx, &boxes[box], nx, ny, &f);
    if (anchor[0] < 0)
        anchor[0] = box, anchor[1] = f;
    return t;
}

static void line_textures(const tge_textures *tx, const grid_t *g, const int *lab,
                          const box_t *boxes, const sector_info *sec, const int *door_box,
                          int ax, int ay, int bx, int by, int front, int back, int special,
                          const char *ft[3], const char *bt[3], int anchor[2][2])
{
    for (int i = 0; i < 3; i++)
        ft[i] = bt[i] = "-";
    anchor[0][0] = anchor[1][0] = -1;
    if (!tx) {
        if (back) {
            ft[0] = special ? "BIGDOOR2" : "STARTAN3";      /* (the door's face) */
            ft[1] = bt[0] = bt[1] = "STARTAN3";
        } else
            ft[2] = "STARTAN3";
        return;
    }
    /* the cells either side of its middle (a straightened line can be a
     * cell or two off the cells' boundary: further out if need be) */
    double mx = (ax + bx) * 0.5, my = (ay + by) * 0.5, len = hypot(bx - ax, by - ay);
    double qx = -(by - ay) / len, qy = (bx - ax) / len, nx = 0, ny = 0;
    int cf = -1, cb = -1;
    static const double reach[4] = { 0.5, 1.0, 1.7, 2.5 };
    for (int r = 0; r < 4 && cb < 0; r++)
        for (int s = -1; s <= 1 && cb < 0; s += 2) {
            double x1 = mx + s * reach[r] * qx, y1 = my + s * reach[r] * qy;
            double x2 = mx - s * reach[r] * qx, y2 = my - s * reach[r] * qy;
            int i1 = (int)floor(x1), j1 = (int)floor(y1), i2 = (int)floor(x2), j2 = (int)floor(y2);
            if (i1 < 0 || j1 < 0 || i2 < 0 || j2 < 0 || i1 >= g->W || i2 >= g->W
                || j1 >= g->H || j2 >= g->H)
                continue;
            int c1 = j1 * g->W + i1, c2 = j2 * g->W + i2;
            if (lab[c1] == back && lab[c2] == front)
                cb = c1, cf = c2, nx = -s * qx, ny = -s * qy;
        }
    if (cb < 0) {
        if (back)
            ft[0] = ft[1] = bt[0] = bt[1] = tx->wall_default;
        else
            ft[2] = tx->wall_default;
        return;
    }
    /* (each side's picture's box and face: the first it takes) */
#define WALL(box, sx, sy) wall_at(tx, boxes, (box), (sx), (sy), anchor[(sx) == nx && (sy) == ny ? 0 : 1])
    if (!back) {
        int b = g->floorbox[cb] >= 0 && g->floor[cb] > NEG ? g->floorbox[cb] : g->ceilbox[cb];
        ft[2] = WALL(b, nx, ny);
        return;
    }
    const cellkey_t *F = &sec[front - 1].k, *B = &sec[back - 1].k;
    if (B->door)
        ft[0] = box_door(tx, &boxes[door_box[B->door]], nx, ny);
    else if (B->ceil < F->ceil)
        ft[0] = WALL(g->ceilbox[cb], nx, ny);
    if (B->floor > F->floor)
        ft[1] = WALL(g->floorbox[cb], nx, ny);
    if (F->door)
        bt[0] = box_door(tx, &boxes[door_box[F->door]], -nx, -ny);
    else if (F->ceil < B->ceil)
        bt[0] = WALL(g->ceilbox[cf], -nx, -ny);
    if (F->floor > B->floor)
        bt[1] = WALL(g->floorbox[cf], -nx, -ny);
#undef WALL
    /* (a door's sides always: it can open to any height) */
    if (B->door && ft[0][0] == '-')
        ft[0] = tx->wall_default;
}

/* ------------------------------------------------- the boundary graph */

typedef struct {
    int W, H;
    const int *lab;             /* W*H cell labels (0 solid) */
    uint8_t *vseen, *hseen;     /* edges walked */
} bgraph;

static int L(const bgraph *g, int x, int y)
{
    return x < 0 || y < 0 || x >= g->W || y >= g->H ? 0 : g->lab[y * g->W + x];
}

/* the four unit edges at grid point (x, y): 0 up, 1 right, 2 down, 3 left;
 * an edge exists where the cells on its two sides differ. *a, *b: those
 * cells' labels (sorted), the pair the edge separates. */
static int edge_at(const bgraph *g, int x, int y, int dir, int *a, int *b)
{
    int p, q;
    switch (dir) {
      case 0: p = L(g, x - 1, y - 1), q = L(g, x, y - 1); break;   /* vertical, above */
      case 2: p = L(g, x - 1, y), q = L(g, x, y); break;           /* vertical, below */
      case 1: p = L(g, x, y - 1), q = L(g, x, y); break;           /* horizontal, right */
      default: p = L(g, x - 1, y - 1), q = L(g, x - 1, y); break;  /* horizontal, left */
    }
    if (p == q)
        return 0;
    *a = p < q ? p : q;
    *b = p < q ? q : p;
    return 1;
}

static const int DX[4] = { 0, 1, 0, -1 }, DY[4] = { -1, 0, 1, 0 };

static uint8_t *seen_of(bgraph *g, int x, int y, int dir, size_t *bit)
{
    /* vertical edges: grid x 0..W, rows y 0..H-1; horizontal: x 0..W-1,
     * rows 0..H */
    switch (dir) {
      case 0: *bit = (size_t)(y - 1) * (g->W + 1) + x; return g->vseen;
      case 2: *bit = (size_t)y * (g->W + 1) + x; return g->vseen;
      case 1: *bit = (size_t)y * g->W + x; return g->hseen;
      default: *bit = (size_t)y * g->W + x - 1; return g->hseen;
    }
}

static int seen(bgraph *g, int x, int y, int dir, int mark)
{
    size_t bit;
    uint8_t *s = seen_of(g, x, y, dir, &bit);
    int was = s[bit >> 3] >> (bit & 7) & 1;
    if (mark)
        s[bit >> 3] |= (uint8_t)(1 << (bit & 7));
    return was;
}

static int is_junction(const bgraph *g, int x, int y)
{
    int n = 0, pa = -1, pb = -1, a, b, same = 1;
    for (int d = 0; d < 4; d++)
        if (edge_at(g, x, y, d, &a, &b)) {
            if (n && (a != pa || b != pb))
                same = 0;
            pa = a, pb = b;
            n++;
        }
    return n != 2 || !same;
}

/* ---------------------------------------------------------- the output */

typedef struct {
    int *x, *y;                 /* polyline points, grid coordinates */
    double *sx, *sy;            /* ...snapped to TGE's edges (snap_chain) */
    int n, cap;
} poly;

static void poly_add(poly *p, int x, int y)
{
    if (p->n == p->cap) {
        p->cap = p->cap ? p->cap * 2 : 64;
        p->x = realloc(p->x, sizeof(int) * (size_t)p->cap);
        p->y = realloc(p->y, sizeof(int) * (size_t)p->cap);
        p->sx = realloc(p->sx, sizeof(double) * (size_t)p->cap);
        p->sy = realloc(p->sy, sizeof(double) * (size_t)p->cap);
    }
    p->x[p->n] = x;
    p->y[p->n] = y;
    p->n++;
}

/* Douglas-Peucker over points [i, j]: marks the ones kept */
static void dp(const poly *p, int i, int j, uint8_t *keep)
{
    if (j <= i + 1)
        return;
    double ax = p->sx[i], ay = p->sy[i], dx = p->sx[j] - ax, dy = p->sy[j] - ay;
    double len = hypot(dx, dy), best = -1;
    int bi = -1;
    for (int k = i + 1; k < j; k++) {
        double ex = p->sx[k] - ax, ey = p->sy[k] - ay;
        double d = len > 0 ? fabs(dx * ey - dy * ex) / len : hypot(ex, ey);
        if (d > best)
            best = d, bi = k;
    }
    if (best > SIMPLIFY) {
        keep[bi] = 1;
        dp(p, i, bi, keep);
        dp(p, bi, j, keep);
    }
}

typedef struct {
    uint8_t *d;
    size_t n, cap;
} buf;

static void put(buf *b, const void *p, size_t n)
{
    if (b->n + n > b->cap) {
        b->cap = b->cap ? b->cap * 2 : 4096;
        while (b->cap < b->n + n)
            b->cap *= 2;
        b->d = realloc(b->d, b->cap);
    }
    memcpy(b->d + b->n, p, n);
    b->n += n;
}

static void put16(buf *b, int v)
{
    uint8_t x[2] = { (uint8_t)v, (uint8_t)(v >> 8) };
    put(b, x, 2);
}

static void put8s(buf *b, const char *s)
{
    char n[8] = { 0 };
    size_t l = strlen(s);
    memcpy(n, s, l < 8 ? l : 8);
    put(b, n, 8);
}

/* vertices: grid point -> index (open addressing on the point id) */
typedef struct {
    int64_t *key;
    int *val;
    size_t cap;
} vmap;

/* ...and DOOM position -> index: two grid points snapped to one spot are
 * one vertex (else a line of no length between them, which DOOM's node
 * builder can't take) */
#define POSCAP (1 << 18)
static int64_t *pos_key;
static int *pos_val;

static int vmap_get(vmap *m, int64_t k, int make, int *count, buf *out, int wx, int wy)
{
    size_t h = (size_t)(k * 0x9e3779b97f4a7c15ull) & (m->cap - 1);
    while (m->key[h] != -1 && m->key[h] != k)
        h = (h + 1) & (m->cap - 1);
    if (m->key[h] == k)
        return m->val[h];
    if (!make)
        return -1;
    int64_t pk = ((int64_t)(uint16_t)wx << 16) | (uint16_t)wy;
    size_t q = (size_t)(pk * 0x9e3779b97f4a7c15ull) & (POSCAP - 1);
    while (pos_key[q] != -1 && pos_key[q] != pk)
        q = (q + 1) & (POSCAP - 1);
    m->key[h] = k;
    if (pos_key[q] == pk)
        return m->val[h] = pos_val[q];
    pos_key[q] = pk;
    pos_val[q] = m->val[h] = (*count)++;
    put16(out, wx);
    put16(out, wy);
    return m->val[h];
}

/* ------------------------------------------------ snapping to TGE's edges
 *
 * The cells' boundaries step: an edge at an angle comes out as a staircase,
 * and where the regions beside it change every few cells (rotated rims
 * over grass, say) its chains are too short to straighten. So each chain's
 * points are first put back on the edges of TGE's boxes they came from:
 * a point near two edges that cross, on the crossing (a corner); else, near
 * an edge running its way, on that edge. Collinear points then straighten
 * away, short chains or long. */

typedef struct {
    double ax, ay, ux, uy, len;  /* grid coordinates; unit direction */
} edge_t;

typedef struct {
    edge_t *e;
    int ne;
    int bw, bh, bs;              /* buckets of bs cells */
    int *start, *list;
} edges_t;

static void edges_build(edges_t *E, const box_t *boxes, int nb, int x0, int y0, int W, int H)
{
    E->e = malloc(sizeof(edge_t) * (size_t)nb * 4);
    E->ne = 0;
    for (int i = 0; i < nb; i++) {
        double c[4][2];
        corners(&boxes[i], c);
        for (int k = 0; k < 4; k++) {
            double ax = c[k][0] - x0, ay = c[k][1] - y0, bx = c[(k + 1) & 3][0] - x0, by = c[(k + 1) & 3][1] - y0;
            double len = hypot(bx - ax, by - ay);
            if (len < 1)
                continue;
            E->e[E->ne++] = (edge_t){ ax, ay, (bx - ax) / len, (by - ay) / len, len };
        }
    }
    E->bs = 8;
    E->bw = W / E->bs + 2, E->bh = H / E->bs + 2;
    int nbk = E->bw * E->bh;
    int *count = calloc((size_t)nbk + 1, sizeof(int));
    for (int pass = 0; pass < 2; pass++) {
        if (pass) {
            E->start = malloc(sizeof(int) * ((size_t)nbk + 1));
            int t = 0;
            for (int b = 0; b < nbk; b++)
                E->start[b] = t, t += count[b], count[b] = E->start[b];
            E->start[nbk] = t;
            E->list = malloc(sizeof(int) * (size_t)(t ? t : 1));
        }
        for (int k = 0; k < E->ne; k++) {
            const edge_t *e = &E->e[k];
            double bx = e->ax + e->ux * e->len, by = e->ay + e->uy * e->len;
            int i0 = (int)floor((fmin(e->ax, bx) - 3) / E->bs), i1 = (int)floor((fmax(e->ax, bx) + 3) / E->bs);
            int j0 = (int)floor((fmin(e->ay, by) - 3) / E->bs), j1 = (int)floor((fmax(e->ay, by) + 3) / E->bs);
            for (int j = j0 < 0 ? 0 : j0; j <= j1 && j < E->bh; j++)
                for (int i = i0 < 0 ? 0 : i0; i <= i1 && i < E->bw; i++) {
                    if (pass)
                        E->list[count[j * E->bw + i]++] = k;
                    else
                        count[j * E->bw + i]++;
                }
        }
    }
    free(count);
}

static void edges_free(edges_t *E)
{
    free(E->e);
    free(E->start);
    free(E->list);
}

#define SNAP_NEAR   1.6         /* an edge this near a point (cells)... */
#define SNAP_CORNER 2.0         /* ...a crossing this near */

/* point (x, y) on the edges near it; (dx, dy): the chain's way there.
 * *used: the edge it went on (-1: a corner or none). want >= 0: that edge,
 * if it's one of the near ones running its way */
static void snap_point(const edges_t *E, double x, double y, double dx, double dy,
                       double *ox, double *oy, int want, int *used)
{
    *ox = x, *oy = y;
    *used = -1;
    int bi = (int)floor(x / E->bs), bj = (int)floor(y / E->bs);
    if (bi < 0 || bj < 0 || bi >= E->bw || bj >= E->bh)
        return;
    int b = bj * E->bw + bi, near[64], nn = 0;
    for (int q = E->start[b]; q < E->start[b + 1] && nn < 64; q++) {
        const edge_t *e = &E->e[E->list[q]];
        double t = (x - e->ax) * e->ux + (y - e->ay) * e->uy;
        if (t < -SNAP_CORNER || t > e->len + SNAP_CORNER)
            continue;
        double d = fabs((x - e->ax) * e->uy - (y - e->ay) * e->ux);
        if (d <= SNAP_NEAR)
            near[nn++] = E->list[q];
    }
    /* a corner: two of them crossing near it */
    double best = SNAP_CORNER, cx = 0, cy = 0;
    for (int i = 0; i < nn; i++)
        for (int j = i + 1; j < nn; j++) {
            const edge_t *a = &E->e[near[i]], *c = &E->e[near[j]];
            double den = a->ux * c->uy - a->uy * c->ux;
            if (fabs(den) < 0.3)
                continue;
            double t = ((c->ax - a->ax) * c->uy - (c->ay - a->ay) * c->ux) / den;
            double ix = a->ax + a->ux * t, iy = a->ay + a->uy * t, d = hypot(ix - x, iy - y);
            if (d < best)
                best = d, cx = ix, cy = iy;
        }
    if (best < SNAP_CORNER) {
        *ox = cx, *oy = cy;
        return;
    }
    /* else an edge its way (the wanted one, if it's near) */
    double dl = hypot(dx, dy), bd = SNAP_NEAR + 1;
    if (dl <= 0)
        return;
    for (int i = 0; i < nn; i++) {
        const edge_t *e = &E->e[near[i]];
        if (fabs((dx * e->ux + dy * e->uy) / dl) < 0.9)
            continue;
        double d = fabs((x - e->ax) * e->uy - (y - e->ay) * e->ux);
        if (near[i] == want)
            d = -1;
        if (d < bd) {
            double t = (x - e->ax) * e->ux + (y - e->ay) * e->uy;
            bd = d, *ox = e->ax + e->ux * t, *oy = e->ay + e->uy * t, *used = near[i];
        }
    }
}

/* A chain's points on TGE's edges. Each first takes its nearest edge; then
 * the edge most of its neighbours took (a run of points beside two edges
 * a step apart, a walkway's and the water's, would otherwise hop between
 * them: a sawtooth). */
static void snap_chain(const edges_t *E, poly *p)
{
    int *first = malloc(sizeof(int) * (size_t)p->n);
    for (int k = 0; k < p->n; k++) {
        int a = k - 4 < 0 ? 0 : k - 4, b = k + 4 >= p->n ? p->n - 1 : k + 4;
        snap_point(E, p->x[k], p->y[k], p->x[b] - p->x[a], p->y[b] - p->y[a], &p->sx[k], &p->sy[k],
                   -1, &first[k]);
    }
    for (int k = 0; k < p->n; k++) {
        if (first[k] < 0)
            continue;                   /* (a corner, or nothing near) */
        int a = k - 4 < 0 ? 0 : k - 4, b = k + 4 >= p->n ? p->n - 1 : k + 4;
        int want = first[k], wn = 0;
        for (int i = a; i <= b; i++) {
            if (first[i] < 0)
                continue;
            int c = 0;
            for (int j = a; j <= b; j++)
                c += first[j] == first[i];
            if (c > wn || (c == wn && first[i] < want))
                wn = c, want = first[i];
        }
        int used;
        snap_point(E, p->x[k], p->y[k], p->x[b] - p->x[a], p->y[b] - p->y[a], &p->sx[k], &p->sy[k],
                   want, &used);
    }
    free(first);
}

int tge_build_map(const jnode *level, const tge_textures *tx, tge_map *out)
{
    box_t *boxes = NULL;
    double px, py;
    int nb = load_boxes(level, "Ground", &boxes, &px, &py);
    memset(out, 0, sizeof(*out));
    if (nb <= 0 || isnan(px)) {
        fprintf(stderr, "tge: the level has no boxes or no player start\n");
        free(boxes);
        return -1;
    }

    /* the grid around every box */
    double minx = POS, miny = POS, maxx = NEG, maxy = NEG;
    for (int i = 0; i < nb; i++) {
        double c[4][2];
        corners(&boxes[i], c);
        for (int k = 0; k < 4; k++) {
            minx = fmin(minx, c[k][0]), maxx = fmax(maxx, c[k][0]);
            miny = fmin(miny, c[k][1]), maxy = fmax(maxy, c[k][1]);
        }
    }
    grid_t g;
    g.x0 = (int)floor(minx) - 8;
    g.y0 = (int)floor(miny) - 8;
    g.W = (int)ceil(maxx) + 8 - g.x0;
    g.H = (int)ceil(maxy) + 8 - g.y0;
    size_t N = (size_t)g.W * g.H;
    g.floor = malloc(N * sizeof(double));
    g.ceil = malloc(N * sizeof(double));
    g.floorbox = malloc(N * sizeof(int));
    g.ceilbox = malloc(N * sizeof(int));
    g.door = calloc(N, sizeof(int));
    if (!g.floor || !g.ceil || !g.floorbox || !g.ceilbox || !g.door)
        return -1;
    for (size_t i = 0; i < N; i++) {
        g.floor[i] = NEG;
        g.ceil[i] = POS;
        g.floorbox[i] = g.ceilbox[i] = -1;
    }

    /* 1. floors (and ground objects) */
    for (int i = 0; i < nb; i++)
        if (boxes[i].layer == L_FLOOR || boxes[i].layer == L_OBJECTS)
            cover(&g, &boxes[i], put_floor, &i);
    /* 2. walls, lowest first: on the ground they raise the floor; hanging
     *    ones are ceilings */
    box_t **walls = malloc(sizeof(box_t *) * (size_t)nb);
    int nw = 0;
    for (int i = 0; i < nb; i++)
        if (boxes[i].layer == L_WALLS && glass_sid(tx, &boxes[i]) < 0)
            walls[nw++] = &boxes[i];     /* (glass: a line of its own, below) */
    qsort(walls, (size_t)nw, sizeof(*walls), cmp_z0);
    for (int k = 0; k < nw; k++) {
        int i = (int)(walls[k] - boxes);
        cover(&g, walls[k], put_wall, &i);
    }
    free(walls);
    /* 3. ceilings */
    for (int i = 0; i < nb; i++)
        if (boxes[i].layer == L_CEILING)
            cover(&g, &boxes[i], put_ceiling, &i);
    /* 4. doors: one per tag (doorFirst, doorGift...), each untagged
     *    secret wall its own */
    int ndoors = 0;
    const char *door_tag[64];
    int door_secret[65] = { 0 }, door_box[65] = { 0 }, door_window[65] = { 0 };
    double door_glass[65];
    int *box_door_id = calloc((size_t)nb + 1, sizeof(int));
    for (int i = 0; i < nb; i++) {
        if (boxes[i].layer != L_DOORS && boxes[i].layer != L_SECRET)
            continue;
        int id = 0;
        if (boxes[i].tags[0])
            for (int k = 0; k < ndoors; k++)
                if (door_tag[k] && !strcmp(door_tag[k], boxes[i].tags))
                    id = k + 1;
        /* (untagged ones that overlap: one secret wall, of a straight box
         * and a turned one, say) */
        if (!boxes[i].tags[0])
            for (int j = 0; j < i && !id; j++)
                if (box_door_id[j] && !boxes[j].tags[0] && boxes_overlap(&boxes[i], &boxes[j]))
                    id = box_door_id[j];
        if (!id) {
            if (ndoors == 64)
                continue;
            door_tag[ndoors] = boxes[i].tags[0] ? boxes[i].tags : NULL;
            id = ++ndoors;
            door_box[id] = i;
            door_secret[id] = boxes[i].layer == L_SECRET
                || strstr(boxes[i].tags, "Secret") != NULL;
            door_glass[id] = -1;
        }
        box_door_id[i] = id;
        if (glass_sid(tx, &boxes[i]) >= 0)
            door_glass[id] = glass_sid(tx, &boxes[i]);
    }
    /* a door whose picture has a window (TGE's wide doors: a pane of glass
     * in it) is a line of its own, below: DOOM's doors are solid */
    for (int id = 1; tx && tx->door && id <= ndoors; id++) {
        const box_t *b = &boxes[door_box[id]];
        double sid = b->w < b->h ? (b->face[F_LEFT] >= 0 ? b->face[F_LEFT] : b->face[F_RIGHT])
                                 : (b->face[F_TOP] >= 0 ? b->face[F_TOP] : b->face[F_BOTTOM]);
        int seethru = 0;
        if (sid >= 0 && tx->door(sid, 0, 0, door_glass[id], &seethru, tx->ctx) && seethru)
            door_window[id] = 1;
    }
    for (int i = 0; i < nb; i++)
        if (box_door_id[i] && !door_window[box_door_id[i]])
            cover(&g, &boxes[i], put_door, &box_door_id[i]);

    /* the cells' keys */
    cellkey_t *keys = malloc(N * sizeof(cellkey_t));
    for (size_t i = 0; i < N; i++) {
        cellkey_t *k = &keys[i];
        memset(k, 0, sizeof(*k));
        if (g.floor[i] <= NEG)
            continue;
        int sky = g.ceil[i] >= POS;
        k->floor = (int)lrint(g.floor[i] * SCALE_Z);
        k->ceil = sky ? (int)lrint(SKY_H * SCALE_Z) : (int)lrint(g.ceil[i] * SCALE_Z);
        if (k->ceil - k->floor < 1) {
            memset(k, 0, sizeof(*k));
            continue;                   /* solid */
        }
        k->fbox = g.floorbox[i];
        k->cbox = sky ? -2 : g.ceilbox[i];
        k->ftex = k->fbox;
        k->ctex = k->cbox;
        if (tx) {                       /* (one sector per look, not per box) */
            k->ftex = k->fbox >= 0 ? flat_id(box_flat(tx, &boxes[k->fbox], 1)) : -1;
            k->ctex = k->cbox >= 0 ? flat_id(box_flat(tx, &boxes[k->cbox], 0)) : k->cbox;
        }
        k->door = g.door[i];
    }
    /* sectors: the connected cells of one key (flood fill) */
    int *lab = calloc(N, sizeof(int)), *stack = malloc(N * sizeof(int));
    sector_info *sec = NULL;
    int nsec = 0, seccap = 0;
    for (size_t i = 0; i < N; i++) {
        if (lab[i] || (keys[i].floor == 0 && keys[i].ceil == 0 && keys[i].ftex == 0
                       && keys[i].ctex == 0 && keys[i].door == 0))
            continue;
        if (nsec == seccap) {
            seccap = seccap ? seccap * 2 : 256;
            sec = realloc(sec, sizeof(*sec) * (size_t)seccap);
        }
        sec[nsec].k = keys[i];
        sec[nsec].secret = keys[i].door ? door_secret[keys[i].door] : 0;
        int id = ++nsec, sp = 0;
        lab[i] = id;
        stack[sp++] = (int)i;
        while (sp) {
            int c = stack[--sp], cx = c % g.W, cy = c / g.W;
            int nbr[4] = { cx > 0 ? c - 1 : -1, cx < g.W - 1 ? c + 1 : -1,
                           cy > 0 ? c - g.W : -1, cy < g.H - 1 ? c + g.W : -1 };
            for (int d = 0; d < 4; d++) {
                int q = nbr[d];
                if (q >= 0 && !lab[q] && key_eq(&keys[q], &keys[i])) {
                    lab[q] = id;
                    stack[sp++] = q;
                }
            }
        }
    }
    free(stack);
    free(keys);

    /* slivers: a region of a few cells (where a rotated box's edge crosses
     * the grid near another's, as a staircase of one-cell sectors: a third
     * of TGE's sectors, the level's wonky bits) joins the neighbour it
     * shares the most edge with. Doors stay as they are. */
    {
        int *size = calloc((size_t)nsec + 1, sizeof(int)), *into = malloc(((size_t)nsec + 1) * sizeof(int));
        int *edge = calloc((size_t)nsec + 1, sizeof(int)), merged = 0;
        for (size_t i = 0; i < N; i++)
            size[lab[i]]++;
        for (int s = 0; s <= nsec; s++)
            into[s] = s;
        for (int s = 1; s <= nsec; s++) {
            if (size[s] > 8 || sec[s - 1].k.door)
                continue;
            /* its neighbours, by shared edge (cells of other regions next
             * to its cells) */
            int best = 0;
            for (size_t i = 0; i < N; i++) {
                if (lab[i] != s)
                    continue;
                int cx = (int)(i % g.W), cy = (int)(i / g.W);
                int nbr[4] = { cx > 0 ? (int)i - 1 : -1, cx < g.W - 1 ? (int)i + 1 : -1,
                               cy > 0 ? (int)i - g.W : -1, cy < g.H - 1 ? (int)i + g.W : -1 };
                for (int d = 0; d < 4; d++) {
                    int t = nbr[d] < 0 ? 0 : lab[nbr[d]];
                    if (t && t != s && !sec[t - 1].k.door && ++edge[t] > edge[best])
                        best = t;
                }
            }
            for (int t = 0; t <= nsec; t++)
                edge[t] = 0;
            if (!best)
                continue;
            for (size_t i = 0; i < N; i++)
                if (lab[i] == s)
                    lab[i] = best;
            size[best] += size[s];
            size[s] = 0;
            into[s] = 0;
            merged++;
        }
        /* renumber the regions left */
        if (merged) {
            int n = 0;
            for (int s = 1; s <= nsec; s++)
                if (size[s]) {
                    into[s] = ++n;
                    sec[n - 1] = sec[s - 1];
                }
            for (size_t i = 0; i < N; i++)
                lab[i] = into[lab[i]];
            nsec = n;
        }
        free(size);
        free(into);
        free(edge);
    }
    /* a door: one sector, all its pieces (they come apart where its boxes
     * give different flats). DOOM opens a door to the lowest ceiling round
     * it: a piece of itself, shut, kept it shut */
    {
        int *into = malloc(((size_t)nsec + 1) * sizeof(int)), *first = calloc(65, sizeof(int));
        int merged = 0;
        into[0] = 0;
        for (int s = 1; s <= nsec; s++) {
            int d = sec[s - 1].k.door;
            into[s] = s;
            if (!d)
                continue;
            if (!first[d])
                first[d] = s;
            else
                into[s] = first[d], merged++;
        }
        if (merged) {
            int n = 0, *num = calloc((size_t)nsec + 1, sizeof(int));
            for (int s = 1; s <= nsec; s++)
                if (into[s] == s) {
                    num[s] = ++n;
                    sec[n - 1] = sec[s - 1];
                }
            for (size_t i = 0; i < N; i++)
                lab[i] = num[into[lab[i]]];
            nsec = n;
            free(num);
        }
        free(into);
        free(first);
    }

    /* the boundary graph's chains, straightened, as linedefs */
    bgraph bg = { g.W, g.H, lab, calloc(((size_t)(g.W + 1) * g.H) / 8 + 1, 1),
                  calloc(((size_t)g.W * (g.H + 1)) / 8 + 1, 1) };
    vmap vm;
    vm.cap = 1;
    while (vm.cap < 65536)
        vm.cap <<= 1;
    vm.key = malloc(sizeof(int64_t) * vm.cap);
    vm.val = malloc(sizeof(int) * vm.cap);
    memset(vm.key, 0xff, sizeof(int64_t) * vm.cap);     /* -1: empty */
    buf V = { 0 }, LD = { 0 }, SD = { 0 }, SE = { 0 }, TH = { 0 };
    int nverts = 0, nlines = 0, nsides = 0, ndoorlines = 0;
    int borders[64], nborders = 0, nborderlines = 0;   /* (the sky's border sectors) */
    poly p = { 0 };
    pos_key = malloc(sizeof(int64_t) * POSCAP);
    pos_val = malloc(sizeof(int) * POSCAP);
    memset(pos_key, 0xff, sizeof(int64_t) * POSCAP);
    edges_t E;
    edges_build(&E, boxes, nb, g.x0, g.y0, g.W, g.H);

    for (int pass = 0; pass < 2; pass++)       /* from junctions, then loops */
        for (int y = 0; y <= g.H; y++)
            for (int x = 0; x <= g.W; x++) {
                if (pass == 0 && !is_junction(&bg, x, y))
                    continue;
                for (int d0 = 0; d0 < 4; d0++) {
                    int a, b;
                    if (!edge_at(&bg, x, y, d0, &a, &b) || seen(&bg, x, y, d0, 0))
                        continue;
                    /* walk the chain */
                    p.n = 0;
                    poly_add(&p, x, y);
                    int cx = x, cy = y, d = d0;
                    for (;;) {
                        seen(&bg, cx, cy, d, 1);
                        int nx = cx + DX[d], ny = cy + DY[d];
                        poly_add(&p, nx, ny);
                        seen(&bg, nx, ny, (d + 2) & 3, 1);
                        if ((nx == x && ny == y) || is_junction(&bg, nx, ny))
                            break;
                        int nd = -1, a2, b2;
                        for (int e = 0; e < 4; e++)
                            if (e != ((d + 2) & 3) && edge_at(&bg, nx, ny, e, &a2, &b2)
                                && !seen(&bg, nx, ny, e, 0)) {
                                nd = e;
                                break;
                            }
                        if (nd < 0)
                            break;
                        cx = nx, cy = ny, d = nd;
                    }
                    /* which region is on its right (DOOM's front side)? In
                     * grid coordinates (y down) that's the left of the
                     * direction: for the first step (dx, dy), the cell at
                     * its middle + 0.5 * (-dy... see the prototype */
                    int sx = p.x[1] - p.x[0], sy = p.y[1] - p.y[0];
                    double mx = p.x[0] + sx * 0.5 - sy * 0.5, my = p.y[0] + sy * 0.5 + sx * 0.5;
                    int right = L(&bg, (int)floor(mx), (int)floor(my));
                    int left = right == a ? b : a;
                    if (p.n < 2)
                        continue;
                    snap_chain(&E, &p);
                    /* straighten (a loop: at its farthest point too) */
                    uint8_t *keep = calloc((size_t)p.n, 1);
                    keep[0] = keep[p.n - 1] = 1;
                    if (p.x[0] == p.x[p.n - 1] && p.y[0] == p.y[p.n - 1] && p.n > 3) {
                        int far = 0;
                        double fd = -1;
                        for (int k = 1; k < p.n - 1; k++) {
                            double dd = hypot(p.x[k] - p.x[0], p.y[k] - p.y[0]);
                            if (dd > fd)
                                fd = dd, far = k;
                        }
                        keep[far] = 1;
                        dp(&p, 0, far, keep);
                        dp(&p, far, p.n - 1, keep);
                    } else
                        dp(&p, 0, p.n - 1, keep);
                    int prev = -1, prevk = -1;
                    for (int k = 0; k < p.n; k++) {
                        if (!keep[k])
                            continue;
                        int64_t id = (int64_t)p.y[k] * (g.W + 1) + p.x[k];
                        int vx = (int)lrint((g.x0 + p.sx[k]) * SCALE), vy = (int)lrint(-(g.y0 + p.sy[k]) * SCALE);
                        int v = vmap_get(&vm, id, 1, &nverts, &V, vx, vy);
                        if (prev >= 0 && prev != v) {
                            int v1 = prev, v2 = v, front = right, back = left;
                            int flags, special = 0;
                            if (front == 0) {               /* the open side in front */
                                v1 = v, v2 = prev, front = left, back = 0;
                            }
                            /* the edge of an open-air floor with nothing
                             * past it (TGE shows its sky there): not a wall
                             * up to the sky but a border sector of no
                             * height, sky above, so DOOM draws sky over the
                             * edge (E1M1's way); it still blocks */
                            int border = 0;
                            if (!back && tx && sec[front - 1].k.ctex == -2 && !sec[front - 1].k.door
                                && void_behind(&g, lab, p.x[prevk], p.y[prevk], p.x[k], p.y[k], front)) {
                                int fl = sec[front - 1].k.floor;
                                for (int b2 = 0; b2 < nborders && !border; b2++)
                                    if (sec[borders[b2] - 1].k.floor == fl)
                                        border = borders[b2];
                                if (!border && nborders < 64) {
                                    if (nsec == seccap) {
                                        seccap *= 2;
                                        sec = realloc(sec, sizeof(*sec) * (size_t)seccap);
                                    }
                                    sec[nsec] = sec[front - 1];
                                    sec[nsec].k.ceil = fl;
                                    sec[nsec].k.door = 0;
                                    sec[nsec].secret = 0;
                                    border = borders[nborders++] = ++nsec;
                                }
                                back = border;
                            }
                            if (border) {
                                put16(&LD, v1);
                                put16(&LD, v2);
                                put16(&LD, 1 | 4);          /* blocks; two-sided */
                                put16(&LD, 0);
                                put16(&LD, 0);
                                put16(&LD, nsides);
                                put16(&LD, nsides + 1);
                                for (int q = 0; q < 2; q++) {
                                    put16(&SD, 0);
                                    put16(&SD, 0);
                                    put8s(&SD, "-");
                                    put8s(&SD, "-");
                                    put8s(&SD, "-");
                                    put16(&SD, (q ? back : front) - 1);
                                }
                                nsides += 2;
                                nlines++;
                                nborderlines++;
                                prev = v, prevk = k;
                                continue;
                            }
                            if (back) {
                                /* a door's sides: the door behind, opened
                                 * by use (31: open, stay open) */
                                int fd2 = sec[front - 1].k.door, bd = sec[back - 1].k.door;
                                if (fd2 && !bd) {
                                    int t = v1; v1 = v2; v2 = t;
                                    t = front; front = back; back = t;
                                }
                                flags = 4;                  /* two-sided */
                                if (sec[back - 1].k.door && !sec[front - 1].k.door) {
                                    special = 31;
                                    ndoorlines++;
                                    if (sec[back - 1].secret)
                                        flags |= 32;        /* secret: off the automap */
                                }
                            } else
                                flags = 1;                  /* blocking */
                            put16(&LD, v1);
                            put16(&LD, v2);
                            put16(&LD, flags);
                            put16(&LD, special);
                            put16(&LD, 0);
                            put16(&LD, nsides);
                            /* the textures: upper, lower, middle, per side */
                            const char *ft[3], *bt[3];
                            int anchor[2][2];
                            line_textures(tx, &g, lab, boxes, sec, door_box,
                                          p.x[prevk], p.y[prevk], p.x[k], p.y[k],
                                          front, back, special, ft, bt, anchor);
                            /* the sides' x offsets: their pictures carried
                             * on along their faces (the line's ends in TGE's
                             * units, from where they were put) */
                            int off[2] = { 0, 0 };
                            {
                                const uint8_t *q1 = V.d + (size_t)v1 * 4, *q2 = V.d + (size_t)v2 * 4;
                                double x1 = (int16_t)(q1[0] | q1[1] << 8) / (double)SCALE,
                                       y1 = -(int16_t)(q1[2] | q1[3] << 8) / (double)SCALE,
                                       x2 = (int16_t)(q2[0] | q2[1] << 8) / (double)SCALE,
                                       y2 = -(int16_t)(q2[2] | q2[3] << 8) / (double)SCALE;
                                if (anchor[0][0] >= 0 && !special)
                                    off[0] = face_offset(&boxes[anchor[0][0]], anchor[0][1], x1, y1, x2 - x1, y2 - y1);
                                if (anchor[1][0] >= 0 && !special)
                                    off[1] = face_offset(&boxes[anchor[1][0]], anchor[1][1], x2, y2, x1 - x2, y1 - y2);
                            }
                            put16(&SD, off[0]);
                            put16(&SD, 0);
                            if (back) {
                                put16(&LD, nsides + 1);
                                put8s(&SD, ft[0]);
                                put8s(&SD, ft[1]);
                                put8s(&SD, "-");
                                put16(&SD, front - 1);
                                put16(&SD, off[1]);
                                put16(&SD, 0);
                                put8s(&SD, bt[0]);
                                put8s(&SD, bt[1]);
                                put8s(&SD, "-");
                                put16(&SD, back - 1);
                                nsides += 2;
                            } else {
                                put16(&LD, 0xffff);
                                put8s(&SD, "-");
                                put8s(&SD, "-");
                                put8s(&SD, ft[2]);
                                put16(&SD, front - 1);
                                nsides++;
                            }
                            nlines++;
                        }
                        prev = v, prevk = k;
                    }
                    free(keep);
                    if (vm.cap < (size_t)nverts * 2) {
                        /* (grow the vertex map: rehash) */
                        vmap n2;
                        n2.cap = vm.cap * 4;
                        n2.key = malloc(sizeof(int64_t) * n2.cap);
                        n2.val = malloc(sizeof(int) * n2.cap);
                        memset(n2.key, 0xff, sizeof(int64_t) * n2.cap);
                        for (size_t h = 0; h < vm.cap; h++)
                            if (vm.key[h] != -1) {
                                size_t q = (size_t)(vm.key[h] * 0x9e3779b97f4a7c15ull) & (n2.cap - 1);
                                while (n2.key[q] != -1)
                                    q = (q + 1) & (n2.cap - 1);
                                n2.key[q] = vm.key[h];
                                n2.val[q] = vm.val[h];
                            }
                        free(vm.key);
                        free(vm.val);
                        vm = n2;
                    }
                }
            }

    /* the art on the walls (the "Overlay" boxes: a picture on one side
     * face): each a line of its own, just in front of its face, in the
     * room's sector on both sides, the picture its see-through middle
     * texture at the face's size */
    int ndecals = 0, nskipped = 0;
    if (tx && tx->decal) {
        box_t *ov = NULL;
        double qx, qy;
        int no = load_boxes(level, "Overlay", &ov, &qx, &qy);
        for (int i = 0; i < no; i++) {
            const box_t *b = &ov[i];
            static const int sides[4] = { F_LEFT, F_RIGHT, F_TOP, F_BOTTOM };
            for (int f = 0; f < 4; f++) {
                double sid = b->face[sides[f]];
                if (sid < 0)
                    continue;
                /* the face: an edge of the box's rectangle, its normal */
                double u0 = -b->ox * b->w, u1 = (1 - b->ox) * b->w;
                double w0 = -b->oy * b->h, w1 = (1 - b->oy) * b->h;
                double a[2], e[2], ln[2];
                switch (sides[f]) {
                  case F_LEFT:  a[0] = u0, a[1] = w0, e[0] = u0, e[1] = w1, ln[0] = -1, ln[1] = 0; break;
                  case F_RIGHT: a[0] = u1, a[1] = w0, e[0] = u1, e[1] = w1, ln[0] = 1, ln[1] = 0; break;
                  case F_TOP:   a[0] = u0, a[1] = w0, e[0] = u1, e[1] = w0, ln[0] = 0, ln[1] = -1; break;
                  default:      a[0] = u0, a[1] = w1, e[0] = u1, e[1] = w1, ln[0] = 0, ln[1] = 1; break;
                }
                double co = cos(b->a), si = sin(b->a);
                double A[2] = { b->x + a[0] * co - a[1] * si, b->y + a[0] * si + a[1] * co };
                double E[2] = { b->x + e[0] * co - e[1] * si, b->y + e[0] * si + e[1] * co };
                double n[2] = { ln[0] * co - ln[1] * si, ln[0] * si + ln[1] * co };
                double len = hypot(E[0] - A[0], E[1] - A[1]), zh = b->z1 - b->z0;
                if (len < 1 || zh < 1)
                    continue;
                /* just in front of the face, all of it in one sector */
                int s = 0;
                double off = 0;
                for (int t = 0; t < 8 && !s; t++) {
                    off = 1.0 + t;
                    int got[3];
                    for (int k = 0; k < 3; k++) {
                        double f2 = k == 0 ? 0.02 : k == 1 ? 0.5 : 0.98;
                        double x = A[0] + (E[0] - A[0]) * f2 + n[0] * off;
                        double y = A[1] + (E[1] - A[1]) * f2 + n[1] * off;
                        int cx = (int)floor(x) - g.x0, cy = (int)floor(y) - g.y0;
                        got[k] = cx < 0 || cy < 0 || cx >= g.W || cy >= g.H ? 0 : lab[cy * g.W + cx];
                    }
                    if (got[0] && got[0] == got[1] && got[1] == got[2])
                        s = got[0];
                    /* (or across sectors of the same heights: drawn the same) */
                    else if (got[0] && got[1] && got[2]) {
                        const cellkey_t *k0 = &sec[got[0] - 1].k, *k1 = &sec[got[1] - 1].k,
                                        *k2 = &sec[got[2] - 1].k;
                        if (k0->floor == k1->floor && k1->floor == k2->floor && k0->ceil == k1->ceil
                            && k1->ceil == k2->ceil && !k0->door && !k1->door && !k2->door)
                            s = got[1];
                    }
                }
                const char *tex = s ? tx->decal(sid, (int)lrint(len * SCALE),
                                               (int)lrint(zh * SCALE_Z), tx->ctx) : NULL;
                if (!tex) {
                    nskipped++;
                    continue;
                }
                /* DOOM's coordinates (y up); the line's right side (its
                 * front) toward the room */
                int x1 = (int)lrint((A[0] + n[0] * off) * SCALE), y1 = (int)lrint(-(A[1] + n[1] * off) * SCALE);
                int x2 = (int)lrint((E[0] + n[0] * off) * SCALE), y2 = (int)lrint(-(E[1] + n[1] * off) * SCALE);
                if ((double)(x2 - x1) * n[1] + (double)(y2 - y1) * n[0] < 0) {
                    int t = x1; x1 = x2; x2 = t;
                    t = y1; y1 = y2; y2 = t;
                }
                put16(&V, x1);
                put16(&V, y1);
                put16(&V, x2);
                put16(&V, y2);
                put16(&LD, nverts);
                put16(&LD, nverts + 1);
                nverts += 2;
                put16(&LD, 4 | 128);            /* two-sided, not on the automap */
                /* TGE's switch out (tagged "exit"): DOOM's exit switch */
                int exit = strstr(b->tags, "exit") != NULL;
                put16(&LD, exit ? 11 : 0);
                out->exits += exit;
                put16(&LD, 0);
                put16(&LD, nsides);
                put16(&LD, nsides + 1);
                /* its top at the face's: the middle texture hangs from
                 * the ceiling, moved by the row offset */
                put16(&SD, 0);
                put16(&SD, (int)lrint(b->z1 * SCALE_Z) - sec[s - 1].k.ceil);
                put8s(&SD, "-");
                put8s(&SD, "-");
                put8s(&SD, tex);
                put16(&SD, s - 1);
                put16(&SD, 0);
                put16(&SD, 0);
                put8s(&SD, "-");
                put8s(&SD, "-");
                put8s(&SD, "-");
                put16(&SD, s - 1);
                nsides += 2;
                nlines++;
                ndecals++;
            }
        }
        free(ov);
    }
    out->decals = ndecals;
    out->decals_skipped = nskipped;

    /* the glass (walls with a glass face; the doors' little windows move
     * with their doors, so stay part of them): a line down the middle of the
     * pane, in the sector around it, that blocks; the pane's picture its
     * middle texture on both sides, at the pane's height, see-through
     * (Boom's 260) */
    int nglass = 0;
    for (int i = 0; i < nb; i++) {
        const box_t *b = &boxes[i];
        double sid = b->layer == L_WALLS ? glass_sid(tx, b) : -1;
        int wd = box_door_id[i] && door_window[box_door_id[i]] && door_box[box_door_id[i]] == i
               ? box_door_id[i] : 0;            /* (a door with a window) */
        if (wd)
            sid = b->w < b->h ? (b->face[F_LEFT] >= 0 ? b->face[F_LEFT] : b->face[F_RIGHT])
                              : (b->face[F_TOP] >= 0 ? b->face[F_TOP] : b->face[F_BOTTOM]);
        if (sid < 0)
            continue;
        double u0 = -b->ox * b->w, u1 = (1 - b->ox) * b->w;
        double w0 = -b->oy * b->h, w1 = (1 - b->oy) * b->h;
        double a[2], e[2];
        if (b->w >= b->h)
            a[0] = u0, e[0] = u1, a[1] = e[1] = (w0 + w1) / 2;
        else
            a[1] = w0, e[1] = w1, a[0] = e[0] = (u0 + u1) / 2;
        double co = cos(b->a), si = sin(b->a);
        double A[2] = { b->x + a[0] * co - a[1] * si, b->y + a[0] * si + a[1] * co };
        double E[2] = { b->x + e[0] * co - e[1] * si, b->y + e[0] * si + e[1] * co };
        double len = hypot(E[0] - A[0], E[1] - A[1]), zh = b->z1 - b->z0;
        if (len < 1 || zh < 1)
            continue;
        double n[2] = { -(E[1] - A[1]) / len, (E[0] - A[0]) / len };
        /* the sector: the same on both sides, all along it */
        int s = 0, ok = 1;
        for (int k = 0; k < 6 && ok; k++) {
            double f2 = k % 3 == 0 ? 0.02 : k % 3 == 1 ? 0.5 : 0.98, side = k < 3 ? 1.5 : -1.5;
            double x = A[0] + (E[0] - A[0]) * f2 + n[0] * side;
            double y = A[1] + (E[1] - A[1]) * f2 + n[1] * side;
            int cx = (int)floor(x) - g.x0, cy = (int)floor(y) - g.y0;
            int got = cx < 0 || cy < 0 || cx >= g.W || cy >= g.H ? 0 : lab[cy * g.W + cx];
            if (!got)
                ok = 0;
            else if (!s)
                s = got;
            else if (got != s) {
                const cellkey_t *k0 = &sec[s - 1].k, *k1 = &sec[got - 1].k;
                ok = k0->floor == k1->floor && k0->ceil == k1->ceil && !k0->door && !k1->door;
            }
        }
        int seethru = 0;
        const char *tex = !ok || !s ? NULL
            : wd ? tx->door(sid, (int)lrint(len * SCALE), (int)lrint(zh * SCALE_Z), door_glass[wd], &seethru, tx->ctx)
                 : tx->glass(sid, (int)lrint(len * SCALE), (int)lrint(zh * SCALE_Z), tx->ctx);
        if (!tex) {
            fprintf(stderr, "rdoom-tge: %s at (%.0f, %.0f) not placed\n", wd ? "a door" : "a pane of glass",
                    b->x, b->y);
            continue;
        }
        put16(&V, (int)lrint(A[0] * SCALE));
        put16(&V, (int)lrint(-A[1] * SCALE));
        put16(&V, (int)lrint(E[0] * SCALE));
        put16(&V, (int)lrint(-E[1] * SCALE));
        put16(&LD, nverts);
        put16(&LD, nverts + 1);
        nverts += 2;
        put16(&LD, 1 | 4);                  /* blocks; two-sided */
        /* glass: see-through (Boom's 260); a door with a window: Raspberry
         * DOOM's 8000 (used from either side, it slides up out of sight) */
        put16(&LD, wd ? 8000 : 260);
        ndoorlines += wd != 0;
        put16(&LD, 0);
        put16(&LD, nsides);
        put16(&LD, nsides + 1);
        for (int k = 0; k < 2; k++) {
            put16(&SD, 0);
            put16(&SD, (int)lrint(b->z1 * SCALE_Z) - sec[s - 1].k.ceil);
            put8s(&SD, "-");
            put8s(&SD, "-");
            put8s(&SD, tex);
            put16(&SD, s - 1);
        }
        nsides += 2;
        nlines++;
        nglass += !wd;
    }
    out->glass = nglass;

    /* the objects (the "Billboard" boxes: a picture always turned to the
     * viewer, as DOOM's sprites are): things, on the floor of the sector
     * they're in, their picture as high above it as TGE's */
    if (tx && tx->thing) {
        box_t *bb = NULL;
        double qx, qy;
        int no = load_boxes(level, "Billboard", &bb, &qx, &qy);
        for (int i = 0; i < no; i++) {
            const box_t *b = &bb[i];
            double sid = -1;
            for (int f = 0; f < 6 && sid < 0; f++)
                sid = b->face[f];
            /* (its middle) */
            double cx = b->x + (0.5 - b->ox) * b->w * cos(b->a) - (0.5 - b->oy) * b->h * sin(b->a);
            double cy = b->y + (0.5 - b->ox) * b->w * sin(b->a) + (0.5 - b->oy) * b->h * cos(b->a);
            int gx = (int)floor(cx) - g.x0, gy = (int)floor(cy) - g.y0;
            int s = gx < 0 || gy < 0 || gx >= g.W || gy >= g.H ? 0 : lab[gy * g.W + gx];
            int type = sid >= 0 && s ? tx->thing(sid, (int)lrint(fmax(b->w, b->h) * SCALE),
                                                 (int)lrint((b->z1 - b->z0) * SCALE_Z),
                                                 (int)lrint(b->z0 * SCALE_Z) - sec[s - 1].k.floor,
                                                 b->what, tx->ctx) : -1;
            if (type < 0) {
                out->things_skipped++;
                continue;
            }
            put16(&TH, (int)lrint(cx * SCALE));
            put16(&TH, (int)lrint(-cy * SCALE));
            put16(&TH, 0);
            put16(&TH, type);
            put16(&TH, 7);
            out->objects++;
        }
        free(bb);
    }

    /* TGE's collision boxes: invisible solid squares (DOOM's things block
     * as axis-aligned squares too), a row of them along a long box */
    if (tx && tx->collider) {
        box_t *cb = NULL;
        double qx, qy;
        int nc = load_boxes(level, "Collision", &cb, &qx, &qy);
        for (int i = 0; i < nc; i++) {
            const box_t *b = &cb[i];
            if (fabs(sin(b->a)) > 1e-6)
                continue;                   /* (all of TGE's are square to the world) */
            double x0 = b->x - b->ox * b->w, y0 = b->y - b->oy * b->h;
            double side = fmin(b->w, b->h), len = fmax(b->w, b->h);
            int n = (int)ceil(len / side - 1e-6);
            int type = tx->collider((int)lrint(side * SCALE), tx->ctx);
            if (type < 0)
                continue;
            for (int k = 0; k < n; k++) {
                double c = fmin(side / 2 + k * side, len - side / 2);
                double cx = b->w >= b->h ? x0 + c : x0 + side / 2;
                double cy = b->w >= b->h ? y0 + side / 2 : y0 + c;
                int gx = (int)floor(cx) - g.x0, gy = (int)floor(cy) - g.y0;
                if (gx < 0 || gy < 0 || gx >= g.W || gy >= g.H || !lab[gy * g.W + gx])
                    continue;
                put16(&TH, (int)lrint(cx * SCALE));
                put16(&TH, (int)lrint(-cy * SCALE));
                put16(&TH, 0);
                put16(&TH, type);
                put16(&TH, 7);
                out->colliders++;
            }
        }
        free(cb);
    }

    /* open-air ceilings: as low as the tops round them allow. DOOM draws a
     * wall from a lower ceiling up to its sky neighbour's (TGE's sky is
     * high: a tower over every roofed doorway into a courtyard); the sky
     * itself looks the same at any height. Each a sky sector's ceiling: 2
     * over the highest of its neighbours' floors (or a door's top), and at
     * least 64 over its own floor */
    if (tx) {
        int *top = malloc(sizeof(int) * (size_t)(nsec ? nsec : 1));
        for (int i = 0; i < nsec; i++)
            top[i] = INT_MIN;
        for (size_t o = 0; o + 14 <= LD.n; o += 14) {
            int s1 = LD.d[o + 10] | LD.d[o + 11] << 8, s2 = LD.d[o + 12] | LD.d[o + 13] << 8;
            if (s2 == 0xffff)
                continue;
            int a = SD.d[(size_t)s1 * 30 + 28] | SD.d[(size_t)s1 * 30 + 29] << 8;
            int b = SD.d[(size_t)s2 * 30 + 28] | SD.d[(size_t)s2 * 30 + 29] << 8;
            if (a == b)
                continue;
            for (int q = 0; q < 2; q++) {
                int x = q ? b : a, y = q ? a : b;
                /* (a neighbour's floor, and some: its walls' tops, cut by
                 * the sky else, and a line shut by a floor at the sky's
                 * height leaves a band undrawn over it; a door's top, as DOOM opens a door to the lowest
                 * ceiling round it; not a roofed neighbour's ceiling: the
                 * sky is drawn over it) */
                const cellkey_t *ky = &sec[y].k;
                int t = ky->door ? ky->ceil + 4 : ky->floor + 2;
                if (t > top[x])
                    top[x] = t;
            }
        }
        for (int i = 0; i < nsec; i++) {
            cellkey_t *k = &sec[i].k;
            if (k->ctex != -2 || k->door || k->ceil <= k->floor)
                continue;           /* (not open-air; a border: of no height) */
            int c = top[i] > k->floor + 64 ? top[i] : k->floor + 64;
            if (c < k->ceil)
                k->ceil = c;
        }
        free(top);
    }

    /* the sectors */
    for (int s = 0; s < nsec; s++) {
        const cellkey_t *k = &sec[s].k;
        const char *ff = "FLOOR4_8", *cf = "CEIL3_5";
        if (tx) {
            ff = k->fbox >= 0 ? box_flat(tx, &boxes[k->fbox], 1) : tx->flat_default;
            cf = k->door ? box_flat(tx, &boxes[door_box[k->door]], 0)
               : k->cbox >= 0 ? box_flat(tx, &boxes[k->cbox], 0) : tx->flat_default;
        }
        if (k->ctex == -2 && !k->door)
            cf = "F_SKY1";
        put16(&SE, k->floor);
        put16(&SE, k->door ? k->floor : k->ceil);   /* a door starts shut */
        put8s(&SE, ff);
        put8s(&SE, cf);
        put16(&SE, tx ? 224 : 176);     /* (TGE's galleries: lit evenly, bright) */
        put16(&SE, 0);
        put16(&SE, 0);
    }
    /* the player's start */
    put16(&TH, (int)lrint(px * SCALE));
    put16(&TH, (int)lrint(-py * SCALE));
    put16(&TH, 0);
    put16(&TH, 1);
    put16(&TH, 7);

    out->things = TH.d, out->nthings = TH.n;
    out->linedefs = LD.d, out->nlinedefs = LD.n;
    out->sidedefs = SD.d, out->nsidedefs = SD.n;
    out->vertexes = V.d, out->nvertexes = V.n;
    out->sectors = SE.d, out->nsectors = SE.n;
    out->lines = nlines;
    out->sectors_n = nsec;
    out->vertices = nverts;
    out->doors = ndoorlines;
    out->sky_edges = nborderlines;

    free(p.x);
    free(p.y);
    free(p.sx);
    free(p.sy);
    edges_free(&E);
    free(pos_key);
    free(pos_val);
    free(vm.key);
    free(vm.val);
    free(bg.vseen);
    free(bg.hseen);
    free(lab);
    free(sec);
    free(g.floor);
    free(g.ceil);
    free(g.floorbox);
    free(g.ceilbox);
    free(g.door);
    free(box_door_id);
    free(boxes);
    return 0;
}

void tge_free_map(tge_map *m)
{
    free(m->things);
    free(m->linedefs);
    free(m->sidedefs);
    free(m->vertexes);
    free(m->sectors);
    memset(m, 0, sizeof(*m));
}

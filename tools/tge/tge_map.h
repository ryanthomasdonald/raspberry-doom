/*
 * tge_map.h - DOOM: The Gallery Experience's level as a DOOM map.
 *
 * The level (layouts/level.json) is built of Construct 3 "Shape3D" boxes:
 * floors, walls, ceilings, doors. Every box is rasterized on a grid of one
 * TGE unit; each cell gets a floor and a ceiling height (the sky where no
 * ceiling covers it) and the boxes whose faces it shows. Cells with the
 * same of all that, side by side, are a sector. The boundaries between
 * sectors form one graph: its chains between junctions are straightened
 * (Douglas-Peucker) once, so neighbours share the same lines and rotated
 * walls come out straight. Each straightened segment is a linedef. DOOM
 * builds the nodes when it loads the map (v1.9.0), and the blockmap.
 *
 * TGE units are scaled by 2 (its eye height of 22 becomes 44, near DOOM's
 * 41; its doors 40 wide become 80).
 */
#ifndef TGE_MAP_H
#define TGE_MAP_H

#include <stddef.h>
#include <stdint.h>
#include "json.h"

/* A map's lumps, as DOOM reads them (no nodes: DOOM builds them). */
typedef struct {
    uint8_t *things, *linedefs, *sidedefs, *vertexes, *sectors;
    size_t nthings, nlinedefs, nsidedefs, nvertexes, nsectors;  /* bytes */
    int lines, sectors_n, vertices, doors;                      /* counts */
    int decals, decals_skipped;     /* the art on the walls: placed, not */
    int objects, things_skipped;    /* the objects: placed, not */
    int exits;                      /* exit switches */
    int glass;                      /* see-through panes */
    int sky_edges;                  /* open-air edges, sky beyond */
    int colliders;                  /* solid footprints */
} tge_map;

/* Textures: the names for a face's Construct 3 object type (its sid), or
 * NULL if it has none; the defaults when no face gives one. */
typedef struct {
    const char *(*wall)(double sid, void *ctx);
    const char *(*flat)(double sid, void *ctx);
    /* ...a flat whose picture starts at TGE's (ax, ay) (a box's corner),
     * else NULL; NULL: flats start where DOOM's do */
    const char *(*flat_at)(double sid, double ax, double ay, void *ctx);
    /* the art on a wall: a texture of the face's picture at w x h (DOOM
     * units), or NULL; NULL: no art */
    const char *(*decal)(double sid, int w, int h, void *ctx);
    /* an object: the thing number for the picture at w x h, dz above the
     * floor (DOOM units); what: TGE's word for it ("cheese"...; "" for
     * decoration). -1: none. NULL: no objects */
    int (*thing)(double sid, int w, int h, int dz, const char *what, void *ctx);
    /* glass: a see-through texture of the face's picture at w x h (DOOM
     * units) if the face is glass, else NULL. NULL: glass is a wall */
    const char *(*glass)(double sid, int w, int h, void *ctx);
    /* a door's face: a texture of its picture stretched to w x h (DOOM
     * units) if the face shows a door's picture, else NULL; where the
     * picture is clear (a window), glass_sid's picture (-1: none) and
     * *seethru set. (w < 1: only whether, and *seethru.) NULL: no doors'
     * pictures */
    const char *(*door)(double sid, int w, int h, double glass_sid, int *seethru, void *ctx);
    /* a collision box (TGE's objects' footprints): the thing number of an
     * invisible solid square w wide (DOOM units), or -1. NULL: none */
    int (*collider)(int w, void *ctx);
    void *ctx;
    const char *wall_default, *flat_default;
} tge_textures;

/* level: layouts/level.json, parsed; tx NULL: the shareware's textures
 * (stage 1). 0, or -1 with a message on stderr. */
int  tge_build_map(const jnode *level, const tge_textures *tx, tge_map *out);
void tge_free_map(tge_map *m);

#endif

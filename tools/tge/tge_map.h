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
} tge_map;

/* level: layouts/level.json, parsed. 0, or -1 with a message on stderr. */
int  tge_build_map(const jnode *level, tge_map *out);
void tge_free_map(tge_map *m);

#endif

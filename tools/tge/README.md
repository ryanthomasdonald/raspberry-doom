# DOOM: The Gallery Experience, as a Raspberry DOOM game (work in progress)

[DOOM: The Gallery Experience](https://github.com/bobatealee/doom_tge) is
SCUM DOG's art-gallery tribute to DOOM, made in Construct 3. Raspberry
DOOM v1.9.0 plays it as a game of its own: a builder turns a copy of TGE
(fetched by the builder, at a pinned version) and the shareware
`doom1.wad` on the card into a standalone IWAD for the card. Nothing of
TGE is in this repository or in the images.

Stages (docs/ROADMAP.md, v1.9.0 item 5):

1. **Geometry and music** (in progress): the level's 3D boxes become a
   DOOM map; its music (Opus) plays as Ogg Opus.
2. Art and sprites at the right sizes and aspect ratio.
3. Gallery mode: artwork cards, pickups and messages, drinks, the gift
   shop, secrets, medals, the results screen, hand skins.

## proto/: the geometry, prototyped in Python

`proto/mkmap.py` reads TGE's `layouts/level.json` and writes a PWAD with
its level as E1M1 (shareware textures as placeholders; DOOM builds the
nodes when it loads, since v1.9.0):

    TGE_DIR=path/to/doom_tge python3 proto/mkmap.py out.wad
    rdoom -iwad <an IWAD> -file out.wad -warp 1 1

How: every box (floors, walls, ceilings, doors) is rasterized on a grid of
one TGE unit; each cell gets a floor and ceiling height and the boxes
whose faces it shows. Cells are grouped into regions (sectors); the
boundaries between regions form one shared graph, whose chains between
junctions are straightened (Douglas-Peucker) once, so neighbouring
sectors share the same lines and rotated walls come out straight. TGE
units are scaled by 2 (its eye height of 22 becomes 44, near DOOM's 41).
Needs numpy, scipy and Pillow. The builder proper will be C, like
rdoom-sight, so it runs on any computer without Python.

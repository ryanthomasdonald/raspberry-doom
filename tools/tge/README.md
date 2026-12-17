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

## rdoom-tge: the builder (C)

Needs a C compiler, zlib and curl:

    make -C tools/tge
    tools/tge/build/rdoom-tge --iwad doom1.wad doom_tge.wad
    rdoom -iwad doom_tge.wad

With `--iwad`, the result is a game of its own (an IWAD for the card's
`WADs` folder, listed in the boot menu like any other): DOOM's basics
(status bar, menus, fonts, weapons, sounds) from the shareware
`doom1.wad`, less its levels and demos, plus TGE's level, music and
(stage 2) art: a palette made for TGE's pictures (`art.c`: median cut,
each colour then put at the index of DOOM's nearest to it, as DOOM's code
names some colours by index), with DOOM's graphics moved onto it; TGE's
walls, floors and ceilings as DOOM textures and flats at one pixel per
TGE unit (`tge_iwad.c`; flats up to 1024x1024, which Raspberry DOOM
draws since v1.9.0); its sky; its glass as see-through blocking lines
(Boom's translucency, so the IWAD carries a `COMPLVL` lump: `mbf21`);
its doors with their pictures, and the wide ones, which have a window,
as Raspberry DOOM's see-through door (line special 8000: the door a
masked middle texture that slides up when used, from either side).
Which picture a face shows comes from the
level (the object type it names), looked up in `tge_files.h` (written by
`proto/manifest.py`: names, sizes and SHA-256 of the pictures at the
pinned commit). Without `--iwad`, a PWAD of TGE's level and music alone,
in the shareware's textures, to load over any IWAD:

    tools/tge/build/rdoom-tge tge.wad
    rdoom -iwad <an IWAD> -file tge.wad -warp 1 1

It fetches TGE's source zip at the commit it knows (it's kept beside the
WAD as `doom_tge-31ff8c0.zip`, for the next run; `--zip FILE` uses a copy
you have), checks each file it reads against the version it knows, and
writes stage 1: the level as E1M1 (`tge_map.c`, the same method
as the prototype below) and its music as D_E1M1. The music is TGE's Opus
packets re-wrapped from WebM into Ogg (`webm2ogg.c`), not re-encoded; its
header's output gain is raised so each track peaks near full scale, as
TGE's are mixed quietly. The rest is a zip reader (zlib), JSON and
SHA-256. CI (`.github/workflows/rdoom-tge.yml`) fetches TGE and builds
from it (both ways) on each change, and keeps nothing.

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
Needs numpy, scipy and Pillow. The builder proper is C (above), like
rdoom-sight, so it runs on any computer without Python.

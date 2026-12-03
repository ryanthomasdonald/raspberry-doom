# loader-art: the LOADER title logo (exploration)

Renders "LOADER" in the style of the DOOM title logo onto TITLEPIC, for the
boot loader menu. Everything is sampled from the WAD's own picture (the
circuit/rock scene behind the letters, bevel ramps, slot frames, top edges,
undersides) and darkened with the WAD's own COLORMAP.

    cd tools/loader-art
    python3 extract.py ../../WADs/doom1.wad     # -> title.pkl, cols.pkl
    python3 logo.py passA.png a                 # open notches
    python3 logo.py passB.png b                 # solid blocks, recessed notches

The result is derived from id Software's artwork, so it is generated from the
WAD on the device rather than committed as an image (the shareware WAD may
only be distributed unmodified).

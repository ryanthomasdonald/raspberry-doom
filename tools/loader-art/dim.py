"""
The loader's background: the WAD's TITLEPIC, pixel for pixel, darkened with
the WAD's own COLORMAP (DOOM's 32 light levels: 0 = full bright, 31 =
darkest), exactly as the game darkens a room. Writes a PNG preview.

    python3 dim.py ../../WADs/doom1.wad 20 out.png
"""
import os, sys
sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
from wadimg import lumps, patch, palette
from PIL import Image

L = lumps(sys.argv[1])
level = int(sys.argv[2])
pal, cm = palette(L), L['COLORMAP']
w, h, px = patch(L['TITLEPIC'])
im = Image.new('RGB', (w, h))
for y in range(h):
    for x in range(w):
        c = px[y][x]
        # level 0 is the untouched picture (COLORMAP 0 nudges 7 indices)
        im.putpixel((x, y), pal[c if level == 0 else cm[level * 256 + c]])
im.save(sys.argv[3])

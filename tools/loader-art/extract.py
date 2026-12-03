"""
Step 1: pull TITLEPIC and PLAYPAL out of a WAD (title.pkl), and find the
"clean" columns of the logo: full-height runs of circuitry over rock with
no bevel, slot or Doomguy in them (cols.pkl). logo.py builds the scene the
new letters are windows onto from those columns.

    python3 extract.py ../../WADs/doom1.wad
"""
import os, pickle, sys
sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
from wadimg import lumps, patch, palette

L = lumps(sys.argv[1])
pal = palette(L)
w, h, px = patch(L['TITLEPIC'])
px = [[c if c is not None else 0 for c in row] for row in px]
pickle.dump((px, pal), open('title.pkl', 'wb'))

blue = set(range(200, 208)) | set(range(240, 247)) | {0, 5, 6, 7, 8, 1, 2}
rock = set(range(64, 80)) | set(range(236, 240)) | set(range(144, 152)) | set(range(160, 168)) | {1, 2, 13, 14, 15, 0, 5, 6, 7, 8}
bevel = set(range(208, 224)) | set(range(232, 236)) | set(range(225, 232)) | set(range(193, 200)) | {249, 253, 254}
fgc = set(range(112, 128)) | set(range(48, 64)) | set(range(80, 112)) | set(range(128, 144))
good = {}
for x in range(40, 291):
    y = 9; odd = 0
    while y < 90:
        c = px[y][x]
        if c in bevel or c in fgc: break
        if c in blue: y += 1; continue
        if c in rock and y > 30: break
        odd += 1; y += 1
        if odd > 3: break
    hb = y
    odd2 = 0
    while y < 124:
        c = px[y][x]
        if c in rock: y += 1; continue
        if c in bevel or c in fgc or c in range(176, 192): break
        odd2 += 1; y += 1
        if odd2 > 3: break
    if hb >= 38 and y - hb >= 14 and px[hb][x] in rock:
        good[x] = (hb, y)
pickle.dump(good, open('cols.pkl', 'wb'))
print('TITLEPIC %dx%d, %d clean logo columns' % (w, h, len(good)))

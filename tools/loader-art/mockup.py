"""
Mock-up of the loader menu: the dimmed TITLEPIC as a backdrop, menu items in
DOOM's big red menu lettering, and status lines in the small HUD font, both
at full brightness, all from the WAD.

DOOM has no big font as such: every menu item is a pre-drawn picture
(M_NGAME "NEW GAME", ...). The letters are cut out of those pictures at
the columns that hold only their shared dark outline. Each word starts with
a taller capital, as in the menus. The shareware WAD has no B or J.
The small font is STCFN033..095 (the HUD message font, upper case).

    python3 mockup.py ../../WADs/doom1.wad 16 out.png
"""
import collections, os, sys
sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
from wadimg import lumps, patch, palette
from PIL import Image

L = lumps(sys.argv[1])
# "16" = COLORMAP light level 16 (8-bit, DOOM's own shading);
# "t0.45" = true colour: every pixel's RGB times 0.45 (the loader draws to a
# 32-bit framebuffer, so it is not limited to DOOM's palette)
ARG = sys.argv[2] if len(sys.argv) > 2 else '16'
TRUE = ARG.startswith('t')
LEVEL = 0 if TRUE else int(ARG)
FACTOR = float(ARG[1:]) if TRUE else 1.0
OUT = sys.argv[3] if len(sys.argv) > 3 else 'mockup.png'
pal, cm = palette(L), L['COLORMAP']

# ------------------------------------------------------------ big font
MENU_TEXT = {
    'M_NGAME': "NEW GAME", 'M_OPTION': "OPTIONS", 'M_LOADG': "LOAD GAME",
    'M_SAVEG': "SAVE GAME", 'M_RDTHIS': "READ THIS!", 'M_QUITG': "QUIT GAME",
    'M_ENDGAM': "END GAME", 'M_MESSG': "MESSAGES:", 'M_MSGON': "ON",
    'M_MSGOFF': "OFF", 'M_EPISOD': "WHICH EPISODE?",
    'M_EPI1': "KNEE-DEEP IN THE DEAD", 'M_EPI2': "THE SHORES OF HELL",
    'M_EPI3': "INFERNO", 'M_EPI4': "THY FLESH CONSUMED",
    'M_JKILL': "I'M TOO YOUNG TO DIE.", 'M_ROUGH': "HEY, NOT TOO ROUGH.",
    'M_HURT': "HURT ME PLENTY.", 'M_ULTRA': "ULTRA-VIOLENCE.",
    'M_NMARE': "NIGHTMARE!", 'M_SKILL': "CHOOSE SKILL LEVEL:",
    'M_NEWG': "NEW GAME", 'M_SVOL': "SOUND VOLUME", 'M_OPTTTL': "OPTIONS",
    'M_DISP': "DISPLAY", 'M_MSENS': "MOUSE SENSITIVITY", 'M_GDHIGH': "HIGH",
    'M_GDLOW': "LOW", 'M_DETAIL': "GRAPHIC DETAIL:",
    'M_DISOPT': "DISPLAY OPTIONS", 'M_SCRNSZ': "SCREEN SIZE",
    'M_SGTTL': "SAVE GAME", 'M_LGTTL': "LOAD GAME", 'M_SFXVOL': "SFX VOLUME",
    'M_MUSVOL': "MUSIC VOLUME", 'M_PAUSE': "PAUSE",
}
OUTLINE = 191

def cut_letters():
    cands = collections.defaultdict(list)      # char -> [(clean, glyph)]
    for name, text in MENU_TEXT.items():
        if name not in L:
            continue
        w, h, px = patch(L[name])
        kind, fill = [], []
        for x in range(w):
            col = [px[y][x] for y in range(h) if px[y][x] is not None]
            kind.append(0 if not col else 1 if all(c == OUTLINE for c in col) else 2)
            fill.append(sum(1 for c in col if c != OUTLINE))
        segs, x = [], 0
        while x < w:
            if kind[x] == 2:
                s = x
                while x < w and kind[x] == 2:
                    x += 1
                segs.append((max(0, s - 1), min(w, x + 1)))
            else:
                x += 1
        chars = [c for c in text if c != ' ']
        clean = len(segs) == len(chars)
        while len(segs) < len(chars):            # touching letters
            i = max(range(len(segs)), key=lambda k: segs[k][1] - segs[k][0])
            a, b = segs[i]
            if b - a < 12:
                break
            cut = min(range(a + 4, b - 4), key=lambda x: fill[x])
            segs[i:i + 1] = [(a, cut + 1), (cut, b)]
        if len(segs) != len(chars):
            continue
        for ch, (a, b) in zip(chars, segs):
            g = [row[a:b] for row in px]
            rows = [y for y in range(h) if any(v is not None for v in g[y])]
            g = g[rows[0]:rows[-1] + 1]
            cands[ch].append((clean, g))
    return cands

def mask_dist(a, b):
    """shape difference: pixels where one glyph has ink and the other not,
    with the two aligned at the bottom left"""
    h, w = max(len(a), len(b)), max(len(a[0]), len(b[0]))
    d = 0
    for y in range(h):
        for x in range(w):
            ya, yb = y - (h - len(a)), y - (h - len(b))
            ia = 0 <= ya < len(a) and x < len(a[0]) and a[ya][x] is not None
            ib = 0 <= yb < len(b) and x < len(b[0]) and b[yb][x] is not None
            d += ia != ib
    return d

def medoid(glyphs):
    """the candidate most like all the others: a mis-cut is an outlier"""
    if not glyphs:
        return None
    return min(glyphs, key=lambda g: sum(mask_dist(g, o) for o in glyphs))

def pick(cands):
    """per letter: the usual small glyph, and the tall initial capital"""
    heights = collections.Counter(len(g) for v in cands.values() for _, g in v)
    body = heights.most_common(1)[0][0]
    small, big = {}, {}
    for ch, v in cands.items():
        gs = [g for _, g in v]
        small[ch] = medoid([g for g in gs if len(g) == body]) or medoid(gs)
        big[ch] = medoid([g for g in gs if len(g) > body]) or small[ch]
    return small, big, body

small, big, BODY = pick(cut_letters())

def big_text(img, x, y, text):
    """y = baseline. Letters overlap by their shared outline column."""
    first = True
    for ch in text:
        if ch == ' ':
            x += 7
            first = True
            continue
        g = (big if first else small).get(ch)
        first = False
        if g is None:
            x += 7
            continue
        top = y - len(g) + 1
        for yy, row in enumerate(g):
            for xx, v in enumerate(row):
                if v is not None:
                    img[top + yy][x + xx] = v
        x += len(g[0]) - 1
    return x

# ------------------------------------------------------------ small font
HU = {}
for c in range(33, 96):
    n = 'STCFN%03d' % c
    if n in L:
        HU[chr(c)] = patch(L[n])
def small_text(img, x, y, text):
    """y = top, like HUlib. Upper case only, space = 4 px."""
    for ch in text.upper():
        if ch not in HU:
            x += 4
            continue
        w, h, px = HU[ch]
        for yy in range(h):
            for xx in range(w):
                if px[yy][xx] is not None:
                    img[y + yy][x + xx] = px[yy][xx]
        x += w
    return x

def draw_patch(img, name, x, y):
    w, h, px = patch(L[name])
    for yy in range(h):
        for xx in range(w):
            if px[yy][xx] is not None:
                img[y + yy][x + xx] = px[yy][xx]

# ------------------------------------------------------------ the screen
w, h, title = patch(L['TITLEPIC'])
img = [[cm[LEVEL * 256 + c] if not TRUE else None for c in row] for row in title]

big_text(img, 60, 40, "CHOOSE YOUR GAME:")
items = ["DOOM SHAREWARE", "THE ULTIMATE DOOM", "DOOM II", "FINAL DOOM: TNT",
         "SETTINGS", "POWER OFF"]
for i, it in enumerate(items):
    big_text(img, 80, 68 + 16 * i, it)
draw_patch(img, 'M_SKULL1', 80 - 32, 68 - 15)          # on item 0, as DOOM does

small_text(img, 2, 2, "DOOM1.WAD: DOOM SHAREWARE V1.9")
small_text(img, 2, 10, "PICKED UP A SHOTGUN.")
small_text(img, 2, 162, "SMOOTH 60 FPS  NOVERT ON  ALWAYS RUN ON")
small_text(img, 2, 170, "MUSIC: SC-55.SOUNDFONT.SF2")
small_text(img, 2, 178, "ENTER: START   ARROWS: CHOOSE   ESC: SETTINGS")

im = Image.new('RGB', (w, h))
for y in range(h):
    for x in range(w):
        v = img[y][x]
        if v is None:       # background in true colour: scaled RGB
            r, g, b = pal[title[y][x]]
            im.putpixel((x, y), (round(r * FACTOR), round(g * FACTOR), round(b * FACTOR)))
        else:
            im.putpixel((x, y), pal[v])
im.save(OUT)
im.resize((w * 4, h * 4), Image.NEAREST).save(OUT.replace('.png', '-x4.png'))
print('body height', BODY, 'letters', ''.join(sorted(small)))

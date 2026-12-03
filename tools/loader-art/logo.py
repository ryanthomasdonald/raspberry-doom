"""
Render "LOADER" in the style of the DOOM title logo, onto TITLEPIC.

Everything is sampled from the original picture: the circuit/rock scene the
letters are windows onto (rebuilt from clean face columns), the bevel colour
ramps, slot frames, top edge, chamfer corners and the underside texture.
Usage: python3 logo.py out.png [variant]
"""
import math, os, pickle, random, sys
from PIL import Image

px, pal = pickle.load(open('title.pkl', 'rb'))
cols = pickle.load(open('cols.pkl', 'rb'))          # x -> (horizon, rock end)
W, H = 320, 200
OUT = sys.argv[1] if len(sys.argv) > 1 else 'loader.png'
VAR = sys.argv[2] if len(sys.argv) > 2 else 'a'
rnd = random.Random(7)

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
from wadimg import lumps
CMAP = lumps(os.environ.get('WAD', '../../WADs/doom1.wad'))['COLORMAP']
def shade(c, level):
    """DOOM's own light tables: level 0 = full bright .. 31 = dark"""
    return CMAP[level * 256 + c]
RED = set(range(176, 192)) | set(range(32, 48))
TOP = 5                                  # first row of a letter (lavender)

# ---------------------------------------------------------------- scene
# Horizon of the mountain, after the original's shape (low, peak, dip,
# peak, low) with a little jitter.
HPTS = [(38, 64), (60, 60), (80, 46), (100, 42), (115, 47), (130, 58),
        (150, 62), (170, 60), (190, 50), (205, 42), (225, 40), (245, 52),
        (265, 64), (292, 70)]
def horizon(x):
    for (x0, y0), (x1, y1) in zip(HPTS, HPTS[1:]):
        if x0 <= x <= x1:
            return y0 + (y1 - y0) * (x - x0) / (x1 - x0)
    return HPTS[-1][1]
hjit = {x: rnd.choice([0, 0, 0, 1, -1]) for x in range(W)}
lib = sorted(cols)
def scene(x, y):
    # walk the clean-column library back and forth so neighbours stay
    # neighbours (texture keeps its vertical structure)
    n = len(lib)
    k = (x * 1) % (2 * n)
    c = lib[k if k < n else 2 * n - 1 - k]
    hb, end = cols[c]
    h = int(round(horizon(x))) + hjit[x]
    if y < h:                              # blue: stretch 9..h onto 9..hb
        ys = 9 + int((y - 9) * (hb - 9) / max(1, h - 9))
        ys = max(9, min(hb - 1, ys))
    else:                                  # rock: shift, mirror at the end
        d = y - h
        span = end - hb
        d %= 2 * span
        ys = hb + (d if d < span else 2 * span - 1 - d)
    return px[ys][c]

# ---------------------------------------------------------------- ramps
# outer side bevel: 5 px, k=0 outermost .. 4 next to the outline.
# Rows 9..75 from the second O's right side (x 212 -> 208), below that the
# D's left side (which runs down to ~112).
def bevel(y, k):
    if y <= 75:
        return px[max(9, y)][212 - k]
    yy = min(y, 110)
    c = px[yy][40 + k]
    return c if c not in RED else 160
# slot frame: 4 px, k=0 next to the hole .. 3 outer (second O, left frame)
def frame(y, k):
    yy = max(21, min(y, 66))
    return px[yy][181 - k]
def hole_tex(x, y, top):
    # inside of a slot: the second O's slot interior, darker texture
    k = x % 16
    xs = 182 + (k if k < 8 else 15 - k)    # mirrored: no seams
    d = y - top
    ys = 24 + (d % 42)
    return px[ys][xs]
YEL = [160, 160, 227, 228, 160, 226, 225, 229]
def underside_tex(x, y):
    xs = 163 + (x % 14)
    ys = 79 + (y % 6)
    c = px[ys][xs]
    return c if c not in (227, 228, 229, 160, 249, 226) else 164

# ---------------------------------------------------------------- glyphs
# A glyph: outline polygon (clockwise in screen coords) + hole polygons,
# in local coordinates (x from 0, y absolute). bottom(xl) gives the y of
# the bottom edge, so letters follow the logo's arc.
def chamf_rect(w, bl, br, cl=3, cr=3):
    """rectangle with chamfered top corners; bottom from (0,bl) to (w,br)"""
    return [(0, TOP + cl), (cl, TOP), (w - cr, TOP), (w, TOP + cr),
            (w, br), (0, bl)]

def v_bottom(w, side, tip):
    return [(w, side), (w / 2, tip), (0, side)]

def glyph(ch, w, kind):
    """kind: 'left' (bottom slants up to the right), 'mid' (V bottom),
    'right' (slants down to the right)"""
    if kind == 'left':
        bot = lambda xl: 113 - 0.5 * xl
    elif kind == 'right':
        bot = lambda xl: 93 + 0.5 * xl
    else:
        side, tip = 77, 77 + w * 0.25
        bot = lambda xl: tip - (tip - side) * abs(xl - w / 2) / (w / 2)
    def bottom_pts(x0, x1, n=6):
        # points along the bottom between x1 -> x0 (right to left)
        pts = []
        xs = sorted({x0, x1} | ({w / 2} if kind == 'mid' and x0 < w / 2 < x1 else set()), reverse=True)
        return [(x, bot(x)) for x in xs]
    holes = []
    s = 13                       # side stroke width (bevel 5 + outline + face)
    if ch == 'O':
        poly = [(0, TOP + 3), (3, TOP), (w - 3, TOP), (w, TOP + 3)] + bottom_pts(0, w)
        hx0, hx1 = s, w - s
        holes.append([(hx0, 21), (hx1, 21), (hx1, bot(hx1) - 12), (w / 2, bot(w / 2) - 12), (hx0, bot(hx0) - 12)])
    elif ch == 'D':
        poly = [(0, TOP + 2), (2, TOP), (w - 9, TOP), (w, TOP + 9)] + bottom_pts(0, w)
        hx0, hx1 = s, w - s
        holes.append([(hx0, 21), (hx1 - 2, 21), (hx1, 23), (hx1, bot(hx1) - 12), (w / 2, bot(w / 2) - 12), (hx0, bot(hx0) - 12)])
    elif ch == 'L':
        foot = 62
        poly = [(0, TOP + 2), (2, TOP), (s + 1, TOP), (s + 3, TOP + 2), (s + 3, foot), (w, foot)] + bottom_pts(0, w)
    elif ch == 'E':
        a1, a2, a3, a4 = 26, 42, 58, 74       # notch spans (y)
        poly = [(0, TOP + 2), (2, TOP), (w - 2, TOP), (w, TOP + 2), (w, a1), (s + 2, a1),
                (s + 2, a2), (w - 5, a2), (w - 5, a3), (s + 2, a3), (s + 2, a4), (w, a4)] + bottom_pts(0, w)
    elif ch == 'A':
        c = 11
        nx0, nx1 = s, w - s
        poly = [(0, TOP + c), (c, TOP), (w - c, TOP), (w, TOP + c)] + \
               [(w, bot(w)), (nx1, bot(nx1)), (nx1, 62), (nx0, 62), (nx0, bot(nx0)), (0, bot(0))]
        holes.append([(nx0, 24), (nx1, 24), (nx1, 46), (nx0, 46)])
    elif ch == 'R':
        c = 9
        nx0 = s
        poly = [(0, TOP + 2), (2, TOP), (w - c, TOP), (w, TOP + c), (w, 50), (w - 6, 56),
                (w, bot(w)), (w - s, bot(w - s)), (nx0 + 4, 60), (nx0, 60), (nx0, bot(nx0)), (0, bot(0))]
        holes.append([(nx0, 21), (w - s - 1, 21), (w - s + 1, 23), (w - s + 1, 42), (nx0, 42)])
    else:
        raise ValueError(ch)
    cl = {'O': 3, 'D': 2, 'L': 2, 'E': 2, 'A': 11, 'R': 2}[ch]
    cr = {'O': 3, 'D': 9, 'L': 2, 'E': 2, 'A': 11, 'R': 9}[ch]
    block = [(0, TOP + cl), (cl, TOP), (w - cr, TOP), (w, TOP + cr)] + bottom_pts(0, w)
    return poly, holes, bot, block

# ---------------------------------------------------------------- geometry
def inside(poly, x, y):
    c = False
    n = len(poly)
    for i in range(n):
        x0, y0 = poly[i]; x1, y1 = poly[(i + 1) % n]
        if (y0 > y) != (y1 > y):
            xi = x0 + (y - y0) * (x1 - x0) / (y1 - y0)
            if x < xi:
                c = not c
    return c

def seg_dist(px_, py, a, b):
    ax, ay = a; bx, by = b
    dx, dy = bx - ax, by - ay
    L2 = dx * dx + dy * dy
    t = 0 if L2 == 0 else max(0, min(1, ((px_ - ax) * dx + (py - ay) * dy) / L2))
    qx, qy = ax + t * dx, ay + t * dy
    return math.hypot(px_ - qx, py - qy)

def edge_kind(a, b, is_hole):
    """normal of the face side; polygons are clockwise on screen, so the
    outward normal of a->b is (dy, -dx) / len"""
    (ax, ay), (bx, by) = a, b
    dx, dy = bx - ax, by - ay
    L = math.hypot(dx, dy) or 1
    nx, ny = dy / L, -dx / L               # outward for the outline
    if is_hole:
        nx, ny = -nx, -ny                  # hole edges: normal into the hole
        # (hole polygons are given clockwise too)
    if ny < -0.8:
        return 'top' if (not is_hole and abs(ay - TOP) < 0.5 and abs(by - TOP) < 0.5) else 'up'
    if ny > 0.25:
        return 'down'
    if ny < -0.25:
        return 'chamfer'
    return 'side'

# ---------------------------------------------------------------- render
def render(word, x0, x1, widths, gap=2):
    total = sum(widths) + gap * (len(widths) - 1)
    off = x0 + ((x1 - x0) - total) // 2
    canvas = {}          # (x,y) -> palette index (letters + undersides)
    under = {}
    for i, (ch, w) in enumerate(zip(word, widths)):
        kind = 'left' if i == 0 else 'right' if i == len(word) - 1 else 'mid'
        poly, holes, bot, block = glyph(ch, w, kind)
        P = [(x + off, y) for x, y in poly]
        B = [(x + off, y) for x, y in block]
        Hs = [[(x + off, y) for x, y in h] for h in holes]
        edges = [(P[j], P[(j + 1) % len(P)], False) for j in range(len(P))]
        for h in Hs:
            edges += [(h[j], h[(j + 1) % len(h)], True) for j in range(len(h))]
        kinds = [edge_kind(a, b, hole) for a, b, hole in edges]
        xmin, xmax = int(min(p[0] for p in P)), int(max(p[0] for p in P)) + 1
        for y in range(TOP, 125):
            for x in range(xmin, xmax + 1):
                cx, cy = x + 0.5, y + 0.5
                if not inside(P, cx, cy):
                    if VAR == 'b' and inside(B, cx, cy):
                        # recessed notch: inset texture, like a slot, with
                        # a dark rim where it meets the block outline
                        rim = min(seg_dist(cx, cy, B[j], B[(j + 1) % len(B)]) for j in range(len(B)))
                        canvas[(x, y)] = 2 if rim < 1 else shade(hole_tex(x, y, 21), 16)
                    continue
                hole = next((h for h in Hs if inside(h, cx, cy)), None)
                if hole is not None:
                    htop = min(p[1] for p in hole)
                    canvas[(x, y)] = hole_tex(x, y, htop)
                    continue
                best, bk, bh = 1e9, None, False
                for (a, b, ish), k in zip(edges, kinds):
                    d = seg_dist(cx, cy, a, b)
                    if d < best:
                        best, bk, bh = d, k, ish
                d = int(best)
                if bh:                                   # slot frame
                    if bk in ('up',):
                        c = rnd.choice(YEL) if d < 3 else (2 if d < 4 else None)
                    else:
                        c = 2 if d < 1 else frame(y, d - 1) if d < 5 else None
                elif bk == 'top':
                    c = 194 if d < 1 else 196 if d < 3 else 0 if d < 4 else None
                elif bk == 'chamfer':
                    c = 253 if d < 2 else (233 if d < 3 else 234 if d < 4 else 235 if d < 5 else 0 if d < 6 else None)
                elif bk == 'side':
                    c = bevel(y, d) if d < 5 else (0 if d < 6 else None)
                elif bk == 'down':
                    if hole is None and not bh and abs(cy - bot(cx - off)) < 3 and kind is not None:
                        c = rnd.choice(YEL) if d < 2 else None   # bottom edge highlight
                    else:
                        c = 2 if d < 1 else frame(y, d - 1) if d < 5 else None  # notch ceiling
                elif bk == 'up':                                  # notch floor / foot top
                    c = rnd.choice(YEL) if d < 2 else (0 if d < 3 else None)
                else:
                    c = None
                canvas[(x, y)] = c if c is not None else scene(x, y)
        # underside: straight down below the outer bottom edge, 13 px
        for x in range(xmin, xmax + 1):
            cx = x + 0.5
            if not (P[0][0] <= cx <= xmax):
                continue
            yb = bot(cx - off)
            if yb is None:
                continue
            # only where the letter actually reaches the bottom there
            if not inside(B if VAR == 'b' else P, cx, yb - 1.0):
                continue
            for y in range(int(yb), int(yb) + 14):
                if (x, y) in canvas:
                    continue
                under[(x, y)] = 148 if y == int(yb) + 13 else underside_tex(x, y)
        off += w + gap
    return canvas, under

def composite(canvas, under, x0=41, x1=291):
    out = [row[:] for row in px]
    # the old logo region (and where the old letters were)
    def is_fg(x, y):
        c = px[y][x]
        fgc = c in set(range(112, 128)) | set(range(48, 64)) | set(range(80, 112)) | set(range(128, 144)) | {3, 4}
        return fgc and ((70 <= x <= 215 and y >= 64) or (x >= 215 and y >= 92))
    HELMET = [(91, 67), (100, 66), (110, 67), (118, 70), (123, 74), (126, 81),
              (127, 93), (122, 101), (115, 107), (100, 108), (88, 105), (80, 101),
              (75, 92), (75, 82), (78, 74), (85, 69)]
    fg = {(x, y) for y in range(0, 126) for x in range(x0, x1)
          if is_fg(x, y) or inside(HELMET, x + 0.5, y + 0.5)}
    # keep only sizeable foreground blobs (Doomguy, the gun), not specks
    seen, keep = set(), set()
    for p in fg:
        if p in seen: continue
        stack, comp = [p], []
        seen.add(p)
        while stack:
            q = stack.pop(); comp.append(q)
            for dx in (-1, 0, 1):
                for dy in (-1, 0, 1):
                    r = (q[0] + dx, q[1] + dy)
                    if r in fg and r not in seen:
                        seen.add(r); stack.append(r)
        if len(comp) >= 25:
            keep.update(comp)
    # Doomguy's outline pixels are dark (0/1/2/5..8) around the fg blobs:
    halo = set()
    for (x, y) in keep:
        for dx in (-1, 0, 1):
            for dy in (-1, 0, 1):
                q = (x + dx, y + dy)
                if q not in keep and px[q[1]][q[0]] in (0, 1, 2, 5, 6, 7, 8, 9, 10, 11, 12):
                    halo.add(q)
    keep |= halo
    def remnant(x, y):
        # dark reds that shaded the old letters' corners: next to old
        # (non-red) logo pixels
        if px[y][x] not in range(183, 190):
            return False
        return any(px[y + dy][x + dx] not in RED and (x + dx, y + dy) not in keep
                   for dx in (-2, -1, 0, 1, 2) for dy in (-2, -1, 0, 1, 2)
                   if 0 <= y + dy < 200 and 0 <= x + dx < 320)
    sky_need = []
    for y in range(3, 126):
        for x in range(x0, x1):
            if (x, y) in keep:
                continue
            if (x, y) in canvas:
                out[y][x] = canvas[(x, y)]
            elif (x, y) in under:
                out[y][x] = under[(x, y)]
            elif 176 <= px[y][x] <= 191 and y > 3 and not remnant(x, y):
                out[y][x] = px[y][x]
            else:
                sky_need.append((x, y))
    # the trademark sign belongs to DOOM, not to us
    for y in range(2, 12):
        for x in range(284, 302):
            if (x, y) not in canvas:
                sky_need.append((x, y))
    # fill the remaining old-letter pixels with sky, tiled (mirrored) from
    # the clean strip of sky right of the logo, x 303..319
    for (x, y) in sky_need:
        if y < 92:          # right of the logo (the gun is lower down)
            k = (x - 303) % 34
            xs = 303 + (k if k < 17 else 33 - k)
        else:               # left edge, below the cacodemon
            k = (x - 1) % 60
            xs = 1 + (k if k < 30 else 59 - k)
        out[y][x] = px[y][xs]
    return out

WORDS = {
    'a': ('LOADER', [38, 40, 42, 40, 38, 42]),
    'b': ('LOADER', [38, 40, 42, 40, 38, 42]),
}
word, widths = WORDS.get(VAR, WORDS['a'])
canvas, under = render(word, 41, 291, widths)
out = composite(canvas, under)
im = Image.new('RGB', (W, H))
for y in range(H):
    for x in range(W):
        im.putpixel((x, y), pal[out[y][x]])
im.save(OUT)
im.resize((W * 4, H * 4), Image.NEAREST).save(OUT.replace('.png', '_x4.png'))
pickle.dump(out, open(OUT.replace('.png', '.pkl'), 'wb'))
print('ok', OUT)

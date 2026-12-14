"""
Raster (geom.py) -> DOOM map: regions, a shared boundary graph,
simplified chains, sectors and linedefs (prototype, stage 1).

Cells are labelled by their region key (floor, ceiling heights in DOOM
units, the boxes giving their textures). The boundary between differing
cells is a set of unit edges on the cell grid; their endpoints where
three or more regions meet (or the key changes along a boundary) are
junctions. Each chain of edges between junctions separates exactly two
regions; it is simplified (Douglas-Peucker) once, so both regions share
the same straightened line. Every simplified chain segment becomes a
linedef: one-sided where one side is void.
"""
import numpy as np
from scipy import ndimage

SCALE = 2           # DOOM units per TGE unit
SKY_H = 128         # TGE height of an open sky


def regions(r, boxes):
    f, c, v = r['floor'], r['ceil'], r['void']
    sky = (c > 1e8) & ~v
    fl = np.where(v, 0, np.rint(f * SCALE)).astype(np.int64)
    ce = np.where(sky, int(SKY_H * SCALE), np.where(v, 0, np.rint(c * SCALE))).astype(np.int64)
    solid = v | (ce - fl < 1)
    # texture keys: the box giving the floor and the ceiling (prototype:
    # their texture object ids)
    fb, cb = r['floorbox'], r['ceilbox']
    ftex = np.full(f.shape, -1, dtype=np.int64)
    ctex = np.full(f.shape, -1, dtype=np.int64)
    top = {b.idx: b.faces['top'] for b in boxes}
    bot = {b.idx: b.faces['bottom'] for b in boxes}
    lut_top = np.array([top.get(i, -1) for i in range(len(boxes))] + [-1], dtype=np.int64)
    lut_bot = np.array([bot.get(i, -1) for i in range(len(boxes))] + [-1], dtype=np.int64)
    ftex = lut_top[np.where(fb < 0, len(boxes), fb)]
    ctex = np.where(sky, -2, lut_bot[np.where(cb < 0, len(boxes), cb)])
    # region ids: one per distinct key, solid cells region 0
    door = r['door'].astype(np.int64)
    key = np.stack([fl, ce, ftex, ctex, door], axis=-1)
    key[solid] = 0
    flat = key.reshape(-1, 5)
    uniq, inv = np.unique(flat, axis=0, return_inverse=True)
    lab = inv.reshape(f.shape).astype(np.int64) + 1
    lab[solid] = 0
    # split keys into connected components (each becomes a sector)
    out = np.zeros_like(lab)
    n = 0
    for k in range(1, lab.max() + 1):
        comp, m = ndimage.label(lab == k)
        if m:
            out[comp > 0] = comp[comp > 0] + n
            n += m
    secinfo = {}
    idx = np.argwhere(out > 0)
    # one representative cell per sector
    rep = {}
    flat_out = out.ravel()
    order = np.argsort(flat_out, kind='stable')
    vals = flat_out[order]
    starts = np.searchsorted(vals, np.arange(1, n + 1))
    for s in range(1, n + 1):
        i = order[starts[s - 1]]
        yy, xx = divmod(i, out.shape[1])
        d = int(door[yy, xx])
        secret = any(v['id'] == d and v['secret'] for v in r['doors'].values())
        secinfo[s] = dict(floor=int(fl[yy, xx]), ceil=int(fl[yy, xx]) if d else int(ce[yy, xx]),
                          ftex=int(ftex[yy, xx]), ctex=int(ctex[yy, xx]),
                          sky=bool(sky[yy, xx]) and not d, door=d, secret=secret)
    return out, secinfo


def boundary_edges(lab):
    """Unit edges between cells of different labels, as (point, point,
    left label, right label); points on the cell-corner grid (x, y).
    Direction: the region on the right of the edge is `right`."""
    H, W = lab.shape
    P = np.pad(lab, 1, constant_values=0)
    edges = []
    # vertical edges between (y, x-1) and (y, x): at grid x, from y to y+1
    a, b = P[1:-1, :-1], P[1:-1, 1:]
    ys, xs = np.nonzero(a != b)
    for y, x in zip(ys.tolist(), xs.tolist()):
        # left cell a (x-1), right cell b (x): going down (+y) the right-hand
        # side (in screen coords, y down) is -x... keep it simple: store
        # the two labels and the segment; orientation fixed later
        edges.append(((x, y), (x, y + 1), int(a[y, x]), int(b[y, x])))
    a, b = P[:-1, 1:-1], P[1:, 1:-1]
    ys, xs = np.nonzero(a != b)
    for y, x in zip(ys.tolist(), xs.tolist()):
        edges.append(((x, y), (x + 1, y), int(a[y, x]), int(b[y, x])))
    return edges


def chains(edges):
    """Group unit edges by their (unordered) region pair, join them into
    polylines, broken at junctions (points where edges of more than one
    pair meet, or more than two edges of the pair meet)."""
    from collections import defaultdict
    pair_edges = defaultdict(list)
    point_pairs = defaultdict(set)
    deg = defaultdict(int)
    for p, q, a, b in edges:
        k = (min(a, b), max(a, b))
        pair_edges[k].append((p, q, a, b))
        point_pairs[p].add(k)
        point_pairs[q].add(k)
        deg[p] += 1
        deg[q] += 1
    junction = {p for p, s in point_pairs.items() if len(s) > 1 or deg[p] != 2}
    out = []
    for k, es in pair_edges.items():
        adj = defaultdict(list)
        for e in es:
            adj[e[0]].append(e)
            adj[e[1]].append(e)
        used = set()

        def walk(start, e0):
            pts = [start]
            e = e0
            cur = start
            while True:
                used.add(id(e))
                nxt = e[1] if e[0] == cur else e[0]
                pts.append(nxt)
                if nxt in junction or nxt == start:
                    return pts
                cand = [x for x in adj[nxt] if id(x) not in used]
                if not cand:
                    return pts
                e = cand[0]
                cur = nxt
        for e in es:
            if id(e) in used:
                continue
            # start from a junction if this edge's chain has one
            start = e[0] if e[0] in junction else (e[1] if e[1] in junction else None)
            if start is None:
                # walk backwards to a junction or around a loop
                start = e[0]
            pts = walk(start, e)
            out.append((k, pts, e))
    return out


def dp(pts, tol):
    if len(pts) < 3:
        return pts
    a, b = np.array(pts[0], float), np.array(pts[-1], float)
    best, bi = -1, -1
    d = b - a
    L = np.hypot(*d)
    for i in range(1, len(pts) - 1):
        p = np.array(pts[i], float)
        if L == 0:
            dist = np.hypot(*(p - a))
        else:
            dist = abs(d[0] * (p - a)[1] - d[1] * (p - a)[0]) / L
        if dist > best:
            best, bi = dist, i
    if best > tol:
        return dp(pts[:bi + 1], tol)[:-1] + dp(pts[bi:], tol)
    return [pts[0], pts[-1]]

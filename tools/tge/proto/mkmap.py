"""
Prototype stage 1: TGE's level as a DOOM map (E1M1 PWAD), placeholder
textures from the shareware IWAD; the engine builds the nodes.

    venv/bin/python mkmap.py out.wad
"""
import struct, sys, math
import numpy as np
import geom, vector

TOL = 1.0           # simplification tolerance, cells

boxes, player = geom.load_boxes()
r = geom.rasterize(boxes)
lab, secinfo = vector.regions(r, boxes)
print('sectors', len(secinfo))
edges = vector.boundary_edges(lab)
print('unit edges', len(edges))
ch = vector.chains(edges)
print('chains', len(ch))

x0, y0, RES, S = r['x0'], r['y0'], geom.RES, vector.SCALE
H, W = lab.shape


def world(p):
    gx, gy = p
    return ((x0 + gx * RES) * S, -(y0 + gy * RES) * S)


def label_at_world(wx, wy):
    gx = (wx / S - x0) / RES
    gy = (-wy / S - y0) / RES
    ix, iy = int(math.floor(gx)), int(math.floor(gy))
    if 0 <= ix < W and 0 <= iy < H:
        return int(lab[iy, ix])
    return 0


verts, vidx = [], {}


def vert(p):
    w = world(p)
    w = (int(round(w[0])), int(round(w[1])))
    if w not in vidx:
        vidx[w] = len(verts)
        verts.append(w)
    return vidx[w]


lines = []
for (a, b), pts, e0 in ch:
    if a == b:
        continue
    if pts[0] == pts[-1] and len(pts) > 3:
        # a closed loop: split at its farthest point, simplify both halves
        p0 = np.array(pts[0], float)
        far = max(range(len(pts)), key=lambda i: np.hypot(*(np.array(pts[i], float) - p0)))
        simp = vector.dp(pts[:far + 1], TOL)[:-1] + vector.dp(pts[far:], TOL)
    else:
        simp = vector.dp(pts, TOL)
    # which region is on the right of the chain's direction (world coords)?
    (px, py), (qx, qy) = world(pts[0]), world(pts[1])
    mx, my = (px + qx) / 2, (py + qy) / 2
    dx, dy = qx - px, qy - py
    L = math.hypot(dx, dy)
    nx, ny = dy / L, -dx / L
    right = label_at_world(mx + nx * 0.5 * S * RES, my + ny * 0.5 * S * RES)
    left = b if right == a else a
    for i in range(len(simp) - 1):
        v1, v2 = vert(simp[i]), vert(simp[i + 1])
        if v1 == v2:
            continue
        if right == 0:
            # front must be the open side: flip
            lines.append((v2, v1, left, 0))
        else:
            lines.append((v1, v2, right, left))
print('vertices', len(verts), 'linedefs', len(lines))

# sectors: labels 1..n -> sector index label-1
nsec = max(secinfo) if secinfo else 0
sectors = []
for s in range(1, nsec + 1):
    si = secinfo[s]
    sectors.append((si['floor'], si['ceil'], 'FLOOR4_8', 'F_SKY1' if si['sky'] else 'CEIL3_5', 176, 0, 0))

sides, ldefs = [], []
for v1, v2, front, back in lines:
    fs = sectors[front - 1]
    fside = len(sides)
    if back == 0:
        sides.append((0, 0, '-', '-', 'STARTAN3', front - 1))
        ldefs.append((v1, v2, 1, 0, 0, fside, 0xFFFF))
    else:
        # a door's sides: the door is the back sector, used to open (31:
        # open and stay; secret doors don't show on the automap)
        fd, bd = secinfo[front]['door'], secinfo[back]['door']
        special, flags = 0, 4
        if fd and not bd:
            v1, v2, front, back = v2, v1, back, front
            fd, bd = bd, fd
        if bd and not fd:
            special = 31
            if secinfo[back]['secret']:
                flags |= 32
        fside = len(sides)
        sides.append((0, 0, 'BIGDOOR2' if special else 'STARTAN3', 'STARTAN3', '-', front - 1))
        sides.append((0, 0, 'STARTAN3', 'STARTAN3', '-', back - 1))
        ldefs.append((v1, v2, flags, special, 0, fside, fside + 1))

pxy = (int(round(player['x'] * S)), int(round(-player['y'] * S)))
things = [(pxy[0], pxy[1], 0, 1, 7)]


def name8(s):
    return s.encode().ljust(8, b'\0')[:8]


L = [('E1M1', b''),
     ('THINGS', b''.join(struct.pack('<hhhhh', *t) for t in things)),
     ('LINEDEFS', b''.join(struct.pack('<HHhhhHH', *l) for l in ldefs)),
     ('SIDEDEFS', b''.join(struct.pack('<hh8s8s8sH', s[0], s[1], name8(s[2]), name8(s[3]),
                                       name8(s[4]), s[5]) for s in sides)),
     ('VERTEXES', b''.join(struct.pack('<hh', *v) for v in verts)),
     ('SEGS', b''), ('SSECTORS', b''), ('NODES', b''),
     ('SECTORS', b''.join(struct.pack('<hh8s8shhh', s[0], s[1], name8(s[2]), name8(s[3]),
                                      s[4], s[5], s[6]) for s in sectors)),
     ('REJECT', b''), ('BLOCKMAP', b'')]
body, dirs, pos = b'', b'', 12
for name, data in L:
    dirs += struct.pack('<ii8s', pos, len(data), name8(name))
    body += data
    pos += len(data)
open(sys.argv[1], 'wb').write(struct.pack('<4sii', b'PWAD', len(L), pos) + body + dirs)
print('player at', pxy, 'sector heights sample', sectors[:3])

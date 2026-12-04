#!/usr/bin/env python3
"""
stressmap.py - build a map that breaks every one of DOOM's static limits,
for testing the limit removal (scripts/host-regress.sh --full).

    python3 stressmap.py doom1.wad out.wad out.json

A 2048x2048 room holds a 40x40 grid of small pillar sectors, each with its
own floor, ceiling, light and flat, so the view across them needs far more
than 128 visplanes (and many drawsegs, openings and wall segments); a bonus
item stands on every pillar (> 128 sprites). Every pillar wall scrolls
(special 48: > 64 scrolling lines). Alternate pillars are tagged 1 and 2 (the first 24: 3..26, one per switch):
the west wall is a W1 perpetual platform trigger for tag 1 (800 plats,
limit 30), the east wall a W1 fast crusher for tag 2 (800 ceilings, limit
30). The north wall is 24 SR lift switches, each lowering its own pillar (> 16
active buttons). The grid is
dense enough that a hitscan across it meets > 128 lines and things, and a
step between pillars touches > 8 special lines.

The map replaces E1M1 in a copy of the shareware IWAD (so no -file, which
shareware DOOM refuses); nodes are built with zdbsp. For local testing only:
the output contains id's data and is never committed. out.json lists the
line numbers and spots the gdb test needs.
"""
import json, os, struct, subprocess, sys, tempfile

W = H = 2048
N, SIZE, STEP, ORG = 40, 20, 36, 256      # grid: 40x40 squares of 20, every 36
FLATS = ["FLOOR4_8", "FLOOR5_1", "FLOOR7_1", "FLAT14", "FLAT10", "CEIL3_5",
         "CEIL5_2", "FLAT1", "FLAT5", "FLOOR0_1"]
SWITCHES = 24


def lumps(path):
    d = open(path, "rb").read()
    n, off = struct.unpack("<II", d[4:12])
    out = []
    for i in range(n):
        p, s, name = struct.unpack("<II8s", d[off + 16 * i:off + 16 * i + 16])
        out.append([name.rstrip(b"\0").decode(), d[p:p + s]])
    return out


def write_wad(path, kind, items):
    body, dirs, pos = b"", b"", 12
    for name, data in items:
        dirs += struct.pack("<II8s", pos, len(data), name.encode())
        body += data
        pos += len(data)
    open(path, "wb").write(kind + struct.pack("<II", len(items), 12 + len(body)) + body + dirs)


def name8(s):
    return s.encode().ljust(8, b"\0")


def build():
    verts, lines, sides, sectors, things = [], [], [], [], []

    def v(x, y):
        verts.append((x, y))
        return len(verts) - 1

    def side(sector, mid="-", upper="STARTAN3", lower="STARTAN3"):
        sides.append((0, 0, upper, lower, mid, sector))
        return len(sides) - 1

    # sector 0: the room
    sectors.append((0, 256, "FLOOR4_8", "CEIL3_5", 160, 0, 0))
    # room walls, clockwise (front side faces in): west, north (switches),
    # east, south
    sw, nw, ne, se = v(0, 0), v(0, H), v(W, H), v(W, 0)
    info = {}
    info["plat_line"] = len(lines)
    lines.append((sw, nw, 1, 87, 1, side(0, "STARTAN3"), 0xFFFF))       # W1 perpetual plats, tag 1
    north = [nw] + [v(W * (i + 1) // SWITCHES, H) for i in range(SWITCHES - 1)] + [ne]
    info["switch_lines"] = []
    for i, (a, b) in enumerate(zip(north, north[1:])):
        info["switch_lines"].append(len(lines))
        lines.append((a, b, 1, 62, 3 + i, side(0, "SW1STRTN"), 0xFFFF))  # SR lift, own pillar
    info["crush_line"] = len(lines)
    lines.append((ne, se, 1, 6, 2, side(0, "STARTAN3"), 0xFFFF))        # W1 fast crusher, tag 2
    lines.append((se, sw, 1, 0, 0, side(0, "STARTAN3"), 0xFFFF))

    # the grid of pillars
    k = 0
    for gy in range(N):
        for gx in range(N):
            x0, y0 = ORG + gx * STEP, ORG + gy * STEP
            x1, y1 = x0 + SIZE, y0 + SIZE
            floor = 8 + (k * 8) % 96
            ceil = 160 + (k * 16) % 96
            sec = len(sectors)
            # the first 24 pillars each answer one switch (tags 3..26),
            # the rest alternate between the plat (1) and crusher (2) tags
            tag = 3 + k if k < SWITCHES else 1 + (k % 2)
            sectors.append((floor, ceil, FLATS[k % len(FLATS)],
                            FLATS[(k * 3 + 1) % len(FLATS)], 96 + (k * 7) % 160,
                            0, tag))
            a, b, c, d = v(x0, y0), v(x0, y1), v(x1, y1), v(x1, y0)
            for p, q in ((a, b), (b, c), (c, d), (d, a)):       # clockwise: front inside
                lines.append((p, q, 4, 48, 0, side(sec), side(0)))  # two-sided, scrolling
            things.append((x0 + SIZE // 2, y0 + SIZE // 2, 0, 2014, 7))   # health bonus
            k += 1

    things.insert(0, (128, 128, 45, 1, 7))                       # player 1, facing the grid
    # a spot between four pillars, for the "touches many special lines" test
    gx = gy = N // 2
    info["gap_xy"] = [ORG + gx * STEP - (STEP - SIZE) // 2, ORG + gy * STEP - (STEP - SIZE) // 2]
    # the room's far corner, for a hitscan along the diagonal
    info["n_lines"] = len(lines)
    info["n_sectors"] = len(sectors)

    lump = {
        "THINGS": b"".join(struct.pack("<hhhhh", *t) for t in things),
        "LINEDEFS": b"".join(struct.pack("<HHhhhHH", *l) for l in lines),
        "SIDEDEFS": b"".join(struct.pack("<hh", s[0], s[1]) + name8(s[2]) + name8(s[3]) +
                             name8(s[4]) + struct.pack("<h", s[5]) for s in sides),
        "VERTEXES": b"".join(struct.pack("<hh", *p) for p in verts),
        "SECTORS": b"".join(struct.pack("<hh", s[0], s[1]) + name8(s[2]) + name8(s[3]) +
                            struct.pack("<hhh", s[4], s[5], s[6]) for s in sectors),
    }
    return lump, info


def main():
    iwad, out, out_json = sys.argv[1:4]
    lump, info = build()
    with tempfile.TemporaryDirectory() as td:
        src, built = os.path.join(td, "map.wad"), os.path.join(td, "built.wad")
        write_wad(src, b"PWAD", [("E1M1", b""), ("THINGS", lump["THINGS"]),
                                 ("LINEDEFS", lump["LINEDEFS"]), ("SIDEDEFS", lump["SIDEDEFS"]),
                                 ("VERTEXES", lump["VERTEXES"]), ("SECTORS", lump["SECTORS"])])
        subprocess.run(["zdbsp", "-o", built, src], check=True,
                       stdout=subprocess.DEVNULL, stderr=subprocess.DEVNULL)
        newmap = [l for l in lumps(built)]
    # splice into a copy of the IWAD, replacing E1M1 and its 10 lumps
    base = lumps(iwad)
    have = {n for n, _ in base}
    missing = [f for f in FLATS if f not in have]
    if missing:
        sys.exit("stressmap: flats not in %s: %s" % (iwad, missing))
    i = [n for n, _ in base].index("E1M1")
    j = i + 1
    while j < len(base) and base[j][0] in ("THINGS", "LINEDEFS", "SIDEDEFS", "VERTEXES",
                                           "SEGS", "SSECTORS", "NODES", "SECTORS",
                                           "REJECT", "BLOCKMAP", "BEHAVIOR"):
        j += 1
    write_wad(out, b"IWAD", base[:i] + newmap + base[j:])
    json.dump(info, open(out_json, "w"))
    print("stress map: %d sectors, %d lines, %d things -> %s" %
          (info["n_sectors"], info["n_lines"], len(lump["THINGS"]) // 10, out))


if __name__ == "__main__":
    main()

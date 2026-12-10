#!/usr/bin/env python3
"""
boomtest.py - a small Boom test map and a demo that walks through it, for
v1.7.0's regression tests. Built from scratch (nothing copied from any
WAD): textures and flats are the shareware's, so it runs on the stand-in
IWAD tools/episode5/standin.py makes from doom1.wad.

    python3 boomtest.py out-boomtest.wad out-boomtest.lmp

E1M1 is a row of eight square rooms (256 x 256), west to east; each room
is one convex sector, so the BSP is written here directly (no node
builder): node k splits at the wall between rooms k and k+1. The player
starts in room 0 facing east; the demo (Boom 2.02 format, so Boom's rules
apply) runs east until the exit.

  room 0  start. Its north wall: type 242 (deep water, tag 5: room 5 is
          drawn at room 0's heights); its south wall: 213 (floor light
          from room 0, tag 1).
  wall 0  W1 generalized floor (tag 2): room 2's floor down 24, fast.
  room 1  north wall: 253, scroll and carry room 1's floor (east).
  wall 1  translucent middle texture (260).
  room 2  sky ceiling; south wall: 271 (tag 2), its sky from that wall.
  wall 2  W1 generalized lift (tag 3, room 3: down to the lowest
          neighbour, then back).
  room 3  ice (friction bit; 223 on its north wall, tag 3).
  wall 3  W1 generalized door (tag 6): room 6, a closed door, opens.
  room 4  wind east (push bit; 224 on its north wall, tag 4).
  wall 4  W1 silent teleport (208, tag 5) to the teleport spot in room 5.
  room 5  floor 16 below (deep water: drawn at room 0's floor).
  wall 5  -
  room 6  the door.
  wall 6  W1 exit (52).
  room 7  end.
"""
import math, struct, sys

ROOMS = 8
W = 256
TEX = "STARTAN3"

# room: floor, ceiling, light, special, tag, floor flat, ceiling flat
rooms = [
    (0, 128, 160, 0, 0, "FLOOR4_8", "CEIL3_5"),
    (0, 128, 160, 0, 1, "FLOOR0_1", "CEIL3_5"),
    (0, 160, 200, 0, 2, "FLOOR4_8", "F_SKY1"),
    (0, 128, 160, 0x100, 3, "FLOOR7_1", "CEIL3_5"),   # ice
    (0, 128, 160, 0x200, 4, "FLOOR4_8", "CEIL3_5"),   # wind
    (-16, 128, 140, 0, 5, "FLOOR4_8", "CEIL3_5"),     # deep water
    (0, 0, 160, 0, 6, "FLOOR4_8", "CEIL3_5"),         # closed door
    (0, 128, 160, 0, 7, "FLOOR4_8", "CEIL3_5"),       # end
]

GenFloorBase, GenLiftBase, GenDoorBase = 0x6000, 0x3400, 0x3C00
gen_floor = GenFloorBase | (6 << 7) | (0 << 6) | (2 << 3) | 0    # Fby24, down, fast, W1
gen_lift = GenLiftBase | (0 << 8) | (0 << 6) | (2 << 3) | 0      # F2LnF, delay 1s, fast, W1
gen_door = GenDoorBase | (0 << 8) | (1 << 5) | (3 << 3) | 0      # ODoor (open, stay), turbo, W1

# boundary k (between rooms k and k+1): special, tag, two-sided flags
walls = {0: (gen_floor, 2), 1: (260, 0), 2: (gen_lift, 3), 3: (gen_door, 6),
         4: (208, 5), 5: (0, 0), 6: (52, 0)}

verts, lines, sides, segs = [], [], [], []


def vert(x, y):
    if (x, y) not in verts:
        verts.append((x, y))
    return verts.index((x, y))


def side(sector, top="-", bot="-", mid="-", xoff=0, yoff=0):
    sides.append((xoff, yoff, top, bot, mid, sector))
    return len(sides) - 1


def line(v1, v2, front, back=0xFFFF, special=0, tag=0, flags=1):
    lines.append([v1, v2, flags, special, tag, front, back])
    return len(lines) - 1


# outer walls (one-sided, facing in) and boundaries (two-sided)
room_lines = [[] for _ in range(ROOMS)]   # (line, side) per room
outer = []                                # (north, south) per room
for k in range(ROOMS):
    x0, x1 = k * W, (k + 1) * W
    nw = line(vert(x0, W), vert(x1, W), side(k, mid=TEX))
    sw = line(vert(x1, 0), vert(x0, 0), side(k, mid=TEX))
    room_lines[k] += [(nw, 0), (sw, 0)]
    outer.append((nw, sw))
    if k == 0:
        room_lines[0].append((line(vert(0, 0), vert(0, W), side(0, mid=TEX)), 0))
    if k == ROOMS - 1:
        room_lines[k].append((line(vert(x1, W), vert(x1, 0), side(k, mid=TEX)), 0))
    else:
        special, tag = walls[k]
        mid = "BROWN1" if special == 260 else "-"
        f = side(k, top=TEX, bot=TEX, mid=mid)
        b = side(k + 1, top=TEX, bot=TEX, mid=mid)
        bl = line(vert(x1, W), vert(x1, 0), f, b, special, tag, flags=4)   # ML_TWOSIDED
        room_lines[k].append((bl, 0))
        room_lines[k + 1].append((bl, 1))

# special walls on the rooms' outer walls
def set_special(room, which, special, tag):        # which: 0 north, 1 south
    l = lines[outer[room][which]]
    l[3], l[4] = special, tag

set_special(0, 0, 242, 5)
set_special(0, 1, 213, 1)
set_special(1, 0, 253, 1)
set_special(2, 1, 271, 2)
sides[lines[outer[2][1]][5]] = (0, 0, "SKY1", "-", TEX, 2)   # sky from its upper texture
set_special(3, 0, 223, 3)
set_special(4, 0, 224, 4)


def angle(v1, v2):
    (x1, y1), (x2, y2) = verts[v1], verts[v2]
    a = math.atan2(y2 - y1, x2 - x1)
    return int(round(a / (2 * math.pi) * 65536)) & 0xFFFF


# subsectors: room k's segs
ssectors = []
for k in range(ROOMS):
    first = len(segs)
    for li, sd in room_lines[k]:
        v1, v2 = lines[li][0], lines[li][1]
        if sd:
            v1, v2 = v2, v1
        segs.append((v1, v2, angle(v1, v2), li, sd, 0))
    ssectors.append((len(segs) - first, first))

# nodes: node k splits at x = (k+1)*W (pointing south: west is its front)
nodes = []
for k in range(ROOMS - 1):
    x = (k + 1) * W
    west = 0x8000 | 0 if k == 0 else k - 1
    east = 0x8000 | (k + 1)
    # bbox: top, bottom, left, right
    nodes.append((x, W, 0, -W, W, 0, 0, x, W, 0, x, x + W, west, east))

things = [
    (128, 128, 0, 1, 7),          # player 1 start, facing east
    (5 * W + 64, 128, 0, 14, 7),  # teleport destination in room 5
]


def pack_name(s):
    return s.encode().ljust(8, b"\0")[:8]


L = []
L.append(("E1M1", b""))
L.append(("THINGS", b"".join(struct.pack("<hhhhh", *t) for t in things)))
L.append(("LINEDEFS", b"".join(struct.pack("<HHhhhHH", *l) for l in lines)))
L.append(("SIDEDEFS", b"".join(struct.pack("<hh8s8s8sh", s[0], s[1], pack_name(s[2]),
                                            pack_name(s[3]), pack_name(s[4]), s[5]) for s in sides)))
L.append(("VERTEXES", b"".join(struct.pack("<hh", *v) for v in verts)))
L.append(("SEGS", b"".join(struct.pack("<HHhHhh", s[0], s[1], s[2] - 65536 if s[2] > 32767 else s[2],
                                       s[3], s[4], s[5]) for s in segs)))
L.append(("SSECTORS", b"".join(struct.pack("<HH", *s) for s in ssectors)))
L.append(("NODES", b"".join(struct.pack("<12hHH", *n) for n in nodes)))
L.append(("SECTORS", b"".join(struct.pack("<hh8s8shhh", r[0], r[1], pack_name(r[5]),
                                          pack_name(r[6]), r[2], r[3], r[4]) for r in rooms)))
L.append(("REJECT", b""))
L.append(("BLOCKMAP", b""))       # rebuilt by the engine

body, dirs, pos = b"", b"", 12
for name, data in L:
    dirs += struct.pack("<ii8s", pos, len(data), pack_name(name))
    body += data
    pos += len(data)
open(sys.argv[1], "wb").write(struct.pack("<4sii", b"PWAD", len(L), pos) + body + dirs)

# the demo: Boom 2.02 header, then run east (forward 50, run) for 12 s
demo = bytes([202]) + b"\x1dBoom\xe6" + bytes([0, 2, 1, 1, 0, 0])
opts = bytearray(64)
opts[0:6] = bytes([1, 1, 0, 1, 0, 1])     # remember, friction, recoil, pushers, -, bobbing
opts[10:14] = (1993).to_bytes(4, "big")   # the random seed
demo += bytes(opts) + bytes([1] + [0] * 31)
for t in range(35 * 12):
    demo += struct.pack("<bbBB", 50, 0, 0, 0)
demo += b"\x80"
open(sys.argv[2], "wb").write(demo)

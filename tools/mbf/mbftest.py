#!/usr/bin/env python3
"""
mbftest.py - a small MBF/MBF21 test add-on for v1.9.0's regression tests
(tools/mbf/mbftest.gdb reads what the engine made of it). Built from
scratch: one square room (a single convex sector, so no nodes), the
shareware's textures, and a DEHACKED patch using what MBF, MBF21,
DEHEXTRA and DSDHacked add.

    python3 mbftest.py out.wad [complvl]

complvl (default "mbf21") goes in a COMPLVL lump; "none" leaves it out
(the rules then come from the patch).

The room, 1024 x 1024:
  - the player's start, west;
  - a friendly imp (MBF's flag 128), north-east, and a zombieman,
    south-east, for the friend to go after;
  - two spawners (things 151 and 154, editor numbers 30000 and 30001):
    MBF21's A_SpawnObject and MBF's A_Spawn, each making one marker
    (thing 153, drawn with sprite 500, which DSDHacked names BAL1).

The patch also sets MBF21 fields on the imp, a frame's arguments (and
leaves some for the defaults), weapon flags and ammo per shot, a
dropped item, and a sound named by number.
"""
import struct, sys

complvl = sys.argv[2] if len(sys.argv) > 2 else "mbf21"
W = 1024
TEX = "STARTAN3"

verts = [(0, 0), (0, W), (W, W), (W, 0)]
# linedefs: v1, v2, flags, special, tag, front, back (walls facing in)
lines = [(0, 1, 1, 0, 0, 0, 0xFFFF), (1, 2, 1, 0, 0, 1, 0xFFFF),
         (2, 3, 1, 0, 0, 2, 0xFFFF), (3, 0, 1, 0, 0, 3, 0xFFFF)]
sides = [(0, 0, "-", "-", TEX, 0)] * 4
angles = [0x4000, 0, 0xC000, 0x8000]
segs = [(l[0], l[1], angles[i], i, 0, 0) for i, l in enumerate(lines)]
ssectors = [(4, 0)]
sectors = [(0, 256, "FLOOR4_8", "CEIL3_5", 192, 0, 0)]
things = [
    (128, 512, 0, 1, 7),            # player 1, facing east
    (800, 800, 180, 3001, 7 | 128),  # a friendly imp
    (800, 224, 180, 3004, 7),       # a zombieman
    (320, 896, 0, 30000, 7),        # MBF21 spawner
    (320, 128, 0, 30001, 7),        # MBF spawner
]

DEH = """Patch File for DeHackEd v3.0
Doom version = 21
Patch format = 6

# DEHEXTRA things: a spawner (151), a marker (153), an MBF spawner (154)
Thing 151 (MBF21 spawner)
ID # = 30000
Initial frame = 1105
Hit points = 1000
Width = 1048576
Height = 1048576
Bits = NOBLOCKMAP+NOGRAVITY

Thing 153 (marker)
ID # = -1
Initial frame = 1102
Bits = NOBLOCKMAP+NOGRAVITY

Thing 154 (MBF spawner)
ID # = 30001
Initial frame = 1106
Bits = NOBLOCKMAP+NOGRAVITY

# MBF21 fields on the imp (thing 12) and the zombieman (2)
Thing 12 (Imp)
MBF21 Bits = LOGRAV+NOTHRESHOLD
Infighting group = 1
Projectile group = -1
Fast speed = 15

Thing 2 (Zombieman)
Dropped item = 0

Frame 1100
Sprite number = 145
Duration = 1
Next frame = 1101
Args1 = 153

Frame 1101
Sprite number = 145
Duration = -1
Next frame = 1101

Frame 1102
Sprite number = 500
Duration = -1
Next frame = 1102

Frame 1103
Sprite number = 145
Duration = 1
Next frame = 1101
Unknown 1 = 153

Frame 1104
Duration = 4
Next frame = 1104
Args1 = 5
MBF21 Bits = SKILL5FAST

# (a thing's first frame's action doesn't run when it spawns: a frame
# before the spawning one)
Frame 1105
Sprite number = 145
Duration = 1
Next frame = 1100

Frame 1106
Sprite number = 145
Duration = 1
Next frame = 1103

Weapon 1 (Pistol)
MBF21 Bits = SILENT+NOAUTOFIRE
Ammo per shot = 2

[CODEPTR]
FRAME 1100 = A_SpawnObject
FRAME 1103 = A_Spawn
FRAME 1104 = A_MonsterBulletAttack

[SPRITES]
500 = BAL1

[SOUNDS]
600 = PISTOL
"""


def pack_name(s):
    return s.encode().ljust(8, b"\0")[:8]


L = [("E1M1", b""),
     ("THINGS", b"".join(struct.pack("<hhhhh", *t) for t in things)),
     ("LINEDEFS", b"".join(struct.pack("<HHhhhHH", *l) for l in lines)),
     ("SIDEDEFS", b"".join(struct.pack("<hh8s8s8sh", s[0], s[1], pack_name(s[2]),
                                        pack_name(s[3]), pack_name(s[4]), s[5]) for s in sides)),
     ("VERTEXES", b"".join(struct.pack("<hh", *v) for v in verts)),
     ("SEGS", b"".join(struct.pack("<HHhHhh", s[0], s[1], s[2] - 65536 if s[2] > 32767 else s[2],
                                   s[3], s[4], s[5]) for s in segs)),
     ("SSECTORS", b"".join(struct.pack("<HH", *s) for s in ssectors)),
     ("NODES", b""),
     ("SECTORS", b"".join(struct.pack("<hh8s8shhh", s[0], s[1], pack_name(s[2]),
                                      pack_name(s[3]), s[4], s[5], s[6]) for s in sectors)),
     ("REJECT", b""),
     ("BLOCKMAP", b""),
     ("DEHACKED", DEH.encode())]
if complvl != "none":
    L.append(("COMPLVL", complvl.encode() + b"\n"))

body, dirs, pos = b"", b"", 12
for name, data in L:
    dirs += struct.pack("<ii8s", pos, len(data), pack_name(name))
    body += data
    pos += len(data)
open(sys.argv[1], "wb").write(struct.pack("<4sii", b"PWAD", len(L), pos) + body + dirs)

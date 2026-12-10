#!/usr/bin/env python3
"""
standin6.py - stand-ins for testing v1.6.0's add-on support without SIGIL II
or community WADs (which can't be distributed): built from the shareware
doom1.wad.

    python3 standin6.py doom1.wad out-episode6.wad out-patch.deh

out-episode6.wad, a PWAD like SIGIL II: the shareware's nine maps as
E6M1..E6M9, and
  - UMAPINFO: level names, next / secret exits (E6M3 -> E6M9 -> E6M4), par
    times, level-name pictures, intermission picture, music by lump name,
    the episode-menu entry (no picture: written out), story text and an
    end picture after E6M8, bossaction cleared on E6M8;
  - DEHACKED: the Spider Mastermind at 9000 hit points (this episode
    only), [PARS];
  - its own flat (F_START..F_END, a renamed copy) used on E6M1's floor,
    and a replacement sprite (S_START..S_END: the clip, flipped), which
    DOOM must merge with the IWAD's instead of losing those;
  - E6M2 padded past vanilla's limits: 33000 extra vertices and sidedefs
    first (every index past 32767) and no BLOCKMAP (rebuilt on load).
out-patch.deh, a DeHackEd file (-deh): Misc (initial health 150), a Text
block (the clip pickup message) and BEX [STRINGS] (E1M1's name).
For local testing only; never committed.
"""
import os, struct, sys

sys.path.insert(0, os.path.join(os.path.dirname(os.path.abspath(__file__)), "..", "episode5"))
from standin import lumps, write_wad, MAPLUMPS  # noqa: E402

UMAPINFO = """// stand-in UMAPINFO (SIGIL II-like)
map E6M1
{
    levelname = "Stand-in One"
    levelpic = "WILV00"
    next = "E6M2"
    music = "D_E1M9"
    exitpic = "WIMAP1"
    episode = "M_EPI6", "Stand-in Six", "x"
    partime = 111
}
map E6M2 { levelname = "Past The Limits" next = "E6M3" }
map E6M3
{
    levelname = "Secret Here"
    label = "S3"
    next = "E6M4"
    nextsecret = "E6M9"
    partime = 240
    levelpic = "WILV02"
}
map E6M9 { levelname = "The Secret" next = "E6M4" levelpic = "WILV08" }
map E6M8
{
    levelname = "The End"
    endpic = "HELP2"
    intertext = "STAND-IN SIGIL II ENDING", "second line"
    bossaction = clear
}
"""

DEHACKED = """Patch File for DeHackEd v3.0
Doom version = 21
Patch format = 6

Thing 20 (Spider Mastermind)
Hit points = 9000

[PARS]
par 6 2 222
"""

PATCH = """Patch File for DeHackEd v3.0
# a comment
Doom version = 19
Patch format = 6

Misc 0
Initial Health = 150

Text 17 15
Picked up a clip.Grabbed a clip!

[STRINGS]
HUSTR_E1M1 = E1M1: Patched \\
Hangar
"""


def main():
    doom1, out_wad, out_deh = sys.argv[1:4]
    base = lumps(doom1)
    names = [n for n, _ in base]
    get = dict(base)

    items = []
    for m in range(1, 10):                      # E1Mm -> E6Mm, with its lumps
        i = names.index("E1M%d" % m)
        maplumps = []
        j = i + 1
        while j < len(base) and base[j][0] in MAPLUMPS:
            maplumps.append(list(base[j]))
            j += 1
        ml = dict((n, i2) for i2, (n, _) in enumerate(maplumps))
        if m == 1:      # its own flat on every floor
            sec = bytearray(maplumps[ml["SECTORS"]][1])
            for k in range(0, len(sec), 26):
                sec[k + 4:k + 12] = b"RDFLAT1\0"
            maplumps[ml["SECTORS"]][1] = bytes(sec)
        if m == 2:      # past the limits
            pad = 33000
            vx = maplumps[ml["VERTEXES"]][1]
            maplumps[ml["VERTEXES"]][1] = vx[:4] * pad + vx
            sd = maplumps[ml["SIDEDEFS"]][1]
            maplumps[ml["SIDEDEFS"]][1] = sd[:30] * pad + sd
            ld = bytearray(maplumps[ml["LINEDEFS"]][1])
            for k in range(0, len(ld), 14):
                v1, v2, fl, sp, tg, s1, s2 = struct.unpack("<HHHHHHH", ld[k:k + 14])
                s1 = s1 + pad if s1 != 0xffff else s1
                s2 = s2 + pad if s2 != 0xffff else s2
                ld[k:k + 14] = struct.pack("<HHHHHHH", v1 + pad, v2 + pad, fl, sp, tg, s1, s2)
            maplumps[ml["LINEDEFS"]][1] = bytes(ld)
            sg = bytearray(maplumps[ml["SEGS"]][1])
            for k in range(0, len(sg), 12):
                v1, v2 = struct.unpack("<HH", sg[k:k + 4])
                sg[k:k + 4] = struct.pack("<HH", v1 + pad, v2 + pad)
            maplumps[ml["SEGS"]][1] = bytes(sg)
            maplumps[ml["BLOCKMAP"]][1] = b""
        items.append(("E6M%d" % m, b""))
        items += [tuple(x) for x in maplumps]

    flat = get["FLOOR4_8"]
    clip = get["CLIPA0"]
    w, h, lo, to = struct.unpack("<hhhh", clip[:8])
    cols = [struct.unpack("<I", clip[8 + 4 * x:12 + 4 * x])[0] for x in range(w)]
    flipped = clip[:8] + b"".join(struct.pack("<I", c) for c in reversed(cols)) + clip[8 + 4 * w:]
    items += [("F_START", b""), ("RDFLAT1", flat), ("F_END", b""),
              ("S_START", b""), ("CLIPA0", flipped), ("S_END", b""),
              ("UMAPINFO", UMAPINFO.encode()), ("DEHACKED", DEHACKED.encode())]
    write_wad(out_wad, b"PWAD", items)
    open(out_deh, "w").write(PATCH)
    print("stand-ins: %s (episode 6), %s (patch)" % (out_wad, out_deh))


if __name__ == "__main__":
    main()

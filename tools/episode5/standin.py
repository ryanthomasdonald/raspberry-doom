#!/usr/bin/env python3
"""
standin.py - stand-ins for testing SIGIL as episode 5 without The Ultimate
Doom (which can't be distributed, and whose textures, flats and monsters
SIGIL's own maps need).

    python3 standin.py doom1.wad out-ultimate.wad out-sigil.wad [SIGIL.WAD]

out-ultimate.wad: the shareware IWAD plus an E4M1 marker, which is how DOOM
recognises The Ultimate Doom, and stand-ins for its M_EPI2..M_EPI4 menu
pictures.
out-sigil.wad: a PWAD with the shareware's nine maps as E5M1..E5M9, and the
lumps the episode-5 code uses: M_EPI5 (menu), WILV40..WILV48 (level names),
SIGILINT (intermission), D_E5M1..D_E5M9 (music), CREDIT (end picture),
E5TEXT (ending). Taken from a real SIGIL.WAD if given (for looking at the
result), else stand-ins from the shareware WAD (for the regression check).
Both are for local testing only and never committed.
"""
import struct, sys

MAPLUMPS = ("THINGS", "LINEDEFS", "SIDEDEFS", "VERTEXES", "SEGS", "SSECTORS",
            "NODES", "SECTORS", "REJECT", "BLOCKMAP")


def lumps(path):
    d = open(path, "rb").read()
    n, off = struct.unpack("<II", d[4:12])
    out = []
    for i in range(n):
        p, s, name = struct.unpack("<II8s", d[off + 16 * i:off + 16 * i + 16])
        out.append((name.rstrip(b"\0").decode("latin1"), d[p:p + s]))
    return out


def write_wad(path, kind, items):
    body, dirs, pos = b"", b"", 12
    for name, data in items:
        dirs += struct.pack("<II8s", pos, len(data), name.encode())
        body += data
        pos += len(data)
    open(path, "wb").write(kind + struct.pack("<II", len(items), 12 + len(body)) + body + dirs)


def main():
    doom1, out_ult, out_sig = sys.argv[1:4]
    sigil = dict(lumps(sys.argv[4])) if len(sys.argv) > 4 else None
    base = lumps(doom1)
    names = [n for n, _ in base]
    get = dict(base)

    # Ultimate has the menu pictures for episodes 2-4 (the episode menu
    # draws them); shareware doesn't
    extra = [("M_EPI%d" % e, get["M_EPI1"]) for e in (2, 3, 4) if "M_EPI%d" % e not in get]
    write_wad(out_ult, b"IWAD", base + extra + [("E4M1", b"")])

    items = []
    for m in range(1, 10):                      # E1Mm -> E5Mm, with its lumps
        i = names.index("E1M%d" % m)
        items.append(("E5M%d" % m, b""))
        j = i + 1
        while j < len(base) and base[j][0] in MAPLUMPS:
            items.append(base[j])
            j += 1
    if sigil:
        art = ["M_EPI5", "SIGILINT", "CREDIT", "E5TEXT"] + \
              ["WILV4%d" % i for i in range(9)] + ["D_E5M%d" % i for i in range(1, 10)]
        items += [(n, sigil[n]) for n in art]
    else:
        items += [("M_EPI5", get["M_EPI1"]), ("SIGILINT", get["WIMAP0"]),
                  ("CREDIT", get["HELP2"]), ("E5TEXT", b"STAND-IN SIGIL ENDING")]
        items += [("WILV4%d" % i, get["WILV0%d" % i]) for i in range(9)]
        items += [("D_E5M%d" % i, get["D_E1M%d" % i]) for i in range(1, 10)]
    write_wad(out_sig, b"PWAD", items)
    print("stand-ins: %s (Ultimate), %s (episode 5%s)" %
          (out_ult, out_sig, ", art from SIGIL.WAD" if sigil else ""))


if __name__ == "__main__":
    main()

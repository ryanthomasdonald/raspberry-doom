#!/usr/bin/env python3
"""leaktest.py <doom1.wad> <out.wad> [quiet]: an add-on that only adds
episode 6 and brings what could leak into episodes 1 to 4: a map with a
Boom line special (Boom's rules: see-through fireballs, its physics),
SIGIL II's OPTIONS lump, and every wall texture redefined (its patches 16
rows lower). quiet: without the Boom special, so nothing asks for more
than the original rules."""
import struct, sys

d = open(sys.argv[1], 'rb').read()
quiet = len(sys.argv) > 3
n, off = struct.unpack('<ii', d[4:12])
lumps = []
for i in range(n):
    p, s = struct.unpack('<ii', d[off + 16 * i:off + 16 * i + 8])
    lumps.append((d[off + 16 * i + 8:off + 16 * i + 16].rstrip(b'\0').decode(), d[p:p + s]))
names = [a for a, _ in lumps]
out = []

at = names.index('E1M1')
for k, (name, data) in enumerate(lumps[at:at + 11]):
    if k == 0:
        name = 'E6M1'
    if name == 'LINEDEFS' and not quiet:
        lines = bytearray(data)
        struct.pack_into('<H', lines, 6, 260)       # (see-through wall)
        data = bytes(lines)
    out.append((name, data))

tex = bytearray(lumps[names.index('TEXTURE1')][1])
for i in range(struct.unpack_from('<i', tex)[0]):
    o = struct.unpack_from('<i', tex, 4 + 4 * i)[0]
    for k in range(struct.unpack_from('<h', tex, o + 20)[0]):
        y = struct.unpack_from('<h', tex, o + 24 + 10 * k)[0]
        struct.pack_into('<h', tex, o + 24 + 10 * k, y + 16)
out += [('TEXTURE1', bytes(tex)), ('PNAMES', lumps[names.index('PNAMES')][1]),
        ('OPTIONS', b'# Compatibility Flags\r\ncomp_dropoff 1'),
        ('UMAPINFO', b'map E6M1\n{\n\tLevelName = "Leak"\n\tEpisode = "M_EPI1", "LEAK", "L"\n}\n')]

body, dirs = b'', b''
for name, data in out:
    dirs += struct.pack('<ii8s', 12 + len(body), len(data), name.encode())
    body += data
open(sys.argv[2], 'wb').write(struct.pack('<4sii', b'PWAD', len(out), 12 + len(body)) + body + dirs)

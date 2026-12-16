#!/usr/bin/env python3
"""Rewrite one map's BSP in another node format, for engine tests.

  nodeconv.py <in.wad> <MAPNAME> <out.wad> deepbsp|znod

deepbsp: vanilla SEGS/SSECTORS/NODES -> DeePBSP (xNd4, 32-bit indices).
znod:    a map with XNOD nodes -> ZNOD (the same data, zlib-compressed).
The output is a PWAD holding only that map; the engine must draw it
exactly as it draws the original.
"""
import struct, sys, zlib

ORDER = ['THINGS', 'LINEDEFS', 'SIDEDEFS', 'VERTEXES', 'SEGS', 'SSECTORS',
         'NODES', 'SECTORS', 'REJECT', 'BLOCKMAP']

def read_wad(path):
    d = open(path, 'rb').read()
    _, n, o = struct.unpack('<4sii', d[:12])
    out = []
    for i in range(n):
        po, sz, nm = struct.unpack('<ii8s', d[o + 16 * i:o + 16 * i + 16])
        out.append((nm.rstrip(b'\0').decode('latin1'), d[po:po + sz]))
    return out

def write_wad(path, lumps):
    body = b''; dirs = b''; pos = 12
    for nm, data in lumps:
        dirs += struct.pack('<ii8s', pos, len(data), nm.encode())
        body += data; pos += len(data)
    open(path, 'wb').write(struct.pack('<4sii', b'PWAD', len(lumps), pos) + body + dirs)

def main():
    src, name, dst, fmt = sys.argv[1:5]
    lumps = read_wad(src)
    i = [n for n, _ in lumps].index(name)
    m = dict(lumps[i + 1:i + 11])
    if fmt == 'deepbsp':
        segs = b''.join(struct.pack('<IIHHhH', *(lambda v: ((v[0] & 0xffff), (v[1] & 0xffff), v[2] & 0xffff, v[3] & 0xffff, v[4], v[5] & 0xffff))(struct.unpack('<hhhhhh', m['SEGS'][k:k + 12])))
                        for k in range(0, len(m['SEGS']), 12))
        # (a subsector: a 16-bit count, then a 32-bit first seg: 6 bytes)
        ss = b''.join(struct.pack('<HI', *struct.unpack('<HH', m['SSECTORS'][k:k + 4]))
                      for k in range(0, len(m['SSECTORS']), 4))
        nodes = b'xNd4\0\0\0\0'
        for k in range(0, len(m['NODES']), 28):
            v = struct.unpack('<12hHH', m['NODES'][k:k + 28])
            ch = [(c & 0x7fff) | 0x80000000 if c & 0x8000 else c for c in v[12:]]
            nodes += struct.pack('<12hII', *v[:12], *ch)
        m['SEGS'], m['SSECTORS'], m['NODES'] = segs, ss, nodes
    elif fmt == 'znod':
        assert m['NODES'][:4] == b'XNOD'
        m['NODES'] = b'ZNOD' + zlib.compress(m['NODES'][4:], 9)
    else:
        sys.exit('format: deepbsp or znod')
    write_wad(dst, [(name, b'')] + [(n, m[n]) for n in ORDER])

main()

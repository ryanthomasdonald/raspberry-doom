#!/usr/bin/env python3
"""lumpwad.py out.wad NAME file [NAME file ...]: a PWAD holding the files
as lumps (the music tests wrap encoded tones as D_E1M1 and the like)."""
import struct, sys

def main(argv):
    out, pairs = argv[1], argv[2:]
    lumps = [(pairs[i].upper()[:8], open(pairs[i + 1], 'rb').read())
             for i in range(0, len(pairs), 2)]
    data = b''.join(d for _, d in lumps)
    dirofs = 12 + len(data)
    with open(out, 'wb') as f:
        f.write(struct.pack('<4sii', b'PWAD', len(lumps), dirofs))
        f.write(data)
        pos = 12
        for name, d in lumps:
            f.write(struct.pack('<ii8s', pos, len(d), name.encode('ascii')))
            pos += len(d)

if __name__ == '__main__':
    main(sys.argv)

#!/usr/bin/env python3
"""Extract PRG files from a C64 .T64 tape image."""
import struct, sys, os

def entries(data):
    maxe, used = struct.unpack_from('<HH', data, 0x22)
    for i in range(maxe):
        o = 0x40 + 32 * i
        etype, ftype, start, end, _, off = struct.unpack_from('<BBHHHI', data, o)
        if etype == 0:
            continue
        name = data[o + 16:o + 32].decode('latin1').rstrip()
        yield name, start, end, off

def main(path, outdir):
    data = open(path, 'rb').read()
    for name, start, end, off in entries(data):
        length = end - start
        # many T64s have a bogus end address; clamp to file size
        if off + length > len(data) or length <= 0:
            length = len(data) - off
        body = data[off:off + length]
        fn = os.path.join(outdir, name.replace('/', '_').replace(' ', '_') + '.prg')
        with open(fn, 'wb') as f:
            f.write(struct.pack('<H', start) + body)
        print(f'{name!r}: load=${start:04X} len={length} -> {fn}')

if __name__ == '__main__':
    main(sys.argv[1], sys.argv[2] if len(sys.argv) > 2 else '.')

#!/usr/bin/env python3
"""Convert binary PPM (P6) files to PNG (pure python). Usage: ppm2png.py in.ppm... (writes .png next to them)"""
import sys, zlib, struct
for fn in sys.argv[1:]:
    d = open(fn, 'rb').read()
    parts = d.split(maxsplit=4)
    w, h = int(parts[1]), int(parts[2]); px = parts[4]
    raw = b''.join(b'\0' + px[y*w*3:(y+1)*w*3] for y in range(h))
    chunk = lambda t, b: struct.pack('>I', len(b)) + t + b + struct.pack('>I', zlib.crc32(t + b))
    png = b'\x89PNG\r\n\x1a\n' + chunk(b'IHDR', struct.pack('>IIBBBBB', w, h, 8, 2, 0, 0, 0)) + chunk(b'IDAT', zlib.compress(raw)) + chunk(b'IEND', b'')
    open(fn[:-4] + '.png', 'wb').write(png)

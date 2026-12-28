#!/usr/bin/env python3
"""montage.py out.png in1.ppm in2.ppm ... (4 per row, pure python)"""
import zlib, struct, sys
files = sys.argv[2:]
imgs = []
for fn in files:
    d = open(fn,'rb').read(); p = d.split(maxsplit=4); imgs.append((int(p[1]), int(p[2]), p[4]))
W, H = imgs[0][0], imgs[0][1]; cols = 4; rows = (len(imgs)+cols-1)//cols
w, h = W*cols, H*rows
out = bytearray(w*h*3)
for i, (_, _, im) in enumerate(imgs):
    ox, oy = (i % cols)*W, (i//cols)*H
    for y in range(H):
        o = ((oy+y)*w + ox)*3; out[o:o+W*3] = im[y*W*3:(y+1)*W*3]
raw = b''.join(b'\0' + bytes(out[y*w*3:(y+1)*w*3]) for y in range(h))
ch = lambda t,b: struct.pack('>I',len(b))+t+b+struct.pack('>I',zlib.crc32(t+b))
open(sys.argv[1],'wb').write(b'\x89PNG\r\n\x1a\n'+ch(b'IHDR',struct.pack('>IIBBBBB',w,h,8,2,0,0,0))+ch(b'IDAT',zlib.compress(raw))+ch(b'IEND',b''))

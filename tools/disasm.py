#!/usr/bin/env python3
"""Tiny 6502 disassembler: disasm.py ramdump start end"""
import sys, re
sys.path.insert(0, sys.path[0] + '/../c64emu')
from gen_cpu import TABLE
ops = {}
for row in TABLE.strip().splitlines():
    for cell in row.split('|'):
        c, m, md = cell.split(); ops[int(c, 16)] = (m, md)
size = {'imp':1,'acc':1,'imm':2,'zp':2,'zpx':2,'zpy':2,'izx':2,'izy':2,'rel':2,'abs':3,'abx':3,'aby':3,'ind':3}
fmt = {'imp':'','acc':'A','imm':'#${:02X}','zp':'${:02X}','zpx':'${:02X},X','zpy':'${:02X},Y','izx':'(${:02X},X)','izy':'(${:02X}),Y','abs':'${:04X}','abx':'${:04X},X','aby':'${:04X},Y','ind':'(${:04X})','rel':'${:04X}'}
mem = open(sys.argv[1],'rb').read(); pc = int(sys.argv[2],16); end = int(sys.argv[3],16)
while pc < end:
    m, md = ops[mem[pc]]; n = size[md]
    if n == 2: arg = mem[pc+1]
    if n == 3: arg = mem[pc+1] | mem[pc+2] << 8
    if md == 'rel': arg = (pc + 2 + (arg - 256 if arg > 127 else arg)) & 0xFFFF
    print(f"{pc:04X}  {' '.join(f'{b:02X}' for b in mem[pc:pc+n]):9} {m} {fmt[md].format(arg) if n>1 or md=='acc' else ''}")
    pc += n

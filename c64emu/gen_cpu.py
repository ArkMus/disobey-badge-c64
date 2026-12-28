#!/usr/bin/env python3
"""Generate cpu_ops.inc: the opcode switch for the 6502 core (incl. illegal opcodes).

Run:  python3 gen_cpu.py > cpu_ops.inc && python3 gen_cpu.py --tables > cpu_tables.inc
"""
import sys

# (opcode, mnemonic, mode)
TABLE = """
00 BRK imp|01 ORA izx|02 KIL imp|03 SLO izx|04 NOP zp |05 ORA zp |06 ASL zp |07 SLO zp |08 PHP imp|09 ORA imm|0A ASL acc|0B ANC imm|0C NOP abs|0D ORA abs|0E ASL abs|0F SLO abs
10 BPL rel|11 ORA izy|12 KIL imp|13 SLO izy|14 NOP zpx|15 ORA zpx|16 ASL zpx|17 SLO zpx|18 CLC imp|19 ORA aby|1A NOP imp|1B SLO aby|1C NOP abx|1D ORA abx|1E ASL abx|1F SLO abx
20 JSR abs|21 AND izx|22 KIL imp|23 RLA izx|24 BIT zp |25 AND zp |26 ROL zp |27 RLA zp |28 PLP imp|29 AND imm|2A ROL acc|2B ANC imm|2C BIT abs|2D AND abs|2E ROL abs|2F RLA abs
30 BMI rel|31 AND izy|32 KIL imp|33 RLA izy|34 NOP zpx|35 AND zpx|36 ROL zpx|37 RLA zpx|38 SEC imp|39 AND aby|3A NOP imp|3B RLA aby|3C NOP abx|3D AND abx|3E ROL abx|3F RLA abx
40 RTI imp|41 EOR izx|42 KIL imp|43 SRE izx|44 NOP zp |45 EOR zp |46 LSR zp |47 SRE zp |48 PHA imp|49 EOR imm|4A LSR acc|4B ALR imm|4C JMP abs|4D EOR abs|4E LSR abs|4F SRE abs
50 BVC rel|51 EOR izy|52 KIL imp|53 SRE izy|54 NOP zpx|55 EOR zpx|56 LSR zpx|57 SRE zpx|58 CLI imp|59 EOR aby|5A NOP imp|5B SRE aby|5C NOP abx|5D EOR abx|5E LSR abx|5F SRE abx
60 RTS imp|61 ADC izx|62 KIL imp|63 RRA izx|64 NOP zp |65 ADC zp |66 ROR zp |67 RRA zp |68 PLA imp|69 ADC imm|6A ROR acc|6B ARR imm|6C JMP ind|6D ADC abs|6E ROR abs|6F RRA abs
70 BVS rel|71 ADC izy|72 KIL imp|73 RRA izy|74 NOP zpx|75 ADC zpx|76 ROR zpx|77 RRA zpx|78 SEI imp|79 ADC aby|7A NOP imp|7B RRA aby|7C NOP abx|7D ADC abx|7E ROR abx|7F RRA abx
80 NOP imm|81 STA izx|82 NOP imm|83 SAX izx|84 STY zp |85 STA zp |86 STX zp |87 SAX zp |88 DEY imp|89 NOP imm|8A TXA imp|8B XAA imm|8C STY abs|8D STA abs|8E STX abs|8F SAX abs
90 BCC rel|91 STA izy|92 KIL imp|93 SHA izy|94 STY zpx|95 STA zpx|96 STX zpy|97 SAX zpy|98 TYA imp|99 STA aby|9A TXS imp|9B TAS aby|9C SHY abx|9D STA abx|9E SHX aby|9F SHA aby
A0 LDY imm|A1 LDA izx|A2 LDX imm|A3 LAX izx|A4 LDY zp |A5 LDA zp |A6 LDX zp |A7 LAX zp |A8 TAY imp|A9 LDA imm|AA TAX imp|AB LXA imm|AC LDY abs|AD LDA abs|AE LDX abs|AF LAX abs
B0 BCS rel|B1 LDA izy|B2 KIL imp|B3 LAX izy|B4 LDY zpx|B5 LDA zpx|B6 LDX zpy|B7 LAX zpy|B8 CLV imp|B9 LDA aby|BA TSX imp|BB LAS aby|BC LDY abx|BD LDA abx|BE LDX aby|BF LAX aby
C0 CPY imm|C1 CMP izx|C2 NOP imm|C3 DCP izx|C4 CPY zp |C5 CMP zp |C6 DEC zp |C7 DCP zp |C8 INY imp|C9 CMP imm|CA DEX imp|CB SBX imm|CC CPY abs|CD CMP abs|CE DEC abs|CF DCP abs
D0 BNE rel|D1 CMP izy|D2 KIL imp|D3 DCP izy|D4 NOP zpx|D5 CMP zpx|D6 DEC zpx|D7 DCP zpx|D8 CLD imp|D9 CMP aby|DA NOP imp|DB DCP aby|DC NOP abx|DD CMP abx|DE DEC abx|DF DCP abx
E0 CPX imm|E1 SBC izx|E2 NOP imm|E3 ISC izx|E4 CPX zp |E5 SBC zp |E6 INC zp |E7 ISC zp |E8 INX imp|E9 SBC imm|EA NOP imp|EB SBC imm|EC CPX abs|ED SBC abs|EE INC abs|EF ISC abs
F0 BEQ rel|F1 SBC izy|F2 KIL imp|F3 ISC izy|F4 NOP zpx|F5 SBC zpx|F6 INC zpx|F7 ISC zpx|F8 SED imp|F9 SBC aby|FA NOP imp|FB ISC aby|FC NOP abx|FD SBC abx|FE INC abx|FF ISC abx
"""

READ = {
    "ORA": "A |= v; SETNZ(A);",
    "AND": "A &= v; SETNZ(A);",
    "EOR": "A ^= v; SETNZ(A);",
    "ADC": "do_adc(c, v);",
    "SBC": "do_sbc(c, v);",
    "CMP": "CMPR(A, v);",
    "CPX": "CMPR(X, v);",
    "CPY": "CMPR(Y, v);",
    "BIT": "P = (P & ~(FN|FV|FZ)) | (v & (FN|FV)) | ((A & v) ? 0 : FZ);",
    "LDA": "A = v; SETNZ(A);",
    "LDX": "X = v; SETNZ(X);",
    "LDY": "Y = v; SETNZ(Y);",
    "LAX": "A = X = v; SETNZ(A);",
    "NOP": "(void)v;",
    "ANC": "A &= v; SETNZ(A); P = (P & ~FC) | (A >> 7);",
    "ALR": "A &= v; P = (P & ~FC) | (A & 1); A >>= 1; SETNZ(A);",
    "ARR": "do_arr(c, v);",
    "XAA": "A = (A | 0xEE) & X & v; SETNZ(A);",
    "LXA": "A = X = (A | 0xEE) & v; SETNZ(A);",
    "SBX": "{ unsigned t = (A & X) - v; X = t & 0xFF; P = (P & ~FC) | (t < 0x100 ? FC : 0); SETNZ(X); }",
    "LAS": "A = X = SP = v & SP; SETNZ(A);",
}

WRITE = {
    "STA": "A",
    "STX": "X",
    "STY": "Y",
    "SAX": "(A & X)",
    "SHA": "(A & X & (((ea >> 8) + 1) & 0xFF))",
    "SHX": "(X & (((ea >> 8) + 1) & 0xFF))",
    "SHY": "(Y & (((ea >> 8) + 1) & 0xFF))",
}

RMW = {
    "ASL": "P = (P & ~FC) | (v >> 7); v = (v << 1) & 0xFF; SETNZ(v);",
    "LSR": "P = (P & ~FC) | (v & 1); v >>= 1; SETNZ(v);",
    "ROL": "{ uint8_t cin = P & FC; P = (P & ~FC) | (v >> 7); v = ((v << 1) | cin) & 0xFF; } SETNZ(v);",
    "ROR": "{ uint8_t cin = (P & FC) << 7; P = (P & ~FC) | (v & 1); v = (v >> 1) | cin; } SETNZ(v);",
    "INC": "v = (v + 1) & 0xFF; SETNZ(v);",
    "DEC": "v = (v - 1) & 0xFF; SETNZ(v);",
    "SLO": "P = (P & ~FC) | (v >> 7); v = (v << 1) & 0xFF; A |= v; SETNZ(A);",
    "RLA": "{ uint8_t cin = P & FC; P = (P & ~FC) | (v >> 7); v = ((v << 1) | cin) & 0xFF; } A &= v; SETNZ(A);",
    "SRE": "P = (P & ~FC) | (v & 1); v >>= 1; A ^= v; SETNZ(A);",
    "RRA": "{ uint8_t cin = (P & FC) << 7; P = (P & ~FC) | (v & 1); v = (v >> 1) | cin; } do_adc(c, v);",
    "DCP": "v = (v - 1) & 0xFF; CMPR(A, v);",
    "ISC": "v = (v + 1) & 0xFF; do_sbc(c, v);",
}

BRANCH = {"BPL": "!(P & FN)", "BMI": "(P & FN)", "BVC": "!(P & FV)", "BVS": "(P & FV)",
          "BCC": "!(P & FC)", "BCS": "(P & FC)", "BNE": "!(P & FZ)", "BEQ": "(P & FZ)"}

IMPLIED = {
    "CLC": "P &= ~FC;", "SEC": "P |= FC;", "CLI": "P &= ~FI;", "SEI": "P |= FI;",
    "CLV": "P &= ~FV;", "CLD": "P &= ~FD;", "SED": "P |= FD;",
    "TAX": "X = A; SETNZ(X);", "TAY": "Y = A; SETNZ(Y);", "TXA": "A = X; SETNZ(A);",
    "TYA": "A = Y; SETNZ(A);", "TSX": "X = SP; SETNZ(X);", "TXS": "SP = X;",
    "INX": "X = (X + 1) & 0xFF; SETNZ(X);", "INY": "Y = (Y + 1) & 0xFF; SETNZ(Y);",
    "DEX": "X = (X - 1) & 0xFF; SETNZ(X);", "DEY": "Y = (Y - 1) & 0xFF; SETNZ(Y);",
    "PHA": "PUSH(A);", "PHP": "PUSH(P | FB | FU);",
    "PLA": "A = POP(); SETNZ(A);", "PLP": "P = (POP() & ~FB) | FU;",
    "NOP": "",
    "RTS": "{ uint16_t lo = POP(); uint16_t hi = POP(); PC = ((hi << 8) | lo) + 1; }",
    "RTI": "{ P = (POP() & ~FB) | FU; uint16_t lo = POP(); uint16_t hi = POP(); PC = (hi << 8) | lo; }",
    "BRK": "{ PC++; PUSH(PC >> 8); PUSH(PC & 0xFF); PUSH(P | FB | FU); P |= FI; PC = RD(0xFFFE) | (RD(0xFFFF) << 8); }",
    "KIL": "c->jammed = 1; PC--;",
}

EA = {
    "zp":  "ea = FETCH();",
    "zpx": "ea = (FETCH() + X) & 0xFF;",
    "zpy": "ea = (FETCH() + Y) & 0xFF;",
    "abs": "ea = FETCH16();",
    "abx": "{ uint16_t b = FETCH16(); ea = (b + X) & 0xFFFF; cross = ((b ^ ea) >> 8) & 1; }",
    "aby": "{ uint16_t b = FETCH16(); ea = (b + Y) & 0xFFFF; cross = ((b ^ ea) >> 8) & 1; }",
    "izx": "{ uint8_t z = (FETCH() + X) & 0xFF; ea = RD(z) | (RD((z + 1) & 0xFF) << 8); }",
    "izy": "{ uint8_t z = FETCH(); uint16_t b = RD(z) | (RD((z + 1) & 0xFF) << 8); ea = (b + Y) & 0xFFFF; cross = ((b ^ ea) >> 8) & 1; }",
}

# opcodes that pay +1 cycle on page cross (read instructions with indexed modes)
PAGE_PENALTY_MODES = {"abx", "aby", "izy"}


MODES = ["imp", "acc", "imm", "zp", "zpx", "zpy", "abs", "abx", "aby", "izx", "izy", "rel", "ind"]

EA_COMPACT = dict(EA)
EA_COMPACT["imm"] = "ea = PC++;"
EA_COMPACT["rel"] = "{ int8_t d = (int8_t)FETCH(); ea = (PC + d) & 0xFFFF; }"
EA_COMPACT["ind"] = "{ uint16_t p = FETCH16(); ea = RD(p) | (RD((p & 0xFF00) | ((p + 1) & 0xFF)) << 8); }"
EA_COMPACT["imp"] = ""
EA_COMPACT["acc"] = ""


def load_ops():
    ops = {}
    for row in TABLE.strip().splitlines():
        for cell in row.split("|"):
            code, mn, mode = cell.split()
            ops[int(code, 16)] = (mn, mode)
    assert len(ops) == 256
    return ops


def op_id(mn, mode):
    """Operation id: mnemonic, split where the mode changes the semantics."""
    if mode == "acc":
        return mn + "_A"
    if mn == "NOP" and mode == "imp":
        return "NOP_I"
    return mn


def op_body(mn, mode):
    if mode == "rel":
        return f"if ({BRANCH[mn]}) {{ cyc += 1 + (((PC ^ ea) >> 8) & 1); PC = ea; }}"
    if mn == "JMP":
        return "PC = ea;"
    if mn == "JSR":
        return "PC = (PC - 1) & 0xFFFF; PUSH(PC >> 8); PUSH(PC & 0xFF); PC = ea;"
    if mode == "acc":
        return RMW[mn].replace("v", "A")
    if mode == "imp":
        return IMPLIED[mn]
    if mn == "TAS":
        return "SP = A & X; WR(ea, SP & (((ea >> 8) + 1) & 0xFF));"
    if mn in READ:
        return "v = RD(ea); " + READ[mn]
    if mn in WRITE:
        return f"WR(ea, {WRITE[mn]});"
    if mn in RMW:
        return "v = RD(ea); WR(ea, v); " + RMW[mn] + " WR(ea, v);"
    raise SystemExit(f"unhandled {mn} {mode}")


def main():
    ops = load_ops()
    ids, bodies, mode_tab, op_tab, penalty = [], {}, [], [], []
    for op in range(256):
        mn, mode = ops[op]
        oid = op_id(mn, mode)
        body = op_body(mn, mode)
        if oid not in bodies:
            ids.append(oid)
            bodies[oid] = body
        else:
            assert bodies[oid] == body, (oid, bodies[oid], body)
        mode_tab.append(MODES.index(mode))
        op_tab.append(ids.index(oid))
        penalty.append(1 if (mn in READ and mode in PAGE_PENALTY_MODES) else 0)

    if "--tables" in sys.argv:
        print("/* Generated by gen_cpu.py - do not edit */")
        print("static const uint8_t C64_TABLE cpu_penalty[256] = {" + ",".join(map(str, penalty)) + "};")
        print("static const uint8_t C64_TABLE cpu_mode[256] = {" + ",".join(map(str, mode_tab)) + "};")
        print("static const uint8_t C64_TABLE cpu_op[256] = {" + ",".join(map(str, op_tab)) + "};")
        return
    out = ["/* Generated by gen_cpu.py - do not edit. Two-level dispatch: addressing mode, then operation. */",
           "switch (cpu_mode[op]) {"]
    for i, m in enumerate(MODES):
        out.append(f"case {i}: /* {m} */ {EA_COMPACT[m]} break;")
    out.append("}")
    out.append("switch (cpu_op[op]) {")
    for i, oid in enumerate(ids):
        out.append(f"case {i}: /* {oid} */ {bodies[oid]} break;")
    out.append("}")
    print("\n".join(out))


if __name__ == "__main__":
    main()

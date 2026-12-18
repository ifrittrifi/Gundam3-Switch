#!/usr/bin/env python3
"""Find PowerPC jump tables (switch dispatch) in a dumped XEX image and emit XenonRecomp TOML.

Unlike XenonAnalyse's fixed instruction patterns, this walks backwards from each `mtctr; bctr`
and resolves the register that feeds CTR with a small symbolic slice, so instruction order,
inserted nops and `mr` copies do not matter.

Supported dispatch forms (entry value is read from the image, never guessed):
  absolute : lwzx rX,table,idx*4 ; mtctr rX
  offset   : base + (lbzx|lhzx table[idx] << shift) ; add ; mtctr

Usage: find_jump_tables.py image.bin out.toml [--report report.txt]
image.bin is produced by tools/xex_dump.cpp. Defaults match this game's image.
"""
import struct, sys, argparse, collections

IMG_BASE = 0x82000000
T0, TSIZE = 0x82100000, 0x4E3D0C


def main():
    ap = argparse.ArgumentParser()
    ap.add_argument("image"); ap.add_argument("out"); ap.add_argument("--report")
    ap.add_argument("--img-base", type=lambda x: int(x, 0), default=IMG_BASE)
    ap.add_argument("--text-base", type=lambda x: int(x, 0), default=T0)
    ap.add_argument("--text-size", type=lambda x: int(x, 0), default=TSIZE)
    a = ap.parse_args()
    d = open(a.image, "rb").read()
    T1 = a.text_base + a.text_size

    def w(addr): return struct.unpack(">I", d[addr - a.img_base:addr - a.img_base + 4])[0]
    def sx16(v): return v - 0x10000 if v & 0x8000 else v

    def fields(x):
        return x >> 26, (x >> 21) & 31, (x >> 16) & 31, (x >> 11) & 31

    def dest_of(x):
        """(dest_reg, kind) for instructions we understand, else None."""
        op, rt, ra, rb = fields(x)
        if x == 0x60000000: return None  # nop
        if op in (14, 15): return rt, "addi" if op == 14 else "addis"
        if op == 24: return ra, "ori"
        if op == 21: return ra, "rlwinm"
        if op == 31:
            xo = (x >> 1) & 0x3FF
            if xo == 266: return rt, "add"
            if xo in (87, 279, 23): return rt, {87: "lbzx", 279: "lhzx", 23: "lwzx"}[xo]
            if xo == 444: return ra, "or"
        return None

    def writes(x, reg):
        """True if instruction x may overwrite reg (conservative for common opcodes)."""
        op, rt, ra, rb = fields(x)
        if x == 0x60000000: return False
        if op in (14, 15, 32, 34, 40, 42, 58): return rt == reg and op != 58 or (op == 58 and rt == reg)
        if op in (24, 25, 28, 29, 26, 27, 21, 20, 23): return ra == reg
        if op == 31:
            xo = (x >> 1) & 0x3FF
            if xo in (444, 28, 60, 124, 316, 412, 476, 536, 792, 824, 922, 954, 986): return ra == reg
            if xo in (266, 40, 8, 10, 235, 75, 11, 104, 136, 138, 200, 202, 234, 232, 87, 279, 23, 20, 21, 55, 119, 311, 343, 375, 407, 439, 341, 373, 86):
                return rt == reg
            if xo == 339: return rt == reg  # mfspr
        return False

    def const_of(reg, addr, depth=0):
        """Resolve a register to a constant by scanning back (lis/addi/ori/mr). None if unknown."""
        if depth > 6: return None
        if reg == 0: return None
        for i in range(1, 25):
            p = addr - 4 * i
            x = w(p)
            if not writes(x, reg): continue
            op, rt, ra, rb = fields(x)
            if op == 15:
                return ((sx16(x & 0xFFFF)) << 16) & 0xFFFFFFFF if ra == 0 else None
            if op == 14:
                lo = sx16(x & 0xFFFF)
                base = 0 if ra == 0 else const_of(ra, p, depth + 1)
                return None if base is None else (base + lo) & 0xFFFFFFFF
            if op == 24:
                src = rt; c = const_of(src, p, depth + 1)
                return None if c is None else (c | (x & 0xFFFF)) & 0xFFFFFFFF
            return None
        return None

    def find_def(reg, addr):
        for i in range(1, 25):
            p = addr - 4 * i
            if writes(w(p), reg): return p
        return None

    def read_ctrl(bctr):
        """From a bctr, find cmplwi/bgt bounds: returns (idx_reg, count, default, cmp_addr)."""
        cr = None; default = None
        for i in range(1, 40):
            p = bctr - 4 * i
            x = w(p)
            op = x >> 26
            if cr is None and op == 16:
                bo = (x >> 21) & 31; bi = (x >> 16) & 31
                if bi % 4 == 1 and (bo & 0x1E) in (0xC, 0x4) and not (x & 3):
                    cr = bi // 4
                    default = (p + sx16(x & 0xFFFC)) & 0xFFFFFFFF
                    continue
            if cr is None and op == 19 and ((x >> 1) & 0x3FF) == 16 and not (x & 1):  # bgtlr / blelr
                bo = (x >> 21) & 31; bi = (x >> 16) & 31
                if bi % 4 == 1 and (bo & 0x1E) in (0xC, 0x4):
                    cr = bi // 4; default = 0
                    continue
            if cr is not None and op == 10 and ((x >> 23) & 7) == cr and not (x & 0x200000):
                return (x >> 16) & 31, (x & 0xFFFF) + 1, default, p
        return None

    tables, bad, kinds = [], [], collections.Counter()
    for bctr in range(a.text_base, T1 - 4, 4):
        if w(bctr) != 0x4E800420: continue
        m = w(bctr - 4)
        if (m & 0xFC1FFFFF) != 0x7C0903A6: continue
        src = (m >> 21) & 31
        ctrl = read_ctrl(bctr)
        if ctrl is None:
            bad.append((bctr, "no cmplwi/bgt")); continue
        idx, count, default, cmp_addr = ctrl
        dpos = find_def(src, bctr - 4)
        if dpos is None: bad.append((bctr, "no def of ctr source")); continue
        x = w(dpos); dop, drt, dra, drb = fields(x); xo = (x >> 1) & 0x3FF
        labels = None; kind = None; tbl_addr = None; tbl_bytes = 0
        if dop == 31 and xo == 23:  # lwzx rX, tbl, idx2 (absolute)
            tbl = const_of(dra if dra else drb, dpos) if dra else None
            if tbl is None: tbl = const_of(drb, dpos)
            if tbl is not None:
                try: labels = [w(tbl + 4 * i) for i in range(count)]; kind = "absolute"; tbl_addr = tbl; tbl_bytes = 4 * count
                except Exception: labels = None
        elif dop == 31 and xo == 266:  # add rX, rA, rB
            for basereg, valreg in ((dra, drb), (drb, dra)):
                base = const_of(basereg, dpos)
                if base is None: continue
                vp = find_def(valreg, dpos)
                if vp is None: continue
                vx = w(vp); shift = 0
                if vx >> 26 == 21:  # rlwinm slwi
                    sh = (vx >> 11) & 31; mb = (vx >> 6) & 31; me = (vx >> 1) & 31
                    if mb == 0 and me == 31 - sh: shift = sh
                    else: continue
                    ld_reg = (vx >> 21) & 31
                    vp = find_def(ld_reg, vp)
                    if vp is None: continue
                    vx = w(vp)
                vop, vrt, vra, vrb = fields(vx); vxo = (vx >> 1) & 0x3FF
                if vop == 31 and vxo in (87, 279):
                    tbl = const_of(vra, vp) if vra else None
                    if tbl is None: tbl = const_of(vrb, vp)
                    if tbl is None: continue
                    size = 1 if vxo == 87 else 2
                    try:
                        labels = [(base + (int.from_bytes(d[tbl + size * i - a.img_base:tbl + size * (i + 1) - a.img_base], "big") << shift)) & 0xFFFFFFFF for i in range(count)]
                    except Exception: labels = None
                    kind = "byte-offset" if size == 1 else "short-offset"; tbl_addr = tbl; tbl_bytes = size * count
                    break
        if labels is None:
            bad.append((bctr, "unsupported dispatch form")); continue
        if not all(a.text_base <= l < T1 and l % 4 == 0 for l in labels):
            bad.append((bctr, "labels outside .text (%s)" % kind)); continue
        kinds[kind] += 1
        tables.append((bctr, idx, default, labels, kind, tbl_addr, tbl_bytes))

    with open(a.out, "w") as f:
        f.write("# Generated by tools/find_jump_tables.py\n")
        for bctr, idx, default, labels, kind, tbl_addr, tbl_bytes in tables:
            f.write("[[switch]]\nbase = 0x%X\nr = %d\ndefault = 0x%X\nlabels = [\n" % (bctr, idx, default))
            for l in labels: f.write("    0x%X,\n" % l)
            f.write("]\n")
            # table data embedded in .text must be skipped as code (4-byte aligned end)
            if tbl_addr is not None and a.text_base <= tbl_addr < T1:
                f.write("data_start = 0x%X\ndata_end = 0x%X\n" % (tbl_addr, (tbl_addr + tbl_bytes + 3) & ~3))
            f.write("\n")
    msg = "mtctr+bctr sites: %d\nresolved tables: %d %s\nunresolved: %d\n" % (len(tables) + len(bad), len(tables), dict(kinds), len(bad))
    for addr, why in bad: msg += "  0x%X  %s\n" % (addr, why)
    print(msg, end="")
    if a.report: open(a.report, "w").write(msg)


if __name__ == "__main__":
    main()

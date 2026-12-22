#!/usr/bin/env python3
# SPDX-License-Identifier: MPL-2.0
# Copyright (C) 2026 tankg-fw contributors
"""Writes examples/tankg_fx/fx_ir_mac.h: the cabinet's sums (ir_mac in fx_ir.c) in pi32v2 assembly, the same as the C
there. Every multiply-add goes in parallel ("#") with a load of the next partition; the last ones read ahead a
partition nobody uses. With "test", runs the assembly on a small simulator against the same sums in Python.

  python3 tools/gen_ir_mac.py > examples/tankg_fx/fx_ir_mac.h
  python3 tools/gen_ir_mac.py test
"""
import random
import re
import struct
import sys

# r9_r8 the real sum, r11_r10 the other; r0 and r1 the read points. The loads in parallel only take r0..r7: a partition's
# four values (x re, h re, x im, h im) and two free registers, which change places from one partition to the next and are
# back after four
START = (2, 3, 4, 5), (6, 7)


def macs(p):
    xr, hr, xi, hi = p
    return ["r9_r8 += r%d * r%d (s)" % (xr, hr), "r11_r10 += r%d * r%d (s)" % (xr, hi),
            "r9_r8 -= r%d * r%d (s)" % (xi, hi), "r11_r10 += r%d * r%d (s)" % (xi, hr)]


def four():
    out, (p, free) = [], START
    for _ in range(4):
        xr, hr, xi, hi = p
        then = (free[0], free[1], hi, xr)       # (h im goes where x re was, done with after two; x im, where h im was)
        regs = ["r%d = [r0++=4]" % then[0], "r%d = [r1++=4]" % then[1], "r%d = [r1++=4]" % then[3], "r%d = [r0++=4]" % then[2]]
        out += [line for m, d in zip(macs(p), regs) for line in (m + "  #", d)]
        p, free = then, (xi, hr)
    assert (p, free) == START
    return out


def segment(n):
    """r12 partitions (one or more) from x at r0 and h at r1; leaves r1 a partition ahead"""
    xr, hr, xi, hi = START[0]
    load = ["r%d = [r0++=4]" % xr, "r%d = [r1++=4]" % hr, "r%d = [r0++=4]" % xi, "r%d = [r1++=4]" % hi]
    return (load + ["r13 = r12 & 3", "r12 = r12 >> 2", "if (r12 == 0) goto %df" % (n + 1), "%d:" % n] + four() +
            ["if (--r12 != 0) goto %db" % n, "%d:" % (n + 1), "if (r13 == 0) goto %df" % (n + 2), "%d:" % (n + 3)] +
            macs(START[0]) + load + ["if (--r13 != 0) goto %db" % (n + 3), "%d:" % (n + 2)])


def code():
    """r15: struct mac"""
    return (["[--sp] = {rets, r15-r4}", "r15 = r0", "1:", "r0 = [r15+0]", "r1 = [r15+4]", "r4 = [r15+8]", "r12 = [r15+16]",
             "r0 = r0 + r4", "r8 = 0", "r9 = 0", "r10 = 0", "r11 = 0"] + segment(10) +
            ["r12 = [r15+20]", "if (r12 == 0) goto 2f", "r0 = [r15+0]", "r1 += -8"] + segment(20) +
            ["2:", "r2 = 0x30000000"] +          # as floats: the high word, and 31 bits of the low one by 2^-31
            [x for h, l in ((9, 8), (11, 10)) for x in ("r%d = itof(r%d)" % (h, h), "r%d = r%d >> 1" % (l, l), "r%d = itof(r%d)" % (l, l),
                                                        "r%d = r%d * r2 (f)" % (l, l), "r%d = r%d + r%d (f)" % (h, h, l))] +
            ["r2 = [r15+12]", "r0 = [r15+0]", "r1 = [r15+4]", "[r2++=4] = r9", "[r2++=4] = r11", "r0 += 256", "r1 += 256",
             "[r15+12] = r2", "[r15+0] = r0", "[r15+4] = r1", "r2 = [r15+24]", "r2 += -1", "[r15+24] = r2",
             "if (r2 != 0) goto 1b", "{pc, r15-r4} = [sp++]"])


F = lambda v: struct.unpack("<f", struct.pack("<f", v))[0]    # to a float, as the FPU rounds it


def simulate(lines, mem, r0):
    """the instructions code() uses, on memory by byte address in words. A parallel pair reads its registers before it writes"""
    r, s32 = [0] * 16, lambda v: (v + 2 ** 31) % 2 ** 32 - 2 ** 31
    r[0], pc, late = r0, 0, []
    label = {(l[:-1], i) for i, l in enumerate(lines) if l.endswith(":")}
    pair = lambda h, l: s32(r[h]) * 2 ** 32 + r[l] % 2 ** 32

    def go(t):
        at = [i for n, i in label if n == t[:-1]]
        return min(i for i in at if i > pc) if t[-1] == "f" else max(i for i in at if i < pc)
    while True:
        l, par = lines[pc], lines[pc].endswith("#")
        l, put, to = l.rstrip("# "), [], pc + 1
        m = lambda p: re.fullmatch(p, l)
        if l.endswith(":") or l.startswith("[--sp]"):
            pass
        elif l.startswith("{pc"):
            return
        elif g := m(r"r(\d+)_r(\d+) ([+-])= r(\d+) \* r(\d+) \(s\)"):
            h, lo, sign, a, b = g[1], g[2], g[3], int(g[4]), int(g[5])
            v = pair(int(h), int(lo)) + (1 if sign == "+" else -1) * s32(r[a]) * s32(r[b])
            assert abs(v) < 2 ** 63, "overflow"
            put = [(int(h), v >> 32), (int(lo), s32(v))]
        elif g := m(r"r(\d+) = \[r(\d+)\+\+=4\]"):
            put = [(int(g[1]), mem[r[int(g[2])]]), (int(g[2]), r[int(g[2])] + 4)]
        elif g := m(r"r(\d+) = \[r(\d+)\+(\d+)\]"):
            put = [(int(g[1]), mem[r[int(g[2])] + int(g[3])])]
        elif g := m(r"\[r(\d+)\+(\d+)\] = r(\d+)"):
            mem[r[int(g[1])] + int(g[2])] = r[int(g[3])]
        elif g := m(r"\[r(\d+)\+\+=4\] = r(\d+)"):
            mem[r[int(g[1])]] = r[int(g[2])]
            put = [(int(g[1]), r[int(g[1])] + 4)]
        elif g := m(r"r(\d+) = r(\d+) ([&+]|>>) r?(\d+)"):
            a, b = r[int(g[2])], r[int(g[4])] if " r" + g[4] in l[5:] and g[3] == "+" else int(g[4])
            put = [(int(g[1]), a & b if g[3] == "&" else a + b if g[3] == "+" else a % 2 ** 32 >> b)]
        elif g := m(r"r(\d+) = 0x(\w+)"):
            put = [(int(g[1]), struct.unpack("<f", bytes.fromhex(g[2])[::-1])[0])]
        elif g := m(r"r(\d+) = itof\(r(\d+)\)"):
            put = [(int(g[1]), F(float(r[int(g[2])])))]
        elif g := m(r"r(\d+) = r(\d+) ([+*]) r(\d+) \(f\)"):
            a, b = r[int(g[2])], r[int(g[4])]
            put = [(int(g[1]), F(a * b if g[3] == "*" else a + b))]
        elif g := m(r"r(\d+) \+= (-?\d+)"):
            put = [(int(g[1]), r[int(g[1])] + int(g[2]))]
        elif g := m(r"r(\d+) = r?(\d+)"):
            put = [(int(g[1]), r[int(g[2])] if "= r" in l else int(g[2]))]
        elif g := m(r"if \(r(\d+) (==|!=) 0\) goto (\w+)"):
            to = go(g[3]) if (r[int(g[1])] == 0) == (g[2] == "==") else to
        elif g := m(r"if \(--r(\d+) != 0\) goto (\w+)"):
            r[int(g[1])] -= 1
            to = go(g[2]) if r[int(g[1])] else to
        else:
            raise SystemExit("not simulated: " + l)
        if par:
            late = put
            assert "r8" in l or "r10" in l
        else:
            for k, v in late + put:
                r[k] = v
            late = []
        pc = to


def test():
    X, H, OUT, J, bins = 0x1000, 0x10000, 0x20000, 0x30000, 3
    for np in range(1, 33):
        for at in (0, 1, 2, 17, 30, 31):
            mem = {a: random.randrange(-2 ** 31, 2 ** 31) for a in range(X, X + 256 * bins + 16, 4)}
            mem.update({a: random.randrange(-2 ** 26, 2 ** 26) for a in range(H, H + 256 * bins + 16, 4)})
            n1 = min(np, 32 - at)
            mem.update(zip(range(J, J + 28, 4), (X, H, 8 * at, OUT, n1, np - n1, bins)))
            want = []
            for k in range(bins):
                re = im = 0
                for p in range(np):
                    x, h = X + 256 * k + 8 * ((at + p) % 32), H + 256 * k + 8 * p
                    re += mem[x] * mem[h] - mem[x + 4] * mem[h + 4]
                    im += mem[x] * mem[h + 4] + mem[x + 4] * mem[h]
                want += [F(F(float(v >> 32)) + F(F(float(v % 2 ** 32 >> 1)) * 2.0 ** -31)) for v in (re, im)]
            simulate(code(), mem, J)
            assert [mem[OUT + 4 * i] for i in range(2 * bins)] == want, (np, at)
    print("ok   the assembly gives the same sums, 1 to 32 partitions")


if sys.argv[1:] == ["test"]:
    test()
else:
    print("/* SPDX-License-Identifier: MPL-2.0\n * Copyright (C) 2026 tankg-fw contributors */")
    print("/* Generated by tools/gen_ir_mac.py: do not edit. */\n#pragma once")
    print("void ir_mac(struct mac *j);")
    print('__asm__(".section .text.ir_mac,\\"ax\\",@progbits\\n.align 2\\n.globl ir_mac\\n.type ir_mac,@function\\nir_mac:\\n"')
    for line in code():
        print('        "%s\\n"' % line)
    print('        ".size ir_mac, .-ir_mac\\n.text\\n");')

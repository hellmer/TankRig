#!/usr/bin/env python3
# SPDX-License-Identifier: MPL-2.0
# Copyright (C) 2026 tankg-fw contributors
"""Writes examples/tankg_fx/fx_nam_conv.h: NAM's inner loops in pi32v2 assembly, the same as ring_c(), pairs_c() and
head_c() in fx_nam.c; with "rs", fx_resample_fir.h: the resampler's, the same as run_c() in fx_resample.c. In the convolution
one instruction multiplies a 16-bit weight by an input's two frames and adds each product to its own 32-bit sum (three register
pairs: one per output, the low register the first frame). The rest uses 64-bit multiply-adds, whose high words are the results.
tools/pi32v2_pack.py pairs the loads and the stores with the arithmetic (a pair is one step). With "test", runs all of it on
that file's simulator against the same sums in Python.

  python3 tools/gen_nam_conv.py > examples/tankg_fx/fx_nam_conv.h
  python3 tools/gen_nam_conv.py rs > examples/tankg_fx/fx_resample_fir.h
  python3 tools/gen_nam_conv.py test
"""
import random
import struct
import sys

from pi32v2_pack import LOW, Machine, s16, s32, schedule

TRIES = 60                                      # orders to try for each loop: more find little

def pairs(K):
    """r0: struct pairs. On the stack: the weights, the taps, the constants, the frames' record now and its end"""
    out = ["%t = [sp+4]", "%w = [sp+0]", "%k = [sp+8]", "r9_r8 = d[%k+56]", "r11_r10 = d[%k+64]", "r13_r12 = d[%k+72]"]
    for k in range(K):
        out.append("%%p%d = [%%t+%d]" % (k, 4 * k))
        for i in range(9):                      # weight i: input i / 3, output i % 3
            n = 9 * k + i                       # (two weights a word, all along)
            w, x = "%%w%d" % (n // 2), "%%x%dx%d" % (k, i // 3)
            if n % 2 == 0:
                out.append(w + " = [%w++=4]")
            if i % 3 == 0:
                out.append("%s = [%%p%d+%d]" % (x, k, 4 * (i // 3)))
            a, h = 8 + 2 * (i % 3), "lh"[n % 2]
            out.append("r%d_r%d += %s.%s,%s.%s *|* %s.h,%s.l (ssat)" % (a + 1, a, w, h, w, h, x, x))
        out += ["%%q%d = %%p%d + 24" % (k, k), "[%%t+%d] = %%q%d" % (4 * k, k)]
    # r8..r13: the sums, output by output, two frames each; they become the layer's outputs
    out += ["%c = [sp+8]", "%r = [sp+12]"]
    for o in range(3):                          # the mixin, and LeakyReLU: the largest of v and 0.01 v
        a, b, n = 8 + 2 * o, 9 + 2 * o, dict(o=o, a=8 + 2 * o, b=9 + 2 * o, i=36 + 4 * o)
        out += [l % n for l in (
            "%%m%(o)d = [%%c+48]", "%%a%(o)dH_%%a%(o)dL = r%(a)d * %%m%(o)d (s)", "r%(b)d_r%(a)d = r%(b)d * %%m%(o)d (s)",
            "%%i%(o)d = [%%c+%(i)d]", "%%s%(o)d0 = [%%r+12]", "%%a%(o)dH_%%a%(o)dL += %%s%(o)d0 * %%i%(o)d (s)",
            "%%s%(o)d1 = [%%r+40]", "r%(b)d_r%(a)d += %%s%(o)d1 * %%i%(o)d (s)", "%%n%(o)d = [%%c+52]",
            "%%b%(o)dH_%%b%(o)dL = %%a%(o)dH * %%n%(o)d (s)", "%%d%(o)dH_%%d%(o)dL = r%(b)d * %%n%(o)d (s)",
            "r%(b)d = smax(r%(b)d, %%d%(o)dH)", "r%(a)d = smax(%%a%(o)dH, %%b%(o)dH)")]
        for f in range(2):                      # the head's sum
            n = dict(n="%d%d" % (o, f), at=16 + 4 * o + 28 * f, z=8 + 2 * o + f)
            out += ["%%h%(n)s = [%%r+%(at)d]" % n, "%%g%(n)s = %%h%(n)s + r%(z)d" % n, "[%%r+%(at)d] = %%g%(n)s" % n]
    out += ["%yL = 0", "%zL = 0"]               # the layer1x1 (the low words go on from output to output)
    for o in range(3):
        out += ["%%yH = [%%r+%d]" % (4 * o), "%%zH = [%%r+%d]" % (28 + 4 * o)]
        for k in range(3):
            out += ["%%l%d%d = [%%c+%d]" % (o, k, 12 * o + 4 * k), "%%yH_%%yL += %%l%d%d * r%d (s)" % (o, k, 8 + 2 * k),
                    "%%zH_%%zL += %%l%d%d * r%d (s)" % (o, k, 9 + 2 * k)]
        out += ["[%%r+%d] = %%yH" % (4 * o), "[%%r+%d] = %%zH" % (28 + 4 * o)]
    out += ["%u = %r + 56", "[sp+12] = %u", "%e = [sp+16]", "if (%u != %e) goto 1b"]
    regs = set(LOW) | {"r14", "r15"}
    return (["[--sp] = {rets, r15-r4}", "sp += -24", "r1 = [r0+0]", "r2 = [r0+4]", "r3 = [r0+12]", "r4 = [r0+8]", "r5 = [r0+16]",
             "[sp+0] = r1", "[sp+4] = r2", "[sp+8] = r3", "[sp+12] = r4", "[sp+16] = r5", "1:"] +
            schedule(out, regs, TRIES)[1] + ["sp += 24", "{pc, r15-r4} = [sp++]"])


def ring():
    loop = []
    for i in range(3):
        e = "r%d" % (12 + i)
        loop += ["%%x%d = [r1+%d]" % (i, 4 * i), "%s = %s + %%x%d" % (e, e, i), "%%n%d = %s >>> r3" % (i, e), "%s = %s & r11" % (e, e),
                 "h[r0+%d] = %%n%d" % (2 + 4 * i, i), "h[r0+%d] = %%n%d" % (12 + 4 * i, i), "%%o%d = %%n%d + r9" % (i, i),
                 "r8 = r8 | %%o%d" % i]
    loop += ["r1 = r1 + 28", "r0 = r0 + 12"]
    return (["[--sp] = {rets, r15-r4}", "r4 = 1", "r11 = r4 << r3", "r11 += -1", "r12 = r11 >> 1", "r13 = r12", "r14 = r12",
             "r8 = 0", "r9 = 32768", "1:"] + schedule(loop, set("r4 r5 r6 r7 r10 r15".split()), 400)[1] +
            ["if (--r2 != 0) goto 1b", "r0 = r8", "{pc, r15-r4} = [sp++]"])


def head():
    """r0 the first column, r1 the weights, r2 the outputs, r3 pairs of frames. Sample i: weight i for the first frame, i - 3
    for the second. A few weights go to the registers a paired load can not reach, to leave it room"""
    out, far = ["r8 = 0", "r9 = 0", "r10 = 0", "r11 = 0"], lambda i: i % 5 == 3
    name = lambda i: ("r%d" % (12 + i // 5 % 2)) if far(i) else "%%k%d" % i
    for i in range(51):
        out.append("%%x%d = [r0++=4]" % i)
        if i < 48:
            out += ["%s = [r1++=4]" % name(i), "r9_r8 += %s * %%x%d (s)" % (name(i), i)]
        if i > 2:
            out.append("r11_r10 += %s * %%x%d (s)" % (name(i - 3), i))
    # to float: the high word, and 31 bits of the low one
    out += ["%m = 0x4F800000"]
    for hi, lo, a in ((9, 8, 0), (11, 10, 4)):
        n = dict(h=hi, l=lo, a=a)
        out += [l % n for l in ("%%h%(h)d = itof(r%(h)d)", "%%l%(h)d = r%(l)d >> 1", "%%n%(h)d = itof(%%l%(h)d)",
                                "%%p%(h)d = %%h%(h)d * %%m (f)", "%%q%(h)d = %%n%(h)d + %%n%(h)d (f)",
                                "%%y%(h)d = %%p%(h)d + %%q%(h)d (f)", "[r14+%(a)d] = %%y%(h)d")]
    return (["[--sp] = {rets, r15-r4}", "r14 = r2", "r15 = r3", "1:"] + schedule(out, set("r2 r3 r4 r5 r6 r7".split()), TRIES)[1] +
            ["r14 += 8", "r1 += -192", "r0 += -180", "if (--r15 != 0) goto 1b", "{pc, r15-r4} = [sp++]"])


def fir(phases, taps, step):
    """r0: struct run in fx_resample.c. The read point goes step / phases on for each output"""
    out = ["[--sp] = {rets, r15-r4}", "r1 = r0", "r4 = [r1+0]", "r5 = [r1+4]", "r12 = [r1+8]", "r13 = [r1+12]", "r14 = [r1+16]",
           "r15 = 0x33800000", "1:", "r8 = 0", "r9 = 0", "r0 = %d" % (phases // 2), "if (r14 > r0) goto 2f",
           "r6 = r14 * %d" % (2 * taps), "r6 += r4"]
    def row(at):                                # a tap's product, and the next sample at the same time
        out = ["r3 = [r5++=4]"]
        for i in range(taps):
            out += ["r2 = h[r6+%d] (s)" % at(i)] + (["r9_r8 += r2 * r3 (s)  #", "r3 = [r5++=4]"] if i < taps - 1 else ["r9_r8 += r2 * r3 (s)"])
        return out
    out += row(lambda i: 2 * i) + ["goto 3f", "2:", "r6 = %d" % phases, "r6 = r6 - r14", "r6 = r6 * %d" % (2 * taps), "r6 += r4"]
    out += row(lambda i: 2 * (taps - 1 - i)) + ["3:", "r9_r8 >>= 15", "r8 = itof(r8)", "r8 = r8 * r15 (f)", "[r12++=4] = r8"]
    whole, part = step // phases, step % phases
    out += ["r5 += %d" % (4 * whole + 4 - 4 * taps), "r14 += %d" % (part - phases), "ifs (r14 < 0) {", "r14 += %d" % phases, "r5 += -4", "}"]
    return out + ["if (--r13 != 0) goto 1b", "[r1+4] = r5", "[r1+16] = r14", "{pc, r15-r4} = [sp++]"]


def put(m, at, words):
    for i, w in enumerate(words): m.sw(at + 4 * i, w)


def test():
    rnd = random.Random(7)
    word = lambda bits=32: rnd.randrange(-2 ** (bits - 1), 2 ** (bits - 1))
    for K in (6, 15):                           # as pairs_c()
        code = pairs(K)
        for n in (1, 2, 5, 16):
            for big in (13, 16):                # (at 16 bits everywhere, the sums saturate)
                m, W, T, R, C, J = Machine(), 0x1000, 0x2000, 0x3000, 0x4000, 0x5000
                w = [[word(big) for _ in range(9)] for _ in range(K)]
                flat = sum(w, []) + [0]
                put(m, W, [flat[i] & 0xFFFF | flat[i + 1] << 16 for i in range(0, 9 * K, 2)])
                x = [0x10000 + 0x1000 * k for k in range(K)]
                for a in x: put(m, a, [word() for _ in range(6 * n)])
                put(m, T, x)
                rec = [word(26) for _ in range(14 * n)]
                put(m, R, rec)
                kt = [word(30) for _ in range(13)] + [42949673] + [word(24) for _ in range(3)]
                put(m, C, kt[:14] + [kt[14 + i // 2] for i in range(6)])
                put(m, J, [W, T, R, C, R + 56 * n])
                got = {}
                for p in range(n):
                    z = [kt[14 + i // 2] for i in range(6)]
                    for k in range(K):
                        for i in range(9):
                            q = m.lw(x[k] + 24 * p + 4 * (i // 3))
                            for f in range(2):
                                v = z[i % 3 * 2 + f] + s16(w[k][i]) * s16(q >> 16 * f)
                                z[i % 3 * 2 + f] = max(-2 ** 31, min(2 ** 31 - 1, v))
                    r = [rec[14 * p + 7 * f:14 * p + 7 * f + 7] for f in range(2)]
                    for i in range(6):
                        v = z[i] * kt[12] + r[i % 2][3] * kt[9 + i // 2]
                        v = (v >> 32) * kt[13] if v < 0 else v
                        z[i] = v >> 32
                        r[i % 2][4 + i // 2] = s32(r[i % 2][4 + i // 2] + z[i])
                    low = [0, 0]
                    for i in range(6):
                        v = r[i % 2][i // 2] * 2 ** 32 + low[i % 2] + sum(z[2 * k + i % 2] * kt[i // 2 * 3 + k] for k in range(3))
                        r[i % 2][i // 2], low[i % 2] = s32(v >> 32), v % 2 ** 32
                    rec[14 * p:14 * p + 14] = r[0] + r[1]
                m.run(code, J)
                assert [m.lw(R + 4 * i) for i in range(14 * n)] == rec, (K, n, big)
                assert [m.lw(T + 4 * k) for k in range(K)] == [a + 24 * n for a in x]
        print("ok   the convolution, %2d taps: %.1f steps a frame, %.1f instructions" % (K, m.slots / 2 / n, m.count / 2 / n))
    code = ring()                               # as ring_c()
    for n, sh, bits in ((1, 1, 17), (28, 3, 19), (31, 5, 22), (32, 1, 14)):
        m, P, R = Machine(), 0x1000, 0x8000
        put(m, P, [word() for _ in range(3 * n + 6)])
        rec = [word(bits) for _ in range(7 * n)]
        put(m, R, rec)
        want, e, over = dict(m.h), [(2 ** sh - 1) >> 1] * 3, 0
        for f in range(n):
            for i in range(3):
                e[i] += rec[7 * f + i]
                v = e[i] >> sh
                e[i] &= 2 ** sh - 1
                want[P + 12 * f + 4 * i + 2] = want[P + 12 * f + 4 * i + 12] = v & 0xFFFF
                over |= (v + 32768) % 2 ** 32
        assert m.run(code, P, R, n, sh) % 2 ** 32 == over and m.h == want, (n, sh)
    print("ok   the history: %.1f steps a frame, %.1f instructions" % (m.slots / n, m.count / n))
    F = lambda v: struct.unpack("<f", struct.pack("<f", v))[0]
    code = head()                               # as head_c()
    for n in (1, 14, 16):
        m, X, W, Y = Machine(), 0x1000, 0x8000, 0x9000
        x, k = [word(31) for _ in range(6 * n + 48)], [word(27) for _ in range(48)]
        put(m, X, x); put(m, W, k)
        put(m, W + 192, [word() for _ in range(4)])
        m.run(code, X, W, Y, n)
        for f in range(2 * n):
            a = sum(p * q for p, q in zip(k, x[3 * f:]))
            want = F(F(float(a >> 32)) * 4294967296.0 + F(float(a % 2 ** 32 >> 1)) * 2.0)
            assert m.f(m.lw(Y + 4 * f)) == want, (n, f)
    print("ok   the head: %.1f steps a frame, %.1f instructions" % (m.slots / 2 / n, m.count / 2 / n))
    for phases, taps, step in ((160, 16, 147), (147, 20, 160)):    # as run_c()
        m, X, Kt, Y, J, n = Machine(), 0x1000, 0x8000, 0x20000, 0x30000, 139
        x, k = [word(27) for _ in range(200)], [[word(15) for _ in range(taps)] for _ in range(phases // 2 + 1)]
        put(m, X, x)
        for i, v in enumerate(sum(k, [])): m.h[Kt + 2 * i] = v & 0xFFFF
        put(m, J, [Kt, X, Y, n, 5])
        m.run(fir(phases, taps, step), J)
        at = 5
        for i in range(n):
            p, o = at % phases, at // phases
            a = sum(c * v for c, v in zip(k[p] if p <= phases // 2 else k[phases - p][::-1], x[o:]))
            assert m.f(m.lw(Y + 4 * i)) == F(F(float(s32(a >> 15))) / 16777216.0), (phases, i)
            at += step
        assert (m.lw(J + 4) - X) // 4 == at // phases and m.lw(J + 16) == at % phases
        print("ok   the resampler, %d taps: %.1f steps an output, %.1f instructions" % (taps, m.slots / n, m.count / n))


if sys.argv[1:] == ["test"]:
    test()
elif __name__ == "__main__":
    rs = sys.argv[1:] == ["rs"]
    print("/* SPDX-License-Identifier: MPL-2.0\n * Copyright (C) 2026 tankg-fw contributors */")
    print("/* Generated by tools/gen_nam_conv.py: do not edit. */\n#pragma once\n#include <stdint.h>")
    print("struct run;                                     /* (fx_resample.c) */" if rs else "struct pairs;                                   /* (fx_nam.c) */")
    for name, proto, code in ((("rs_up", "void %s(struct run *j);", fir(160, 16, 147)),
                               ("rs_down", "void %s(struct run *j);", fir(147, 20, 160))) if rs else
                              (("nam_ring", "uint32_t %s(int16_t *p, const int32_t *rec, uint32_t nf, uint32_t sh);", ring()),
                               ("nam_pairs6", "void %s(struct pairs *j);", pairs(6)),
                               ("nam_pairs15", "void %s(struct pairs *j);", pairs(15)),
                               ("nam_head", "void %s(const int32_t *s, const int32_t *k, float *y, uint32_t n);", head()))):
        print(proto % name)
        print('__asm__(".section .text.%s,\\"ax\\",@progbits\\n.align 2\\n.globl %s\\n.type %s,@function\\n%s:\\n"' % ((name,) * 4))
        for l in code:
            print('        "%s\\n"' % l)
        print('        ".size %s, .-%s\\n.text\\n");' % (name, name))

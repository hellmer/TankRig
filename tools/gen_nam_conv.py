#!/usr/bin/env python3
# SPDX-License-Identifier: MPL-2.0
# Copyright (C) 2026 tankg-fw contributors
"""Writes examples/tankg_fx/fx_nam_conv.h: NAM's inner loops in pi32v2 assembly, the same as ring_c(), pairs_c() and
head_c() in fx_nam.c; with "rs", fx_resample_fir.h: the resampler's, the same as run_c() in fx_resample.c. In the convolution one instruction multiplies a 16-bit weight by an input's two frames and adds
each product to its own 32-bit sum (three register pairs: one per output, the low register the first frame). The rest
uses 64-bit multiply-adds, whose high words are the results. "#": in parallel with the next instruction.

  python3 tools/gen_nam_conv.py > examples/tankg_fx/fx_nam_conv.h
  python3 tools/gen_nam_conv.py rs > examples/tankg_fx/fx_resample_fir.h
"""
import sys


def pairs(K):
    x = [3, 5, 14]                              # a tap's three inputs, both frames in each
    out = ["[--sp] = {rets, r15-r4}", "r1 = r0", "1:", "r0 = [r1+0]", "r2 = [r1+4]", "r4 = [r1+12]",
           "r8 = [r4+56]", "r10 = [r4+60]", "r12 = [r4+64]", "r9 = r8", "r11 = r10", "r13 = r12"]
    out += ["r4 = [r2+0]"]
    for k in range(K):                          # (loads go ahead of their use, which would wait for them)
        out += ["r7_r6 = d[r0++=8]"] + ["r%d = [r4+%d]" % (r, 4 * i) for i, r in enumerate(x)]
        out += ["r4 += 24", "[r2++=4] = r4"]
        for i in range(9):                      # weight i: input i / 3, output i % 3
            if i == 4:
                out.append("r7_r6 = d[r0++=8]")
            if i == 8:
                out.append("r6 = [r0++=4]")
            a, w, h, r = 8 + 2 * (i % 3), 6 + i // 2 % 2, "lh"[i % 2], x[i // 3]
            out.append("r%d_r%d += r%d.%s,r%d.%s *|* r%d.h,r%d.l (ssat)" % (a + 1, a, w, h, w, h, r, r))
            if i == 5 and k < K - 1:
                out.append("r4 = [r2+0]")
    # r8..r13: the sums, output by output, two frames each; they become the layer's outputs
    out += ["r4 = [r1+12]", "r5 = [r1+8]", "r0 = [r4+48]", "r3 = [r4+52]", "r2 = [r4+36]",
            "r14 = [r5+12]", "r15 = [r5+40]"]
    for o in range(3):                          # mixin, LeakyReLU: the two frames in turns, so none waits for itself
        a, b = 8 + 2 * o, 9 + 2 * o
        out += ["r7_r6 = r%d * r0 (s)" % a, "r%d_r%d = r%d * r0 (s)" % (b, a, b), "r7_r6 += r14 * r2 (s)",
                "r%d_r%d += r15 * r2 (s)" % (b, a)]
        if o < 2:                               # the next output's mixin weight
            out.append("r2 = [r4+%d]" % (40 + 4 * o))
        out += ["ifs (r7 < 0) {", "r7_r6 = r7 * r3 (s)", "}", "ifs (r%d < 0) {" % b, "r%d_r%d = r%d * r3 (s)" % (b, a, b), "}",
                "r%d = r7" % a]
    H = [2, 6, 0, 3, 14, 15]                    # the head's sum
    at = [16 + 4 * (i // 2) + 28 * (i % 2) for i in range(6)]
    out += ["r%d = [r5+%d]" % (r, a) for r, a in zip(H, at)]
    out += ["r%d = r%d + r%d" % (r, r, 8 + i) for i, r in enumerate(H)]
    out += ["[r5+%d] = r%d" % (a, r) for r, a in zip(H, at)]
    W = [0, 2, 3]                               # the layer1x1, output by output
    out += ["r%d = [r4+%d]" % (r, 4 * i) for i, r in enumerate(W)]
    for o in range(3):
        nxt = {2: 0, 4: 1} if o < 2 else {}     # the next output's weights, where the registers are free
        out += ["r7 = [r5+%d]" % (4 * o), "r15 = [r5+%d]" % (28 + 4 * o)]
        # (the low words go on from output to output: nothing to clear)
        out += ["r3 = [r4+%d]" % (12 * o + 8)] if o else ["r6 = 0", "r14 = 0"]
        for i in range(6):
            m = "%s += r%d * r%d (s)" % (("r7_r6", "r15_r14")[i % 2], W[i // 2], 8 + i)
            if i in nxt:
                out += [m + "  #", "r%d = [r4+%d]" % (W[nxt[i]], 12 * (o + 1) + 4 * nxt[i])]
            else:
                out.append(m)
        out += ["[r5+%d] = r7" % (4 * o), "[r5+%d] = r15" % (28 + 4 * o)]
    return out + ["r5 += 56", "[r1+8] = r5", "r2 = [r1+16]", "if (r5 != r2) goto 1b",
                  "{pc, r15-r4} = [sp++]"]


def ring():
    out = ["[--sp] = {rets, r15-r4}", "r4 = 1", "r4 = r4 << r3", "r4 += -1", "r5 = r4 >> 1", "r6 = r5", "r7 = r5",
           "r8 = 0", "r9 = 32768", "r10 = r2", "1:"]
    for i in range(3):
        e = "r%d" % (5 + i)
        out += ["r2 = [r1+%d]" % (4 * i), "%s += r2" % e, "r2 = %s >>> r3" % e, "%s &= r4" % e,
                "h[r0+%d] = r2" % (2 + 4 * i), "h[r0+%d] = r2" % (12 + 4 * i), "r2 = r2 + r9", "r8 = r8 | r2"]
    return out + ["r0 += 12", "r1 += 28", "if (--r10 != 0) goto 1b", "r0 = r8", "{pc, r15-r4} = [sp++]"]


def head():
    """r0 the first column, r1 the weights, r2 the outputs, r3 pairs of frames"""
    out = ["[--sp] = {rets, r15-r4}", "1:"] + ["r%d = 0" % r for r in range(4, 8)]
    q, x = [8, 9, 10, 11, 12], [13, 14]         # the last weights read, the last samples
    ld = lambda i: ["r%d = [r0+%d]" % (x[i % 2], 4 * i)] + (["r%d = [r1+%d]" % (q[i % 5], 4 * i)] if i < 48 else [])
    out += ld(0)
    for i in range(51):                         # sample i: weight i for the first frame, i - 3 for the second
        if i < 50:
            out += ld(i + 1)
        if i < 48:
            out.append("r5_r4 += r%d * r%d (s)" % (q[i % 5], x[i % 2]))
        if i > 2:
            out.append("r7_r6 += r%d * r%d (s)" % (q[(i - 3) % 5], x[i % 2]))
    for hi, lo, a in ((5, 4, 0), (7, 6, 4)):    # to float: the high word, and 31 bits of the low one
        out += ["r%d = itof(r%d)" % (hi, hi), "r8 = 0x4F800000", "r%d = r%d >> 1" % (lo, lo), "r%d = itof(r%d)" % (lo, lo),
                "r%d = r%d * r8 (f)" % (hi, hi), "r%d = r%d + r%d (f)" % (lo, lo, lo), "r%d = r%d + r%d (f)" % (hi, hi, lo),
                "[r2+%d] = r%d" % (a, hi)]
    return out + ["r2 += 8", "r0 += 24", "if (--r3 != 0) goto 1b", "{pc, r15-r4} = [sp++]"]


def fir(phases, taps, step):
    """r0: struct run in fx_resample.c. The read point goes step / phases on for each output"""
    out = ["[--sp] = {rets, r15-r4}", "r1 = r0", "r4 = [r1+0]", "r5 = [r1+4]", "r12 = [r1+8]", "r13 = [r1+12]", "r14 = [r1+16]",
           "r15 = 0x33800000", "1:", "r8 = 0", "r9 = 0", "r0 = %d" % (phases // 2), "if (r14 > r0) goto 2f",
           "r6 = r14 * %d" % (2 * taps), "r6 += r4"]
    row = lambda at: [l for i in range(taps) for l in ("r2 = h[r6+%d] (s)" % at(i), "r3 = [r5+%d]" % (4 * i), "r9_r8 += r2 * r3 (s)")]
    out += row(lambda i: 2 * i) + ["goto 3f", "2:", "r6 = %d" % phases, "r6 = r6 - r14", "r6 = r6 * %d" % (2 * taps), "r6 += r4"]
    out += row(lambda i: 2 * (taps - 1 - i)) + ["3:", "r9_r8 >>= 15", "r8 = itof(r8)", "r8 = r8 * r15 (f)", "[r12++=4] = r8"]
    whole, part = step // phases, step % phases
    out += ["r5 += %d" % (4 * whole + 4), "r14 += %d" % (part - phases), "ifs (r14 < 0) {", "r14 += %d" % phases, "r5 += -4", "}"]
    return out + ["if (--r13 != 0) goto 1b", "[r1+4] = r5", "[r1+16] = r14", "{pc, r15-r4} = [sp++]"]


if __name__ == "__main__":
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

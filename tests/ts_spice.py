#!/usr/bin/env python3
# SPDX-License-Identifier: MPL-2.0
# Copyright (C) 2026 tankg-fw contributors
"""The Tube Screamer (examples/tankg_fx/fx_m_ts.c) against its circuit, a TS808 part by part, in ngspice.

  python3 tests/ts_spice.py          (needs ngspice, gcc, numpy and scipy; well under a minute)

The circuit is the one ElectroSmash analyses (electrosmash.com/tube-screamer-analysis), its amplifiers with the JRC4558's
3 MHz. Bass and guitar notes go through both, compared as in muff_spice.py.
"""
import sys
from concurrent.futures import ThreadPoolExecutor

from muff_spice import FS, block, build, compare, note, spice

VOLTS = 1.5                                     # (as in fx_m_ts.c)
CIRCUIT = """* Tube Screamer TS808
VCC vcc 0 9
VB vb 0 4.5
C1 in a 20n
R1 a b1 1k
R2 b1 vb 510k
Q1 vcc b1 e1 QN
R3 e1 0 10k
C2 e1 p1 1u
R5 p1 vb 10k
X1 p1 m1 o1 OPAMP
R4 m1 g1 4.7k
C3 g1 vb 47n
R6 m1 o1 {feedback}
C4 m1 o1 51p
D1 m1 o1 DN
D2 o1 m1 DN
R7 o1 p2 1k
C5 p2 0 0.22u
R9 p2 vb 10k
X2 p2 m2 o2 OPAMP
R10 m2 o2 1k
RTA p2 w {tone_a}
RTB w m2 {tone_b}
R8 w c6 220
C6 c6 0 0.22u
C7 o2 d1 1u
R11 d1 v1 1k
RV v1 vb 100k
C8 v1 b2 0.1u
R12 b2 vb 510k
Q2 vcc b2 e2 QN
R13 e2 0 10k
RB e2 d2 100
C9 d2 out 10u
RC out 0 10k
RL out 0 1meg
.subckt OPAMP p m o
G1 0 x p m 1
R1 x 0 100k
C1 x 0 53.05n
E1 o 0 x 0 1
.ends
.model QN NPN(IS=1e-14 BF=300 VAF=100 CJC=3p CJE=8p TF=0.4n)
.model DN D(IS=2.52n RS=0.568 N=1.752 CJO=4p TT=4n)
"""


def circuit(drive, tone):
    pot = min(max(tone * tone * (3 - 2 * tone), 0.0005), 0.9995)
    return CIRCUIT.format(feedback=51e3 + 500e3 * drive * (0.07 + 0.93 * drive ** 2), tone_a=20e3 * pot, tone_b=20e3 * (1 - pot))


def main():
    lib, n = build("ts"), int(FS * 0.5)
    # note, volts at the jack, drive, tone, most the difference may be
    cases = ((41.2, 0.3, 0.5, 0.5, -30), (82.4, 0.3, 0.5, 0.5, -30), (82.4, 0.05, 0.0, 0.5, -30), (196, 0.3, 0.5, 1.0, -30),
             (110, 0.3, 1.0, 0.0, -30), (82.4, 0.02, 1.0, 0.5, -30), (330, 0.1, 0.7, 0.7, -30), (82.4, 1.0, 1.0, 1.0, -30))
    with ThreadPoolExecutor(4) as pool:
        refs = list(pool.map(lambda c: spice("ts%g_%g_%g_%g" % c[:4], note(*c[:2], n), circuit(*c[2:4])), cases))
    ok = [compare(f"{hz:5.1f} Hz, {volts} V, drive {d}, tone {t}", r, block(lib, note(hz, volts, n), d, t, 1.0, 1.0) * VOLTS, hz, most)
          for (hz, volts, d, t, most), r in zip(cases, refs)]
    sys.exit(not all(ok))


if __name__ == "__main__":
    main()

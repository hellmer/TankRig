#!/usr/bin/env python3
# SPDX-License-Identifier: MPL-2.0
# Copyright (C) 2026 tankg-fw contributors
"""The Big Muff (examples/tankg_fx/fx_m_fuzz.c) against its circuit: the NYC one, part by part, in ngspice.

  python3 tests/muff_spice.py          (needs ngspice, gcc, numpy and scipy; about half a minute)

The circuit is the one ElectroSmash analyses (electrosmash.com/big-muff-pi-analysis); simulated, it rests and amplifies
as they say (first collector near 7 V, first stage 16.7 dB, clippers 23 and 25). Bass and guitar notes go through both: the
difference between the two outputs, once lined up in time and level, stays 18 dB or more under the sound (24 at the
levels one plays at), the level within 1 dB, and each octave from 60 Hz to 4 kHz within 1.5 dB.
"""
import ctypes
import os
import subprocess
import sys
import tempfile

import numpy as np
from scipy.signal import resample_poly

FS, OVER, VOLTS, GAIN = 44118.0, 4, 1.5, 7.0 / 3.8        # (VOLTS, and OUT over the last transistor's gain: as in fx_m_fuzz.c)
FX = os.path.join(os.path.dirname(os.path.abspath(__file__)), "..", "examples", "tankg_fx")
TMP = tempfile.mkdtemp()

CIRCUIT = """* Big Muff Pi, NYC
VCC vcc 0 9
C1 in a 1u
R2 a b1 39k
R14 b1 0 47k
R9 b1 c1 470k
C10 b1 c1 470p
R18 vcc c1 10k
Q1 c1 b1 e1 QN
R22 e1 0 100
C4 c1 p1 1u
RSA p1 w {sus_a}
RSB w p0 {sus_b}
R23 p0 0 1k
C5 w d1 100n
R19 d1 b2 10k
R20 b2 0 100k
R17 b2 c2 470k
C12 b2 c2 470p
C6 b2 m2 1u
D1 m2 c2 DN
D2 c2 m2 DN
R13 vcc c2 10k
Q2 c2 b2 e2 QN
R10 e2 0 150
C13 c2 d2 100n
R12 d2 b3 10k
R3 b3 0 100k
R15 b3 c3 470k
C11 b3 c3 470p
C7 b3 m3 1u
D3 m3 c3 DN
D4 c3 m3 DN
R11 vcc c3 10k
Q3 c3 b3 e3 QN
R21 e3 0 150
R8 c3 ta 39k
C8 ta 0 10n
C9 c3 tb 4n
R5 tb 0 22k
RTA ta tw {tone_a}
RTB tb tw {tone_b}
C3 tw b4 100n
RA b4 vcc 470k
RB b4 0 100k
Q4 c4 b4 e4 QN
R6 vcc c4 15k
R4 e4 0 3.3k
C2 c4 out 100n
RV out 0 100k
.model QN NPN(IS=5.911e-15 BF=800 VAF=62 IKF=0.014 BR=1.27 CJC=4.0p CJE=4.97p TF=0.3n TR=4n)
.model DN D(IS=2.52n RS=0.568 N=1.752 CJO=4p TT=4n)
"""


def muff(sustain, tone):
    s, t = np.clip(sustain, 0.001, 0.999), np.clip(tone, 0.005, 0.995)
    return CIRCUIT.format(sus_a=100e3 * (1 - s), sus_b=100e3 * s, tone_a=100e3 * t, tone_b=100e3 * (1 - t))


def spice(name, x, circuit):
    """the circuit's output, in volts, for x in volts"""
    base = os.path.join(TMP, name)
    dt, step = 1 / (FS * OVER), 1 / (FS * OVER * 2)
    with open(base + ".in", "w") as f:
        f.writelines(f"{i * dt:.9e} {v:.7e}\n" for i, v in enumerate(resample_poly(x, OVER, 1)))
    with open(base + ".cir", "w") as f:
        f.write(circuit)
        f.write(f"""A1 %v([in]) src
.model src filesource (file="{base}.in" amploffset=[0] amplscale=[1])
.option reltol=1e-4
.tran {dt:.9e} {(len(x) * OVER - 2) * dt:.9e} 0 {step:.9e}
.control
run
linearize v(out)
set wr_singlescale
option numdgt=8
wrdata {base}.out v(out)
.endc
.end
""")
    r = subprocess.run(["ngspice", "-b", base + ".cir"], capture_output=True, text=True)
    if not os.path.exists(base + ".out"):
        sys.exit(r.stdout[-2000:] + r.stderr[-2000:])
    return resample_poly(np.loadtxt(base + ".out")[:, 1], 1, OVER)


class Knobs(ctypes.Structure):
    _fields_ = [(n, ctypes.c_float) for n in ("main", "a", "b", "c", "tempo")] + [("p", ctypes.c_void_p)]


def build(effect):
    c, so = os.path.join(TMP, "go.c"), os.path.join(TMP, "go.so")
    with open(c, "w") as f:
        f.write('#include "fx_multi.h"\nunsigned size(void) { return mfx_%s.bytes; }\n'
                "void go(void *s, float *x, unsigned n, const struct mfx_knobs *k)\n"
                "{ for (unsigned i = 0; i < n; i += 128) mfx_%s.process(s, x + i, x + i, n - i < 128 ? n - i : 128, k); }\n" % (effect, effect))
    subprocess.run(["gcc", "-O2", "-shared", "-fPIC", "-I" + FX, c, os.path.join(FX, f"fx_m_{effect}.c"), os.path.join(FX, "fx_twice.c"), "-o", so], check=True)
    return ctypes.CDLL(so)


def block(lib, x, *knobs):
    y = np.ascontiguousarray(x / VOLTS, dtype=np.float32)
    state, k = ctypes.create_string_buffer(lib.size() + 8), Knobs(*knobs, 0.0, None)
    lib.go(state, y.ctypes.data_as(ctypes.c_void_p), len(y), ctypes.byref(k))
    return y.astype(float)


def note(hz, volts, n):                         # a plucked string: eight harmonics, the high ones dying sooner
    t = np.arange(n) / FS
    x = sum(np.sin(2 * np.pi * hz * k * t + k * k) * np.exp(-3 * k * t) / k for k in range(1, 9)) * np.minimum(1, t / 0.003)
    return volts * x / np.abs(x).max()


def octaves(y, n=4096):
    p = np.mean([abs(np.fft.rfft(y[i:i + n] * np.hanning(n))) ** 2 for i in range(0, len(y) - n + 1, n // 2)], 0)
    hz = np.arange(len(p)) * FS / n
    return 10 * np.log10([1e-6 * p.sum() + p[(hz >= c / 2 ** 0.5) & (hz < c * 2 ** 0.5)].sum() for c in (85, 170, 340, 680, 1360, 2720)])


def compare(what, r, y, hz, most):
    """the block's output y against the circuit's r, printed; False if they are further apart than they should"""
    m = min(len(r), len(y)) - 64
    fy, fr = np.fft.rfft(y[:m], 2 * m), np.fft.rfft(r[:m], 2 * m)
    late = np.argmax(np.fft.irfft(fy * fr.conj(), 16 * m)[:480]) / 8     # (the half-band filters)
    y = np.fft.irfft(fy * np.exp(1j * np.pi * np.arange(m + 1) * late / m), 2 * m)[300:m - 100]
    r = r[300:m - 100]
    g = (y @ r) / (y @ y)
    diff, level = 10 * np.log10(np.sum((g * y - r) ** 2) / np.sum(r ** 2)), -20 * np.log10(g)
    off = np.abs(octaves(y * g) - octaves(r))[0 if hz < 90 else 1:].max()
    ok = diff < most and abs(level) < 1 and off < 1.5
    print(f"{'ok  ' if ok else 'FAIL'} {what}: difference {diff:.1f} dB (under {most}), "
          f"level {level:+.1f} dB, octaves within {off:.1f} dB, {late:.1f} samples late", flush=True)
    return ok


def main():
    lib, bad, n = build("fuzz"), False, int(FS * 0.5)
    # note, volts at the jack, sustain, tone, most the difference may be
    for i, (hz, volts, s, t, most) in enumerate((
            (41.2, 0.3, 0.6, 0.5, -24), (82.4, 0.3, 0.6, 0.5, -24), (82.4, 0.05, 0.3, 0.5, -24), (196, 0.3, 0.6, 1.0, -24),
            (110, 0.3, 1.0, 0.0, -23), (82.4, 0.02, 1.0, 0.5, -23), (82.4, 1.0, 1.0, 0.5, -18))):
        x = note(hz, volts, n)
        r, y = spice(f"n{i}", x, muff(s, t)), block(lib, x, s, t, 1.0, 0.0) / GAIN
        bad |= not compare(f"{hz:5.1f} Hz, {volts} V, sustain {s}, tone {t}", r, y, hz, most)
    sys.exit(bad)


if __name__ == "__main__":
    main()

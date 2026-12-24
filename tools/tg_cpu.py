#!/usr/bin/env python3
# SPDX-License-Identifier: MPL-2.0
# Copyright (C) 2026 tankg-fw contributors
"""CPU of tankg_fx on a real pedal, over USB MIDI (Linux; close the editor first).
  tools/tg_cpu.py presets    every saved preset as it is
  tools/tg_cpu.py blocks     each block alone, then loaded chains (with the capture and the cabinet in use)
  tools/tg_cpu.py all        both
  tools/tg_cpu.py changes    what changing presets, scenes, chains, captures and the rate costs: audio blocks that came late (1 min)
The output is muted meanwhile and no preset is saved. At the end (or on Ctrl+C) the pedal gets back the preset, the
capture, the cabinet and every parameter it had, and the script checks it (changes not saved in the preset's other
scenes are lost: save it first). Numbers are per mille of an audio block:
mean, the highest peak, and the mean of each block. The noise remover is off while measuring: with its gate shut the
cabinet and others skip their work."""
import glob
import os
import select
import sys
import time

CH = 0xBF
NAME = {1: "od", 2: "delay", 3: "reverb", 4: "nam", 5: "pitch", 9: "split", 10: "cab", 16: "lofi", 17: "gate", 18: "fuzz",
        19: "eq", 20: "dereso", 21: "comp", 22: "ts", 23: "sat"}
SLOTS = range(4, 12)
SKIP = {(4, 3), (6, 0), (11, 0), (11, 1)}                             # read only


def stat_of(b):
    return 8 + b if b <= 16 else 30 + b if b <= 18 else 32 + b if b <= 20 else 56 if b == 21 else 2 * b + 13


def port():
    for m in sorted(glob.glob("/dev/snd/midiC*D0")):
        card = m[len("/dev/snd/midiC"):-2]
        try:
            if open(f"/proc/asound/card{card}/usbid").read().strip().lower().startswith("1209:"):
                return m
        except OSError:
            pass
    sys.exit("no pedal with tankg_fx on USB")


class Pedal:
    def __init__(self):
        try:
            self.fd = os.open(port(), os.O_RDWR | os.O_NONBLOCK)
        except OSError as e:
            sys.exit(f"cannot open the pedal's MIDI ({e.strerror}): close the editor")
        self.buf, self.st, self.b, self.p, self.m = [], 0, 0, 0, 0
        self.v, self.cc, self.names, self.entry, self.stats = {}, {}, {}, None, []

    def send(self, *pairs):
        d = b"".join(bytes([CH, c, v]) for c, v in pairs)
        while d:
            select.select([], [self.fd], [], 5)
            try:
                d = d[os.write(self.fd, d[:96]):]
            except BlockingIOError:
                time.sleep(0.001)

    def set(self, b, p, v):
        self.send((99, b), (98, p), (6, v >> 7), (38, v & 127))
        time.sleep(0.004)

    def on_cc(self, c, v):
        if c == 99: self.b = v
        elif c == 98: self.p = v
        elif c == 6: self.m = v
        elif c == 38:
            x = self.m << 7 | v
            self.v[self.b, self.p] = x
            if self.b == 6: self.stats.append((self.p, x))
        elif c == 24: self.entry = [v, ""]
        elif c == 25 and self.entry: self.entry[1] += chr(v)
        elif c == 26 and self.entry:
            self.names[self.entry[0]] = self.entry[1] if v else None
            self.entry = None
        else: self.cc[c] = v

    def read(self, seconds, until=None):
        """until: stop as soon as this CC arrives"""
        end = time.time() + seconds
        while (left := end - time.time()) > 0:
            if not select.select([self.fd], [], [], left)[0]:
                return False
            for x in os.read(self.fd, 4096):
                if x >= 0xF8: continue
                if x & 0x80: self.st, self.buf = x, []; continue
                self.buf.append(x)
                if len(self.buf) == 2:
                    if self.st == CH:
                        self.on_cc(*self.buf)
                        if self.buf[0] == until: return True
                    self.buf = []
        return False

    def dump(self):
        self.read(0.1)
        self.v = {k: x for k, x in self.v.items() if k[0] == 6}
        self.cc.pop(119, None)
        self.send((119, 1))
        if not self.read(5, until=119):
            sys.exit("the pedal does not answer")
        return {k: x for k, x in self.v.items() if k[0] != 6}, {c: self.cc.get(c, 127) for c in (30, 31, 35)}

    def store(self, cmd, n):
        self.cc.pop(27, None)
        self.send((99, 7), (98, cmd), (6, n >> 7), (38, n & 127))
        self.read(4, until=27)
        self.read(0.3)
        return self.cc.get(27) in (None, 1)

    def chain(self, blocks):
        self.set(9, 0, 0); self.set(9, 1, 0)
        for s in SLOTS: self.set(0, s, 0)
        for s, b in zip(SLOTS, blocks): self.set(0, s, b)
        for b in NAME:
            if b != 9: self.set(b, 0, int(b in blocks))

    def measure(self, label, settle=1.5, seconds=2.6):
        self.read(settle)
        late0, over0 = self.v.get((6, 4), 0), self.v.get((6, 45), 0)
        self.stats = []
        self.read(seconds)
        got = {}
        for p, x in self.stats: got.setdefault(p, []).append(x)
        if 0 not in got:
            print(f"{label:34} no meters"); return
        mean = lambda p: sum(got[p]) / len(got[p]) if p in got else 0
        each = " ".join(f"{NAME[b]} {mean(stat_of(b)):.0f}" for b in NAME if mean(stat_of(b)) >= 0.5)
        flags = ""
        if self.v.get((6, 4), 0) != late0: flags += f"  LATE +{self.v[6, 4] - late0}"
        if self.v.get((6, 45), 0) != over0: flags += "  OVERLOAD GUARD TRIPPED"
        print(f"{label:34} mean {mean(0):4.0f}  peak {max(got.get(1, [0])):4d}  pool {self.v.get((6, 6), 0)} KiB  | {each}{flags}", flush=True)


def presets(d):
    for k in range(15):
        if not d.names.get(k) and d.names.get(k) != "": continue
        if not d.store(0, k): print(f"preset {k + 1}: not loaded"); continue
        d.set(0, 1, 1); d.set(0, 12, 0)
        v, cur = d.dump()
        on = [NAME.get(v[0, s], "?") + ("" if v.get((v[0, s], 0)) else "(off)") for s in SLOTS if v.get((0, s))]
        print(f"preset {k + 1} «{d.names[k]}»: {' > '.join(on)}  paths {v.get((9, 0))}/{v.get((9, 1))} "
              f"capture {cur[31]} cabinet {cur[35]} 48k {v.get((4, 4))}")
        d.measure(f"  preset {k + 1}")


def blocks(d):
    d.chain([]); d.measure("empty chain")
    for b in (1, 2, 3, 5, 10, 16, 17): d.chain([b]); d.measure(NAME[b])
    d.set(18, 4, 0); d.chain([18]); d.measure("fuzz (Big Muff)")
    d.set(18, 4, 1023); d.measure("fuzz (Fuzz Face)")
    for p in (2, 4, 7, 10): d.set(19, p, 700)
    d.chain([19]); d.measure("eq, four bands")
    d.chain([20]); d.measure("dereso")
    if (21, 0) in d.v:                              # (a firmware with the compressor)
        d.chain([21]); d.measure("comp")
    if (22, 0) in d.v:                              # (with the Tube Screamer)
        d.chain([22]); d.measure("tube screamer")
    if (23, 0) in d.v:                              # (with the saturation)
        d.chain([23])
        for k, n in enumerate(("tape", "triode", "pentode", "transformer", "transistor")): d.set(23, 5, k); d.measure("saturation, " + n)
        if (23, 6) in d.v:                          # (with its range)
            d.set(23, 6, 400); d.measure("saturation, from 222 Hz"); d.set(23, 7, 700); d.measure("saturation, 222 Hz to 4 kHz")
            d.set(23, 6, 0); d.set(23, 7, 1023)
    d.chain([4])
    for r in (0, 1): d.set(4, 4, r); d.measure(f"nam {'48' if r else '44.1'} kHz")
    for c in ([5, 4, 10], [5, 4, 10, 3], [5, 1, 4, 10, 2, 3], [5, 18, 4, 10, 19, 3], [17, 5, 18, 4, 19, 10, 2, 3]):
        for r in (0, 1):
            d.chain(c); d.set(4, 4, r)
            d.measure("+".join(NAME[b] for b in c) + (" 48k" if r else " 44k"))


def changes(d):
    def go(label, do, times=6):
        d.read(1.2)                                 # (the meters come twice a second: these are from before)
        late0, over0, d.stats = d.v.get((6, 4), 0), d.v.get((6, 45), 0), []
        for i in range(times):
            do(i)
            d.read(0.25)
        d.read(1.2)
        peak = max([x for p, x in d.stats if p == 1] or [0])
        trips = d.v.get((6, 45), 0) - over0
        print(f"{label:34} {times} changes  late {d.v.get((6, 4), 0) - late0}  peak {peak}"
              + ("  OVERLOAD GUARD TRIPPED" if trips else ""), flush=True)
        return d.v.get((6, 4), 0) - late0

    def quiet_store(n):
        d.store(0, n); d.set(0, 1, 1); d.set(0, 12, 0)

    saved = [k for k in range(15) if d.names.get(k) is not None]
    captures = [k - 64 for k in range(64, 80) if d.names.get(k) is not None]
    total = 0
    if saved: total += go("presets", lambda i: quiet_store(saved[i % len(saved)]))
    full = [5, 1, 4, 10, 2, 3]
    total += go("eq <-> pitch+od+nam+cab+delay+rev", lambda i: d.chain([19] if i & 1 else full))
    d.chain(full)
    total += go("nam off and on", lambda i: d.set(4, 0, i & 1))
    total += go("nam 44.1 <-> 48 kHz", lambda i: d.set(4, 4, i & 1))
    total += go("reverb off and on", lambda i: d.set(3, 0, i & 1))
    if d.v.get((11, 1)):                            # (a firmware with scenes; the ones here are never saved)
        if d.v[11, 1] == 4: d.set(11, 3, 3 if d.v[11, 0] != 3 else 0); d.read(0.2)
        a, b = d.v[11, 0], d.v[11, 1]
        d.chain(full)
        d.set(11, 2, 0); d.read(0.2)                # one more, and to it
        for x in full: d.set(x, 0, 0)
        total += go("scenes: all blocks on <-> off", lambda i: d.set(11, 0, b if i & 1 else a))
        for k, x in {(5, 0): 1, (5, 1): 12, (1, 0): 1, (1, 1): 900, (2, 0): 1, (2, 1): 900, (3, 0): 1, (3, 5): 1000,
                     (4, 0): 1, (4, 1): 300, (10, 0): 1, (10, 1): 300}.items(): d.set(*k, x)
        total += go("scenes: all on, other knobs", lambda i: d.set(11, 0, a if i & 1 == 0 else b))
        d.set(11, 0, a); d.set(11, 3, b); d.read(0.2)
    if captures: total += go("captures", lambda i: d.store(3, captures[i % len(captures)]))
    print(f"late in all: {total}")


def restore(d, v0, cur0):
    if cur0[30] != 127: d.store(0, cur0[30])
    now, cur = d.dump()
    if cur0[31] != 127 and cur[31] != cur0[31]: d.store(3, cur0[31])
    if cur0[35] != 127 and cur[35] != cur0[35]: d.store(6, cur0[35])
    if (11, 0) in v0:
        for s in range(3, v0[11, 1] - 1, -1):
            if d.v.get((11, 1), 0) > s: d.set(11, 3, s); d.read(0.1)
        d.set(11, 0, v0[11, 0])
    for _ in range(3):
        now, cur = d.dump()
        diff = {k for k in v0 if k not in SKIP and now.get(k) != v0[k]}
        if not diff: break
        if any(k[0] == 0 and k[1] in SLOTS or k in ((9, 0), (9, 1)) for k in diff):
            d.set(9, 0, 0); d.set(9, 1, 0)
            for s in SLOTS: d.set(0, s, 0)
            for s in SLOTS: d.set(0, s, v0[0, s])
            for p in (0, 1): d.set(9, p, v0.get((9, p), 0))
        for k in sorted(diff, key=lambda k: (k == (0, 1), k)):      # the mute last
            if not (k[0] == 0 and k[1] in SLOTS) and k not in ((9, 0), (9, 1)): d.set(*k, v0[k])
        d.read(0.3)
    now, cur = d.dump()
    diff = {k: (v0[k], now.get(k)) for k in v0 if (k not in SKIP or k[0] == 11) and now.get(k) != v0[k]}
    print("RESTORED: everything as it was" if not diff and cur == cur0 else f"NOT THE SAME: {diff} {cur0} -> {cur}")


def main():
    what = sys.argv[1] if len(sys.argv) == 2 else ""
    if what not in ("presets", "blocks", "all", "changes"):
        sys.exit(__doc__)
    d = Pedal()
    v0, cur0 = d.dump()
    print(f"protocol {d.cc.get(118)}  preset {cur0[30]}  capture {cur0[31]}  cabinet {cur0[35]}  second core {v0.get((0, 3))}")
    print("before:", " ".join(f"{b}.{p}={x}" for (b, p), x in sorted(v0.items())))
    if v0.get((4, 3)) and cur0[31] == 127:
        sys.exit("the capture playing is not saved in the pedal: loading a preset would lose it. Nothing touched.")
    if cur0[30] == 127 and v0.get((11, 1), 1) > 1:
        sys.exit("the scenes playing are not saved in a preset: they would be lost. Nothing touched.")
    try:
        d.set(0, 1, 1); d.set(0, 12, 0)
        d.measure("as it was (muted)")
        if what == "changes": changes(d)
        if what in ("presets", "all"): presets(d)
        if what in ("blocks", "all"):
            if cur0[30] != 127: d.store(0, cur0[30]); d.set(0, 1, 1); d.set(0, 12, 0)
            blocks(d)
    finally:
        restore(d, v0, cur0)


main()

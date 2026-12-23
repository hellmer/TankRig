# SPDX-License-Identifier: MPL-2.0
# Copyright (C) 2026 tankg-fw contributors
"""Packs straight-line pi32v2 code, and runs it on a small simulator. The chip starts two instructions at once when the
first is an arithmetic one and the second ("#" joins them) a load or a store with a short address and a register of
r0..r7: schedule() orders a list of instructions so that as many as it can go in pairs, and picks the registers.

  %name           a register to choose; letters and digits (any free one; r0..r7 where a paired load or store needs it)
  %nameH_%nameL   a 64-bit pair of them
  r9_r8, r14...   as they are
A value that is needed waits for a load two slots, and one slot for the rest (less only if nothing else can go).

Fewer pairs and single instructions is what makes a loop faster on the pedal. Cycles of each that best explain fourteen loops
timed there (tools/lab, within 8 %): a load or a store alone 1.7, plain arithmetic 1.4 and with a load 1.7, a double 16-bit
multiply-add 1.7 and 2.1, a 64-bit one 1.6 and 2.7, a float operation with a load 2.9. An order that counted the RAM's two
cycles a word and let arithmetic go alone meanwhile looked 10 % faster on paper and came out 6 % slower."""
import random
import re

REG = r"(?:%[A-Za-z0-9]+(?:_%[A-Za-z0-9]+)?|r\d+_r\d+|r\d+|sp)"
LOAD = re.compile(r"(%s) = (h?)\[(%s)(?:\+(\d+)|(\+\+=-?4))\]$" % (REG, REG))
STORE = re.compile(r"(h?)\[(%s)(?:\+(\d+)|(\+\+=-?4))\] = (%s)$" % (REG, REG))
LOW = ["r%d" % i for i in range(8)]


class Op:
    def __init__(self, text):
        self.text, self.key, self.write = text, None, False
        regs = lambda s: set(re.findall(r"%[A-Za-z0-9]+|r\d+|sp", s))
        m = LOAD.match(text)
        s = STORE.match(text)
        self.mem = bool(m or s)
        if m:
            self.defs, self.uses = regs(m[1]), regs(m[3])
            self.short(m[1], m[3], m[4], 2 if m[2] else 4)
            self.key, inc = (m[3], m[4]), m[5]
            self.low = {m[1], m[3]}
            if inc: self.defs |= regs(m[3])
        elif s:
            self.defs, self.uses, self.write = set(), regs(s[2]) | regs(s[5]), True
            self.short(s[5], s[2], s[3], 2 if s[1] else 4)
            self.key, inc = (s[2], s[3]), s[4]
            self.low = {s[5], s[2]}
            if inc: self.defs |= regs(s[2])
        elif text.startswith("if "):
            self.defs, self.uses, self.low, self.last = set(), regs(text), set(), True
        else:
            left, how, right = re.match(r"(\S+) (\+=|-=|&=|>>=|=) (.*)", text).groups()
            self.defs, self.uses, self.low = regs(left), regs(right), set()
            if how != "=": self.uses |= self.defs
            if "= d[" in text: self.alone = True
        self.low = {x for x in self.low if x[0] == "%"}
        self.wait = 2 if m else 1

    alone = last = False

    def short(self, data, base, at, size):          # does it fit the 16-bit forms, the ones that go second?
        fits = lambda r: r[0] == "%" or r in LOW
        if not (fits(data) and (fits(base) or base == "sp")) or (at and int(at) > (15 * size if base != "sp" else 124)):
            self.mem, self.alone = False, True


def links(ops):
    """for each op, the ones it waits for: {index: slots}"""
    out, last_def, last_use, mem = [], {}, {}, []
    for i, o in enumerate(ops):
        need = {}
        def after(j, n): need[j] = max(need.get(j, 0), n)
        for r in o.uses:
            if r in last_def: after(last_def[r], ops[last_def[r]].wait if not (r in ops[last_def[r]].key if ops[last_def[r]].key else False) else 1)
        for r in o.defs:
            if r in last_def: after(last_def[r], 1)
            for j in last_use.get(r, ()):
                if j != i: after(j, 1)
        if o.key:
            for j in mem:
                if (o.write or ops[j].write) and ops[j].key == o.key and o.key[1] is not None: after(j, 1)
            mem.append(i)
        if o.last: need.update({j: need.get(j, 1) for j in range(i)})
        for r in o.uses: last_use.setdefault(r, []).append(i)
        for r in o.defs: last_def[r] = i; last_use[r] = []
        out.append(need)
    return out


def once(ops, need, rnd, noise, free0, ahead):
    n = len(ops)
    after = [[] for _ in ops]
    for i, d in enumerate(need):
        for j in d: after[j].append(i)
    depth = [0] * n
    for i in reversed(range(n)):
        depth[i] = max([depth[k] + need[k][i] for k in after[i]] or [0]) + 1
    low = set().union(*(o.low for o in ops))
    users = {}
    for i, o in enumerate(ops):
        for r in o.uses | o.defs:
            if r[0] == "%": users.setdefault(r, set()).add(i)
    rank = [i + rnd.uniform(-noise, noise) - 0.05 * depth[i] for i in range(n)]
    reg, free, at, out, left, t = {}, set(free0), {}, [], set(range(n)), 0
    done_regs = []
    while left:
        for when, r in list(done_regs):
            if when < t: free.add(r); done_regs.remove((when, r))
        first = min(left)
        got = []
        for want_mem in (False, True):
            cand = [i for i in left if ops[i].mem == want_mem and i < first + ahead and not (got and ops[got[0]].alone)
                    and all(j in at and at[j] < t and at[j] + w <= t for j, w in need[i].items())]
            for i in sorted(cand, key=lambda i: rank[i]):
                new = [r for r in ops[i].defs if r[0] == "%" and r not in reg]
                pick, pool = {}, set(free)
                pairs = {r[:-1] for r in new if r[-1] in "HL"}
                if pairs:                       # both halves at the first one's write
                    for p in pairs:
                        ok = sorted((x for x in range(0, 16, 2) if {"r%d" % x, "r%d" % (x + 1)} <= pool and
                                     (x < 8 or not {p + "H", p + "L"} & low)), key=lambda x: x < 8)
                        if not ok: break
                        pick[p + "L"], pick[p + "H"] = "r%d" % ok[0], "r%d" % (ok[0] + 1)
                        pool -= set(pick.values())
                    if len(pick) < 2 * len(pairs): continue
                    new = [r for r in new if r not in pick]
                for r in new:
                    ok = sorted((x for x in pool if r not in low or x in LOW), key=lambda x: (x in LOW, int(x[1:])))
                    if not ok: break
                    pick[r] = ok[0]; pool.discard(ok[0])
                else:
                    reg.update(pick); free = pool
                    got.append(i); left.discard(i); at[i] = t
                    break
        for i in got:
            for r in ops[i].uses | ops[i].defs:
                if r[0] == "%":
                    users[r].discard(i)
                    if not users[r]: done_regs.append((t, reg[r]))
        if got:
            texts = [re.sub(r"%[A-Za-z0-9]+", lambda m: reg[m[0]], ops[i].text) for i in got]
            out += [texts[0] + "  #", texts[1]] if len(texts) == 2 else texts
        t += 1
        if t > 4 * n: return None
    return t, out


def schedule(lines, free, tries=400, seed=1):
    ops = [Op(l) for l in lines]
    need, rnd, best = links(ops), random.Random(seed), None
    for k in range(tries):
        r = once(ops, need, rnd, rnd.choice((0, 2, 4, 8, 14)), free, rnd.choice((8, 14, 20, 30, 45)))
        if r and (best is None or (r[0], len(r[1])) < (best[0], len(best[1]))): best = r
    assert best, "the registers do not do"
    return best


# ---- the simulator ----
s32 = lambda v: (v + 2 ** 31) % 2 ** 32 - 2 ** 31
s16 = lambda v: (v + 2 ** 15) % 2 ** 16 - 2 ** 15


class Machine:
    """registers and memory (a dict of halfwords by address) for the instructions these generators use"""
    def __init__(self, mem=None):
        import struct
        self.r, self.h, self.st, self.slots, self.count = [0] * 16, dict(mem or {}), struct, 0, 0
        self.sp = 0x7F000000

    def lw(self, a):
        assert a % 4 == 0, hex(a)
        return s32(self.h[a] | self.h[a + 2] << 16)

    def sw(self, a, v):
        assert a % 4 == 0, hex(a)
        self.h[a], self.h[a + 2] = v & 0xFFFF, v >> 16 & 0xFFFF

    def f(self, v): return self.st.unpack("<f", self.st.pack("<I", v & 0xFFFFFFFF))[0]
    def b(self, v): return s32(self.st.unpack("<I", self.st.pack("<f", v))[0])

    def one(self, l, r):
        """what instruction l writes: ([(register, value)], [(address, value, size)], jump)"""
        m = lambda p: re.fullmatch(p, l)
        base = lambda s: self.sp if s == "sp" else r[int(s[1:])]
        val = lambda s: r[int(s[1:])] if s[0] == "r" else s32(int(s, 0))
        R, V = r"r(\d+)", r"(r\d+|-?\w+)"
        P = lambda h, lo: s32(r[int(h)]) * 2 ** 32 + r[int(lo)] % 2 ** 32
        inc = lambda s, by: [(int(s[1:]), base(s) + by)]
        if g := m(R + r" = (h?)\[(r\d+|sp)(?:\+(\d+)|\+\+=(-?\d+))\]( \(s\))?"):
            a = base(g[3]) + int(g[4] or 0)
            return [(int(g[1]), s16(self.h[a]) if g[2] else self.lw(a))] + (inc(g[3], int(g[5])) if g[5] else []), [], None
        if g := m(R + r"_" + R + r" = d\[(r\d+|sp)(?:\+(\d+)|\+\+=(\d+))\]"):
            a = base(g[3]) + int(g[4] or 0)
            assert a % 8 == 0
            return [(int(g[1]), self.lw(a + 4)), (int(g[2]), self.lw(a))] + (inc(g[3], int(g[5])) if g[5] else []), [], None
        if g := m(r"(h?)\[(r\d+|sp)(?:\+(\d+)|\+\+=(-?\d+))\] = " + R):
            return inc(g[2], int(g[4])) if g[4] else [], [(base(g[2]) + int(g[3] or 0), r[int(g[5])], 2 if g[1] else 4)], None
        if g := m(R + r"_" + R + r" \+= r(\d+)\.(\w),r\d+\.\w \*\|\* r(\d+)\.h,r\d+\.l \(ssat\)"):
            w, x = r[int(g[3])], r[int(g[5])]
            w = s16(w >> 16 if g[4] == "h" else w)
            sat = lambda v: max(-2 ** 31, min(2 ** 31 - 1, v))
            return [(int(g[1]), sat(s32(r[int(g[1])]) + w * s16(x >> 16))), (int(g[2]), sat(s32(r[int(g[2])]) + w * s16(x)))], [], None
        if g := m(R + r"_" + R + r" ([+-]?=) " + R + r" \* " + R + r" \(s\)"):
            v = s32(r[int(g[4])]) * s32(r[int(g[5])])
            v = v if g[3] == "=" else P(g[1], g[2]) + (v if g[3] == "+=" else -v)
            v = (v + 2 ** 63) % 2 ** 64 - 2 ** 63
            return [(int(g[1]), v >> 32), (int(g[2]), s32(v))], [], None
        if g := m(R + r"_" + R + r" >>= (\d+)"):
            v = P(g[1], g[2]) >> int(g[3])
            return [(int(g[1]), v >> 32), (int(g[2]), s32(v))], [], None
        if g := m(R + r" = smax\(" + R + ", " + R + r"\)"):
            return [(int(g[1]), max(s32(r[int(g[2])]), s32(r[int(g[3])])))], [], None
        if g := m(R + r" = itof\(" + R + r"\)"):
            return [(int(g[1]), self.b(float(s32(r[int(g[2])]))))], [], None
        if g := m(R + r" = " + R + r" ([-+*]) " + R + r" \(f\)"):
            a, b = self.f(r[int(g[2])]), self.f(r[int(g[4])])
            return [(int(g[1]), self.b(a * b if g[3] == "*" else a + b if g[3] == "+" else a - b))], [], None
        if g := m(R + r" = " + R + r" (>>>|>>|<<|[-+&|*]) " + V):
            a, b = r[int(g[2])], val(g[4])
            v = {">>>": lambda: s32(a) >> b, ">>": lambda: a % 2 ** 32 >> b, "<<": lambda: a << b, "+": lambda: a + b, "-": lambda: a - b,
                 "&": lambda: a & b, "|": lambda: a | b, "*": lambda: a * b}[g[3]]()
            return [(int(g[1]), s32(v))], [], None
        if g := m(R + r" ([+&|])= " + V):
            a, b = r[int(g[1])], val(g[3])
            return [(int(g[1]), s32(a + b if g[2] == "+" else a & b if g[2] == "&" else a | b))], [], None
        if g := m(R + r" = " + V):
            return [(int(g[1]), val(g[2]))], [], None
        if g := m(r"sp \+= (-?\d+)"):
            self.sp += int(g[1])
            return [], [], None
        if g := m(r"if \(--" + R + r" != 0\) goto (\w+)"):
            return [(int(g[1]), r[int(g[1])] - 1)], [], g[2] if r[int(g[1])] - 1 else None
        if g := m(r"ifs? \(" + R + r" (==|!=|<|>) " + V + r"\) goto (\w+)"):
            a, b = s32(r[int(g[1])]), val(g[3])
            return [], [], g[4] if {"==": a == b, "!=": a != b, "<": a < b, ">": a > b}[g[2]] else None
        if g := m(r"goto (\w+)"):
            return [], [], g[1]
        raise SystemExit("not simulated: " + l)

    def run(self, lines, *args):
        for i, a in enumerate(args): self.r[i] = a
        label = [(l[:-1], i) for i, l in enumerate(lines) if l.endswith(":")]
        rep, pc, skip = [], 0, None
        while True:
            l = lines[pc]
            if l.startswith("{pc"): return self.r[0]
            if l.endswith(":") or l.startswith("[--sp]"): pc += 1; continue
            if g := re.fullmatch(r"rep (r?\d+) \{", l):
                rep = [pc + 1, self.r[int(g[1][1:])] if g[1][0] == "r" else int(g[1])]; pc += 1; continue
            if g := re.fullmatch(r"ifs \(r(\d+) < 0\) \{", l):
                skip = next(i for i in range(pc, len(lines)) if lines[i] == "}")
                self.slots += 1; self.count += 1
                pc = pc + 1 if s32(self.r[int(g[1])]) < 0 else skip + 1
                continue
            if l == "}" and pc == skip: pc += 1; continue
            if l == "}":
                rep[1] -= 1
                pc = rep[0] if rep[1] else pc + 1
                continue
            both = [l.rstrip("# ")] + ([lines[pc + 1]] if l.endswith("#") else [])
            got = [self.one(x, self.r) for x in both]          # (both read before either writes)
            wrote = [k for g in got for k, _ in g[0]]
            assert len(wrote) == len(set(wrote)), "two writes to a register: " + str(both)
            self.slots += 1; self.count += len(both)
            jump = None
            for regs, stores, to in got:
                for a, v, size in stores:
                    if size == 4: self.sw(a, v)
                    else: self.h[a] = v & 0xFFFF
                for k, v in regs: self.r[k] = s32(v)
                jump = to or jump
            pc += len(both)
            if jump:
                near = [i for n, i in label if n == jump[:-1]]
                pc = min(i for i in near if i >= pc) if jump[-1] == "f" else max(i for i in near if i < pc)

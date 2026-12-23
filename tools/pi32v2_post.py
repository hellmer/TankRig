# SPDX-License-Identifier: MPL-2.0
# Copyright (C) 2026 tankg-fw contributors
"""Packs what clang writes for a C file: pi32v2_post.py in.s out.s clang -target pi32v2...   (build.sh runs it for the files that gain by it).
Between two labels or jumps, it puts the instructions in another order and gives the values that do not leave the stretch
other registers, so that more loads and stores go together with an arithmetic one (pi32v2_pack.py says which can, and what
it is worth). The same operations on the same values: the result is the same bit for bit. What it does not know (another
instruction, a change of sp, a call) it leaves in its place, and a stretch that would not gain stays as it was.
Each new order is checked apart from the way it was found (check()): every instruction reads what it read, memory is
written in an order that cannot be told from the old one, and the same is left in the registers that are used later.
tests/post_test.py runs whole functions from before and after against the C."""
import multiprocessing
import random
import re
import subprocess
import sys

ALL = frozenset(range(16))
CALL_USES, CALL_KILLS = frozenset(range(4)), frozenset(range(4))        # (r4 to r15 are kept by whoever is called)
regs = lambda s: [int(x) for x in re.findall(r"(?<![A-Za-z])r(\d+)", s)]
SET = re.compile(r"(.+?) (=|\+=|-=|&=|\|=|\^=|<<=|>>=|>>>=) (.+)$")
SAME = re.compile(r"r\d+ (\+=|-=|&=|\|=|\^=|<<=|>>=|>>>=) ")
SHORT = re.compile(r"(?:r\d+ = )?([hb]?)\[(r\d+|sp)(?:\+(\d+)|\+\+=(-?\d+))\]( \(u\))?(?: = r\d+)?$")
OTHER = ("rets", "reti", "psr", "csync", "ssync", "idle", "cli", "sti", "lock", "test", "maccs", "icfg", "seq", "rep ", "tbb", "goto r")
COST = {"m": 1.7, "a": 1.4, "f": 2.0, "am": 1.7, "fm": 2.6}


def slow(t): return "(f)" in t or "itof" in t or "utof" in t or "ftoi" in t or "ftou" in t


class Op:
    """one instruction, or a few that stay together (a conditional block): the registers read, written, and both"""
    def __init__(self, lines):
        self.lines, self.end, self.bar, self.fixed = lines, False, False, False
        self.apart = False
        self.uses, self.defs, self.tied, self.mem = set(), set(), set(), []
        t = lines[0]
        if len(lines) > 1:
            self.many()
        elif "goto" in t or t in ("rts",) or t.startswith("{pc"):
            self.end = True
            self.uses = set(regs(t))
            if "--r" in t: self.tied = self.defs = {int(re.search(r"--r(\d+)", t)[1])}
            if "goto" not in t: self.uses = {0, 1}
            if not re.search(r"goto \.LBB", t) and "goto" in t: self.bar = True
        elif t.startswith("call"):
            self.bar, self.uses, self.defs = True, set(CALL_USES) | set(regs(t)), set(CALL_KILLS)
        elif t.startswith("[--sp]") or t.startswith("sp ") or not SET.match(t) or any(w in t for w in OTHER):
            self.bar = True
            self.uses, self.defs = set(regs(t)), set()
            if t.startswith("[--sp]"): self.uses = set()
            elif not t.startswith("sp "): self.uses = set(ALL)
        else:
            self.one(t)
        self.a = len(lines) == 1 and t not in self.long and not self.mem and not self.end and not self.bar
        self.b = bool(len(lines) == 1 and self.mem and SHORT.match(t))
        if self.b:
            g = SHORT.match(t)
            size = {"h": 2, "b": 1, "": 4}[g[1]]
            self.b = (int(g[3] or 0) <= (124 if g[2] == "sp" else 15 * size) and int(g[3] or 0) % size == 0
                      and (g[4] is None or int(g[4]) in {4: (4, -4), 2: (2,), 1: ()}[size]) and bool(g[5]) == (g[1] != "" and t[0] == "r")
                      and not (g[1] and g[2] == "sp"))
        self.kind = "m" if self.mem and len(lines) == 1 else "f" if slow(t) else "a"
        self.wait = 2 if (self.kind != "a") else 1

    slots, long = set(), set()                          # the compiler's own places in the stack; what cannot go first

    def one(self, t):
        left, how, right = SET.match(t).groups()
        inc = re.search(r"\[(?:(?:\+\+|--)r(\d+)|r(\d+)(?:\+\+|--))", t)
        size = 8 if "d[" in t else 2 if "h[" in t else 1 if "b[" in t else 4
        if "[" in left:
            self.uses |= set(regs(t))
            n = 4 * len(regs(right)) if "{" in right else size
            self.mem.append((True, left, n))
        else:
            self.defs, self.uses = set(regs(left)), set(regs(right))
            if how != "=": self.uses |= self.defs; self.tied |= self.defs
            if "[" in right: self.mem.append((False, right, 4 * len(regs(left)) if "{" in left else size))
        if inc:
            b = int(inc[1] or inc[2])
            if b in self.defs: self.fixed = True
            self.defs.add(b); self.tied.add(b)
        if "{" in t or re.search(r"r\d+_r\d+", t): self.fixed = True

    def many(self):
        """a conditional block, or two instructions the compiler joined that cannot be told apart"""
        if self.lines[0].endswith("#"):
            a, b = Op([self.lines[0].rstrip("# ")]), Op([self.lines[1]])
            self.uses, self.defs, self.tied = a.uses | b.uses, a.defs | b.defs, (a.uses | b.uses) & (a.defs | b.defs)
            self.mem, self.fixed = a.mem + b.mem, True
            return
        self.uses = set(regs(self.lines[0]))
        assert not re.search(r"--|\+\+", self.lines[0]), self.lines[0]
        parts, now = [], None
        for l in self.lines:
            if re.match(r"ifs?f? .*\{$", l) or l == "} else {":
                now = [set(), set()]; parts.append(now)                 # read before written, written
            elif l != "}":
                o = Op([l.rstrip("# ")])
                if o.bar or o.end or l.endswith("#") : self.bar = True
                now[0] |= o.uses - now[1]
                now[1] |= o.defs
                self.mem += [(w, a if "[sp+" in a else "?", n) for w, a, n in o.mem]
        may = set().union(*(p[1] for p in parts))
        must = parts[0][1] & parts[1][1] if len(parts) == 2 else set()
        for p in parts: self.uses |= p[0]
        self.uses |= may - must
        self.defs = may
        self.tied = self.uses & may
        if self.bar: self.uses = set(ALL)


def text(op, read, write):
    """the instruction with its registers changed: read and write, {old: new}"""
    sub = lambda s, m: re.sub(r"(?<![A-Za-z])r(\d+)", lambda g: "r%d" % m[int(g[1])], s)
    both = {**read, **write}                                            # (tied: the same in both)
    if len(op.lines) > 1:
        return [sub(l, both) for l in op.lines]
    t = op.lines[0]
    g = SET.match(t)
    if not g or "[" in g[1]: return [sub(t, both if not g else read)]
    return [sub(g[1], write) + " " + g[2] + " " + sub(g[3], read)]


# ---- the file: functions, stretches, what is live ----
def parse(lines):
    """[(kind, value)]: ("raw", line) or ("op", Op) or ("label", name)"""
    out, i, apart = [], 0, False
    clean = lambda l: re.sub(r"\s+", " ", re.sub(r"/\*.*?\*/", "", l.split(";")[0])).strip()
    while i < len(lines):
        l, c = lines[i], clean(lines[i])
        i += 1
        if g := re.match(r"(\.?\w+):", l):
            out.append(("label", g[1], l)); continue
        if "@apart" in l:
            apart = True; continue
        if not c or not l[0].isspace() or c.startswith(".") or c.startswith("#"):
            out.append(("raw", l)); continue
        group, nested, raw = [c], False, [l]
        def more():
            nonlocal i
            while not clean(lines[i]) or clean(lines[i])[0] == "#":
                raw.append(lines[i]); i += 1            # (#APP, #NO_APP)
            k, x = clean(lines[i]), lines[i]
            i += 1
            group.append(k); raw.append(x)
            return k
        if c.endswith("{") and not c.startswith("rep"):
            depth = 1
            while depth:
                k = more()
                depth += k.endswith("{") - k.startswith("}")
                if k.endswith("{") and not k.startswith("}"): nested = True
        elif c.endswith("{"):
            raise SystemExit("rep: not expected from the compiler")
        elif c.endswith("#"):
            more()
        if nested:
            o = Op(["nested"])
            o.lines = group
            out.append(("op", o, raw)); continue
        if c.endswith("#"):
            a, b = Op([group[0].rstrip("# ")]), Op([group[1]])
            if a.bar or b.bar or a.end or b.end or b.uses & a.defs or a.defs & b.defs:
                o = Op(group)
                o.bar |= a.bar or b.bar or a.end or b.end
                if o.bar: o.uses = set(ALL)
                out.append(("op", o, raw))
            else:
                out += [("op", a, raw), ("op", b, [])]
        else:
            out.append(("op", Op(group), raw))
        if apart: out[-1][1].apart, apart = True, False
    return out


def live(items):
    """what is live after each stretch: {index of its last item: registers}. A stretch ends at a jump or before a label"""
    blocks, now = [], None
    for i, it in enumerate(items):
        if it[0] == "raw" : continue
        if it[0] == "label" or now is None:
            now = {"names": [], "ops": [], "at": []}; blocks.append(now)
            if it[0] == "label": now["names"].append(it[1]); continue
        now["ops"].append(it[1]); now["at"].append(i)
        if it[1].end or "goto" in " ".join(it[1].lines): now = None
    name = {n: k for k, b in enumerate(blocks) for n in b["names"]}
    for k, b in enumerate(blocks):
        s = set()
        words = " ".join(l for o in b["ops"] for l in o.lines)
        for g in re.findall(r"goto (\.?\w+)", words): s.add(name[g])
        last = b["ops"][-1].lines[0] if b["ops"] else ""
        if not (last.startswith("goto") or last == "rts" or last.startswith("{pc")) and k + 1 < len(blocks): s.add(k + 1)
        b["next"], b["in"], b["out"] = s, set(), set()
    again = True
    while again:
        again = False
        for b in reversed(blocks):
            out = set().union(*(blocks[k]["in"] for k in b["next"])) if b["next"] else set()
            l = set(out)
            for o in reversed(b["ops"]): l = l - (o.defs - o.tied if not (o.bar and len(o.lines) > 1) else set()) | o.uses
            if out != b["out"] or l != b["in"]: again = True
            b["out"], b["in"] = out, l
    for k, b in enumerate(blocks):                      # in a loop: it can come back to itself
        seen, todo = set(), list(b["next"])
        while todo:
            j = todo.pop()
            if j not in seen: seen.add(j); todo += blocks[j]["next"]
        b["again"] = k in seen
    return blocks


# ---- a stretch ----
def addresses(ops):
    """for each op, its memory accesses as (writes, root, offset, size, spill): the same root, the same unknown value"""
    val, fresh, out = {r: (("in", r), 0) for r in ALL}, 0, []
    for k, o in enumerate(ops):
        acc = []
        for w, a, n in o.mem:
            g = re.search(r"\[(?:(\+\+)?(r\d+|sp)(?:(\+\+)?(?:\+|=)(-?\w+))?|(sp))\]", a)
            if a == "?" or not g :
                acc.append((w, None, 0, n, False)); continue
            base = g[2] or g[5]
            try: by = int(g[4] or "0", 0)
            except ValueError: acc.append((w, None, 0, n, False)); continue
            root, off = ("sp", 0) if base == "sp" else val[int(base[1:])]
            at = off + (0 if g[3] else by)
            spill = base == "sp" and at in Op.slots and n == 4
            acc.append((w, root, at, n, spill))
        out.append(acc)
        t = o.lines[0]
        new = {}
        for r in o.defs: fresh += 1; new[r] = (("v", fresh), 0)
        if len(o.lines) == 1:
            if g := re.fullmatch(r"r(\d+) = r(\d+)(?: \+ (-?\w+))?", t):
                if not re.fullmatch(r"r\d+", g[3] or ""): new[int(g[1])] = (val[int(g[2])][0], val[int(g[2])][1] + int(g[3] or "0", 0))
            elif g := re.fullmatch(r"r(\d+) = sp \+ (\w+)", t): new[int(g[1])] = ("sp", int(g[2], 0))
            elif g := re.fullmatch(r"r(\d+) \+= (-?(?:0x)?[0-9A-Fa-f]+)", t): new[int(g[1])] = (val[int(g[1])][0], val[int(g[1])][1] + int(g[2], 0))
            elif g := re.search(r"\[(?:\+\+)?r(\d+)(?:\+\+)?=(-?\w+)\]", t):
                try: new[int(g[1])] = (val[int(g[1])][0], val[int(g[1])][1] + int(g[2], 0))
                except ValueError: pass
        val.update(new)
    return out


def clash(x, y, apart):
    """may two accesses not change places? A 16-bit and a 32-bit one by different pointers may: in C they are never the same
    object (the compiler goes by it too). apart: any two by different pointers may (APART in the C says so)"""
    if not (x[0] or y[0]): return False
    if x[4] != y[4]: return False                       # (a register the compiler put away: nothing else points there)
    if x[1] is None or y[1] is None: return True
    if x[1] != y[1]: return not ("sp" not in (x[1], y[1]) and (apart or {x[3], y[3]} == {2, 4}))
    return x[2] < y[2] + y[3] and y[2] < x[2] + x[3]


class Stretch:
    def __init__(self, ops, out, pool, move=None):
        """out: the registers used after it. pool: the ones it may use. move (a loop): {register: where it is inside}"""
        self.ops, self.out, self.pool = ops, out, pool
        self.move = move = move or {r: r for r in ALL}
        n = len(ops)
        self.need = [{} for _ in ops]                   # {earlier op: slots to wait; 0: can go together, this one first}
        self.web = []                                   # the values, each in one register: [register it must have or None]
        self.read, self.write, cur = [], [], {}
        self.users, self.low = [], set()
        self.start, self.was = {}, {}                   # (was: the compiler's register)
        writer, readers = {}, {}
        def web(fix):
            self.web.append(fix); self.users.append(set())
            return len(self.web) - 1
        def after(i, j, w): self.need[i][j] = max(self.need[i].get(j, 0), w)
        for r in sorted(ALL):
            cur[r] = web(move[r])
            self.start[move[r]] = cur[r]
        self.acc = addresses(ops)
        self.apart = any(o.apart for o in ops)
        for i, o in enumerate(ops):
            rd = {r: cur[r] for r in o.uses}
            for r, w in rd.items():
                if w in writer and writer[w] != i: after(i, writer[w], ops[writer[w]].wait)
                self.users[w].add(i)
                if o.fixed: self.pin(w, r)
            wr = {}
            for r in o.defs:
                if r in o.tied:
                    w = cur[r]
                    for j in readers.get(w, ()): after(i, j, 0)
                else:
                    w = web(None)
                    self.was[w] = r
                    cur[r] = w
                    self.users[w].add(i)
                    if o.fixed: self.pin(w, r)
                wr[r] = w
            for r, w in rd.items(): readers.setdefault(w, []).append(i)
            for r, w in wr.items(): writer[w] = i; readers[w] = []
            self.read.append(rd); self.write.append(wr)
            for j in range(i):
                if any(clash(x, y, self.apart) for x in self.acc[i] for y in self.acc[j]): after(i, j, 1)
            if o.end:
                for j in range(i): after(i, j, 1)
            if o.b:
                t = o.lines[0]
                self.low |= set(rd.values()) | set(wr.values())
        self.last = {}
        for r in out:
            self.pin(cur[r], move[r]); self.last[cur[r]] = r
        self.to = {r: [w for w, x in enumerate(self.web) if x == r and w not in self.start.values()] for r in ALL}
        self.after = [[] for _ in ops]
        for i, d in enumerate(self.need):
            for j in d: self.after[j].append(i)
        self.depth = [0] * n
        for i in reversed(range(n)):
            self.depth[i] = max([self.depth[k] + self.need[k][i] for k in self.after[i]] or [0]) + 1

    def pin(self, w, r):
        if self.web[w] not in (None, r): raise ValueError("pinned twice")
        self.web[w] = r

    def cost(self, slots):
        c = 0
        for s in slots:
            k = [self.ops[i].kind for i in s]
            c += (COST[k[0] + "m"] if len(s) == 2 else COST[k[0]])
        return c

    def once(self, rnd, rank, ahead, keep, soon):
        """one order, the lowest rank first, no op more than ahead before its turn. keep: how often a value goes for the
        register the compiler gave it. soon: a value may be used without waiting for it, if that fills a pair"""
        ops, n, web = self.ops, len(self.ops), self.web
        order = sorted(range(n), key=lambda i: rank[i])
        left_users = [set(u) for u in self.users]
        reg = {}                                        # web: register
        owner = {}                                      # register: web
        live_in = {r: w for r, w in self.start.items() if self.users[w] or w in self.last}
        for r, w in live_in.items(): reg[w] = r; owner[r] = w
        reserved = {r for r in ALL if r not in self.pool}
        at, slots, left, t, stall, late = {}, [], set(range(n)), 0, 0, 0
        maps = {}
        def place(i, dying):
            """registers for what op i writes: {web: register}, or None. dying: ops of this slot"""
            new = {w for w in self.write[i].values() if w not in reg}
            got, used = {}, set()
            for w in sorted(new, key=lambda w: web[w] is None):
                def ok(r):
                    if r in used or r in reserved and web[w] != r: return False
                    o = owner.get(r)
                    return o is None or not (left_users[o] - dying) and o not in self.last
                if web[w] is not None:
                    if not ok(web[w]): return None
                    p = web[w]
                else:
                    want = [r for r in ALL if ok(r)]
                    if not want: return None
                    lo = w in self.low
                    if self.was[w] in want and rnd.random() < keep: p = self.was[w]
                    else: p = min(want, key=lambda r: ((r < 8) != lo, any(x not in reg for x in self.to[r]), rnd.random()))
                got[w] = p; used.add(p)
            return got
        def take(i, got):
            for w, r in got.items(): reg[w] = r; owner[r] = w
            maps[i] = ({r: reg[w] for r, w in self.read[i].items()}, {r: reg[w] for r, w in self.write[i].items()})
            at[i] = t; left.discard(i)
        while left:
            first = min(left)
            pick = None
            for strict in (False,) if soon else (True, False):
                ready, half = [], []
                for i in order:
                    if i not in left or i >= first + ahead: continue
                    wait = [j for j in self.need[i] if j not in at]
                    if any(at[j] + (w if strict else min(w, 1)) > t for j, w in self.need[i].items() if j in at): continue
                    if not wait: ready.append(i)
                    elif len(wait) == 1 and self.need[i][wait[0]] == 0 and ops[i].a: half.append((i, wait[0]))
                best = None
                rset = set(ready)
                # first the pairs, by rank; then alone
                As = [(i, None) for i in ready if ops[i].a] + [(i, j) for i, j in half if j in rset]
                As.sort(key=lambda x: rank[x[0]])
                Bs = [i for i in ready if ops[i].b]
                for i, must in As:
                    for j in ([must] if must is not None else Bs):
                        if must is not None and not ops[j].b: continue
                        ga = place(i, {i, j} if must is not None else {i})
                        if ga is None: continue
                        # what j reads must still be there: the pair reads before it writes
                        rb = {r: reg[w] for r, w in self.read[j].items()}
                        if any(x > 7 for x in rb.values()): continue
                        if set(self.read[j].values()) & set(ga): continue
                        save_o = {r: owner.get(r) for r in ga.values()}
                        for w, r in ga.items(): reg[w] = r; owner[r] = w
                        gb = place(j, {i, j})
                        for w in ga: del reg[w]
                        for r, o in save_o.items():
                            if o is None: owner.pop(r, None)
                            else: owner[r] = o
                        if gb is None or any(x > 7 for x in gb.values()) or set(gb.values()) & set(ga.values()): continue
                        wa = {ga.get(w, reg.get(w)) for w in self.write[i].values()}
                        wb = {gb.get(w, reg.get(w)) for w in self.write[j].values()}
                        if wa & wb: continue
                        best = (i, j, ga, gb, rb); break
                    if best: break
                if best and rank[best[0]] - rank[ready[0]] > ahead and rank[best[1]] - rank[ready[0]] > ahead: best = None
                if best: pick = best; break
                for i in ready:
                    g = place(i, {i})
                    if g is not None: pick = (i, None, g, None, None); break
                if pick: break
            if not pick: return None
            i, j, ga, gb, rb = pick
            late += sum(at[k] + w > t for x in (i, j) if x is not None for k, w in self.need[x].items() if k in at)
            if j is None: take(i, ga); slots.append((i,)); gone = {i}
            else:
                ra = {r: reg[w] for r, w in self.read[i].items()}
                take(i, ga)
                for w, r in gb.items(): reg[w] = r; owner[r] = w
                maps[j] = (rb, {r: reg[w] for r, w in self.write[j].items()})
                at[j] = t; left.discard(j)
                slots.append((i, j)); gone = {i, j}
            for k in gone:
                for w in set(self.read[k].values()) | set(self.write[k].values()):
                    left_users[w].discard(k)
            for r, w in list(owner.items()):
                if not left_users[w] and w not in self.last: del owner[r]
            t += 1
        return self.cost(slots) + 0.2 * late, slots, maps

    def search(self, rnd, tries, best=None):
        """orders at random, then small changes to the best one. best: (cost, slots, registers, self, how it was found)"""
        n = len(self.ops)
        mine = None
        for k in range(tries):
            if k < tries // 4 or mine is None:
                noise, b, a = rnd.choice((0, 1, 2, 4, 8, 14)), rnd.choice((0, 0, 3, 8)), rnd.choice((0, 0, 3, 8))
                deep = max(self.depth)
                rank = [i + rnd.uniform(-noise, noise) + (b if o.b else a * (1 - self.depth[i] / deep) if o.a else 0) for i, o in enumerate(self.ops)]
                how = [rank, rnd.choice((6, 10, 16, 24, 40)), rnd.choice((0, 0, 0.5, 0.8, 1)), rnd.random() < 0.6]
                if k < 3: how = [list(range(n)), (6, 16, 40)[k], 1, True]           # (as it came, first)
            else:
                how = [list(mine[4][0])] + mine[4][1:]
                for _ in range(rnd.choice((1, 1, 2, 4))): how[0][rnd.randrange(n)] += rnd.gauss(0, 6)
                if rnd.random() < 0.1: how[1] = rnd.choice((6, 10, 16, 24, 40))
                if rnd.random() < 0.1: how[2] = rnd.choice((0, 0.5, 1))
            r = self.once(rnd, *how)
            if r and (mine is None or r[0] <= mine[0]): mine = (*r, self, how)
        return mine if best is None or mine and mine[0] < best[0] - 1e-9 else best

    def lines(self, slots, maps):
        out = []
        for s in slots:
            texts = [text(self.ops[i], *maps[i]) for i in s]
            if len(s) == 2: out += [texts[0][0] + "  #", texts[1][0]]
            else: out += texts[0]
        return out

    def check(self, slots, maps):
        """apart from once(): the new order reads and leaves the same values"""
        assert sorted(i for s in slots for i in s) == list(range(len(self.ops)))
        def run(slots, maps, regs):
            regs, seen = dict(regs), {}
            for s in slots:
                put = {}
                for i in s:
                    rd, wr = maps[i]
                    seen[i] = {r: regs.get(rd[r]) for r in self.ops[i].uses}
                    for r in self.ops[i].tied: assert rd[r] == wr[r]
                    for r in self.ops[i].defs:
                        assert wr[r] not in put, "two writes"
                        put[wr[r]] = (i, r)
                regs.update(put)
            return regs, seen
        same = {i: ({r: r for r in o.uses}, {r: r for r in o.defs}) for i, o in enumerate(self.ops)}
        regs = {r: ("in", r) for r in ALL}
        r0, s0 = run([(i,) for i in range(len(self.ops))], same, regs)
        r1, s1 = run(slots, maps, {self.move[r]: v for r, v in regs.items()})
        assert s0 == s1, "another value read"
        for r in self.out: assert r0[r] == r1[self.move[r]], "another value left"
        for r in ALL - set(self.pool): assert r1[r] == r0[r], "a register that is not ours"
        when = {i: k for k, s in enumerate(slots) for i in s}
        for i in range(len(self.ops)):
            for j in range(i):
                if any(clash(x, y, self.apart) for x in self.acc[i] for y in self.acc[j]): assert when[j] < when[i], "memory order"
        for s in slots:
            if len(s) == 2:
                assert self.ops[s[0]].a and self.ops[s[1]].b and max([*maps[s[1]][0].values(), *maps[s[1]][1].values()] or [0]) < 8
        assert not any(o.end for o in self.ops[:-1])
        if self.ops[-1].end: assert when[len(self.ops) - 1] == len(slots) - 1 and len(slots[-1]) == 1


def old_cost(raws, ops):
    """what the compiler's own order costs"""
    c, k = 0, 0
    while k < len(ops):
        if raws[k] and k + 1 < len(ops) and not raws[k + 1]: c += COST[ops[k].kind + "m"]; k += 2
        else: c += COST[ops[k].kind]; k += 1
    return c


def places(ops, inside, pool, rnd):
    """where to keep a loop's registers: the ones loads and stores name among r0..r7, others out of there"""
    worth = {r: 0 for r in inside}
    for o in ops:
        if o.b:
            for r in regs(o.lines[0]):
                if r in worth: worth[r] += 1
    pinned = {r for o in ops if o.fixed or o.bar for r in o.uses | o.defs}
    mine = [r for r in inside if r in pool and r not in pinned]
    free = [r for r in pool if r not in pinned]
    mine.sort(key=lambda r: -worth[r] - rnd.uniform(0, 2))
    low, high = [r for r in free if r < 8], [r for r in free if r >= 8]
    many = max(rnd.randint(0, 5), len(mine) - len(high))
    if many > len(low): return None
    move = dict(zip(mine, low[:many] + high))
    rest = [r for r in sorted(ALL) if r not in move.values()]           # (the others, anywhere)
    for r in sorted(ALL):
        if r not in move and r in rest: move[r] = r; rest.remove(r)
    for r in sorted(ALL):
        if r not in move: move[r] = rest.pop()
    return move


def moves(move):
    """the copies that take each register r to move[r], all at once"""
    left, out = {b: a for a, b in move.items() if a != b}, []           # to: from
    while left:
        done = [b for b in left if b not in left.values()]
        if done:
            b = done[0]
            out.append("r%d = r%d" % (b, left.pop(b)))
        else:                                           # a ring: change two over
            b, a = next(iter(left.items()))
            out += ["r%d ^= r%d" % (a, b), "r%d ^= r%d" % (b, a), "r%d ^= r%d" % (a, b)]
            del left[b]                                 # b has its own; what was in b is in a now
            for k, v in left.items():
                if v == b: left[k] = a
            left = {k: v for k, v in left.items() if k != v}
    return out


def loop(items, inside, after, pool, tries, seed):
    """a stretch that jumps back to its own start: its registers can change places on the way in and out"""
    ops = [it[1] for it in items]
    before = old_cost([it[2] for it in items], ops)
    rnd, found = random.Random(seed), []
    for k in range(tries // 60):                        # the places first, a few orders each; then the best places
        move = places(ops, inside, pool, rnd) if k % 8 else {r: r for r in ALL}
        if move is None: continue
        try: s = Stretch(ops, inside | after, pool, move)
        except ValueError: continue
        if r := s.search(rnd, 30): found.append(r)
    best = None
    for r in sorted(found, key=lambda r: r[0])[:5]:
        best = r if best is None else best
        best = r[3].search(rnd, tries // 10, best)
    if best is None or best[0] >= before - 0.5: return before, before, None
    c, slots, maps, s, _ = best
    s.check(slots, maps)
    go = {r: s.move[r] for r in inside}
    back = {s.move[r]: r for r in after}
    return before, c, (moves(go), s.lines(slots, maps), moves(back))


def stretch(items, out, pool, tries, seed):
    ops = [it[1] for it in items]
    before = old_cost([it[2] for it in items], ops)
    try: s = Stretch(ops, out, pool)
    except ValueError: return None
    best = s.search(random.Random(seed), tries if len(ops) < 150 else tries // 4)
    if best is None or best[0] >= before - 0.5: return before, before, None
    s.check(best[1], best[2])
    return before, best[0], s.lines(best[1], best[2])


def work(job):
    kind, args = job
    return (loop if kind else stretch)(*args)


def function(lines, tries, say, run):
    Op.slots = {int(n) for l in lines if "Folded" in l for n in re.findall(r"\[sp\+(\d+)\]", l)}
    Op.slots |= {0} if any("Folded" in l and "[sp]" in l for l in lines) else set()
    items = parse(lines)
    mine = set().union(*(it[1].defs for it in items if it[0] == "op")) if items else set()
    blocks, jobs, where = live(items), [], []
    for b in blocks:
        ends, n = [], len(b["ops"])                     # (first, last, live after), cut at what stays in its place
        l, hi, la = set(b["out"]), n, set(b["out"])
        for k in reversed(range(n)):
            o = b["ops"][k]
            if o.bar:
                if hi > k + 1: ends.append((k + 1, hi, la))
                hi = k
            l = l - (o.defs - o.tied if not (o.bar and len(o.lines) > 1) else set()) | o.uses
            if o.bar: la = set(l)
        if hi: ends.append((0, hi, la))
        often = 1 if b["again"] else 8                  # (outside the loops, a quick look)
        for lo, hi, la in ends:
            if hi - lo < 3: continue
            part = [items[i] for i in b["at"][lo:hi]]
            name = b["names"][0] if len(b["names"]) == 1 and lo == 0 and hi == n else None
            if name and re.match(r"iff? \(.*\) goto %s$" % re.escape(name), b["ops"][-1].lines[0]):
                after = set().union(*(blocks[k]["in"] for k in b["next"] if blocks[k] is not b))
                jobs.append((1, (part, set(b["in"]), after, mine, 10 * tries, 1)))
            else:
                name = None
                jobs.append((0, (part, la, mine, tries // often, 1)))
            where.append((b["at"][lo], b["at"][hi - 1], name))
    new = {}
    for (first, last, name), (before, now, code) in zip(where, run(work, jobs)):
        if not code: continue
        say("%-12s %6.1f -> %6.1f%s" % (name or "", before, now, "  loop, %d + %d copies" % (len(code[0]), len(code[2])) if name else ""))
        if name:                                        # the way in, the loop under another name, the way out
            code = code[0] + [name + "_in:"] + [l.replace("goto " + name, "goto " + name + "_in") for l in code[1]] + code[2]
        for i in range(first, last + 1):
            if items[i][0] == "op": new[i] = []
        new[first] = [l if l.endswith(":") else "\t" + l for l in code]
    out = []
    for i, it in enumerate(items):
        if it[0] == "raw": out.append(it[1])
        elif it[0] == "label": out.append(it[2])
        else: out += new[i] if i in new else it[2]
    return out


def too_long(lines, cc):
    """the instructions that the assembler does not take as the first of two (48 bits long, most of them)"""
    ask = sorted({re.sub(r"\s+", " ", l.split(";")[0]).strip(" #") for l in lines if l.startswith("\t")})
    ask = [t for t in ask if SET.match(t) and "[" not in t and not t.startswith("sp")]
    low = lambda t: "r6" if "r7" in t.split("=")[0] else "r7"
    src = "".join("%s  #\n%s = [sp+0]\n" % (t, low(t)) for t in ask)
    r = subprocess.run(cc + ["-x", "assembler", "-c", "-", "-o", "/dev/null"], input=src, capture_output=True, text=True)
    return {ask[(int(n) - 1) // 2] for n in re.findall(r"<stdin>:(\d+):\d+: error", r.stderr)}


def main(src, dst, cc, tries=300, say=lambda s: None):
    lines, out, i = open(src).read().split("\n"), [], 0
    Op.long = too_long(lines, cc)
    pool = multiprocessing.Pool()                       # (the same result with any number of them)
    run = lambda f, jobs: pool.imap(f, jobs)
    while i < len(lines):
        if g := re.match(r"\s*\.type\s+(\w+),@function", lines[i]):
            j = next(k for k in range(i, len(lines)) if lines[k].startswith(".Lfunc_end"))
            b = next(k for k in range(i, j) if lines[k].startswith(g[1] + ":"))
            say(g[1])
            out += lines[i:b] + function(lines[b:j], tries, say, run)
            i = j
        else:
            out.append(lines[i]); i += 1
    open(dst, "w").write("\n".join(out))


if __name__ == "__main__":
    a = [x for x in sys.argv[1:] if x != "-v"]
    main(a[0], a[1], a[2:], say=print if "-v" in sys.argv else lambda s: None)

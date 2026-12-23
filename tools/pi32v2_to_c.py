# SPDX-License-Identifier: MPL-2.0
# Copyright (C) 2026 tankg-fw contributors
"""The pi32v2 assembler that clang (or pi32v2_post.py) writes, as C that runs on a computer:
pi32v2_to_c.py in.s=prefix [other.s=prefix2] > asm.h
To test a function as it will run on the pedal, bit for bit, and to count what each line costs (`<prefix>_cost`, in cycles, by the
model of pi32v2_pack.py; `<prefix>_line` says where, `<prefix>_count` how often). Addresses are 32-bit: the caller maps its memory low (tests/post_test.c).
For each function f, void <prefix>_f(uint32_t *r): registers in and out, r[16] the stack pointer."""
import re
import sys

COST = {"m": 1.7, "a": 1.4, "f": 2.0, "am": 1.7, "fm": 2.6}
SIZE = {".long": 4, ".short": 2, ".byte": 1}


def kind(t): return "m" if "[" in t else "f" if re.search(r"\(f\)|itof|utof|ftoi|ftou", t) else "a"


class Unit:
    def __init__(self, src, prefix):
        self.p, self.data, self.at, self.names, self.sets = prefix, {}, 0, {}, {}
        self.funcs, self.fix = {}, []
        lines = open(src).read().split("\n")
        i, fn = 0, None
        types = set()
        while i < len(lines):
            l = lines[i].split(";")[0].rstrip()
            i += 1
            if g := re.match(r"\s*\.type\s+([\w.$]+),@function", l): types.add(g[1])
            elif g := re.match(r"([\w.$]+):", l):
                if g[1] in types and fn is None: fn = g[1]; self.funcs[fn] = []
                elif fn and g[1].startswith(".Lfunc_end"): fn = None
                elif fn: self.funcs[fn].append(g[1] + ":")
                else: self.names[g[1]] = self.at
            elif fn:
                if l.strip() and l.strip()[0] not in "#.": self.funcs[fn].append(re.sub(r"\s+", " ", l).strip())
            elif g := re.match(r"\s*\.p2align\s+(\d+)", l): self.at = (self.at + (1 << int(g[1])) - 1) >> int(g[1]) << int(g[1])
            elif g := re.match(r"\s*\.comm\s+([\w.$]+),(\d+),(\d+)", l):
                a = max(int(g[3]), 4)
                self.at = (self.at + a - 1) // a * a
                self.names[g[1]] = self.at; self.at += int(g[2])
            elif g := re.match(r"\s*\.set\s+([\w.$]+), ([\w.$]+)(?:\+(\d+))?", l): self.sets[g[1]] = (g[2], int(g[3] or 0))
            elif g := re.match(r"\s*\.zero\s+(\d+)", l): self.at += int(g[1])
            elif g := re.match(r"\s*(\.long|\.short|\.byte)\s+(\S+)", l):
                self.data[self.at] = (SIZE[g[1]], g[2]); self.at += SIZE[g[1]]
            elif g := re.match(r'\s*\.asciz\s+"(.*)"', l): self.at += len(g[1]) + 1
        self.at = (self.at + 15) & ~15
        for n, (b, o) in self.sets.items(): self.names[n] = self.names[b] + o

    def value(self, s):
        s = s.strip()
        if g := re.fullmatch(r"r(\d+)", s): return "r[%s]" % g[1]
        if s == "sp": return "r[16]"
        if re.fullmatch(r"-?(0x[0-9A-Fa-f]+|\d+)", s): return "(uint32_t)%dLL" % int(s, 0)
        g = re.fullmatch(r"\(?([\w.$]+)(?: ?\+ ?(\d+)\))?", s)
        return "(uint32_t)(uintptr_t)(%s_mem + %d)" % (self.p, self.names[g[1]] + int(g[2] or 0))

    def address(self, s):
        """[...]: (the address, what else it does)"""
        v = self.value
        if g := re.fullmatch(r"(r\d+|sp)", s): return v(s), ""
        if g := re.fullmatch(r"(r\d+|sp)\+(-?\w+)", s): return "%s + %s" % (v(g[1]), v(g[2])), ""
        if g := re.fullmatch(r"(r\d+)\+(r\d+)<<(\d+)", s): return "%s + (%s << %s)" % (v(g[1]), v(g[2]), g[3]), ""
        if g := re.fullmatch(r"(r\d+)\+\+=(-?\w+)", s): return v(g[1]), "w[%s] = %s + %s;" % (g[1][1:], v(g[1]), v(g[2]))
        if g := re.fullmatch(r"\+\+(r\d+)=(-?\w+)", s):
            a = "%s + %s" % (v(g[1]), v(g[2]))
            return a, "w[%s] = %s;" % (g[1][1:], a)
        raise SystemExit("address: " + s)

    def cond(self, s):
        fl = s.startswith("iff ")
        si = s.startswith("ifs ")
        c = s[s.index("(") + 1:s.rindex(")")]
        g = re.fullmatch(r"(--)?(r\d+|\(r\d+ & \w+\)) (u?)(==|!=|<=|>=|<|>) (.+)", c)
        if not g: raise SystemExit("condition: " + s)
        a, b = g[2], self.value(g[5])
        if a[0] == "(":
            x, y = a[1:-1].split(" & "); a = "(%s & %s)" % (self.value(x), self.value(y))
        else: a = self.value(a)
        if g[1]: a = "(--%s)" % a
        if fl:
            inv = {"==": "!=", "!=": "==", "<": ">=", ">": "<=", "<=": ">", ">=": "<"}[g[4]]
            if g[3] and g[4] != "!=": return "!(FL(%s) %s FL(%s))" % (a, inv, b)         # (unordered, or so)
            return "FL(%s) %s FL(%s)" % (a, g[4], b)
        cast = "(int32_t)" if si else ""
        assert not g[3], s
        return "%s%s %s %s%s" % (cast, a, g[4], cast, b)

    def one(self, t):
        """a statement: reads r, writes w (or, w being r, at once)"""
        v = self.value
        W = lambda x: "w[%s]" % x[1:]
        if g := re.fullmatch(r"(r\d+) = ([hb]?)\[(.+)\](?: \((\w)\))?", t):
            a, more = self.address(g[3])
            c = {"": "uint32_t", "h": "int16_t" if g[4] == "s" else "uint16_t", "b": "int8_t" if g[4] == "s" else "uint8_t"}[g[2]]
            return "{ const uint32_t a = %s; %s %s = (uint32_t)*(%s *)P(a); }" % (a, more, W(g[1]), c)
        if g := re.fullmatch(r"([hb]?)\[(.+)\] = (r\d+)", t):
            a, more = self.address(g[2])
            c = {"": "uint32_t", "h": "uint16_t", "b": "uint8_t"}[g[1]]
            return "STORE(%s, %s, %s); %s" % (c, a, v(g[3]), more)
        if g := re.fullmatch(r"(r\d+)_(r\d+) = d\[(.+)\]", t):
            a, more = self.address(g[3])
            return "{ const uint32_t a = %s; %s %s = *(uint32_t *)P(a); %s = *(uint32_t *)P(a + 4); }" % (a, more, W(g[2]), W(g[1]))
        if g := re.fullmatch(r"d\[(.+)\] = (r\d+)_(r\d+)", t):
            a, more = self.address(g[1])
            return "STORE(uint32_t, %s, %s); STORE(uint32_t, %s + 4, %s); %s" % (a, v(g[3]), a, v(g[2]), more)
        if g := re.fullmatch(r"\{(.+)\} = \[(-?)(r\d+)(\+?)\]", t):       # (the lowest register at the lowest address)
            rs = sorted(re.findall(r"r\d+", g[1]), key=lambda x: int(x[1:]))
            assert bool(g[2]) != bool(g[4])
            return "{ const uint32_t a = %s - %d; %s }" % (v(g[3]), 4 * len(rs) if g[2] else 0, " ".join("%s = *(uint32_t *)P(a + %d);" % (W(x), 4 * k) for k, x in enumerate(rs)))
        if g := re.fullmatch(r"\[(r\d+)\+\] = \{(.+)\}", t):
            rs = sorted(re.findall(r"r\d+", g[2]), key=lambda x: int(x[1:]))
            return " ".join("STORE(uint32_t, %s + %d, %s);" % (v(g[1]), 4 * k, v(x)) for k, x in enumerate(rs))
        if g := re.fullmatch(r"(r\d+)_(r\d+) = (r\d+)_(r\d+)", t): return "{ const uint32_t h = %s, l = %s; %s = h; %s = l; }" % (v(g[3]), v(g[4]), W(g[1]), W(g[2]))
        if g := re.fullmatch(r"(r\d+)_(r\d+) = (\d+)", t): return "%s = 0; %s = %s;" % (W(g[1]), W(g[2]), v(g[3]))
        if g := re.fullmatch(r"(r\d+) = (r\d+) ([-+*/]) (r\d+) \(f\)", t): return "%s = BI(FL(%s) %s FL(%s));" % (W(g[1]), v(g[2]), g[3], v(g[4]))
        if g := re.fullmatch(r"(r\d+) = (itof|utof|ftoi|ftou)\((r\d+)\)(?: \(trunc\))?", t):
            x = v(g[3])
            return W(g[1]) + " = " + {"itof": "BI((float)(int32_t)%s)", "utof": "BI((float)%s)", "ftoi": "(uint32_t)(int32_t)FL(%s)", "ftou": "(uint32_t)FL(%s)"}[g[2]] % x + ";"
        if g := re.fullmatch(r"(r\d+) = sat16\((r\d+)\) ?\(s\)", t): return "%s = sat(%s);" % (W(g[1]), v(g[2]))
        if g := re.fullmatch(r"(r\d+) = (u|s)(min|max)\((r\d+), (r\d+)\)", t):
            c, o = ("(int32_t)" if g[2] == "s" else ""), "<" if g[3] == "min" else ">"
            return "%s = %s%s %s %s%s ? %s : %s;" % (W(g[1]), c, v(g[4]), o, c, v(g[5]), v(g[4]), v(g[5]))
        if g := re.fullmatch(r"(r\d+) = (r\d+)\.b0 \(u\)", t): return "%s = %s & 255;" % (W(g[1]), v(g[2]))
        if g := re.fullmatch(r"(r\d+) = uextra\((r\d+), p:(\d+), l:(\d+)\)", t): return "%s = %s >> %s & ((1u << %s) - 1);" % (W(g[1]), v(g[2]), g[3], g[4])
        if g := re.fullmatch(r"(r\d+) = ~(r\d+)", t): return "%s = ~%s;" % (W(g[1]), v(g[2]))
        if g := re.fullmatch(r"(r\d+) = (r\d+|sp|-?(?:0x)?[0-9A-Fa-f]+) (>>>|>>|<<|[-+&|^*]) (\S+)", t):
            if g[3] == ">>>": return "%s = (uint32_t)((int32_t)%s >> %s);" % (W(g[1]), v(g[2]), v(g[4]))
            return "%s = %s %s %s;" % (W(g[1]), v(g[2]), g[3], v(g[4]))
        if g := re.fullmatch(r"(r\d+|sp) (>>>|>>|<<|[-+&|^*])= (\S+)", t):
            if g[1] == "sp": return "w[16] = r[16] + %s;" % v(g[3])
            return self.one("%s = %s %s %s" % (g[1], g[1], g[2], g[3]))
        if g := re.fullmatch(r"(r\d+) = ([\w.$-]+|\([\w.$]+ \+ \d+\))", t): return "%s = %s;" % (W(g[1]), v(g[2]))
        raise SystemExit("not known: " + t)

    def function(self, name):
        code, out, k = self.funcs[name], [], 0
        lab = lambda s: "L" + re.sub(r"\W", "_", s)
        self.where = getattr(self, "where", [])
        def cost(c, t): out.append("%s_count[%d]++;" % (self.p, len(self.where))); self.where.append((name, t, c))
        while k < len(code):
            t = code[k]; k += 1
            if t.endswith(":"): out.append(lab(t[:-1]) + ":;"); continue
            if t.endswith("#"):
                a, b = t.rstrip("# "), code[k]; k += 1
                cost(COST[kind(a) + "m"], a + " # " + b)
                out.append("{ uint32_t w[17]; memcpy(w, r, 68); %s %s memcpy(r, w, 68); }" % (self.one(a), self.one(b)))
            elif g := re.fullmatch(r"\[--sp\] = \{rets, r(\d+)-r4\}", t):
                cost(4, t); n = int(g[1]) - 3
                out.append("r[16] -= %d; memcpy(P(r[16]), r + 4, %d);" % (4 * n + 4, 4 * n))
            elif g := re.fullmatch(r"\{pc, r(\d+)-r4\} = \[sp\+\+\]", t):
                cost(6, t); n = int(g[1]) - 3
                out.append("memcpy(r + 4, P(r[16]), %d); r[16] += %d; return;" % (4 * n, 4 * n + 4))
            elif t == "rts": cost(4, t); out.append("return;")
            elif g := re.fullmatch(r"call (\w+)", t): cost(4, t); out.append("%s_%s(r);" % (self.p if g[1] in self.funcs else "host", g[1]))
            elif g := re.fullmatch(r"goto (\S+)", t): cost(3, t); out.append("goto %s;" % lab(g[1]))
            elif g := re.fullmatch(r"(ifs?f? \(.*\)) goto (\S+)", t): cost(2, t); out.append("if (%s) goto %s;" % (self.cond(g[1]), lab(g[2])))
            elif g := re.fullmatch(r"(ifs?f? \(.*\)) \{", t): cost(1.4, t); out.append("if (%s) {" % self.cond(g[1]))
            elif t in ("}", "} else {"): out.append(t)
            else:
                cost(COST[kind(t)], t)
                out.append("{ uint32_t *w = r; %s }" % self.one(t))
        return "static void %s_%s(uint32_t *r)\n{\n    %s\n}\n" % (self.p, name, "\n    ".join(out))

    def text(self):
        p, code = self.p, [self.function(f) for f in self.funcs]
        out = ["static uint8_t *%s_mem;\nstatic double %s_count[%d];" % (p, p, len(self.where))] + ["static void %s_%s(uint32_t *r);" % (p, f) for f in self.funcs]
        out += code
        out.append("static void %s_init(uint8_t *mem)\n{\n    %s_mem = mem;" % (p, p))
        words = []
        for a, (n, val) in sorted(self.data.items()):
            try: words.append("{%d,%d,%dLL}" % (a, n, int(val, 0)))
            except ValueError: pass                     # (the address of a function or a name: the caller has its own)
        out.append("    static const struct { uint32_t at, n; int64_t v; } d[] = {%s};" % ", ".join(words or ["{0,0,0}"]))
        out.append("    for (unsigned i = 0; i < sizeof d / sizeof d[0]; i++) memcpy(mem + d[i].at, &d[i].v, d[i].n);\n}")
        out.append("enum { %s_SIZE = %d, %s_LINES = %d };" % (p, self.at, p, len(self.where)))
        out += ["#define %s_AT_%s %d" % (p, re.sub(r"\W", "_", n).upper(), a) for n, a in self.names.items()]
        out.append("static const char *const %s_line[] = {%s};" % (p, ", ".join('"%s: %s"' % (f, t) for f, t, c in self.where)))
        out.append("static const float %s_cost[] = {%s};" % (p, ", ".join("%.1f" % c for f, t, c in self.where)))
        return "\n".join(out) + "\n"


HEAD = """/* written by tools/pi32v2_to_c.py */
#include <stdint.h>
#include <string.h>
static inline float FL(uint32_t x) { float f; memcpy(&f, &x, 4); return f; }
static inline uint32_t BI(float f) { uint32_t x; memcpy(&x, &f, 4); return x; }
static inline uint32_t sat(uint32_t v) { int32_t x = (int32_t)v; return (uint32_t)(x > 32767 ? 32767 : x < -32768 ? -32768 : x); }
#define P(a) ((void *)(uintptr_t)(uint32_t)(a))
#define STORE(type, a, v) (*(type *)P(a) = (type)(v))
/* what the blocks call outside their file */
void hb_taps(const float *p, float *y, uint32_t step, uint32_t n);
static void host_hb_taps(uint32_t *r) { hb_taps(P(r[0]), P(r[1]), r[2], r[3]); }
static void host_memcpy(uint32_t *r) { memcpy(P(r[0]), P(r[1]), r[2]); }
static void host_memset(uint32_t *r) { memset(P(r[0]), (int)r[1], r[2]); }
"""
if __name__ == "__main__":
    print(HEAD)
    for a in sys.argv[1:]:
        src, p = a.split("=")
        print(Unit(src, p).text())

#!/usr/bin/env python3
# SPDX-License-Identifier: MPL-2.0
# Copyright (C) 2026 tankg-fw contributors
"""The deepest each stack of a built firmware can go, from its disassembly: every function's pushes and frame, added up
along the deepest chain of calls.

  JIELI_TOOLCHAIN=~/.jieli/toolchain tools/stack_use.py build/tankg_fx/tankg_fx.elf

The main loop's stack takes _start's; the interrupts' takes the sum of the ones that can nest (audio, one of the radio's,
the tick). A chain through a recursive function counts it once, and calls through a pointer are not followed: both are
listed. Run it after giving the main loop big local arrays: runtime/app.ld gives it 3.75 KiB. The status line's
main_stack_free and isr_stack_free are the measured ones."""
import bisect
import os
import re
import subprocess
import sys

ROOTS = ("_start", "isr_alnk0", "isr_ble_event", "isr_ble_rx", "isr_timer5")


def pushed(regs):
    """bytes a push of "rets, r15-r4" takes"""
    n = 0
    for reg in regs.split(","):
        span = re.fullmatch(r"\s*r(\d+)-r(\d+)\s*", reg)
        n += abs(int(span[1]) - int(span[2])) + 1 if span else 1
    return 4 * n


def read(text):
    """{function: (its own bytes, the functions it calls, its calls through a pointer)}"""
    found, name = {}, None
    for line in text.splitlines():
        label = re.fullmatch(r"([\w.$]+):", line)
        if label:
            if not label[1].startswith("."):    # (a jump table inside a function is not a function)
                name = label[1]
                found[name] = {"at": None, "own": 0, "to": set(), "pointer": 0}
            continue
        if name is None or "\t" not in line:
            continue
        f, code = found[name], line.split("\t")[-1].strip()
        if f["at"] is None:
            f["at"] = int(line.split(":")[0], 16)
        push = re.search(r"\[--sp\] = (?:\{([^}]*)\}|\w+)", code)
        if push:
            f["own"] += pushed(push[1] or "rets")
        frame = re.search(r"\bsp \+= -(\d+)", code)
        if frame:
            f["own"] += int(frame[1])
        if re.search(r"\b(call|goto)\b", code):
            to = re.search(r": ([0-9a-f]+) >", code)
            if to:
                f["to"].add(int(to[1], 16))
            elif re.search(r"\bcall r\d", code):
                f["pointer"] += 1
    starts = sorted((f["at"], n) for n, f in found.items() if f["at"] is not None)
    at = [s[0] for s in starts]
    return {n: (f["own"], {starts[max(bisect.bisect_right(at, a) - 1, 0)][1] for a in f["to"]} - {n}, f["pointer"])
            for n, f in found.items()}


def deepest(funcs, root):
    recursive = set()

    def walk(name, above):
        best = (0, ())
        for to in sorted(funcs[name][1]):
            if to in above:
                recursive.add(to)
                continue
            if to not in done or to in recursive:
                done[to] = walk(to, above | {to})
            best = max(best, done[to], key=lambda x: x[0])
        return funcs[name][0] + best[0], ((name, funcs[name][0]),) + best[1]

    done = {}
    total, path = walk(root, {root})
    pointers = sorted(n for n in done if funcs[n][2])
    return total, path, sorted(recursive), pointers


def main():
    if len(sys.argv) != 2 or "JIELI_TOOLCHAIN" not in os.environ:
        sys.exit(__doc__)
    objdump = os.path.join(os.path.expanduser(os.environ["JIELI_TOOLCHAIN"]), "pi32v2/bin/objdump")
    funcs = read(subprocess.run([objdump, "-d", sys.argv[1]], capture_output=True, text=True, check=True).stdout)
    for root in ROOTS:
        if root not in funcs:
            continue
        total, path, recursive, pointers = deepest(funcs, root)
        print(f"{root}: {total} bytes: " + " > ".join(f"{n} {b}" for n, b in path))
        if recursive:
            print("    recursive, counted once: " + ", ".join(recursive))
        if pointers:
            print("    with calls through a pointer: " + ", ".join(pointers))


if __name__ == "__main__":
    main()

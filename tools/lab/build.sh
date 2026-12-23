#!/bin/sh
# SPDX-License-Identifier: MPL-2.0
# Copyright (C) 2026 tankg-fw contributors
# A tankg_fx that also times its inner loops against the ones of an older commit, and single instructions (fx_lab.c):
#   JIELI_TOOLCHAIN=~/.jieli/toolchain tools/lab/build.sh OUT.bin [OLD_COMMIT]
# On the console (/dev/ttyACM0): "L0" + Enter the first test, "L" + Enter each next one, until "LAB END". A line a test:
# a the old loop's time and b the new one's (24 MHz ticks, 15 cycles each), bad the words that differ.
set -e
ROOT="$(cd "$(dirname "$0")/../.." && pwd)"
OUT="$(realpath -m "${1:?usage: tools/lab/build.sh OUT.bin [OLD_COMMIT]}")"
OLD="${2:-83e39bb}"
W="$(mktemp -d)"
trap 'rm -rf "$W"' EXIT
git -C "$ROOT" archive HEAD | tar -x -C "$W"
rm -rf "$W/bsp"; cp -r "$ROOT/bsp" "$W/bsp"
S="$W/examples/tankg_fx"
cp "$ROOT/tools/lab/fx_lab.c" "$S/"
git -C "$ROOT" show "$OLD:examples/tankg_fx/fx_nam_conv.h" | sed 's/nam_\(ring\|pairs6\|pairs15\|head\)/onam_\1/g; s/#pragma once//' > "$S/lab_old_nam.h"
git -C "$ROOT" show "$OLD:examples/tankg_fx/fx_resample_fir.h" | sed 's/rs_\(up\|down\)/ors_\1/g; s/#pragma once//' > "$S/lab_old_rs.h"
patch -s -d "$W" -p1 < "$ROOT/tools/lab/main.patch"
"$W/build.sh" tankg_fx | grep "bytes"
cp "$W/build/tankg_fx/tankg_fx.bin" "$OUT"

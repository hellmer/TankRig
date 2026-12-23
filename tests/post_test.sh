#!/bin/sh
# SPDX-License-Identifier: MPL-2.0
# The code that tools/pi32v2_post.py leaves, against the C it comes from (tests/post_test.c):
#   JIELI_TOOLCHAIN=~/.jieli/toolchain sh tests/post_test.sh [fx_reverb] [fx_m_fuzz] [fx_m_ts] [fx_m_sat]
set -e
cd "$(dirname "$0")/.."
CC="${JIELI_TOOLCHAIN:?}/pi32v2/bin/clang"
AS="-target pi32v2 -mcpu=r3 -mfprev1"
F=examples/tankg_fx
T="$(mktemp -d)"
trap 'rm -rf "$T"' EXIT
one() {
    mkdir "$T/$1"
    "$CC" $AS -mllvm -pi32v2-large-program=true -ffunction-sections -fno-builtin -Iruntime -Ibsp/chip -Iboards/tankg -I$F -O2 -S $F/$1.c -o "$T/$1/old.s"
    python3 tools/pi32v2_post.py "$T/$1/old.s" "$T/$1/new.s" "$CC" $AS
    [ -z "$KEEP" ] || cp "$T/$1/old.s" "$KEEP/$1.old.s"
    [ -z "$KEEP" ] || cp "$T/$1/new.s" "$KEEP/$1.new.s"
    python3 tools/pi32v2_to_c.py "$T/$1/old.s=old" "$T/$1/new.s=new" > "$T/$1/asm.h"
    case $1 in fx_reverb) W=1 ;; fx_m_fuzz) W=2 ;; fx_m_ts) W=3 ;; fx_m_sat) W=4 ;; esac
    cc -O1 -fno-strict-aliasing -w -DWHICH=$W -I"$T/$1" -I$F tests/post_test.c $F/fx_twice.c -lm -o "$T/$1/test"
    { echo "$1"; "$T/$1/test"; } > "$T/$1/out" 2>&1 || touch "$T/bad"
}
for f in ${@:-fx_reverb fx_m_fuzz fx_m_ts fx_m_sat}; do one $f & done
wait
cat "$T"/*/out
[ ! -e "$T/bad" ]

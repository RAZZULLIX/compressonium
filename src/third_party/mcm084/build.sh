#!/usr/bin/env bash
# Copyright (c) 2026 LABORATORI RAZZULLIX SRL <https://laboratorirazzullix.it>
# SPDX-License-Identifier: GPL-3.0-or-later
#
# This file is part of Compressonium. It is free software: you can redistribute
# it and/or modify it under the terms of the GNU General Public License as
# published by the Free Software Foundation, either version 3 of the License,
# or (at your option) any later version. Distributed WITHOUT ANY WARRANTY;
# see LICENSE for the full terms.
# Rebuild the pinned MCM 0.85 profile-7/profile-8 text-only helper.
# Source is the vendored tree at src/third_party/mcm (profile-7 word-label +
# DMC + induction cache, plus profile-8 previous-line context and online
# number memory). Detector.hpp already emits one forced text segment, so no
# source patching is performed here.
set -euo pipefail
here="$(cd "$(dirname "$0")" && pwd)"
src="$here/../mcm"
work="$(mktemp -d /tmp/mcm084-build-XXXXXX)"
trap 'rm -rf "$work"' EXIT
cp "$src"/*.cpp "$src"/*.hpp "$src"/*.h "$src"/COPYING "$work"/
cd "$work"
if [ -z "${CXX:-}" ]; then
  if command -v clang++-17 >/dev/null 2>&1; then
    CXX=clang++-17
  elif command -v clang++ >/dev/null 2>&1; then
    CXX=clang++
  else
    CXX=g++
  fi
fi
arch="${MCM_ARCH:--march=native}"
flags=(-w -O3 -std=gnu++11 "$arch" -msse2 -fno-stack-protector -DNDEBUG -D_FILE_OFFSET_BITS=64 -fpermissive
       -ffunction-sections -fdata-sections -flto -fno-unwind-tables -fno-asynchronous-unwind-tables
       -fno-exceptions -fno-rtti)
pgo=()
if [ -f "$here/mcm-text.profdata" ] && "$CXX" --version 2>/dev/null | grep -q 'clang version 17\.'; then
  pgo=(-fprofile-instr-use="$here/mcm-text.profdata")
  flags+=("${pgo[@]}")
fi
# word_label: strict FP translation unit (same policy as upstream cmix-neif).
# Default enables the AVX2 intrinsic path and low-byte fast advance (guarded by
# __AVX2__ in the source). WORDLABEL_AVX2/WORDLABEL_LOWBYTE=0 select the scalar
# dot / bitwise-replay paths; all variants share a fixed reduction order and
# produce identical profile5 archives (cross-build test: tests/check_wordlabel_cross.sh).
WL_AVX2="${WORDLABEL_AVX2:-1}"
WL_LOWBYTE="${WORDLABEL_LOWBYTE:-1}"
"$CXX" -w -O3 -std=gnu++11 "$arch" -msse2 -fno-stack-protector -DNDEBUG -D_FILE_OFFSET_BITS=64 \
  -ffunction-sections -fdata-sections -flto -fno-unwind-tables -fno-asynchronous-unwind-tables \
  -fno-exceptions -fno-rtti "${pgo[@]}" -ffp-contract=off -fno-math-errno -fno-builtin \
  -DWL_AVX2="$WL_AVX2" -DWL_LOWBYTE="$WL_LOWBYTE" \
  -c WordLabelModel.cpp -o WordLabelModel.o
for u in Archive Huffman MCM Memory Util Compressor File LZ Tests; do
  "$CXX" "${flags[@]}" -c "$u.cpp" -o "$u.o"
done
# Prefer a statically linked helper so the shipped binary is not tied to the
# build host's glibc/libstdc++. Use LLD ICF when available for code-size and
# instruction-cache wins. Fall back to dynamic linking if static libs are
# unavailable.
link_flags=(-s -flto)
if command -v ld.lld-17 >/dev/null 2>&1; then
  link_flags+=(-fuse-ld=lld-17 -Wl,--gc-sections,-O2,--icf=all)
elif command -v ld.lld >/dev/null 2>&1; then
  link_flags+=(-fuse-ld=lld -Wl,--gc-sections,-O2,--icf=all)
else
  link_flags+=(-Wl,--gc-sections)
fi
if [ "${#pgo[@]}" -gt 0 ]; then link_flags+=("${pgo[@]}"); fi
if ! "$CXX" -static "${link_flags[@]}" -o "$here/mcm-text" ./*.o -lpthread 2>/dev/null; then
  "$CXX" "${link_flags[@]}" -o "$here/mcm-text" ./*.o -lpthread
fi
if command -v upx >/dev/null 2>&1; then
  upx --best -q "$here/mcm-text" >/dev/null
fi

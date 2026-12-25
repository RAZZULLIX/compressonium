#!/usr/bin/env bash
# Rebuild the pinned MCM 0.84 text-only helper.
# Source is the vendored 0.84 tree at src/third_party/mcm. Detector.hpp already
# emits one forced text segment (same policy used by the top-44 MCM 0.83 helper),
# so no source patching is performed here.
set -euo pipefail
here="$(cd "$(dirname "$0")" && pwd)"
src="$here/../mcm"
work="$(mktemp -d /tmp/mcm084-build-XXXXXX)"
trap 'rm -rf "$work"' EXIT
cp "$src"/*.cpp "$src"/*.hpp "$src"/COPYING "$work"/
cd "$work"
CXX="${CXX:-g++}"
flags=(-w -O3 -std=gnu++11 -msse2 -DNDEBUG -D_FILE_OFFSET_BITS=64 -fpermissive
       -ffunction-sections -fdata-sections)
for u in Archive Huffman MCM Memory Util Compressor File LZ Tests; do
  "$CXX" "${flags[@]}" -c "$u.cpp" -o "$u.o"
done
# Prefer a statically linked helper so the shipped binary is not tied to the
# build host's glibc/libstdc++. Fall back to dynamic linking if static libs
# are unavailable.
if ! "$CXX" -static -s -Wl,--gc-sections -o "$here/mcm-text" ./*.o -lpthread 2>/dev/null; then
  "$CXX" -s -Wl,--gc-sections -o "$here/mcm-text" ./*.o -lpthread
fi
if command -v upx >/dev/null 2>&1; then
  upx --best -q "$here/mcm-text" >/dev/null
fi

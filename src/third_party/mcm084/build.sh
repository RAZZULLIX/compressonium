#!/usr/bin/env bash
# Rebuild the pinned MCM 0.84 text-only helper.
# Source is the vendored 0.84 tree at src/third_party/mcm; the only source
# change is forcing the analyzer to emit one text segment (same policy used
# by the top-44 MCM 0.83 helper).
set -euo pipefail
here="$(cd "$(dirname "$0")" && pwd)"
src="$here/../mcm"
work="$(mktemp -d /tmp/mcm084-build-XXXXXX)"
trap 'rm -rf "$work"' EXIT
cp "$src"/*.cpp "$src"/*.hpp "$src"/COPYING "$work"/
python3 - "$work/Detector.hpp" <<'PY'
from pathlib import Path
import sys
p = Path(sys.argv[1])
data = p.read_bytes()
start = data.index(b"    Detector detector(stream);", data.index(b"void analyze(Stream*"))
end = data.index(b"\n  }\n  void dump()", start)
body = b"""    uint8_t buffer[65536];
    uint64_t total = 0;
    size_t size;
    while ((size = stream->read(buffer, sizeof(buffer))) != 0) {
      for (size_t i = 0; i < size; ++i) dict_builder_.AddChar(buffer[i]);
      total += size;
    }
    if (total == 0 || total > UINT32_MAX) std::abort();
    blocks_.push_back(Detector::DetectedBlock(Detector::kProfileText, uint32_t(total)));"""
p.write_bytes(data[:start] + body + data[end:])
PY
cd "$work"
flags=(-w -O3 -std=gnu++11 -msse2 -DNDEBUG -D_FILE_OFFSET_BITS=64 -fpermissive
       -ffunction-sections -fdata-sections)
for u in Archive Huffman MCM Memory Util Compressor File LZ Tests; do
  g++ "${flags[@]}" -c "$u.cpp" -o "$u.o"
done
g++ -s -Wl,--gc-sections -o "$here/mcm-text" ./*.o -lpthread
upx --best -q "$here/mcm-text" >/dev/null

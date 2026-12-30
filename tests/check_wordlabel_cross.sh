#!/usr/bin/env bash
# Cross-build equivalence test for the WRS6 word_label helper integration.
# Builds the four WORDLABEL_AVX2/WORDLABEL_LOWBYTE combinations in a temp
# directory and checks: identical profile-4/word-label archives and exact
# cross-decode (scalar encode -> AVX decode and vice versa) on a deterministic
# WRT-like byte fixture.  Optional input override: WORDLABEL_CROSS_INPUT=path.
set -euo pipefail
repo="$(cd "$(dirname "$0")/.." && pwd)"
src="$repo/src/third_party/mcm"
tmp="$(mktemp -d /tmp/wl_cross-XXXXXX)"
trap 'rm -rf "$tmp"' EXIT
mkdir -p "$tmp/obj" "$tmp/run"
cp "$src"/*.cpp "$src"/*.hpp "$src"/*.h "$src"/COPYING "$tmp/"
cd "$tmp"
CXX="${CXX:-g++}"
common=(-w -O3 -std=gnu++11 -march=native -msse2 -fno-stack-protector -DNDEBUG -D_FILE_OFFSET_BITS=64 -fpermissive -ffunction-sections -fdata-sections)
strict=(-w -O3 -std=gnu++11 -march=native -msse2 -fno-stack-protector -DNDEBUG -D_FILE_OFFSET_BITS=64 -fpermissive -ffunction-sections -fdata-sections -ffp-contract=off -fno-math-errno -fno-builtin)
for u in Archive Huffman MCM Memory Util Compressor File LZ Tests; do
  "$CXX" "${common[@]}" -c "$u.cpp" -o "obj/$u.o"
done
for pair in "1 1" "0 1" "1 0" "0 0"; do
  set -- $pair
  a="$1"; l="$2"
  "$CXX" "${strict[@]}" -DWL_AVX2="$a" -DWL_LOWBYTE="$l" -c WordLabelModel.cpp -o "obj/WordLabelModel_${a}${l}.o"
  if ! "$CXX" -static -s -Wl,--gc-sections -o "helper_${a}${l}" obj/Archive.o obj/Huffman.o obj/MCM.o obj/Memory.o obj/Util.o obj/Compressor.o obj/File.o obj/LZ.o obj/Tests.o "obj/WordLabelModel_${a}${l}.o" -lpthread 2>/dev/null; then
    "$CXX" -s -Wl,--gc-sections -o "helper_${a}${l}" obj/Archive.o obj/Huffman.o obj/MCM.o obj/Memory.o obj/Util.o obj/Compressor.o obj/File.o obj/LZ.o obj/Tests.o "obj/WordLabelModel_${a}${l}.o" -lpthread
  fi
done
python3 - <<'PY'
import random
random.seed(0x57525336)
out = bytearray()
for block in range(32):
    out += bytes([0x00, 0x06, 0x07, 0x0a, 0x0c, 0x20, 0x3a, 0x3d, 0x3f, 0x40])
    for _ in range(24):
        r = random.randrange(3)
        if r == 0:
            out.append(random.randrange(0x80, 0xd0))
        elif r == 1:
            out += bytes([random.randrange(0xd0, 0xf0), random.randrange(0x80, 0xd0)])
        else:
            out += bytes([random.randrange(0xf0, 0x100), random.randrange(0xd0, 0x100), random.randrange(0x80, 0xd0)])
open('run/input.bin', 'wb').write(out)
PY
if [ -n "${WORDLABEL_CROSS_INPUT:-}" ]; then cp "$WORDLABEL_CROSS_INPUT" run/input.bin; fi
printf '\x4c\x2f\xdf\x98\x4e\x0a' > run/page.bin
size=$(stat -c %s run/input.bin)
base_env=(LC_ALL=C GLIBC_TUNABLES=glibc.malloc.hugetlb=1 MCM_BODY_QZ=1 MCM_BODY_P3=1 MCM_BODY_ORDER1_OFF=1 MCM_BODY_ROLE=1 MCM_BODY_ROLE_WRT=1 MCM_PREC13=1 MCM_BODY_MARKUP=1 MCM_PAGE_PATTERN_FILE="$tmp/run/page.bin" MCM_WORD_LABEL=1)
for pair in "1 1" "0 1" "1 0" "0 0"; do
  set -- $pair
  a="$1"; l="$2"
  env "${base_env[@]}" "./helper_${a}${l}" bodyenc - run/input.bin "run/arc_${a}${l}.bin" >/dev/null 2>&1
  env "${base_env[@]}" "./helper_${a}${l}" bodydec - - 0 "run/arc_${a}${l}.bin" "run/out_${a}${l}.raw" "$size" >/dev/null 2>&1
  cmp -s run/input.bin "run/out_${a}${l}.raw"
done
for pair in "0 1" "1 0" "0 0"; do
  set -- $pair
  cmp -s run/arc_11.bin "run/arc_${1}${2}.bin"
done
# Explicit cross-decode: scalar(0,0) archive by AVX(1,1), and AVX archive by scalar.
env "${base_env[@]}" ./helper_11 bodydec - - 0 run/arc_00.bin run/x_scalar_to_avx.raw "$size" >/dev/null 2>&1
cmp -s run/input.bin run/x_scalar_to_avx.raw
env "${base_env[@]}" ./helper_00 bodydec - - 0 run/arc_11.bin run/x_avx_to_scalar.raw "$size" >/dev/null 2>&1
cmp -s run/input.bin run/x_avx_to_scalar.raw
sha=$(sha256sum run/arc_11.bin | awk '{print $1}')
echo "WORDLABEL_CROSS_OK input=$size archive=$(stat -c %s run/arc_11.bin) sha256=$sha (AVX2/lowbyte 11,01,10,00 identical; cross-decode exact)"
base_env_v2=("${base_env[@]}" MCM_WORDLABEL_V2=1)
for pair in "1 1" "0 1" "1 0" "0 0"; do
  set -- $pair
  a="$1"; l="$2"
  env "${base_env_v2[@]}" "./helper_${a}${l}" bodyenc - run/input.bin "run/v2_arc_${a}${l}.bin" >/dev/null 2>&1
  env "${base_env_v2[@]}" "./helper_${a}${l}" bodydec - - 0 "run/v2_arc_${a}${l}.bin" "run/v2_out_${a}${l}.raw" "$size" >/dev/null 2>&1
  cmp -s run/input.bin "run/v2_out_${a}${l}.raw"
done
for pair in "0 1" "1 0" "0 0"; do
  set -- $pair
  cmp -s run/v2_arc_11.bin "run/v2_arc_${1}${2}.bin"
done
env "${base_env_v2[@]}" ./helper_11 bodydec - - 0 run/v2_arc_00.bin run/v2_x_scalar_to_avx.raw "$size" >/dev/null 2>&1
cmp -s run/input.bin run/v2_x_scalar_to_avx.raw
env "${base_env_v2[@]}" ./helper_00 bodydec - - 0 run/v2_arc_11.bin run/v2_x_avx_to_scalar.raw "$size" >/dev/null 2>&1
cmp -s run/input.bin run/v2_x_avx_to_scalar.raw
sha_v2=$(sha256sum run/v2_arc_11.bin | awk '{print $1}')
echo "WORDLABEL_CROSS_V2_OK input=$size archive=$(stat -c %s run/v2_arc_11.bin) sha256=$sha_v2 (AVX2/lowbyte 11,01,10,00 identical; cross-decode exact)"

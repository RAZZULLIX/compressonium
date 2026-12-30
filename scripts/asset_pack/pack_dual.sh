#!/usr/bin/env bash
# Pack one dual-payload wrapper asset containing wrapper (payload 0) + helper
# (payload 1). Wrapper uses preset 6 (smaller on this ELF); helper uses 9e.
# usage: pack_dual.sh <launcher> <wrapper_raw> <helper_raw> <output>
set -euo pipefail
launcher=$1; wrap_in=$2; help_in=$3; out=$4
tmp=$(mktemp -d /tmp/assetdual.XXXXXX); trap 'rm -rf "$tmp"' EXIT
zw="$tmp/wrapper.xz"; zh="$tmp/helper.xz"
xz --x86 --lzma2=preset=6,dict=4MiB -c "$wrap_in" > "$zw"
xz --x86 --lzma2=preset=9e,dict=4MiB -c "$help_in" > "$zh"
lsz=$(stat -c %s "$launcher"); zwsz=$(stat -c %s "$zw"); zhsz=$(stat -c %s "$zh")
wrsz=$(stat -c %s "$wrap_in"); hrsz=$(stat -c %s "$help_in")
off0=$lsz; off1=$((lsz + zwsz))
cp "$launcher" "$out"; cat "$zw" >> "$out"; cat "$zh" >> "$out"
perl -e 'my ($o0,$p0,$r0,$o1,$p1,$r1)=@ARGV; print "XZLAUNCH", pack("Q<Q<Q<Q<Q<Q<Q<L<L<",2,$o0,$o1,$p0,$p1,$r0,$r1,1,0)' "$off0" "$zwsz" "$wrsz" "$off1" "$zhsz" "$hrsz" >> "$out"
chmod +x "$out"
printf 'out=%s total=%s launcher=%s wrap_xz=%s help_xz=%s raw_wrap=%s raw_help=%s\n' "$out" "$(stat -c %s "$out")" "$lsz" "$zwsz" "$zhsz" "$wrsz" "$hrsz"

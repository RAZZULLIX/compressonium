#!/usr/bin/env python3
"""Reproduce level_lenasc_appendorder clean SCOWL dictionary and MCM asset.

Inputs:
  - canonical base raw dictionary: decompress canonical src/third_party/fx2wrt/english.dic.zlib
    after its 8-byte little-endian length prefix (54,857 words, 520,804 B), e.g.
    /tmp/schizo_probe2/english.raw.dic
  - Debian/Ubuntu wamerican-small 2020.12.07-2 raw SCOWL level lists:
    /usr/share/dict/scowl/ (from `apt-get download wamerican-small`? Actually scowl package)
    and wamerican-small.scowl-word-lists-used from wamerican-small package.
  Output raw dictionary: base words unchanged + 10,503 SCOWL words appended.
Selection: use only the 26 SCOWL wordlist files listed in
wamerican-small.scowl-word-lists-used; normalize each line to lowercase, keep
ASCII alpha words of length 4..32 not already in the base dictionary; iterate
SCOWL levels in ascending level order 10 -> 20 -> 35; within each level sort by
(word length ascending, lexicographic); take words until 10,503 additions;
append in taken order. No frequency counts or Norvig/Google data are used.
"""
import os, sys
from collections import defaultdict

base_path = sys.argv[1] if len(sys.argv) > 1 else '/tmp/schizo_probe2/english.raw.dic'
scowl_dir = sys.argv[2] if len(sys.argv) > 2 else '/tmp/schizo_probe2/licclean/pkgs/ex_scowl/usr/share/dict/scowl'
used_path = sys.argv[3] if len(sys.argv) > 3 else '/tmp/schizo_probe2/licclean/provenance/wamerican-small.scowl-word-lists-used'
out_raw = sys.argv[4] if len(sys.argv) > 4 else '/tmp/schizo_probe2/licclean/provenance/level_lenasc_appendorder.repro.txt'
N = 10503
base = [w.decode() for w in open(base_path, 'rb').read().split(b'\n') if w]
bs = set(base)
used = [l.strip() for l in open(used_path) if l.strip().rsplit('.', 1)[-1] in {'10','20','35','40','50','55','60','70','80','95'}]
by = defaultdict(set)
for f in used:
    lvl = int(f.rsplit('.', 1)[1])
    for line in open(os.path.join(scowl_dir, f), 'rb'):
        w = line.strip().decode('utf-8', 'ignore').lower()
        if w and 4 <= len(w) <= 32 and w.isascii() and w.isalpha() and w not in bs:
            by[lvl].add(w)
chosen = []
taken = set()
for lvl in sorted(by):
    cand = sorted((w for w in by[lvl] if w not in taken), key=lambda w: (len(w), w))
    take = cand[:N - len(chosen)]
    chosen.extend(take)
    taken.update(take)
    if len(chosen) >= N:
        break
assert len(chosen) == N
with open(out_raw, 'wb') as f:
    for w in base:
        f.write(w.encode() + b'\n')
    for w in chosen:
        f.write(w.encode() + b'\n')
print(f'base={len(base)} added={len(chosen)} total={len(base)+len(chosen)} raw_bytes={os.path.getsize(out_raw)}')

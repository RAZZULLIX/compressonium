<div align="center">
  <img src="assets/title.png" alt="Compressonium" width="100%">
</div>

<p align="center">
  <a href="#license"><img src="https://img.shields.io/badge/license-GPL--3.0--or--later-blue.svg" alt="License: GPL-3.0-or-later"></a>
  <img src="https://img.shields.io/badge/enwik9-123%2C458%2C285%20B-0b7285?style=flat-square" alt="enwik9 archive size">
  <img src="https://img.shields.io/badge/max%20path-577.16%20s%20encode%20%2F%20517.50%20s%20decode-2b8a3e?style=flat-square" alt="Max path full-pipeline timing">
</p>

# Compressonium

**Compression is understanding.** Compressonium is an interpretable compression
research project: a from-scratch testing ground for text transforms, context
mixers, entropy coders, and full-enwik9 engineering. It keeps the experiments,
the benchmark harness, the negative results, and the winning path in one place.

The **best full-enwik9 archive** is **WRS6 profile 6** (`c --profile 6`):
profile 5's online log-bilinear word-label model plus active 14-input mixer
initialization and a 64K content-addressed word induction cache. It turns the
1,000,000,000-byte `enwik9` benchmark into a **123,458,285-byte archive** —
**12.3458%** of the input, or about **0.9877 bits per byte** — encoding in
**577.16 s** and decoding in **517.50 s**, restoring enwik9 byte-exact. Profile
5 (`c --profile 5`, word-label only) produces **123,581,139 bytes** in
**564.18 s** encode / **502.34 s** decode, also exact.

The full table of profiles, split modes, timings, RAM, and assets is in [At a glance](#at-a-glance).

## At a glance

Latest full-enwik9 measurements on the current build, 1,000,000,000 bytes each,
ordered by compressed size with the smallest first. Every row restored enwik9
byte-exact: SHA-256
`159b85351e5f76e60cbe32e04c677847a9ecba3adc79addab6f4c6c7aa3744bc`.

| Configuration | Compressed size | Encode | Decode | Max RAM (enc / dec) |
|---|---:|---:|---:|---:|
| **Max — `N=1` (`--profile 6`: WRS6 word-label + active mixer init + induction cache)** | **123,458,285 B** | **577.16 s** | **517.50 s** | **~7.97 / ~7.97 GB** |
| Max — `N=1` (`--profile 5`: WRS6 word-label model) | 123,581,139 B | 564.18 s | 502.34 s | ~7.97 / ~7.97 GB |
| Max — `N=4` + `--wrt --primer-mb 224` (`--profile 6`, CWR3) | 124,189,446 B | 441.25 s | 394.06 s | ~8.24 / ~7.78 GB |
| Max — `N=4` + `--wrt` (`--profile 6`, CWR3) | 124,497,212 B | 392.92 s | 337.32 s | ~8.09 / ~7.74 GB |
| Max — `N=1` default (WRS6 profile 4: profile 3 + markup SSE3 + SCOWL dict + prec13 + warm prime) | 124,599,712 B | 449.21 s | 395.53 s | ~10.2 / ~8.1 GB |
| Max — `N=8` + `--wrt` (`--profile 6`, CWR3) | 124,700,273 B | 443.81 s | 400.97 s | ~8.17 / ~7.74 GB |
| Max — `N=2` + `--wrt` (`--profile 6`, CWR3) | 124,814,923 B | 371.06 s | 306.87 s | ~7.78 / ~7.74 GB |
| Max — `N=1` (`--no-candc`, WRS4 profile 3) | 124,882,776 B | 457.06 s | 380.78 s | 10.68 / 8.22 GB |
| Max — `N=4` + `--wrt --primer-mb 224` (profile 4) | 125,665,957 B | 360.49 s | 305.83 s | 34.82 / 30.87 GB |
| Max — `N=1` (`--no-wrt`, NEI9 p3d) | 125,878,430 B | 422.92 s | 357.74 s | 10.50 / 8.42 GB |
| Max — `N=4` + `--wrt` (profile 4, fast max) | 125,981,046 B | 311.62 s | 251.21 s | 34.32 / 30.71 GB |
| Max — `N=4` (`--splits 4`) | 126,801,248 B | 314.18 s | 234.94 s | 57.76 / 38.29 GB |
| Max — `N=8` (`--splits 8`) | 127,308,035 B | 344.81 s | 283.58 s | 65.89 / 61.02 GB |
| Max — `N=2` (`--splits 2`) | 127,316,599 B | 276.04 s | 210.92 s | 17.61 / 15.47 GB |
| Fast — `N=1` | **157,318,364 B** | 21.27 s | 5.85 s | 5.43 / 4.53 GB |
| Fast — `N=2` | **162,228,800 B** | 19.93 s | 4.95 s | 5.33 / 4.54 GB |
| Fast — `N=4` | **167,385,708 B** | 16.45 s | 4.55 s | 5.49 / 4.70 GB |
| Fast — `N=8` | **172,759,208 B** | 14.79 s | 4.27 s | 5.53 / 4.79 GB |

Compressed size excludes decompressor program files. Current Max shipped
assets are the NEI9 wrapper (**291,332 B**), the MCM 0.84 helper
(**901,380 B**), and the MCM-packed WRT dictionary asset (**163,880 B**) =
**1,356,592 B**; the Fast path binary is **1,893,616 B**. The new best profile 6
accounting total is **124,814,877 B** (123,458,285 B archive + 1,356,592 B
assets), compared with the historical profile 4 total of **125,944,900 B**
(124,599,712 B archive + 290,348 B wrapper + 890,960 B helper + 163,880 B
dictionary), a net **-1,130,023 B**. Profile 5 archive+current-assets total is
**124,937,731 B**. Profile 6 WRT split archive+current-assets totals are
**125,546,038 B** (`N=4 --primer-mb 224`), **125,853,804 B** (`N=4`),
**126,056,865 B** (`N=8`), and **126,171,515 B** (`N=2`).
Max RAM is the peak live process-tree RSS (wrapper plus all workers), sampled
during the full run; the WRS6 profile 4 helper single-process peak is
**7.85 / 7.85 GB** (encode / decode). For profile 5/6 rows, RAM is the observed wrapper/helper maxrss converted to GB
(KB/1e6, the same convention as the profile 6 rows); for split rows this is not
a process-tree sum, and tree peaks were not separately sampled. For the profile 4
`N=4 --primer-mb 224` row, encode tree RSS is from a same-build run; the encode
single-process peak was 8.12 GB. Fast-path
rows are full-enwik9 runs of
`build/compressonium` with external chunk splits: `N` parallel workers with the
thread budget split across them. Max `N>1` uses the
communicating split payload selected with `--splits N`; the decoder reads `N`
from the archive. Max `N=2/4/8` use the split-lite page-reset body path
(CMSL for N=2/8, CMSM for N=4), and `--wrt` uses WRT page-pattern CWR2 for
profile 4 or CWR3 for profiles 5/6;
single-stream `c` emits WRS6 profile 4 (WRS5 profile 3 plus 13-bit precision,
warm-start dictionary prime, SCOWL-extended MCM-packed WRT dictionary, and
markup-aware SSE3 context); `--profile 5` adds the word-label model and
`--profile 6` adds active mixer initialization plus the induction cache;
`--profile 3` emits the prior WRS6 stack; `--no-candc` emits WRS4 profile 3;
`--legacy-wrs3` emits WRS3. WRT splits with `--profile 5|6` use CWR3;
legacy CMS1-CMS9, CMSA, CWR1, CWR2, WRS3, WRS4, WRS5, CWR1/CWR2/CWR3, and
WRS6 profiles 3-6 decode are preserved.

**Timing convention.** **Encode** is the complete end-to-end wall time from the
uncompressed **1,000,000,000-byte enwik9 input** to the final
**maximum-compression archive**. It includes every preprocessing, compression,
dictionary, and container step. **Decode** is the complete wall time from the
**maximum-compression archive** back to the restored
**1,000,000,000-byte enwik9 output**; it includes model decompression, inverse
preprocessing, postprocessing, and assembly. Single-stage measurements are
labeled as stage times and never appear as Encode or Decode.

## How the max path works

```text
enwik9 (1,000,000,000 B)
        │
        ▼
┌────────────────────────────────────────────────────┐
│ cmix_stream -e  (NEIF_STOP_READY=1)                │
│ top-6 cmix-neif preprocessing                      │
│ census → split4 → article order → PHDA9 → …        │
└────────────────────────────────────────────────────┘
        │
        ├── .ready4cmix
        └── census side blocks
                        │
                        ▼
        reversible wave1–wave7 transforms
        (title/redirect/link/header/side/sortkey/unit transforms)
                        │
                        ▼
        combined transformed stream
                        │
                        ▼
        MCM 0.84 helper — -q12
        13 text contexts, memory level 12, SSE3
                        │
                        ▼
        NEI9 container → 125,878,430 B
```

### 1. NEIF/NEI9 preprocessing

`src/compressonium_neif.cpp` runs the cmix-neif top-6 preprocessing pipeline
with `NEIF_STOP_READY=1`, stopping before the internal cmix backend. It then
applies the reversible transform stack in `src/preproc_transforms.hpp`:

1. Wave 1: `titledup` page-title backreferences are disabled in NEI9 (ablation
   showed the transform hurt the final MCM archive); RLE/ASCII side-block coding.
2. Wave 2: ready-stream header contributor-ID delta and side-block
   schema/columnar transpose; `redirdup` target backreferences are disabled in
   NEI9 after ablation showed they also hurt the final MCM archive.
3. Wave 3: piped-link label relation coding, redirected-link extension, and
   consecutive author/timestamp-day header markers.
4. Wave 4: header revision-ID interpolation residual.
5. Wave 5: extended title echo with disambiguation-base markers.
6. Wave 6: header timestamp median-slope predictor.
7. Wave 7: category sort-key and lead-year category echo, plus computed
   unit-conversion echo using the upstream value tables.

The transforms shrink and normalize the stream before the expensive context
mixer runs and are inverted in reverse order during decode. The container is
`NEI9` with a 12-byte header (magic + side-block length) followed by the MCM
payload; `NEI8`, `NEI7`, `NEI6`, `NEI5`, `NEI4`, `NEI3`, `NEI2`, and legacy
`NEIF` archives remain decodable.

The preprocessing assets (`src/third_party/cmixneif/pre/cmix_stream`, its
dictionary and article-order files) are needed for encoding. Decoding an
existing archive needs only the wrapper, the MCM helper, and the inverse chain.

### 2. MCM 0.84 backend

The transformed combined stream is compressed by the pinned MCM 0.84 helper:

```text
mcm-text -q12 data.bin archive.mcm
```

Current `-q12` profile:

- memory level 12 (multi-GB context hash tables, `MADV_HUGEPAGE` huge pages)
- 13 layer-0 context inputs, including Order-4/2/3/5, Bracket, Interval,
  Word-1, Interval-2, Order-1, QzInd1, QzWordSkip, and Order-7
  (plus `Ind0` in the current tuned profile)
- WRS6 profiles 5/6 add a 14th mixer input from an online log-bilinear
  `word_label` model over the 65,360-word WRT dictionary (D=96, 16-word
  context, AVX2 + low-byte fixed-order fast paths); profile 6 also starts all
  14 mixer weights balanced and adds a deterministic 64K-entry direct-mapped
  word induction cache
- match model order 7, LZP minimum length 32, match-probability cap 32
- 8-state SSE3 calibration (blend 6), mixer update rates `(1800, 34)`
- dictionary filter defaults: `dmin=5`, `n1=64`, `n2=32`
- range coder with adaptive bit probabilities
- page-boundary reset profile (`kTypeCMQzS3`): `</page>\n` is left literal
  through the dictionary filter, and each page boundary resets the word,
  interval, match, QzInd1, Ind0, and recent-byte contexts; QzInd1 slots are
  tracked with a dirty list for an O(1)-amortized clear
- decode prefetching: two-bit-ahead hash-line prefetch, 60-byte mixer
  second-cache-line prefetch, cached SSE3 base/blend values; encode uses
  two-bit-ahead predicted-path prefetch
- helper built with `-march=native -fno-stack-protector` for the build host
- legacy MCM archive types (`kTypeCMQzS2` and earlier) remain decodable

The MCM helper is standalone, deterministic at decode time, has no external
model asset, and does not use a GPU. Its source lives in
`src/third_party/mcm/` (including `WordLabelModel.{h,cpp}` for profiles 5/6);
the pinned binary is in `src/third_party/mcm084/mcm-text`.

### 3. Communicating splits (`--splits N`, optional)

The default is **`N=1`**: one stream, single core, best compression. Higher
split counts are optional speed/RAM tradeoffs. The encoder selects `N` with
`--splits N` or `COMPRESSONIUM_SPLITS`; decoding has no split option because
the payload stores the stream count and lengths.

For `N>1`, the default is the communicating split codec. Given the combined
stream `S`, `S = A0 | T | C1 | ... | C_{N-1}`, where `T` is a shared primer and
the chunks are equal. Chunk 0 is filtered and compressed with a primed CM body;
each later chunk replays the shared prefix through its own model, then decodes
its own archive. Workers do not wait for each other. `--primer-mb MB` sets an
explicit primer; `--primer-mb 0` restores classic independent chunks.

### 4. Fast path (`compressonium c`)

`build/compressonium` is the separate fast multi-mode binary. For wiki-like
input it selects mode 40: reversible page-ID delta coding, extended title echo
with disambiguation-base markers, normalized link-relation coding, title-word
echo (all alphabetic title words length ≥4 with exact/lower/Title/UPPER case
variants), the numeric tokenizer (URL tokens are disabled after full-enwik9
ablation: deleting them improved both archive and speed), and reversible XML
header tokenization feed the libbsc/BWT/QLFC backend. Large allocations use
2 MiB-aligned `MADV_HUGEPAGE` memory; marker/title/link scanners are
AVX2/memchr accelerated, transform buffers are reused to avoid repeated 1 GB
allocations/page faults, decode uses direct destination spans, BWT uses the
tuned 16-thread cap, and QLFC block count is capped at `2 × threads` for
better block/ratio balance. Page-ID decode reserves the exact output size
before expansion. Legacy modes 13–15 and 36–39 remain decodable. On full
enwik9, the fast path spans **157,318,364 bytes** (21.27 s encode / 5.85 s
decode, one chunk) down to **172,759,208 bytes** (14.79 s / 4.27 s, eight
parallel chunks). It is intentionally separate from the max path; do not
compare its ratio to the NEIF path without noting the time budget difference.

### Profile selection

Single-stream `c` defaults to **WRS6 profile 4**: an unsplit MCM stream over
the **NEI9** pipeline with WRT preprocessing, the reversible candC code-byte
transform, the tailored M4b RoleFSM post-preprocessor context, Order1-off
profile selection, 13-bit probability precision, a warm-start dictionary
prime, a SCOWL-extended MCM-packed WRT dictionary, Qz-style text contexts,
memory level 12, markup-aware SSE3 calibration, page-boundary model resets on
the 6-byte WRT page pattern, and the prefetch-optimized helper. `--profile 5`
adds the online log-bilinear word-label model; `--profile 6` adds active
14-input mixer initialization and the 64K word induction cache. `--no-candc`
selects WRS4 profile 3, `--legacy-wrs3` selects WRS3, and `--no-wrt` selects
plain NEI9 p3d. Optional WRT splits are selected with `--wrt --splits N` (profile 4 uses CWR2;
profile 5/6 use CWR3) or `--wrt --splits 4 --primer-mb 224`; exact measurements
for every configuration are in [At a glance](#at-a-glance).

## Host requirements

General build and runtime requirements:

- Linux x86-64. The bundled `cmix_stream` helper requires **AVX2 + FMA** and
  **glibc ≥ 2.34**; rebuild it from `src/third_party/cmixneif/upstream/` on
  older systems. The current MCM 0.84 helper is built with
  `-march=native -fno-stack-protector`; rebuild it with
  `src/third_party/mcm084/build.sh` on another x86-64 host.
- RAM: the single-stream max path uses roughly the peak workflow RSS listed in
  the table; multi-GB context tables dominate. Leave headroom when choosing
  `N>1`.
- `g++`/`gcc`, `make`, and a C++17-capable wrapper compiler (`clang++` if
  present; `NEIF_CXX=...` overrides); `zlib1g-dev`/`libz`; `upx` optional.
- `python3` for the benchmark harness.

## Build and run

```bash
# Fast multi-mode binary
make

# Max NEI9 wrapper
make neif

# Rebuild the pinned MCM 0.84 helper
src/third_party/mcm084/build.sh

# Standalone split utility used by split benchmarks
g++ -O3 -std=c++17 -pthread -Isrc scripts/split_stream.cpp -o build/split_stream
```

```bash
# Fast path
./build/compressonium c input.bin archive.cmp
./build/compressonium d archive.cmp restored.bin

# Max path, default single stream (WRS6 profile 4)
./build/compressonium.neif c /path/to/enwik9 archive.neif
./build/compressonium.neif d archive.neif restored.enwik9

# New best single stream (WRS6 profile 6: word-label + active init + induction cache)
./build/compressonium.neif c --profile 6 /path/to/enwik9 archive-p6.neif

# New best WRT splits (CWR3 profile 6; decoder reads N/profile from archive)
./build/compressonium.neif c --profile 6 --splits 4 --wrt /path/to/enwik9 archive-p6-4.neif
./build/compressonium.neif d archive-p6-4.neif restored-p6-4.enwik9

# Previous plain NEI9 p3d single stream
./build/compressonium.neif c --no-wrt /path/to/enwik9 archive-p3d.neif

# Optional encoder split count; decoder reads N from the archive
./build/compressonium.neif c --splits 4 /path/to/enwik9 archive-4.neif
./build/compressonium.neif c --splits 4 --wrt /path/to/enwik9 archive-4-wrt.neif
./build/compressonium.neif d archive-4.neif restored.enwik9

# Optional explicit communicating-split primer
./build/compressonium.neif c --splits 4 --primer-mb 290 /path/to/enwik9 archive-4-290.neif

cmp /path/to/enwik9 restored.enwik9
```

The wrapper auto-discovers preprocessing assets relative to the current
directory, repository root, or executable directory with no hardcoded home
path. Environment overrides: `COMPRESSONIUM_MCM084`,
`COMPRESSONIUM_CMIX_PRE`, `COMPRESSONIUM_MCM083`, `COMPRESSONIUM_FX2_DICT`,
`COMPRESSONIUM_SPLITS`.

## Research history and data

This README deliberately reports only the current version. The complete trail is
kept in the repository:

- [`research/README.md`](research/README.md) — research index
- [`research/current-baseline.md`](research/current-baseline.md) — current version baseline table and component notes
- [`research/experiment-log.tsv`](research/experiment-log.tsv) — every arm, fixed-slice result, full-enwik9 result, and keep/kill decision
- [`research/core-baselines.md`](research/core-baselines.md) — historical core-stage comparison data (v1–v4)
- [`research/bandit-search-doctrine.md`](research/bandit-search-doctrine.md) — the fixed-slice, variance-aware search discipline

## Repository map

```text
src/
  compressonium.cpp          fast multi-mode compressor + CLI
  compressonium_neif.cpp     max NEI9 wrapper (preprocessing + MCM + inverse)
  preproc_transforms.hpp     reversible wave1–wave7 stream transforms
  mcm084_par.hpp             split-count MCM 0.84 helper runner + decoder
  repo_paths.hpp             portable bundled-binary/asset lookup
  bwt_codec.hpp, range_codec.hpp, filters.hpp, ...
  third_party/
    cmixneif/                cmix-neif preprocessing headers + assets
    fx2wrt/                  fx2-cmix WRT/dictionary preprocessor
    census/                  census transform from the cmix-neif lineage
    libbsc/                  libbsc + libsais + libcubwt (Apache-2.0)
    mcm/                     MCM 0.84 source with Compressonium modifications
    mcm083/, mcm084/         pinned MCM helpers and GPL notices
    super_fast_sort/         MIT uint32 sorter used by preprocessing
research/
  current-baseline.md        current baseline table and component notes
  experiment-log.tsv         full decision trail
  core-baselines.md          historical core-stage reference data
  bandit-search-doctrine.md  search methodology
scripts/
  bench_full_enwik9.py       full-corpus benchmark + RSS reporter
  split_stream.cpp           standalone split encode/decode utility
Makefile                     fast / max / NEIF builds
NOTICE                       project copyright notice
COPYRIGHT                    project copyright and license scope
THIRD_PARTY_NOTICES.md       complete attribution and license inventory
```

## License and third-party attribution

Copyright (c) 2026 **LABORATORI RAZZULLIX SRL** — <https://laboratorirazzullix.it>.

Compressonium is distributed under the **GNU General Public License v3.0 or
later** (GPL-3.0-or-later; see [`LICENSE`](LICENSE), [`NOTICE`](NOTICE), and
[`COPYRIGHT`](COPYRIGHT)). This is required by the GPL-3.0 components it builds
on, principally MCM and the cmix-neif/fx2-cmix preprocessing lineage; inherited
files marked GPL-3.0-only remain under their original terms. Original source
files carry copyright, SPDX, and license headers; modified upstream files add
a separate Compressonium-modifications notice.

A complete inventory — component, author, license, source location, and
modifications — is in [`THIRD_PARTY_NOTICES.md`](THIRD_PARTY_NOTICES.md).
Highlights:

- **MCM / MCM 0.83 / MCM 0.84** — Mathieu Chartier, Google Inc. — GPL-3.0-or-later.
  Source for the modified MCM 0.84 tree is in `src/third_party/mcm/`;
  corresponding MCM 0.83 source is in `src/third_party/mcm083/upstream/`.
- **word_label model** — adapted from zmix 1.0 by James Byrne (GPL-3.0-or-later),
  with log-bilinear/hierarchical-softmax ideas from Mnih & Hinton and Morin &
  Bengio; ported to Compressonium's 65,360-word WRT geometry in
  `src/third_party/mcm/WordLabelModel.{h,cpp}`. Profile 6 additionally uses our
  active-weight initialization and a deterministic content-addressed induction
  cache.
- **cmix-neif lineage** — Marcus Wölk and the cmix-lex / fx2-cmix / cmix /
  STARLIT / phda9 / paq8 lineage — GPL-3.0-or-later / GPL-3.0. Preprocessing
  headers and assets are in `src/third_party/cmixneif/`; complete source snapshots
  and linker inputs for the prebuilt `cmix_stream` helper are included under
  `src/third_party/cmixneif/upstream/`.
- **fx2 WRT preprocessor and dictionary** — derived from paq8l, paq8hp12any,
  paq8px and the fx2-cmix lineage — GPL-3.0, in `src/third_party/fx2wrt/`;
  the appended generic vocabulary uses SCOWL `wamerican-small` 2020.12.07-2
  under its permissive notice (`src/third_party/fx2wrt/provenance/`).
- **libbsc / libsais / libcubwt** — Ilya Grebnov and contributors — Apache-2.0,
  with license texts in `src/third_party/libbsc/`.
- **super_fast_sort** — MIT, Copyright (c) 2026 LABORATORI RAZZULLIX SRL
  (https://laboratorirazzullix.it), in `src/third_party/super_fast_sort/`.

`enwik9` and the Wikipedia text it contains are external benchmark data:
Wikipedia content is available under CC BY-SA / GFDL; the LTCB/Hutter Prize
distribution supplies the benchmark file. No benchmark text is redistributed
here.

## Status

Current **best archive: WRS6 profile 6 (`c --profile 6`)** — **123,458,285 B**,
full encode **577.16 s**, full decode **517.50 s**;
`c --profile 5` (word-label only) **123,581,139 B**, encode **564.18 s**,
decode **502.34 s**. Profile 6 WRT splits: `--splits 4 --wrt --primer-mb 224`
**124,189,446 B** (441.25 s / 394.06 s), `--splits 4 --wrt`
**124,497,212 B** (392.92 s / 337.32 s), `--splits 8 --wrt`
**124,700,273 B** (443.81 s / 400.97 s), and `--splits 2 --wrt`
**124,814,923 B** (371.06 s / 306.87 s), all exact. The default single-stream
`c` remains **WRS6 profile 4**
for fastest max decode: **124,599,712 B**, encode **449.21 s**, decode
**395.53 s**; `c --no-candc` (WRS4 profile 3) **124,882,776 B**, encode
**457.06 s**, decode **380.78 s**; `c --no-wrt` (NEI9 p3d) **125,878,430 B**,
encode **422.92 s**, decode **357.74 s**; optional fast-max `--splits 4 --wrt`
archive **125,981,046 B**, encode **311.62 s**, decode **251.21 s**;
`--wrt --splits 4 --primer-mb 224` archive **125,665,957 B**, encode
**360.49 s**, decode **305.83 s**; fast mode 40 archive **157,318,364 B**,
encode **21.27 s**, decode **5.85 s**; exact enwik9 SHA-256.
This repository is a working research codebase, not a product fork. The open
research target is **≤110 MB compressed enwik9 with ≤600 s decompression**;
closing the remaining gap requires a materially stronger model or backend. See
`research/` for the complete experiment trail and rejected arms.

---

*Built for the love of bits, tight tables, and the moment a 1 GB file reappears
one byte at a time.*

Copyright (c) 2026 **LABORATORI RAZZULLIX SRL** — <https://laboratorirazzullix.it>

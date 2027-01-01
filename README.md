<div align="center">
  <img src="assets/title.png" alt="Compressonium" width="100%">
</div>

<p align="center">
  <a href="#license"><img src="https://img.shields.io/badge/license-GPL--3.0-blue.svg" alt="License: GPL-3.0"></a>
  <img src="https://img.shields.io/badge/enwik9-123%2C087%2C404%20B-0b7285?style=flat-square" alt="enwik9 archive size">
  <img src="https://img.shields.io/badge/max%20path-587.20%20s%20encode%20%2F%20513.92%20s%20decode-2b8a3e?style=flat-square" alt="Max path full-pipeline timing">
</p>

# Compressonium

**Compression is understanding.** Compressonium is an interpretable compression
research project: a from-scratch testing ground for text transforms, context
mixers, entropy coders, and full-enwik9 engineering. It keeps the experiments,
the benchmark harness, the negative results, and the winning path in one place.

## At a glance

Only the best-ratio and fastest configurations for Max path and Fast path are
shown; full measurements are in
[research/current-baseline.md](research/current-baseline.md). Every row restored
enwik9 byte-exact: SHA-256
`159b85351e5f76e60cbe32e04c677847a9ecba3adc79addab6f4c6c7aa3744bc`.

| Target | Arguments | Compressed size | Encode | Decode | Max RAM (enc / dec) |
|---|---|---:|---:|---:|---:|
| Max path best ratio | `--profile 8` | 123,087,404 B | 587.20 s | 513.92 s | 8.09 / 8.09 GB |
| Max path previous ratio | `--profile 7` | 123,255,132 B | 606.44 s | 548.85 s | 8.03 / 8.03 GB |
| **Max path fastest** | `--splits 2` | 127,316,599 B | 276.04 s | 210.92 s | 17.61 / 15.47 GB |
| **Fast path best ratio** | `--splits 1` | 157,318,364 B | 21.77 s | 5.90 s | 5.36 / 4.52 GB |
| **Fast path fastest** | `--splits 8` | 172,759,280 B | 16.17 s | 5.18 s | 6.41 / 4.21 GB |

Max path arguments are passed to `build/compressonium.neif c`; Fast path
arguments are passed to `build/compressonium c`. Both `--splits` values are
built-in program arguments.

Compressed size excludes decompressor assets. Current Max shipped assets are the
packed NEI9 wrapper with embedded profile 8 helper (**988,432 B**), the helper
dispatch script (**352 B**), and the MCM-packed WRT dictionary (**163,880 B**) =
**1,152,664 B**; the Fast path binary is **1,940,928 B**. Best-ratio Max archive
plus assets is **124,240,068 B**. Max best-ratio RAM is wrapper/helper maxrss in
GB; Max path fastest and Fast path rows use peak process-tree RSS.

**Timing convention.** **Encode** is the complete end-to-end wall time from the
uncompressed **1,000,000,000-byte enwik9 input** to the final
**maximum-compression archive**. It includes every preprocessing, compression,
dictionary, and container step. **Decode** is the complete wall time from the
**maximum-compression archive** back to the restored
**1,000,000,000-byte enwik9 output**; it includes model decompression, inverse
preprocessing, postprocessing, and assembly. Single-stage measurements are
labeled as stage times and never appear as Encode or Decode.

## Host requirements

General build and runtime requirements:

- Linux x86-64; `g++`/`gcc`, `make`, and a C++17-capable wrapper compiler
  (`clang++-17`/`clang++` preferred for the wrapper and max-helper LTO build;
  `NEIF_CXX=...`/`CXX=...` override); `zlib1g-dev`/`libz`;
  `liblzma-dev` and `upx` for the packed max wrapper assets; system
  `liblzma.so.5` at runtime; `python3` for the benchmark harness.
- Max path preprocessing helper: the bundled `cmix_stream` requires AVX2 + FMA
  and glibc >= 2.34; rebuild it from `src/third_party/cmixneif/upstream/` on
  older systems. The current MCM profile 8 helper is built with Clang-17
  full LTO, PGO profile (`mcm-text.profdata`), LLD ICF, `-march=native`, and
  `-fno-stack-protector`; rebuild it with `src/third_party/mcm084/build.sh` on
  another x86-64 host (clang++-17 is preferred; g++ fallback supported).
- Fast path: `build/compressonium` uses libbsc BWT/QLFC with OpenMP.
  `OMP_NUM_THREADS` controls the thread budget; built-in `--splits N` divides
  that budget across workers.
- RAM: the single-stream max path uses roughly the peak workflow RSS listed in
  the table; multi-GB context tables dominate. Leave headroom when choosing
  `N>1`.

## Build and run

```bash
make
make neif
src/third_party/mcm084/build.sh
```

```bash
# Max path, best ratio
./build/compressonium.neif c --profile 8 /path/to/enwik9 archive.neif
./build/compressonium.neif d archive.neif restored.enwik9

# Max path, fastest
./build/compressonium.neif c --splits 2 /path/to/enwik9 archive-fast.neif
./build/compressonium.neif d archive-fast.neif restored-fast.enwik9

# Fast path, best ratio
./build/compressonium c --splits 1 input.bin archive.cmp
./build/compressonium d archive.cmp restored.bin

# Fast path, fastest
./build/compressonium c --splits 8 input.bin archive8.cmp
./build/compressonium d archive8.cmp restored8.bin
```

Run `./build/compressonium.neif --help` or `./build/compressonium --help` for
all other options; full measurements live in `research/current-baseline.md`.

The max wrapper auto-discovers preprocessing assets relative to the current
directory, repository root, or executable directory with no hardcoded home
path. Environment overrides: `COMPRESSONIUM_MCM084`,
`COMPRESSONIUM_CMIX_PRE`, `COMPRESSONIUM_MCM083`, `COMPRESSONIUM_FX2_DICT`,
`COMPRESSONIUM_SPLITS`.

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
        WRT + candC + WRS6 profile 8 stack
                        │
                        ▼
        MCM profile 8 helper — -q12
        13 text contexts + p15 previous-line + word_label + DMC + online number memory
                        │
                        ▼
        WRS6 profile 8 archive → 123,087,404 B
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
payload.

The preprocessing assets (`src/third_party/cmixneif/pre/cmix_stream`, its
dictionary and article-order files) are needed for encoding. Decoding an
existing archive needs only the wrapper, the MCM helper, and the inverse chain.

### 2. MCM profile 8 backend (MCM 0.85)

The transformed combined stream is compressed by the pinned MCM profile 8 helper:

```text
mcm-text -q12 data.bin archive.mcm
```

Current `-q12` profile:

- memory level 12 (multi-GB context hash tables, `MADV_HUGEPAGE` huge pages)
- profile-8 additions:
  - p15 general previous-line context through a 16-weight mixer input: byte at
    the same column of the previous line plus left/right neighbors, last byte,
    and capped column index; profile 7 remains bit-identical and decodable
  - online number-memory fast path folded into the existing Word1 context
    during digit runs (no extra mixer weight) from the decoded WRT stream
- 13 layer-0 context inputs, including Order-4/2/3/5, Bracket, Interval,
  Word-1, Interval-2, Order-1, QzInd1, QzWordSkip, and Order-7
  (plus `Ind0` in the current tuned profile)
- online log-bilinear `word_label` input over the 65,360-word WRT dictionary
  (D=96, 16-word context, AVX2 + low-byte fixed-order fast paths)
- bitwise DMC state graph as an additional mixer input (2^21-node graph,
  decaying fixed-point counts, proportional clone redistribution, prefetch)
- active mixer initialization, deterministic 2^19 direct-mapped four-depth
  word induction cache, and slot-preserving QzW1O2 match-slot pruning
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
- lossless profile 7 speed work: compile-time DMC specialization, fused
  induction-cache lookup/early exit, prefetch, THP, and 64 B mixer layout
- profile 8 speed work: Clang-17 full LTO helper build, cached previous-line
  context slot across byte prefetch, compile-time specialization of the active
  profile-8 bit loop, LLD ICF link, Clang PGO profile, L1 locality for WordLabel
  node-row prefetch, and `-fno-exceptions`/`-fno-unwind-tables` build flags
- profile 7 (`--profile 7`) remains available for legacy archive compatibility;
  profile 8 (`--profile 8`) adds the previous-line and number-memory inputs
- helper built with Clang-17 LTO/PGO, LLD ICF, `-march=native`, and
  `-fno-stack-protector` for the build host

The MCM helper is standalone, deterministic at decode time, has no external
model asset, and does not use a GPU. Its source lives in
`src/third_party/mcm/` (including `WordLabelModel.{h,cpp}` and `DmcModel.hpp`);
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

## How the fast path works

```text
input
        │
        ▼
mode selection
wiki-like → mode 40 | record-like → mode 3 | otherwise → mode 2
        │
        ▼
reversible fast-path transforms (mode 40)
page-ID delta · extended title echo · link-relation coding
title-word echo · numeric tokenizer · XML header tokenization
        │
        ▼
libbsc BWT → QLFC
huge-page buffers · AVX2/memchr scanners · reused 1 GB buffers
BWT 16-thread cap · QLFC block count capped at thread count
        │
        ▼
fast archive: CMP3 (N=1) or CMP4 container (--splits N)
```

### 1. Mode selection and reversible transforms

`build/compressonium` is the fast multi-mode binary. For wiki-like input it
selects mode 40. Mode 40 applies reversible page-ID delta coding, extended title
echo with disambiguation-base markers, normalized link-relation coding,
title-word echo for alphabetic title words length >=4 with exact/lower/Title/UPPER
variants, numeric tokenization (URL tokens are disabled after full-enwik9
ablation: deleting them improved both archive and speed), and reversible XML
header tokenization. Record-like input selects mode 3 with record filtering;
other input selects mode 2 raw. The transforms invert in reverse order during
decode; page-ID decode reserves the exact output size before expansion.

### 2. libbsc BWT/QLFC backend

The transformed stream feeds libbsc BWT/QLFC. Large allocations use 2 MiB-aligned
`MADV_HUGEPAGE` memory; marker/title/link scanners use AVX2/memchr acceleration;
transform buffers are reused to avoid repeated 1 GB allocations and page faults;
decode writes directly into destination spans. BWT uses the tuned 16-thread cap,
and QLFC block count is capped at the thread count for block/ratio balance.
`OMP_NUM_THREADS` controls the fast-path thread budget.

### 3. Built-in chunk mode (`--splits N`)

`--splits N` is built into `build/compressonium` (N=1..64). N=1 emits the
single-chunk CMP3 archive. N>1 splits the input into N equal chunks, runs N
worker processes with the thread budget divided across them, and writes one
CMP4 container; decoding reads N from the archive. On full enwik9 the current
fast path spans **157,318,364 bytes** (21.77 s encode / 5.90 s decode,
`--splits 1`) down to **172,759,280 bytes** (16.17 s / 5.18 s, `--splits 8`).
It is intentionally separate from the max path; do not compare its ratio to the
max path without noting the time budget difference.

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
  Profile-7 DMC state-graph mechanism is ported from the hook/ocamyd and
  paq8px lineage in `src/third_party/mcm/DmcModel.hpp`.
- **word_label model** — adapted from zmix 1.0 by James Byrne (GPL-3.0-or-later),
  with log-bilinear/hierarchical-softmax ideas from Mnih & Hinton and Morin &
  Bengio; ported to Compressonium's 65,360-word WRT geometry in
  `src/third_party/mcm/WordLabelModel.{h,cpp}`. Profiles 6 and 7 additionally
  use our active-weight initialization and deterministic induction cache; profile
  7 uses the upgraded V3 cache geometry.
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

---

*Built for the love of bits, tight tables, and the moment a 1 GB file reappears
one byte at a time.*

Copyright (c) 2026 **LABORATORI RAZZULLIX SRL** — <https://laboratorirazzullix.it>

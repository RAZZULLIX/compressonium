<div align="center">
  <img src="assets/title.png" alt="Compressonium" width="100%">
</div>

<p align="center">
  <a href="#license"><img src="https://img.shields.io/badge/license-GPL--3.0--or--later-blue.svg" alt="License: GPL-3.0-or-later"></a>
  <img src="https://img.shields.io/badge/enwik9-129%2C480%2C905%20B-0b7285?style=flat-square" alt="enwik9 archive size">
  <img src="https://img.shields.io/badge/ratio-12.95%25-0b7285?style=flat-square" alt="Archive ratio">
  <img src="https://img.shields.io/badge/decode-484.11%20s-2b8a3e?style=flat-square" alt="Decode time">
  <img src="https://img.shields.io/badge/round--trip-SHA--256%20exact-2b8a3e?style=flat-square" alt="Exact round trip">
</p>

# Compressonium

**Compression is understanding.** Compressonium is an interpretable compression
research project: a from-scratch testing ground for text transforms, context
mixers, entropy coders, and full-enwik9 engineering. It keeps the experiments,
the benchmark harness, the negative results, and the winning production path in
the same repository.

The current maximum-compression path defaults to a **single unsplit MCM stream**
and turns the 1,000,000,000-byte `enwik9` benchmark into a
**129,480,905-byte archive** — **12.95%** of the input, or about **1.04 bits per
byte**. The single-stream MCM core decodes **byte-exactly in 484.11 s (8:04)**
with transparent huge pages on the reference machine. The locked two-stream
baseline (`3b220e3`) was 131,202,289 bytes with a 350.10 s full-pipeline decode.
The fast path is a different animal: **160,759,570 bytes**, compressed in
**38.58 s**, decompressed in **12.86 s**.

> This repository is a working research codebase, not a product fork. The
> benchmark target that drove the work — **≤110 MB archive and ≤600 s decode**
> — is still open; the current plateau is documented honestly below.

## At a glance

| Route | Archive | Decompressor assets | Archive + assets | Encode | Decode | Exact |
|---|---:|---:|---:|---:|---:|---|
| **Max (default, split 1)** — `compressonium.neif` | **129,480,905 B** | 955,084 B | **130,435,989 B** | 622.87 s* | **484.11 s*** | yes |
| **Max baseline (split 2)** — `3b220e3` | 131,202,289 B | 299,988 B | 131,502,277 B | 455.96 s | 350.10 s | yes |
| **Fast** — `compressonium c` | **160,759,570 B** | 791,935 B | **161,551,505 B** | 38.58 s | **12.86 s** | yes |

\* Default single-stream max path: archive and full-stream round-trip are exact;
Encode is the MCM-stage measurement before huge-page integration, and Decode is
the MCM-stage measurement with huge pages (`MADV_HUGEPAGE`). The NEIF wrapper's
preprocessing and inverse-chain add wall time on top of the MCM stage. The
split-2 baseline row is the committed full-pipeline reference (`3b220e3`).

Reference measurements: AMD Ryzen 9 5950X, 32 logical CPUs (16 physical cores), 125 GB RAM, Linux x86-64.

> **2026-12-25 extension:** the max backend now defaults to **split 1** (single
> core, best compression) and accepts an optional encoder-side `--splits N`
> argument (the decoder reads `N` from the archive). MCM's multi-GB hash tables
> now request transparent huge pages (`mmap` + `MADV_HUGEPAGE`). The baseline
> measurements above remain the `3b220e3` reference; see the split and huge-page
> tables below.

| Metric | Baseline split-2 max path (`enwik9`) |
|---|---:|
| Archive SHA-256 | `7ef1e4f00964c81d39a57511d054d27bff848ac96f99977f2baa88f17587ecc4` |
| Input / restored SHA-256 | `159b85351e5f76e60cbe32e04c677847a9ecba3adc79addab6f4c6c7aa3744bc` |
| Compressed ratio | 13.1202% (1.0496 bits/byte) |
| Total ratio incl. decompressor assets | 13.1502% (1.0520 bits/byte) |
| Encode throughput | 2.19 MB/s |
| Decode throughput | 2.86 MB/s |
| Peak RSS | 6.30 GB per MCM helper; two concurrent helpers ≈12.6 GB |
| CPU usage | 2 cores peak (two parallel MCM helpers); 1 core during preprocessing/inverse |

## How the max path works

```
enwik9 (1,000,000,000 B)
        │
        ▼
┌───────────────────────────────────────────────┐
│ cmix_stream -e   (NEIF_STOP_READY=1)          │
│ top-6 cmix-neif preprocessing                 │
│  census → split4 → article order → PHDA9 → …  │
└───────────────────────────────────────────────┘
        │
        ├── .ready4cmix                  797,096,359 B
        ├── neif_side_censblockp              123,420 B
        └── neif_side_censblock             9,280,775 B
                        │
                        ▼
              concatenate → 806,500,554 B
                        │
                        ▼  split 50 / 50
        ┌──────────────┴──────────────┐
        │                             │
        ▼                             ▼
 MCM 0.84 helper 0            MCM 0.84 helper 1
 -x11, 403,250,277 B in       -x11, 403,250,277 B in
 68,582,480 B out             62,619,777 B out
        │                             │
        └──────────────┬──────────────┘
                       ▼
       NEIF container: 131,202,289 B
```

### 1. NEIF preprocessing

`src/compressonium_neif.cpp` runs the cmix-neif top-6 preprocessing pipeline
with `NEIF_STOP_READY=1`, stopping before the internal cmix backend. The wrapper
copies the compressor-side dictionary and article-order files into a temporary
directory and runs the preprocessing chain:

1. census preprocess (`census_file_enc`)
2. split into intro / main / coda (`split4Comp`)
3. comment-index transform (`cmtidx_inplace_enc`)
4. article reorder (`reorder`)
5. edit-comment form normalization (`comment_form::Kodiere`)
6. census template split (`census_block::Zerlege`) into two side blocks
7. PHDA9 preprocessing (`phda9_prepr`)
8. concatenate main/intro/coda → `.ready4cmix`
9. ISBN packing (`isbn_check::Pack`)

The wrapper then concatenates the ready stream and the two census side blocks:

| Stream | Bytes |
|---|---:|
| `.ready4cmix` | 797,096,359 |
| `neif_side_censblockp` | 123,420 |
| `neif_side_censblock` | 9,280,775 |
| **Combined input to MCM** | **806,500,554** |

The compressor-side preprocessing assets are `src/third_party/cmixneif/pre/cmix_stream`
(566,312 B), `.dict` (520,804 B), and `.new_article_order` (40,694 B). They are
not needed to decompress an archive.

### 2. Split MCM 0.84 backend

The combined stream is split into `N` equal contiguous chunks and compressed by
`N` parallel MCM 0.84 helpers using the max profile:

```text
mcm-text -x11 data.bin archive.mcm
```

The encoder selects `N` with `--splits N` or `COMPRESSONIUM_SPLITS`. The
default is **`N=1`** — one stream, single core, best compression. Higher split
counts are optional speed/RAM tradeoffs. **Decoding has no split option:** the
payload stores the stream count and each stream length, and the decoder
launches exactly that many helpers. Existing two-stream archives decode
unchanged.

`-x11` selects the max context-mixing profile with memory level 11 (~4 GB hash
table plus model state; measured helper RSS ≈6.3 GB). The text profile uses 13
layer-0 context inputs:

| Inputs |
|---|
| Order-4, Order-2, **Bracket**, Interval, Order-3, Order-5 |
| Word-1, Interval-2, Order-0, Order-1 |
| Sparse-2, Sparse-3, Sparse-4 |

The **Bracket** model is Compressonium's FLZ-inspired tabular line/column and
above-byte context, gated to tabular lines (`src/third_party/mcm/BracketModel.hpp`).
The backend also uses MCM's match model (order 7), LZP (minimum length 12), an
automatic dictionary filter, a single mixer, SSE calibration, and a range coder.

More splits buy parallel speed at the cost of RAM and a slightly larger archive.
Each helper needs about 6.3 GB RSS: 2 splits ≈12.6 GB, 4 splits ≈25.2 GB,
8 splits ≈50.4 GB. The encoder validates `1 ≤ N ≤ 64`; only use values that fit
your RAM. Splits are contiguous byte ranges, so split 2 is exactly the original
50/50 layout.

#### Transparent huge pages

`src/third_party/mcm/Memory.cpp` allocates the context and match hash tables
with `mmap` and requests `MADV_HUGEPAGE` (2 MiB transparent huge pages). MCM
performs random per-bit hash lookups; replacing 4 KiB pages with 2 MiB pages
cuts TLB misses and minor-fault overhead without changing the bitstream.

| Workload | 4 KiB pages | `MADV_HUGEPAGE` | Exact |
|---|---:|---:|---|
| 16 MiB combined-stream slice | 19.44 s | **11.59 s** | yes |
| 64 MiB combined-stream slice | 55.60 s | **42.43 s** | yes |
| Full 806,500,554 B combined stream, 1 core | 605.39 s (10:05) | **484.11 s (8:04)** | yes |

Peak RSS is unchanged (~6.33 GB for one helper). The full-stream row used the
transparent-hugepage path via `glibc.malloc.hugetlb=1` on the baseline helper;
the slice rows were measured with the rebuilt source (`mmap` + `MADV_HUGEPAGE`)
and no environment tunable.

#### Split scaling — fixed 64 MiB slice

Input slice: 67,108,864 bytes from the production combined stream. All rows
round-trip byte-exactly. Times are wall seconds for the MCM payload only
(including its small split header); RSS is the sum of helper RSS estimates.

| Splits `N` | MCM payload | Ratio vs slice | Encode | Decode | Helper RSS |
|---:|---:|---:|---:|---:|---:|
| 1 | 12,322,055 B | 18.361% | 42.22 s | 41.02 s | 6.3 GB |
| 2 | 12,612,570 B | 18.794% | 23.38 s | 23.07 s | 12.6 GB |
| 4 | 12,932,428 B | 19.271% | 15.14 s | 14.76 s | 25.2 GB |
| 8 | 13,334,829 B | 19.870% | 16.51 s | 12.34 s | 50.4 GB |

#### Full enwik9 combined stream

The combined stream is 806,500,554 bytes; adding the 12-byte `NEIF` prefix
gives the full archive size. `n=4` and `n=8` were measured end-to-end at the
MCM layer on the full combined stream with the rebuilt helper; the combined
stream matched byte-for-byte after decode.

| Splits `N` | MCM payload | NEIF archive | Ratio vs enwik9 | MCM encode | MCM decode | Helper RSS |
|---:|---:|---:|---:|---:|---:|---:|
| 1 | 129,480,893 B | 129,480,905 B | 12.948% | 622.87 s* | 484.11 s* | 6.3 GB |
| 2 | 131,202,277 B | **131,202,289 B** | **13.120%** | 455.96 s† | 350.10 s† | 12.6 GB |
| 4 | 133,242,039 B | 133,242,051 B | 13.324% | 149.20 s | 145.55 s | 25.2 GB |
| 8 | 135,531,044 B | 135,531,056 B | 13.553% | 89.65 s | 84.69 s | 50.4 GB |

\* Single-stream full-stream values from the single-core baseline/THP tests.
† Split-2 row is the committed baseline full pipeline (preprocessing and
inverse chain included); its MCM payload size is the sum of its two streams.
For splits 4/8, add the NEIF preprocessing and inverse-chain time to obtain the
full pipeline wall time. All rows preserve the exact enwik9 content: split 2
was verified end-to-end on enwik9, and splits 1/4/8 round-tripped the full
combined stream exactly (plus 64 MiB slice verification for all four splits).

### 3. Container and inverse chain

The archive format is a compact `NEIF` container:

| Field | Size | Value in baseline |
|---|---:|---:|
| Magic `NEIF` | 4 B | `NEIF` |
| `side_len` (u64 LE) | 8 B | 9,404,195 |
| `n` streams (u32 LE) | 4 B | 2 (general: 1..64) |
| MCM archive length 0 (u64 LE) | 8 B | 68,582,480 |
| MCM archive length 1 (u64 LE) | 8 B | 62,619,777 |
| … n archive lengths | 8 B each | one per stream |
| MCM archive 0 | 68,582,480 B | |
| MCM archive 1 | 62,619,777 B | |
| **Total** | **131,202,289 B** | |

Decode reads `N` from the payload, runs `N` MCM helpers in parallel,
concatenates the recovered 806,500,554-byte stream, splits off the two side
blocks, and reverses the preprocessing chain:

```text
MCM decode ×N
  → ISBN unpack (isbn_check::UnpackFile)
  → split4Decomp
  → phda9_resto
  → census_block::Setze
  → comment_form::Dekodiere
  → article sort
  → cmtidx_inplace
  → cat3 (intro + main + coda)
  → census_file → enwik9
```

### Fast path (`compressonium c`)

The default non-NEIF binary is a fast multi-mode compressor built from the same
codebase. It auto-selects a path for the input and ships with optimized BWT/QLFC,
dictionary/WRT, record-filter, PPMd, context-mixing, and related modes. Its
current full-enwik9 result is **160,759,570 B archive / 161,551,505 B total**,
with **38.58 s encode** (25.92 MB/s) and **12.86 s decode** (77.76 MB/s), peak
RSS 7.47 / 4.94 GB, exact SHA-256. The fast path is intentionally separate from
the max research branch; do not compare its ratio to the NEIF path without
noting the time budget difference.

## Benchmarking

All full-run numbers in this README were measured with the included harness:

```bash
python3 scripts/bench_full_enwik9.py \
  --mode neif \
  --binary build/compressonium.neif \
  --splits 4 \
  /path/to/enwik9 \
  --archive /tmp/compressonium.neif \
  --restored /tmp/enwik9.out
```

The harness reports compressed bytes, wall time, throughput, peak RSS, and
verifies the restored file's SHA-256 against the input. The reference input is
the standard LTCB `enwik9` file (1,000,000,000 bytes; SHA-256
`159b85351e5f76e60cbe32e04c677847a9ecba3adc79addab6f4c6c7aa3744bc`). Benchmark data is
not redistributed in this repository.

Minimum host requirements for the reference measurements:

- Linux x86-64. The bundled `cmix_stream` helper was built with
  `-march=x86-64-v3 -mtune=znver2` and requires **AVX2 + FMA** and
  **glibc ≥ 2.34**; on older CPUs or distros rebuild it from
  `src/third_party/cmixneif/upstream/` with this machine's tools/flags.
  The bundled MCM 0.84 helper is a static generic x86-64 binary; the legacy
  MCM 0.83 helper is dynamically linked and may need rebuilding on older
  distros from `src/third_party/mcm083/upstream/`.
- RAM: about 6.3 GB per MCM helper — 16 GB for split 2, 32 GB for split 4,
  64 GB for split 8 (recommended with headroom)
- `g++`/`gcc` and `make`; `make neif` uses `clang++` if present and falls back
  to `g++` (override with `NEIF_CXX=...`); `make` builds for the host CPU
  (`-march=native`)
- `upx` is optional; builds leave binaries uncompressed if it is absent
- `python3` for the benchmark harness

## Repository map

```text
src/
  compressonium.cpp          fast multi-mode compressor + CLI
  compressonium_max.cpp      max wrapper (idfields + wiki echo + MCM 0.84)
  compressonium_neif.cpp     max NEIF wrapper (preprocessing + MCM + inverse)
  mcm084_par.hpp             split-count MCM 0.84 helper runner + decoder
  repo_paths.hpp             portable bundled-binary/asset lookup
  bwt_codec.hpp, range_codec.hpp, filters.hpp, ...
  third_party/
    cmixneif/                cmix-neif preprocessing headers + NEIF assets
    fx2wrt/                  fx2-cmix WRT/dictionary preprocessor
    census/                  census transform from the cmix-neif lineage
    libbsc/                  libbsc + libsais + libcubwt (Apache-2.0)
    mcm/                     MCM 0.84 source with Compressonium modifications
    mcm083/, mcm084/         pinned MCM helpers and GPL notices
    super_fast_sort/         MIT uint32 sorter used by preprocessing
research/
  bandit-search-doctrine.md  the project's search discipline
  experiment-log.tsv         every arm, result, and kill/keep decision
  baselines/                 fixed-slice kernels and reference implementations
  harness/                   build / score / verify harness
  v11-combined.cpp           cross-pollinated BWT/MTF/range research candidate
scripts/
  bench_full_enwik9.py       full-corpus benchmark + SHA-256 + RSS reporter
  split_stream.cpp           standalone split encode/decode utility
Makefile                     fast / max / NEIF builds (portable, optional UPX)
NOTICE                       project copyright notice
THIRD_PARTY_NOTICES.md       complete attribution and license inventory
```

## Build

```bash
# Fast path (default multi-mode binary)
make

# Max NEIF wrapper (uses clang++ if available; force g++ with NEIF_CXX=g++)
make neif

# Minimal max binary for the legacy CMP3/MCM 0.84 route
make max

# Release-packed fast binary (UPX used when available)
make release

# Rebuild the pinned MCM 0.84 helper from source (optional UPX)
src/third_party/mcm084/build.sh

# Standalone split utility for split benchmarks
g++ -O3 -std=c++17 -pthread -Isrc scripts/split_stream.cpp -o build/split_stream
```

Build outputs go under `build/` (ignored by git). The `neif` target uses the
prebuilt `src/third_party/cmixneif/pre/cmix_stream` processor and the pinned
`src/third_party/mcm084/mcm-text` helper. `make test` generates its own
256 KiB text fixture and verifies an exact fast-path round trip. Helper and
asset lookup is relative to the current directory or executable; no developer
home path is hardcoded.

Portability check: a clean copy built with the `g++` fallback wrapper decoded
the existing 131,202,289 B NEIF archive to the exact 1,000,000,000 B enwik9
SHA-256 in **4:46.76** (rebuilt helper, ~6.31 GB RSS). `scripts/split_stream.cpp`
round-tripped splits 1 and 2 from a different working directory with no
environment overrides.

### Run

```bash
# Fast path
./build/compressonium c input.bin archive.cmp
./build/compressonium d archive.cmp restored.bin

# Max NEIF path (default splits = 1, best compression)
./build/compressonium.neif c /path/to/enwik9 archive.neif
./build/compressonium.neif d archive.neif restored.enwik9

# Explicit encoder split count (decoder reads N from the archive)
./build/compressonium.neif c --splits 1 /path/to/enwik9 archive-1.neif
./build/compressonium.neif c --splits 4 /path/to/enwik9 archive-4.neif
./build/compressonium.neif d archive-4.neif restored.enwik9
# COMPRESSONIUM_SPLITS=8 can also set the encode default

sha256sum /path/to/enwik9 restored.enwik9
cmp /path/to/enwik9 restored.enwik9
```

The NEIF wrapper auto-discovers its preprocessor assets relative to the current
directory, repository root, or executable directory (`src/third_party/cmixneif/pre/`,
`src/third_party/mcm084/mcm-text`) with no hardcoded home path. Environment
overrides are available for custom deployments: `COMPRESSONIUM_MCM084`,
`COMPRESSONIUM_CMIX_PRE`, `COMPRESSONIUM_MCM083`, `COMPRESSONIUM_FX2_DICT`, and
encode-side `COMPRESSONIUM_SPLITS`.

## How we got here

Compressonium started as a deliberately narrow benchmark question: *what is the
smallest exact enwik9 archive we can produce while keeping decompression under
ten minutes?* It grew into an interpretable engineering log — versions are
tagged, negative results stay in the repository, and every accepted idea had to
survive a fixed-slice gate before a full-corpus run.

The route, in order:

1. **v0.1–v0.4: establish the baseline.** A BWT path, a record filter, a context
   coder, and a libbsc QLFC backend gave a working measurement loop and the
   first exact-round-trip discipline.
2. **v0.5–v1.4: build the feature suite and the fast path.** Logistic mixing,
   MTF/RLE, PPMd, and MCM 0.84 modes were integrated behind one CLI. The
   `compressonium c` fast path settled at 160.76 MB full enwik9 with exact
   SHA-256.
3. **v1.5–v2.2: learn that preprocessing is a first-class model.** fx2 WRT,
   the cmix-neif WRT dictionary, numeric/URL and census number rules, and
   revision-field prediction steadily moved the max path from 157 MB toward
   156 MB while teaching the project where byte-domain context helps and where
   it fights the transform.
4. **v2.3–v2.6: make context mixing practical.** MCM 0.83 max mode, then MCM
   0.84 with two parallel streams, cut the archive from 144.9 MB to 140.1 MB
   while staying below 600 s decode. The 80/20 split trade-off was measured and
   rejected in favor of 50/50.
5. **v2.7–v2.7.1: NEIF and the big drop.** Feeding the top-6 cmix-neif
   preprocessing stream (797 MB ready + census sides) into two parallel MCM
   0.84 helpers delivered **131.24 MB** at **379.52 s** decode, later UPX-packed.
6. **Commit `5b63cb8`: FLZ-inspired tabular modeling.** A line/column/above-byte
   context gated to tabular lines improved MCM's Bracket model and brought the
   baseline to **131,202,289 B**. A performance pass brought decode to
   **350.10 s**.
7. **Research beyond the baseline.** The repository's bandit-search doctrine
   (`research/bandit-search-doctrine.md`) and experiment log record the arms
   that did *not* unseat the baseline: full-prep9 under MCM, the GLN2 two-layer
   mixer (a slice win that regressed on full enwik9), PPMd/page additions that
   exceeded the 600 s budget at two streams, and a combined v11 BWT/MTF/range
   coder (168.0 MB, exact but slower and larger than MCM). These are preserved
   as evidence, not hidden.

### Selected milestones

| Tag / commit | Milestone | Full enwik9 archive | Decode |
|---|---|---:|---:|
| `compressonium-v1.4-v3-winners` | Feature-suite fast path | 160,759,570 B | 14.37 s |
| `compressonium-v1.5-fx2-wrt` | fx2-cmix WRT preprocessing | 157,387,238 B | 54.08 s |
| `compressonium-v1.6-neif-wrt` | cmix-neif WRT preprocessor | 157,233,636 B | 38.11 s |
| `compressonium-v1.8-numeric-url` | Numeric/URL transform | 156,994,584 B | 35.74 s |
| `compressonium-v2.0-census-rules` | Census number rules | 156,541,468 B | 44.21 s |
| `compressonium-v2.2-idfields` | Revision-field prediction | 156,034,494 B | 48.68 s |
| `compressonium-v2.3-mcm083` | MCM 0.83 max backend | 144,855,306 B | 467.99 s |
| `compressonium-v2.4-top44-fields` | Top-44 fields + wiki echo + MCM 0.83 | 143,517,952 B | 470.83 s |
| `compressonium-v2.5-mcm084par2` | Two-stream MCM 0.84 | 140,878,802 B | 358.22 s |
| `compressonium-v2.6-mcm084-8020` | 80/20 split experiment | 140,145,244 B | 555.38 s |
| `compressonium-v2.7-neif` | Top-6 NEIF + 50/50 MCM 0.84 | 131,241,269 B | 385.82 s |
| `compressonium-v2.7.1-neif-upx` | UPX-packed NEIF wrapper | 131,241,269 B | 379.52 s |
| `5b63cb8` | FLZ-inspired BracketModel | **131,202,289 B** | **350.10 s** |
| `3b220e3` | Current baseline (research log head) | **131,202,289 B** | **350.10 s** |

The full decision trail — including failed arms, fixed-slice scores, RSS, and
why each arm was killed or kept — lives in
[`research/experiment-log.tsv`](research/experiment-log.tsv). The methodology is
in [`research/bandit-search-doctrine.md`](research/bandit-search-doctrine.md).

## Design notes

- **Exactness is non-negotiable.** Every accepted codec arm is round-trip
  checked on fixed slices; full-corpus runs verify the enwik9 SHA-256 and size.
- **Deterministic by construction.** The max path is standard C++ with
  reproducible preprocessing and no external network or model dependency at
  decode time.
- **Interpretability over magic.** The architecture is deliberately decomposed
  into preprocessing, context inputs, mixer, entropy coder, and inverse chain,
  so each change can be measured independently.
- **Hardware-aware, not hardware-exotic.** The baseline uses two ordinary CPU
  cores and about 12.6 GB total RSS for both MCM helpers. It does not require a
  GPU, a cluster, or a downloaded model.

## License and third-party attribution

Copyright (c) 2026 **LABORATORI RAZZULLIX** — <https://laboratorirazzullix.it>.

Compressonium is distributed under the **GNU General Public License v3.0 or
later** (GPL-3.0-or-later; see [`LICENSE`](LICENSE) and [`NOTICE`](NOTICE)). This is required by the
GPL-3.0 components it builds on, principally MCM and the cmix-neif/fx2-cmix
preprocessing lineage; inherited files marked GPL-3.0-only remain under their
original terms.

A complete inventory — component, author, license, source location, and
modifications — is in [`THIRD_PARTY_NOTICES.md`](THIRD_PARTY_NOTICES.md).
Highlights:

- **MCM / MCM 0.83 / MCM 0.84** — Mathieu Chartier, Google Inc. — GPL-3.0-or-later.
  Source for the modified MCM 0.84 tree is in `src/third_party/mcm/`; the
  Compressonium additions include `BracketModel.hpp`, detector adjustments, and
  the max-profile wiring. Corresponding MCM 0.83 source is included under
  `src/third_party/mcm083/upstream/`.
- **cmix-neif 2.0 and lineage** — Marcus Wölk; derived from cmix-lex
  (Ibrahim Marcouch), fx2-cmix (Kaido Orav, Byron Knoll), cmix (Byron Knoll),
  STARLIT (Artemiy Margaritov), phda9 (Alexander Rhatushnyak), and paq8 family
  work — GPL-3.0-or-later / GPL-3.0. Preprocessing headers and assets are in
  `src/third_party/cmixneif/`; the complete source snapshot, build files, and
  linker inputs corresponding to the prebuilt `cmix_stream` helper are included
  under `src/third_party/cmixneif/upstream/`.
- **fx2 WRT preprocessor and dictionary** — derived from paq8l, paq8hp12any,
  paq8px and the fx2-cmix/fx2-cmix-transformer lineage — GPL-3.0, in
  `src/third_party/fx2wrt/`.
- **libbsc / libsais / libcubwt** — Ilya Grebnov and contributors — Apache-2.0,
  with license texts in `src/third_party/libbsc/`.
- **super_fast_sort** — MIT, Copyright (c) 2026 LABORATORI RAZZULLIX (https://laboratorirazzullix.it), in
  `src/third_party/super_fast_sort/`.

`enwik9` and the Wikipedia text it contains are external benchmark data:
Wikipedia content is available under CC BY-SA / GFDL; the LTCB/Hutter Prize
distribution supplies the benchmark file. No benchmark text is redistributed
here.

## Status

**Baseline locked:** `3b220e3f2a` — archive **131,202,289 B**, decode
**350.10 s**, exact SHA-256, **131,502,277 B** including decompressor assets.

**2026-12-25 extension:** default split 1 (single core, best compression),
optional encoder-side `--splits N`, archive-driven decoding, portable
helper/asset lookup and compiler fallback, and `MADV_HUGEPAGE`-backed MCM
tables. The rebuilt MCM 0.84 helper is statically linked, **795,440 B**
(SHA-256 `9f1f5f0d725ed10e3a4576af12356aa3e7612580192a89bc17a1a040367b0619`);
the archive bitstream and existing split-2 archives remain compatible with
the locked baseline. A `g++` fallback build of the NEIF wrapper decodes the locked
archive exact, and all split counts 1/2/4/8 round-trip byte-exactly on fixed
slices (4/8 also on the full 806,500,554 B combined stream).

**Open research target:** ≤110 MB compressed enwik9 with ≤600 s decompression.
The current plateau is honest: MCM + NEIF preprocessing is a strong, fast,
interpretable max path, but closing the remaining ~21 MB requires a materially
stronger model or backend rather than another small filter. The experiment log
is the map for that next climb.

---

*Built for the love of bits, exact hashes, and the moment a 1 GB file reappears
one byte at a time.*

Copyright (c) 2026 **LABORATORI RAZZULLIX** — <https://laboratorirazzullix.it>

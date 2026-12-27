<div align="center">
  <img src="assets/title.png" alt="Compressonium" width="100%">
</div>

<p align="center">
  <a href="#license"><img src="https://img.shields.io/badge/license-GPL--3.0--or--later-blue.svg" alt="License: GPL-3.0-or-later"></a>
  <img src="https://img.shields.io/badge/enwik9-127%2C721%2C567%20B-0b7285?style=flat-square" alt="enwik9 archive size">
  <img src="https://img.shields.io/badge/ratio-12.772%25-0b7285?style=flat-square" alt="Archive ratio">
  <img src="https://img.shields.io/badge/max%20path-487.59%20s%20encode%20%2F%20409.96%20s%20decode-2b8a3e?style=flat-square" alt="Max path full-pipeline timing">
  <img src="https://img.shields.io/badge/fast%20path%20N%3D1-34.83%20s%20encode%20%2F%2012.08%20s%20decode-2b8a3e?style=flat-square" alt="Fast path timing">
</p>

# Compressonium

**Compression is understanding.** Compressonium is an interpretable compression
research project: a from-scratch testing ground for text transforms, context
mixers, entropy coders, and full-enwik9 engineering. It keeps the experiments,
the benchmark harness, the negative results, and the winning production path in
the same repository.

The current maximum-compression path defaults to a **single unsplit MCM stream**
with the Qz v2 text profile (Order7 text slot, LZP minimum 28, dictionary
minimum word length 2, 64 one-byte code words), memory level 12, SSE blend 8,
and encode-side bit prefetching. It turns the 1,000,000,000-byte `enwik9`
benchmark into a
**127,721,567-byte archive** — **12.772%** of the input, or about **1.0217 bits per
byte**. On the local reference machine the full pipeline encodes in **487.59 s**
and decodes in **409.96 s**, restoring enwik9 byte-exact. Decompressor program
sizes are listed separately below.

The fast path spans **160,759,570 bytes** (34.83 s encode / 12.08 s decode with
one chunk) down to **176,459,448 bytes** (15.89 s / 4.82 s with eight parallel
chunks) on the full 1,000,000,000-byte input.

Optional split, communicating-split, and WRT payload formats remain supported by
the wrapper for experiments; they are not part of the current default baseline
and are not carried in the latest-version tables below.

> This repository is a working research codebase, not a product fork. The
> benchmark target that drove the work — **≤110 MB archive and ≤600 s decode**
> — is still open; the current plateau is documented honestly below.

## Timing convention

From now on, **Encode** and **Decode** in this repository mean the complete
end-to-end wall-clock time:

- **Encode** — time from the uncompressed **1,000,000,000-byte enwik9 input** to
  the final **maximum-compression archive**. This includes every preprocessing,
  compression, dictionary, and container/wrapper step.
- **Decode** — time from the **maximum-compression archive** back to the
  restored **1,000,000,000-byte enwik9 output**. This includes every model
  decompression, inverse preprocessing, postprocessing, and assembly step.

Partial timings — preprocessing only, MCM helper stage only, inverse chain
only, postprocess only, or any other single stage — are **not** Encode or
Decode and must be labeled explicitly as a stage time. Every Encode/Decode
number in the tables below follows this full-pipeline definition.

## At a glance

Latest full-enwik9 measurements on the current build, 1,000,000,000 bytes each,
ordered by compressed size with the smallest (best) first. All decodes restore
enwik9 byte-exact.

| Configuration | Compressed size | Encode | Decode | Max RAM |
|---|---:|---:|---:|---:|
| **Max — `N=1` default** (single stream, Qz v2 profile) | **127,721,567 B** | **487.59 s** | **409.96 s** | **9.63 GB** |
| Max — `N=4` (`--splits 4`) | 128,670,916 B | 380.18 s | 278.57 s | 50.18 GB |
| Max — `N=2` (`--splits 2`) | 129,186,630 B | 349.85 s | 261.58 s | 17.14 GB |
| Max — `N=8` (`--splits 8`) | 129,197,217 B | 379.95 s | 299.74 s | 66.37 GB |
| Fast — `N=1` | 160,759,570 B | 34.83 s | 12.08 s | 7.65 GB |
| Fast — `N=2` | 165,806,798 B | 24.15 s | 8.07 s | 7.66 GB |
| Fast — `N=4` | 171,054,426 B | 18.70 s | 5.85 s | 7.68 GB |
| Fast — `N=8` | 176,459,448 B | 15.89 s | 4.82 s | 7.70 GB |

Compressed size excludes decompressor program files. For anyone adding
program size manually: the Max path needs the NEIF wrapper (221,844 B) plus
MCM helper (859,896 B) = **1,081,740 B** (plus the optional 229,709 B WRT
dictionary when `--wrt` is used); the Fast path binary is **1,743,048 B**.
Max RAM is the peak total workflow RSS (wrapper plus workers); the current Max
default row's helper process peak is 7.81 GB. Max `N=1` is the default single
stream; Max `N>1` uses the
communicating split payload selected with `--splits N` (the decoder reads the
layout from the archive). Fast-path rows are exact full-enwik9 runs of
`build/compressonium` with external chunk splits: `N` parallel workers,
`OMP_NUM_THREADS = 32 / N`, total thread budget 32; the fast path has no split
container or CLI switch yet, so these are external chunk splits. All timings
were measured locally on the reference machine: AMD Ryzen 9 5950X, 32 logical
CPUs (16 physical cores), 125 GB RAM, Linux x86-64. Restored enwik9 SHA-256:
`159b85351e5f76e60cbe32e04c677847a9ecba3adc79addab6f4c6c7aa3744bc`.

The optional WRT path (`--wrt`) encodes the combined stream through the fx2 WRT
transform and the Qz `bodyenc_qz`/`bodydec_qz` helper modes (`WRS2` payload).
It produces a smaller archive than the default but adds a WRT inverse pass to
decode; it remains opt-in and is tracked separately in
`research/core-baselines.md`.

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
                        ▼  split into N contiguous streams (default N=1)
        ┌──────────────┴──────────────┐
        │                             │
        ▼                             ▼
 MCM 0.84 helper 0 ...       MCM 0.84 helper N-1 ...
 -q12 max profile             -q12 max profile
        │                             │
        └──────────────┬──────────────┘
                       ▼
   NEIF container, default N=1: 127,721,567 B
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

The wrapper then concatenates the ready stream and the two census side blocks
into the MCM input stream. The compressor-side preprocessing assets
(`src/third_party/cmixneif/pre/cmix_stream`, `.dict`, `.new_article_order`)
are not needed to decompress an archive.

### 2. MCM 0.84 backend

The combined stream is split into `N` equal contiguous chunks and compressed by
`N` parallel MCM 0.84 helpers using the Qz max profile:

```text
mcm-text -q12 data.bin archive.mcm
```

The encoder selects `N` with `--splits N` or `COMPRESSONIUM_SPLITS`. The
default is **`N=1`** — one stream, single core, best compression. Higher split
counts are optional speed/RAM tradeoffs. **Decoding has no split option:** the
payload stores the stream count and each stream length, and the decoder
launches that many helpers. Existing two-stream archives decode
unchanged.

For `N > 1`, the default encode path uses the **communicating split** codec
described below. `--primer-mb 0` restores the classic independent chunk layout;
`--primer-mb MB` chooses an explicit shared-primer budget (values above the
default use more decode time for a smaller archive). The decoder detects the
payload format from its magic and never takes a split or primer option.

`-q12` selects the Qz context-mixing profile with memory level 12 (8 GB hash
area plus model state). The text profile uses 13 layer-0 context inputs:

| Inputs |
|---|
| Order-4, Order-2, **Bracket**, Interval, Order-3, Order-5 |
| Word-1, Interval-2, Order-0, Order-1 |
| QzInd1 (order-2 indirect), QzWordSkip (word skip-bigram), QzW1O2 (previous word + order-2) |

The **Bracket** model is Compressonium's FLZ-inspired tabular line/column and
above-byte context, gated to tabular lines (`src/third_party/mcm/BracketModel.hpp`).
The backend also uses MCM's match model (order 7), LZP (minimum length 12), an
automatic dictionary filter, a single mixer, SSE calibration with blend 8, and
a range coder. The encode path mirrors the decode path's next-bit state
prefetching; prefetching does not change the bitstream.

More splits buy parallel speed at the cost of RAM and a slightly larger archive.
Each helper allocates multi-GB context tables; size RAM for `N` concurrent
helpers. The encoder validates `1 ≤ N ≤ 64`; only use values that fit your RAM.
Splits are contiguous byte ranges, so split 2 matches the original 50/50
layout.

#### Transparent huge pages

`src/third_party/mcm/Memory.cpp` allocates the context and match hash tables
with `mmap` and requests `MADV_HUGEPAGE` (2 MiB transparent huge pages). MCM
performs random per-bit hash lookups; replacing 4 KiB pages with 2 MiB pages
cuts TLB misses and minor-fault overhead without changing the bitstream.

The current helper adds cache/TLB-aligned buffers (`CyclicBuffer.hpp`),
batched mixer updates (`Mixer.hpp`), and a `glibc.malloc.hugetlb=1` launch
wrapper in `mcm084_par.hpp`. Historical slice and baseline timings are
intentionally not reproduced here; this README reports only current-version
measurements.

#### Communicating splits (optional for N > 1)

For `N > 1`, `--primer-mb 0` selects the classic layout (independent equal
chunks). The default automatically enables the communicating codec
(`src/mcm_comm.hpp`). Given the combined stream `S` of length `L`:

```text
S = A0 | T | C1 | ... | C_{N-1}
```

`T` is a shared primer of `W` bytes; `A0` and `C1..C_{N-1}` are equal chunks of
the remaining stream. The wrapper computes one shared word-code dictionary from
`S` and externalizes its binary header `H` once:

1. Chunk 0 is filtered as `F(T || A0)` and compressed by a CM body primed with
   `H` (the dictionary header itself is compressed as its own primed body).
2. Chunk `i > 0` is filtered as `F(C_i)` and compressed by a CM body primed
   with `H + F(T)`.
3. On decode, worker 0 decodes `F(T)` and `F(A0)` from archive 0. Every other
   worker reads archive 0 directly and decodes the same `F(T)` prefix through
   its own CM model, then switches to its own archive. Workers do not share a
   lockstep loop and do not wait for each other; the common prefix effectively
   costs one extra small chunk of decode work per worker.

The primer replayed by each worker is raw stream context, so it is
filtered like the chunk. The default automatic budget targets a constant
per-worker raw workload of `0.52 * L` (about 4% above the classic two-stream
work per worker): for split 3 that selects about 215 MiB of primer; for split
4 about 290 MiB; for split 8 about 364 MiB. `--primer-mb MB` overrides it;
`--primer-mb 0` disables communicating splits. The decoder reads the format
from the `CMS1` payload magic and needs no options.

Because primer bytes must be replayed by every worker, the communicating
archive cannot be byte-identical to split 1: the remaining gap is the
warm-up/state difference not paid for in the primer. Raising `--primer-mb`
shrinks the gap monotonically at the cost of linear decode time; lowering it
buys speed back. The codec exposes that trade directly through `--primer-mb`.

#### Qz v2 profile (`-q12` current default)

The Qz v2 profile is selected automatically by the NEIF wrapper (`-q12`). It
replaces the QzW1O2 text slot with Order7, sets LZP minimum match length to 28
on the text stream, and changes the dictionary filter to include 2-letter words
with 64 one-byte code words. Older `kTypeCMQzS` archives still decode exactly.

#### Optional WRT preprocessing (`--wrt`)

The existing fx2 WRT word/dictionary transform can be applied to the combined
stream before MCM, with the MCM word-dictionary filter disabled. It is
**opt-in** (`--wrt`, or `COMPRESSONIUM_WRT=1`; `--no-wrt`/`0` forces classic).

The optional zlib WRT dictionary asset is `english.dic.zlib` (8-byte raw length
+ zlib stream, 520,804 B raw → 229,709 B). The raw `bodyenc`/`bodydec` modes
used by WRT are in the MCM helper source.

WRT is not the default: it does not close the split-vs-split-1 communication
gap, it adds the zlib dictionary asset and wrapper code, and it is omitted from
the latest-only benchmark tables because current-version WRT timings have not
been rerun for this README.

### 3. Container and inverse chain

The archive format is a compact `NEIF` container:

| Field | Size | Meaning |
|---|---:|---|
| Magic `NEIF` | 4 B | `NEIF` |
| `side_len` (u64 LE) | 8 B | Combined side-block length |
| `n` streams (u32 LE) | 4 B | 1..64; default split 1 stores one stream |
| Archive lengths | 8 B each | One u64 LE length per stream |
| MCM archives | variable | Concatenated stream archives; current default total is 127,721,567 B |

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
dictionary/WRT, record-filter, PPMd, context-mixing, and related modes. The fast
path is intentionally separate from the max research branch; do not compare
its ratio to the NEIF path without noting the time budget difference.

## Benchmarking

All full-run numbers in this README were measured with the included harness:

```bash
python3 scripts/bench_full_enwik9.py \
  --mode neif \
  --binary build/compressonium.neif \
  /path/to/enwik9 \
  --archive /tmp/compressonium.neif \
  --restored /tmp/enwik9.out
```

The harness reports compressed bytes, wall time, throughput, peak RSS, and
checks the restored file against the input. The reference input is the standard
LTCB `enwik9` file (1,000,000,000 bytes). Benchmark data is not redistributed
in this repository.

Minimum host requirements for the reference measurements:

- Linux x86-64. The bundled `cmix_stream` helper was built with
  `-march=x86-64-v3 -mtune=znver2` and requires **AVX2 + FMA** and
  **glibc ≥ 2.34**; on older CPUs or distros rebuild it from
  `src/third_party/cmixneif/upstream/` with this machine's tools/flags.
  The bundled MCM 0.84 helper is a static generic x86-64 binary; the legacy
  MCM 0.83 helper is dynamically linked and may need rebuilding on older
  distros from `src/third_party/mcm083/upstream/`.
- RAM: multi-GB per MCM helper — the current single-stream default uses about
  9.63 GB peak total workflow RSS (wrapper + helper); plan for 16 GB with
  split 2, 32 GB with split 4, and 64 GB with split 8 (recommended with
  headroom)
- `g++`/`gcc` and `make`; `make neif` uses `clang++` if present and falls back
  to `g++` (override with `NEIF_CXX=...`); `make` builds for the host CPU
  (`-march=native`)
- `zlib1g-dev` / `libz` (used to inflate the optional WRT dictionary asset;
  the shipped wrapper links `libz.so.1`)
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
  bench_full_enwik9.py       full-corpus benchmark + RSS reporter
  split_stream.cpp           standalone split encode/decode utility
Makefile                     fast / max / NEIF builds (portable, optional UPX)
NOTICE                       project copyright notice
COPYRIGHT                    project copyright and license scope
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
256 KiB text fixture and verifies a fast-path round trip. Helper and
asset lookup is relative to the current directory or executable; no developer
home path is hardcoded.

Portability check: a clean copy built with the `g++` fallback wrapper decoded
an existing NEIF archive to the full 1,000,000,000 B enwik9 output byte-exact.
`scripts/split_stream.cpp` round-tripped splits 1 and 2 from a different
working directory with no environment overrides.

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
./build/compressonium.neif c --splits 3 /path/to/enwik9 archive-3.neif
./build/compressonium.neif d archive-3.neif restored.enwik9

# Communicating split is the default for N > 1; tune its primer explicitly
./build/compressonium.neif c --splits 3 --primer-mb 224 /path/to/enwik9 archive-3-224.neif
./build/compressonium.neif c --splits 3 --primer-mb 0 /path/to/enwik9 archive-3-classic.neif
# COMPRESSONIUM_SPLITS=8 can also set the encode default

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
smallest enwik9 archive we can produce while keeping decompression under ten
minutes?* It grew into an interpretable engineering log — versions are tagged,
negative results stay in the repository, and every accepted idea had to survive
a fixed-slice gate before a full-corpus run.

The route, in order:

1. **v0.1–v0.4: establish the baseline.** A BWT path, a record filter, a context
   coder, and a libbsc QLFC backend gave a working measurement loop and the
   first round-trip discipline.
2. **v0.5–v1.4: build the feature suite and the fast path.** Logistic mixing,
   MTF/RLE, PPMd, and MCM 0.84 modes were integrated behind one CLI. The
   `compressonium c` fast path became the separate high-speed branch.
3. **v1.5–v2.2: learn that preprocessing is a first-class model.** fx2 WRT,
   the cmix-neif WRT dictionary, numeric/URL and census number rules, and
   revision-field prediction showed where byte-domain context helps and where
   it fights the transform.
4. **v2.3–v2.6: make context mixing practical.** MCM 0.83 max mode, then MCM
   0.84 with parallel streams, showed that splitting buys decode speed. The
   80/20 split trade-off was measured and rejected in favor of 50/50.
5. **v2.7–v2.7.1: NEIF and the big drop.** Feeding the top-6 cmix-neif
   preprocessing stream (ready stream + census sides) into parallel MCM 0.84
   helpers established the NEIF max-path architecture.
6. **Commit `5b63cb8`: FLZ-inspired tabular modeling.** A line/column/above-byte
   context gated to tabular lines improved MCM's Bracket model and laid the
   groundwork for the current default path.
7. **Research beyond the baseline.** The repository's bandit-search doctrine
   (`research/bandit-search-doctrine.md`) and experiment log record the arms
   that did *not* unseat the baseline: full-prep9 under MCM, the GLN2 two-layer
   mixer (a slice win that regressed on full enwik9), PPMd/page additions that
   exceeded the decode-time budget at two streams, and a combined v11
  BWT/MTF/range coder that was slower and larger than MCM. These are preserved
  as evidence, not hidden.
8. **Commit `f08a9db`: QZip-style text contexts.** Three QZip text models
   (order-2 indirect, word skip-bigram, previous-word + order-2) replaced the
   sparse contexts in the text profiles, with early state prefetching.
9. **Core v2 (`9efab04`): memory level 12, SSE blend 8, encode prefetch.** On
   the 806,500,554 B combined stream this cut the core archive from 128,299,803 B
   to 128,011,121 B while making both encode and decode faster (415.52 s /
   408.85 s). Full-pipeline enwik9 verification: 127,951,454 B, 531.90 s
   encode, 421.69 s decode, byte-exact; v4 (Qz v2 + dictionary min-word-2,
   num1=64) improves it to 127,721,567 B, 487.59 s encode, 409.96 s decode.
10. **Core v3 (`d5dc5db`): opt-in WRT + Qz (`WRS2`).** The `--wrt` path now uses
    the Qz profile through `bodyenc_qz`/`bodydec_qz`; core archive drops to
    127,401,463 B with a faster encode but a 4.3% slower decode, so it stays
    opt-in.

The full decision trail — including failed arms, fixed-slice scores, RSS, and
why each arm was killed or kept — lives in
[`research/experiment-log.tsv`](research/experiment-log.tsv). The methodology is
in [`research/bandit-search-doctrine.md`](research/bandit-search-doctrine.md).

## Design notes

- **Correctness is non-negotiable.** Every accepted codec arm is verified on
  fixed slices; full-corpus runs verify the enwik9 output and size.
- **Deterministic by construction.** The max path is standard C++ with
  reproducible preprocessing and no external network or model dependency at
  decode time.
- **Interpretability over magic.** The architecture is deliberately decomposed
  into preprocessing, context inputs, mixer, entropy coder, and inverse chain,
  so each change can be measured independently.
- **Hardware-aware, not hardware-exotic.** The default split 1 runs on one
  ordinary CPU core with multi-GB RAM; higher split counts trade RAM for
  parallel speed. It does not require a GPU, a cluster, or a downloaded model.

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
- **super_fast_sort** — MIT, Copyright (c) 2026 LABORATORI RAZZULLIX SRL (https://laboratorirazzullix.it), in
  `src/third_party/super_fast_sort/`.

`enwik9` and the Wikipedia text it contains are external benchmark data:
Wikipedia content is available under CC BY-SA / GFDL; the LTCB/Hutter Prize
distribution supplies the benchmark file. No benchmark text is redistributed
here.

## Status

**Current version:** the default max path uses a single unsplit Qz v2 stream with
memory level 12, SSE blend 8, and encode-side bit prefetching. The full enwik9
archive is **127,721,567 B**; decompressor programs are the NEIF wrapper
(221,844 B) plus MCM helper (859,896 B) = **1,081,740 B**. Full-pipeline
local-reference timings are **487.59 s encode** and **409.96 s decode**, with
peak workflow RAM **9.63 GB**, restoring enwik9 byte-exact. The fast
path spans **160,759,570 B** (34.83 s / 12.08 s, one chunk) to **176,459,448 B**
(15.89 s / 4.82 s, eight parallel chunks).

Optional split, communicating-split, and WRT payload formats remain supported
by the wrapper for experiments; they are not part of the default baseline.
Core-stage version history and the opt-in WRT measurements are recorded in
`research/core-baselines.md`.

**Open research target:** ≤110 MB compressed enwik9 with ≤600 s decompression.
The current plateau is honest: MCM + NEIF preprocessing is a strong, fast,
interpretable max path, but closing the remaining gap requires a materially
stronger model or backend rather than another small filter. The experiment log
is the map for that next climb.

---

*Built for the love of bits, tight tables, and the moment a 1 GB file reappears
one byte at a time.*

Copyright (c) 2026 **LABORATORI RAZZULLIX SRL** — <https://laboratorirazzullix.it>

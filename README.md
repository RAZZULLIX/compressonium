<div align="center">
  <img src="assets/title.png" alt="Compressonium" width="100%">
</div>

<p align="center">
  <a href="#license"><img src="https://img.shields.io/badge/license-GPL--3.0--or--later-blue.svg" alt="License: GPL-3.0-or-later"></a>
  <img src="https://img.shields.io/badge/enwik9-129%2C480%2C905%20B-0b7285?style=flat-square" alt="enwik9 archive size">
  <img src="https://img.shields.io/badge/ratio-12.95%25-0b7285?style=flat-square" alt="Archive ratio">
  <img src="https://img.shields.io/badge/decode-484.11%20s%20(split%201)-2b8a3e?style=flat-square" alt="Decode time">
  <img src="https://img.shields.io/badge/splits-1%20%2F%202%20%2F%204%20%2F%208-6c757d?style=flat-square" alt="Supported split counts">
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
byte**. The single-stream MCM core decodes in **484.11 s (8:04)**
with transparent huge pages on the reference machine. The locked two-stream
baseline (`3b220e3`) was 131,202,289 bytes with a 350.10 s full-pipeline decode.
The fast path is a different animal: **160,759,570 bytes**, compressed in
**38.58 s**, decompressed in **12.86 s**.

An experimental fixed-layout communicating split-4 codec (**CMS5**, selected with
`--splits 4`) reaches **129,468,520 B** and reconstructs enwik9 exactly through
the full wrapper. It is **not the default and not yet promoted to the speed
target**: the first full-wrapper decode measured **313.67 s** (above the
+10% budget relative to the 278.61 s communicating split-3 reference), and the
expanded wrapper/helper assets currently offset the 12,385 B archive saving in
archive+assets accounting. Details are in the CMS5 section below.

> This repository is a working research codebase, not a product fork. The
> benchmark target that drove the work — **≤110 MB archive and ≤600 s decode**
> — is still open; the current plateau is documented honestly below.

## At a glance

| Splits `N` | MCM payload | NEIF archive | Archive + assets | Ratio vs enwik9 | Encode | Decode | Helper RSS |
|---:|---:|---:|---:|---:|---:|---:|---:|
| **1 (default single stream)** | 129,480,893 B | **129,480,905 B** | **130,498,093 B** | **12.948%** | 622.87 s* | **484.11 s*** | 6.3 GB |
| 2 (classic, `--primer-mb 0`) | 131,202,277 B | 131,202,289 B | 132,219,477 B | 13.120% | 455.96 s† | 350.10 s† | 12.6 GB |
| **3 (communicating, default for N > 1)** | 130,139,260 B | **130,139,272 B** | **131,156,460 B** | **13.014%** | 366.67 s | **278.61 s** | ~17.5 GB |
| 4 (experimental CMS5 communicating; `--splits 4`) | 129,468,372 B | **129,468,520 B** | 130,542,316 B | **12.947%** | full raw verification pending | **313.67 s** full wrapper | ~7.5 GB / helper + parent |
| 4 (classic) | 133,242,039 B | 133,242,051 B | 134,259,239 B | 13.324% | 149.20 s | 145.55 s | 25.2 GB |
| 8 (classic) | 135,531,044 B | 135,531,056 B | 136,548,244 B | 13.553% | 89.65 s | 84.69 s | 50.4 GB |

\* Split 1 (default, best compression): Encode is the MCM-stage measurement
before huge-page integration; Decode is the MCM-stage measurement with huge
pages (`MADV_HUGEPAGE`); the NEIF wrapper adds preprocessing/inverse-chain time.
† Split 2 is the committed baseline full pipeline (`3b220e3`, preprocessing and
inverse chain included). Splits 4/8 are MCM-stage measurements on the full
806,500,554 B combined stream; add preprocessing/inverse-chain time for the full
wrapper. All four splits were exercised on the full combined stream; splits
1/2/4/8 were also verified on fixed slices. With the current helper and huge
pages, the same classic split-2 archive decodes full-pipeline in **257.05 s**;
that is the speed reference for the communicating-split rows below.
Archive + assets in this table uses the shipped NEIF wrapper (191,420 B, which
includes optional WRT support) plus the MCM helper (825,768 B) = 1,017,188 B;
the optional WRT dictionary asset is accounted separately in the WRT section.

**Fast path** (`compressonium c`, separate libbsc BWT codec): **160,759,570 B**
archive, 791,935 B assets, 161,551,505 B total, 38.58 s encode, 12.86 s decode.

#### Fast-path splits

The fast path is itself multithreaded (libbsc/OpenMP). Splitting the input into
`N` chunks and running the existing fast binary on each chunk in parallel keeps
the total thread count at 32 (`OMP_NUM_THREADS = 32 / N` per worker). No code
change is needed for this measurement: each worker produces its own `CMP3`
chunk archive, and the sums are reported below.

| Splits `N` | Sum of chunk archives | Ratio vs enwik9 | Encode | Decode | Total RSS (enc / dec) |
|---:|---:|---:|---:|---:|---:|
| 1 | 160,759,570 B | 16.076% | 37.96 s | 13.27 s | 7.12 / 4.72 GiB |
| 2 | 165,806,798 B | 16.581% | 27.33 s | 8.28 s | 7.19 / 4.80 GiB |
| 4 | 171,054,426 B | 17.105% | 20.02 s | 6.25 s | 7.27 / 4.91 GiB |
| 8 | 176,459,448 B | 17.646% | 17.07 s | 5.09 s | 7.30 / 4.99 GiB |

Times are wall seconds for the parallel chunk workers; RSS is the sum of the
worker peaks. Splitting trades ratio for wall-time speed; the fast path has no
split container or CLI switch yet, so these are external chunk splits.

Reference measurements: AMD Ryzen 9 5950X, 32 logical CPUs (16 physical cores), 125 GB RAM, Linux x86-64.

> **2026-12-25 CMS5 / speed update:** experimental `--splits 4` selects a fixed
> asymmetric communicating layout (`T||A0`, `C1`, and four `C2` pieces; primer
> replay once, then fork children on the shared post-primer state). It reaches
> **129,468,520 B** (12.947%) and full-wrapper decode is byte-exact, but the
> current full-wrapper timing is **313.67 s**. The decoder path also includes
> parallelised inverse stages, branchless range decoding, a guarded Order-7
> skip, a match-profile Order-9 swap, and mem-level-12 body hash tables; these
> are under verification for final speed/asset accounting. Split 1 remains the
> default and the safe ratio path.
>
> **2026-12-25 extension:** the max backend now defaults to **split 1** (single
> core, best compression) and accepts an optional encoder-side `--splits N`
> argument (the decoder reads `N` from the archive). For `N > 1` the default
> is the **communicating split** codec (shared dictionary + shared primer);
> split 3 lands at 130,139,272 B / 278.61 s decode. MCM's multi-GB hash tables
> request transparent huge pages (`mmap` + `MADV_HUGEPAGE`), and the current
> helper adds aligned buffers and a huge-page malloc tunable launch, cutting
> split-2 decode from 350.10 s to 257.05 s. The baseline measurements above
> remain the `3b220e3` reference; see the split and huge-page tables below.

| Metric | Baseline split-2 max path (`enwik9`) |
|---|---:|
| Compressed ratio | 13.1202% (1.0496 bits/byte) |
| Total ratio incl. decompressor assets | 13.1502% (1.0520 bits/byte) |
| Encode throughput | 2.19 MB/s |
| Decode throughput | 2.86 MB/s |
| Peak RSS | 6.30 GB per MCM helper; two concurrent helpers ≈12.6 GB |
| CPU usage | 2 cores peak (two parallel MCM helpers); 1 core during preprocessing/inverse |

### Experimental CMS5 split-4 codec (`--splits 4`)

The encoder can select a fixed communicating layout for `N=4`:

```
T (202 MB) || A0 (228 MB)  |  C1 (178 MB)  |  C2 (198.5 MB) → 4 equal pieces
```

`T\|\|A0` is encoded as one `a0` stream. `C1` is primed by `H+T`. The four
`C2` pieces are encoded after one shared prime pass `H+T+C1`; the decoder
replays the primer once and forks the remaining pieces from that model state.
The wrapper stores the layout lengths and archives in a `CMS5` payload; the
decoder identifies it automatically.

Measured on full enwik9:

| Item | Value |
|---|---:|
| NEIF archive (`CMS5`) | **129,468,520 B** |
| Split-1 reference archive | 129,480,905 B |
| Archive delta | **−12,385 B** |
| Full-wrapper decode | **313.67 s** (exact enwik9 SHA-256) |
| Worker path | worker 0: 259.2 MB filtered; fork master: T 120.0 + C1 106.9 + 31.3 MB piece |
| Peak worker RSS | 7.57 GB |
| Status | experimental; speed budget and asset accounting still under review |

The archive is smaller than split 1, but the first full-wrapper timing is slower
than the communicating split-3 reference and the larger wrapper/helper binaries
make archive+assets larger. Do not treat CMS5 as the default or as a
goal-complete claim until the full raw encode, clean timing, and size
accounting are finished.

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
launches that many helpers. Existing two-stream archives decode
unchanged.

For `N > 1`, the default encode path uses the **communicating split** codec
described below. `--primer-mb 0` restores the classic independent chunk layout;
`--primer-mb MB` chooses an explicit shared-primer budget (values above the
default use more decode time for a smaller archive). The decoder detects the
payload format from its magic and never takes a split or primer option.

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
your RAM. Splits are contiguous byte ranges, so split 2 matches the original
50/50 layout.

#### Transparent huge pages

`src/third_party/mcm/Memory.cpp` allocates the context and match hash tables
with `mmap` and requests `MADV_HUGEPAGE` (2 MiB transparent huge pages). MCM
performs random per-bit hash lookups; replacing 4 KiB pages with 2 MiB pages
cuts TLB misses and minor-fault overhead without changing the bitstream.

| Workload | 4 KiB pages | `MADV_HUGEPAGE` |
|---|---:|---:|
| 16 MiB combined-stream slice | 19.44 s | **11.59 s** |
| 64 MiB combined-stream slice | 55.60 s | **42.43 s** |
| Full 806,500,554 B combined stream, 1 core | 605.39 s (10:05) | **484.11 s (8:04)** |

Peak RSS is unchanged (~6.33 GB for one helper). The full-stream row used the
transparent-hugepage path via `glibc.malloc.hugetlb=1` on the baseline helper;
the slice rows were measured with the rebuilt source (`mmap` + `MADV_HUGEPAGE`)
and no environment tunable.

The current helper adds cache/TLB-aligned buffers (`CyclicBuffer.hpp`),
batched mixer updates (`Mixer.hpp`), and a `glibc.malloc.hugetlb=1` launch
wrapper in `mcm084_par.hpp`. On the same 64 MiB decode slice this helper takes
**34.22 s** (down from 42.43 s, −19.4% wall, helper RSS 5.78 GB vs 6.33 GB);
the 16 MiB slice drops from 11.59 s to 9.93 s. A full single-core unsplit
decode with this helper completed in **8:36.09** wall including the complete
inverse chain while three other workers were active (4.6 GB of competing
decodes), and **8:04.11** for the MCM stage alone before the latest helper
changes. Both are under the 600 s budget.

#### Split scaling — fixed 64 MiB slice

Input slice: 67,108,864 bytes from the production combined stream. All rows
were verified. Times are wall seconds for the MCM payload only
(including its small split header); RSS is the sum of helper RSS estimates.

| Splits `N` | MCM payload | Ratio vs slice | Encode | Decode | Helper RSS |
|---:|---:|---:|---:|---:|---:|
| 1 | 12,322,055 B | 18.361% | 42.22 s | 41.02 s | 6.3 GB |
| 2 | 12,612,570 B | 18.794% | 23.38 s | 23.07 s | 12.6 GB |
| 4 | 12,932,428 B | 19.271% | 15.14 s | 14.76 s | 25.2 GB |
| 8 | 13,334,829 B | 19.870% | 16.51 s | 12.34 s | 50.4 GB |

Full-enwik9 split scaling is the first table under **At a glance** above. The
64 MiB slice table above gives the same split ladder on a fixed smaller input.

#### Communicating splits (split 3 / classic) and CMS5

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
warm-up/state difference not paid for in the primer. At the speed target the
default split 3 archive is within **0.51%** of split 1 while decoding at
roughly the split-2 speed. Raising `--primer-mb` shrinks the gap monotonically
at the cost of linear decode time; lowering it buys speed back.

> **CMS5 split 4 (`--splits 4`)** is the new experimental fixed-layout branch
> described above. It reconstructs the combined stream exactly through the
> wrapper and produces a 129,468,520 B archive; its first full-wrapper decode is
> 313.67 s. Split 1 remains the default, and split 3 remains the communicated
> speed reference until CMS5's full raw encode and timing cleanup complete.
>
Full-enwik9 measurements (all exact, full pipeline; classic split-2 reference
uses the current helper at 257.05 s):

| Configuration | Archive | Gap vs split 1 | Encode | Decode | vs split-2 speed |
|---|---:|---:|---:|---:|---:|
| Split 1 (best ratio) | 129,480,905 B | — | 622.87 s* | 484.11 s* | — |
| Classic split 2, current helper | 131,202,289 B | +1,721,384 B | 455.96 s† | 257.05 s | 0% |
| **Split 3, default communicating** (`--splits 3`) | **130,139,272 B** | **+658,367 B (+0.51%)** | 366.67 s | **278.61 s** | **+8.4%** |
| Split 3, `--primer-mb 224` (just over 10%) | 130,128,154 B | +647,249 B (+0.50%) | 372.47 s | 282.91 s | +10.1% |

The default split 3 row is the tradeoff landed for the 10-minute budget:
single-core split 1 remains the ratio winner, classic split 2 remains the fast
parallel layout, and communicating split 3 closes **62%** of the split-1 ratio
gap at only **+8.4%** decode time versus classic split 2. The residual 0.51%
gap is structural (each independent worker only sees the shared primer, not
the full preceding stream); making it zero requires replaying a much larger
context per worker, which moves decode time linearly toward split-1 decode.
The codec exposes that trade directly through `--primer-mb`.

#### Optional WRT preprocessing (`--wrt`)

The existing fx2 WRT word/dictionary transform can be applied to the combined
stream before MCM, with the MCM word-dictionary filter disabled. It is
**opt-in** (`--wrt`, or `COMPRESSONIUM_WRT=1`; `--no-wrt`/`0` forces classic):

| Mode | Archive | Decode | Encode | Total incl. assets |
|---|---:|---:|---:|---:|
| Split 1 WRT (`--wrt --splits 1`) | **129,015,991 B** | **462.43 s** full pipeline | 412.00 s CM stage | **130,262,888 B** |
| Split 3 WRT communicating (`--wrt --splits 3`) | **129,634,803 B** | **290.44 s** full pipeline | 368.33 s | **130,881,700 B** |

WRT assets for these rows: wrapper 191,420 B + MCM helper 825,768 B + zlib WRT
dictionary 229,709 B = 1,246,897 B. The dictionary is `english.dic.zlib`
(8-byte raw length + zlib stream, 520,804 B raw → 229,709 B), which keeps the
NEIF wrapper small instead of linking libbsc. Exact enwik9 round-trip was
verified for both rows.

WRT is not the default: it does not close the split-vs-split-1 communication
gap (split-3 remains ~619 KB above WRT split-1, the same structural ~0.48%
gap), its split-3 decode is slower than the non-WRT communicating path
(290.44 s vs 278.61 s), and it adds the zlib dictionary asset and ~18 KB of
wrapper code. The raw `bodyenc`/`bodydec` modes used here are in the MCM
helper source.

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
RSS 7.47 / 4.94 GB. The fast path is intentionally separate from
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
- RAM: about 6.3 GB per MCM helper — 16 GB for split 2, 32 GB for split 4,
  64 GB for split 8 (recommended with headroom)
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
the existing 131,202,289 B NEIF archive to the 1,000,000,000 B enwik9 output in
**4:46.76** (rebuilt helper, ~6.31 GB RSS). `scripts/split_stream.cpp`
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
   `compressonium c` fast path settled at 160.76 MB full enwik9.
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
   coder (168.0 MB, slower and larger than MCM). These are preserved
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

- **Correctness is non-negotiable.** Every accepted codec arm is verified on
  fixed slices; full-corpus runs verify the enwik9 output and size.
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
**350.10 s**, **131,502,277 B** including decompressor assets.

**2026-12-25 extension:** default split 1 (single core, best compression),
optional encoder-side `--splits N`, archive-driven decoding, portable
helper/asset lookup and compiler fallback, and `MADV_HUGEPAGE`-backed MCM
tables. For `N > 1`, communicating splits are the default; split 3 lands at
**130,139,272 B** archive, **278.61 s** decode (full pipeline, exact enwik9
output) and 366.67 s encode. The rebuilt MCM 0.84 helper is statically linked,
**825,768 B**, SHA-256
`3daa48a297ad611d2631dea5952ca0b72e18fbc39350d7525925b39723e50593`;
existing split-1 and classic split-2 archives remain compatible. A `g++`
fallback build of the NEIF wrapper decodes the locked archive, `make test`
passes, and split counts 1/2/4/8 were verified on fixed slices (4/8 also on the
full 806,500,554 B combined stream; split 3 full pipeline verified on enwik9).

**Open research target:** ≤110 MB compressed enwik9 with ≤600 s decompression.
The current plateau is honest: MCM + NEIF preprocessing is a strong, fast,
interpretable max path, but closing the remaining ~21 MB requires a materially
stronger model or backend rather than another small filter. The experiment log
is the map for that next climb.

---

*Built for the love of bits, tight tables, and the moment a 1 GB file reappears
one byte at a time.*

Copyright (c) 2026 **LABORATORI RAZZULLIX** — <https://laboratorirazzullix.it>

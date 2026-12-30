# Third-party notices and attributions

Compressonium original code and Compressonium modifications are Copyright
(c) 2026 **LABORATORI RAZZULLIX SRL** (<https://laboratorirazzullix.it>) and
are distributed as a combined work under
the **GNU General Public License, version 3.0 or later** (GPL-3.0-or-later;
`LICENSE` contains the GPLv3 text, `NOTICE` records the project notice, and
`COPYRIGHT` summarizes ownership and license scope). The components below
remain under their respective licenses; all are compatible with GPL-3.0.
Inherited files that carry a GPL-3.0-only notice remain under those original
terms. Original Compressonium files carry a copyright/SPDX/license header;
files with Compressonium modifications to upstream code carry a separate
Compressonium-modifications notice in addition to the upstream header. This
file records the provenance, authors, licenses, source locations, and
Compressonium changes for the third-party material in this repository.

## Summary

| Component | Authors / origin | License | Repository location |
|---|---|---|---|
| **MCM / MCM 0.83 / MCM 0.84 / profile 7 DMC** | Mathieu Chartier, Google Inc.; DMC mechanism from hook/ocamyd and paq8px lineage | GPL-3.0-or-later / GPL-3.0 | `src/third_party/mcm/`, `src/third_party/mcm083/`, `src/third_party/mcm084/` |
| **cmix-neif 2.0 and lineage** | Marcus Wölk; cmix-lex (Ibrahim Marcouch); fx2-cmix (Kaido Orav, Byron Knoll); cmix (Byron Knoll); STARLIT (Artemiy Margaritov); phda9 (Alexander Rhatushnyak); paq8 family (Matt Mahoney, Alexander Rhatushnyak, Przemysław Skibiński and others) | GPL-3.0-or-later / GPL-3.0; inherited GPL-2.0-or-later components remain under their original terms | `src/third_party/cmixneif/`, `src/third_party/census/` |
| **fx2 WRT preprocessor and dictionary** | fx2-cmix / fx2-cmix-transformer lineage; adapted from paq8l, paq8hp12any, paq8px | GPL-3.0-or-later / GPL-3.0 | `src/third_party/fx2wrt/` |
| **libbsc / libsais / libcubwt** | Ilya Grebnov and contributors (see `AUTHORS`) | Apache-2.0 | `src/third_party/libbsc/` |
| **libsais (harness copy)** | Ilya Grebnov | Apache-2.0 | `research/harness/libsais.c`, `research/harness/libsais.LICENSE` |
| **super_fast_sort** | LABORATORI RAZZULLIX SRL | MIT | `src/third_party/super_fast_sort/` |
| **enwik9 / Wikipedia content** | Wikipedia contributors; LTCB / Hutter Prize distribution | CC BY-SA / GFDL (data, not redistributed here) | external benchmark input |

## MCM 0.83 / 0.84

**Upstream:** MCM file compressor by Mathieu Chartier (Google Inc.), original
copyright notices retained in the source headers.

- Source tree: `src/third_party/mcm/`
- License: `src/third_party/mcm/COPYING` (GPL-3.0-or-later) and
  `src/third_party/mcm083/COPYING`, `src/third_party/mcm084/COPYING`
- Pinned helpers and corresponding source:
  - `src/third_party/mcm083/mcm-text` — legacy MCM 0.83 helper, UPX-packed,
    SHA-256 `5b5b182af38c9f66d64b584e1e781023548a283b517f8accdd51ab9f36efa9e8`.
    The unpacked helper is dynamically linked against glibc/libstdc++; on older
    distros rebuild it from the included MCM 0.83 source.
    Corresponding MCM 0.83 source snapshot is included under
    `src/third_party/mcm083/upstream/` (upstream MCM commit
    `02b4e7d50a39f94d17ab3bf3d49a597a10b1f4a1`, with its `COPYING`).
  - `src/third_party/mcm084/mcm-text` — MCM 0.84 max helper, statically linked
    x86-64, built with `-march=native -fno-stack-protector`, UPX-packed
    (890,960 B), SHA-256
    `87e19c24a70b98ac779a49768435abbb0ec78db0e4cb3a851da8e8c3fc6ab617`.
    Corresponding modified source is `src/third_party/mcm/`;
    build recipe: `src/third_party/mcm084/build.sh` (rebuild on another host
    when using a non-matching instruction set). This helper adds the
    shared-dictionary filter and primed-body modes used by communicating splits
    (`mcm_extra.hpp` in the source tree), the Qz v2 text profile, the cache/TLB
    alignment buffer tweaks, the current prefetch/SSE3 speed patches, and the
    page-boundary reset profile (`kTypeCMQzS3`, dirty-list QzInd1 clear and
    literal `</page>\n` dictionary bypass), plus the WRS3/page-pattern helper
    modes, WRS4/WRS5 unified profile headers, M4b RoleModel/Order1-off profile
    support, the candC code-byte transform, the WRS6 STACK profile
    (13-bit precision mode, warm-start dictionary prime, and dictionary-packed
    WRT materialization), and the WRS6 profile-4 markup-aware SSE3 option used
    by default single-stream `c` (WRS6 profile 4) and `--no-candc` (WRS4
    profile 3).
- Compressonium modifications in `src/third_party/mcm/`:
  - `BracketModel.hpp` — FLZ-inspired tabular line/column/above-byte context,
    gated to tabular lines.
  - `Memory.cpp` — `mmap` + `madvise(MADV_HUGEPAGE)` for the large context and
    match hash tables (bitstream-compatible; large TLB win).
  - Detector adjustments for the NEIF stream.
  - `CyclicBuffer.hpp`, `Mixer.hpp` — cache/TLB-aligned buffer allocation and
    batched mixer updates (bitstream-compatible speedups).
  - `RoleModel.hpp` — tailored post-preprocessor M4b role/context model;
    `src/wrt_candc.hpp` — reversible candC code-byte transform.
  - `CM.hpp`, `CM-inl.hpp`, `mcm_extra.hpp` — primed-body compress/decompress
    entry points, shared-dictionary filter tooling, and the communicating-split
    helper modes.
  - Max-profile wiring (`CM<13, true>`) and split-count wrapper/decoder in
    `src/mcm084_par.hpp` plus the communicating-split container in
    `src/mcm_comm.hpp` (encoder chooses `--splits N`; decoder reads `N` from
    the stream header).
  - MCM helper binaries are built from this GPL-3.0 source and are distributed
    under the same license.

## DMC state-graph model (WRS6 profile 7)

`src/third_party/mcm/DmcModel.hpp` implements the compact bitwise DMC state
graph used as the extra profile-7 mixer input. The mechanism is ported from
the hook/ocamyd DMC model and the paq8px `DmcModel` lineage (bytewise order-1
state graph, decaying transition counts, proportional clone redistribution,
ramping clone threshold). The Compressonium implementation is a counts-only
port with node prefetch, bounded node table, and profile-7 fixed-parameter
integration; it is distributed under GPL-3.0-or-later. No separate upstream
binary is vendored; the source and modification provenance are recorded here
and in the file header.

## cmix-neif 2.0 lineage

**Primary upstream:** cmix-neif 2.0 by Marcus Wölk
(https://github.com/marwoelk/cmix-neif-2.0), itself derived from cmix-lex and
the cmix/fx2-cmix/STARLIT/phda9/paq8 lineage. The inherited headers carry their
original notices. See the cmix-neif NOTICE for the detailed component-by-
component lineage.

- Primary license file: `src/third_party/cmixneif/COPYING` (GPL-3.0-or-later /
  GPL-3.0; inherited files retain their individual notices).
- Repository locations and binary/source correspondence:
  - `src/third_party/cmixneif/` — preprocessing headers, derived transforms,
    and NEIF preprocessor assets.
  - `src/third_party/cmixneif/pre/cmix_stream` — prebuilt compressor-side
    helper, 1,057,744 B, SHA-256
    `ff65dcbd620b236cbdcc9381fe2f34e95406c67307f87caf7a4549e6822e60b9`,
    built with clang++-17 / lld-17 from the source snapshot in
    `src/third_party/cmixneif/upstream/` (see `upstream/build.log`; the shipped
    binary is the O3 rebuild recorded in Compressonium's preprocessing baseline).
  - `src/third_party/cmixneif/upstream/` — the complete corresponding source
    snapshot used to build `cmix_stream`, including `runner.cpp`, the modified
    preprocessing files, `makefile`, `encoder_split.lds`,
    `runtime_exports.map`, `super_fast_sort/`, and the recorded build log.
    This snapshot is derived from cmix-neif 2.0 and includes Compressonium's
    ready-only stop path (`NEIF_STOP_READY`), phase-timing hooks, and
    preprocessing/performance edits in the files present; upstream copyright
    and license notices are preserved in that tree.
  - `src/third_party/cmixneif/pre/.dict` and `.new_article_order` — derived
    dictionary and article-order data used by the compressor-side helper.
  - `src/third_party/census/` — census transform and page-stream headers from
    the same cmix-neif / STARLIT / phda9 lineage.
  - `src/third_party/cmixneif/preprocess/dict_derive.cpp` and
    `hd_cm.h` — dictionary derivation from the cmix-neif lineage.

Inherited attribution highlights (see the upstream notices for the complete
list): cmix by Byron Knoll; cmix-lex by Ibrahim Marcouch; fx2-cmix by Kaido
Orav and Byron Knoll; STARLIT by Artemiy Margaritov; phda9 by Alexander
Rhatushnyak; paq8l/paq8hp12any/paq8px and related work by Matt Mahoney,
Alexander Rhatushnyak, Przemysław Skibiński, Márcio Pais, Zoltán Gotthardt and
others; PPMd by Dmitry Shkarin; mod_ppmd and SSE by Eugene Shelwien.

These components are distributed as part of the GPL-3.0 combined work. Where
an inherited file carries a GPL-2.0-or-later notice, it is used under
GPL-2.0-or-later, which is compatible with the GPL-3.0 distribution of the
combined work.

## fx2 WRT preprocessor and dictionary

- Location: `src/third_party/fx2wrt/`
- License file: `src/third_party/fx2wrt/LICENSE` (GPL-3.0)
- Source comments identify the preprocessor as adapted from paq8l,
  paq8hp12any, and paq8px, and the dictionary path from the fx2-cmix /
  fx2-cmix-transformer lineage.
- Attribution: Kaido Orav, Byron Knoll, Vladimir Ivanov, Matt Mahoney,
  Alexander Rhatushnyak, Przemysław Skibiński and the paq8 contributors.
- `english.dic.mcm` is the MCM-packed WRT word dictionary asset (163,880 B;
  8-byte little-endian raw length + MCM `bodyenc_qz` payload). It replaces the
  former `english.dic.zlib` asset. The raw 599,619-byte dictionary keeps the
  54,857 canonical fx2/canonical words and appends 10,503 license-clean SCOWL
  words from Debian `wamerican-small` 2020.12.07-2 (`scowl` level lists
  10 -> 20 -> 35, length/lex order). It contains word forms and numbers, not
  article prose. The WRT implementation in `src/wrt_preproc.hpp` and
  `src/third_party/fx2wrt/` is Compressonium's integration of that GPL-3.0 code.
  SCOWL copyright/permission notice, build script, hashes, and package
  provenance are in `src/third_party/fx2wrt/provenance/`; no Norvig/Google/LDC
  frequency data is included.

## word_label model (WRS6 profiles 5 and 6)

- **Origin:** zmix 1.0 by James Byrne, build option `wordlbl` (tied-decay
  variant), GPL-3.0-or-later. Log-bilinear and hierarchical-softmax model
  ideas cited by the upstream source: Mnih and Hinton 2007, "Three New
  Graphical Models for Statistical Language Modelling"; Morin and Bengio 2005,
  "Hierarchical Probabilistic Neural Network Language Model".
- **Location:** `src/third_party/mcm/WordLabelModel.cpp`,
  `src/third_party/mcm/WordLabelModel.h`, and the profile-5/6 integration in
  `src/third_party/mcm/CM.hpp`, `CM-inl.hpp`, `Mixer.hpp`, and `mcm_extra.hpp`.
- **License:** GPL-3.0-or-later (compatible with the repository GPL).
- **Compressonium changes:** ported to the 65,360-word four-band WRT
  dictionary geometry; strict-FP separate translation unit; AVX2 and low-byte
  fast paths with scalar/AVX identical fixed reduction order; WRS6 profile 5
  env/self-describing integration; profile 6 active 14-input mixer
  initialization and deterministic 64K-entry content-addressed induction
  cache. The original model mechanism and hyper-parameters are attributed;
  Compressonium modifications are released under GPL-3.0-or-later.

## libbsc, libsais, and libcubwt

**Upstream:** bsc / libbsc by Ilya Grebnov and contributors. See
`src/third_party/libbsc/AUTHORS` for the contributor list and lineage credits
(including Yuta Mori, Charles Bloom, Julian Seward, Mike Burrows, Matt Mahoney,
and others).

- License: Apache License 2.0
  - `src/third_party/libbsc/LICENSE`
  - `src/third_party/libbsc/bwt/libsais/LICENSE`
  - `src/third_party/libbsc/bwt/libcubwt/LICENSE`
- Location: `src/third_party/libbsc/`
- Compressonium uses libbsc's BWT/QLFC backend and its bundled libsais/libcubwt
  in the fast path and dictionary packing. The vendored sources retain their
  original headers and license files.

**libsais in the research harness** (`research/harness/libsais.c`,
`research/harness/libsais.h`) is also Apache-2.0; the license text is at
`research/harness/libsais.LICENSE`.

## super_fast_sort

- Location: `src/third_party/super_fast_sort/`
- License: MIT (`src/third_party/super_fast_sort/LICENSE`)
- Copyright (c) 2026 LABORATORI RAZZULLIX SRL (https://laboratorirazzullix.it)
- Used for specialized `uint32_t` sorting in preprocessing/article-order work.

## Data, benchmark inputs, and artwork

- **enwik9** is the standard Large Text Compression Benchmark input derived
  from Wikipedia. The file is not included in this repository. Wikipedia text
  is available under the GNU Free Documentation License and Creative Commons
  Attribution-ShareAlike; the benchmark distribution is maintained by the LTCB
  / Hutter Prize community.
- **Census dictionary and article-order assets** in
  `src/third_party/cmixneif/pre/` are derived from enwik9 and inherited
  cmix-neif/fx2-cmix preprocessing data; they are part of the GPL-3.0 work.
- **`assets/title.png`** is the Compressonium title artwork supplied by the
  repository owner for this project README.

## License texts

Full license texts are kept next to their components:

- `LICENSE` (repository root) — GNU GPL v3.0 text; project license declaration:
  GPL-3.0-or-later in this file and README, with inherited GPL-3.0-only files
  remaining under their original notices
- `NOTICE` (repository root) — project copyright notice: Copyright (c) 2026
  LABORATORI RAZZULLIX SRL, https://laboratorirazzullix.it
- `COPYRIGHT` (repository root) — project copyright and license scope summary
- `src/third_party/mcm/COPYING`
- `src/third_party/mcm083/COPYING`
- `src/third_party/mcm083/upstream/COPYING`
- `src/third_party/mcm084/COPYING`
- `src/third_party/cmixneif/upstream/makefile` (and source notices)
- `src/third_party/cmixneif/COPYING`
- `src/third_party/fx2wrt/LICENSE`
- `src/third_party/libbsc/LICENSE`
- `src/third_party/libbsc/bwt/libsais/LICENSE`
- `src/third_party/libbsc/bwt/libcubwt/LICENSE`
- `src/third_party/super_fast_sort/LICENSE`
- `research/harness/libsais.LICENSE`

If any attribution is missing or incorrect, please open an issue so it can be
corrected promptly.

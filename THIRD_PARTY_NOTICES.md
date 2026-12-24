# Third-party notices and attributions

Compressonium is distributed as a combined work under the **GNU General Public
License, version 3.0** (`LICENSE`). The components below remain under their
respective licenses; all are compatible with GPL-3.0. This file records the
provenance, authors, licenses, source locations, and Compressonium changes for
the third-party material in this repository.

## Summary

| Component | Authors / origin | License | Repository location |
|---|---|---|---|
| **MCM / MCM 0.83 / MCM 0.84** | Mathieu Chartier, Google Inc. and MCM contributors | GPL-3.0 | `src/third_party/mcm/`, `src/third_party/mcm083/`, `src/third_party/mcm084/` |
| **cmix-neif 2.0 and lineage** | Marcus Wölk; cmix-lex (Ibrahim Marcouch); fx2-cmix (Kaido Orav, Byron Knoll); cmix (Byron Knoll); STARLIT (Artemiy Margaritov); phda9 (Alexander Rhatushnyak); paq8 family (Matt Mahoney, Alexander Rhatushnyak, Przemysław Skibiński and others) | GPL-3.0 (with GPL-2.0-or-later components in the inherited lineage) | `src/third_party/cmixneif/`, `src/third_party/census/` |
| **fx2 WRT preprocessor and dictionary** | fx2-cmix / fx2-cmix-transformer lineage; adapted from paq8l, paq8hp12any, paq8px | GPL-3.0 | `src/third_party/fx2wrt/` |
| **libbsc / libsais / libcubwt** | Ilya Grebnov and contributors (see `AUTHORS`) | Apache-2.0 | `src/third_party/libbsc/` |
| **libsais (harness copy)** | Ilya Grebnov | Apache-2.0 | `research/harness/libsais.c`, `research/harness/libsais.LICENSE` |
| **super_fast_sort** | RAZ / project author | MIT | `src/third_party/super_fast_sort/` |
| **enwik9 / Wikipedia content** | Wikipedia contributors; LTCB / Hutter Prize distribution | CC BY-SA / GFDL (data, not redistributed here) | external benchmark input |

## MCM 0.83 / 0.84

**Upstream:** MCM file compressor by Mathieu Chartier (Google Inc.), original
copyright notices retained in the source headers.

- Source tree: `src/third_party/mcm/`
- License: `src/third_party/mcm/COPYING` (GPL-3.0) and
  `src/third_party/mcm083/COPYING`, `src/third_party/mcm084/COPYING`
- Pinned helpers:
  - `src/third_party/mcm083/mcm-text` — legacy MCM 0.83 helper, UPX-packed.
  - `src/third_party/mcm084/mcm-text` — MCM 0.84 max helper, UPX-packed.
    Build recipe: `src/third_party/mcm084/build.sh`.
- Compressonium modifications in `src/third_party/mcm/`:
  - `BracketModel.hpp` — FLZ-inspired tabular line/column/above-byte context,
    gated to tabular lines.
  - Detector adjustments for the NEIF stream.
  - Max-profile wiring (`CM<13, true>`) and parallel two-stream wrapper in
    `src/mcm084_par.hpp`.
  - MCM helper binaries are built from this GPL-3.0 source and are distributed
    under the same license.

## cmix-neif 2.0 lineage

**Primary upstream:** cmix-neif 2.0 by Marcus Wölk
(https://github.com/marwoelk/cmix-neif-2.0), itself derived from cmix-lex and
the cmix/fx2-cmix/STARLIT/phda9/paq8 lineage. The inherited headers carry their
original notices. See the cmix-neif NOTICE for the detailed component-by-
component lineage.

- Primary license file: `src/third_party/cmixneif/COPYING` (GPL-3.0).
- Repository locations:
  - `src/third_party/cmixneif/` — preprocessing headers, derived transforms,
    and NEIF preprocessor assets.
  - `src/third_party/cmixneif/upstream/` — corresponding upstream source tree
    used to build Compressonium's modified `cmix_stream` helper. Compressonium
    changes are limited to the NEIF ready-only stop path, phase timing hooks,
    and integration glue; the upstream files retain their notices.
  - `src/third_party/cmixneif/pre/cmix_stream` — prebuilt compressor-side
    helper, GPL-3.0.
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
- `english.dic.libbsc` is a libbsc-compressed WRT word dictionary derived from
  enwik9 and the inherited cmix/fx2 dictionary/order lineage. It contains word
  forms and numbers, not article prose. The WRT implementation in
  `src/wrt_preproc.hpp` and `src/third_party/fx2wrt/` is Compressonium's
  integration of that GPL-3.0 code.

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
- Copyright (c) 2026 RAZ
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

- `LICENSE` (repository root) — GNU GPL v3.0
- `src/third_party/mcm/COPYING`
- `src/third_party/mcm083/COPYING`
- `src/third_party/mcm084/COPYING`
- `src/third_party/cmixneif/COPYING`
- `src/third_party/fx2wrt/LICENSE`
- `src/third_party/libbsc/LICENSE`
- `src/third_party/libbsc/bwt/libsais/LICENSE`
- `src/third_party/libbsc/bwt/libcubwt/LICENSE`
- `src/third_party/super_fast_sort/LICENSE`
- `research/harness/libsais.LICENSE`

If any attribution is missing or incorrect, please open an issue so it can be
corrected promptly.

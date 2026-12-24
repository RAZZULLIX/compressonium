# Corresponding source for `pre/cmix_stream`

This directory is the complete corresponding source snapshot used to build the
prebuilt compressor-side helper `../pre/cmix_stream` in Compressonium.

- Binary SHA-256: `f569879fc8b38abc1f70487ce3a64edc04b05d9739d9351c13a7585662079931`
- Build log: `build.log` (clang++-17 / lld-17, `TRAIN_MODE=1`)
- Build inputs: `makefile`, `src/`, `encoder_split.lds`,
  `runtime_exports.map`, `super_fast_sort/`
- Source provenance: modified snapshot derived from cmix-neif 2.0
  (https://github.com/marwoelk/cmix-neif-2.0); upstream copyright and license
  notices are retained in the individual files. Compressonium changes include
  the `NEIF_STOP_READY` early-exit path, `NEIF_PHASE_TIMES` hooks, and local
  preprocessing/performance edits present in this snapshot.
- License: GNU GPL v3.0 or later; see `../COPYING` and `../../../../LICENSE`.

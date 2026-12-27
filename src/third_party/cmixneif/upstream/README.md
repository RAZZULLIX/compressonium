# Corresponding source for `pre/cmix_stream`

This directory is the complete corresponding source snapshot used to build the
prebuilt compressor-side helper `../pre/cmix_stream` in Compressonium.

- Binary SHA-256: `ff65dcbd620b236cbdcc9381fe2f34e95406c67307f87caf7a4549e6822e60b9`
- Binary size: 1,057,744 B
- Build log: `build.log` (clang++-17 / lld-17, `TRAIN_MODE=1`)
- Build inputs: `makefile`, `src/`, `encoder_split.lds`,
  `runtime_exports.map`, `super_fast_sort/`
- Source provenance: modified snapshot derived from cmix-neif 2.0
  (https://github.com/marwoelk/cmix-neif-2.0); upstream copyright and license
  notices are retained in the individual files. Compressonium changes include
  the `NEIF_STOP_READY` early-exit path, `NEIF_PHASE_TIMES` hooks, and local
  preprocessing/performance edits present in this snapshot.
- License: GNU GPL v3.0 or later; see `../COPYING` and `../../../../LICENSE`.

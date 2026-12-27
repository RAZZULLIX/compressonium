# v5 full-enwik9 baseline

Local reference machine: AMD Ryzen 9 5950X, 32 logical CPUs, 125 GB RAM.

| Version | Enwik9 archive | Encode | Decode | Helper peak RSS | Exact |
|---|---:|---:|---:|---:|---|
| v4 baseline (`1490275`) | 127,721,567 B | 487.59 s | 409.96 s | 7.81 GB | yes |
| v5b (best_lite) | 127,069,782 B | 448.00 s | 386.79 s | 7.86 GB | yes |
| **v5c (current: +mixer-only +wave2 transforms)** | **127,014,035 B** | **455.03 s** | **394.54 s** | **7.86 GB** | yes |

vs v4: **−707,532 B (−0.554%)**, encode **−32.56 s**, decode **−15.42 s**.
vs v5b: **−55,747 B**, encode +7.03 s, decode +7.75 s (still far below 600 s).

Verified on the full 1,000,000,000-byte enwik9 input through the complete
`compressonium.neif` wrapper. Restored SHA-256:
`159b85351e5f76e60cbe32e04c677847a9ecba3adc79addab6f4c6c7aa3744bc`.
Archive SHA-256:
`632d40660a33a806053af8289dbd1a65d8a445c5777f7e606570aa20bf01010f`.

Components included:

1. **Speed patch:** compact per-context probability arrays, transposed state
   transition table, active-context hash/Sse3/mixer prefetch, encoder lookahead.
   Bitstream unchanged.
2. **Model patch (best_lite):** `ind0` indirect order-1 context, SSE3 8-state
   expansion, match bit-position modeling, match cap 32, blend 6, LZP 32.
   Order-8 match hash and LZP-scoring updates are intentionally omitted.
   Mixer update rate base/max=34/1800 (mixer-only delta −16,126 over four slices).
3. **Preprocessing transforms:** wave1 `titledup_len6` ready + `rle_so_ascii`
   side; wave2 header contributor-ID delta, redirect-target backrefs, side
   schema/columnar transpose. NEI3 container; NEI2/NEIF legacy decode retained.

Private commit: see `research/current`; roll back to `1490275` for v4.

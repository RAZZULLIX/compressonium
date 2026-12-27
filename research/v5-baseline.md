# v5 full-enwik9 baseline

Local reference machine: AMD Ryzen 9 5950X, 32 logical CPUs, 125 GB RAM.

| Version | Enwik9 archive | Encode | Decode | Helper peak RSS | Exact |
|---|---:|---:|---:|---:|---|
| v4 baseline (`1490275`) | 127,721,567 B | 487.59 s | 409.96 s | 7.81 GB | yes |
| v5b (best_lite, wave1) | 127,069,782 B | 448.00 s | 386.79 s | 7.86 GB | yes |
| v5c (+mixer-only, wave2) | 127,014,035 B | 455.03 s | 394.54 s | 7.86 GB | yes |
| **v5d (current: +wave3 transforms)** | **126,783,002 B** | **453.01 s** | **396.73 s** | **7.86 GB** | yes |

vs v4: **−938,565 B (−0.735%)**, encode **−34.58 s**, decode **−13.23 s**.
vs v5b: **−286,780 B**, encode +5.01 s, decode +9.94 s (still far below 600 s).

Verified on the full 1,000,000,000-byte enwik9 input through the complete
`compressonium.neif` wrapper. Restored SHA-256:
`159b85351e5f76e60cbe32e04c677847a9ecba3adc79addab6f4c6c7aa3744bc`.
Archive SHA-256:
`0c12b3dde716c26c03c0bb605c5b77221abdca3ac51abd9d8eb723c8730c5d5a`.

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
   schema/columnar transpose; wave3 piped-link label relation coding,
   redirected-link extension, consecutive author/timestamp-day markers.
   NEI4 container; NEI3/NEI2/NEIF legacy decode retained.

Private commit: see `research/current`; roll back to `1490275` for v4.

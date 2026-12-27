# v5 full-enwik9 baseline

Local reference machine: AMD Ryzen 9 5950X, 32 logical CPUs, 125 GB RAM.

| Version | Enwik9 archive | Encode | Decode | Helper peak RSS | Exact |
|---|---:|---:|---:|---:|---|
| v4 baseline (`1490275`) | 127,721,567 B | 487.59 s | 409.96 s | 7.81 GB | yes |
| **v5 candidate (current, best_lite)** | **127,069,782 B** | **448.00 s** | **386.79 s** | **7.86 GB** | yes |

Delta: **−651,785 B (−0.510%)**, encode **−39.59 s**, decode **−23.17 s**.

Verified on the full 1,000,000,000-byte enwik9 input through the complete
`compressonium.neif` wrapper. Restored SHA-256:
`159b85351e5f76e60cbe32e04c677847a9ecba3adc79addab6f4c6c7aa3744bc`.
Archive SHA-256:
`7ea9ae85a7469ee6ff880d37a97448d20c2cd0a7392b973e79e2a94b3f573134`.

Components included:

1. **Speed patch:** compact per-context probability arrays, transposed state
   transition table, active-context hash/Sse3/mixer prefetch, encoder lookahead.
   Bitstream unchanged.
2. **Model patch (best_lite):** `ind0` indirect order-1 context, SSE3 8-state
   expansion, match bit-position modeling, match cap 32, blend 6, LZP 32.
   Order-8 match hash and LZP-scoring updates are intentionally omitted.
3. **Preprocessing transforms:** `titledup_len6` on the ready stream and
   `rle_so_ascii` on the census side block. New NEI2 container; legacy NEIF
   archives remain accepted by the decoder.

Private commit: see `research/current`; roll back to `1490275` for v4.

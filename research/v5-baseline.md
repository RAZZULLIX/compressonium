# v5 full-enwik9 baseline

Local reference machine: AMD Ryzen 9 5950X, 32 logical CPUs, 125 GB RAM.

| Version | Enwik9 archive | Encode | Decode | Helper peak RSS | Exact |
|---|---:|---:|---:|---:|---|
| v4 baseline (`1490275`) | 127,721,567 B | 487.59 s | 409.96 s | 7.81 GB | yes |
| v5b (best_lite, wave1) | 127,069,782 B | 448.00 s | 386.79 s | 7.86 GB | yes |
| v5c (+mixer-only, wave2) | 127,014,035 B | 455.03 s | 394.54 s | 7.86 GB | yes |
| v5d (+wave3 transforms) | 126,783,002 B | 453.01 s | 396.73 s | 7.86 GB | yes |
| v5e (+wave4, fast transforms, bulk IO) | 126,738,329 B | 444.59 s | 379.20 s | 7.86 GB | yes |
| **v5f (current: +2-bit prefetch/native helper)** | **126,738,329 B** | **440.60 s** | **358.41 s** | **7.85 GB** | yes |

vs v4: **−983,238 B (−0.770%)**, encode **−46.99 s**, decode **−51.55 s**.
vs v5e: archive byte-identical; encode **−3.99 s**, decode **−20.79 s**.
vs v5b: **−331,453 B**, encode **−7.40 s**, decode **−28.38 s** — faster and smaller.

Verified on the full 1,000,000,000-byte enwik9 input through the complete
`compressonium.neif` wrapper. Restored SHA-256:
`159b85351e5f76e60cbe32e04c677847a9ecba3adc79addab6f4c6c7aa3744bc`.
Archive SHA-256:
`a68fea3db9f55018fc9f1bf82a1de02e6258d25953865e59901df4a81a974e26`.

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
   redirected-link extension, consecutive author/timestamp-day markers;
   wave4 header revision-ID interpolation residual. NEI5 container;
   NEI4/NEI3/NEI2/NEIF legacy decode retained.
4. **Transform speed:** AVX2 marker scans, memchr bulk copies, fast page-end
   scanning, allocation-free label encoder, reserved/reused vectors; bulk
   archive/helper I/O reads (ready transform 5.06s→1.88s, inverse 5.64s→1.59s).
5. **Helper speed (v5f):** two-bit-ahead decoder prefetch over both next-bit
   branches, 60-byte mixer second-cache-line prefetch, cached per-byte SSE3
   context/blend constants, simplified SSE interpolation, branchless
   bitLearnModel update; helper built `-march=native -fno-stack-protector`.

Private commit: see `research/current`; roll back to `1490275` for v4.

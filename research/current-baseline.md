# Current full-enwik9 baseline

Reference machine: AMD Ryzen 9 5950X, 32 logical CPUs, 125 GB RAM, Linux x86-64.

The **default** shipped baseline is **WRS6 profile 4 (NEI9 max)** and **fast mode 40**;
the **best full-enwik9 archive** is **WRS6 profile 8 (MCM 0.85 + previous-line context + online number memory)** (`c --profile 8`).
The full history and rejected arms are in [`experiment-log.tsv`](experiment-log.tsv).

## Authoritative full-pipeline results

Timing convention: **Encode** is the complete wall time from the
1,000,000,000-byte enwik9 input to the final archive; **Decode** is the complete
wall time from that archive back to the exact 1,000,000,000-byte output. Max RAM
is the peak live process-tree RSS (wrapper plus workers). Every row restored
enwik9 byte-exact (SHA-256
`159b85351e5f76e60cbe32e04c677847a9ecba3adc79addab6f4c6c7aa3744bc`).

| Configuration | Compressed size | Encode | Decode | Max RAM (enc / dec) |
|---|---:|---:|---:|---:|
| Max path - `N=1` (`--profile 8`: profile 7 + previous-line p15 context + online number memory, PGO/ICF helper) | 123,087,404 B | 587.20 s | 513.92 s | 8.09 / 8.09 GB |
| **Max path — `N=1` (`--profile 7` optimized MCM 0.85: DMC + V3 cache + QzW1O2 drop)** | **123,255,132 B** | **606.44 s** | **548.85 s** | **8.03 / 8.03 GB** |
| Max path — `N=1` (`--profile 6`: WRS6 word-label + active mixer init + induction cache) | 123,458,285 B | 577.16 s | 517.50 s | ~7.97 / ~7.97 GB |
| Max path — `N=1` (`--profile 5`: WRS6 word-label model) | 123,581,139 B | 564.18 s | 502.34 s | ~7.97 / ~7.97 GB |
| Max path — `N=4` + `--wrt --primer-mb 224` (`--profile 6`, CWR3) | 124,189,446 B | 441.25 s | 394.06 s | ~8.24 / ~7.78 GB |
| Max path — `N=4` + `--wrt` (`--profile 6`, CWR3) | 124,497,212 B | 392.92 s | 337.32 s | ~8.09 / ~7.74 GB |
| Max path — `N=1` default (WRS6 profile 4: profile 3 + markup SSE3 + SCOWL dict + prec13 + warm prime) | 124,599,712 B | 449.21 s | 395.53 s | ~10.2 / ~8.1 GB |
| Max path — `N=8` + `--wrt` (`--profile 6`, CWR3) | 124,700,273 B | 443.81 s | 400.97 s | ~8.17 / ~7.74 GB |
| Max path — `N=2` + `--wrt` (`--profile 6`, CWR3) | 124,814,923 B | 371.06 s | 306.87 s | ~7.78 / ~7.74 GB |
| Max path — `N=1` (`--no-candc`, WRS4 profile 3) | 124,882,776 B | 457.06 s | 380.78 s | 10.68 / 8.22 GB |
| Max path — `N=4` + `--wrt --primer-mb 224` (profile 4) | 125,665,957 B | 360.49 s | 305.83 s | 34.82 / 30.87 GB |
| Max path — `N=1` (`--no-wrt`, NEI9 p3d) | 125,878,430 B | 422.92 s | 357.74 s | 10.50 / 8.42 GB |
| Max path — `N=4` + `--wrt` (profile 4, fast max) | 125,981,046 B | 311.62 s | 251.21 s | 34.32 / 30.71 GB |
| Max path — `N=4` (`--splits 4`) | 126,801,248 B | 314.18 s | 234.94 s | 57.76 / 38.29 GB |
| Max path — `N=8` (`--splits 8`) | 127,308,035 B | 344.81 s | 283.58 s | 65.89 / 61.02 GB |
| Max path — `N=2` (`--splits 2`) | 127,316,599 B | 276.04 s | 210.92 s | 17.61 / 15.47 GB |
| **Fast path — `N=1` (`--splits 1`, single chunk)** | **157,318,364 B** | **21.77 s** | **5.90 s** | **5.36 / 4.52 GB** |
| **Fast path — `N=8` (`--splits 8`, built-in chunks)** | **172,759,280 B** | **16.17 s** | **5.18 s** | **6.41 / 4.21 GB** |

## Included components

1. **cmix_stream -e (NEIF_STOP_READY=1):** census transform, split4, article
   reorder, PHDA9 preprocessing, comment/page-form handling, ISBN check-digit
   packing, and the remaining cmix-neif top-6 preprocessing.
2. **NEI9 outer waves:** wave 1 side RLE/ASCII coding (titledup disabled in
   NEI9); wave 2 header contributor-ID delta and side columnar transpose
   (redirdup disabled in NEI9); wave 3 piped-link relation coding, redirect
   extension, header author/day markers; wave 4 revision-ID interpolation
   residual; wave 5 extended title echo; wave 6 header timestamp median-slope
   predictor; wave 7 category sort-key/year echo and computed unit-conversion
   echo.
3. **MCM 0.84 `-q12` max helper:** 13 text contexts including Order-4/2/3/5,
   Bracket, Interval, Word-1, Interval-2, Order-1, QzInd1, QzWordSkip, Order-7
   and Ind0; memory level 12; SSE3 8-state calibration (blend 6); match model
   order 7; LZP minimum 32; match cap 32; mixer rates 1800/34; dictionary
   filter `dmin=5, n1=64, n2=32`; page-boundary resets (word/interval/match,
   QzInd1 dirty-list clear, Ind0, recent bytes) with literal `</page>\n`
   dictionary bypass; range coder; two-bit-ahead decoder prefetch; helper built
   with `-march=native -fno-stack-protector`. Legacy `kTypeCMQzS2` archives
   remain decodable.
5. **WRS6 profile 4 (single-stream default):**
   - Replaces the WRT dictionary asset with a license-clean SCOWL-extended
     `english.dic.mcm` (163,880 B; base 54,857 fx2 words + 10,503
     `wamerican-small` SCOWL words; provenance/license under
     `src/third_party/fx2wrt/provenance/`).
   - Adds 13-bit probability precision, a warm-start dictionary prime before
     the MCM body, and MCM-packed dictionary materialization (decoded once
     per wrapper run and cached for the run).
   - WRS6 archive: 124,605,656 B (-49,086 B vs WRS5 profile 3); full decode
     exact; legacy WRS3/WRS4/WRS5/CMS/CWR decoding preserved.
   - WRS6 profile 4 adds markup-aware SSE3 contexts (split markup-depth and
     match-length flags) and remains the default single-stream `c` profile:
     124,599,712 B (-5,944 B vs profile 3), encode 449.21 s, decode 395.53 s,
     exact; WRS6 profile 3 remains decodable via the archive profile byte.
   - **Profile 5 (`--profile 5`)** adds the online log-bilinear `word_label`
     model as a 14th MCM mixer input over the 65,360-word WRT dictionary
     (D=96, kCtx=16, AVX2/low-byte fixed-order reduction): 123,581,139 B,
     encode 564.18 s, decode 502.34 s, exact.
   - **Profile 6 (`--profile 6`)** adds active 14-input mixer initialization
     (the word-label weight starts balanced with the 13 contexts) and a
     deterministic 64K-entry direct-mapped word induction cache (mode 3,
     bias 3.0): **123,458,285 B**, encode **577.16 s**, decode **517.50 s**,
     exact. Profile 6 full decode is 82.50 s under the 600 s limit. WRT splits
     (`--profile 5|6 --splits N --wrt`) use the CWR3 payload; profile 6 split
     results on the same local reference machine: N=4 + primer224 124,189,446 B
     (441.25 s / 394.06 s), N=4 124,497,212 B (392.92 s / 337.32 s), N=8
     124,700,273 B (443.81 s / 400.97 s), N=2 124,814,923 B (371.06 s / 306.87 s),
     all exact.
   - **Profile 7 (`--profile 7`, MCM 0.85)** adds the bitwise DMC state graph as
     the 14th active mixer input, a 2^19 direct-mapped four-depth induction cache,
     slot-preserving QzW1O2 match removal, and lossless speed work (compile-time
     DMC specialization, fused/early-exit lookup, prefetch, THP, 64 B mixer
     layout): **123,255,132 B**, encode **606.44 s**, decode **548.85 s**,
     exact. Local full decode is 51.15 s under the 600 s limit and the archive
     is 203,153 B smaller than profile 6; speed overhead versus profile 6 is
     5.07% encode and 6.06% decode. Profiles 3-6 remain bit-identical and
     decode-compatible.
   - **Profile 8 (`--profile 8`)** adds two research mechanisms on top of
     profile 7: a p15 general previous-line context (byte at the same column
     plus left/right neighbors, last byte, capped column index) through a
     16-weight mixer input, and an online number-memory fast path folded into
     the existing Word1 context during digit runs (no extra mixer weight).
Profile 7 remains bit-identical and decodable. The current PGO/ICF/WordLabel-L1
helper build for profile 8 was verified on full enwik9 at 123,087,404 B,
encode 587.20 s, decode 513.92 s, exact; Clang-17 PGO, LLD ICF, cached p15-slot,
WordLabel L1 prefetch, and compile-time profile-8 ProcessBits specialization
keep the archive bit-identical to the prior profile-8 build; see the table
above and `experiment-log.tsv`.
6. **Fast mode 40:** page-ID delta, extended title echo with disambiguation
   base markers, normalized link-relation coding, title-word echo (CAP/UPPER
   variants), numeric tokenizer (URL tokens disabled after full-enwik9
   ablation), reversible XML header tokenizer, libbsc BWT/QLFC backend, AVX2
   scanners, buffer reuse and deferred-copy transform optimization, QLFC block
   cap equal to thread count, and exact-output page-ID decode reservation.

## Program sizes (decompressor-side assets)

- Packed max wrapper + embedded helper: `build/compressonium.neif` - **986,608 B** (xz+BCJ dual payload; profiles up to 8; wrapper 659,080 B stripped payload + helper 2,500,944 B payload)
- Packed helper dispatch script: `build/mcm084/mcm-text` - **203 B** (invokes the embedded helper payload)
- Development MCM helper binary: `src/third_party/mcm084/mcm-text` - **917,992 B** (retained for source builds/tests and used as packer input; not required by the packed runtime wrapper)
- WRT dictionary asset: `src/third_party/fx2wrt/english.dic.mcm` — **163,880 B**
- Fast binary: `build/compressonium` — **1,926,696 B** (built-in `--splits N` fast chunking; CMP4 container for N>1)

Accounting: current shipped max runtime assets = 1,150,691 B (packed wrapper 986,608 + dispatch 203 + dictionary 163,880). Best profile 8 archive+assets = **124,238,095 B** vs profile 7 archive+assets 124,441,263 B = **-203,168 B**. Relative to profile 7: archive -167,728 B and runtime assets -35,440 B. Relative to the previous profile-8 build: packed wrapper -25,032 B (Clang PGO profile, LLD ICF, reduced unwind tables, and WordLabel L1 prefetch alongside the earlier LTO/cached-slot/profile-8 specialization). Profile 7 remains available and decodable. Profile 5 archive+current-runtime-assets total = 124,767,270 B. Profile 6 WRT split archive+assets totals with current runtime assets: N=4 + primer224 125,375,577 B, N=4 125,683,343 B, N=8 125,886,404 B, N=2 126,001,054 B.

For profile 5/6/7/8 rows, RAM values in the table are `/usr/bin/time` observed
wrapper/helper maxrss converted to GB (KB/1e6, same convention as the table);
for split rows this is not a process-tree sum and tree peaks were not
separately sampled. For the profile 4 `N=4 --primer-mb 224` row, encode tree
RSS is from a same-build run; the encode single-process peak was 8.12 GB.
Packed-asset startup overhead was measured locally at +42.47 ms total in 40
repetition medians; accepted as sub-second and negligible versus full-enwik9
runtime. The development helper binary remains tracked for tests and rebuilds,
but the runtime wrapper uses its embedded helper payload.

Note: single-stream `c` defaults to **WRS6 profile 4** (WRS5 profile 3 base + SCOWL-extended MCM-packed WRT dictionary + 13-bit probability precision + warm-start dictionary prime + markup-aware SSE3); `--profile 5` adds word-label; `--profile 6` adds active mixer init + induction cache; `--profile 7` adds DMC + upgraded cache + match-slot pruning; `--profile 8` adds previous-line context + online number memory to profile 7; `--profile 3` selects the prior WRS6 stack; `--no-candc` selects WRS4 profile 3; `--legacy-wrs3` selects WRS3; `--no-wrt` selects plain NEI9 p3d (`kTypeCMQzS3`). The page-reset profile is also used by split-lite `CMSL`/`CMSM` for `N=2/4/8`; `--wrt` splits use `CWR2` (profiles 3/4) or `CWR3` (profiles 5/6). WRS5/WRS4 use a versioned `WRS5`/`WRS4` + raw-length + profile-id header (profiles 0 p3d, 1 Order1-off, 2 M4b, 3 M4b+Order1-off); WRS5 additionally applies the reversible candC code-byte transform; WRS6 profiles 3-6 use the stacked profile-id header with `MCM_PREC13=1` precision and the appropriate profile flags; legacy archives remain decodable. WRS6 profile 4 full result on the reference machine (AMD Ryzen 9 5950X, 125 GB RAM): archive 124,599,712 B (-5,944 B vs WRS6 profile 3), encode 449.21 s, decode 395.53 s, helper single-process peak 7.85/7.85 GB, exact SHA `159b8535...3744bc`; assets: wrapper 290,348 + helper 890,960 + dict 163,880 = 1,345,188 B (-59,329 B vs prior assets). Legacy `CMS1`–`CMS9`, `CMSA`, `CWR1`, `CWR2`, `WRS3`, `WRS4`, and `WRS5` payloads decode with their original behavior. SCOWL dictionary provenance and license notices are in `src/third_party/fx2wrt/provenance/`; no Norvig/Google/LDC data is shipped. `make test-legacy` covers embedded CWR1/CWR2/CMS4/CMSA fixtures and pattern-length rejection; `make test-wrs6` covers WRS6 stack header/profile/prime/legacy WRS5 checks. Fast page-pattern scanning is bit-identical to the prior scan, a failed communicating split returns an error instead of silently falling back to classic chunks, and `N=4 --primer-mb 224` is a tighter fast-max option. Encode tree RSS for `N=4 --primer-mb 224` is from a same-build 12-thread/61 GB secondary test host; reference encode single-process peak was 8.12 GB.

## Guardrails

- Maintain exact enwik9 SHA-256 on every full-pipeline candidate.
- Do not regress default speed or ratio without an explicit user decision.
- Official table timings are measured locally on the reference machine, one
  configuration at a time (no concurrent heavy jobs).
- Keep decode under 600 s; profile 8 single-stream is at 513.92 s and profile 7 remains at 548.85 s.
- Keep legacy archive decoding working (`NEIF`, `NEI2`–`NEI8`, WRS3–WRS6,
  CWR1–CWR3, fast modes 13–15 and 36–39; WRS6 profile 7 archives remain decodable).

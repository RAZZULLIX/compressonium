# Historical core-stage baselines (v1–v4)

This file is a historical record of early MCM core-stage measurements. The
current full-pipeline baseline is in
[`current-baseline.md`](current-baseline.md). Rows below are retained for
chronology and are not current defaults.

Reference machine: local AMD Ryzen 9 5950X (16C/32T, Linux x86-64), one core pinned
with `taskset -c 4`, `GLIBC_TUNABLES=glibc.malloc.hugetlb=1`.
Input: the 806,500,554-byte combined NEIF stream `comb_full.bin`
(md5 `91bf7e2b750a8ea70b759816592770b1`).

These are MCM core-stage timings only: they exclude `cmix_stream` preprocessing
and the NEIF inverse chain. Per the repository timing convention, user-facing
Encode/Decode numbers are full-pipeline times. Every version round-trips exact.

| Version | Commit | Configuration | Archive (B) | Delta vs v1 | Encode | Decode | Peak RSS enc / dec |
|---|---|---|---:|---:|---:|---:|---:|
| v1 | `f08a9db` | Qz profile, `-q11` (mem 11), SSE blend 14 | 128,299,803 | — | 420.36 s (7:00.36) | 413.83 s (6:53.83) | 6.28 / 6.27 GB |
| v2 (default baseline) | `9efab04` | Qz profile, `-q12` (mem 12), SSE blend 8, encode-side bit prefetch | **128,011,121** | **-288,682 B (-0.225%)** | **415.52 s (6:55.52)** | **408.85 s (6:48.85)** | 7.82 / 7.81 GB |
| v3 (`--wrt` opt-in) | this commit | WRT transform + Qz `bodyenc_qz`/`bodydec_qz` (mem 12, SSE blend 8, encode prefetch), `WRS2` | **127,401,463** | **-898,340 B (-0.700%) vs v1; -609,658 B (-0.476%) vs v2** | **412.93 s (6:52.93)** (WRT 21.53 s + bodyenc 391.40 s) | **426.44 s (7:06.44)** (bodydec 410.32 s + WRT inverse 16.12 s) | 7.80 / 7.81 GB (+1.29 GB WRT pass) |
| v4 (historical) | `82e3853` | Qz v2: QzW1O2→Order7, LZP min 28, dictionary min word length 2, num1=64, O3 cmix_stream | **127,721,567** | **-578,236 B (-0.450%) vs v1; -229,887 B (-0.180%) vs v2** | **487.59 s (8:07.59)** full pipeline | **409.96 s (6:49.96)** full pipeline | 7.81 / 7.80 GB helper process peak |

Notes:
- At that stage v2 was faster on both encode and decode and 288,682 B smaller; it superseded v1.
- Legacy `kTypeCMQz` archives (v1) still decode exactly with the new helper.
- `-q12` raises memory level to 12 (4 GB -> 8 GB hash area); RSS grows ~1.5 GB.
- v3 is opt-in: `--wrt` (or `COMPRESSONIUM_WRT=1`) now emits `WRS2` with the Qz profile; legacy `WRS1` archives still decode through the old body path. v3 is 0.48% smaller than v2 and its encode is 2.6 s faster, but its decode is 17.6 s slower (+4.3%) due to the WRT inverse pass, so v2 remained the default at that stage.

## Full-pipeline reference (local machine, real enwik9)

This table follows the repository timing convention: Encode runs from the
1,000,000,000-byte input to the final NEIF archive, Decode runs from that
archive back to the exact 1,000,000,000-byte output.

| Version | Commit | Compressed size | Encode | Decode | Max RAM |
|---|---|---:|---:|---:|---:|
| v2 default | `9efab04` | **127,951,454 B** | **531.90 s (8:51.90)** | **421.69 s (7:01.69)** | **9.64 GB** |
| v4 historical | `82e3853` | **127,721,567 B** | **487.59 s** | **409.96 s** | **9.63 GB** |

- Decompressor programs (excluded from compressed size): NEIF wrapper
  221,844 B + MCM helper 859,896 B = **1,081,740 B** (optional WRT dictionary
  229,709 B when `--wrt` is used).
- Ratio vs 1,000,000,000 B input: **12.772%** (v4); v2 was 12.795%.
- v2 Max RAM was monitored peak total process-tree RSS: encode 9,418,016 KB
  (9.64 GB), decode 8,192,684 KB (8.39 GB). The v4 row uses the same helper
  process peak (7,806,928 KB encode / 7,798,332 KB decode) plus the wrapper
  allocation (~1.60 GB encode / ~0.38 GB decode), giving ≈9.63 GB.
- v4 local full-pipeline timings: encode 487.59 s (user 473.87 s), decode
  409.96 s (user 411.95 s), restores enwik9 byte-exact; helper process peak
  RSS 7,806,928 KB encode / 7,798,332 KB decode.
- v4 core slice (canonical 64 MiB canonical s1): 12,061,589 B vs 12,093,112 B
  baseline (-31,523 B, -0.261%); encode 34.93 s vs 35.72 s, decode 34.28 s.
- v4 tested exact on full canonical remote run (archive 127,721,543 B raw,
  decode wall 287.27 s remote) and local full pipeline.
- Restored enwik9 SHA-256: `159b85351e5f76e60cbe32e04c677847a9ecba3adc79addab6f4c6c7aa3744bc`.
- This row comes from one clean local run with a 0.25 s process-tree RSS
  sampler covering the full wrapper workflow (encode and decode).
- v3 (`--wrt`) full-pipeline timing has not been rerun yet; its core-stage
  measurements are in the table above.
- Reserve only (not integrated): LZP minimum length 16 tested on full core
  stream gave 127,996,750 B (-14,371 B) for the normal path but +3,893 B worse
  for WRT; held out of the baseline.
- Further remote-only screens rejected on full core stream: mixer update-rate
  `base=38` gave 128,044,734 B (+33,613 B worse) and combined with LZP16 gave
  128,029,125 B; LZP/NormalSSE blend sweep and Qz learning-rate sweep had no
  gain; WRT submin variants had no gain. Full WRS2 harness payload test was
  exact (127,401,475 B payload).

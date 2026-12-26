# Core baseline history (MCM core stage)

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
| v2 (default baseline) | this commit | Qz profile, `-q12` (mem 12), SSE blend 8, encode-side bit prefetch | **128,011,121** | **-288,682 B (-0.225%)** | **415.52 s (6:55.52)** | **408.85 s (6:48.85)** | 7.82 / 7.81 GB |

Notes:
- v2 is faster on both encode and decode and 288,682 B smaller; it is the new baseline.
- Legacy `kTypeCMQz` archives (v1) still decode exactly with the new helper.
- `-q12` raises memory level to 12 (4 GB -> 8 GB hash area); RSS grows ~1.5 GB.

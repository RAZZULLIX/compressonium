#!/usr/bin/env python3

# Copyright (c) 2026 LABORATORI RAZZULLIX SRL <https://laboratorirazzullix.it>
# SPDX-License-Identifier: GPL-3.0-or-later
#
# This file is part of Compressonium. It is free software: you can redistribute
# it and/or modify it under the terms of the GNU General Public License as
# published by the Free Software Foundation, either version 3 of the License,
# or (at your option) any later version. Distributed WITHOUT ANY WARRANTY;
# see LICENSE for the full terms.
"""Score a compression candidate: compressed size + median timings.

Modes:
  full    - candidate archive is the final compressed file
  backend - candidate output is a transformed stream; a fixed reference
            backend compresses that stream. compressed_bytes is the backend
            output size; compress_ms/decompress_ms are candidate transform
            timings. Exact round-trip is checked on every trial.
"""
from __future__ import annotations
import hashlib, json, statistics, subprocess, sys, time
from pathlib import Path

def digest(p: Path) -> str:
    h = hashlib.sha256()
    with open(p, "rb") as f:
        for b in iter(lambda: f.read(1 << 20), b""):
            h.update(b)
    return h.hexdigest()

def fail(msg: str) -> int:
    print(f"SCORE FAIL: {msg}", file=sys.stderr)
    return 1

def main() -> int:
    if len(sys.argv) < 4:
        print("usage: score.py <artifact> <project_dir> <workdir>", file=sys.stderr)
        return 2
    artifact, pdir, workdir = Path(sys.argv[1]), Path(sys.argv[2]), Path(sys.argv[3])
    workdir.mkdir(parents=True, exist_ok=True)
    cfg = json.loads((pdir / "harness" / "harness.json").read_text(encoding="utf-8"))
    inp = pdir / cfg.get("score_file", "data/score.bin")
    if not inp.exists():
        return fail(f"missing score file {inp}")
    mode = cfg.get("mode", "full")
    trials = int(cfg.get("trials", 3))
    timeout = float(cfg.get("run_timeout_s", 15))
    backend = cfg.get("backend")
    bargs = list(cfg.get("backend_args") or [])
    backend_cmd = cfg.get("backend_cmd")
    sizes, ctimes, dtimes = [], [], []
    for t in range(trials):
        cpath = workdir / f"score_{t}.c"
        rpath = workdir / f"score_{t}.r"
        bpath = workdir / f"score_{t}.b"
        for p in (cpath, rpath, bpath):
            try: p.unlink()
            except FileNotFoundError: pass
        t0 = time.perf_counter()
        try:
            r = subprocess.run([str(artifact), "c", str(inp), str(cpath)], timeout=timeout, capture_output=True, text=True)
        except subprocess.TimeoutExpired:
            return fail(f"compress timed out after {timeout:g}s (trial {t+1})")
        t1 = time.perf_counter()
        if r.returncode != 0:
            return fail(f"compress rc={r.returncode}: {r.stderr[-1000:]}")
        if not cpath.exists():
            return fail("compress produced no output")
        if mode == "backend":
            if backend_cmd:
                cmd = []
                for x in backend_cmd:
                    s = str(x).replace("{in}", str(cpath)).replace("{out}", str(bpath))
                    if s.startswith("harness/"):
                        s = str(pdir / s)
                    cmd.append(s)
            else:
                if not backend:
                    return fail("backend mode without backend binary")
                bexe = pdir / backend
                if not bexe.exists():
                    return fail(f"missing backend binary {backend}")
                cmd = [str(bexe), "e", str(cpath), str(bpath), *bargs]
            try:
                rb = subprocess.run(cmd, timeout=timeout, capture_output=True, text=True)
            except subprocess.TimeoutExpired:
                return fail(f"backend timed out after {timeout:g}s")
            if rb.returncode != 0 or not bpath.exists():
                return fail(f"backend rc={rb.returncode}: {rb.stderr[-800:]}")
            comp_bytes = bpath.stat().st_size
        else:
            comp_bytes = cpath.stat().st_size
        try:
            r2 = subprocess.run([str(artifact), "d", str(cpath), str(rpath)], timeout=timeout, capture_output=True, text=True)
        except subprocess.TimeoutExpired:
            return fail(f"decompress timed out after {timeout:g}s (trial {t+1})")
        t2 = time.perf_counter()
        if r2.returncode != 0:
            return fail(f"decompress rc={r2.returncode}: {r2.stderr[-1000:]}")
        if not rpath.exists():
            return fail("decompress produced no output")
        if inp.stat().st_size != rpath.stat().st_size or digest(inp) != digest(rpath):
            return fail("roundtrip mismatch during scoring")
        sizes.append(comp_bytes)
        ctimes.append((t1 - t0) * 1000.0)
        dtimes.append((t2 - t1) * 1000.0)
    cms = statistics.median(ctimes)
    dms = statistics.median(dtimes)
    cbytes = int(statistics.median(sizes))
    print(f"compressed_bytes={cbytes}")
    print(f"compress_ms={cms:.3f}")
    print(f"decompress_ms={dms:.3f}")
    print(f"codec_ms={cms + dms:.3f}")
    print(f"input_bytes={inp.stat().st_size}")
    return 0

if __name__ == "__main__":
    raise SystemExit(main())

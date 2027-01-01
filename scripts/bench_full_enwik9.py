#!/usr/bin/env python3

# Copyright (c) 2026 LABORATORI RAZZULLIX SRL <https://laboratorirazzullix.it>
# SPDX-License-Identifier: GPL-3.0-or-later
#
# This file is part of Compressonium. It is free software: you can redistribute
# it and/or modify it under the terms of the GNU General Public License as
# published by the Free Software Foundation, either version 3 of the License,
# or (at your option) any later version. Distributed WITHOUT ANY WARRANTY;
# see LICENSE for the full terms.
"""Same-machine full-enwik9 benchmark for Compressonium modes.

Reports elapsed time, throughput, peak RSS, exact SHA-256 round-trip, archive
size, and total size including decompressor-side assets. Uses /usr/bin/time -v
so peak RSS covers the whole process. Full-enwik9 runs are intended only for
integrated milestones, not per-feature screening.
"""
from __future__ import annotations

import argparse
import hashlib
import json
import os
import re
import shutil
import subprocess
import sys
import tempfile
import time
from pathlib import Path


def parse_time_v(text: str) -> dict:
    elapsed = None
    rss_kb = None
    m = re.search(r"Elapsed \(wall clock\) time.*?:\s*([0-9:.]+)", text)
    if m:
        parts = [float(x) for x in m.group(1).split(":")]
        elapsed = 0.0
        for p in parts:
            elapsed = elapsed * 60.0 + p
    m = re.search(r"Maximum resident set size \(kbytes\):\s*(\d+)", text)
    if m:
        rss_kb = int(m.group(1))
    return {"elapsed_s": elapsed, "peak_rss_kb": rss_kb}


def run_timed(cmd: list[str]) -> tuple[int, str, str, dict, float]:
    start = time.perf_counter()
    p = subprocess.run(["/usr/bin/time", "-v", *cmd], capture_output=True, text=True)
    wall = time.perf_counter() - start
    return p.returncode, p.stdout, p.stderr, parse_time_v(p.stderr), wall


def sha256_file(path: Path) -> str:
    h = hashlib.sha256()
    with path.open("rb") as f:
        for chunk in iter(lambda: f.read(8 << 20), b""):
            h.update(chunk)
    return h.hexdigest()


def main() -> int:
    ap = argparse.ArgumentParser()
    ap.add_argument("--mode", default="c")
    ap.add_argument("--binary", default=None)
    ap.add_argument("--dict", default=str(Path(__file__).resolve().parent.parent / "src" / "third_party" / "fx2wrt" / "english.dic.mcm"))
    ap.add_argument("--archive", default=None)
    ap.add_argument("--restored", default=None)
    ap.add_argument("--splits", type=int, default=None,
                    help="encoder split count for neif mode (decoder reads count from archive)")
    ap.add_argument("input")
    ap.add_argument("--skip-decompress", action="store_true")
    args = ap.parse_args()

    inp = Path(args.input)
    private_dir = None
    if args.archive is None or args.restored is None:
        private_dir = Path(tempfile.mkdtemp(prefix="compressonium_bench_"))
    arc = Path(args.archive) if args.archive is not None else private_dir / "archive.cmp"
    out = Path(args.restored) if args.restored is not None else private_dir / "restored.out"
    binary = Path(args.binary) if args.binary is not None else (
        Path(__file__).resolve().parent.parent / "build" /
        ("compressonium.neif" if args.mode == "neif" else "compressonium"))
    args.binary = str(binary)
    if not inp.is_file():
        print(f"missing input {inp}", file=sys.stderr)
        return 2
    if not binary.is_file():
        print(f"missing binary {binary}", file=sys.stderr)
        return 2
    if arc.resolve() == inp.resolve() or out.resolve() == inp.resolve():
        print("archive/restored path must not overwrite the input", file=sys.stderr)
        return 2
    if arc.resolve() == out.resolve():
        print("archive and restored paths must differ", file=sys.stderr)
        return 2
    for p in (arc, out):
        if p.exists():
            p.unlink()

    enc_cmd = [args.binary, "c" if args.mode == "neif" else args.mode]
    if args.mode == "neif" and args.splits is not None:
        enc_cmd += ["--splits", str(args.splits)]
    enc_cmd += [str(inp), str(arc)]
    c_rc, _, c_err, c_t, c_wall = run_timed(enc_cmd)
    if c_rc != 0 or not arc.exists():
        print(f"compression failed rc={c_rc}\n{c_err[-2000:]}", file=sys.stderr)
        return 1

    input_bytes = inp.stat().st_size
    archive_bytes = arc.stat().st_size
    result = {
        "mode": args.mode,
        "splits": args.splits if args.mode == "neif" else None,
        "input_bytes": input_bytes,
        "archive_bytes": archive_bytes,
        "ratio": archive_bytes / input_bytes if input_bytes else None,
        "compress_wall_s": c_wall,
        "compress_elapsed_s": c_t["elapsed_s"],
        "compress_MBps": (input_bytes / 1e6) / c_t["elapsed_s"] if c_t["elapsed_s"] else None,
        "compress_peak_rss_kb": c_t["peak_rss_kb"],
        "restore_exact": None,
        "decompress_wall_s": None,
        "decompress_elapsed_s": None,
        "decompress_MBps": None,
        "decompress_peak_rss_kb": None,
    }
    if not args.skip_decompress:
        d_rc, _, d_err, d_t, d_wall = run_timed([args.binary, "d", str(arc), str(out)])
        if d_rc != 0 or not out.exists():
            print(f"decompression failed rc={d_rc}\n{d_err[-2000:]}", file=sys.stderr)
            return 1
        result.update({
            "decompress_wall_s": d_wall,
            "decompress_elapsed_s": d_t["elapsed_s"],
            "decompress_MBps": (input_bytes / 1e6) / d_t["elapsed_s"] if d_t["elapsed_s"] else None,
            "decompress_peak_rss_kb": d_t["peak_rss_kb"],
        })
        result["sha256_input"] = sha256_file(inp)
        result["sha256_restored"] = sha256_file(out)
        result["restore_exact"] = result["sha256_input"] == result["sha256_restored"]
        if not result["restore_exact"]:
            print("ROUNDTRIP MISMATCH", file=sys.stderr)
            return 1

    decomp_files = []
    # Only explicit WRT fast modes need the external WRT dictionary. The
    # default fast mode `c` selects the current wiki mode without WRT, and the
    # max `neif` path carries its own helper/profile assets.
    wrt_modes = {"cwrt", "cwrtwiki", "cwrtwikinumeric",
                 "cwrtwikinumericcensus", "cwrtwikinumericcensusrev"}
    assets = [Path(args.binary)]
    if args.mode in wrt_modes:
        assets.append(Path(args.dict))
    if args.mode in ("cmcm083", "cmcm083fl"):
        helper = Path(__file__).resolve().parent.parent / "src" / "third_party" / "mcm083" / "mcm-text"
        if helper.is_file():
            assets.append(helper)
    if args.mode == "cmcm084fl":
        helper = Path(__file__).resolve().parent.parent / "src" / "third_party" / "mcm084" / "mcm-text"
        if helper.is_file():
            assets.append(helper)
    if args.mode == "neif":
        wdict = Path(args.dict)
        if wdict.is_file():
            assets.append(wdict)
    for p in assets:
        if p.is_file():
            decomp_files.append({"path": str(p), "bytes": p.stat().st_size})
    result["decompressor_files"] = decomp_files
    result["decompressor_overhead_bytes"] = sum(f["bytes"] for f in decomp_files)
    result["total_bytes_with_decompressor"] = archive_bytes + result["decompressor_overhead_bytes"]
    if private_dir is not None:
        shutil.rmtree(private_dir, ignore_errors=True)
    print(json.dumps(result, indent=2))
    return 0


if __name__ == "__main__":
    raise SystemExit(main())

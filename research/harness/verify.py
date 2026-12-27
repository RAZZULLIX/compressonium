#!/usr/bin/env python3

# Copyright (c) 2026 LABORATORI RAZZULLIX SRL <https://laboratorirazzullix.it>
# SPDX-License-Identifier: GPL-3.0-or-later
#
# This file is part of Compressonium. It is free software: you can redistribute
# it and/or modify it under the terms of the GNU General Public License as
# published by the Free Software Foundation, either version 3 of the License,
# or (at your option) any later version. Distributed WITHOUT ANY WARRANTY;
# see LICENSE for the full terms.
"""Verify a compression candidate: c(input)->archive, d(archive)->identical output."""
from __future__ import annotations
import hashlib, json, subprocess, sys
from pathlib import Path

def digest(p: Path) -> str:
    h = hashlib.sha256()
    with open(p, "rb") as f:
        for b in iter(lambda: f.read(1 << 20), b""):
            h.update(b)
    return h.hexdigest()

def main() -> int:
    if len(sys.argv) < 4:
        print("usage: verify.py <artifact> <project_dir> <workdir>", file=sys.stderr)
        return 2
    artifact, pdir, workdir = Path(sys.argv[1]), Path(sys.argv[2]), Path(sys.argv[3])
    workdir.mkdir(parents=True, exist_ok=True)
    cfg = {}
    hp = pdir / "harness" / "harness.json"
    if hp.exists():
        cfg = json.loads(hp.read_text(encoding="utf-8"))
    timeout = float(cfg.get("verify_timeout_s", 20))
    files = cfg.get("verify_files") or ["data/verify.bin"]
    for idx, rel in enumerate(files):
        inp = pdir / rel
        if not inp.exists():
            print(f"VERIFY FAIL: missing test file {rel}", file=sys.stderr)
            return 1
        cpath = workdir / f"verify_{idx}.c"
        rpath = workdir / f"verify_{idx}.r"
        for exe, label in (([str(artifact), "c", str(inp), str(cpath)], "compress"),
                           ([str(artifact), "d", str(cpath), str(rpath)], "decompress")):
            try:
                r = subprocess.run(exe, timeout=timeout, capture_output=True, text=True)
            except subprocess.TimeoutExpired:
                print(f"VERIFY FAIL: {label} timed out after {timeout:g}s on {rel}", file=sys.stderr)
                return 1
            except Exception as e:
                print(f"VERIFY FAIL: {label} error on {rel}: {e}", file=sys.stderr)
                return 1
            if r.returncode != 0:
                print(f"VERIFY FAIL: {label} rc={r.returncode} on {rel}: {r.stderr[-1200:]}", file=sys.stderr)
                return 1
        if not cpath.exists() or not rpath.exists():
            print(f"VERIFY FAIL: missing output on {rel}", file=sys.stderr)
            return 1
        if inp.stat().st_size != rpath.stat().st_size or digest(inp) != digest(rpath):
            print(f"VERIFY FAIL: roundtrip mismatch on {rel}", file=sys.stderr)
            return 1
    print(f"VERIFY OK: {len(files)} file(s) round-tripped exactly")
    return 0

if __name__ == "__main__":
    raise SystemExit(main())

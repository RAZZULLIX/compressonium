#!/usr/bin/env python3

# Copyright (c) 2026 LABORATORI RAZZULLIX SRL <https://laboratorirazzullix.it>
# SPDX-License-Identifier: GPL-3.0-or-later
#
# This file is part of Compressonium. It is free software: you can redistribute
# it and/or modify it under the terms of the GNU General Public License as
# published by the Free Software Foundation, either version 3 of the License,
# or (at your option) any later version. Distributed WITHOUT ANY WARRANTY;
# see LICENSE for the full terms.
"""Build a KAISEN compression candidate: g++ [extra C/C++ sources] -> artifact."""
from __future__ import annotations
import json, subprocess, sys
from pathlib import Path

def main() -> int:
    if len(sys.argv) < 5:
        print("usage: build.py <candidate> <artifact> <project_dir> <workdir>", file=sys.stderr)
        return 2
    cand, artifact, pdir, workdir = (Path(x) for x in sys.argv[1:5])
    workdir.mkdir(parents=True, exist_ok=True)
    cfg = {}
    hp = pdir / "harness" / "harness.json"
    if hp.exists():
        cfg = json.loads(hp.read_text(encoding="utf-8"))
    cxxflags = cfg.get("cxxflags") or ["-O3", "-march=native", "-std=c++17", "-pipe"]
    defines = [f"-D{x}" for x in (cfg.get("defines") or [])]
    includes = ["-I", str(pdir / "harness"), "-I", str(pdir / "harness" / "include")]
    objs = []
    def compile_one(src: Path, compiler: str, extra: list[str], suffix: str) -> bool:
        obj = workdir / (src.stem + suffix + ".o")
        cmd = [compiler, *extra, *includes, "-c", str(src), "-o", str(obj)]
        r = subprocess.run(cmd, capture_output=True, text=True)
        if r.returncode != 0:
            print(r.stderr[-6000:], file=sys.stderr)
            print(f"BUILD FAIL: extra source {src.name}", file=sys.stderr)
            return False
        objs.append(str(obj))
        return True
    for rel in cfg.get("extra_c_sources") or []:
        src = pdir / rel
        if not src.exists() or not compile_one(src, "gcc", ["-O3", "-march=native", "-std=c11", "-pipe"], "_c"):
            return 1
    for rel in cfg.get("extra_cpp_sources") or []:
        src = pdir / rel
        if not src.exists() or not compile_one(src, "g++", [*cxxflags], "_cpp"):
            return 1
    cmd = ["g++", *cxxflags, *defines, *includes, str(cand), *objs, "-o", str(artifact)]
    cmd.extend(cfg.get("link_flags") or [])
    r = subprocess.run(cmd, capture_output=True, text=True)
    if r.returncode != 0:
        print(r.stderr[-6000:], file=sys.stderr)
        print("BUILD FAIL: candidate", file=sys.stderr)
        return 1
    if not artifact.exists():
        print("BUILD FAIL: artifact not produced", file=sys.stderr)
        return 1
    print("BUILD OK")
    return 0

if __name__ == "__main__":
    raise SystemExit(main())

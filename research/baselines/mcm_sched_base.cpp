// Copyright (c) 2026 LABORATORI RAZZULLIX SRL <https://laboratorirazzullix.it>
// SPDX-License-Identifier: GPL-3.0-or-later
//
// This file is part of Compressonium. It is free software: you can redistribute
// it and/or modify it under the terms of the GNU General Public License as
// published by the Free Software Foundation, either version 3 of the License,
// or (at your option) any later version. Distributed WITHOUT ANY WARRANTY;
// see LICENSE for the full terms.
#include <bits/stdc++.h>
#include <unistd.h>
#include <limits.h>
#include <filesystem>
using namespace std;

// Baseline for v4 MCM block-scheduler feature: one single-stream MCM -m9
// invocation per archive. The harness compiles with REF_MCM_PATH pointing at
// the helper CLI; candidates may split input into blocks and run the helper
// in parallel, but must preserve exact round-trip and the ratio bound.

#ifndef REF_MCM_PATH
#define REF_MCM_PATH "harness/ref_mcm"
#endif

static vector<uint8_t> read_all(const string &path) {
    ifstream f(path, ios::binary);
    if (!f) { cerr << "cannot open " << path << "\n"; exit(1); }
    return vector<uint8_t>((istreambuf_iterator<char>(f)), istreambuf_iterator<char>());
}
static void write_all(const string &path, const vector<uint8_t> &v) {
    ofstream f(path, ios::binary);
    if (!f) { cerr << "cannot write " << path << "\n"; exit(1); }
    f.write(reinterpret_cast<const char*>(v.data()), (streamsize)v.size());
}
static void run_mcm(const vector<uint8_t> &in, vector<uint8_t> &out, bool decompress) {
    char tmpl[] = "/tmp/mcmschedXXXXXX";
    char *td = mkdtemp(tmpl);
    if (!td) { cerr << "mkdtemp failed\n"; exit(1); }
    string dir = td;
    char old[PATH_MAX];
    if (!getcwd(old, sizeof(old))) { cerr << "getcwd failed\n"; exit(1); }
    if (!decompress) write_all(dir + "/data.bin", in);
    else write_all(dir + "/arc.mcm", in);
    if (chdir(dir.c_str()) != 0) { cerr << "chdir failed\n"; exit(1); }
    string cmd = string(REF_MCM_PATH) + (decompress
        ? " d arc.mcm unused"
        : " -m9 data.bin arc.mcm");
    int rc = system(cmd.c_str());
    if (chdir(old) != 0) { cerr << "chdir back failed\n"; exit(1); }
    if (rc != 0) { cerr << "mcm helper failed\n"; exit(1); }
    out = read_all(dir + (decompress ? "/data.bin" : "/arc.mcm"));
    error_code ec;
    filesystem::remove_all(dir, ec);
}
int main(int argc, char **argv) {
    if (argc != 4) { cerr << "usage: c|d in out\n"; return 2; }
    string mode = argv[1];
    vector<uint8_t> in = read_all(argv[2]), out;
    if (mode == "c") run_mcm(in, out, false);
    else if (mode == "d") run_mcm(in, out, true);
    else return 2;
    write_all(argv[3], out);
    return 0;
}

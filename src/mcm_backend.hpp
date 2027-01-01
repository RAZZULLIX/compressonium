// Copyright (c) 2026 LABORATORI RAZZULLIX SRL <https://laboratorirazzullix.it>
// SPDX-License-Identifier: GPL-3.0-or-later
//
// This file is part of Compressonium. It is free software: you can redistribute
// it and/or modify it under the terms of the GNU General Public License as
// published by the Free Software Foundation, either version 3 of the License,
// or (at your option) any later version. Distributed WITHOUT ANY WARRANTY;
// see LICENSE for the full terms.
#pragma once
#include <bits/stdc++.h>
#include <unistd.h>
#include <limits.h>
#include <filesystem>
using namespace std;

// MCM 0.84 backend (GPLv3, vendored under src/third_party/mcm).
// MCM CLI is invoked in an isolated temporary directory because its decompressor
// writes the archived basename into the current directory.
extern int mcm_main(int argc, char **argv);

static vector<uint8_t> mcm_read_file(const string &path) {
    ifstream f(path, ios::binary);
    if (!f) { cerr << "mcm: cannot read " << path << "\n"; exit(1); }
    return vector<uint8_t>((istreambuf_iterator<char>(f)), istreambuf_iterator<char>());
}
static void mcm_write_file(const string &path, const vector<uint8_t> &v) {
    ofstream f(path, ios::binary);
    if (!f) { cerr << "mcm: cannot write " << path << "\n"; exit(1); }
    f.write(reinterpret_cast<const char*>(v.data()), (streamsize)v.size());
}

static void mcm_codec(const vector<uint8_t> &in, vector<uint8_t> &out, bool decompress, const string &level) {
    char tmpl[] = "/tmp/cmpmcmXXXXXX";
    char *dirp = mkdtemp(tmpl);
    if (!dirp) { cerr << "mcm: mkdtemp failed\n"; exit(1); }
    const string dir(dirp);
    struct Cleanup {
        string d;
        ~Cleanup() { std::error_code ec; std::filesystem::remove_all(d, ec); }
    } cleanup{dir};
    char oldcwd[PATH_MAX];
    if (!getcwd(oldcwd, sizeof(oldcwd))) { cerr << "mcm: getcwd failed\n"; exit(1); }

    if (!decompress) mcm_write_file(dir + "/data.bin", in);
    else mcm_write_file(dir + "/archive.mcm", in);

    if (chdir(dir.c_str()) != 0) { cerr << "mcm: chdir failed\n"; exit(1); }
    vector<string> args_s;
    if (!decompress) args_s = {string("compressonium"), level, string("data.bin"), string("archive.mcm")};
    else args_s = {string("compressonium"), string("d"), string("archive.mcm"), string("unused")};
    vector<char*> args;
    for (auto &s : args_s) args.push_back(s.data());
    const int rc = mcm_main((int)args.size(), args.data());
    if (chdir(oldcwd) != 0) { cerr << "mcm: restore cwd failed\n"; exit(1); }
    if (rc != 0) { cerr << "mcm: backend failed rc=" << rc << "\n"; exit(1); }
    if (!decompress) out = mcm_read_file(dir + "/archive.mcm");
    else out = mcm_read_file(dir + "/data.bin");
}

// Copyright (c) 2026 LABORATORI RAZZULLIX SRL <https://laboratorirazzullix.it>
// SPDX-License-Identifier: GPL-3.0-or-later
//
// This file is part of Compressonium. It is free software: you can redistribute
// it and/or modify it under the terms of the GNU General Public License as
// published by the Free Software Foundation, either version 3 of the License,
// or (at your option) any later version. Distributed WITHOUT ANY WARRANTY;
// see LICENSE for the full terms.
#include <bits/stdc++.h>
#include "wiki_title_echo.hpp"
#include "wiki_link_echo.hpp"
using namespace std;

// Baseline for v4 wiki features: current title+link echo transform.
// New projects should add a further reversible wiki-echo transform while
// preserving these existing transforms and the exact restore contract.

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
static void encode(const vector<uint8_t> &in, vector<uint8_t> &out) {
    vector<uint8_t> tmp;
    wiki_title_echo::encode(in, tmp);
    wiki_link_echo::encode(tmp, out);
}
static void decode(const vector<uint8_t> &in, vector<uint8_t> &out) {
    vector<uint8_t> tmp;
    wiki_link_echo::decode(in, tmp);
    wiki_title_echo::decode(tmp, out);
}
int main(int argc, char **argv) {
    if (argc != 4) { cerr << "usage: c|d in out\n"; return 2; }
    string mode = argv[1];
    vector<uint8_t> in = read_all(argv[2]), out;
    if (mode == "c") encode(in, out);
    else if (mode == "d") decode(in, out);
    else return 2;
    write_all(argv[3], out);
    return 0;
}

// Copyright (c) 2026 LABORATORI RAZZULLIX SRL <https://laboratorirazzullix.it>
// SPDX-License-Identifier: GPL-3.0-or-later
//
// This file is part of Compressonium. It is free software: you can redistribute
// it and/or modify it under the terms of the GNU General Public License as
// published by the Free Software Foundation, either version 3 of the License,
// or (at your option) any later version. Distributed WITHOUT ANY WARRANTY;
// see LICENSE for the full terms.
#include <bits/stdc++.h>
using namespace std;

// Post-BWT MTF + zero-run RLE transform. The fixed input is a deterministic
// BWT of an enwik8 slice; candidate output is scored after the fixed order-0
// range-coder backend. Baseline: move-to-front indices, zero runs as 0+varint.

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
static void put_u64(vector<uint8_t> &o, uint64_t v) { for (int i = 0; i < 8; ++i) o.push_back((uint8_t)(v >> (8 * i))); }
static uint64_t get_u64(const vector<uint8_t> &b, size_t &p) {
    uint64_t v = 0; for (int i = 0; i < 8; ++i) { if (p >= b.size()) exit(1); v |= ((uint64_t)b[p++] << (8 * i)); } return v;
}
static void put_varint(vector<uint8_t> &o, uint32_t v) {
    while (v >= 128) { o.push_back((uint8_t)((v & 127) | 128)); v >>= 7; }
    o.push_back((uint8_t)v);
}
static uint32_t get_varint(const vector<uint8_t> &b, size_t &p) {
    uint32_t v = 0; int sh = 0;
    while (true) {
        if (p >= b.size() || sh > 28) exit(1);
        uint8_t c = b[p++];
        v |= (uint32_t)(c & 127) << sh;
        if (!(c & 128)) break;
        sh += 7;
    }
    return v;
}

static void encode(const vector<uint8_t> &in, vector<uint8_t> &out) {
    out.insert(out.end(), {'M', 'T', 'F', '1'});
    put_u64(out, (uint64_t)in.size());
    const size_t n = in.size();
    uint8_t mtf[256];
    for (int i = 0; i < 256; ++i) mtf[i] = (uint8_t)i;
    vector<uint8_t> idx;
    idx.reserve(n);
    for (uint8_t ch : in) {
        int pos = 0;
        while (mtf[pos] != ch) ++pos;
        idx.push_back((uint8_t)pos);
        if (pos > 0) { memmove(mtf + 1, mtf, (size_t)pos); mtf[0] = ch; }
    }
    for (size_t i = 0; i < idx.size(); ) {
        if (idx[i] == 0) {
            size_t j = i;
            while (j < idx.size() && idx[j] == 0) ++j;
            out.push_back(0);
            put_varint(out, (uint32_t)(j - i));
            i = j;
        } else {
            out.push_back(idx[i]);
            ++i;
        }
    }
}

static void decode(const vector<uint8_t> &in, vector<uint8_t> &out) {
    if (in.size() < 12 || memcmp(in.data(), "MTF1", 4) != 0) { cerr << "bad magic\n"; exit(1); }
    size_t p = 4;
    uint64_t n = get_u64(in, p);
    if (n > (uint64_t)1 << 34) exit(1);
    out.reserve((size_t)n);
    uint8_t mtf[256];
    for (int i = 0; i < 256; ++i) mtf[i] = (uint8_t)i;
    while (out.size() < n) {
        if (p >= in.size()) exit(1);
        uint8_t s = in[p++];
        if (s == 0) {
            uint32_t run = get_varint(in, p);
            if (run == 0 || out.size() + run > n) exit(1);
            uint8_t b = mtf[0];
            out.insert(out.end(), run, b);
        } else {
            uint8_t ch = mtf[s];
            memmove(mtf + 1, mtf, s);
            mtf[0] = ch;
            out.push_back(ch);
        }
    }
}

int main(int argc, char **argv) {
    if (argc != 4) { cerr << "usage: mtf_rle c|d in out\n"; return 2; }
    string mode = argv[1];
    vector<uint8_t> in = read_all(argv[2]), out;
    if (mode == "c") encode(in, out);
    else if (mode == "d") decode(in, out);
    else return 2;
    write_all(argv[3], out);
    return 0;
}

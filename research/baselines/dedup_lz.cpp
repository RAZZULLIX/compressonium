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

static const uint32_t BLOCK = 64;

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
static void put_u64(vector<uint8_t> &o, uint64_t v) {
    for (int i = 0; i < 8; ++i) o.push_back((uint8_t)(v >> (8 * i)));
}
static uint64_t get_u64(const vector<uint8_t> &b, size_t &p) {
    uint64_t v = 0;
    for (int i = 0; i < 8; ++i) { if (p >= b.size()) exit(1); v |= ((uint64_t)b[p++]) << (8 * i); }
    return v;
}
static void put_varint(vector<uint8_t> &o, uint32_t v) {
    while (v >= 128) { o.push_back((uint8_t)((v & 127) | 128)); v >>= 7; }
    o.push_back((uint8_t)v);
}
static uint32_t get_varint(const vector<uint8_t> &b, size_t &p) {
    uint32_t v = 0; int shift = 0;
    while (true) {
        if (p >= b.size() || shift > 28) exit(1);
        uint8_t c = b[p++];
        v |= (uint32_t)(c & 127) << shift;
        if (!(c & 128)) break;
        shift += 7;
    }
    return v;
}

static void encode(const vector<uint8_t> &in, vector<uint8_t> &out) {
    out.insert(out.end(), {'D', 'U', 'P', '1'});
    put_u64(out, (uint64_t)in.size());
    out.push_back((uint8_t)BLOCK);
    unordered_map<string, uint32_t> seen;
    seen.reserve(in.size() / BLOCK + 16);
    uint32_t block_index = 0;
    size_t pos = 0;
    while (in.size() - pos >= BLOCK) {
        string key(reinterpret_cast<const char*>(&in[pos]), BLOCK);
        auto it = seen.find(key);
        if (it != seen.end()) {
            out.push_back(1); put_varint(out, it->second);
        } else {
            out.push_back(0);
            out.insert(out.end(), in.begin() + pos, in.begin() + pos + BLOCK);
            seen.emplace(std::move(key), block_index);
        }
        ++block_index;
        pos += BLOCK;
    }
    if (pos < in.size()) {
        out.push_back(2);
        put_varint(out, (uint32_t)(in.size() - pos));
        out.insert(out.end(), in.begin() + pos, in.end());
    }
}

static void decode(const vector<uint8_t> &in, vector<uint8_t> &out) {
    if (in.size() < 13 || memcmp(in.data(), "DUP1", 4) != 0) { cerr << "bad magic\n"; exit(1); }
    size_t p = 4;
    uint64_t orig = get_u64(in, p);
    if (orig > (uint64_t)1 << 34) exit(1);
    uint32_t bs = in[p++];
    if (bs != BLOCK) exit(1);
    out.reserve((size_t)orig);
    vector<vector<uint8_t>> blocks;
    blocks.reserve((size_t)(orig / BLOCK + 1));
    while (out.size() < orig) {
        if (p >= in.size()) exit(1);
        uint8_t tag = in[p++];
        if (tag == 0) {
            if (p + BLOCK > in.size() || out.size() + BLOCK > orig) exit(1);
            vector<uint8_t> blk(in.begin() + p, in.begin() + p + BLOCK);
            p += BLOCK;
            out.insert(out.end(), blk.begin(), blk.end());
            blocks.push_back(std::move(blk));
        } else if (tag == 1) {
            uint32_t idx = get_varint(in, p);
            if (idx >= blocks.size()) exit(1);
            vector<uint8_t> blk = blocks[idx];
            if (out.size() + BLOCK > orig) exit(1);
            out.insert(out.end(), blk.begin(), blk.end());
            blocks.push_back(std::move(blk));
        } else if (tag == 2) {
            uint32_t len = get_varint(in, p);
            if (len == 0 || p + len > in.size() || out.size() + len > orig) exit(1);
            out.insert(out.end(), in.begin() + p, in.begin() + p + len);
            p += len;
        } else exit(1);
    }
}

int main(int argc, char **argv) {
    if (argc != 4) { cerr << "usage: dedup_lz c|d in out\n"; return 2; }
    string mode = argv[1];
    vector<uint8_t> in = read_all(argv[2]), out;
    if (mode == "c") encode(in, out);
    else if (mode == "d") decode(in, out);
    else return 2;
    write_all(argv[3], out);
    return 0;
}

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

static const uint32_t MIN_MATCH = 24;
static const uint32_t MAX_MATCH = 65535;
static const uint32_t HASH_BITS = 20;
static const uint32_t HASH_SIZE = 1u << HASH_BITS;

static inline uint32_t hash4(const uint8_t *p) {
    uint32_t h = (uint32_t)p[0] * 0x9E3779B1u;
    h ^= (uint32_t)p[1] * 0x85EBCA77u;
    h ^= (uint32_t)p[2] * 0xC2B2AE3Du;
    h ^= (uint32_t)p[3] * 0x27D4EB2Fu;
    h ^= h >> 15;
    return h & (HASH_SIZE - 1);
}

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
static inline void put_varint(vector<uint8_t> &o, uint32_t v) {
    while (v >= 128) { o.push_back((uint8_t)((v & 127) | 128)); v >>= 7; }
    o.push_back((uint8_t)v);
}
static inline uint32_t get_varint(const vector<uint8_t> &b, size_t &p) {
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
    const size_t n = in.size();
    out.insert(out.end(), {'L', 'Z', 'P', '1'});
    put_u64(out, (uint64_t)n);
    vector<int32_t> tab(HASH_SIZE, -1);
    size_t i = 0;
    while (i < n) {
        int32_t pred = -1;
        if (i >= 4) {
            uint32_t h = hash4(&in[i - 4]);
            pred = tab[h];
            tab[h] = (int32_t)i;
        }
        if (pred >= 0) {
            size_t len = 0;
            while (i + len < n && len < MAX_MATCH && in[(size_t)pred + len] == in[i + len]) ++len;
            if (len >= MIN_MATCH) {
                out.push_back(0xFF);
                put_varint(out, (uint32_t)(len - MIN_MATCH + 1));
                i += len;
                continue;
            }
        }
        uint8_t b = in[i++];
        if (b == 0xFF) { out.push_back(0xFF); out.push_back(0x00); }
        else out.push_back(b);
    }
}

static void decode(const vector<uint8_t> &in, vector<uint8_t> &out) {
    if (in.size() < 12 || memcmp(in.data(), "LZP1", 4) != 0) { cerr << "bad magic\n"; exit(1); }
    size_t p = 4;
    uint64_t orig = get_u64(in, p);
    if (orig > (uint64_t)1 << 34) exit(1);
    out.reserve((size_t)orig);
    vector<int32_t> tab(HASH_SIZE, -1);
    while (out.size() < orig) {
        if (p >= in.size()) exit(1);
        uint8_t b = in[p++];
        if (b != 0xFF) {
            if (out.size() >= 4) {
                uint32_t h = hash4(&out[out.size() - 4]);
                tab[h] = (int32_t)out.size();
            }
            out.push_back(b);
        } else {
            uint32_t v = get_varint(in, p);
            int32_t pred = -1;
            if (out.size() >= 4) {
                uint32_t h = hash4(&out[out.size() - 4]);
                pred = tab[h];
                tab[h] = (int32_t)out.size();
            }
            if (v == 0) {
                out.push_back(0xFF);
            } else {
                size_t len = (size_t)v + MIN_MATCH - 1;
                if (pred < 0 || (size_t)pred >= out.size() || len > orig - out.size()) exit(1);
                for (size_t k = 0; k < len; ++k) out.push_back(out[(size_t)pred + k]);
            }
        }
    }
}

int main(int argc, char **argv) {
    if (argc != 4) { cerr << "usage: lzp_filter c|d in out\n"; return 2; }
    string mode = argv[1];
    vector<uint8_t> in = read_all(argv[2]), out;
    if (mode == "c") encode(in, out);
    else if (mode == "d") decode(in, out);
    else return 2;
    write_all(argv[3], out);
    return 0;
}

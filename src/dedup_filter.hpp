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
namespace dedup_filter {
using namespace std;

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
static void put_varint(vector<uint8_t> &o, uint64_t v) {
    while (v >= 128) { o.push_back((uint8_t)((v & 127) | 128)); v >>= 7; }
    o.push_back((uint8_t)v);
}
static uint64_t get_varint(const vector<uint8_t> &b, size_t &p) {
    uint64_t v = 0; int shift = 0;
    while (true) {
        if (p >= b.size() || shift > 56) exit(1);
        uint8_t c = b[p++];
        v |= (uint64_t)(c & 127) << shift;
        if (!(c & 128)) break;
        shift += 7;
    }
    return v;
}

static const uint32_t MIN_MATCH = 8;
static const uint32_t MAX_MATCH = 65535;
static const uint32_t HASH_BITS = 16;
static const uint32_t HASH_SIZE = 1u << HASH_BITS;

static inline uint32_t hash4(const uint8_t *p) {
    uint32_t v;
    memcpy(&v, p, 4);
    return (v * 2654435761u) >> (32 - HASH_BITS);
}

static void encode(const vector<uint8_t> &in, vector<uint8_t> &out) {
    out.insert(out.end(), {'D', 'U', 'P', '2'});
    put_u64(out, (uint64_t)in.size());
    size_t n = in.size();
    vector<int32_t> head(HASH_SIZE, -1);
    vector<int32_t> prev(n, -1);
    size_t pos = 0;
    size_t lit_start = 0;
    auto flush_lit = [&](size_t end) {
        if (end > lit_start) {
            out.push_back(0);
            put_varint(out, (uint64_t)(end - lit_start));
            out.insert(out.end(), in.begin() + lit_start, in.begin() + end);
        }
    };
    while (pos + MIN_MATCH <= n) {
        uint32_t h = hash4(&in[pos]);
        int32_t cand = head[h];
        size_t best_len = 0; size_t best_off = 0;
        int attempts = 0;
        while (cand >= 0 && attempts < 16) {
            size_t off = pos - (size_t)cand;
            if (off == 0 || off > 0xFFFF) { cand = prev[cand]; continue; }
            size_t maxl = min((size_t)MAX_MATCH, n - pos);
            size_t l = 0;
            while (l < maxl && in[cand + l] == in[pos + l]) ++l;
            if (l > best_len) { best_len = l; best_off = off; if (l >= 64) break; }
            cand = prev[cand];
            ++attempts;
        }
        if (best_len >= MIN_MATCH) {
            flush_lit(pos);
            out.push_back(1);
            put_varint(out, (uint64_t)best_len);
            put_varint(out, (uint64_t)best_off);
            // insert hashes for skipped positions
            size_t end = pos + best_len;
            for (size_t q = pos; q < end && q + 4 <= n; ++q) {
                uint32_t hh = hash4(&in[q]);
                prev[q] = head[hh];
                head[hh] = (int32_t)q;
            }
            pos = end;
            lit_start = pos;
        } else {
            prev[pos] = head[h];
            head[h] = (int32_t)pos;
            ++pos;
        }
    }
    flush_lit(n);
    out.push_back(2); // end marker
}

static void decode(const vector<uint8_t> &in, vector<uint8_t> &out) {
    if (in.size() < 12 || memcmp(in.data(), "DUP2", 4) != 0) { cerr << "bad magic\n"; exit(1); }
    size_t p = 4;
    uint64_t orig = get_u64(in, p);
    if (orig > (uint64_t)1 << 34) exit(1);
    out.reserve((size_t)orig);
    while (out.size() < orig) {
        if (p >= in.size()) exit(1);
        uint8_t tag = in[p++];
        if (tag == 0) {
            uint64_t len = get_varint(in, p);
            if (p + len > in.size() || out.size() + len > orig) exit(1);
            out.insert(out.end(), in.begin() + p, in.begin() + p + len);
            p += len;
        } else if (tag == 1) {
            uint64_t len = get_varint(in, p);
            uint64_t off = get_varint(in, p);
            if (off == 0 || off > out.size() || out.size() + len > orig) exit(1);
            size_t start = out.size() - (size_t)off;
            for (uint64_t i = 0; i < len; ++i) out.push_back(out[start + i]);
        } else if (tag == 2) {
            break;
        } else exit(1);
    }
    if (out.size() != orig) exit(1);
}

} // namespace dedup_filter
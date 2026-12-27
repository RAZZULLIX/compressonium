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

// Order-0 adaptive byte compressor using a carryless range coder + Fenwick
// cumulative frequencies. This project isolates the entropy-coder kernel:
// round-trip must be exact; the win condition is lower total codec time while
// compressed size does not regress.

static const uint32_t TOP = 1u << 24;
static const uint32_t MAX_TOTAL = 16384;

struct FenwickModel {
    uint16_t freq[256];
    int32_t bit[257];
    uint32_t total;
    FenwickModel() { reset(); }
    void reset() {
        memset(bit, 0, sizeof(bit));
        total = 0;
        for (int i = 0; i < 256; ++i) { freq[i] = 1; total += 1; }
        // O(n) build
        for (int i = 1; i <= 256; ++i) {
            bit[i] += freq[i - 1];
            int j = i + (i & -i);
            if (j <= 256) bit[j] += bit[i];
        }
    }
    inline void add(int idx, int delta) {
        for (int i = idx + 1; i <= 256; i += i & -i) bit[i] += delta;
    }
    inline uint32_t prefix(int count) const {
        uint32_t s = 0;
        for (int i = count; i > 0; i -= i & -i) s += (uint32_t)bit[i];
        return s;
    }
    inline int find(uint32_t target) const {
        int idx = 0;
        for (int step = 256; step; step >>= 1) {
            int next = idx + step;
            if (next <= 256 && (uint32_t)bit[next] <= target) {
                idx = next;
                target -= (uint32_t)bit[next];
            }
        }
        return idx;
    }
    inline void update(int sym) {
        ++freq[sym];
        ++total;
        add(sym, 1);
        if (total >= MAX_TOTAL) rescale();
    }
    void rescale() {
        memset(bit, 0, sizeof(bit));
        total = 0;
        for (int i = 0; i < 256; ++i) {
            freq[i] = (uint16_t)((freq[i] + 1) >> 1);
            if (freq[i] < 1) freq[i] = 1;
            total += freq[i];
        }
        for (int i = 1; i <= 256; ++i) {
            bit[i] += freq[i - 1];
            int j = i + (i & -i);
            if (j <= 256) bit[j] += bit[i];
        }
    }
};

struct RangeEncoder {
    uint64_t low = 0;
    uint32_t range = 0xFFFFFFFFu;
    uint8_t cache = 0;
    uint64_t cache_size = 1;
    vector<uint8_t> out;
    inline void shift_low() {
        if ((uint32_t)low < 0xFF000000u || (low >> 32) != 0) {
            uint8_t temp = cache;
            uint64_t carry = low >> 32;
            do {
                out.push_back((uint8_t)(temp + carry));
                temp = 0xFF;
            } while (--cache_size != 0);
            cache = (uint8_t)((uint32_t)low >> 24);
        }
        ++cache_size;
        low = (uint64_t)((uint32_t)low << 8);
    }
    inline void encode(uint32_t start, uint32_t size, uint32_t total) {
        range /= total;
        low += (uint64_t)start * range;
        range *= size;
        while (range < TOP) { range <<= 8; shift_low(); }
    }
    inline void flush() { for (int i = 0; i < 5; ++i) shift_low(); }
};

struct RangeDecoder {
    uint32_t range = 0xFFFFFFFFu;
    uint32_t code = 0;
    size_t pos;
    const vector<uint8_t> &in;
    RangeDecoder(const vector<uint8_t> &buf, size_t start) : pos(start), in(buf) {
        for (int i = 0; i < 5; ++i) code = (code << 8) | next_byte();
    }
    inline uint8_t next_byte() { return pos < in.size() ? in[pos++] : 0; }
    inline uint32_t get_freq(uint32_t total) {
        range /= total;
        uint32_t v = code / range;
        return v < total ? v : total - 1;
    }
    inline void decode(uint32_t start, uint32_t size) {
        code -= start * range;
        range *= size;
        while (range < TOP) { code = (code << 8) | next_byte(); range <<= 8; }
    }
};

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

static void encode(const vector<uint8_t> &in, vector<uint8_t> &out) {
    out.insert(out.end(), {'R', 'N', 'G', '1'});
    put_u64(out, (uint64_t)in.size());
    FenwickModel model;
    RangeEncoder rc;
    for (uint8_t b : in) {
        uint32_t start = model.prefix(b);
        uint32_t f = model.freq[b];
        rc.encode(start, f, model.total);
        model.update(b);
    }
    rc.flush();
    out.insert(out.end(), rc.out.begin(), rc.out.end());
}

static void decode(const vector<uint8_t> &in, vector<uint8_t> &out) {
    if (in.size() < 12 || memcmp(in.data(), "RNG1", 4) != 0) { cerr << "bad magic\n"; exit(1); }
    size_t p = 4;
    uint64_t n = get_u64(in, p);
    if (n > (uint64_t)1 << 34) exit(1);
    out.reserve((size_t)n);
    FenwickModel model;
    RangeDecoder rc(in, 12);
    for (uint64_t k = 0; k < n; ++k) {
        uint32_t target = rc.get_freq(model.total);
        int sym = model.find(target);
        if (sym < 0 || sym > 255) exit(1);
        uint32_t start = model.prefix(sym);
        uint32_t f = model.freq[sym];
        rc.decode(start, f);
        model.update(sym);
        out.push_back((uint8_t)sym);
    }
}

int main(int argc, char **argv) {
    if (argc != 4) { cerr << "usage: range_coder c|d in out\n"; return 2; }
    string mode = argv[1];
    vector<uint8_t> in = read_all(argv[2]), out;
    if (mode == "c") encode(in, out);
    else if (mode == "d") decode(in, out);
    else return 2;
    write_all(argv[3], out);
    return 0;
}

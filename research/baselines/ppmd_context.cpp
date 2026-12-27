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

// Baseline order-1 adaptive byte context coder (simple PPM-style no-escape
// frequency model) with a carryless range coder. Isolates the order-1 byte
// context/escape model; exact round-trip required.

static const uint32_t TOP = 1u << 24;

struct RangeEncoder {
    uint64_t low = 0;
    uint32_t range = 0xFFFFFFFFu;
    uint8_t cache = 0;
    uint64_t cache_size = 1;
    vector<uint8_t> out;
    inline void shift_low() {
        if ((uint32_t)low < 0xFF000000u || (low >> 32) != 0) {
            uint8_t temp = cache; uint64_t carry = low >> 32;
            do { out.push_back((uint8_t)(temp + carry)); temp = 0xFF; } while (--cache_size != 0);
            cache = (uint8_t)((uint32_t)low >> 24);
        }
        ++cache_size;
        low = (uint64_t)((uint32_t)low << 8);
    }
    inline void encode(uint32_t start, uint32_t size, uint32_t total) {
        range /= total; low += (uint64_t)start * range; range *= size;
        while (range < TOP) { range <<= 8; shift_low(); }
    }
    void flush() { for (int i = 0; i < 5; ++i) shift_low(); }
};
struct RangeDecoder {
    uint32_t range = 0xFFFFFFFFu, code = 0;
    size_t pos; const vector<uint8_t> &in;
    RangeDecoder(const vector<uint8_t> &buf, size_t start) : pos(start), in(buf) {
        for (int i = 0; i < 5; ++i) code = (code << 8) | next_byte();
    }
    inline uint8_t next_byte() { return pos < in.size() ? in[pos++] : 0; }
    inline uint32_t get_freq(uint32_t total) {
        range /= total; uint32_t v = code / range; return v < total ? v : total - 1;
    }
    inline void decode(uint32_t start, uint32_t size) {
        code -= start * range; range *= size;
        while (range < TOP) { code = (code << 8) | next_byte(); range <<= 8; }
    }
};

struct Order1Model {
    uint16_t freq[256][256];
    uint32_t total[256];
    Order1Model() {
        for (int c = 0; c < 256; ++c) {
            total[c] = 256;
            for (int s = 0; s < 256; ++s) freq[c][s] = 1;
        }
    }
    inline void add(int c, int s) {
        ++freq[c][s]; ++total[c];
        if (total[c] >= 16384) rescale(c);
    }
    void rescale(int c) {
        uint32_t t = 0;
        for (int s = 0; s < 256; ++s) {
            freq[c][s] = (uint16_t)((freq[c][s] + 1) >> 1);
            if (freq[c][s] < 1) freq[c][s] = 1;
            t += freq[c][s];
        }
        total[c] = t;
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
static void put_u64(vector<uint8_t> &o, uint64_t v) { for (int i = 0; i < 8; ++i) o.push_back((uint8_t)(v >> (8 * i))); }
static uint64_t get_u64(const vector<uint8_t> &b, size_t &p) {
    uint64_t v = 0; for (int i = 0; i < 8; ++i) { if (p >= b.size()) exit(1); v |= ((uint64_t)b[p++] << (8 * i)); } return v;
}

static void encode(const vector<uint8_t> &in, vector<uint8_t> &out) {
    out.insert(out.end(), {'P', 'P', 'M', '1'});
    put_u64(out, (uint64_t)in.size());
    Order1Model model;
    RangeEncoder rc;
    int ctx = 0;
    for (uint8_t b : in) {
        uint32_t start = 0;
        for (int s = 0; s < (int)b; ++s) start += model.freq[ctx][s];
        rc.encode(start, model.freq[ctx][b], model.total[ctx]);
        model.add(ctx, b);
        ctx = b;
    }
    rc.flush();
    out.insert(out.end(), rc.out.begin(), rc.out.end());
}

static void decode(const vector<uint8_t> &in, vector<uint8_t> &out) {
    if (in.size() < 12 || memcmp(in.data(), "PPM1", 4) != 0) { cerr << "bad magic\n"; exit(1); }
    size_t p = 4;
    uint64_t n = get_u64(in, p);
    if (n > (uint64_t)1 << 30) exit(1);
    out.reserve((size_t)n);
    Order1Model model;
    RangeDecoder rc(in, 12);
    int ctx = 0;
    for (uint64_t i = 0; i < n; ++i) {
        uint32_t target = rc.get_freq(model.total[ctx]);
        uint32_t cum = 0; int sym = 0;
        for (; sym < 256; ++sym) {
            uint32_t f = model.freq[ctx][sym];
            if (target < cum + f) break;
            cum += f;
        }
        if (sym >= 256) exit(1);
        rc.decode(cum, model.freq[ctx][sym]);
        model.add(ctx, sym);
        out.push_back((uint8_t)sym);
        ctx = sym;
    }
}

int main(int argc, char **argv) {
    if (argc != 4) { cerr << "usage: ppmd_context c|d in out\n"; return 2; }
    string mode = argv[1];
    vector<uint8_t> in = read_all(argv[2]), out;
    if (mode == "c") encode(in, out);
    else if (mode == "d") decode(in, out);
    else return 2;
    write_all(argv[3], out);
    return 0;
}

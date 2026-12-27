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

// Baseline context-mixing + secondary symbol estimation (APM) compressor.
// Isolates the APM/SSE calibration stage: a 1D adaptive probability map keyed
// by c0 refines the mixed bit probability. Exact round-trip required.

static const uint32_t MASK = (1u << 20) - 1;

struct ArithmeticEncoder {
    uint32_t x1 = 0, x2 = 0xFFFFFFFFu;
    vector<uint8_t> out;
    inline void encode(int y, uint32_t p) {
        if (p < 1) p = 1; else if (p > 65535) p = 65535;
        uint32_t xmid = x1 + (uint32_t)(((uint64_t)(x2 - x1) * p) >> 16);
        if (y) x2 = xmid; else x1 = xmid + 1;
        while (((x1 ^ x2) & 0xFF000000u) == 0) {
            out.push_back((uint8_t)(x2 >> 24));
            x1 <<= 8; x2 = (x2 << 8) | 255u;
        }
    }
    void flush() { for (int i = 0; i < 4; ++i) { out.push_back((uint8_t)(x1 >> 24)); x1 <<= 8; } }
};
struct ArithmeticDecoder {
    uint32_t x1 = 0, x2 = 0xFFFFFFFFu, x = 0;
    size_t pos; const vector<uint8_t> &in;
    ArithmeticDecoder(const vector<uint8_t> &buf, size_t start) : pos(start), in(buf) {
        for (int i = 0; i < 4; ++i) x = (x << 8) | next_byte();
    }
    inline uint8_t next_byte() { return pos < in.size() ? in[pos++] : 0; }
    inline int decode(uint32_t p) {
        if (p < 1) p = 1; else if (p > 65535) p = 65535;
        uint32_t xmid = x1 + (uint32_t)(((uint64_t)(x2 - x1) * p) >> 16);
        int y = (x <= xmid);
        if (y) x2 = xmid; else x1 = xmid + 1;
        while (((x1 ^ x2) & 0xFF000000u) == 0) {
            x1 <<= 8; x2 = (x2 << 8) | 255u; x = (x << 8) | next_byte();
        }
        return y;
    }
};
static inline uint32_t mixhash(uint32_t a, uint32_t b) {
    uint32_t h = a * 0x9E3779B1u ^ b * 0x85EBCA77u;
    h ^= h >> 15; h *= 0xC2B2AE3Du; h ^= h >> 13;
    return h & MASK;
}

struct APM {
    // 256 contexts (c0) x 33 interpolated probability knots
    vector<uint16_t> t;
    APM() : t(256 * 33) {
        for (int c = 0; c < 256; ++c)
            for (int j = 0; j <= 32; ++j)
                t[c * 33 + j] = (uint16_t)((j * 65535) / 32);
    }
    inline uint32_t refine(uint32_t p, uint32_t c0, int &idx_out, int &wg_out) {
        if (p > 65535) p = 65535;
        uint32_t v = p * 32u;           // 0..65535*32
        int idx = (int)(v >> 16);       // 0..31
        int w = (int)(v & 65535u);      // interpolation weight in 1/65536
        if (idx > 31) idx = 31;
        int c = (int)(c0 & 255u);
        int i0 = c * 33 + idx;
        int i1 = i0 + 1;
        uint32_t q = ((uint32_t)t[i0] * (uint32_t)(65536 - w) + (uint32_t)t[i1] * (uint32_t)w) >> 16;
        idx_out = i0; wg_out = w;
        // simple blend: half model, half calibrated map
        uint32_t out = (p + q) >> 1;
        if (out < 1) out = 1; else if (out > 65535) out = 65535;
        return out;
    }
    inline void update(int i0, int w, int bit) {
        int target = bit ? 65535 : 0;
        int p0 = t[i0];
        p0 += (target - p0) >> 5;
        if (p0 < 1) p0 = 1; else if (p0 > 65535) p0 = 65535;
        t[i0] = (uint16_t)p0;
        int p1 = t[i0 + 1];
        p1 += (target - p1) >> 5;
        if (p1 < 1) p1 = 1; else if (p1 > 65535) p1 = 65535;
        t[i0 + 1] = (uint16_t)p1;
    }
};

struct CMModel {
    vector<uint16_t> t0, t1, t2;
    APM apm;
    CMModel() : t0(1u << 20, 32768), t1(1u << 20, 32768), t2(1u << 20, 32768) {}
    inline uint32_t predict(uint32_t hist, uint32_t c0, uint32_t idx[3], int &ai, int &aw) {
        idx[0] = mixhash(c0, 0x1234567u);
        idx[1] = mixhash((hist & 0xFFu) << 8 | c0, 0x2345678u);
        idx[2] = mixhash((hist & 0xFFFFu) << 8 | c0, 0x3456789u);
        uint32_t p = (uint32_t)t0[idx[0]] + 2u * t1[idx[1]] + 3u * t2[idx[2]];
        p /= 6u;
        if (p < 1) p = 1; else if (p > 65535) p = 65535;
        return apm.refine(p, c0, ai, aw);
    }
    inline void update(const uint32_t idx[3], int ai, int aw, int bit) {
        uint16_t *tabs[3] = {t0.data(), t1.data(), t2.data()};
        int target = bit ? 65535 : 0;
        for (int m = 0; m < 3; ++m) {
            int p = (int)tabs[m][idx[m]];
            p += (target - p) >> 5;
            if (p < 1) p = 1; else if (p > 65535) p = 65535;
            tabs[m][idx[m]] = (uint16_t)p;
        }
        apm.update(ai, aw, bit);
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
    out.insert(out.end(), {'S', 'S', 'E', '1'});
    put_u64(out, (uint64_t)in.size());
    CMModel model;
    ArithmeticEncoder rc;
    uint32_t h32 = 0;
    for (uint8_t b : in) {
        uint32_t c0 = 1;
        for (int k = 7; k >= 0; --k) {
            int bit = (b >> k) & 1;
            uint32_t idx[3]; int ai = 0, aw = 0;
            uint32_t p = model.predict(h32, c0, idx, ai, aw);
            rc.encode(bit, p);
            model.update(idx, ai, aw, bit);
            c0 = (c0 << 1) | (uint32_t)bit;
        }
        h32 = (h32 << 8) | b;
    }
    rc.flush();
    out.insert(out.end(), rc.out.begin(), rc.out.end());
}

static void decode(const vector<uint8_t> &in, vector<uint8_t> &out) {
    if (in.size() < 12 || memcmp(in.data(), "SSE1", 4) != 0) { cerr << "bad magic\n"; exit(1); }
    size_t p = 4;
    uint64_t n = get_u64(in, p);
    if (n > (uint64_t)1 << 30) exit(1);
    out.reserve((size_t)n);
    CMModel model;
    ArithmeticDecoder rc(in, 12);
    uint32_t h32 = 0;
    for (uint64_t i = 0; i < n; ++i) {
        uint32_t c0 = 1;
        for (int k = 7; k >= 0; --k) {
            uint32_t idx[3]; int ai = 0, aw = 0;
            uint32_t pr = model.predict(h32, c0, idx, ai, aw);
            int bit = rc.decode(pr);
            model.update(idx, ai, aw, bit);
            c0 = (c0 << 1) | (uint32_t)bit;
        }
        uint8_t b = (uint8_t)(c0 & 255);
        out.push_back(b);
        h32 = (h32 << 8) | b;
    }
}

int main(int argc, char **argv) {
    if (argc != 4) { cerr << "usage: sse_apm c|d in out\n"; return 2; }
    string mode = argv[1];
    vector<uint8_t> in = read_all(argv[2]), out;
    if (mode == "c") encode(in, out);
    else if (mode == "d") decode(in, out);
    else return 2;
    write_all(argv[3], out);
    return 0;
}

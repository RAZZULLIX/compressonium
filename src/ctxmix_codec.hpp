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
namespace ctxmix_codec {
using namespace std;

static const uint32_t MASK = (1u << 19) - 1;
static const uint32_t TSIZE = 1u << 19;

struct ArithmeticEncoder {
    uint32_t x1 = 0, x2 = 0xFFFFFFFFu;
    vector<uint8_t> out;
    inline void encode(int y, uint32_t p) {
        if (p < 1) p = 1; else if (p > 65535) p = 65535;
        uint32_t xmid = x1 + (uint32_t)(((uint64_t)(x2 - x1) * p) >> 16);
        if (y) x2 = xmid; else x1 = xmid + 1;
        while (((x1 ^ x2) & 0xFF000000u) == 0) {
            out.push_back((uint8_t)(x2 >> 24));
            x1 <<= 8;
            x2 = (x2 << 8) | 255u;
        }
    }
    void flush() {
        for (int i = 0; i < 4; ++i) { out.push_back((uint8_t)(x1 >> 24)); x1 <<= 8; }
    }
};

struct ArithmeticDecoder {
    uint32_t x1 = 0, x2 = 0xFFFFFFFFu, x = 0;
    size_t pos = 0;
    const vector<uint8_t> &in;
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
            x1 <<= 8;
            x2 = (x2 << 8) | 255u;
            x = (x << 8) | next_byte();
        }
        return y;
    }
};

static int16_t stretch_tab[4096];
static uint16_t squash_tab[4096];

static void initTables() {
    for (int i = 0; i < 4096; ++i) {
        double p = (i + 0.5) / 4096.0;
        double s = log(p / (1.0 - p));
        int v = (int)lround(s * 256.0);
        if (v < -2047) v = -2047;
        if (v > 2047) v = 2047;
        stretch_tab[i] = (int16_t)v;
    }
    for (int i = 0; i < 4096; ++i) {
        double x = (i - 2048) / 256.0;
        double p = 1.0 / (1.0 + ::exp(-x));
        int v = (int)lround(p * 4096.0);
        if (v < 1) v = 1;
        if (v > 4095) v = 4095;
        squash_tab[i] = (uint16_t)v;
    }
}

static inline int squash(int x) {
    if (x < -2047) x = -2047;
    if (x > 2047) x = 2047;
    return squash_tab[x + 2048];
}

static inline uint32_t mixhash(uint32_t a, uint32_t b) {
    uint32_t h = (a ^ b) * 0x9E3779B1u;
    h ^= h >> 15;
    return h & MASK;
}

static const int NMODELS = 7;
static const int MIXCTX = 256;

struct CMModel {
    uint16_t *tabs[NMODELS];
    int32_t weights[MIXCTX][NMODELS];
    int32_t bias[MIXCTX];

    CMModel() {
        for (int i = 0; i < NMODELS; ++i) {
            tabs[i] = new uint16_t[TSIZE];
            for (uint32_t k = 0; k < TSIZE; ++k) tabs[i][k] = 2048;
        }
        for (int c = 0; c < MIXCTX; ++c) {
            for (int m = 0; m < NMODELS; ++m) weights[c][m] = 65536 / NMODELS;
            bias[c] = 0;
        }
    }
    ~CMModel() {
        for (int i = 0; i < NMODELS; ++i) delete[] tabs[i];
    }

    // Fused predict; returns p (16-bit) and fills idx, st, mixctx for later update
    inline uint32_t predict(uint32_t histLo, uint64_t histFull, uint32_t c0,
                            uint32_t idx[NMODELS], int16_t st[NMODELS], int &mixctx) {
        uint32_t h0 = mixhash(c0, 0x1234567u);
        uint32_t h1 = mixhash(((histLo & 0xFFu) << 8) | c0, 0x2345678u);
        uint32_t h2 = mixhash(((histLo & 0xFFFFu) << 8) | c0, 0x3456789u);
        uint32_t h3 = mixhash(((histLo & 0xFFFFFFu) << 8) | c0, 0x456789Au);
        uint32_t h4 = mixhash(histLo, c0 ^ 0x5A5A5A5Au);
        uint32_t h5 = mixhash((uint32_t)(histFull & 0xFFFFFFFFFFull) ^ (c0 * 0x9E3779B1u), 0x56789ABu);
        uint32_t h6 = mixhash((uint32_t)(histFull & 0xFFFFFFFFFFFFull) ^ (c0 * 0x85EBCA77u), 0x6789ABCu);
        idx[0] = h0; idx[1] = h1; idx[2] = h2; idx[3] = h3;
        idx[4] = h4; idx[5] = h5; idx[6] = h6;

        mixctx = (int)(c0 & 255u);

        int32_t *w = weights[mixctx];
        int64_t sum = (int64_t)bias[mixctx] << 8;
        st[0] = stretch_tab[tabs[0][h0]];
        st[1] = stretch_tab[tabs[1][h1]];
        st[2] = stretch_tab[tabs[2][h2]];
        st[3] = stretch_tab[tabs[3][h3]];
        st[4] = stretch_tab[tabs[4][h4]];
        st[5] = stretch_tab[tabs[5][h5]];
        st[6] = stretch_tab[tabs[6][h6]];
        sum += (int64_t)w[0] * st[0];
        sum += (int64_t)w[1] * st[1];
        sum += (int64_t)w[2] * st[2];
        sum += (int64_t)w[3] * st[3];
        sum += (int64_t)w[4] * st[4];
        sum += (int64_t)w[5] * st[5];
        sum += (int64_t)w[6] * st[6];

        int stsum = (int)(sum >> 16);
        int p = squash(stsum);
        return (uint32_t)(p << 4);
    }

    inline void update(const uint32_t idx[NMODELS], const int16_t st[NMODELS],
                       int bit, int mixctx, uint32_t p_used) {
        int target = bit ? 4096 : 0;
        for (int m = 0; m < NMODELS; ++m) {
            int p = tabs[m][idx[m]];
            int np = p + ((target - p) >> 5);
            if (np < 1) np = 1; else if (np > 4095) np = 4095;
            tabs[m][idx[m]] = (uint16_t)np;
        }
        int p12 = (int)(p_used >> 4);
        if (p12 < 1) p12 = 1; else if (p12 > 4095) p12 = 4095;
        int err = (bit ? 4096 : 0) - p12;
        int32_t *w = weights[mixctx];
        for (int m = 0; m < NMODELS; ++m) {
            w[m] += (int32_t)(((int64_t)err * st[m]) >> 10);
        }
        bias[mixctx] += (err >> 6);
    }
};

static vector<uint8_t> readAll(const string &path) {
    ifstream f(path, ios::binary);
    if (!f) { cerr << "cannot open " << path << "\n"; exit(1); }
    return vector<uint8_t>((istreambuf_iterator<char>(f)), istreambuf_iterator<char>());
}
static void writeAll(const string &path, const vector<uint8_t> &v) {
    ofstream f(path, ios::binary);
    if (!f) { cerr << "cannot write " << path << "\n"; exit(1); }
    f.write(reinterpret_cast<const char*>(v.data()), (streamsize)v.size());
}
static void putU64(vector<uint8_t> &o, uint64_t v) {
    for (int i = 0; i < 8; ++i) o.push_back((uint8_t)(v >> (8 * i)));
}
static uint64_t getU64(const vector<uint8_t> &b, size_t &p) {
    uint64_t v = 0;
    for (int i = 0; i < 8; ++i) { if (p >= b.size()) exit(1); v |= ((uint64_t)b[p++] << (8 * i)); }
    return v;
}

static void encode(const vector<uint8_t> &in, vector<uint8_t> &out) {
    initTables();
    out.insert(out.end(), {'C', 'M', '0', '2'});
    putU64(out, (uint64_t)in.size());
    CMModel model;
    ArithmeticEncoder rc;
    rc.out.reserve(in.size());
    uint64_t hist = 0;
    for (uint8_t b : in) {
        uint32_t c0 = 1;
        uint32_t histLo = (uint32_t)hist;
        for (int k = 7; k >= 0; --k) {
            int bit = (b >> k) & 1;
            uint32_t idx[NMODELS];
            int16_t st[NMODELS];
            int mixctx;
            uint32_t p = model.predict(histLo, hist, c0, idx, st, mixctx);
            rc.encode(bit, p);
            model.update(idx, st, bit, mixctx, p);
            c0 = (c0 << 1) | (uint32_t)bit;
        }
        hist = (hist << 8) | b;
    }
    rc.flush();
    out.insert(out.end(), rc.out.begin(), rc.out.end());
}

static void decode(const vector<uint8_t> &in, vector<uint8_t> &out) {
    initTables();
    if (in.size() < 12 || memcmp(in.data(), "CM02", 4) != 0) { cerr << "bad magic\n"; exit(1); }
    size_t p = 4;
    uint64_t n = getU64(in, p);
    if (n > (uint64_t)1 << 30) exit(1);
    out.reserve((size_t)n);
    CMModel model;
    ArithmeticDecoder rc(in, 12);
    uint64_t hist = 0;
    for (uint64_t i = 0; i < n; ++i) {
        uint32_t c0 = 1;
        uint32_t histLo = (uint32_t)hist;
        for (int k = 7; k >= 0; --k) {
            uint32_t idx[NMODELS];
            int16_t st[NMODELS];
            int mixctx;
            uint32_t pr = model.predict(histLo, hist, c0, idx, st, mixctx);
            int bit = rc.decode(pr);
            model.update(idx, st, bit, mixctx, pr);
            c0 = (c0 << 1) | (uint32_t)bit;
        }
        uint8_t b = (uint8_t)(c0 & 255);
        out.push_back(b);
        hist = (hist << 8) | b;
    }
}

} // namespace ctxmix_codec
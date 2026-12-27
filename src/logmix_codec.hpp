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
#include <cmath>
namespace logmix_codec {
using namespace std;

static const uint32_t MASK = (1u << 20) - 1;
static const uint32_t TSIZE = (1u << 20);

struct ArithmeticEncoder {
    uint32_t x1 = 0, x2 = 0xFFFFFFFFu;
    uint8_t *out;
    size_t outpos;
    size_t outcap;
    inline void encode(int y, uint32_t p) {
        uint32_t xmid = x1 + (uint32_t)(((uint64_t)(x2 - x1) * p) >> 16);
        if (y) x2 = xmid; else x1 = xmid + 1;
        if (((x1 ^ x2) & 0xFF000000u) == 0) {
            do {
                if (outpos < outcap) out[outpos++] = (uint8_t)(x2 >> 24);
                x1 <<= 8; x2 = (x2 << 8) | 255u;
            } while (((x1 ^ x2) & 0xFF000000u) == 0);
        }
    }
    void flush() {
        for (int i = 0; i < 4; ++i) {
            if (outpos < outcap) out[outpos++] = (uint8_t)(x1 >> 24);
            x1 <<= 8;
        }
    }
};
struct ArithmeticDecoder {
    uint32_t x1 = 0, x2 = 0xFFFFFFFFu, x = 0;
    size_t pos; const uint8_t *in; size_t insize;
    ArithmeticDecoder(const uint8_t *buf, size_t start, size_t n) : pos(start), in(buf), insize(n) {
        for (int i = 0; i < 4; ++i) x = (x << 8) | next_byte();
    }
    inline uint8_t next_byte() { return pos < insize ? in[pos++] : 0; }
    inline int decode(uint32_t p) {
        uint32_t xmid = x1 + (uint32_t)(((uint64_t)(x2 - x1) * p) >> 16);
        int y = (x <= xmid);
        if (y) x2 = xmid; else x1 = xmid + 1;
        if (((x1 ^ x2) & 0xFF000000u) == 0) {
            do {
                x1 <<= 8; x2 = (x2 << 8) | 255u; x = (x << 8) | next_byte();
            } while (((x1 ^ x2) & 0xFF000000u) == 0);
        }
        return y;
    }
};

static int16_t stretch_tab[4096];
static uint16_t squash_tab[4096];

static void init_tables() {
    for (int i = 0; i < 4096; ++i) {
        double p = (i + 0.5) / 4096.0;
        double s = log(p / (1.0 - p)) * 256.0;
        if (s > 2047) s = 2047;
        if (s < -2047) s = -2047;
        stretch_tab[i] = (int16_t)lround(s);
    }
    for (int i = 0; i < 4096; ++i) {
        double x = (i - 2048) / 256.0;
        double p = 1.0 / (1.0 + exp(-x));
        int v = (int)lround(p * 4096.0);
        if (v < 1) v = 1;
        if (v > 4095) v = 4095;
        squash_tab[i] = (uint16_t)v;
    }
}
static inline int squash(int x) {
    x = x < -2047 ? -2047 : (x > 2047 ? 2047 : x);
    return squash_tab[x + 2048];
}

struct MixState {
    uint32_t idx0, idx1, idx2, idx3;
    int s0, s1, s2, s3;
    int pmix;
    int mixctx;
    uint32_t apm1_idx;
    uint16_t p0, p1, p2, p3;
};

struct LogisticMixModel {
    uint16_t *tables;
    int w[256][4];
    uint16_t *apm1;

    LogisticMixModel() {
        tables = (uint16_t*)aligned_alloc(64, 4 * TSIZE * sizeof(uint16_t));
        apm1 = (uint16_t*)aligned_alloc(64, 256 * 33 * sizeof(uint16_t));
        uint64_t *t64 = (uint64_t*)tables;
        uint64_t init64 = 0x8000800080008000ULL;
        for (size_t i = 0; i < (4 * TSIZE) / 4; ++i) t64[i] = init64;
        for (int i = 0; i < 256; ++i) {
            w[i][0] = 256; w[i][1] = 384; w[i][2] = 512; w[i][3] = 640;
        }
        for (int i = 0; i < 256; ++i) {
            uint16_t *row = apm1 + i * 33;
            for (int j = 0; j < 33; ++j) {
                int x = (j - 16) * 128;
                int p = squash(x);
                row[j] = (uint16_t)(p << 4);
            }
        }
    }
    ~LogisticMixModel() {
        free(tables); free(apm1);
    }

    inline uint32_t predict(uint32_t hist, uint32_t c0, MixState &st) {
        uint32_t hc0 = c0 * 0x9E3779B1u;
        hc0 ^= hc0 >> 15;
        uint32_t h0 = hc0 & MASK;
        uint32_t h1in = (((hist & 0xFFu) << 8) | c0) * 0x9E3779B1u;
        h1in ^= h1in >> 15;
        uint32_t h1 = h1in & MASK;
        uint32_t h2in = (((hist & 0xFFFFu) << 8) | c0) * 0x9E3779B1u;
        h2in ^= h2in >> 15;
        uint32_t h2 = h2in & MASK;
        uint32_t h3in = (((hist & 0xFFFFFFu) << 8) | c0) * 0x9E3779B1u;
        h3in ^= h3in >> 15;
        uint32_t h3 = h3in & MASK;

        st.idx0 = h0; st.idx1 = h1; st.idx2 = h2; st.idx3 = h3;

        uint16_t p0 = tables[h0];
        uint16_t p1 = tables[TSIZE + h1];
        uint16_t p2 = tables[2 * TSIZE + h2];
        uint16_t p3 = tables[3 * TSIZE + h3];
        st.p0 = p0; st.p1 = p1; st.p2 = p2; st.p3 = p3;

        const int16_t *stt = stretch_tab;
        int s0 = stt[p0 >> 4];
        int s1 = stt[p1 >> 4];
        int s2 = stt[p2 >> 4];
        int s3 = stt[p3 >> 4];
        st.s0 = s0; st.s1 = s1; st.s2 = s2; st.s3 = s3;

        int mixctx = (int)c0;
        st.mixctx = mixctx;
        const int *wm = w[mixctx];
        int dot = (wm[0] * s0 + wm[1] * s1 + wm[2] * s2 + wm[3] * s3) >> 8;
        int pm = squash(dot);
        st.pmix = pm;

        int stq = stt[pm];
        int bin = (stq + 2048) >> 7;
        bin = bin < 0 ? 0 : (bin > 31 ? 31 : bin);
        int frac = (stq + 2048) & 127;
        uint32_t base1 = (uint32_t)mixctx * 33;
        const uint16_t *ap = apm1 + base1;
        int pa = ap[bin] >> 4;
        int pb = ap[bin + 1] >> 4;
        int p_apm1 = pa + (((pb - pa) * frac) >> 7);
        p_apm1 = p_apm1 < 1 ? 1 : (p_apm1 > 4095 ? 4095 : p_apm1);
        st.apm1_idx = base1 + bin;
        int pfinal = (p_apm1 * 3 + pm) >> 2;
        pfinal = pfinal < 1 ? 1 : (pfinal > 4095 ? 4095 : pfinal);
        return (uint32_t)pfinal << 4;
    }

    inline void update(const MixState &st, int bit) {
        int target = bit ? 65535 : 0;
        const int16_t *stt = stretch_tab;

        int np0 = st.p0 + ((target - (int)st.p0) >> 5);
        np0 = np0 < 1 ? 1 : (np0 > 65535 ? 65535 : np0);
        tables[st.idx0] = (uint16_t)np0;
        int s0 = stt[np0 >> 4];

        int np1 = st.p1 + ((target - (int)st.p1) >> 5);
        np1 = np1 < 1 ? 1 : (np1 > 65535 ? 65535 : np1);
        tables[TSIZE + st.idx1] = (uint16_t)np1;
        int s1 = stt[np1 >> 4];

        int np2 = st.p2 + ((target - (int)st.p2) >> 5);
        np2 = np2 < 1 ? 1 : (np2 > 65535 ? 65535 : np2);
        tables[2 * TSIZE + st.idx2] = (uint16_t)np2;
        int s2 = stt[np2 >> 4];

        int np3 = st.p3 + ((target - (int)st.p3) >> 5);
        np3 = np3 < 1 ? 1 : (np3 > 65535 ? 65535 : np3);
        tables[3 * TSIZE + st.idx3] = (uint16_t)np3;
        int s3 = stt[np3 >> 4];

        int *wm = w[st.mixctx];
        int target12 = bit ? 4096 : 0;
        int e = target12 - st.pmix;
        {
            int nw = wm[0] + ((e * s0) >> 14);
            wm[0] = nw < -4096 ? -4096 : (nw > 4096 ? 4096 : nw);
        }
        {
            int nw = wm[1] + ((e * s1) >> 14);
            wm[1] = nw < -4096 ? -4096 : (nw > 4096 ? 4096 : nw);
        }
        {
            int nw = wm[2] + ((e * s2) >> 14);
            wm[2] = nw < -4096 ? -4096 : (nw > 4096 ? 4096 : nw);
        }
        {
            int nw = wm[3] + ((e * s3) >> 14);
            wm[3] = nw < -4096 ? -4096 : (nw > 4096 ? 4096 : nw);
        }

        int target16 = bit ? 65535 : 0;
        uint16_t *ap = apm1 + st.apm1_idx;
        int pa = (int)ap[0] + ((target16 - (int)ap[0]) >> 6);
        pa = pa < 1 ? 1 : (pa > 65535 ? 65535 : pa);
        ap[0] = (uint16_t)pa;
        int pb = (int)ap[1] + ((target16 - (int)ap[1]) >> 6);
        pb = pb < 1 ? 1 : (pb > 65535 ? 65535 : pb);
        ap[1] = (uint16_t)pb;
    }
};

static vector<uint8_t> read_all(const string &path) {
    ifstream f(path, ios::binary);
    if (!f) { cerr << "cannot open " << path << "\n"; exit(1); }
    f.seekg(0, ios::end);
    streamsize sz = f.tellg();
    f.seekg(0, ios::beg);
    vector<uint8_t> v((size_t)sz);
    if (sz > 0) f.read(reinterpret_cast<char*>(v.data()), sz);
    return v;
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

static inline void process_byte_enc(LogisticMixModel &model, ArithmeticEncoder &rc, uint32_t &hist, uint8_t b) {
    uint32_t c0 = 1;
    for (int k = 7; k >= 0; --k) {
        int bit = (b >> k) & 1;
        MixState st;
        uint32_t p = model.predict(hist, c0, st);
        rc.encode(bit, p);
        model.update(st, bit);
        c0 = (c0 << 1) | (uint32_t)bit;
    }
    hist = (hist << 8) | b;
}

static inline uint8_t process_byte_dec(LogisticMixModel &model, ArithmeticDecoder &rc, uint32_t &hist) {
    uint32_t c0 = 1;
    for (int k = 7; k >= 0; --k) {
        MixState st;
        uint32_t pr = model.predict(hist, c0, st);
        int bit = rc.decode(pr);
        model.update(st, bit);
        c0 = (c0 << 1) | (uint32_t)bit;
    }
    uint8_t b = (uint8_t)(c0 & 255);
    hist = (hist << 8) | b;
    return b;
}

static void encode(const vector<uint8_t> &in, vector<uint8_t> &out) {
    init_tables();
    out.reserve(in.size() / 2 + 64);
    out.insert(out.end(), {'M', 'I', 'X', '3'});
    put_u64(out, (uint64_t)in.size());
    LogisticMixModel model;
    vector<uint8_t> rcbuf;
    rcbuf.resize(in.size() + 64);
    ArithmeticEncoder rc;
    rc.out = rcbuf.data();
    rc.outpos = 0;
    rc.outcap = rcbuf.size();
    uint32_t hist = 0;
    for (uint8_t b : in) {
        process_byte_enc(model, rc, hist, b);
    }
    rc.flush();
    out.insert(out.end(), rcbuf.begin(), rcbuf.begin() + rc.outpos);
}
static void decode(const vector<uint8_t> &in, vector<uint8_t> &out) {
    init_tables();
    if (in.size() < 12 || memcmp(in.data(), "MIX3", 4) != 0) { cerr << "bad magic\n"; exit(1); }
    size_t p = 4; uint64_t n = get_u64(in, p);
    if (n > (uint64_t)1 << 30) exit(1);
    out.reserve((size_t)n);
    LogisticMixModel model;
    ArithmeticDecoder rc(in.data(), 12, in.size());
    uint32_t hist = 0;
    for (uint64_t i = 0; i < n; ++i) {
        uint8_t b = process_byte_dec(model, rc, hist);
        out.push_back(b);
    }
}
} // namespace logmix_codec
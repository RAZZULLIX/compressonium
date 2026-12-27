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

// Baseline match-model compressor: 5 hashed context models plus one adaptive
// match predictor (last occurrence of the 4-byte context) mixed linearly into
// a binary arithmetic coder. Isolates match prediction quality.

static const uint32_t MASK = (1u << 20) - 1;
static const uint32_t MATCH_MASK = (1u << 20) - 1;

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
static inline uint32_t ctxhash(const uint8_t *p) {
    uint32_t h = (uint32_t)p[0] * 0x9E3779B1u;
    h ^= (uint32_t)p[1] * 0x85EBCA77u;
    h ^= (uint32_t)p[2] * 0xC2B2AE3Du;
    h ^= (uint32_t)p[3] * 0x27D4EB2Fu;
    h ^= h >> 15;
    return h & MATCH_MASK;
}

struct MatchModel {
    vector<int32_t> tab;
    vector<uint16_t> prob;
    MatchModel() : tab(1u << 20, -1), prob(64 * 2 * 256, 32768) {}
    // Prepare per-byte prediction. Returns context byte and confidence length.
    inline void at_byte(const vector<uint8_t> &hist, size_t pos, int32_t &pred_pos, uint8_t &pred_byte, uint32_t &mlen) {
        pred_pos = -1; pred_byte = 0; mlen = 0;
        if (pos < 4) return;
        uint32_t h = ctxhash(&hist[pos - 4]);
        int32_t p = tab[h];
        tab[h] = (int32_t)pos;
        if (p >= 0 && (size_t)p < pos) {
            pred_pos = p; pred_byte = hist[(size_t)p];
            uint32_t m = 0;
            while (m < 64 && pos > m && p > 0 && hist[pos - 1 - m] == hist[(size_t)p - 1 - m]) ++m;
            mlen = m;
        }
    }
    inline uint32_t predict(uint32_t c0, int bit_pos, uint8_t pred_byte, uint32_t mlen, uint32_t &pidx) {
        int pred_bit = (pred_byte >> bit_pos) & 1;
        uint32_t bucket = mlen > 63 ? 63 : mlen;
        pidx = ((bucket << 1) | (uint32_t)pred_bit) << 8 | (c0 & 255u);
        uint32_t p = prob[pidx];
        if (p < 1) p = 1; else if (p > 65535) p = 65535;
        return p;
    }
    inline void update(uint32_t pidx, int bit) {
        int p = (int)prob[pidx];
        int target = bit ? 65535 : 0;
        p += (target - p) >> 4;
        if (p < 1) p = 1; else if (p > 65535) p = 65535;
        prob[pidx] = (uint16_t)p;
    }
};

struct CMModel {
    vector<uint16_t> t0, t1, t2, t3, t4;
    MatchModel mm;
    CMModel() : t0(1u << 20, 32768), t1(1u << 20, 32768), t2(1u << 20, 32768),
                t3(1u << 20, 32768), t4(1u << 20, 32768) {}
    inline uint32_t predict(uint32_t hist, uint32_t c0, uint32_t idx[5], uint32_t &pidx,
                            bool has_match, uint8_t pred_byte, uint32_t mlen, int bit_pos) {
        idx[0] = mixhash(c0, 0x1234567u);
        idx[1] = mixhash((hist & 0xFFu) << 8 | c0, 0x2345678u);
        idx[2] = mixhash((hist & 0xFFFFu) << 8 | c0, 0x3456789u);
        idx[3] = mixhash((hist & 0xFFFFFFu) << 8 | c0, 0x456789Au);
        idx[4] = mixhash(hist, c0);
        uint32_t sum = (uint32_t)t0[idx[0]] + 2u * t1[idx[1]] + 2u * t2[idx[2]]
                     + 3u * t3[idx[3]] + 3u * t4[idx[4]];
        uint32_t wsum = 11u;
        if (has_match) {
            uint32_t pm = mm.predict(c0, bit_pos, pred_byte, mlen, pidx);
            sum += 4u * pm; wsum += 4u;
        } else {
            pidx = 0;
        }
        uint32_t p = sum / wsum;
        if (p < 1) p = 1; else if (p > 65535) p = 65535;
        return p;
    }
    inline void update(const uint32_t idx[5], uint32_t pidx, bool has_match, int bit) {
        uint16_t *tabs[5] = {t0.data(), t1.data(), t2.data(), t3.data(), t4.data()};
        int target = bit ? 65535 : 0;
        for (int m = 0; m < 5; ++m) {
            int p = (int)tabs[m][idx[m]];
            p += (target - p) >> 5;
            if (p < 1) p = 1; else if (p > 65535) p = 65535;
            tabs[m][idx[m]] = (uint16_t)p;
        }
        if (has_match) mm.update(pidx, bit);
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
    out.insert(out.end(), {'M', 'A', 'T', '1'});
    put_u64(out, (uint64_t)in.size());
    CMModel model;
    ArithmeticEncoder rc;
    vector<uint8_t> hist;
    hist.reserve(in.size());
    uint32_t h32 = 0;
    for (size_t i = 0; i < in.size(); ++i) {
        uint8_t b = in[i];
        int32_t pred_pos; uint8_t pred_byte; uint32_t mlen;
        model.mm.at_byte(in, i, pred_pos, pred_byte, mlen);
        bool has_match = pred_pos >= 0;
        uint32_t c0 = 1;
        for (int k = 7; k >= 0; --k) {
            int bit = (b >> k) & 1;
            uint32_t idx[5], pidx;
            uint32_t p = model.predict(h32, c0, idx, pidx, has_match, pred_byte, mlen, k);
            rc.encode(bit, p);
            model.update(idx, pidx, has_match, bit);
            c0 = (c0 << 1) | (uint32_t)bit;
        }
        h32 = (h32 << 8) | b;
        hist.push_back(b);
    }
    rc.flush();
    out.insert(out.end(), rc.out.begin(), rc.out.end());
}

static void decode(const vector<uint8_t> &in, vector<uint8_t> &out) {
    if (in.size() < 12 || memcmp(in.data(), "MAT1", 4) != 0) { cerr << "bad magic\n"; exit(1); }
    size_t p = 4;
    uint64_t n = get_u64(in, p);
    if (n > (uint64_t)1 << 30) exit(1);
    out.reserve((size_t)n);
    CMModel model;
    ArithmeticDecoder rc(in, 12);
    vector<uint8_t> hist;
    hist.reserve((size_t)n);
    uint32_t h32 = 0;
    for (uint64_t i = 0; i < n; ++i) {
        int32_t pred_pos; uint8_t pred_byte; uint32_t mlen;
        model.mm.at_byte(hist, hist.size(), pred_pos, pred_byte, mlen);
        bool has_match = pred_pos >= 0;
        uint32_t c0 = 1;
        for (int k = 7; k >= 0; --k) {
            uint32_t idx[5], pidx;
            uint32_t pr = model.predict(h32, c0, idx, pidx, has_match, pred_byte, mlen, k);
            int bit = rc.decode(pr);
            model.update(idx, pidx, has_match, bit);
            c0 = (c0 << 1) | (uint32_t)bit;
        }
        uint8_t b = (uint8_t)(c0 & 255);
        out.push_back(b);
        hist.push_back(b);
        h32 = (h32 << 8) | b;
    }
}

int main(int argc, char **argv) {
    if (argc != 4) { cerr << "usage: match_model c|d in out\n"; return 2; }
    string mode = argv[1];
    vector<uint8_t> in = read_all(argv[2]), out;
    if (mode == "c") encode(in, out);
    else if (mode == "d") decode(in, out);
    else return 2;
    write_all(argv[3], out);
    return 0;
}

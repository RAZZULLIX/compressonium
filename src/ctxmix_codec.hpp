#pragma once
#include <bits/stdc++.h>
namespace ctxmix_codec {
using namespace std;

// Improved bitwise context-mixing compressor:
//   - 7 hashed context models (orders 0..6) with adaptive probability tables
//   - logistic mixing (stretch/squash) with per-context adaptive weights
//   - binary arithmetic coder
//   - compact memory footprint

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

static inline uint32_t mixhash(uint32_t a, uint32_t b) {
    uint32_t h = a * 0x9E3779B1u ^ b * 0x85EBCA77u;
    h ^= h >> 15;
    h *= 0xC2B2AE3Du;
    h ^= h >> 13;
    return h & MASK;
}

// stretch/squash tables for logistic mixing
static int stretch_tab[4096];
static int squash_tab[4096];

static void init_tables() {
    for (int i = 0; i < 4096; ++i) {
        double p = (i + 0.5) / 4096.0;
        double s = log(p / (1.0 - p));
        int v = (int)lround(s * 256.0);
        if (v < -2047) v = -2047;
        if (v > 2047) v = 2047;
        stretch_tab[i] = v;
    }
    for (int i = 0; i < 4096; ++i) {
        double x = (i - 2048) / 256.0;
        double p = 1.0 / (1.0 + exp(-x));
        int v = (int)lround(p * 4096.0);
        if (v < 1) v = 1;
        if (v > 4095) v = 4095;
        squash_tab[i] = v;
    }
}

static inline int squash(int x) {
    if (x < -2047) x = -2047;
    if (x > 2047) x = 2047;
    return squash_tab[x + 2048];
}

static inline int stretch(int p) {
    if (p < 1) p = 1;
    if (p > 4095) p = 4095;
    return stretch_tab[p];
}

static const int NMODELS = 7;

struct CMModel {
    vector<uint16_t> tabs[NMODELS];
    // mixer weights: per-model weight, indexed by a small context (c0 high bits)
    static const int MIXCTX = 256;
    int32_t weights[MIXCTX][NMODELS];
    int32_t bias[MIXCTX];

    CMModel() {
        for (int i = 0; i < NMODELS; ++i) tabs[i].assign(1u << 20, 32768);
        for (int c = 0; c < MIXCTX; ++c) {
            for (int m = 0; m < NMODELS; ++m) weights[c][m] = 65536 / NMODELS;
            bias[c] = 0;
        }
    }

    inline uint32_t predict(uint32_t hist, uint32_t c0, uint32_t idx[NMODELS], int &mixctx) {
        idx[0] = mixhash(c0, 0x1234567u);
        idx[1] = mixhash((hist & 0xFFu) << 8 | c0, 0x2345678u);
        idx[2] = mixhash((hist & 0xFFFFu) << 8 | c0, 0x3456789u);
        idx[3] = mixhash((hist & 0xFFFFFFu) << 8 | c0, 0x456789Au);
        idx[4] = mixhash(hist, c0);
        idx[5] = mixhash((hist & 0xFFFFFFFFFFull) ^ (c0 * 0x9E3779B1u), 0x56789ABu);
        idx[6] = mixhash((hist & 0xFFFFFFFFFFFFull) ^ (c0 * 0x85EBCA77u), 0x6789ABCu);

        mixctx = (int)(c0 & 255u);

        int64_t sum = bias[mixctx] << 8;
        for (int m = 0; m < NMODELS; ++m) {
            int p = tabs[m][idx[m]];
            int st = stretch(p >> 4);
            sum += (int64_t)weights[mixctx][m] * st;
        }
        int st = (int)(sum >> 16);
        int p = squash(st);
        if (p < 1) p = 1; else if (p > 4095) p = 4095;
        return (uint32_t)(p << 4);
    }

    inline void update(const uint32_t idx[NMODELS], int bit, int mixctx, uint32_t p_used) {
        int target = bit ? 65535 : 0;
        for (int m = 0; m < NMODELS; ++m) {
            int p = (int)tabs[m][idx[m]];
            p += (target - p) >> 5;
            if (p < 1) p = 1; else if (p > 65535) p = 65535;
            tabs[m][idx[m]] = (uint16_t)p;
        }
        // update mixer weights
        int p12 = (int)(p_used >> 4);
        if (p12 < 1) p12 = 1; else if (p12 > 4095) p12 = 4095;
        int err = (bit ? 4096 : 0) - p12;
        for (int m = 0; m < NMODELS; ++m) {
            int p = tabs[m][idx[m]];
            int st = stretch(p >> 4);
            int64_t delta = (int64_t)err * st;
            weights[mixctx][m] += (int32_t)(delta >> 10);
        }
        bias[mixctx] += (err >> 6);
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
    for (int i = 0; i < 8; ++i) { if (p >= b.size()) exit(1); v |= ((uint64_t)b[p++] << (8 * i)); }
    return v;
}

static void encode(const vector<uint8_t> &in, vector<uint8_t> &out) {
    init_tables();
    out.insert(out.end(), {'C', 'M', '0', '2'});
    put_u64(out, (uint64_t)in.size());
    CMModel model;
    ArithmeticEncoder rc;
    uint64_t hist = 0;
    for (uint8_t b : in) {
        uint32_t c0 = 1;
        for (int k = 7; k >= 0; --k) {
            int bit = (b >> k) & 1;
            uint32_t idx[NMODELS];
            int mixctx;
            uint32_t p = model.predict((uint32_t)hist, c0, idx, mixctx);
            rc.encode(bit, p);
            model.update(idx, bit, mixctx, p);
            c0 = (c0 << 1) | (uint32_t)bit;
        }
        hist = (hist << 8) | b;
    }
    rc.flush();
    out.insert(out.end(), rc.out.begin(), rc.out.end());
}

static void decode(const vector<uint8_t> &in, vector<uint8_t> &out) {
    init_tables();
    if (in.size() < 12 || memcmp(in.data(), "CM02", 4) != 0) { cerr << "bad magic\n"; exit(1); }
    size_t p = 4;
    uint64_t n = get_u64(in, p);
    if (n > (uint64_t)1 << 30) exit(1);
    out.reserve((size_t)n);
    CMModel model;
    ArithmeticDecoder rc(in, 12);
    uint64_t hist = 0;
    for (uint64_t i = 0; i < n; ++i) {
        uint32_t c0 = 1;
        for (int k = 7; k >= 0; --k) {
            uint32_t idx[NMODELS];
            int mixctx;
            uint32_t pr = model.predict((uint32_t)hist, c0, idx, mixctx);
            int bit = rc.decode(pr);
            model.update(idx, bit, mixctx, pr);
            c0 = (c0 << 1) | (uint32_t)bit;
        }
        uint8_t b = (uint8_t)(c0 & 255);
        out.push_back(b);
        hist = (hist << 8) | b;
    }
}

} // namespace ctxmix_codec
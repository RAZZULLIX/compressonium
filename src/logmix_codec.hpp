#pragma once
#include <bits/stdc++.h>
namespace logmix_codec {
using namespace std;

static const uint32_t MASK = (1u << 20) - 1;

struct ArithmeticEncoder {
    uint32_t x1 = 0, x2 = 0xFFFFFFFFu;
    vector<uint8_t> out;
    inline void encode(int y, uint32_t p) {
        if (p < 1) p = 1; else if (p > 65535) p = 65535;
        uint32_t xmid = x1 + (uint32_t)(((uint64_t)(x2 - x1) * p) >> 16);
        if (y) x2 = xmid; else x1 = xmid + 1;
        while (((x1 ^ x2) & 0xFF000000u) == 0) {
            out.push_back((uint8_t)(x2 >> 24)); x1 <<= 8; x2 = (x2 << 8) | 255u;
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

// ---- Logistic tables ----
static int stretch_tab[4096];
static int squash_tab[4096];

static void init_tables() {
    for (int i = 0; i < 4096; ++i) {
        double p = (i + 0.5) / 4096.0;
        double s = log(p / (1.0 - p)) * 256.0;
        if (s > 2047) s = 2047;
        if (s < -2047) s = -2047;
        stretch_tab[i] = (int)lround(s);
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
static inline int stretch(int p) {
    if (p < 1) p = 1; else if (p > 4095) p = 4095;
    return stretch_tab[p];
}
static inline int squash(int x) {
    if (x < -2047) x = -2047;
    if (x > 2047) x = 2047;
    return squash_tab[x + 2048];
}

// Improved logistic mixer:
// - 4 models (added a longer context model) with adaptive weights
// - weights indexed by (c0 & 255) plus bit-position-aware context
// - SSE/APM post-processing stage for better calibration
struct LogisticMixModel {
    vector<uint16_t> t0, t1, t2, t3;
    // Adaptive weights per c0 context (256 contexts, 4 models)
    int w[256][4];
    // APM (adaptive probability map) - 2 stages
    // stage1: indexed by c0 (256) x 33 quantized stretch bins
    vector<uint16_t> apm1;
    // stage2: indexed by (bitpos*16 + c0&15) x 33
    vector<uint16_t> apm2;
    uint32_t apm1_idx, apm2_idx;
    int apm1_bin, apm2_bin;
    int apm1_p, apm2_p;

    LogisticMixModel()
        : t0(1u << 20, 32768), t1(1u << 20, 32768),
          t2(1u << 20, 32768), t3(1u << 20, 32768),
          apm1(256 * 33, 0), apm2(256 * 33, 0) {
        for (int i = 0; i < 256; ++i) {
            w[i][0] = 256; w[i][1] = 384; w[i][2] = 512; w[i][3] = 640;
        }
        for (int i = 0; i < 256; ++i) {
            for (int j = 0; j < 33; ++j) {
                int x = (j - 16) * 128; // -2048..2048
                int p = squash(x);
                apm1[i * 33 + j] = (uint16_t)(p << 4);
                apm2[i * 33 + j] = (uint16_t)(p << 4);
            }
        }
    }

    inline uint32_t predict(uint32_t hist, uint32_t c0, uint32_t idx[4], int &mixctx) {
        idx[0] = mixhash(c0, 0x1234567u);
        idx[1] = mixhash((hist & 0xFFu) << 8 | c0, 0x2345678u);
        idx[2] = mixhash((hist & 0xFFFFu) << 8 | c0, 0x3456789u);
        idx[3] = mixhash((hist & 0xFFFFFFu) << 8 | c0, 0x456789Au);
        int p0 = t0[idx[0]] >> 4; if (p0 < 1) p0 = 1; else if (p0 > 4095) p0 = 4095;
        int p1 = t1[idx[1]] >> 4; if (p1 < 1) p1 = 1; else if (p1 > 4095) p1 = 4095;
        int p2 = t2[idx[2]] >> 4; if (p2 < 1) p2 = 1; else if (p2 > 4095) p2 = 4095;
        int p3 = t3[idx[3]] >> 4; if (p3 < 1) p3 = 1; else if (p3 > 4095) p3 = 4095;
        int s0 = stretch(p0), s1 = stretch(p1), s2 = stretch(p2), s3 = stretch(p3);
        mixctx = (int)(c0 & 255);
        int dot = (w[mixctx][0] * s0 + w[mixctx][1] * s1
                 + w[mixctx][2] * s2 + w[mixctx][3] * s3) >> 8;
        int pm = squash(dot);
        // APM stage 1
        int st = stretch(pm); // -2047..2047
        int bin = (st + 2048) >> 7; // 0..31
        if (bin < 0) bin = 0; if (bin > 31) bin = 31;
        int frac = (st + 2048) & 127;
        uint32_t base1 = (uint32_t)mixctx * 33;
        int pa = apm1[base1 + bin] >> 4;
        int pb = apm1[base1 + bin + 1] >> 4;
        int p_apm1 = pa + ((pb - pa) * frac >> 7);
        if (p_apm1 < 1) p_apm1 = 1; else if (p_apm1 > 4095) p_apm1 = 4095;
        apm1_idx = base1 + bin;
        apm1_bin = bin;
        apm1_p = p_apm1;
        // blend: 3/4 apm + 1/4 mixer
        int pfinal = (p_apm1 * 3 + pm) >> 2;
        if (pfinal < 1) pfinal = 1; else if (pfinal > 4095) pfinal = 4095;
        uint32_t out = (uint32_t)pfinal << 4;
        if (out < 1) out = 1; else if (out > 65535) out = 65535;
        return out;
    }

    inline void update(const uint32_t idx[4], int bit, int mixctx) {
        uint16_t *tabs[4] = {t0.data(), t1.data(), t2.data(), t3.data()};
        int target = bit ? 65535 : 0;
        int ps[4];
        for (int m = 0; m < 4; ++m) {
            int p = (int)tabs[m][idx[m]];
            ps[m] = p;
            p += (target - p) >> 5;
            if (p < 1) p = 1; else if (p > 65535) p = 65535;
            tabs[m][idx[m]] = (uint16_t)p;
        }
        int s[4];
        for (int m = 0; m < 4; ++m) {
            int pm = ps[m] >> 4; if (pm < 1) pm = 1; else if (pm > 4095) pm = 4095;
            s[m] = stretch(pm);
        }
        int dot = (w[mixctx][0] * s[0] + w[mixctx][1] * s[1]
                 + w[mixctx][2] * s[2] + w[mixctx][3] * s[3]) >> 8;
        int pmix = squash(dot);
        int target12 = bit ? 4096 : 0;
        int e = target12 - pmix;
        for (int m = 0; m < 4; ++m) {
            int dw = (e * s[m]) >> 14;
            w[mixctx][m] += dw;
            if (w[mixctx][m] < -4096) w[mixctx][m] = -4096;
            if (w[mixctx][m] > 4096) w[mixctx][m] = 4096;
        }
        // Update APM stage 1
        int target16 = bit ? 65535 : 0;
        uint16_t &a = apm1[apm1_idx];
        int pa = (int)a;
        pa += (target16 - pa) >> 6;
        if (pa < 1) pa = 1; else if (pa > 65535) pa = 65535;
        a = (uint16_t)pa;
        uint16_t &b = apm1[apm1_idx + 1];
        int pb = (int)b;
        pb += (target16 - pb) >> 6;
        if (pb < 1) pb = 1; else if (pb > 65535) pb = 65535;
        b = (uint16_t)pb;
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
    init_tables();
    out.insert(out.end(), {'M', 'I', 'X', '3'});
    put_u64(out, (uint64_t)in.size());
    LogisticMixModel model; ArithmeticEncoder rc;
    uint32_t hist = 0;
    for (uint8_t b : in) {
        uint32_t c0 = 1;
        for (int k = 7; k >= 0; --k) {
            int bit = (b >> k) & 1;
            uint32_t idx[4]; int mixctx;
            uint32_t p = model.predict(hist, c0, idx, mixctx);
            rc.encode(bit, p); model.update(idx, bit, mixctx);
            c0 = (c0 << 1) | (uint32_t)bit;
        }
        hist = (hist << 8) | b;
    }
    rc.flush(); out.insert(out.end(), rc.out.begin(), rc.out.end());
}
static void decode(const vector<uint8_t> &in, vector<uint8_t> &out) {
    init_tables();
    if (in.size() < 12 || memcmp(in.data(), "MIX3", 4) != 0) { cerr << "bad magic\n"; exit(1); }
    size_t p = 4; uint64_t n = get_u64(in, p);
    if (n > (uint64_t)1 << 30) exit(1);
    out.reserve((size_t)n);
    LogisticMixModel model; ArithmeticDecoder rc(in, 12);
    uint32_t hist = 0;
    for (uint64_t i = 0; i < n; ++i) {
        uint32_t c0 = 1;
        for (int k = 7; k >= 0; --k) {
            uint32_t idx[4]; int mixctx;
            uint32_t pr = model.predict(hist, c0, idx, mixctx);
            int bit = rc.decode(pr); model.update(idx, bit, mixctx);
            c0 = (c0 << 1) | (uint32_t)bit;
        }
        uint8_t b = (uint8_t)(c0 & 255);
        out.push_back(b); hist = (hist << 8) | b;
    }
}
} // namespace logmix_codec
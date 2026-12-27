// Copyright (c) 2026 LABORATORI RAZZULLIX SRL <https://laboratorirazzullix.it>
// SPDX-License-Identifier: GPL-3.0-or-later
//
// This file is part of Compressonium. It is free software: you can redistribute
// it and/or modify it under the terms of the GNU General Public License as
// published by the Free Software Foundation, either version 3 of the License,
// or (at your option) any later version. Distributed WITHOUT ANY WARRANTY;
// see LICENSE for the full terms.
#include <bits/stdc++.h>
#include "libsais.h"
#include "wiki_title_echo.hpp"
#include "wiki_link_echo.hpp"
#include "fx2wrt_api.hpp"
using namespace std;

static const uint32_t TOP = 1u << 24;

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
            do { out.push_back((uint8_t)(temp + carry)); temp = 0xFF; } while (--cache_size != 0);
            cache = (uint8_t)((uint32_t)low >> 24);
        }
        ++cache_size;
        low = (uint64_t)((uint32_t)low << 8);
    }
    inline void encode_bit(int prob0, int bit) {
        uint32_t p0 = (uint32_t)prob0;
        uint32_t bound = (range >> 12) * p0;
        if (bit == 0) { range = bound; }
        else { low += bound; range -= bound; }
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
    inline int decode_bit(int prob0) {
        uint32_t p0 = (uint32_t)prob0;
        uint32_t bound = (range >> 12) * p0;
        int bit;
        if (code < bound) { range = bound; bit = 0; }
        else { code -= bound; range -= bound; bit = 1; }
        while (range < TOP) { code = (code << 8) | next_byte(); range <<= 8; }
        return bit;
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
static void put_i32(vector<uint8_t> &o, int32_t v) {
    uint32_t u = (uint32_t)v;
    for (int i = 0; i < 4; ++i) o.push_back((uint8_t)(u >> (8 * i)));
}
static int32_t get_i32(const vector<uint8_t> &b, size_t &p) {
    uint32_t u = 0;
    for (int i = 0; i < 4; ++i) { if (p >= b.size()) exit(1); u |= (uint32_t)b[p++] << (8 * i); }
    return (int32_t)u;
}

static int logit_table[4096];
static int squash_table[4097];
static bool logit_inited = false;
static void init_logit() {
    if (logit_inited) return;
    for (int i = 0; i < 4096; ++i) {
        double p = (i + 0.5) / 4096.0;
        double l = log(p / (1.0 - p));
        int v = (int)llround(l * 256.0);
        if (v < -2047) v = -2047;
        if (v > 2047) v = 2047;
        logit_table[i] = v;
    }
    for (int i = 0; i <= 4096; ++i) {
        int l = i - 2048;
        double x = l / 256.0;
        double p = 1.0 / (1.0 + exp(-x));
        int v = (int)llround(p * 4096.0);
        if (v < 1) v = 1;
        if (v > 4095) v = 4095;
        squash_table[i] = v;
    }
    logit_inited = true;
}
static inline int logit_of(int p) { return logit_table[p & 4095]; }
static inline int squash_of(int l) {
    if (l < -2048) l = -2048;
    if (l > 2048) l = 2048;
    return squash_table[l + 2048];
}

struct BitModel {
    uint16_t p = 2048;
    inline int prob() const { return p; }
    inline void update(int bit) {
        int v = p;
        if (bit == 0) v += (4096 - v) >> 5;
        else v -= v >> 5;
        if (v < 1) v = 1;
        if (v > 4095) v = 4095;
        p = (uint16_t)v;
    }
};

static const int RANK_NODES = 256;
static const int BUCKETS = 8;
static const int BUCKETS2 = 4;
static const int BUCKETS3 = 4;

struct RankModel {
    BitModel o0[RANK_NODES];
    BitModel o1[BUCKETS][RANK_NODES];
    BitModel o2[BUCKETS][RANK_NODES];
    BitModel o3[8][RANK_NODES];
    BitModel o4[BUCKETS3][RANK_NODES];
    BitModel o5[BUCKETS3][RANK_NODES];
    BitModel o6[BUCKETS3][RANK_NODES];
    BitModel ga[12][RANK_NODES];
    BitModel gb[9][RANK_NODES];
    BitModel gc[18][RANK_NODES];
    BitModel gd[15][RANK_NODES];
    BitModel ge[24][RANK_NODES];
    BitModel gf[45][RANK_NODES];
    BitModel gg[36][RANK_NODES];
    BitModel gh[18][RANK_NODES];
    BitModel gi[16][RANK_NODES];
    BitModel gw2[6][RANK_NODES];
    BitModel gw4[8][RANK_NODES];
    BitModel gw5[16][RANK_NODES];
    BitModel o7[4][RANK_NODES];
    BitModel gw6[32][RANK_NODES];
    BitModel gw7[16][RANK_NODES];
    BitModel gw8[32][RANK_NODES];
    BitModel gw9[64][RANK_NODES];
    int16_t wt[RANK_NODES][24];
};

static inline int rank_bucket(int prevRank) {
    if (prevRank <= 0) return 0;
    if (prevRank == 1) return 1;
    if (prevRank == 2) return 2;
    if (prevRank <= 4) return 3;
    if (prevRank <= 8) return 4;
    if (prevRank <= 16) return 5;
    if (prevRank <= 64) return 6;
    return 7;
}
static inline int rank_bucket2(int prev3Rank) {
    if (prev3Rank <= 1) return 0;
    if (prev3Rank <= 3) return 1;
    if (prev3Rank <= 10) return 2;
    return 3;
}
static inline int rank_bucket3(int prev) {
    if (prev <= 1) return 0;
    if (prev <= 3) return 1;
    if (prev <= 7) return 2;
    if (prev <= 15) return 3;
    if (prev <= 31) return 4;
    if (prev <= 63) return 5;
    if (prev <= 127) return 6;
    return 7;
}

// Context bucketers copied from the v11 grammar-supernova and wordclasses winners.
static inline int g_lit_bucket(uint8_t s) {
    if (s <= 1) return 0;
    if (s <= 8) return 1;
    return 2;
}
static inline int g_lit_ctx2(uint8_t prev2) {
    if (prev2 <= 1) return 0;
    if (prev2 <= 4) return 1;
    if (prev2 <= 16) return 2;
    return 3;
}
static inline int g_lit_ctx_a(uint8_t prev, uint8_t prev2) { return g_lit_bucket(prev) * 4 + g_lit_ctx2(prev2); }
static const int G_A = 12;
static inline int g_lit_ctx_b(uint8_t prev, uint8_t prev2) {
    int b1 = (prev <= 2) ? 0 : (prev <= 16) ? 1 : 2;
    int b2 = (prev2 <= 2) ? 0 : (prev2 <= 16) ? 1 : 2;
    return b1 * 3 + b2;
}
static const int G_B = 9;
static inline int g_lit_ctx_c(uint8_t prev, uint8_t prev2) {
    int b1 = (prev <= 1) ? 0 : (prev <= 2) ? 1 : (prev <= 4) ? 2 : (prev <= 8) ? 3 : (prev <= 16) ? 4 : 5;
    int b2 = (prev2 <= 1) ? 0 : (prev2 <= 4) ? 1 : 2;
    return b1 * 3 + b2;
}
static const int G_C = 18;
static inline int g_lit_ctx_d(uint8_t prev, uint8_t prevChar) {
    int b1 = (prev <= 1) ? 0 : (prev <= 3) ? 1 : (prev <= 8) ? 2 : (prev <= 24) ? 3 : 4;
    int b2 = (prevChar <= 32) ? 0 : (prevChar <= 127) ? 1 : 2;
    return b1 * 3 + b2;
}
static const int G_D = 15;
static inline int g_lit_ctx_e(uint8_t prev, uint8_t prev2) {
    int b1 = (prev == 0) ? 0 : (prev <= 2) ? 1 : (prev <= 6) ? 2 : (prev <= 16) ? 3 : (prev <= 40) ? 4 : 5;
    int b2 = (prev2 == 0) ? 0 : (prev2 <= 3) ? 1 : (prev2 <= 12) ? 2 : 3;
    return b1 * 4 + b2;
}
static const int G_E = 24;
static inline int g_lit_ctx_f(uint8_t prev, uint8_t prev2, uint8_t prevChar) {
    int b1 = (prev <= 1) ? 0 : (prev <= 4) ? 1 : (prev <= 12) ? 2 : (prev <= 32) ? 3 : 4;
    int b2 = (prev2 <= 1) ? 0 : (prev2 <= 8) ? 1 : 2;
    int b3 = (prevChar <= 64) ? 0 : (prevChar <= 200) ? 1 : 2;
    return b1 * 9 + b2 * 3 + b3;
}
static const int G_F = 45;
static inline int g_lit_ctx_g(uint8_t prev, uint8_t prev2, uint8_t prevChar) {
    int b1 = (prev <= 3) ? 0 : (prev <= 12) ? 1 : (prev <= 40) ? 2 : 3;
    int b2 = (prev2 <= 4) ? 0 : (prev2 <= 20) ? 1 : 2;
    int b3 = (prevChar <= 32) ? 0 : (prevChar <= 127) ? 1 : 2;
    return b1 * 9 + b2 * 3 + b3;
}
static const int G_G = 36;
static inline int g_lit_ctx_h(uint8_t prev, uint8_t prev2) {
    int b1 = (prev <= 1) ? 0 : (prev <= 3) ? 1 : (prev <= 6) ? 2 : (prev <= 12) ? 3 : (prev <= 24) ? 4 : 5;
    int b2 = (prev2 <= 2) ? 0 : (prev2 <= 10) ? 1 : 2;
    return b1 * 3 + b2;
}
static const int G_H = 18;
static inline int g_lit_ctx_i(uint8_t prev, uint8_t prevChar) {
    int b1 = (prev <= 2) ? 0 : (prev <= 8) ? 1 : (prev <= 24) ? 2 : 3;
    int b2 = (prevChar <= 47) ? 0 : (prevChar <= 90) ? 1 : (prevChar <= 127) ? 2 : 3;
    return b1 * 4 + b2;
}
static const int G_I = 16;
static inline int g_lit_ctx_w2(uint8_t prev) {
    if (prev == 1) return 0;
    if (prev <= 3) return 1;
    if (prev <= 8) return 2;
    if (prev <= 20) return 3;
    if (prev <= 60) return 4;
    return 5;
}
static const int G_W2 = 6;
static inline int g_lit_ctx_w4(uint32_t runSum, uint8_t prev) {
    int s = (runSum == 0) ? 0 : (runSum <= 8) ? 1 : (runSum <= 32) ? 2 : 3;
    int p = (prev <= 1) ? 0 : 1;
    return s * 2 + p;
}
static const int G_W4 = 8;
static inline int g_lit_ctx_w5(uint8_t prev, uint8_t prev2, uint8_t prev3) {
    int a = (prev == 1) ? 0 : (prev <= 4) ? 1 : (prev <= 16) ? 2 : 3;
    int b = (prev2 == 1) ? 0 : 1;
    int c = (prev3 == 1) ? 0 : 1;
    return a * 4 + b * 2 + c;
}
static const int G_W5 = 16;
static inline int g_lit_ctx_w6(uint8_t prev, uint8_t prev2, int prevWasRun, int prev2WasRun) {
    int a = (prev <= 1) ? 0 : (prev <= 4 ? 1 : (prev <= 16 ? 2 : 3));
    int b = (prev2 <= 1) ? 0 : (prev2 <= 8 ? 1 : (prev2 <= 32 ? 2 : 3));
    int c = (prev2WasRun ? 1 : 0);
    (void)prevWasRun;
    return (a * 4 + b) * 2 + c;
}
static const int G_W6 = 32;
static inline int g_word_class_from_hist(uint8_t p1, uint8_t p2, uint8_t p3, uint8_t p4) {
    auto b = [](uint8_t x) -> int {
        if (x == 1) return 0;
        if (x <= 2) return 1;
        if (x <= 4) return 2;
        if (x <= 8) return 3;
        if (x <= 16) return 4;
        if (x <= 32) return 5;
        if (x <= 64) return 6;
        if (x <= 128) return 7;
        return 8;
    };
    (void)p4;
    int c = b(p1) * 3 + b(p2) * 2 + b(p3);
    return c & 15;
}
static inline int g_lit_ctx_w7(uint8_t prev, uint8_t prev2, uint8_t prev3, uint8_t prev4) {
    return g_word_class_from_hist(prev, prev2, prev3, prev4);
}
static const int G_W7 = 16;
static inline int g_lit_ctx_g8(int prevWasRun, int runStreak, uint8_t prevLit) {
    int s = (runStreak == 0) ? 0 : (runStreak == 1 ? 1 : (runStreak <= 3 ? 2 : 3));
    int l = (prevLit <= 4) ? 0 : 1;
    return ((prevWasRun * 4 + s) * 2 + l) & 31;
}
static const int G_W8 = 32;
static inline int g_lit_ctx_g9(int prevWasRun, uint8_t prevLit, uint8_t prevLit2, int runStreak) {
    int l1 = (prevLit <= 2) ? 0 : (prevLit <= 6 ? 1 : (prevLit <= 16 ? 2 : 3));
    int l2 = (prevLit2 <= 2) ? 0 : (prevLit2 <= 6 ? 1 : (prevLit2 <= 16 ? 2 : 3));
    int s = (runStreak == 0) ? 0 : 1;
    return (((prevWasRun * 2 + s) * 4 + l1) * 4 + l2) & 63;
}
static const int G_W9 = 64;

static const int MIX_SRC = 24;
static inline int mix_weighted(const int16_t *w, const int *l) {
    long long s = 0;
    for (int i = 0; i < MIX_SRC; ++i) s += (long long)w[i] * l[i];
    int v = (int)(s >> 12);
    if (v < -2048) v = -2048;
    if (v > 2048) v = 2048;
    return v;
}
static inline void adapt_weights(int16_t *w, const int *l, int bit) {
    int best = 0, bestq = -1;
    for (int i = 0; i < MIX_SRC; ++i) {
        int pi = squash_of(l[i]);
        int q = (bit == 0) ? pi : (4096 - pi);
        if (q > bestq) { bestq = q; best = i; }
    }
    for (int i = 0; i < MIX_SRC; ++i) {
        int v = w[i];
        if (i == best) v += (4096 - v) >> 6;
        else v -= v >> 7;
        if (v < 12) v = 12;
        w[i] = (int16_t)v;
    }
    int s = 0;
    for (int i = 0; i < MIX_SRC; ++i) s += w[i];
    if (s != 4096) {
        int diff = 4096 - s;
        int v = w[0] + diff;
        if (v >= 12 && v <= 4096) {
            w[0] = (int16_t)v;
        } else {
            long long t = s;
            for (int i = 0; i < MIX_SRC; ++i) {
                w[i] = (int16_t)((long long)w[i] * 4096 / t);
                if (w[i] < 12) w[i] = 12;
            }
            int rem = 4096;
            for (int i = 0; i < MIX_SRC; ++i) rem -= w[i];
            w[0] = (int16_t)(w[0] + rem);
        }
    }
}
static inline void update_all(RankModel &rm, int node, int b1, int b2, int b3, int b4, int b5, int b6,
                              int ga, int gb, int gc, int gd, int ge, int gf,
                              int gg, int gh, int gi, int gw2, int gw4, int gw5,
                              int b7, int gw6, int gw7, int gw8, int gw9, int bit) {
    rm.o0[node].update(bit);
    rm.o1[b1][node].update(bit);
    rm.o2[b2][node].update(bit);
    rm.o3[b3][node].update(bit);
    rm.o4[b4][node].update(bit);
    rm.o5[b5][node].update(bit);
    rm.o6[b6][node].update(bit);
    rm.ga[ga][node].update(bit);
    rm.gb[gb][node].update(bit);
    rm.gc[gc][node].update(bit);
    rm.gd[gd][node].update(bit);
    rm.ge[ge][node].update(bit);
    rm.gf[gf][node].update(bit);
    rm.gg[gg][node].update(bit);
    rm.gh[gh][node].update(bit);
    rm.gi[gi][node].update(bit);
    rm.gw2[gw2][node].update(bit);
    rm.gw4[gw4][node].update(bit);
    rm.gw5[gw5][node].update(bit);
    rm.o7[b7][node].update(bit);
    rm.gw6[gw6][node].update(bit);
    rm.gw7[gw7][node].update(bit);
    rm.gw8[gw8][node].update(bit);
    rm.gw9[gw9][node].update(bit);
}
static inline void all_logits(const RankModel &rm, int node, int b1, int b2, int b3, int b4, int b5, int b6,
                              int ga, int gb, int gc, int gd, int ge, int gf,
                              int gg, int gh, int gi, int gw2, int gw4, int gw5,
                              int b7, int gw6, int gw7, int gw8, int gw9, int *l) {
    l[0] = logit_of(rm.o0[node].prob());
    l[1] = logit_of(rm.o1[b1][node].prob());
    l[2] = logit_of(rm.o2[b2][node].prob());
    l[3] = logit_of(rm.o3[b3][node].prob());
    l[4] = logit_of(rm.o4[b4][node].prob());
    l[5] = logit_of(rm.o5[b5][node].prob());
    l[6] = logit_of(rm.o6[b6][node].prob());
    l[7] = logit_of(rm.ga[ga][node].prob());
    l[8] = logit_of(rm.gb[gb][node].prob());
    l[9] = logit_of(rm.gc[gc][node].prob());
    l[10] = logit_of(rm.gd[gd][node].prob());
    l[11] = logit_of(rm.ge[ge][node].prob());
    l[12] = logit_of(rm.gf[gf][node].prob());
    l[13] = logit_of(rm.gg[gg][node].prob());
    l[14] = logit_of(rm.gh[gh][node].prob());
    l[15] = logit_of(rm.gi[gi][node].prob());
    l[16] = logit_of(rm.gw2[gw2][node].prob());
    l[17] = logit_of(rm.gw4[gw4][node].prob());
    l[18] = logit_of(rm.gw5[gw5][node].prob());
    l[19] = logit_of(rm.o7[b7][node].prob());
    l[20] = logit_of(rm.gw6[gw6][node].prob());
    l[21] = logit_of(rm.gw7[gw7][node].prob());
    l[22] = logit_of(rm.gw8[gw8][node].prob());
    l[23] = logit_of(rm.gw9[gw9][node].prob());
}
static inline void mix_and_enc(RankModel &rm, RangeEncoder &rc, int node, int b1, int b2, int b3, int b4, int b5, int b6,
                               int ga, int gb, int gc, int gd, int ge, int gf,
                               int gg, int gh, int gi, int gw2, int gw4, int gw5,
                               int b7, int gw6, int gw7, int gw8, int gw9, int bit) {
    int l[MIX_SRC];
    all_logits(rm, node, b1, b2, b3, b4, b5, b6, ga, gb, gc, gd, ge, gf, gg, gh, gi, gw2, gw4, gw5, b7, gw6, gw7, gw8, gw9, l);
    int p = squash_of(mix_weighted(rm.wt[node], l));
    rc.encode_bit(p, bit);
    adapt_weights(rm.wt[node], l, bit);
    update_all(rm, node, b1, b2, b3, b4, b5, b6, ga, gb, gc, gd, ge, gf, gg, gh, gi, gw2, gw4, gw5, b7, gw6, gw7, gw8, gw9, bit);
}
static inline int mix_and_dec(RankModel &rm, RangeDecoder &rc, int node, int b1, int b2, int b3, int b4, int b5, int b6,
                              int ga, int gb, int gc, int gd, int ge, int gf,
                              int gg, int gh, int gi, int gw2, int gw4, int gw5,
                              int b7, int gw6, int gw7, int gw8, int gw9) {
    int l[MIX_SRC];
    all_logits(rm, node, b1, b2, b3, b4, b5, b6, ga, gb, gc, gd, ge, gf, gg, gh, gi, gw2, gw4, gw5, b7, gw6, gw7, gw8, gw9, l);
    int p = squash_of(mix_weighted(rm.wt[node], l));
    int bit = rc.decode_bit(p);
    adapt_weights(rm.wt[node], l, bit);
    update_all(rm, node, b1, b2, b3, b4, b5, b6, ga, gb, gc, gd, ge, gf, gg, gh, gi, gw2, gw4, gw5, b7, gw6, gw7, gw8, gw9, bit);
    return bit;
}

struct RankCtx { int b7, ga, gb, gc, gd, ge, gf, gg, gh, gi, gw2, gw4, gw5, gw6, gw7, gw8, gw9; };
struct LitState {
    uint8_t prevLit = 0, prevLit2 = 0, prevLit3 = 0, prevLit4 = 0, prevChar = 0;
    uint32_t runSum = 0;
};
static inline RankCtx make_ctx(const LitState &s, int prevWasRun, int prev2WasRun, int prev7Rank, int runStreak) {
    RankCtx x;
    x.b7 = rank_bucket2(prev7Rank);
    x.ga = g_lit_ctx_a(s.prevLit, s.prevLit2);
    x.gb = g_lit_ctx_b(s.prevLit, s.prevLit2);
    x.gc = g_lit_ctx_c(s.prevLit, s.prevLit2);
    x.gd = g_lit_ctx_d(s.prevLit, s.prevChar);
    x.ge = g_lit_ctx_e(s.prevLit, s.prevLit2);
    x.gf = g_lit_ctx_f(s.prevLit, s.prevLit2, s.prevChar);
    x.gg = g_lit_ctx_g(s.prevLit, s.prevLit2, s.prevChar);
    x.gh = g_lit_ctx_h(s.prevLit, s.prevLit2);
    x.gi = g_lit_ctx_i(s.prevLit, s.prevChar);
    x.gw2 = g_lit_ctx_w2(s.prevLit);
    x.gw4 = g_lit_ctx_w4(s.runSum, s.prevLit);
    x.gw5 = g_lit_ctx_w5(s.prevLit, s.prevLit2, s.prevLit3);
    x.gw6 = g_lit_ctx_w6(s.prevLit, s.prevLit2, prevWasRun, prev2WasRun);
    x.gw7 = g_lit_ctx_w7(s.prevLit, s.prevLit2, s.prevLit3, s.prevLit4);
    x.gw8 = g_lit_ctx_g8(prevWasRun, runStreak, s.prevLit);
    x.gw9 = g_lit_ctx_g9(prevWasRun, s.prevLit, s.prevLit2, runStreak);
    return x;
}
static inline void update_lit_state(LitState &s, uint8_t pos, uint8_t ch) {
    s.prevLit4 = s.prevLit3;
    s.prevLit3 = s.prevLit2;
    s.prevLit2 = s.prevLit;
    s.prevLit = pos;
    s.prevChar = ch;
    if (pos > 20) s.runSum = (s.runSum > 100) ? 100 : s.runSum + (uint32_t)pos;
}
static inline void rank_encode(RankModel &rm, RangeEncoder &rc, uint8_t sym,
                               int prevRank, int prev2Rank, int prev3Rank, int prev4Rank, int prev5Rank, int prev6Rank,
                               const RankCtx &x) {
    int b1 = rank_bucket(prevRank);
    int b2 = rank_bucket(prev2Rank);
    int b3 = rank_bucket3(prev3Rank);
    int b4 = rank_bucket2(prev4Rank);
    int b5 = rank_bucket2(prev5Rank);
    int b6 = rank_bucket2(prev6Rank);
    int node = 1;
    for (int b = 7; b >= 0; --b) {
        int bit = (sym >> b) & 1;
        mix_and_enc(rm, rc, node, b1, b2, b3, b4, b5, b6,
                    x.ga, x.gb, x.gc, x.gd, x.ge, x.gf, x.gg, x.gh, x.gi, x.gw2, x.gw4, x.gw5,
                    x.b7, x.gw6, x.gw7, x.gw8, x.gw9, bit);
        node = (node << 1) | bit;
    }
}
static inline uint8_t rank_decode(RankModel &rm, RangeDecoder &rc,
                                  int prevRank, int prev2Rank, int prev3Rank, int prev4Rank, int prev5Rank, int prev6Rank,
                                  const RankCtx &x) {
    int b1 = rank_bucket(prevRank);
    int b2 = rank_bucket(prev2Rank);
    int b3 = rank_bucket3(prev3Rank);
    int b4 = rank_bucket2(prev4Rank);
    int b5 = rank_bucket2(prev5Rank);
    int b6 = rank_bucket2(prev6Rank);
    int node = 1;
    for (int b = 7; b >= 0; --b) {
        int bit = mix_and_dec(rm, rc, node, b1, b2, b3, b4, b5, b6,
                              x.ga, x.gb, x.gc, x.gd, x.ge, x.gf, x.gg, x.gh, x.gi, x.gw2, x.gw4, x.gw5,
                              x.b7, x.gw6, x.gw7, x.gw8, x.gw9);
        node = (node << 1) | bit;
    }
    return (uint8_t)(node & 255);
}

static inline int run_ctx_of(int prevWasRun, int prevRank, uint8_t prevLit) {
    int b = (prevRank <= 0) ? 0 : (prevRank <= 2 ? 1 : (prevRank <= 8 ? 2 : 3));
    int l = (prevLit <= 1) ? 0 : ((prevLit <= 4) ? 1 : 2);
    return (prevWasRun * 4 + b) * 3 + l;
}
static const int RUN_CTX = 24;
static const int RUN_CTX2_COUNT = 8;
static inline int run_ctx2(int wasRun2, int wasRun1, uint8_t prevLit) {
    (void)prevLit;
    return ((wasRun2 * 2 + wasRun1) * 2) & (RUN_CTX2_COUNT - 1);
}
static const int RUN_FLAG_CTX_EXTRA = 32;
static inline int run_flag_extra_ctx(int prevWasRun, int prevWasRun2, int runStreak, uint8_t prevLit) {
    int streakB = (runStreak == 0) ? 0 : (runStreak == 1 ? 1 : (runStreak <= 3 ? 2 : 3));
    int litB = (prevLit <= 8) ? 0 : 1;
    int idx = ((prevWasRun * 2 + prevWasRun2) * 4 + streakB) * 2 + litB;
    return idx & (RUN_FLAG_CTX_EXTRA - 1);
}

struct RunBinModel {
    uint16_t c0 = 1, c1 = 1;
    inline int prob() const {
        int p = (int)((uint32_t)c0 * 4096u / (uint32_t)(c0 + c1));
        if (p < 1) p = 1;
        if (p > 4095) p = 4095;
        return p;
    }
    inline void update(int bit) {
        if (bit) ++c1; else ++c0;
        if (c0 + c1 >= 8192) {
            c0 = (uint16_t)((c0 + 1) >> 1);
            c1 = (uint16_t)((c1 + 1) >> 1);
            if (c0 < 1) c0 = 1;
            if (c1 < 1) c1 = 1;
        }
    }
};

struct WRunModel {
    uint16_t expTree[64];
    uint16_t mantProb[32];
    WRunModel() {
        for (int i = 0; i < 64; ++i) expTree[i] = 2048;
        for (int i = 0; i < 32; ++i) mantProb[i] = 2048;
    }
    static const int ADAPT = 5;
    inline void update_exp(int node, int bit) {
        int p = expTree[node];
        if (bit == 0) p += (4096 - p) >> ADAPT;
        else p -= p >> ADAPT;
        if (p < 1) p = 1;
        if (p > 4095) p = 4095;
        expTree[node] = (uint16_t)p;
    }
    inline void update_mant(int i, int bit) {
        int p = mantProb[i];
        if (bit == 0) p += (4096 - p) >> ADAPT;
        else p -= p >> ADAPT;
        if (p < 1) p = 1;
        if (p > 4095) p = 4095;
        mantProb[i] = (uint16_t)p;
    }
};
struct WRunModels { WRunModel m[4]; };
static inline void w_encode_run(uint32_t run, WRunModels &rm, RangeEncoder &rc, int rctx) {
    WRunModel &M = rm.m[rctx];
    int e = 31 - __builtin_clz(run);
    int node = 1;
    for (int b = 4; b >= 0; --b) {
        int bit = (e >> b) & 1;
        rc.encode_bit(M.expTree[node], bit);
        M.update_exp(node, bit);
        node = (node << 1) | bit;
    }
    for (int i = e - 1; i >= 0; --i) {
        int bit = (run >> i) & 1;
        rc.encode_bit(M.mantProb[e - 1 - i], bit);
        M.update_mant(e - 1 - i, bit);
    }
}
static inline uint32_t w_decode_run(WRunModels &rm, RangeDecoder &rc, int rctx, bool &ok) {
    ok = true;
    WRunModel &M = rm.m[rctx];
    int node = 1;
    int e = 0;
    for (int b = 4; b >= 0; --b) {
        int bit = rc.decode_bit(M.expTree[node]);
        M.update_exp(node, bit);
        node = (node << 1) | bit;
        e = (e << 1) | bit;
    }
    if (e > 30) { ok = false; return 0; }
    uint32_t run = 1u << e;
    for (int i = e - 1; i >= 0; --i) {
        int bit = rc.decode_bit(M.mantProb[e - 1 - i]);
        M.update_mant(e - 1 - i, bit);
        run |= ((uint32_t)bit << i);
    }
    return run;
}

static const int RUN_E_MAX = 31;
struct RunLenModel {
    BitModel expBits[4][RUN_E_MAX];
    BitModel mantBits[RUN_E_MAX];
    int lastEBucket = 0;
    inline int eBucketOf(int e) {
        if (e <= 1) return 0;
        if (e <= 3) return 1;
        if (e <= 8) return 2;
        return 3;
    }
    inline void encode(RangeEncoder &rc, uint32_t run) {
        int e = 0;
        while (e < RUN_E_MAX && (run >> (e + 1)) != 0) ++e;
        int eb = lastEBucket;
        for (int k = 0; k < RUN_E_MAX; ++k) {
            int bit = (k < e) ? 1 : 0;
            int p = expBits[eb][k].prob();
            rc.encode_bit(p, bit);
            expBits[eb][k].update(bit);
            if (!bit) break;
        }
        uint32_t rem = run - (1u << e);
        for (int k = e - 1; k >= 0; --k) {
            int bit = (rem >> k) & 1;
            int p = mantBits[k].prob();
            rc.encode_bit(p, bit);
            mantBits[k].update(bit);
        }
        lastEBucket = eBucketOf(e);
    }
    inline uint32_t decode(RangeDecoder &rc) {
        int eb = lastEBucket;
        int e = 0;
        for (int k = 0; k < RUN_E_MAX; ++k) {
            int p = expBits[eb][k].prob();
            int bit = rc.decode_bit(p);
            expBits[eb][k].update(bit);
            if (bit) ++e; else break;
        }
        if (e > 30) return 0;
        uint32_t rem = 0;
        for (int k = e - 1; k >= 0; --k) {
            int p = mantBits[k].prob();
            int bit = rc.decode_bit(p);
            mantBits[k].update(bit);
            rem = (rem << 1) | (uint32_t)bit;
        }
        lastEBucket = eBucketOf(e);
        return (1u << e) + rem;
    }
};

static inline void reset_rm(RankModel &rm) {
    memset(&rm, 0, sizeof(rm));
    for (int i = 0; i < RANK_NODES; ++i) rm.o0[i] = BitModel();
    for (int b = 0; b < BUCKETS; ++b) for (int i = 0; i < RANK_NODES; ++i) {
        rm.o1[b][i] = BitModel(); rm.o2[b][i] = BitModel();
    }
    for (int b = 0; b < 8; ++b) for (int i = 0; i < RANK_NODES; ++i) {
        rm.o3[b][i] = BitModel();
    }
    for (int b = 0; b < BUCKETS3; ++b) for (int i = 0; i < RANK_NODES; ++i) {
        rm.o4[b][i] = BitModel();
        rm.o5[b][i] = BitModel();
        rm.o6[b][i] = BitModel();
    }
    for (int b = 0; b < G_A; ++b) for (int i = 0; i < RANK_NODES; ++i) rm.ga[b][i] = BitModel();
    for (int b = 0; b < G_B; ++b) for (int i = 0; i < RANK_NODES; ++i) rm.gb[b][i] = BitModel();
    for (int b = 0; b < G_C; ++b) for (int i = 0; i < RANK_NODES; ++i) rm.gc[b][i] = BitModel();
    for (int b = 0; b < G_D; ++b) for (int i = 0; i < RANK_NODES; ++i) rm.gd[b][i] = BitModel();
    for (int b = 0; b < G_E; ++b) for (int i = 0; i < RANK_NODES; ++i) rm.ge[b][i] = BitModel();
    for (int b = 0; b < G_F; ++b) for (int i = 0; i < RANK_NODES; ++i) rm.gf[b][i] = BitModel();
    for (int b = 0; b < G_G; ++b) for (int i = 0; i < RANK_NODES; ++i) rm.gg[b][i] = BitModel();
    for (int b = 0; b < G_H; ++b) for (int i = 0; i < RANK_NODES; ++i) rm.gh[b][i] = BitModel();
    for (int b = 0; b < G_I; ++b) for (int i = 0; i < RANK_NODES; ++i) rm.gi[b][i] = BitModel();
    for (int b = 0; b < G_W2; ++b) for (int i = 0; i < RANK_NODES; ++i) rm.gw2[b][i] = BitModel();
    for (int b = 0; b < G_W4; ++b) for (int i = 0; i < RANK_NODES; ++i) rm.gw4[b][i] = BitModel();
    for (int b = 0; b < G_W5; ++b) for (int i = 0; i < RANK_NODES; ++i) rm.gw5[b][i] = BitModel();
    for (int b = 0; b < 4; ++b) for (int i = 0; i < RANK_NODES; ++i) rm.o7[b][i] = BitModel();
    for (int b = 0; b < G_W6; ++b) for (int i = 0; i < RANK_NODES; ++i) rm.gw6[b][i] = BitModel();
    for (int b = 0; b < G_W7; ++b) for (int i = 0; i < RANK_NODES; ++i) rm.gw7[b][i] = BitModel();
    for (int b = 0; b < G_W8; ++b) for (int i = 0; i < RANK_NODES; ++i) rm.gw8[b][i] = BitModel();
    for (int b = 0; b < G_W9; ++b) for (int i = 0; i < RANK_NODES; ++i) rm.gw9[b][i] = BitModel();
    for (int i = 0; i < RANK_NODES; ++i) {
        rm.wt[i][0] = 368;
        rm.wt[i][1] = 488;
        rm.wt[i][2] = 365;
        rm.wt[i][3] = 243;
        rm.wt[i][4] = 243;
        rm.wt[i][5] = 122;
        rm.wt[i][6] = 122;
        for (int j = 7; j < 24; ++j) rm.wt[i][j] = 122;
        int sum = 368 + 488 + 365 + 243 + 243 + 122 + 122 + 17 * 122;
        rm.wt[i][0] += 4096 - sum;
    }
}

static void encode(const vector<uint8_t> &in, vector<uint8_t> &out) {
    init_logit();
    vector<uint8_t> t, w, pre;
    wiki_title_echo::encode(in, t);
    wiki_link_echo::encode(t, w);
    fx2_wrt_encode(w, pre);
    const size_t n = pre.size();
    out.insert(out.end(), {'B', 'W', 'T', 'A'});
    put_u64(out, (uint64_t)n);
    if (n == 0) { put_i32(out, 0); return; }
    if (n > 0x7FFFFFFFULL) exit(1);
    vector<uint8_t> U(n);
    vector<int32_t> A(n + 1, 0);
    int32_t freq[256] = {0};
    int32_t primary = libsais_bwt(pre.data(), U.data(), A.data(), (int32_t)n, 0, freq);
    if (primary < 0) { cerr << "libsais_bwt failed\n"; exit(1); }
    put_i32(out, primary);

    uint8_t mtf[256];
    for (int i = 0; i < 256; ++i) mtf[i] = (uint8_t)i;

    static RankModel rm;
    reset_rm(rm);

    BitModel runFlag[RUN_CTX];
    BitModel runFlag2[RUN_CTX2_COUNT * 2];
    BitModel runFlagX[RUN_FLAG_CTX_EXTRA];
    RunLenModel rlModel;

    RangeEncoder rc;

    int prevRank = 0;
    int prev2Rank = 0;
    int prev3Rank = 0;
    int prev4Rank = 0;
    int prev5Rank = 0;
    int prev6Rank = 0;
    int prev7Rank = 0;
    int prevWasRun = 0;
    int prev2WasRun = 0;
    int runStreak = 0;
    LitState ls;

    size_t i = 0;
    const size_t N = U.size();
    while (i < N) {
        uint8_t ch = U[i];
        int pos = 0;
        while (mtf[pos] != ch) ++pos;
        if (pos > 0) {
            memmove(mtf + 1, mtf, (size_t)pos);
            mtf[0] = ch;
        }
        if (pos == 0) {
            size_t j = i;
            while (j < N) {
                uint8_t c2 = U[j];
                if (mtf[0] != c2) break;
                ++j;
            }
            uint32_t run = (uint32_t)(j - i);
            {
                int c1 = run_ctx_of(prevWasRun, prevRank, ls.prevLit);
                int c2 = run_ctx2(prev2WasRun, prevWasRun, ls.prevLit);
                int c3 = run_flag_extra_ctx(prevWasRun, prev2WasRun, runStreak, ls.prevLit);
                BitModel &b1 = runFlag[c1];
                BitModel &b2 = runFlag2[c2 * 2 + 1];
                BitModel &b3 = runFlagX[c3];
                int p = (b1.prob() + b2.prob() + b3.prob() + b1.prob()) / 4;
                if (p < 1) p = 1;
                rc.encode_bit(p, 1);
                b1.update(1);
                b2.update(1);
                b3.update(1);
            }
            rlModel.encode(rc, run);
            prev2WasRun = prevWasRun;
            prevWasRun = 1;
            ++runStreak;
            ls.runSum = 0;
            prev7Rank = prev6Rank;
            prev6Rank = prev5Rank;
            prev5Rank = prev4Rank;
            prev4Rank = prev3Rank;
            prev3Rank = prev2Rank;
            prev2Rank = prevRank;
            prevRank = 0;
            i = j;
        } else {
            {
                int c1 = run_ctx_of(prevWasRun, prevRank, ls.prevLit);
                int c2 = run_ctx2(prev2WasRun, prevWasRun, ls.prevLit);
                int c3 = run_flag_extra_ctx(prevWasRun, prev2WasRun, runStreak, ls.prevLit);
                BitModel &b1 = runFlag[c1];
                BitModel &b2 = runFlag2[c2 * 2 + 1];
                BitModel &b3 = runFlagX[c3];
                int p = (b1.prob() + b2.prob() + b3.prob() + b1.prob()) / 4;
                if (p < 1) p = 1;
                rc.encode_bit(p, 0);
                b1.update(0);
                b2.update(0);
                b3.update(0);
            }
            RankCtx x = make_ctx(ls, prevWasRun, prev2WasRun, prev7Rank, runStreak);
            rank_encode(rm, rc, (uint8_t)pos, prevRank, prev2Rank, prev3Rank, prev4Rank, prev5Rank, prev6Rank, x);
            update_lit_state(ls, (uint8_t)pos, ch);
            prev7Rank = prev6Rank;
            prev6Rank = prev5Rank;
            prev5Rank = prev4Rank;
            prev4Rank = prev3Rank;
            prev3Rank = prev2Rank;
            prev2Rank = prevRank;
            prevRank = pos;
            prev2WasRun = prevWasRun;
            prevWasRun = 0;
            runStreak = 0;
            ++i;
        }
    }
    rc.flush();
    out.insert(out.end(), rc.out.begin(), rc.out.end());
}

static void decode(const vector<uint8_t> &in, vector<uint8_t> &out) {
    init_logit();
    if (in.size() < 16 || memcmp(in.data(), "BWTA", 4) != 0) { cerr << "bad magic\n"; exit(1); }
    size_t p = 4;
    uint64_t n = get_u64(in, p);
    int32_t primary = get_i32(in, p);
    if (n == 0) return;
    if (n > (uint64_t)1 << 30) exit(1);

    static RankModel rm;
    reset_rm(rm);

    BitModel runFlag[RUN_CTX];
    BitModel runFlag2[RUN_CTX2_COUNT * 2];
    BitModel runFlagX[RUN_FLAG_CTX_EXTRA];
    RunLenModel rlModel;
    RangeDecoder rc(in, 16);

    int prevRank = 0;
    int prev2Rank = 0;
    int prev3Rank = 0;
    int prev4Rank = 0;
    int prev5Rank = 0;
    int prev6Rank = 0;
    int prev7Rank = 0;
    int prevWasRun = 0;
    int prev2WasRun = 0;
    int runStreak = 0;
    LitState ls;

    uint8_t mtf[256];
    for (int i = 0; i < 256; ++i) mtf[i] = (uint8_t)i;

    vector<uint8_t> U;
    U.reserve((size_t)n);

    while (U.size() < n) {
        int c1 = run_ctx_of(prevWasRun, prevRank, ls.prevLit);
        int c2 = run_ctx2(prev2WasRun, prevWasRun, ls.prevLit);
        int c3 = run_flag_extra_ctx(prevWasRun, prev2WasRun, runStreak, ls.prevLit);
        BitModel &b1 = runFlag[c1];
        BitModel &b2 = runFlag2[c2 * 2 + 1];
        BitModel &b3 = runFlagX[c3];
        int p0 = (b1.prob() + b2.prob() + b3.prob() + b1.prob()) / 4;
        if (p0 < 1) p0 = 1;
        int isRun = rc.decode_bit(p0);
        b1.update(isRun);
        b2.update(isRun);
        b3.update(isRun);
        if (isRun) {
            uint32_t run = rlModel.decode(rc);
            if (run == 0 || U.size() + run > n) exit(1);
            uint8_t b = mtf[0];
            U.insert(U.end(), run, b);
            prev2WasRun = prevWasRun;
            prevWasRun = 1;
            ++runStreak;
            ls.runSum = 0;
            prev7Rank = prev6Rank;
            prev6Rank = prev5Rank;
            prev5Rank = prev4Rank;
            prev4Rank = prev3Rank;
            prev3Rank = prev2Rank;
            prev2Rank = prevRank;
            prevRank = 0;
        } else {
            RankCtx x = make_ctx(ls, prevWasRun, prev2WasRun, prev7Rank, runStreak);
            uint8_t s = rank_decode(rm, rc, prevRank, prev2Rank, prev3Rank, prev4Rank, prev5Rank, prev6Rank, x);
            if (s == 0) exit(1);
            uint8_t ch = mtf[s];
            memmove(mtf + 1, mtf, s);
            mtf[0] = ch;
            U.push_back(ch);
            update_lit_state(ls, s, ch);
            prev7Rank = prev6Rank;
            prev6Rank = prev5Rank;
            prev5Rank = prev4Rank;
            prev4Rank = prev3Rank;
            prev3Rank = prev2Rank;
            prev2Rank = prevRank;
            prevRank = s;
            prev2WasRun = prevWasRun;
            prevWasRun = 0;
            runStreak = 0;
        }
    }

    int32_t freq[256] = {0};
    for (uint8_t b : U) ++freq[b];
    vector<uint8_t> T((size_t)n);
    vector<int32_t> A((size_t)n + 1, 0);
    int32_t rr = libsais_unbwt(U.data(), T.data(), A.data(), (int32_t)n, freq, primary);
    if (rr != 0) { cerr << "libsais_unbwt failed\n"; exit(1); }
    vector<uint8_t> w, mid, res;
    fx2_wrt_decode(T, w);
    wiki_link_echo::decode(w, mid);
    wiki_title_echo::decode(mid, res);
    out = std::move(res);
}

int main(int argc, char **argv) {
    if (argc != 4) { cerr << "usage: bwt_core c|d in out\n"; return 2; }
    string mode = argv[1];
    vector<uint8_t> in = read_all(argv[2]), out;
    if (mode == "c") encode(in, out);
    else if (mode == "d") decode(in, out);
    else return 2;
    write_all(argv[3], out);
    return 0;
}
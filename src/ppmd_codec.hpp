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
namespace ppmd_codec {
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

static const uint32_t SCALE = 16;
static const uint32_t ESC_BASE = 1;
static const uint32_t RESCALE_LIMIT = 16384;
static const uint32_t ORDER3_MIN = 2;

struct Mask256 {
    uint64_t w[4];
    inline void clear() { w[0]=w[1]=w[2]=w[3]=0; }
    inline void set(int i) { w[i>>6] |= (1ULL << (i & 63)); }
    inline bool test(int i) const { return (w[i>>6] >> (i & 63)) & 1; }
    inline void reset(int i) { w[i>>6] &= ~(1ULL << (i & 63)); }
};

static inline int popcnt_256(const Mask256 &m) {
    return __builtin_popcountll(m.w[0]) + __builtin_popcountll(m.w[1])
         + __builtin_popcountll(m.w[2]) + __builtin_popcountll(m.w[3]);
}
static inline int popcnt_below(const Mask256 &m, int b) {
    int full = b >> 6;
    int cnt = 0;
    for (int i = 0; i < full; ++i) cnt += __builtin_popcountll(m.w[i]);
    int rem = b & 63;
    if (rem) cnt += __builtin_popcountll(m.w[full] & ((1ULL << rem) - 1));
    return cnt;
}
static inline int select_256(const Mask256 &m, int idx) {
    uint64_t w0 = m.w[0], w1 = m.w[1], w2 = m.w[2], w3 = m.w[3];
    int c0 = __builtin_popcountll(w0);
    if (idx < c0) {
        uint64_t t = w0;
        for (int i = 0; i < idx; ++i) t &= t - 1;
        return __builtin_ctzll(t);
    }
    idx -= c0;
    int c1 = __builtin_popcountll(w1);
    if (idx < c1) {
        uint64_t t = w1;
        for (int i = 0; i < idx; ++i) t &= t - 1;
        return 64 + __builtin_ctzll(t);
    }
    idx -= c1;
    int c2 = __builtin_popcountll(w2);
    if (idx < c2) {
        uint64_t t = w2;
        for (int i = 0; i < idx; ++i) t &= t - 1;
        return 128 + __builtin_ctzll(t);
    }
    idx -= c2;
    uint64_t t = w3;
    for (int i = 0; i < idx; ++i) t &= t - 1;
    return 192 + __builtin_ctzll(t);
}

struct Order1Model {
    uint16_t count[256][256];
    uint32_t total[256];
    uint32_t seen_total[256];
    uint32_t nseen[256];
    Mask256 seen[256];
    uint8_t symlist[256][256];
    uint32_t symlist_len[256];
    Order1Model() {
        memset(count, 0, sizeof(count));
        for (int c = 0; c < 256; ++c) {
            seen[c].clear();
            total[c] = ESC_BASE;
            seen_total[c] = 0;
            nseen[c] = 0;
            symlist_len[c] = 0;
        }
    }
    inline uint32_t freq_of(int c, int s) const {
        return (uint32_t)count[c][s] * SCALE + 1;
    }
    inline uint32_t esc_freq(int c) const {
        return ESC_BASE + nseen[c];
    }
    inline void add(int c, int s) {
        if (!seen[c].test(s)) {
            seen[c].set(s);
            symlist[c][symlist_len[c]++] = (uint8_t)s;
            ++nseen[c];
            uint32_t f = freq_of(c, s);
            seen_total[c] += f;
            total[c] += f + 1;
        } else {
            uint32_t old = freq_of(c, s);
            ++count[c][s];
            uint32_t nw = freq_of(c, s);
            seen_total[c] += nw - old;
            total[c] += nw - old;
        }
        if (total[c] >= RESCALE_LIMIT) rescale(c);
    }
    void rescale(int c) {
        uint32_t st = 0;
        for (uint32_t i = 0; i < symlist_len[c]; ++i) {
            int s = symlist[c][i];
            count[c][s] = (uint16_t)((count[c][s] + 1) >> 1);
            st += freq_of(c, s);
        }
        seen_total[c] = st;
        total[c] = st + esc_freq(c);
    }
};

struct Order2Ctx {
    uint16_t count[256];
    uint32_t seen_total;
    uint32_t nseen;
    Mask256 seen;
    uint32_t total;
    uint8_t symlist[256];
    uint32_t symlist_len;
    Order2Ctx() {
        memset(count, 0, sizeof(count));
        seen.clear();
        seen_total = 0; nseen = 0; total = ESC_BASE;
        symlist_len = 0;
    }
    inline uint32_t freq_of(int s) const { return (uint32_t)count[s] * SCALE + 1; }
    inline uint32_t esc_freq() const { return ESC_BASE + nseen; }
    inline void add(int s) {
        if (!seen.test(s)) {
            seen.set(s);
            symlist[symlist_len++] = (uint8_t)s;
            ++nseen;
            uint32_t f = freq_of(s);
            seen_total += f; total += f + 1;
        } else {
            uint32_t old = freq_of(s);
            ++count[s];
            uint32_t nw = freq_of(s);
            seen_total += nw - old; total += nw - old;
        }
        if (total >= RESCALE_LIMIT) rescale();
    }
    void rescale() {
        uint32_t st = 0;
        for (uint32_t i = 0; i < symlist_len; ++i) {
            int s = symlist[i];
            count[s] = (uint16_t)((count[s] + 1) >> 1);
            st += freq_of(s);
        }
        seen_total = st;
        total = st + esc_freq();
    }
};

static const uint32_t HASHBITS = 16;
static const uint32_t HASHSIZE = 1u << HASHBITS;
static const uint32_t HASHMASK = HASHSIZE - 1;

struct Order2Table {
    vector<uint16_t> key;
    vector<Order2Ctx> ctx;
    Order2Table() : key(HASHSIZE, 0xFFFF), ctx(HASHSIZE) {}
    inline Order2Ctx* find_or_create(uint32_t k) {
        uint32_t h = ((k * 2654435761u) >> (32 - HASHBITS)) & HASHMASK;
        for (uint32_t i = 0; i < 8; ++i) {
            uint32_t idx = (h + i) & HASHMASK;
            uint16_t kk = key[idx];
            if (kk == 0xFFFF) {
                key[idx] = (uint16_t)k;
                Order2Ctx &c = ctx[idx];
                memset(c.count, 0, sizeof(c.count));
                c.seen.clear();
                c.seen_total = 0; c.nseen = 0; c.total = ESC_BASE;
                c.symlist_len = 0;
                return &c;
            }
            if (kk == k) return &ctx[idx];
        }
        uint32_t idx = h & HASHMASK;
        key[idx] = (uint16_t)k;
        Order2Ctx &c = ctx[idx];
        memset(c.count, 0, sizeof(c.count));
        c.seen.clear();
        c.seen_total = 0; c.nseen = 0; c.total = ESC_BASE;
        c.symlist_len = 0;
        return &c;
    }
    inline Order2Ctx* find(uint32_t k) {
        uint32_t h = ((k * 2654435761u) >> (32 - HASHBITS)) & HASHMASK;
        for (uint32_t i = 0; i < 8; ++i) {
            uint32_t idx = (h + i) & HASHMASK;
            uint16_t kk = key[idx];
            if (kk == 0xFFFF) return nullptr;
            if (kk == k) return &ctx[idx];
        }
        return nullptr;
    }
    inline Order2Ctx* find_or_create(uint32_t k, bool &isnew) {
        uint32_t h = ((k * 2654435761u) >> (32 - HASHBITS)) & HASHMASK;
        for (uint32_t i = 0; i < 8; ++i) {
            uint32_t idx = (h + i) & HASHMASK;
            uint16_t kk = key[idx];
            if (kk == 0xFFFF) {
                key[idx] = (uint16_t)k;
                Order2Ctx &c = ctx[idx];
                memset(c.count, 0, sizeof(c.count));
                c.seen.clear();
                c.seen_total = 0; c.nseen = 0; c.total = ESC_BASE;
                c.symlist_len = 0;
                isnew = true;
                return &c;
            }
            if (kk == k) { isnew = false; return &ctx[idx]; }
        }
        uint32_t idx = h & HASHMASK;
        key[idx] = (uint16_t)k;
        Order2Ctx &c = ctx[idx];
        memset(c.count, 0, sizeof(c.count));
        c.seen.clear();
        c.seen_total = 0; c.nseen = 0; c.total = ESC_BASE;
        c.symlist_len = 0;
        isnew = true;
        return &c;
    }
};

// Order-3 table (lazy: only used if hit twice)
struct Order3Ctx {
    uint16_t count[256];
    uint32_t seen_total;
    uint32_t nseen;
    Mask256 seen;
    uint32_t total;
    uint8_t symlist[256];
    uint32_t symlist_len;
    Order3Ctx() {
        memset(count, 0, sizeof(count));
        seen.clear();
        seen_total = 0; nseen = 0; total = ESC_BASE;
        symlist_len = 0;
    }
    inline uint32_t freq_of(int s) const { return (uint32_t)count[s] * SCALE + 1; }
    inline uint32_t esc_freq() const { return ESC_BASE + nseen; }
    inline void add(int s) {
        if (!seen.test(s)) {
            seen.set(s);
            symlist[symlist_len++] = (uint8_t)s;
            ++nseen;
            uint32_t f = freq_of(s);
            seen_total += f; total += f + 1;
        } else {
            uint32_t old = freq_of(s);
            ++count[s];
            uint32_t nw = freq_of(s);
            seen_total += nw - old; total += nw - old;
        }
        if (total >= RESCALE_LIMIT) rescale();
    }
    void rescale() {
        uint32_t st = 0;
        for (uint32_t i = 0; i < symlist_len; ++i) {
            int s = symlist[i];
            count[s] = (uint16_t)((count[s] + 1) >> 1);
            st += freq_of(s);
        }
        seen_total = st;
        total = st + esc_freq();
    }
};

struct Order3Table {
    vector<uint32_t> key;
    vector<uint8_t> keyUsed;
    vector<uint16_t> keyHit;
    vector<Order3Ctx> ctx;
    Order3Table() : key(HASHSIZE, 0), keyUsed(HASHSIZE, 0), keyHit(HASHSIZE, 0), ctx(HASHSIZE) {}
    inline uint32_t hashkey(uint32_t k) {
        return ((k * 2654435761u) >> (32 - HASHBITS)) & HASHMASK;
    }
    inline Order3Ctx* find(uint32_t k) {
        uint32_t h = hashkey(k);
        for (uint32_t i = 0; i < 8; ++i) {
            uint32_t idx = (h + i) & HASHMASK;
            if (!keyUsed[idx]) return nullptr;
            if (key[idx] == k) return &ctx[idx];
        }
        return nullptr;
    }
    // returns pointer if key hit at least ORDER3_MIN times AND has data
    inline Order3Ctx* findActive(uint32_t k) {
        uint32_t h = hashkey(k);
        for (uint32_t i = 0; i < 8; ++i) {
            uint32_t idx = (h + i) & HASHMASK;
            if (!keyUsed[idx]) return nullptr;
            if (key[idx] == k) {
                if (keyHit[idx] < ORDER3_MIN) return nullptr;
                return &ctx[idx];
            }
        }
        return nullptr;
    }
    // Touch: increments hit count; creates slot if absent (but no full init until active)
    inline void touch(uint32_t k) {
        uint32_t h = hashkey(k);
        for (uint32_t i = 0; i < 8; ++i) {
            uint32_t idx = (h + i) & HASHMASK;
            if (!keyUsed[idx]) {
                keyUsed[idx] = 1;
                key[idx] = k;
                keyHit[idx] = 1;
                return;
            }
            if (key[idx] == k) {
                if (keyHit[idx] < 65000) ++keyHit[idx];
                return;
            }
        }
        // Overwrite slot h
        uint32_t idx = h & HASHMASK;
        keyUsed[idx] = 1;
        key[idx] = k;
        keyHit[idx] = 1;
    }
    // Ensure context is cleanly (re)initialized for active use
    inline Order3Ctx* activate(uint32_t k) {
        uint32_t h = hashkey(k);
        for (uint32_t i = 0; i < 8; ++i) {
            uint32_t idx = (h + i) & HASHMASK;
            if (!keyUsed[idx]) {
                keyUsed[idx] = 1;
                key[idx] = k;
                keyHit[idx] = ORDER3_MIN;
                ctx[idx] = Order3Ctx();
                return &ctx[idx];
            }
            if (key[idx] == k) {
                return &ctx[idx];
            }
        }
        uint32_t idx = h & HASHMASK;
        keyUsed[idx] = 1;
        key[idx] = k;
        keyHit[idx] = ORDER3_MIN;
        ctx[idx] = Order3Ctx();
        return &ctx[idx];
    }
};

static vector<uint8_t> read_all(const string &path) {
    ifstream f(path, ios::binary);
    if (!f) { cerr << "cannot open " << path << "\n"; exit(1); }
    f.seekg(0, ios::end);
    streamoff sz = f.tellg();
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

static inline void encode_symbol(RangeEncoder &rc, Order1Model &o1, Order2Ctx *c2, Order3Ctx *c3,
                          int prev1, int b) {
    bool has_c2 = c2 && c2->nseen > 0;
    bool has_c3 = c3 && c3->nseen > 0;

    if (has_c3) {
        if (c3->seen.test(b)) {
            uint32_t esc = c3->esc_freq();
            uint32_t total = c3->seen_total + esc;
            uint32_t start = 0;
            uint32_t len = c3->symlist_len;
            const uint8_t *sl = c3->symlist;
            const uint16_t *cnt = c3->count;
            for (uint32_t i = 0; i < len; ++i) {
                int s = sl[i];
                uint32_t f = (uint32_t)cnt[s] * SCALE + 1;
                if (s == b) {
                    rc.encode(start, f, total);
                    return;
                }
                start += f;
            }
        } else {
            uint32_t esc = c3->esc_freq();
            uint32_t total = c3->seen_total + esc;
            rc.encode(c3->seen_total, esc, total);
        }
    }

    // c2 with exclusion from c3
    Mask256 dummy_mask; dummy_mask.clear();
    Mask256 c3seen;
    if (has_c3) c3seen = c3->seen; else c3seen.clear();

    if (has_c2) {
        // compute exclusion mask for c2
        Mask256 excl2;
        uint32_t excl2_total = 0, excl2_n = 0;
        if (has_c3) {
            for (int w = 0; w < 4; ++w) {
                uint64_t x = c2->seen.w[w] & c3seen.w[w];
                excl2.w[w] = x;
                while (x) {
                    int bit = __builtin_ctzll(x);
                    int s = (w << 6) | bit;
                    excl2_total += (uint32_t)c2->count[s] * SCALE + 1;
                    ++excl2_n;
                    x &= x - 1;
                }
            }
        } else {
            excl2.clear();
        }
        uint32_t eff_seen2 = c2->seen_total - excl2_total;
        uint32_t eff_nseen2 = c2->nseen - excl2_n;
        uint32_t esc2 = ESC_BASE + eff_nseen2;
        if (c2->seen.test(b) && !excl2.test(b)) {
            uint32_t start = 0;
            uint32_t total = eff_seen2 + esc2;
            uint32_t len = c2->symlist_len;
            const uint8_t *sl = c2->symlist;
            const uint16_t *cnt = c2->count;
            for (uint32_t i = 0; i < len; ++i) {
                int s = sl[i];
                if (excl2.test(s)) continue;
                uint32_t f = (uint32_t)cnt[s] * SCALE + 1;
                if (s == b) {
                    rc.encode(start, f, total);
                    return;
                }
                start += f;
            }
        } else {
            uint32_t total = eff_seen2 + esc2;
            if (eff_seen2 > 0) rc.encode(eff_seen2, esc2, total);
            else rc.encode(0, esc2, esc2);
        }
    }

    // Order-1 with exclusion from c2 & c3
    const Mask256 &o1seen = o1.seen[prev1];
    const uint16_t *o1cnt_p = o1.count[prev1];
    Mask256 c2seen;
    if (has_c2) c2seen = c2->seen; else c2seen.clear();

    Mask256 excl;
    uint32_t excl_total = 0, excl_nseen = 0;
    for (int w = 0; w < 4; ++w) {
        uint64_t ex = (c2seen.w[w] | c3seen.w[w]);
        uint64_t x = o1seen.w[w] & ex;
        excl.w[w] = x;
        while (x) {
            int bit = __builtin_ctzll(x);
            int s = (w << 6) | bit;
            excl_total += (uint32_t)o1cnt_p[s] * SCALE + 1;
            ++excl_nseen;
            x &= x - 1;
        }
    }
    uint32_t eff_seen_total = o1.seen_total[prev1] - excl_total;
    uint32_t eff_nseen = o1.nseen[prev1] - excl_nseen;
    uint32_t esc1 = ESC_BASE + eff_nseen;

    bool b_in_o1 = o1seen.test(b) && !excl.test(b);
    if (b_in_o1) {
        uint32_t start = 0;
        uint32_t total = eff_seen_total + esc1;
        for (int w = 0; w < 4; ++w) {
            uint64_t bits = o1seen.w[w] & ~excl.w[w];
            while (bits) {
                int bit = __builtin_ctzll(bits);
                int s = (w << 6) | bit;
                uint32_t f = (uint32_t)o1cnt_p[s] * SCALE + 1;
                if (s == b) {
                    rc.encode(start, f, total);
                    return;
                }
                start += f;
                bits &= bits - 1;
            }
        }
    }

    if (eff_seen_total > 0) {
        uint32_t total = eff_seen_total + esc1;
        rc.encode(eff_seen_total, esc1, total);
    } else {
        rc.encode(0, esc1, esc1);
    }

    Mask256 unseen;
    for (int w = 0; w < 4; ++w) {
        uint64_t m = ~(o1seen.w[w] | c2seen.w[w] | c3seen.w[w]);
        unseen.w[w] = m;
    }
    uint32_t nunseen = popcnt_256(unseen);
    uint32_t idx = popcnt_below(unseen, b);
    rc.encode(idx, 1, nunseen);
}

static inline int decode_symbol(RangeDecoder &rc, Order1Model &o1, Order2Ctx *c2, Order3Ctx *c3,
                         int prev1) {
    bool has_c2 = c2 && c2->nseen > 0;
    bool has_c3 = c3 && c3->nseen > 0;

    if (has_c3) {
        uint32_t esc = c3->esc_freq();
        uint32_t total = c3->seen_total + esc;
        uint32_t target = rc.get_freq(total);
        if (target < c3->seen_total) {
            uint32_t cum = 0;
            uint32_t len = c3->symlist_len;
            const uint8_t *sl = c3->symlist;
            const uint16_t *cnt = c3->count;
            for (uint32_t i = 0; i < len; ++i) {
                int s = sl[i];
                uint32_t f = (uint32_t)cnt[s] * SCALE + 1;
                if (target < cum + f) { rc.decode(cum, f); return s; }
                cum += f;
            }
            exit(1);
        } else {
            rc.decode(c3->seen_total, esc);
        }
    }

    Mask256 c3seen;
    if (has_c3) c3seen = c3->seen; else c3seen.clear();

    if (has_c2) {
        Mask256 excl2;
        uint32_t excl2_total = 0, excl2_n = 0;
        if (has_c3) {
            for (int w = 0; w < 4; ++w) {
                uint64_t x = c2->seen.w[w] & c3seen.w[w];
                excl2.w[w] = x;
                while (x) {
                    int bit = __builtin_ctzll(x);
                    int s = (w << 6) | bit;
                    excl2_total += (uint32_t)c2->count[s] * SCALE + 1;
                    ++excl2_n;
                    x &= x - 1;
                }
            }
        } else {
            excl2.clear();
        }
        uint32_t eff_seen2 = c2->seen_total - excl2_total;
        uint32_t eff_nseen2 = c2->nseen - excl2_n;
        uint32_t esc2 = ESC_BASE + eff_nseen2;
        if (eff_seen2 > 0) {
            uint32_t total = eff_seen2 + esc2;
            uint32_t target = rc.get_freq(total);
            if (target < eff_seen2) {
                uint32_t cum = 0;
                uint32_t len = c2->symlist_len;
                const uint8_t *sl = c2->symlist;
                const uint16_t *cnt = c2->count;
                for (uint32_t i = 0; i < len; ++i) {
                    int s = sl[i];
                    if (excl2.test(s)) continue;
                    uint32_t f = (uint32_t)cnt[s] * SCALE + 1;
                    if (target < cum + f) { rc.decode(cum, f); return s; }
                    cum += f;
                }
                exit(1);
            } else {
                rc.decode(eff_seen2, esc2);
            }
        } else {
            rc.get_freq(esc2);
            rc.decode(0, esc2);
        }
    }

    const Mask256 &o1seen = o1.seen[prev1];
    const uint16_t *o1cnt_p = o1.count[prev1];
    Mask256 c2seen;
    if (has_c2) c2seen = c2->seen; else c2seen.clear();

    Mask256 excl;
    uint32_t excl_total = 0, excl_nseen = 0;
    for (int w = 0; w < 4; ++w) {
        uint64_t ex = (c2seen.w[w] | c3seen.w[w]);
        uint64_t x = o1seen.w[w] & ex;
        excl.w[w] = x;
        while (x) {
            int bit = __builtin_ctzll(x);
            int s = (w << 6) | bit;
            excl_total += (uint32_t)o1cnt_p[s] * SCALE + 1;
            ++excl_nseen;
            x &= x - 1;
        }
    }
    uint32_t eff_seen_total = o1.seen_total[prev1] - excl_total;
    uint32_t eff_nseen = o1.nseen[prev1] - excl_nseen;
    uint32_t esc1 = ESC_BASE + eff_nseen;

    if (eff_seen_total > 0) {
        uint32_t total = eff_seen_total + esc1;
        uint32_t target = rc.get_freq(total);
        if (target < eff_seen_total) {
            uint32_t cum = 0;
            for (int w = 0; w < 4; ++w) {
                uint64_t bits = o1seen.w[w] & ~excl.w[w];
                while (bits) {
                    int bit = __builtin_ctzll(bits);
                    int s = (w << 6) | bit;
                    uint32_t f = (uint32_t)o1cnt_p[s] * SCALE + 1;
                    if (target < cum + f) { rc.decode(cum, f); return s; }
                    cum += f;
                    bits &= bits - 1;
                }
            }
            exit(1);
        } else {
            rc.decode(eff_seen_total, esc1);
        }
    } else {
        rc.get_freq(esc1);
        rc.decode(0, esc1);
    }

    Mask256 unseen;
    for (int w = 0; w < 4; ++w) {
        uint64_t m = ~(o1seen.w[w] | c2seen.w[w] | c3seen.w[w]);
        unseen.w[w] = m;
    }
    uint32_t nunseen = popcnt_256(unseen);
    uint32_t idx = rc.get_freq(nunseen);
    rc.decode(idx, 1);
    return select_256(unseen, (int)idx);
}

static void encode(const vector<uint8_t> &in, vector<uint8_t> &out) {
    out.insert(out.end(), {'P', 'P', 'M', '2'});
    put_u64(out, (uint64_t)in.size());
    Order1Model o1;
    Order2Table o2;
    Order3Table o3;
    RangeEncoder rc;
    rc.out.reserve(in.size() / 2 + 1024);
    int prev3 = 0, prev2 = 0, prev1 = 0;
    for (uint8_t b : in) {
        uint32_t key2 = ((uint32_t)prev2 << 8) | (uint32_t)prev1;
        Order2Ctx *c2 = o2.find_or_create(key2);
        uint32_t key3 = ((uint32_t)prev3 << 16) | ((uint32_t)prev2 << 8) | (uint32_t)prev1;
        Order3Ctx *c3 = o3.findActive(key3);
        encode_symbol(rc, o1, c2, c3, prev1, b);
        c2->add(b);
        o1.add(prev1, b);
        o3.touch(key3);
        Order3Ctx *c3a = o3.activate(key3);
        c3a->add(b);
        prev3 = prev2;
        prev2 = prev1;
        prev1 = b;
    }
    rc.flush();
    out.insert(out.end(), rc.out.begin(), rc.out.end());
}

static void decode(const vector<uint8_t> &in, vector<uint8_t> &out) {
    if (in.size() < 12 || memcmp(in.data(), "PPM2", 4) != 0) { cerr << "bad magic\n"; exit(1); }
    size_t p = 4;
    uint64_t n = get_u64(in, p);
    if (n > (uint64_t)1 << 30) exit(1);
    out.resize((size_t)n);
    Order1Model o1;
    Order2Table o2;
    Order3Table o3;
    RangeDecoder rc(in, 12);
    int prev3 = 0, prev2 = 0, prev1 = 0;
    for (uint64_t i = 0; i < n; ++i) {
        uint32_t key2 = ((uint32_t)prev2 << 8) | (uint32_t)prev1;
        Order2Ctx *c2 = o2.find_or_create(key2);
        uint32_t key3 = ((uint32_t)prev3 << 16) | ((uint32_t)prev2 << 8) | (uint32_t)prev1;
        Order3Ctx *c3 = o3.findActive(key3);
        int sym = decode_symbol(rc, o1, c2, c3, prev1);
        c2->add(sym);
        o1.add(prev1, sym);
        o3.touch(key3);
        Order3Ctx *c3a = o3.activate(key3);
        c3a->add(sym);
        out[(size_t)i] = (uint8_t)sym;
        prev3 = prev2;
        prev2 = prev1;
        prev1 = sym;
    }
}

} // namespace ppmd_codec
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
#include <sys/mman.h>
#include <sys/stat.h>
#include <fcntl.h>
#include <unistd.h>
#include "libsais.h"
using namespace std;

// Improved BWT compressor: libsais BWT -> MTF -> zero-run RLE (with proper
// run-length coding) -> adaptive order-1 range coder over the RLE symbol
// stream, with separate contexts for run-length bytes vs literal symbols.
//
// Key improvement over baseline: the baseline encoded the run-length varint
// bytes through the same 4-context model as literals, polluting statistics.
// Here we use a dedicated model for run-length bytes and a richer context
// (previous symbol bucket) for literals, plus a "was previous a run" flag.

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
        ++freq[sym]; ++total; add(sym, 1);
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
            do { out.push_back((uint8_t)(temp + carry)); temp = 0xFF; } while (--cache_size != 0);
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
    int fd = ::open(path.c_str(), O_RDONLY);
    if (fd < 0) { cerr << "cannot open " << path << "\n"; exit(1); }
    struct stat st;
    if (fstat(fd, &st) != 0) { ::close(fd); cerr << "cannot stat " << path << "\n"; exit(1); }
    size_t sz = (size_t)st.st_size;
    vector<uint8_t> buf;
    buf.reserve(sz);
    if (sz > 0) {
        void *p = ::mmap(nullptr, sz, PROT_READ, MAP_PRIVATE, fd, 0);
        if (p != MAP_FAILED) {
            buf.insert(buf.end(), (const uint8_t*)p, (const uint8_t*)p + sz);
            ::munmap(p, sz);
        } else {
            buf.resize(sz);
            size_t off = 0;
            while (off < sz) {
                ssize_t n = ::read(fd, buf.data() + off, sz - off);
                if (n <= 0) break;
                off += (size_t)n;
            }
            if (off != sz) { ::close(fd); cerr << "short read " << path << "\n"; exit(1); }
        }
    }
    ::close(fd);
    return buf;
}
static void write_all(const string &path, const vector<uint8_t> &v) {
    int fd = ::open(path.c_str(), O_WRONLY | O_CREAT | O_TRUNC, 0644);
    if (fd < 0) { cerr << "cannot write " << path << "\n"; exit(1); }
    const uint8_t *p = v.data();
    size_t remaining = v.size();
    while (remaining > 0) {
        ssize_t n = ::write(fd, p, remaining);
        if (n <= 0) { ::close(fd); cerr << "write failed " << path << "\n"; exit(1); }
        p += n; remaining -= (size_t)n;
    }
    ::close(fd);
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

// Literal context: 8 buckets based on previous literal symbol.
static inline int lit_ctx(uint8_t prev) {
    if (prev <= 1) return 0;
    if (prev == 2) return 1;
    if (prev == 3) return 2;
    if (prev <= 5) return 3;
    if (prev <= 9) return 4;
    if (prev <= 17) return 5;
    if (prev <= 40) return 6;
    return 7;
}

// We encode the symbol stream as a sequence of "events":
//  - LITERAL: a nonzero MTF index (1..255)
//  - RUN: a run of zeros, encoded as a length via varint bytes
// We use a single range coder but two distinct model sets:
//  - litModels[8]: for literal symbols (context = prev literal bucket)
//  - runModels[4]: for run-length varint bytes (context = byte position in
//    the varint + whether previous event was a run)
// A small "event type" is implicitly encoded: we first encode a bit
// indicating whether the next event is a run or a literal, using a
// dedicated binary model conditioned on the previous event type.

struct BinModel {
    uint16_t c0 = 1, c1 = 1;
    inline void update(int bit) {
        if (bit) ++c1; else ++c0;
        if (c0 + c1 >= 8192) { c0 = (c0 + 1) >> 1; c1 = (c1 + 1) >> 1; if (c0 < 1) c0 = 1; if (c1 < 1) c1 = 1; }
    }
};

static void bwt_encode(const vector<uint8_t> &in, vector<uint8_t> &out) {
    const size_t n = in.size();
    out.insert(out.end(), {'B', 'W', 'T', '3'});
    put_u64(out, (uint64_t)n);
    if (n == 0) { put_i32(out, 0); return; }
    if (n > 0x7FFFFFFFULL) exit(1);
    vector<uint8_t> U(n);
    vector<int32_t> A(n + 1, 0);
    int32_t freq[256] = {0};
    int32_t primary = libsais_bwt(in.data(), U.data(), A.data(), (int32_t)n, 0, freq);
    if (primary < 0) { cerr << "libsais_bwt failed\n"; exit(1); }
    put_i32(out, primary);

    // MTF
    vector<uint8_t> mtf_out;
    mtf_out.reserve(n);
    uint8_t mtf[256];
    for (int i = 0; i < 256; ++i) mtf[i] = (uint8_t)i;
    for (uint8_t ch : U) {
        int pos = 0;
        while (mtf[pos] != ch) ++pos;
        mtf_out.push_back((uint8_t)pos);
        if (pos > 0) {
            memmove(mtf + 1, mtf, (size_t)pos);
            mtf[0] = ch;
        }
    }

    FenwickModel litModels[8];
    FenwickModel runModels[4];
    BinModel runFlag[2]; // conditioned on prev event was run
    RangeEncoder rc;

    uint8_t prevLit = 0;
    int prevWasRun = 0;

    size_t i = 0;
    while (i < mtf_out.size()) {
        if (mtf_out[i] == 0) {
            // count run
            size_t j = i;
            while (j < mtf_out.size() && mtf_out[j] == 0) ++j;
            uint32_t run = (uint32_t)(j - i);
            // encode run flag = 1
            {
                BinModel &bm = runFlag[prevWasRun];
                uint32_t c0 = bm.c0, c1 = bm.c1;
                uint32_t total = c0 + c1;
                rc.encode(c0, c1, total);
                bm.update(1);
            }
            // encode varint bytes
            int posInVarint = 0;
            uint32_t v = run;
            while (true) {
                uint8_t byte = (uint8_t)(v & 127);
                v >>= 7;
                if (v) byte |= 128;
                int ctx = (posInVarint < 3 ? posInVarint : 3);
                FenwickModel &m = runModels[ctx];
                uint32_t start = m.prefix(byte);
                uint32_t f = m.freq[byte];
                rc.encode(start, f, m.total);
                m.update(byte);
                ++posInVarint;
                if (!(byte & 128)) break;
            }
            prevWasRun = 1;
            i = j;
        } else {
            // encode run flag = 0
            {
                BinModel &bm = runFlag[prevWasRun];
                uint32_t c0 = bm.c0, c1 = bm.c1;
                uint32_t total = c0 + c1;
                rc.encode(0, c0, total);
                bm.update(0);
            }
            uint8_t s = mtf_out[i];
            int c = lit_ctx(prevLit);
            FenwickModel &m = litModels[c];
            uint32_t start = m.prefix(s);
            uint32_t f = m.freq[s];
            rc.encode(start, f, m.total);
            m.update(s);
            prevLit = s;
            prevWasRun = 0;
            ++i;
        }
    }
    rc.flush();
    out.insert(out.end(), rc.out.begin(), rc.out.end());
}

static void bwt_decode(const vector<uint8_t> &in, vector<uint8_t> &out) {
    if (in.size() < 16 || memcmp(in.data(), "BWT3", 4) != 0) { cerr << "bad magic\n"; exit(1); }
    size_t p = 4;
    uint64_t n = get_u64(in, p);
    int32_t primary = get_i32(in, p);
    if (n == 0) return;
    if (n > (uint64_t)1 << 30) exit(1);

    FenwickModel litModels[8];
    FenwickModel runModels[4];
    BinModel runFlag[2];
    RangeDecoder rc(in, 16);

    uint8_t prevLit = 0;
    int prevWasRun = 0;

    uint8_t mtf[256];
    for (int i = 0; i < 256; ++i) mtf[i] = (uint8_t)i;

    vector<uint8_t> U;
    U.reserve((size_t)n);

    auto decode_lit = [&](int ctx) -> uint8_t {
        FenwickModel &m = litModels[ctx];
        uint32_t target = rc.get_freq(m.total);
        int sym = m.find(target);
        if (sym < 0 || sym > 255) exit(1);
        uint32_t start = m.prefix(sym);
        uint32_t f = m.freq[sym];
        rc.decode(start, f);
        m.update(sym);
        return (uint8_t)sym;
    };
    auto decode_run_byte = [&](int ctx) -> uint8_t {
        FenwickModel &m = runModels[ctx];
        uint32_t target = rc.get_freq(m.total);
        int sym = m.find(target);
        if (sym < 0 || sym > 255) exit(1);
        uint32_t start = m.prefix(sym);
        uint32_t f = m.freq[sym];
        rc.decode(start, f);
        m.update(sym);
        return (uint8_t)sym;
    };
    auto decode_flag = [&](int ctx) -> int {
        BinModel &bm = runFlag[ctx];
        uint32_t c0 = bm.c0, c1 = bm.c1;
        uint32_t total = c0 + c1;
        uint32_t target = rc.get_freq(total);
        int bit;
        if (target < c0) {
            rc.decode(0, c0);
            bit = 0;
        } else {
            rc.decode(c0, c1);
            bit = 1;
        }
        bm.update(bit);
        return bit;
    };

    while (U.size() < n) {
        int isRun = decode_flag(prevWasRun);
        if (isRun) {
            uint32_t run = 0;
            int shift = 0;
            int posInVarint = 0;
            while (true) {
                if (shift > 28) exit(1);
                int ctx = (posInVarint < 3 ? posInVarint : 3);
                uint8_t byte = decode_run_byte(ctx);
                run |= (uint32_t)(byte & 127) << shift;
                ++posInVarint;
                if (!(byte & 128)) break;
                shift += 7;
            }
            if (run == 0 || U.size() + run > n) exit(1);
            uint8_t b = mtf[0];
            U.insert(U.end(), run, b);
            prevWasRun = 1;
        } else {
            int c = lit_ctx(prevLit);
            uint8_t s = decode_lit(c);
            if (s == 0) exit(1);
            uint8_t ch = mtf[s];
            memmove(mtf + 1, mtf, s);
            mtf[0] = ch;
            U.push_back(ch);
            prevLit = s;
            prevWasRun = 0;
        }
    }

    int32_t freq[256] = {0};
    for (uint8_t b : U) ++freq[b];
    vector<uint8_t> T((size_t)n);
    vector<int32_t> A((size_t)n + 1, 0);
    int32_t rr = libsais_unbwt(U.data(), T.data(), A.data(), (int32_t)n, freq, primary);
    if (rr != 0) { cerr << "libsais_unbwt failed\n"; exit(1); }
    out = std::move(T);
}

// bwt_codec.hpp is included by compressonium.cpp; no standalone main here.
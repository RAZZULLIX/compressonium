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
namespace mtf_rle_filter {
using namespace std;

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
static void put_varint(vector<uint8_t> &o, uint32_t v) {
    while (v >= 128) { o.push_back((uint8_t)((v & 127) | 128)); v >>= 7; }
    o.push_back((uint8_t)v);
}
static uint32_t get_varint(const vector<uint8_t> &b, size_t &p) {
    uint32_t v = 0; int sh = 0;
    while (true) {
        if (p >= b.size() || sh > 28) exit(1);
        uint8_t c = b[p++];
        v |= (uint32_t)(c & 127) << sh;
        if (!(c & 128)) break;
        sh += 7;
    }
    return v;
}

// Emit a zero-run of length run (>=1) using a compact scheme:
//   1        -> single zero
//   2..129   -> byte (run + 126) in [128..255]?  We design below.
// We use:
//   byte 0          : single zero
//   byte 1..127     : literal MTF index 1..127
//   byte 128..254   : zero-run of length (byte - 127), so 1..127
//   byte 255        : escape:
//        next byte 0..127  : literal MTF index 128..255
//        next byte 128..254: zero-run length = (next - 126), 2..128
//        next byte 255     : varint run length - 256 (for >= 256)
//
// Wait: to avoid ambiguity for run==1 we already use byte 0.
// Let's restructure:
//   byte 0          : single zero
//   byte 1..127     : literal MTF index 1..127
//   byte 128..254   : zero-run length = byte - 127 (1..127)  -- but run 1 uses byte 0
//                     so actually 128..254 -> run 1..127; run 1 redundant but harmless.
//   byte 255        : escape, next byte:
//        0..127      : literal MTF index 128..255
//        128..254    : zero-run length = next - 126 (2..128)
//        255         : varint(run - 256) for run >= 256
//
// This is identical in spirit to the champion but with run lengths shifted
// slightly so that more common short runs (2..127) fit in one byte directly
// via 128..254, and lengths 128..255 take two bytes via 255, 128..254? No:
// 128..254 gives 2..128. Lengths 129..255 need escape 255, then a byte >= 128
// would collide. So lengths 129..255 go through 255,255,varint.
//
// Actually the champion already had: 126+run for run 2..128 (bytes 128..254),
// and 255,255,varint for run >= 256, with 255, t (t in 128..254) for run t+1
// = 129..255. That's fine. Let's keep the champion's scheme but improve
// the literal escape: instead of 255, (idx-128) for idx 128..255 (which uses
// a 255 escape for every high index), we can use a better packing.
//
// Key improvement: MTF indices >= 128 are rare. The champion spends 2 bytes
// (255 + t) for them. That's fine.
//
// Real improvement: use a "run of zeros followed by literal" context, or
// split alphabets. Let's try a different approach: separate the stream into
// two sub-streams: (a) zero-run lengths, (b) literals. This is the bsc/bbb
// idea: the range coder is order-0, so mixing run-length codes with literal
// codes in one alphabet dilutes statistics. Separating them means each
// sub-stream has lower entropy.
//
// Format:
//   magic "MTF4"
//   u64 n (original length)
//   u32 nLiterals
//   u32 nRuns
//   literals: nLiterals bytes, each is MTF index in 1..255 (never 0)
//   runs: nRuns entries, each a varint-encoded run length (>=1)
//
// The decoder interleaves: read next run length, emit that many mtf[0];
// then if literals remain and we haven't reached n, read a literal.
//
// Wait: the sequence is: runs and literals alternate, starting with an
// optional run, ending with an optional run. We need to know the order.
// Simplest: encode a "run-first" flag and alternate strictly:
//   run, lit, run, lit, ..., run
// If the stream starts with a literal, first run length is 0.
// If the stream ends with a literal, last run length is 0.
//
// So: nRuns = nLiterals + 1 (with possibly zero-length edge runs).
// Runs are varint-encoded (small values 1 byte, so a run of 1 costs 1 byte).
// Literals are raw bytes (1..255).
//
// This gives the range coder two separate alphabets: literals (mostly small
// MTF indices, heavily skewed) and runs (mostly small integers, heavily
// skewed toward 1). Order-0 entropy on each is much lower than mixed.
//
// Overhead: we pay 1 byte per run even for run=1, and 1 byte per literal.
// The champion paid 1 byte for a single zero (run=1) and 1 byte for literal
// 1..127. Same cost for run=1 and small literals. But for run=2..128 the
// champion paid 1 byte; we pay 1 byte varint for run<128. Same.
// For run=129..255 champion paid 2 bytes; we pay 2 bytes varint. Same.
// For run>=256 champion paid 2 + varint bytes; we pay varint (3-4 bytes
// for big runs). Slightly better.
//
// The win comes from alphabet separation: the range coder sees two streams
// with lower per-symbol entropy.

static void encode(const vector<uint8_t> &in, vector<uint8_t> &out) {
    out.insert(out.end(), {'M', 'T', 'F', '4'});
    put_u64(out, (uint64_t)in.size());
    const size_t n = in.size();
    uint8_t mtf[256];
    for (int i = 0; i < 256; ++i) mtf[i] = (uint8_t)i;
    vector<uint8_t> idx;
    idx.reserve(n);
    for (uint8_t ch : in) {
        int pos = 0;
        while (mtf[pos] != ch) ++pos;
        idx.push_back((uint8_t)pos);
        if (pos > 0) { memmove(mtf + 1, mtf, (size_t)pos); mtf[0] = ch; }
    }

    // Build alternating run/literal streams.
    vector<uint8_t> literals;
    vector<uint32_t> runs;
    literals.reserve(n / 2 + 16);
    runs.reserve(n / 4 + 16);

    size_t i = 0;
    // Leading run (possibly 0).
    size_t r = 0;
    while (i < idx.size() && idx[i] == 0) { ++i; ++r; }
    runs.push_back((uint32_t)r);
    while (i < idx.size()) {
        // literal
        literals.push_back(idx[i]);
        ++i;
        // run
        r = 0;
        while (i < idx.size() && idx[i] == 0) { ++i; ++r; }
        runs.push_back((uint32_t)r);
    }

    put_varint(out, (uint32_t)literals.size());
    put_varint(out, (uint32_t)runs.size());
    out.insert(out.end(), literals.begin(), literals.end());
    for (uint32_t rv : runs) put_varint(out, rv);
}

static void decode(const vector<uint8_t> &in, vector<uint8_t> &out) {
    if (in.size() < 12 || memcmp(in.data(), "MTF4", 4) != 0) { cerr << "bad magic\n"; exit(1); }
    size_t p = 4;
    uint64_t n = get_u64(in, p);
    if (n > (uint64_t)1 << 34) exit(1);
    uint32_t nLit = get_varint(in, p);
    uint32_t nRun = get_varint(in, p);
    if (p + nLit > in.size()) exit(1);
    const uint8_t *lit = in.data() + p;
    p += nLit;
    vector<uint32_t> runs;
    runs.reserve(nRun);
    for (uint32_t k = 0; k < nRun; ++k) runs.push_back(get_varint(in, p));

    out.reserve((size_t)n);
    uint8_t mtf[256];
    for (int i = 0; i < 256; ++i) mtf[i] = (uint8_t)i;

    size_t li = 0;
    for (uint32_t k = 0; k < nRun; ++k) {
        uint32_t rv = runs[k];
        if (rv > 0) {
            if (out.size() + rv > n) exit(1);
            uint8_t b = mtf[0];
            out.insert(out.end(), rv, b);
        }
        if (k + 1 < nRun) {
            if (li >= nLit) exit(1);
            uint8_t s = lit[li++];
            if (s == 0) exit(1);
            uint8_t ch = mtf[s];
            memmove(mtf + 1, mtf, s);
            mtf[0] = ch;
            out.push_back(ch);
        }
    }
    if (li != nLit) exit(1);
    if (out.size() != n) exit(1);
}

} // namespace mtf_rle_filter
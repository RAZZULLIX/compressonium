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
#include "libbsc.h"
using namespace std;

// libbsc QLFC/BWT backend (Apache-2.0, vendored under src/third_party/libbsc).
// The block wrapper is Compressonium's own: each block is either a libbsc
// compressed block or a stored raw block when libbsc reports it incompressible.

static const uint32_t CMP_BSC_BLOCK = 1u << 30; // 1 GiB block (matches LTCB bsc -b1000)

static inline void lb_put_u32(vector<uint8_t> &o, uint32_t v) {
    for (int i = 0; i < 4; ++i) o.push_back((uint8_t)(v >> (8 * i)));
}
static inline uint32_t lb_get_u32(const vector<uint8_t> &b, size_t &p) {
    if (p + 4 > b.size()) { cerr << "truncated libbsc block header\n"; exit(1); }
    uint32_t v = 0;
    for (int i = 0; i < 4; ++i) v |= (uint32_t)b[p++] << (8 * i);
    return v;
}
static inline void lb_put_u64(vector<uint8_t> &o, uint64_t v) {
    for (int i = 0; i < 8; ++i) o.push_back((uint8_t)(v >> (8 * i)));
}
static inline uint64_t lb_get_u64(const vector<uint8_t> &b, size_t &p) {
    if (p + 8 > b.size()) { cerr << "truncated libbsc stream\n"; exit(1); }
    uint64_t v = 0;
    for (int i = 0; i < 8; ++i) v |= (uint64_t)b[p++] << (8 * i);
    return v;
}

static int lb_features = LIBBSC_FEATURE_FASTMODE | LIBBSC_FEATURE_MULTITHREADING;

static bool bsc_encode(const vector<uint8_t> &in, vector<uint8_t> &out) {
    int initrc = bsc_init(lb_features);
    if (initrc != LIBBSC_NO_ERROR) { cerr << "libbsc init failed: " << initrc << "\n"; exit(1); }
    lb_put_u32(out, CMP_BSC_BLOCK);
    lb_put_u64(out, (uint64_t)in.size());
    const size_t n = in.size();
    size_t off = 0;
    bool all_stored = true;
    while (off < n) {
        int chunk = (int)min((size_t)CMP_BSC_BLOCK, n - off);
        vector<uint8_t> tmp((size_t)chunk + LIBBSC_HEADER_SIZE);
        int csz = bsc_compress(in.data() + off, tmp.data(), chunk,
                               LIBBSC_DEFAULT_LZPHASHSIZE, LIBBSC_DEFAULT_LZPMINLEN,
                               LIBBSC_BLOCKSORTER_BWT, LIBBSC_CODER_QLFC_ADAPTIVE,
                               lb_features);
        if (csz == LIBBSC_NOT_COMPRESSIBLE || csz >= chunk) {
            out.push_back(1); // stored raw (also catches small/incompressible expansion)
            lb_put_u32(out, (uint32_t)chunk);
            out.insert(out.end(), in.begin() + (ptrdiff_t)off, in.begin() + (ptrdiff_t)(off + chunk));
        } else if (csz < LIBBSC_NO_ERROR) {
            cerr << "libbsc compress failed: " << csz << "\n";
            exit(1);
        } else {
            out.push_back(0); // libbsc block
            lb_put_u32(out, (uint32_t)csz);
            out.insert(out.end(), tmp.begin(), tmp.begin() + csz);
            all_stored = false;
        }
        off += (size_t)chunk;
    }
    return all_stored;
}

static void bsc_decode(const vector<uint8_t> &in, vector<uint8_t> &out) {
    int initrc = bsc_init(lb_features);
    if (initrc != LIBBSC_NO_ERROR) { cerr << "libbsc init failed: " << initrc << "\n"; exit(1); }
    if (in.size() < 12) { cerr << "truncated libbsc stream\n"; exit(1); }
    size_t p = 0;
    uint32_t block = lb_get_u32(in, p);
    if (block == 0) { cerr << "invalid libbsc block size\n"; exit(1); }
    uint64_t orig = lb_get_u64(in, p);
    out.clear();
    out.reserve((size_t)orig);
    while (out.size() < orig) {
        if (p >= in.size()) { cerr << "truncated libbsc block\n"; exit(1); }
        uint8_t stored = in[p++];
        uint32_t clen = lb_get_u32(in, p);
        if (p + clen > in.size()) { cerr << "truncated libbsc block payload\n"; exit(1); }
        size_t want = (size_t)min((uint64_t)block, orig - (uint64_t)out.size());
        if (stored == 1) {
            if (clen != want) { cerr << "bad stored block size\n"; exit(1); }
            out.insert(out.end(), in.begin() + (ptrdiff_t)p, in.begin() + (ptrdiff_t)(p + clen));
        } else if (stored == 0) {
            int bsz = 0, dsz = 0;
            int irc = bsc_block_info(in.data() + p, LIBBSC_HEADER_SIZE, &bsz, &dsz, lb_features);
            if (irc != LIBBSC_NO_ERROR || (size_t)dsz != want || (uint32_t)bsz != clen) {
                cerr << "bad libbsc block info\n";
                exit(1);
            }
            vector<uint8_t> dst(want);
            int drc = bsc_decompress(in.data() + p, (int)clen, dst.data(), (int)want, lb_features);
            if (drc != LIBBSC_NO_ERROR) { cerr << "libbsc decompress failed: " << drc << "\n"; exit(1); }
            out.insert(out.end(), dst.begin(), dst.end());
        } else {
            cerr << "bad block flag\n";
            exit(1);
        }
        p += clen;
    }
    if (p != in.size()) { cerr << "trailing bytes in libbsc stream\n"; exit(1); }
}

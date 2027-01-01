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
    const uint32_t block_sz = CMP_BSC_BLOCK;
    // Fast-path LZP parameters tuned on full enwik9: hash 20 and min 240
    // preserve all incompressible runs for BWT and yield a smaller archive
    // than the library defaults (15 / 72) with identical exact output.
    const int lzp_hash = 20;
    // Fast-path LZP threshold tuned on full enwik9: 240 preserves all
    // incompressible runs for BWT and yields a smaller archive than the
    // library default (72) with identical exact output.
    const int lzp_min = 240;
    const int coder = LIBBSC_CODER_QLFC_ADAPTIVE;
    const int sorter = LIBBSC_BLOCKSORTER_BWT;
    lb_put_u32(out, block_sz);
    lb_put_u64(out, (uint64_t)in.size());
    const size_t n = in.size();
    size_t off = 0;
    bool all_stored = true;
    while (off < n) {
        int chunk = (int)min((size_t)block_sz, n - off);
        unique_ptr<uint8_t[]> tmp(new uint8_t[(size_t)chunk + LIBBSC_HEADER_SIZE]);
        int csz = bsc_compress(in.data() + off, tmp.get(), chunk,
                               lzp_hash, lzp_min,
                               sorter, coder,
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
            out.insert(out.end(), tmp.get(), tmp.get() + csz);
            all_stored = false;
        }
        off += (size_t)chunk;
    }
    return all_stored;
}

static inline uint32_t lb_get_u32p(const uint8_t *data, size_t len, size_t &p) {
    if (p + 4 > len) { cerr << "truncated libbsc block header\n"; exit(1); }
    uint32_t v = 0;
    for (int i = 0; i < 4; ++i) v |= (uint32_t)data[p++] << (8 * i);
    return v;
}
static inline uint64_t lb_get_u64p(const uint8_t *data, size_t len, size_t &p) {
    if (p + 8 > len) { cerr << "truncated libbsc stream\n"; exit(1); }
    uint64_t v = 0;
    for (int i = 0; i < 8; ++i) v |= (uint64_t)data[p++] << (8 * i);
    return v;
}

static void bsc_decode_span(const uint8_t *data, size_t len, vector<uint8_t> &out) {
    int initrc = bsc_init(lb_features);
    if (initrc != LIBBSC_NO_ERROR) { cerr << "libbsc init failed: " << initrc << "\n"; exit(1); }
    if (len < 12) { cerr << "truncated libbsc stream\n"; exit(1); }
    size_t p = 0;
    uint32_t block = lb_get_u32p(data, len, p);
    if (block == 0 || block > CMP_BSC_BLOCK) { cerr << "invalid libbsc block size\n"; exit(1); }
    uint64_t orig = lb_get_u64p(data, len, p);
    if (orig > (1ull << 34)) { cerr << "libbsc output too large\n"; exit(1); }
    out.clear();
    size_t pos = 0;
    while (pos < (size_t)orig) {
        if (p >= len) { cerr << "truncated libbsc block\n"; exit(1); }
        uint8_t stored = data[p++];
        uint32_t clen = lb_get_u32p(data, len, p);
        if (clen > len - p) { cerr << "truncated libbsc block payload\n"; exit(1); }
        size_t want = (size_t)min((uint64_t)block, (uint64_t)orig - (uint64_t)pos);
        if (stored == 1) {
            if (clen != want) { cerr << "bad stored block size\n"; exit(1); }
            out.resize(pos + want);
            memcpy(out.data() + pos, data + p, clen);
        } else if (stored == 0) {
            int bsz = 0, dsz = 0;
            int irc = bsc_block_info(data + p, LIBBSC_HEADER_SIZE, &bsz, &dsz, lb_features);
            if (irc != LIBBSC_NO_ERROR || (size_t)dsz != want || (uint32_t)bsz != clen) {
                cerr << "bad libbsc block info\n";
                exit(1);
            }
            out.resize(pos + want);
            int drc = bsc_decompress(data + p, (int)clen, out.data() + pos, (int)want, lb_features);
            if (drc != LIBBSC_NO_ERROR) { cerr << "libbsc decompress failed: " << drc << "\n"; exit(1); }
        } else {
            cerr << "bad block flag\n";
            exit(1);
        }
        p += clen;
        pos += want;
    }
    if (p != len) { cerr << "trailing bytes in libbsc stream\n"; exit(1); }
    if (out.size() != (size_t)orig) { cerr << "bad libbsc output size\n"; exit(1); }
}

#pragma once
#include "bwt_codec.hpp"

// Order-0 adaptive byte range codec used to wrap transformed feature streams
// (LZP, dedup, word transform) in optional Compressonium modes. The stream is
// prefixed with the uncompressed transformed length so decoding is exact.

static void rc_encode_stream(const vector<uint8_t> &in, vector<uint8_t> &out) {
    out.clear();
    put_u64(out, (uint64_t)in.size());
    FenwickModel model;
    RangeEncoder rc;
    for (uint8_t b : in) {
        uint32_t start = model.prefix(b);
        uint32_t f = model.freq[b];
        rc.encode(start, f, model.total);
        model.update(b);
    }
    rc.flush();
    out.insert(out.end(), rc.out.begin(), rc.out.end());
}

static void rc_decode_stream(const vector<uint8_t> &in, vector<uint8_t> &out) {
    if (in.size() < 8) { cerr << "truncated range-coded stream\n"; exit(1); }
    size_t p = 0;
    uint64_t n = get_u64(in, p);
    if (n > (uint64_t)1 << 34) { cerr << "range stream too large\n"; exit(1); }
    RangeDecoder rc(in, p);
    FenwickModel model;
    out.resize((size_t)n);
    for (uint64_t i = 0; i < n; ++i) {
        uint32_t target = rc.get_freq(model.total);
        int sym = model.find(target);
        if (sym < 0 || sym > 255) { cerr << "bad range symbol\n"; exit(1); }
        uint32_t start = model.prefix(sym);
        uint32_t f = model.freq[sym];
        rc.decode(start, f);
        model.update(sym);
        out[(size_t)i] = (uint8_t)sym;
    }
}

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
using namespace std;

// Reversible preprocessing filters for Compressonium.
// The record filter came from the KAISEN cm-record-filter goal winner
// (columnar split + delta on the 32-bit fields); trailing bytes are kept.

static inline uint32_t rf_rd32(const uint8_t *p) {
    return (uint32_t)p[0] | ((uint32_t)p[1] << 8) | ((uint32_t)p[2] << 16) | ((uint32_t)p[3] << 24);
}
static inline void rf_wr32(uint8_t *p, uint32_t v) {
    p[0] = (uint8_t)v; p[1] = (uint8_t)(v >> 8); p[2] = (uint8_t)(v >> 16); p[3] = (uint8_t)(v >> 24);
}
static inline void rf_put_u64(vector<uint8_t> &o, uint64_t v) {
    for (int i = 0; i < 8; ++i) o.push_back((uint8_t)(v >> (8 * i)));
}
static inline uint64_t rf_get_u64(const vector<uint8_t> &b, size_t &p) {
    uint64_t v = 0;
    for (int i = 0; i < 8; ++i) {
        if (p >= b.size()) exit(1);
        v |= ((uint64_t)b[p++]) << (8 * i);
    }
    return v;
}

static bool record_filter_like(const vector<uint8_t> &in) {
    const size_t REC = 64;
    if (in.size() < REC * 8 || in.size() % REC != 0) return false;
    size_t nrec = in.size() / REC;
    size_t check = min<size_t>(nrec, 16);
    uint32_t prev_id = 0, prev_ts = 0;
    for (size_t i = 0; i < check; ++i) {
        const uint8_t *r = in.data() + i * REC;
        uint32_t id = rf_rd32(r + 0);
        uint32_t ts = rf_rd32(r + 4);
        uint32_t fl = rf_rd32(r + 12);
        if (fl >= 64) return false;
        if (i > 0) {
            uint32_t did = id - prev_id;
            uint32_t dts = ts - prev_ts;
            if (did != 1) return false;
            if (dts == 0 || dts > 1000000u) return false;
        }
        prev_id = id;
        prev_ts = ts;
    }
    return true;
}

static void record_filter_encode(const vector<uint8_t> &in, vector<uint8_t> &out) {
    const size_t REC = 64;
    size_t nrec = in.size() / REC;
    size_t tail = in.size() - nrec * REC;

    out.reserve(in.size() + 20);
    out.insert(out.end(), {'R', 'E', 'C', '2'});
    rf_put_u64(out, (uint64_t)in.size());
    rf_put_u64(out, (uint64_t)nrec);

    vector<uint8_t> col_id(nrec * 4), col_ts(nrec * 4), col_val(nrec * 4),
                    col_fl(nrec * 4), col_pay(nrec * 48);
    uint32_t prev_id = 0, prev_ts = 0, prev_val = 0;
    for (size_t i = 0; i < nrec; ++i) {
        const uint8_t *r = in.data() + i * REC;
        uint32_t id = rf_rd32(r + 0);
        uint32_t ts = rf_rd32(r + 4);
        uint32_t val = rf_rd32(r + 8);
        uint32_t fl = rf_rd32(r + 12);
        uint32_t did = id - prev_id;
        uint32_t dts = ts - prev_ts;
        uint32_t dval = val - prev_val;
        prev_id = id; prev_ts = ts; prev_val = val;
        rf_wr32(col_id.data() + i * 4, did);
        rf_wr32(col_ts.data() + i * 4, dts);
        rf_wr32(col_val.data() + i * 4, dval);
        rf_wr32(col_fl.data() + i * 4, fl);
        memcpy(col_pay.data() + i * 48, r + 16, 48);
    }
    out.insert(out.end(), col_id.begin(), col_id.end());
    out.insert(out.end(), col_ts.begin(), col_ts.end());
    out.insert(out.end(), col_val.begin(), col_val.end());
    out.insert(out.end(), col_fl.begin(), col_fl.end());
    out.insert(out.end(), col_pay.begin(), col_pay.end());
    if (tail) out.insert(out.end(), in.begin() + nrec * REC, in.end());
}

static void record_filter_decode(const vector<uint8_t> &in, vector<uint8_t> &out) {
    if (in.size() < 20 || memcmp(in.data(), "REC2", 4) != 0) { cerr << "record filter: bad magic\n"; exit(1); }
    size_t p = 4;
    uint64_t total = rf_get_u64(in, p);
    uint64_t nrec = rf_get_u64(in, p);
    const size_t REC = 64;
    if (nrec > (uint64_t)1 << 30 || (size_t)nrec > total / REC) { cerr << "record filter: bad count\n"; exit(1); }
    size_t tail = (size_t)total - (size_t)nrec * REC;
    size_t need = 4 + 8 + 8 + (size_t)nrec * REC + tail;
    if (in.size() != need) { cerr << "record filter: size mismatch\n"; exit(1); }

    const uint8_t *base = in.data() + p;
    const uint8_t *col_id = base;
    const uint8_t *col_ts = col_id + nrec * 4;
    const uint8_t *col_val = col_ts + nrec * 4;
    const uint8_t *col_fl = col_val + nrec * 4;
    const uint8_t *col_pay = col_fl + nrec * 4;

    out.resize((size_t)total);
    uint32_t prev_id = 0, prev_ts = 0, prev_val = 0;
    for (size_t i = 0; i < nrec; ++i) {
        uint8_t *r = out.data() + i * REC;
        uint32_t id = prev_id + rf_rd32(col_id + i * 4);
        uint32_t ts = prev_ts + rf_rd32(col_ts + i * 4);
        uint32_t val = prev_val + rf_rd32(col_val + i * 4);
        uint32_t fl = rf_rd32(col_fl + i * 4);
        prev_id = id; prev_ts = ts; prev_val = val;
        rf_wr32(r + 0, id);
        rf_wr32(r + 4, ts);
        rf_wr32(r + 8, val);
        rf_wr32(r + 12, fl);
        memcpy(r + 16, col_pay + i * 48, 48);
    }
    if (tail) memcpy(out.data() + (size_t)nrec * REC, col_pay + (size_t)nrec * 48, tail);
}

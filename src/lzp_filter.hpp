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
namespace lzp_filter {
using namespace std;

static const uint32_t MIN_MATCH = 3;
static const uint32_t MAX_MATCH = 1u << 20;
static const uint32_t CTX = 4;
static const uint32_t HASH_BITS = 20;
static const uint32_t HASH_SIZE = 1u << HASH_BITS;

static const uint8_t TOK_DIRECT0 = 0xFD; // match length == MIN_MATCH
static const uint8_t TOK_DIRECT1 = 0xFE; // match length == MIN_MATCH + 1
static const uint8_t TOK_ESCAPE  = 0xFF;
static const uint8_t CODE_EXT    = 3;
static const int NUM_CODES       = 252;  // byte values 4..255

static uint8_t g_perm[NUM_CODES];
static int16_t g_inv[256];

static void init_maps() {
    static const uint8_t order[] = {
        32,101,116,97,111,105,110,115,114,108,100,60,62,47,99,109,
        117,119,112,102,103,61,34,104,98,121,118,107,120,106,113,122,
        46,44,45,40,41,58,59,39,63,33,91,93,123,125,95,43,42,38,37,
        36,35,64,92,124,96,126,94,10,9,13,
        48,49,50,51,52,53,54,55,56,57,
        65,66,67,68,69,70,71,72,73,74,75,76,77,78,79,80,81,82,83,84,
        85,86,87,88,89,90
    };

    bool used[256] = {};
    int k = 0;
    for (size_t i = 0; i < sizeof(order); ++i) {
        uint8_t b = order[i];
        if (b >= 4 && !used[b] && k < NUM_CODES) {
            used[b] = true;
            g_perm[k++] = b;
        }
    }
    for (int b = 4; b < 256 && k < NUM_CODES; ++b) {
        if (!used[b]) {
            used[b] = true;
            g_perm[k++] = (uint8_t)b;
        }
    }

    for (int i = 0; i < 256; ++i) g_inv[i] = -1;
    for (int i = 0; i < NUM_CODES; ++i) g_inv[g_perm[i]] = (int16_t)i;
}

static inline uint32_t hash_ctx(const uint8_t *p) {
    uint32_t x;
    memcpy(&x, p, sizeof(x));
    x ^= x >> 15;
    x *= 0x85EBCA6Bu;
    x ^= x >> 13;
    return x & (HASH_SIZE - 1);
}

static vector<uint8_t> read_all(const string &path) {
    ifstream f(path, ios::binary);
    if (!f) { cerr << "cannot open " << path << "\n"; exit(1); }
    return vector<uint8_t>((istreambuf_iterator<char>(f)),
                           istreambuf_iterator<char>());
}

static void write_all(const string &path, const vector<uint8_t> &v) {
    ofstream f(path, ios::binary);
    if (!f) { cerr << "cannot write " << path << "\n"; exit(1); }
    f.write(reinterpret_cast<const char*>(v.data()), (streamsize)v.size());
}

static inline void put_varint(vector<uint8_t> &o, uint32_t v) {
    while (v >= 128) {
        o.push_back((uint8_t)((v & 127) | 128));
        v >>= 7;
    }
    o.push_back((uint8_t)v);
}

static inline uint32_t get_varint(const vector<uint8_t> &b, size_t &p) {
    uint32_t v = 0;
    int shift = 0;
    while (true) {
        if (p >= b.size() || shift > 28) exit(1);
        uint8_t c = b[p++];
        v |= (uint32_t)(c & 127) << shift;
        if (!(c & 128)) break;
        shift += 7;
    }
    return v;
}

static void encode(const vector<uint8_t> &in, vector<uint8_t> &out) {
    init_maps();
    const size_t n = in.size();
    out.reserve(n);
    vector<uint32_t> tab(HASH_SIZE, 0);

    size_t i = 0;
    while (i < n) {
        int32_t pred = -1;
        if (i >= CTX) {
            uint32_t h = hash_ctx(&in[i - CTX]);
            uint32_t v = tab[h];
            if (v != 0) pred = (int32_t)(v - 1);
            tab[h] = (uint32_t)(i + 1);
        }

        size_t len = 0;
        if (pred >= 0) {
            while (len < MAX_MATCH &&
                   i + len < n &&
                   in[(size_t)pred + len] == in[i + len]) {
                ++len;
            }
        }

        if (len >= MIN_MATCH) {
            size_t start = i;

            if (len == MIN_MATCH) {
                out.push_back(TOK_DIRECT0);
            } else if (len == MIN_MATCH + 1) {
                out.push_back(TOK_DIRECT1);
            } else {
                uint32_t off = (uint32_t)(len - (MIN_MATCH + 2));
                out.push_back(TOK_ESCAPE);
                if (off < (uint32_t)NUM_CODES) {
                    out.push_back(g_perm[off]);
                } else {
                    out.push_back(CODE_EXT);
                    put_varint(out, off - (uint32_t)NUM_CODES);
                }
            }

            i += len;

            for (size_t p = start + 1; p < i; ++p) {
                if (p >= CTX) {
                    uint32_t h = hash_ctx(&in[p - CTX]);
                    tab[h] = (uint32_t)(p + 1);
                }
            }
        } else {
            uint8_t b = in[i++];
            if (b >= TOK_DIRECT0) {
                out.push_back(TOK_ESCAPE);
                out.push_back((uint8_t)(b - TOK_DIRECT0));
            } else {
                out.push_back(b);
            }
        }
    }
}

static void decode(const vector<uint8_t> &in, vector<uint8_t> &out) {
    init_maps();
    out.reserve(in.size() * 2 + 16);
    vector<uint32_t> tab(HASH_SIZE, 0);

    size_t p = 0;
    while (p < in.size()) {
        size_t pos = out.size();
        int32_t pred = -1;

        if (pos >= CTX) {
            uint32_t h = hash_ctx(&out[pos - CTX]);
            uint32_t v = tab[h];
            if (v != 0) pred = (int32_t)(v - 1);
            tab[h] = (uint32_t)(pos + 1);
        }

        uint8_t b = in[p++];

        if (b == TOK_ESCAPE) {
            if (p >= in.size()) exit(1);
            uint8_t c = in[p++];

            if (c <= 2) {
                out.push_back((uint8_t)(TOK_DIRECT0 + c));
                continue;
            }

            size_t len;
            if (c == CODE_EXT) {
                uint32_t extra = get_varint(in, p);
                len = (size_t)MIN_MATCH + 2 + (size_t)NUM_CODES + (size_t)extra;
            } else {
                int idx = g_inv[c];
                if (idx < 0) exit(1);
                len = (size_t)MIN_MATCH + 2 + (size_t)idx;
            }

            if (pred < 0 || (size_t)pred >= pos || len > ((size_t)1 << 32)) exit(1);

            size_t start = pos;
            for (size_t k = 0; k < len; ++k) {
                uint8_t v = out[(size_t)pred + k];
                out.push_back(v);
            }

            for (size_t q = start + 1; q < start + len; ++q) {
                if (q >= CTX) {
                    uint32_t h = hash_ctx(&out[q - CTX]);
                    tab[h] = (uint32_t)(q + 1);
                }
            }
        } else if (b == TOK_DIRECT0 || b == TOK_DIRECT1) {
            size_t len = (b == TOK_DIRECT0) ? MIN_MATCH : (MIN_MATCH + 1);
            if (pred < 0 || (size_t)pred >= pos) exit(1);

            size_t start = pos;
            for (size_t k = 0; k < len; ++k) {
                uint8_t v = out[(size_t)pred + k];
                out.push_back(v);
            }

            for (size_t q = start + 1; q < start + len; ++q) {
                if (q >= CTX) {
                    uint32_t h = hash_ctx(&out[q - CTX]);
                    tab[h] = (uint32_t)(q + 1);
                }
            }
        } else {
            out.push_back(b);
        }
    }
}

} // namespace lzp_filter
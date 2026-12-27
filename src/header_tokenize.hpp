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
#if defined(__AVX2__)
#include <immintrin.h>
#endif
namespace header_tokenize {
using namespace std;

// Reversible tokenizer for the repeated XML page-header grammar of wiki
// dumps. Long static runs (indentation, open/close tags, optional field
// transitions, page boundaries) become one byte after a rare escape byte.
// The variable field payloads stay untouched for the numeric/title passes.
static const uint8_t HT_ESC = 0xFB;
static const char* const kP[] = {
    "</text>\n    </revision>\n  </page>\n  <page>\n    <title>",          // 0
    "</text>\n    </revision>\n  </page>\n<page>\n    <title>",             // 1
    "<page>\n    <title>",                                                // 2
    "</text>\n    </revision>\n  </page>\n",                              // 3
    "</revision>\n  </page>\n",                                           // 4
    "</title>\n    <id>",                                                 // 5
    "</id>\n    <revision>\n      <id>",                                  // 6
    "</id>\n      <timestamp>",                                           // 7
    "</timestamp>\n      <contributor>\n        <username>",              // 8
    "</timestamp>\n      <contributor>\n        <ip>",                    // 9
    "</username>\n        <id>",                                          // 10
    "</ip>\n      </contributor>",                                        // 11
    "</id>\n      </contributor>",                                        // 12
    "</comment>\n      <text xml:space=\"preserve\">",                    // 13
    "</comment>\n      <text xml:space=\"preserve\" />",                  // 14
    "</contributor>\n      <minor />\n      <comment>",                   // 15
    "</contributor>\n      <minor />\n      <text xml:space=\"preserve\">",// 16
    "</contributor>\n      <comment>",                                    // 17
    "</contributor>\n      <text xml:space=\"preserve\">",                // 18
    "\n      <minor />",                                                 // 19
    "\n      <comment>",                                                 // 20
    "\n      <text xml:space=\"preserve\">",                             // 21
    "\n      <text xml:space=\"preserve\" />",                           // 22
    "\n      <restrictions>",                                            // 23
    "\n      <contributor>\n        <username>",                         // 24
    "\n      <contributor>\n        <ip>",                               // 25
    "\n  <page>\n    <title>",                                           // 26
};
static const int kNumP = (int)(sizeof(kP) / sizeof(kP[0]));

static const size_t* pat_lens() {
    static const size_t *lens = [] {
        static size_t l[kNumP];
        for (int i = 0; i < kNumP; ++i) l[i] = strlen(kP[i]);
        return l;
    }();
    return lens;
}

static inline int match_ids(const uint8_t* p, size_t n, const int* ids, int cnt, const size_t* lens) {
    for (int k = 0; k < cnt; ++k) {
        int id = ids[k];
        size_t l = lens[id];
        if (n >= l && memcmp(p, kP[id], l) == 0) return id;
    }
    return -1;
}

static inline int match_at(const uint8_t* p, size_t n, const size_t* lens) {
    uint8_t c0 = p[0];
    if (c0 == '<') {
        if (n < 2) return -1;
        if (p[1] == 'p') {
            static const int ids[] = {2};
            return match_ids(p, n, ids, 1, lens);
        }
        if (p[1] != '/' || n < 3) return -1;
        uint8_t c2 = p[2];
        if (c2 == 't') {
            if (n < 4) return -1;
            if (p[3] == 'e') {
                static const int ids[] = {0, 1, 3};
                return match_ids(p, n, ids, 3, lens);
            }
            if (p[3] == 'i') {
                if (n >= 5 && p[4] == 't') {
                    static const int ids[] = {5};
                    return match_ids(p, n, ids, 1, lens);
                }
                static const int ids[] = {8, 9};
                return match_ids(p, n, ids, 2, lens);
            }
            return -1;
        }
        if (c2 == 'i') {
            if (n < 4) return -1;
            if (p[3] == 'd') {
                static const int ids[] = {6, 7, 12};
                return match_ids(p, n, ids, 3, lens);
            }
            if (p[3] == 'p') {
                static const int ids[] = {11};
                return match_ids(p, n, ids, 1, lens);
            }
            return -1;
        }
        if (c2 == 'u') {
            static const int ids[] = {10};
            return match_ids(p, n, ids, 1, lens);
        }
        if (c2 == 'c') {
            if (n >= 5 && p[4] == 'm') {
                static const int ids[] = {13, 14};
                return match_ids(p, n, ids, 2, lens);
            }
            static const int ids[] = {15, 16, 17, 18};
            return match_ids(p, n, ids, 4, lens);
        }
        if (c2 == 'r') {
            static const int ids[] = {4};
            return match_ids(p, n, ids, 1, lens);
        }
        return -1;
    }
    if (c0 == '\n') {
        if (n < 4 || p[1] != ' ' || p[2] != ' ') return -1;
        if (p[3] == '<') {
            if (n >= 6 && p[4] == 'p' && p[5] == 'a') {
                static const int ids[] = {26};
                int id = match_ids(p, n, ids, 1, lens);
                if (id >= 0) return id;
            }
        }
        // "\n      <" (6 spaces then '<')
        if (n < 9 || p[3] != ' ' || p[4] != ' ' || p[5] != ' ' ||
            p[6] != ' ' || p[7] != '<') return -1;
        uint8_t c8 = p[8];
        if (c8 == 'm') {
            static const int ids[] = {19};
            return match_ids(p, n, ids, 1, lens);
        }
        if (c8 == 'c') {
            if (n >= 11 && p[9] == 'o' && p[10] == 'm') {
                static const int ids[] = {20};
                return match_ids(p, n, ids, 1, lens);
            }
            static const int ids[] = {24, 25};
            return match_ids(p, n, ids, 2, lens);
        }
        if (c8 == 't') {
            static const int ids[] = {21, 22};
            return match_ids(p, n, ids, 2, lens);
        }
        if (c8 == 'r') {
            static const int ids[] = {23};
            return match_ids(p, n, ids, 1, lens);
        }
    }
    return -1;
}

static inline size_t find_trigger(const uint8_t* p, size_t n) {
    size_t i = 0;
#if defined(__AVX2__)
    const __m256i vlt = _mm256_set1_epi8('<');
    const __m256i vnl = _mm256_set1_epi8('\n');
    const __m256i vesc = _mm256_set1_epi8((char)HT_ESC);
    for (; i + 32 <= n; i += 32) {
        const __m256i v = _mm256_loadu_si256(reinterpret_cast<const __m256i*>(p + i));
        __m256i m = _mm256_or_si256(_mm256_cmpeq_epi8(v, vlt), _mm256_cmpeq_epi8(v, vnl));
        m = _mm256_or_si256(m, _mm256_cmpeq_epi8(v, vesc));
        const unsigned mask = (unsigned)_mm256_movemask_epi8(m);
        if (mask) return i + (size_t)__builtin_ctz(mask);
    }
#endif
    for (; i < n; ++i) {
        uint8_t c = p[i];
        if (c == '<' || c == '\n' || c == HT_ESC) return i;
    }
    return n;
}

static void encode_append(const uint8_t* data, size_t n, vector<uint8_t> &out) {
    const size_t* lens = pat_lens();
    size_t i = 0;
    while (i < n) {
        size_t start = i;
        i += find_trigger(data + i, n - i);
        if (i > start) out.insert(out.end(), data + start, data + i);
        if (i >= n) break;
        uint8_t c = data[i];
        if (c == HT_ESC) {
            out.push_back(HT_ESC);
            out.push_back(0);
            ++i;
            continue;
        }
        int id = match_at(data + i, n - i, lens);
        if (id >= 0) {
            out.push_back(HT_ESC);
            out.push_back((uint8_t)(id + 1));
            i += lens[id];
        } else {
            out.push_back(c);
            ++i;
        }
    }
}

static bool encode(const vector<uint8_t> &in, vector<uint8_t> &out) {
    out.clear();
    out.reserve(in.size());
    encode_append(in.data(), in.size(), out);
    return true;
}

// In-place forward compression. Patterns are all >= 16 bytes, so a match
// creates ample write slack. Literal escape bytes are the only expansion;
// they normally fit in existing slack, and the rare no-slack case falls back
// to appending the untouched suffix out-of-place.
static bool encode_inplace(vector<uint8_t> &v) {
    const size_t n = v.size();
    if (n == 0) return true;
    uint8_t* data = v.data();
    const size_t* lens = pat_lens();
    size_t r = 0, w = 0, src_lit = 0;
    auto flush_lit = [&](size_t p) {
        if (p > src_lit) {
            size_t flen = p - src_lit;
            if (w != src_lit) memmove(data + w, data + src_lit, flen);
            w += flen;
            src_lit = p;
        }
    };
    auto fallback_esc = [&](size_t p) -> bool {
        vector<uint8_t> out;
        out.reserve(w + (n - p) + ((n - p) >> 4) + 64);
        out.insert(out.end(), data, data + w);
        encode_append(data + p, n - p, out);
        v.swap(out);
        return true;
    };
    auto handle_esc = [&](size_t p) -> int {
        flush_lit(p);
        if (w >= p) return 1;
        data[w] = HT_ESC;
        data[w + 1] = 0;
        w += 2;
        r = p + 1;
        src_lit = r;
        return 0;
    };
    auto handle_pat = [&](size_t p) {
        int id = match_at(data + p, n - p, lens);
        if (id >= 0) {
            flush_lit(p);
            data[w] = HT_ESC;
            data[w + 1] = (uint8_t)(id + 1);
            w += 2;
            r = p + lens[id];
            src_lit = r;
        } else {
            r = p + 1;
        }
    };
#if defined(__AVX2__)
    {
        const __m256i vlt = _mm256_set1_epi8('<');
        const __m256i vnl = _mm256_set1_epi8('\n');
        const __m256i vesc = _mm256_set1_epi8((char)HT_ESC);
        size_t base = 0;
        for (; base + 64 <= n; base += 64) {
            const __m256i a = _mm256_loadu_si256(reinterpret_cast<const __m256i*>(data + base));
            const __m256i b = _mm256_loadu_si256(reinterpret_cast<const __m256i*>(data + base + 32));
            __m256i ma = _mm256_or_si256(_mm256_cmpeq_epi8(a, vlt), _mm256_cmpeq_epi8(a, vnl));
            ma = _mm256_or_si256(ma, _mm256_cmpeq_epi8(a, vesc));
            __m256i mb = _mm256_or_si256(_mm256_cmpeq_epi8(b, vlt), _mm256_cmpeq_epi8(b, vnl));
            mb = _mm256_or_si256(mb, _mm256_cmpeq_epi8(b, vesc));
            uint64_t mask = (uint64_t)(uint32_t)_mm256_movemask_epi8(ma) |
                            ((uint64_t)(uint32_t)_mm256_movemask_epi8(mb) << 32);
            while (mask) {
                unsigned bit = (unsigned)__builtin_ctzll(mask);
                mask &= mask - 1;
                size_t p = base + bit;
                if (p < r) continue;
                r = p;
                if (data[p] == HT_ESC) {
                    if (handle_esc(p)) return fallback_esc(p);
                } else {
                    handle_pat(p);
                }
            }
        }
    }
#endif
    while (r < n) {
        size_t p = r;
        while (p < n) {
            uint8_t c = data[p];
            if (c == '<' || c == '\n' || c == HT_ESC) break;
            ++p;
        }
        if (p >= n) break;
        r = p;
        if (data[p] == HT_ESC) {
            if (handle_esc(p)) return fallback_esc(p);
        } else {
            handle_pat(p);
        }
    }
    if (n > src_lit) flush_lit(n);
    v.resize(w);
    return true;
}

static bool decode(const vector<uint8_t> &in, vector<uint8_t> &out) {
    out.clear();
    out.reserve(in.size() + (in.size() >> 3) + 512);
    const uint8_t* data = in.data();
    const size_t n = in.size();
    const size_t* lens = pat_lens();
    size_t i = 0;
    while (i < n) {
        const uint8_t* q = (const uint8_t*)memchr(data + i, HT_ESC, n - i);
        if (!q) {
            out.insert(out.end(), data + i, data + n);
            break;
        }
        size_t pos = (size_t)(q - data);
        if (pos > i) out.insert(out.end(), data + i, data + pos);
        if (pos + 1 >= n) return false;
        uint8_t id = data[pos + 1];
        if (id == 0) {
            out.push_back(HT_ESC);
        } else if (id <= kNumP) {
            const char* p = kP[id - 1];
            out.insert(out.end(), p, p + lens[id - 1]);
        } else {
            return false;
        }
        i = pos + 2;
    }
    return true;
}

} // namespace header_tokenize

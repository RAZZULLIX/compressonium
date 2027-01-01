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
#include "wiki_title_echo.hpp"
namespace wiki_word_echo {
using namespace std;
static const uint8_t ESC = 0xFF;
static const uint8_t WM_BASE = 0x08;

static const char* TAG_OPEN = "<title>";
static const char* TAG_CLOSE = "</title>";
static const size_t TAG_OPEN_LEN = 7;
static const size_t TAG_CLOSE_LEN = 8;

struct WordPat {
    vector<uint8_t> data;
    vector<uint32_t> offs, lens;
    vector<uint8_t> tmp;
    void clear() { data.clear(); offs.clear(); lens.clear(); }
    size_t size() const { return offs.size(); }
    const uint8_t* ptr(size_t i) const { return data.data() + offs[i]; }
    size_t len(size_t i) const { return lens[i]; }
    bool has(const uint8_t* w, size_t wl) const {
        for (size_t i = 0; i < offs.size(); ++i) {
            if (lens[i] == wl && memcmp(data.data() + offs[i], w, wl) == 0) return true;
        }
        return false;
    }
    void push(const uint8_t* w, size_t wl) {
        if (offs.size() >= 22) return;
        offs.push_back((uint32_t)data.size());
        lens.push_back((uint32_t)wl);
        data.insert(data.end(), w, w + wl);
    }
};

static inline bool is_alpha(uint8_t c) {
    return (c >= 'A' && c <= 'Z') || (c >= 'a' && c <= 'z');
}

struct WordScan {
    uint8_t sp[256];
    uint32_t p4s[22];
    int np4 = 0;
#if defined(__AVX2__)
    __m256i vp4[22];
#endif
    void reset() {
        memset(sp, 0, sizeof(sp));
        np4 = 0;
        add('<');
        add(ESC);
        add4_lit("<tit");
    }
    void add(uint8_t c) { sp[c] = 1; }
    void add4(uint32_t v) {
        for (int k = 0; k < np4; ++k) if (p4s[k] == v) return;
        if (np4 < 22) p4s[np4++] = v;
    }
    void add4_lit(const char* s) {
        uint32_t v;
        memcpy(&v, s, 4);
        add4(v);
    }
    void add_pat(const uint8_t* pat, size_t len) {
        if (len == 0) return;
        add(pat[0]);
        if (len < 4) return;
        uint8_t b[4];
        for (int k = 0; k < 4; ++k) {
            uint8_t c = pat[k];
            if (c >= 'A' && c <= 'Z') c = (uint8_t)(c - 'A' + 'a');
            b[k] = c;
        }
        uint32_t v;
        memcpy(&v, b, 4);
        add4(v);
    }
    void finalize() {
#if defined(__AVX2__)
        for (int k = 0; k < np4; ++k) vp4[k] = _mm256_set1_epi32((int)p4s[k]);
#endif
    }
    size_t scan(const uint8_t* p, size_t n) const {
        size_t i = 0;
#if defined(__AVX2__)
        const __m256i vlow = _mm256_set1_epi8(0x20);
        for (; i + 35 <= n; i += 32) {
            const __m256i a0 = _mm256_or_si256(_mm256_loadu_si256(reinterpret_cast<const __m256i*>(p + i)), vlow);
            const __m256i a1 = _mm256_or_si256(_mm256_loadu_si256(reinterpret_cast<const __m256i*>(p + i + 1)), vlow);
            const __m256i a2 = _mm256_or_si256(_mm256_loadu_si256(reinterpret_cast<const __m256i*>(p + i + 2)), vlow);
            const __m256i a3 = _mm256_or_si256(_mm256_loadu_si256(reinterpret_cast<const __m256i*>(p + i + 3)), vlow);
            __m256i acc0 = _mm256_setzero_si256();
            __m256i acc1 = _mm256_setzero_si256();
            __m256i acc2 = _mm256_setzero_si256();
            __m256i acc3 = _mm256_setzero_si256();
            for (int k = 0; k < np4; ++k) {
                const __m256i vp = vp4[k];
                acc0 = _mm256_or_si256(acc0, _mm256_cmpeq_epi32(a0, vp));
                acc1 = _mm256_or_si256(acc1, _mm256_cmpeq_epi32(a1, vp));
                acc2 = _mm256_or_si256(acc2, _mm256_cmpeq_epi32(a2, vp));
                acc3 = _mm256_or_si256(acc3, _mm256_cmpeq_epi32(a3, vp));
            }
            __m256i any = _mm256_or_si256(_mm256_or_si256(acc0, acc1), _mm256_or_si256(acc2, acc3));
            if (_mm256_testz_si256(any, any)) continue;
            unsigned m = 0;
            m |= ((unsigned)_mm256_movemask_epi8(acc0) & 0x11111111u);
            m |= ((unsigned)_mm256_movemask_epi8(acc1) & 0x11111111u) << 1;
            m |= ((unsigned)_mm256_movemask_epi8(acc2) & 0x11111111u) << 2;
            m |= ((unsigned)_mm256_movemask_epi8(acc3) & 0x11111111u) << 3;
            if (m) return i + (size_t)__builtin_ctz(m);
        }
#endif
        for (; i < n; ++i) if (sp[p[i]]) return i;
        return n;
    }
};

static inline void compute_words_v1(const vector<uint8_t>& title, WordPat& p) {
    p.clear();
    size_t n = title.size();
    size_t st = 0;
    for (size_t i = 0; i <= n; ++i) {
        bool alpha = i < n && is_alpha(title[i]);
        if (!alpha) {
            size_t len = i - st;
            if (len >= 4 && p.size() < 22) {
                const uint8_t* w = title.data() + st;
                if (!p.has(w, len)) p.push(w, len);
                bool up = false;
                for (size_t k = 0; k < len; ++k) if (w[k] >= 'A' && w[k] <= 'Z') { up = true; break; }
                if (up && p.size() < 22) {
                    p.tmp.resize(len);
                    for (size_t k = 0; k < len; ++k) {
                        uint8_t c = w[k];
                        if (c >= 'A' && c <= 'Z') c = (uint8_t)(c - 'A' + 'a');
                        p.tmp[k] = c;
                    }
                    if (!p.has(p.tmp.data(), len)) p.push(p.tmp.data(), len);
                }
            }
            st = i + 1;
        }
    }
}

static inline void compute_words_v2(const vector<uint8_t>& title, WordPat& p) {
    p.clear();
    size_t n = title.size();
    size_t st = 0;
    for (size_t i = 0; i <= n; ++i) {
        bool alpha = i < n && is_alpha(title[i]);
        if (!alpha) {
            size_t len = i - st;
            if (len >= 4 && p.size() < 22) {
                const uint8_t* w = title.data() + st;
                auto addv = [&](const uint8_t* s, size_t l) {
                    if (p.size() < 22 && !p.has(s, l)) p.push(s, l);
                };
                addv(w, len);
                p.tmp.resize(len);
                for (size_t k = 0; k < len; ++k) {
                    uint8_t c = w[k];
                    if (c >= 'A' && c <= 'Z') c = (uint8_t)(c - 'A' + 'a');
                    p.tmp[k] = c;
                }
                addv(p.tmp.data(), len);
                for (size_t k = 0; k < len; ++k) {
                    uint8_t c;
                    if (k == 0) {
                        c = w[k];
                        if (c >= 'a' && c <= 'z') c = (uint8_t)(c - 'a' + 'A');
                    } else {
                        c = w[k];
                        if (c >= 'A' && c <= 'Z') c = (uint8_t)(c - 'A' + 'a');
                    }
                    p.tmp[k] = c;
                }
                addv(p.tmp.data(), len);
                for (size_t k = 0; k < len; ++k) {
                    uint8_t c = w[k];
                    if (c >= 'a' && c <= 'z') c = (uint8_t)(c - 'a' + 'A');
                    p.tmp[k] = c;
                }
                addv(p.tmp.data(), len);
            }
            st = i + 1;
        }
    }
}

static void encode(const vector<uint8_t> &in, vector<uint8_t> &out) {
    out.clear();
    out.reserve(in.size());
    const uint8_t* data = in.data();
    size_t n = in.size();
    vector<uint8_t> title;
    WordPat pat;
    bool in_title = false;
    WordScan ws;
    uint32_t pmask[256];
    memset(pmask, 0, sizeof(pmask));
    ws.reset();
    ws.finalize();
    size_t i = 0, lit = 0;
    while (i < n) {
        if (in_title) {
            size_t start = i;
            i += wiki_title_echo::scan2(data + i, n - i);
            if (i > start) {
                title.insert(title.end(), data + start, data + i);
            }
            if (i >= n) break;
            if (data[i] == '<') {
                if (i + TAG_CLOSE_LEN <= n && memcmp(data + i, TAG_CLOSE, TAG_CLOSE_LEN) == 0) {
                    i += TAG_CLOSE_LEN;
                    in_title = false;
                    compute_words_v2(title, pat);
                    memset(pmask, 0, sizeof(pmask));
                    ws.reset();
                    for (size_t pi = 0; pi < pat.size(); ++pi) {
                        ws.add_pat(pat.ptr(pi), pat.len(pi));
                        pmask[pat.ptr(pi)[0]] |= (uint32_t(1) << pi);
                    }
                    ws.finalize();
                } else {
                    title.push_back('<'); ++i;
                }
            } else {
                title.push_back(ESC); ++i;
                if (i < n) { title.push_back(data[i]); ++i; }
            }
            continue;
        }
        i += ws.scan(data + i, n - i);
        if (i >= n) break;
        if (data[i] == '<') {
            if (i + TAG_OPEN_LEN <= n && memcmp(data + i, TAG_OPEN, TAG_OPEN_LEN) == 0) {
                i += TAG_OPEN_LEN;
                in_title = true;
                title.clear();
                continue;
            }
            ++i; continue;
        }
        if (data[i] == ESC) {
            ++i;
            if (i < n) ++i;
            continue;
        }
        bool matched = false;
        uint32_t msk = pmask[data[i]];
        while (msk) {
            size_t pi = (size_t)__builtin_ctz(msk);
            msk &= msk - 1;
            size_t plen = pat.len(pi);
            const uint8_t* pp = pat.ptr(pi);
            if (i + plen <= n && memcmp(data + i, pp, plen) == 0) {
                if (i > lit) out.insert(out.end(), data + lit, data + i);
                out.push_back(ESC);
                out.push_back((uint8_t)(WM_BASE + pi));
                i += plen;
                lit = i;
                matched = true;
                break;
            }
        }
        if (!matched) { ++i; }
    }
    if (n > lit) out.insert(out.end(), data + lit, data + n);
}

struct WordDecodeScan {
    int np = 0;
#if defined(__AVX2__)
    __m256i vff, vlo, vmaxoff, vlt;
    WordDecodeScan() {
        vff = _mm256_set1_epi8((char)ESC);
        vlo = _mm256_set1_epi8((char)WM_BASE);
        vmaxoff = _mm256_set1_epi8((char)-1);
        vlt = _mm256_set1_epi8('<');
    }
#endif
    void set_np(int n) {
        np = n;
#if defined(__AVX2__)
        vmaxoff = _mm256_set1_epi8((char)(n > 0 ? n - 1 : 0));
#endif
    }
    size_t scan_outside(const uint8_t* p, size_t n) const {
        size_t i = 0;
#if defined(__AVX2__)
        auto marker_mask = [&](const __m256i& a0, const __m256i& a1) -> unsigned {
            unsigned m = (unsigned)_mm256_movemask_epi8(_mm256_cmpeq_epi8(a0, vlt));
            if (np > 0) {
                __m256i x = _mm256_sub_epi8(a1, vlo);
                __m256i inr = _mm256_cmpeq_epi8(_mm256_min_epu8(x, vmaxoff), x);
                __m256i mff = _mm256_and_si256(_mm256_cmpeq_epi8(a0, vff), inr);
                m |= (unsigned)_mm256_movemask_epi8(mff);
            }
            return m;
        };
        auto escaped_pair_second = [&](size_t pos) -> bool {
            size_t k = pos;
            bool odd = false;
            while (k > 0 && p[k - 1] == ESC) { odd = !odd; --k; }
            return odd;
        };
        auto consume = [&](size_t base, unsigned m, size_t& out) -> bool {
            while (m) {
                int off = __builtin_ctz(m);
                size_t pos = base + (size_t)off;
                if (p[pos] == '<') {
                    if (pos + TAG_OPEN_LEN <= n && memcmp(p + pos, TAG_OPEN, TAG_OPEN_LEN) == 0) { out = pos; return true; }
                    m &= m - 1;
                } else if (escaped_pair_second(pos)) {
                    m &= m - 1;
                } else {
                    out = pos; return true;
                }
            }
            return false;
        };
        for (; i + 65 <= n; i += 64) {
            const __m256i a0 = _mm256_loadu_si256(reinterpret_cast<const __m256i*>(p + i));
            const __m256i a1 = _mm256_loadu_si256(reinterpret_cast<const __m256i*>(p + i + 1));
            const __m256i b0 = _mm256_loadu_si256(reinterpret_cast<const __m256i*>(p + i + 32));
            const __m256i b1 = _mm256_loadu_si256(reinterpret_cast<const __m256i*>(p + i + 33));
            unsigned m0 = marker_mask(a0, a1);
            if (m0) {
                size_t pos;
                if (consume(i, m0, pos)) return pos;
                m0 = 0;
            }
            unsigned m1 = marker_mask(b0, b1);
            if (m1) {
                size_t pos;
                if (consume(i + 32, m1, pos)) return pos;
            }
        }
        for (; i + 33 <= n; i += 32) {
            const __m256i a0 = _mm256_loadu_si256(reinterpret_cast<const __m256i*>(p + i));
            const __m256i a1 = _mm256_loadu_si256(reinterpret_cast<const __m256i*>(p + i + 1));
            unsigned m = marker_mask(a0, a1);
            if (m) {
                size_t pos;
                if (consume(i, m, pos)) return pos;
            }
        }
#endif
        while (i < n) {
            if (p[i] == '<') {
                if (i + TAG_OPEN_LEN <= n && memcmp(p + i, TAG_OPEN, TAG_OPEN_LEN) == 0) return i;
                ++i;
            } else if (p[i] == ESC && i + 1 < n) {
                if (p[i + 1] == ESC) { i += 2; continue; }
                if (np > 0 && (uint8_t)(p[i + 1] - WM_BASE) < (uint8_t)np) return i;
                ++i;
            } else {
                ++i;
            }
        }
        return n;
    }
};

template <bool V2>
static void decode_impl(const vector<uint8_t> &in, vector<uint8_t> &out) {
    out.clear();
    out.reserve(in.size() + (in.size() >> 3) + 512);
    const uint8_t* data = in.data();
    size_t n = in.size();
    vector<uint8_t> title;
    WordPat pat;
    WordDecodeScan ds;
    bool in_title = false;
    size_t i = 0;
    while (i < n) {
        if (in_title) {
            size_t start = i;
            i += wiki_title_echo::scan2(data + i, n - i);
            if (i > start) {
                title.insert(title.end(), data + start, data + i);
                out.insert(out.end(), data + start, data + i);
            }
            if (i >= n) break;
            if (data[i] == '<') {
                if (i + TAG_CLOSE_LEN <= n && memcmp(data + i, TAG_CLOSE, TAG_CLOSE_LEN) == 0) {
                    out.insert(out.end(), data + i, data + i + TAG_CLOSE_LEN);
                    i += TAG_CLOSE_LEN;
                    in_title = false;
                    if constexpr (V2) compute_words_v2(title, pat);
                    else compute_words_v1(title, pat);
                    ds.set_np((int)pat.size());
                } else {
                    title.push_back('<'); out.push_back('<'); ++i;
                }
            } else {
                out.push_back(ESC); title.push_back(ESC); ++i;
                if (i < n) { out.push_back(data[i]); title.push_back(data[i]); ++i; }
            }
            continue;
        }
        size_t start = i;
        i += ds.scan_outside(data + i, n - i);
        if (i > start) out.insert(out.end(), data + start, data + i);
        if (i >= n) break;
        if (data[i] == '<') {
            out.insert(out.end(), data + i, data + i + TAG_OPEN_LEN);
            i += TAG_OPEN_LEN;
            in_title = true;
            title.clear();
            continue;
        }
        uint8_t m = data[i + 1];
        size_t idx = (size_t)(m - WM_BASE);
        const uint8_t* pp = pat.ptr(idx);
        out.insert(out.end(), pp, pp + pat.len(idx));
        i += 2;
    }
}

static void decode_v1(const vector<uint8_t> &in, vector<uint8_t> &out) {
    decode_impl<false>(in, out);
}
static void decode_v2(const vector<uint8_t> &in, vector<uint8_t> &out) {
    decode_impl<true>(in, out);
}

} // namespace wiki_word_echo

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
namespace wiki_title_echo {
using namespace std;

// Transform:
// Scan for "<title>" ... "</title>" pages. Remember most recent title bytes T.
// Also lowercase variant L.
// In body lines (outside title region), replace occurrences of T (longest) then L,
// with escape markers:
//   0xFF 0x00 = T
//   0xFF 0x01 = L
// Literal 0xFF bytes escaped as 0xFF 0xFF.
// Since 0xFF rarely appears in XML text, cost is low.
//
// We must be careful: decoder must track titles as it scans. But titles are
// consumed before body, and decoder reconstructs titles from literal bytes
// (we never replace inside <title>...</title> region). So decoder can parse
// the same way and maintain T,L.
//
// Extended encoder also emits space->underscore variants (0xFF 0x02, 0xFF 0x03).

static const uint8_t ESC = 0xFF;
static const uint8_t M_T = 0x00;
static const uint8_t M_L = 0x01;
static const uint8_t M_U = 0x02;
static const uint8_t M_UL = 0x03;
static const uint8_t M_BASE = 0x04;
static const uint8_t M_BASE_L = 0x05;
static const uint8_t M_BASE_U = 0x06;
static const uint8_t M_BASE_UL = 0x07;
static const uint8_t M_ESC = 0xFF;

static const char TAG_OPEN[] = "<title>";
static const char TAG_CLOSE[] = "</title>";
static const size_t TAG_OPEN_LEN = 7;
static const size_t TAG_CLOSE_LEN = 8;

#if defined(__AVX2__)
static const __m256i TITLE_SCAN_V_LT = _mm256_set1_epi8('<');
static const __m256i TITLE_SCAN_V_ESC = _mm256_set1_epi8((char)ESC);
#endif
static inline size_t scan_tag_or_esc(const uint8_t* p, size_t n) {
    size_t i = 0;
#if defined(__AVX2__)
    for (; i + 32 <= n; i += 32) {
        const __m256i v = _mm256_loadu_si256(reinterpret_cast<const __m256i*>(p + i));
        unsigned m = (unsigned)_mm256_movemask_epi8(_mm256_cmpeq_epi8(v, TITLE_SCAN_V_LT));
        m |= (unsigned)_mm256_movemask_epi8(_mm256_cmpeq_epi8(v, TITLE_SCAN_V_ESC));
        while (m) {
            int off = __builtin_ctz(m);
            size_t pos = i + (size_t)off;
            if (p[pos] == '<') {
                if (pos + TAG_OPEN_LEN <= n && memcmp(p + pos, TAG_OPEN, TAG_OPEN_LEN) == 0) return pos;
                m &= m - 1;
            } else {
                return pos;
            }
        }
    }
#endif
    for (; i < n; ++i) {
        if (p[i] == '<') {
            if (i + TAG_OPEN_LEN <= n && memcmp(p + i, TAG_OPEN, TAG_OPEN_LEN) == 0) return i;
        } else if (p[i] == ESC) {
            return i;
        }
    }
    return n;
}

static inline size_t scan2(const uint8_t* p, size_t n) {
    size_t i = 0;
#if defined(__AVX2__)
    for (; i + 32 <= n; i += 32) {
        const __m256i v = _mm256_loadu_si256(reinterpret_cast<const __m256i*>(p + i));
        const __m256i m = _mm256_or_si256(_mm256_cmpeq_epi8(v, TITLE_SCAN_V_LT), _mm256_cmpeq_epi8(v, TITLE_SCAN_V_ESC));
        const unsigned mask = (unsigned)_mm256_movemask_epi8(m);
        if (mask) return i + (size_t)__builtin_ctz(mask);
    }
#endif
    for (; i < n; ++i) {
        uint8_t c = p[i];
        if (c == '<' || c == ESC) return i;
    }
    return n;
}

static inline size_t scan4(const uint8_t* p, size_t n, uint8_t a, uint8_t b, uint8_t c, uint8_t d) {
    size_t i = 0;
#if defined(__AVX2__)
    const __m256i va = _mm256_set1_epi8((char)a);
    const __m256i vb = _mm256_set1_epi8((char)b);
    const __m256i vc = _mm256_set1_epi8((char)c);
    const __m256i vd = _mm256_set1_epi8((char)d);
    for (; i + 32 <= n; i += 32) {
        const __m256i v = _mm256_loadu_si256(reinterpret_cast<const __m256i*>(p + i));
        __m256i m = _mm256_or_si256(_mm256_cmpeq_epi8(v, va), _mm256_cmpeq_epi8(v, vb));
        m = _mm256_or_si256(m, _mm256_cmpeq_epi8(v, vc));
        m = _mm256_or_si256(m, _mm256_cmpeq_epi8(v, vd));
        const unsigned mask = (unsigned)_mm256_movemask_epi8(m);
        if (mask) return i + (size_t)__builtin_ctz(mask);
    }
#endif
    for (; i < n; ++i) {
        uint8_t x = p[i];
        if (x == a || x == b || x == c || x == d) return i;
    }
    return n;
}

static inline bool match_at(const uint8_t* p, const uint8_t* pat, size_t len) {
    if (len == 1) return p[0] == pat[0];
    if (p[0] != pat[0] || p[1] != pat[1]) return false;
    return memcmp(p + 2, pat + 2, len - 2) == 0;
}

struct TitleScan {
    bool use_p4 = true;
    int np4 = 0;
    uint32_t p4s[10];
#if defined(__AVX2__)
    __m256i vp4[10];
    __m256i vesc;
#endif
    void reset() { use_p4 = true; np4 = 0; }
    void add4(uint32_t v) {
        for (int k = 0; k < np4; ++k) if (p4s[k] == v) return;
        if (np4 < 10) p4s[np4++] = v;
    }
    void add_active(const vector<uint8_t>& pat, uint8_t e1, uint8_t e2) {
        if (pat.empty()) return;
        uint8_t f = pat[0];
        if (f != e1 && f != e2) return;
        if (pat.size() < 4) { use_p4 = false; return; }
        uint32_t v;
        memcpy(&v, pat.data(), 4);
        add4(v);
    }
    void finalize() {
#if defined(__AVX2__)
        for (int k = 0; k < np4; ++k) vp4[k] = _mm256_set1_epi32((int)p4s[k]);
        vesc = _mm256_set1_epi8((char)ESC);
#endif
    }
    size_t scan(const uint8_t* p, size_t n) const {
        size_t i = 0;
#if defined(__AVX2__)
        for (; i + 35 <= n; i += 32) {
            const __m256i a0 = _mm256_loadu_si256(reinterpret_cast<const __m256i*>(p + i));
            const __m256i a1 = _mm256_loadu_si256(reinterpret_cast<const __m256i*>(p + i + 1));
            const __m256i a2 = _mm256_loadu_si256(reinterpret_cast<const __m256i*>(p + i + 2));
            const __m256i a3 = _mm256_loadu_si256(reinterpret_cast<const __m256i*>(p + i + 3));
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
            const __m256i escm = _mm256_cmpeq_epi8(a0, vesc);
            __m256i any = _mm256_or_si256(_mm256_or_si256(acc0, acc1), _mm256_or_si256(acc2, acc3));
            any = _mm256_or_si256(any, escm);
            if (_mm256_testz_si256(any, any)) continue;
            unsigned m = (unsigned)_mm256_movemask_epi8(escm);
            m |= ((unsigned)_mm256_movemask_epi8(acc0) & 0x11111111u);
            m |= ((unsigned)_mm256_movemask_epi8(acc1) & 0x11111111u) << 1;
            m |= ((unsigned)_mm256_movemask_epi8(acc2) & 0x11111111u) << 2;
            m |= ((unsigned)_mm256_movemask_epi8(acc3) & 0x11111111u) << 3;
            if (m) return i + (size_t)__builtin_ctz(m);
        }
#endif
        for (; i + 4 <= n; ++i) {
            if (p[i] == ESC) return i;
            uint32_t v;
            memcpy(&v, p + i, 4);
            for (int k = 0; k < np4; ++k) if (p4s[k] == v) return i;
        }
        for (; i < n; ++i) if (p[i] == ESC) return i;
        return n;
    }
};

static inline size_t title_base_cut(const vector<uint8_t>& t) {
    static const size_t minc = 2;
    size_t n = t.size();
    if (n < minc + 2) return string::npos;
    for (size_t i = minc; i + 1 < n; ++i) {
        if (t[i] == ' ' && t[i+1] == '(') return i;
        if (t[i] == ',' && t[i+1] == ' ') return i;
    }
    return string::npos;
}

template <bool EXT>
static void encode_impl(const vector<uint8_t> &in, vector<uint8_t> &out) {
    out.clear();
    if (out.capacity() < in.size()) out.reserve(in.size() + in.size() / 8 + 16);

    const uint8_t* data = in.data();
    size_t n = in.size();

    vector<uint8_t> title;      // current title bytes (exact)
    vector<uint8_t> lower_t;    // lowercase variant
    vector<uint8_t> under_t;    // space-to-underscore variant
    vector<uint8_t> under_lower;
    vector<uint8_t> base_t, base_lower, base_under, base_under_lower;
    bool in_title = false;
    bool have_title = false;
    bool same_case = false;
    bool have_under = false;
    bool have_under_lower = false;
    bool have_base = false, have_base_lower = false;
    bool have_base_under = false, have_base_under_lower = false;

    TitleScan ts;
    ts.reset();
    {
        uint32_t tagp;
        memcpy(&tagp, "<tit", 4);
        ts.add4(tagp);
    }
    ts.finalize();
    size_t i = 0, lit = 0;
    while (i < n) {
        if (in_title) {
            size_t start = i;
            i += scan2(data + i, n - i);
            if (i > start) {
                title.insert(title.end(), data + start, data + i);
            }
            if (i >= n) break;
            if (data[i] == '<') {
                if (i + TAG_CLOSE_LEN <= n &&
                    memcmp(data + i, TAG_CLOSE, TAG_CLOSE_LEN) == 0) {
                    i += TAG_CLOSE_LEN;
                    in_title = false;
                    lower_t = title;
                    for (auto &c : lower_t) if (c >= 'A' && c <= 'Z') c = c - 'A' + 'a';
                    have_title = !title.empty();
                    same_case = have_title && (lower_t == title);
                    if constexpr (EXT) {
                        under_t = title;
                        for (auto &c : under_t) if (c == ' ') c = '_';
                        under_lower = lower_t;
                        for (auto &c : under_lower) if (c == ' ') c = '_';
                        have_under = have_title && (under_t != title) && (under_t != lower_t);
                        have_under_lower = have_title && (under_lower != title) &&
                                           (under_lower != lower_t) && (under_lower != under_t);
                        size_t cut = title_base_cut(title);
                        have_base = have_base_lower = have_base_under = have_base_under_lower = false;
                        if (cut != string::npos) {
                            base_t.assign(title.begin(), title.begin() + (ptrdiff_t)cut);
                            base_lower = base_t;
                            for (auto &c : base_lower) if (c >= 'A' && c <= 'Z') c = c - 'A' + 'a';
                            base_under = base_t;
                            for (auto &c : base_under) if (c == ' ') c = '_';
                            base_under_lower = base_lower;
                            for (auto &c : base_under_lower) if (c == ' ') c = '_';
                            have_base = !base_t.empty();
                            have_base_lower = have_base && (base_lower != base_t);
                            have_base_under = have_base && (base_under != base_t) && (base_under != base_lower);
                            have_base_under_lower = have_base && (base_under_lower != base_t) &&
                                                    (base_under_lower != base_lower) &&
                                                    (base_under_lower != base_under);
                        }
                    } else {
                        have_under = false;
                        have_under_lower = false;
                        have_base = have_base_lower = have_base_under = have_base_under_lower = false;
                    }
                    ts.reset();
                    {
                        uint32_t tagp;
                        memcpy(&tagp, "<tit", 4);
                        ts.add4(tagp);
                    }
                    if (have_title) {
                        uint8_t e1 = title[0], e2 = lower_t.empty() ? title[0] : lower_t[0];
                        ts.add_active(title, e1, e2);
                        if (!same_case) ts.add_active(lower_t, e1, e2);
                        if constexpr (EXT) {
                            if (have_under) ts.add_active(under_t, e1, e2);
                            if (have_under_lower) ts.add_active(under_lower, e1, e2);
                            if (have_base) ts.add_active(base_t, e1, e2);
                            if (have_base_lower) ts.add_active(base_lower, e1, e2);
                            if (have_base_under) ts.add_active(base_under, e1, e2);
                            if (have_base_under_lower) ts.add_active(base_under_lower, e1, e2);
                        }
                    }
                    ts.finalize();
                } else {
                    title.push_back('<');
                    ++i;
                }
            } else {
                title.push_back(ESC);
                if (i > lit) out.insert(out.end(), data + lit, data + i);
                out.push_back(ESC);
                out.push_back(M_ESC);
                ++i;
                lit = i;
            }
            continue;
        }

        // Outside title: scan ordinary bytes in bulk until a possible event.
        if (ts.use_p4) {
            i += ts.scan(data + i, n - i);
        } else if (have_title) {
            i += scan4(data + i, n - i, ESC, '<', title[0], lower_t[0]);
        } else {
            i += scan2(data + i, n - i);
        }
        if (i >= n) break;

        // Check for title open tag when not in title.
        if (data[i] == '<' && i + TAG_OPEN_LEN <= n &&
            memcmp(data + i, TAG_OPEN, TAG_OPEN_LEN) == 0) {
            i += TAG_OPEN_LEN;
            in_title = true;
            title.clear();
            continue;
        }

        if (have_title) {
            size_t tl = title.size();
            if (i + tl <= n) {
                if (data[i] == title[0] && match_at(data + i, title.data(), tl)) {
                    if (i > lit) out.insert(out.end(), data + lit, data + i);
                    out.push_back(ESC);
                    out.push_back(M_T);
                    i += tl;
                    lit = i;
                    continue;
                }
                if (!same_case && data[i] == lower_t[0] && match_at(data + i, lower_t.data(), tl)) {
                    if (i > lit) out.insert(out.end(), data + lit, data + i);
                    out.push_back(ESC);
                    out.push_back(M_L);
                    i += tl;
                    lit = i;
                    continue;
                }
                if constexpr (EXT) {
                    if (have_under && data[i] == under_t[0] && match_at(data + i, under_t.data(), tl)) {
                        if (i > lit) out.insert(out.end(), data + lit, data + i);
                        out.push_back(ESC);
                        out.push_back(M_U);
                        i += tl;
                        lit = i;
                        continue;
                    }
                    if (have_under_lower && data[i] == under_lower[0] && match_at(data + i, under_lower.data(), tl)) {
                        if (i > lit) out.insert(out.end(), data + lit, data + i);
                        out.push_back(ESC);
                        out.push_back(M_UL);
                        i += tl;
                        lit = i;
                        continue;
                    }
                    if (have_base) {
                        size_t bl = base_t.size();
                        if (data[i] == base_t[0] && match_at(data + i, base_t.data(), bl)) {
                            if (i > lit) out.insert(out.end(), data + lit, data + i);
                            out.push_back(ESC); out.push_back(M_BASE); i += bl; lit = i; continue;
                        }
                        if (have_base_lower && data[i] == base_lower[0] && match_at(data + i, base_lower.data(), bl)) {
                            if (i > lit) out.insert(out.end(), data + lit, data + i);
                            out.push_back(ESC); out.push_back(M_BASE_L); i += bl; lit = i; continue;
                        }
                        if (have_base_under && data[i] == base_under[0] && match_at(data + i, base_under.data(), bl)) {
                            if (i > lit) out.insert(out.end(), data + lit, data + i);
                            out.push_back(ESC); out.push_back(M_BASE_U); i += bl; lit = i; continue;
                        }
                        if (have_base_under_lower && data[i] == base_under_lower[0] && match_at(data + i, base_under_lower.data(), bl)) {
                            if (i > lit) out.insert(out.end(), data + lit, data + i);
                            out.push_back(ESC); out.push_back(M_BASE_UL); i += bl; lit = i; continue;
                        }
                    }
                }
            }
        }

        uint8_t c = data[i];
        if (c == ESC) {
            if (i > lit) out.insert(out.end(), data + lit, data + i);
            out.push_back(ESC); out.push_back(M_ESC);
            ++i;
            lit = i;
        } else {
            ++i;
        }
    }
    if (n > lit) out.insert(out.end(), data + lit, data + n);
}

static void encode(const vector<uint8_t> &in, vector<uint8_t> &out) {
    encode_impl<false>(in, out);
}
static void encode_extended(const vector<uint8_t> &in, vector<uint8_t> &out) {
    encode_impl<true>(in, out);
}

static void decode(const vector<uint8_t> &in, vector<uint8_t> &out) {
    out.clear();
    out.reserve(in.size() + (in.size() >> 3) + 512);

    const uint8_t* data = in.data();
    size_t n = in.size();

    vector<uint8_t> title;
    vector<uint8_t> lower_t;
    vector<uint8_t> under_t;
    vector<uint8_t> under_lower;
    vector<uint8_t> base_t, base_lower, base_under, base_under_lower;
    bool in_title = false;
    bool have_title = false;
    bool under_ready = false;
    bool base_ready = false;

    size_t i = 0;
    while (i < n) {
        if (in_title) {
            size_t start = i;
            i += scan2(data + i, n - i);
            if (i > start) {
                title.insert(title.end(), data + start, data + i);
                out.insert(out.end(), data + start, data + i);
            }
            if (i >= n) break;
            if (data[i] == '<') {
                if (i + TAG_CLOSE_LEN <= n &&
                    memcmp(data + i, TAG_CLOSE, TAG_CLOSE_LEN) == 0) {
                    out.insert(out.end(), data + i, data + i + TAG_CLOSE_LEN);
                    i += TAG_CLOSE_LEN;
                    in_title = false;
                    lower_t = title;
                    for (auto &c : lower_t) if (c >= 'A' && c <= 'Z') c = c - 'A' + 'a';
                    have_title = !title.empty();
                    under_ready = false;
                    base_ready = false;
                } else {
                    title.push_back('<');
                    out.push_back('<');
                    ++i;
                }
                continue;
            }
            // ESC inside title
            if (i + 1 < n) {
                uint8_t m = data[i+1];
                if (m == M_ESC) {
                    title.push_back(ESC);
                    out.push_back(ESC);
                } else {
                    title.push_back(m);
                    out.push_back(m);
                }
                i += 2;
            } else {
                title.push_back(ESC);
                out.push_back(ESC);
                ++i;
            }
            continue;
        }

        size_t start = i;
        i += scan_tag_or_esc(data + i, n - i);
        if (i > start) out.insert(out.end(), data + start, data + i);
        if (i >= n) break;

        if (data[i] == '<') {
            if (i + TAG_OPEN_LEN <= n &&
                memcmp(data + i, TAG_OPEN, TAG_OPEN_LEN) == 0) {
                out.insert(out.end(), data + i, data + i + TAG_OPEN_LEN);
                i += TAG_OPEN_LEN;
                in_title = true;
                title.clear();
                continue;
            }
            out.push_back('<');
            ++i;
            continue;
        }

        // Outside title ESC marker
        if (i + 1 < n) {
            uint8_t m = data[i+1];
            if (m == M_T && have_title) {
                out.insert(out.end(), title.begin(), title.end());
                i += 2;
                continue;
            }
            if (m == M_L && have_title) {
                out.insert(out.end(), lower_t.begin(), lower_t.end());
                i += 2;
                continue;
            }
            if ((m == M_U || m == M_UL) && have_title) {
                if (!under_ready) {
                    under_t = title;
                    for (auto &c : under_t) if (c == ' ') c = '_';
                    under_lower = lower_t;
                    for (auto &c : under_lower) if (c == ' ') c = '_';
                    under_ready = true;
                }
                if (m == M_U) out.insert(out.end(), under_t.begin(), under_t.end());
                else out.insert(out.end(), under_lower.begin(), under_lower.end());
                i += 2;
                continue;
            }
            if ((m == M_BASE || m == M_BASE_L || m == M_BASE_U || m == M_BASE_UL) && have_title) {
                if (!base_ready) {
                    base_t.clear(); base_lower.clear(); base_under.clear(); base_under_lower.clear();
                    size_t cut = title_base_cut(title);
                    if (cut != string::npos) {
                        base_t.assign(title.begin(), title.begin() + (ptrdiff_t)cut);
                        base_lower = base_t;
                        for (auto &c : base_lower) if (c >= 'A' && c <= 'Z') c = c - 'A' + 'a';
                        base_under = base_t;
                        for (auto &c : base_under) if (c == ' ') c = '_';
                        base_under_lower = base_lower;
                        for (auto &c : base_under_lower) if (c == ' ') c = '_';
                    }
                    base_ready = true;
                }
                if (m == M_BASE) out.insert(out.end(), base_t.begin(), base_t.end());
                else if (m == M_BASE_L) out.insert(out.end(), base_lower.begin(), base_lower.end());
                else if (m == M_BASE_U) out.insert(out.end(), base_under.begin(), base_under.end());
                else out.insert(out.end(), base_under_lower.begin(), base_under_lower.end());
                i += 2;
                continue;
            }
            if (m == M_ESC) {
                out.push_back(ESC);
                i += 2;
                continue;
            }
            // unknown marker: emit literally
            out.push_back(ESC);
            out.push_back(m);
            i += 2;
            continue;
        }
        out.push_back(ESC);
        ++i;
    }
}

} // namespace wiki_title_echo

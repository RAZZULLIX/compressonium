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
namespace wiki_link_echo {
using namespace std;

static const uint8_t ESC = 0x01;

#if defined(__AVX2__)
static const __m256i LINK_SCAN_V_OPEN = _mm256_set1_epi8('[');
static const __m256i LINK_SCAN_V_ESC = _mm256_set1_epi8((char)ESC);
#endif
static inline size_t scan_link_start(const uint8_t* p, size_t n) {
    size_t i = 0;
#if defined(__AVX2__)
    const __m256i vopen = _mm256_set1_epi8('[');
    const __m256i vesc = _mm256_set1_epi8((char)ESC);
    for (; i + 33 <= n; i += 32) {
        const __m256i v = _mm256_loadu_si256(reinterpret_cast<const __m256i*>(p + i));
        const __m256i vn = _mm256_loadu_si256(reinterpret_cast<const __m256i*>(p + i + 1));
        __m256i m = _mm256_and_si256(_mm256_cmpeq_epi8(v, vopen), _mm256_cmpeq_epi8(vn, vopen));
        m = _mm256_or_si256(m, _mm256_cmpeq_epi8(v, vesc));
        const unsigned mask = (unsigned)_mm256_movemask_epi8(m);
        if (mask) return i + (size_t)__builtin_ctz(mask);
    }
#endif
    for (; i + 1 < n; ++i) {
        uint8_t c = p[i];
        if (c == ESC || (c == '[' && p[i + 1] == '[')) return i;
    }
    if (i < n && p[i] == ESC) return i;
    return n;
}

static inline size_t scan2(const uint8_t* p, size_t n) {
    size_t i = 0;
#if defined(__AVX2__)
    for (; i + 32 <= n; i += 32) {
        const __m256i v = _mm256_loadu_si256(reinterpret_cast<const __m256i*>(p + i));
        const __m256i m = _mm256_or_si256(_mm256_cmpeq_epi8(v, LINK_SCAN_V_OPEN), _mm256_cmpeq_epi8(v, LINK_SCAN_V_ESC));
        const unsigned mask = (unsigned)_mm256_movemask_epi8(m);
        if (mask) return i + (size_t)__builtin_ctz(mask);
    }
#endif
    for (; i < n; ++i) {
        uint8_t c = p[i];
        if (c == '[' || c == ESC) return i;
    }
    return n;
}

static inline bool is_link_char(uint8_t c) {
    return c != '[' && c != ']' && c != '\n' && c != 0;
}

#if defined(__AVX2__)
static const __m256i LT_V_ESC = _mm256_set1_epi8((char)ESC);
static const __m256i LT_V_BAR = _mm256_set1_epi8('|');
static const __m256i LT_V_RB = _mm256_set1_epi8(']');
static const __m256i LT_V_LB = _mm256_set1_epi8('[');
static const __m256i LT_V_NL = _mm256_set1_epi8('\n');
static const __m256i LT_V_ZERO = _mm256_setzero_si256();
#endif
static inline size_t scan_target_enc(const uint8_t* p, size_t n) {
    size_t i = 0;
#if defined(__AVX2__)
    for (; i + 32 <= n; i += 32) {
        const __m256i v = _mm256_loadu_si256(reinterpret_cast<const __m256i*>(p + i));
        __m256i m = _mm256_cmpeq_epi8(v, LT_V_BAR);
        m = _mm256_or_si256(m, _mm256_cmpeq_epi8(v, LT_V_RB));
        m = _mm256_or_si256(m, _mm256_cmpeq_epi8(v, LT_V_LB));
        m = _mm256_or_si256(m, _mm256_cmpeq_epi8(v, LT_V_NL));
        m = _mm256_or_si256(m, _mm256_cmpeq_epi8(v, LT_V_ZERO));
        const unsigned mask = (unsigned)_mm256_movemask_epi8(m);
        if (mask) return i + (size_t)__builtin_ctz(mask);
    }
#endif
    for (; i < n; ++i) {
        uint8_t c = p[i];
        if (c == '|' || !is_link_char(c)) return i;
    }
    return n;
}

static inline size_t scan_target_dec(const uint8_t* p, size_t n) {
    size_t i = 0;
#if defined(__AVX2__)
    for (; i + 32 <= n; i += 32) {
        const __m256i v = _mm256_loadu_si256(reinterpret_cast<const __m256i*>(p + i));
        __m256i m = _mm256_cmpeq_epi8(v, LT_V_ESC);
        m = _mm256_or_si256(m, _mm256_cmpeq_epi8(v, LT_V_BAR));
        m = _mm256_or_si256(m, _mm256_cmpeq_epi8(v, LT_V_RB));
        m = _mm256_or_si256(m, _mm256_cmpeq_epi8(v, LT_V_LB));
        m = _mm256_or_si256(m, _mm256_cmpeq_epi8(v, LT_V_NL));
        m = _mm256_or_si256(m, _mm256_cmpeq_epi8(v, LT_V_ZERO));
        const unsigned mask = (unsigned)_mm256_movemask_epi8(m);
        if (mask) return i + (size_t)__builtin_ctz(mask);
    }
#endif
    for (; i < n; ++i) {
        uint8_t c = p[i];
        if (c == ESC || c == '|' || c == ']' || c == '[' || c == '\n' || c == 0) return i;
    }
    return n;
}

static inline void emit_escaped(vector<uint8_t> &out, const uint8_t *p, size_t len) {
    const uint8_t *end = p + len;
    while (p < end) {
        const uint8_t *e = (const uint8_t *)memchr(p, ESC, (size_t)(end - p));
        if (!e) {
            out.insert(out.end(), p, end);
            return;
        }
        if (e > p) out.insert(out.end(), p, e);
        out.push_back(ESC);
        out.push_back(0x00);
        p = e + 1;
    }
}

static inline size_t esc_len(const uint8_t *p, size_t len) {
    size_t c = 0;
    const uint8_t *end = p + len;
    while (p < end) {
        const uint8_t *e = (const uint8_t *)memchr(p, ESC, (size_t)(end - p));
        if (!e) break;
        ++c;
        p = e + 1;
    }
    return len + c;
}

static bool find_sub(const uint8_t *hay, size_t hlen, const uint8_t *needle, size_t nlen, size_t &pos) {
    if (nlen == 0 || nlen > hlen) return false;
    const uint8_t first = needle[0];
    const size_t last = hlen - nlen;
    size_t i = 0;
    while (i <= last) {
        const uint8_t* q = (const uint8_t*)memchr(hay + i, first, last - i + 1);
        if (!q) return false;
        size_t j = (size_t)(q - hay);
        if (memcmp(q, needle, nlen) == 0) { pos = j; return true; }
        i = j + 1;
    }
    return false;
}

static size_t longest_common_prefix(const uint8_t *L, size_t Llen, const uint8_t *T, size_t Tlen) {
    size_t m = min(Llen, Tlen);
    size_t i = 0;
    while (i < m && L[i] == T[i]) i++;
    return i;
}

static size_t longest_common_suffix(const uint8_t *L, size_t Llen, const uint8_t *T, size_t Tlen) {
    size_t m = min(Llen, Tlen);
    size_t s = 0;
    while (s < m && L[Llen - 1 - s] == T[Tlen - 1 - s]) s++;
    return s;
}

static inline void emit_varint(vector<uint8_t> &out, size_t v) {
    while (v >= 0x80) { out.push_back((uint8_t)(v | 0x80)); v >>= 7; }
    out.push_back((uint8_t)v);
}

static inline bool read_varint(const vector<uint8_t> &in, size_t &pos, size_t &v) {
    v = 0; int shift = 0;
    while (pos < in.size()) {
        uint8_t b = in[pos++];
        if (shift >= 64 || (shift == 63 && (b & 0x7F) > 1)) return false;
        v |= (size_t)(b & 0x7F) << shift;
        if (b < 0x80) return true;
        shift += 7;
    }
    return false;
}

static inline size_t varint_len(size_t v) {
    size_t n = 1;
    while (v >= 0x80) { v >>= 7; n++; }
    return n;
}

// Mode encoding:
//   1: full echo (label == target)
//   2: prefix echo (label = target + suffix)
//   3: suffix echo (label = prefix + target)
//   4: embedded full (label = pre + target + suf)
//   5: partial prefix (label = target[0..p) + rest)
//   6: partial suffix (label = pre + target[Tlen-s..Tlen))
//   7: partial embedded (label = pre + target[tstart..tstart+k) + suf)
static void encode(const vector<uint8_t> &in, vector<uint8_t> &out) {
    out.clear();
    out.reserve(in.size());
    const uint8_t* data = in.data();
    size_t n = in.size();
    size_t i = 0;
    while (i < n) {
        if (data[i] == '[' && i + 1 < n && data[i+1] == '[') {
            size_t j = i + 2;
            size_t tstart = j;
            j += scan_target_enc(data + j, n - j);
            size_t tend = j;
            if (j < n && data[j] == '|' && tend > tstart) {
                size_t lstart = j + 1;
                size_t k = lstart;
                while (k < n && is_link_char(data[k]) && data[k] != ']') k++;
                if (k + 1 < n && data[k] == ']' && data[k+1] == ']' && k > lstart) {
                    size_t lend = k;
                    const uint8_t* T = data + tstart;
                    size_t Tlen = tend - tstart;
                    const uint8_t* L = data + lstart;
                    size_t Llen = lend - lstart;

                    size_t bestCost = esc_len(L, Llen);
                    int mode = 0;
                    size_t preLen = 0, sufLen = 0, partLen = 0, partPos = 0;

                    if (Llen == Tlen && memcmp(L, T, Tlen) == 0) {
                        if (2 < bestCost) { bestCost = 2; mode = 1; }
                    }
                    if (Llen > Tlen && memcmp(L, T, Tlen) == 0) {
                        size_t s = Llen - Tlen;
                        size_t c = 2 + esc_len(L + Tlen, s);
                        if (c < bestCost) { bestCost = c; mode = 2; sufLen = s; }
                    }
                    if (Llen > Tlen && memcmp(L + (Llen - Tlen), T, Tlen) == 0) {
                        size_t p = Llen - Tlen;
                        size_t c = esc_len(L, p) + 2;
                        if (c < bestCost) { bestCost = c; mode = 3; preLen = p; }
                    }
                    if (Llen > Tlen) {
                        size_t pos;
                        if (find_sub(L, Llen, T, Tlen, pos)) {
                            size_t p = pos;
                            size_t s = Llen - pos - Tlen;
                            size_t c = esc_len(L, p) + 2 + esc_len(L + pos + Tlen, s);
                            if (c < bestCost) { bestCost = c; mode = 4; preLen = p; sufLen = s; }
                        }
                    }
                    {
                        size_t p = longest_common_prefix(L, Llen, T, Tlen);
                        if (p > 0 && p < Tlen && p < Llen) {
                            size_t rest = Llen - p;
                            size_t c = 1 + varint_len(p) + esc_len(L + p, rest);
                            if (c < bestCost) { bestCost = c; mode = 5; partLen = p; sufLen = rest; }
                        }
                    }
                    {
                        size_t s = longest_common_suffix(L, Llen, T, Tlen);
                        if (s > 0 && s < Tlen && s < Llen) {
                            size_t rest = Llen - s;
                            size_t c = esc_len(L, rest) + 1 + varint_len(s);
                            if (c < bestCost) { bestCost = c; mode = 6; preLen = rest; partLen = s; }
                        }
                    }
                    // Mode 7: partial embedded substring of target appearing inside label,
                    // with non-trivial prefix and suffix. Search for longest match.
                    if (Llen > 1 && Tlen > 1) {
                        size_t bestK = 0, bestPos = 0, bestTStart = 0;
                        size_t bestCost7 = bestCost;
                        size_t maxK = min(Tlen, Llen);
                        size_t limitL = min(Llen, (size_t)256);
                        size_t limitT = min(Tlen, (size_t)256);
                        const uint8_t* tbegin = T;
                        const uint8_t* tendp = T + limitT;
                        for (size_t iL = 0; iL < limitL; iL++) {
                            // esc_len(L, iL) >= iL and the marker+varints cost >= 3,
                            // so no iL at or beyond bestCost7-3 can improve the cost.
                            if (iL + 3 >= bestCost7) break;
                            size_t preEsc = esc_len(L, iL);
                            const uint8_t* p = tbegin;
                            while (p < tendp) {
                                const uint8_t* found = (const uint8_t*)memchr(p, L[iL], (size_t)(tendp - p));
                                if (!found) break;
                                size_t iT = (size_t)(found - tbegin);
                                size_t kk = 0;
                                while (kk < maxK && iL + kk < Llen && iT + kk < Tlen
                                       && L[iL + kk] == T[iT + kk]) kk++;
                                if (kk >= 4) {
                                    size_t pre = iL;
                                    size_t suf = Llen - iL - kk;
                                    size_t c = preEsc + 1 + varint_len(iT) + varint_len(kk)
                                               + esc_len(L + iL + kk, suf);
                                    if (c < bestCost7) {
                                        bestCost7 = c;
                                        bestK = kk;
                                        bestPos = iL;
                                        bestTStart = iT;
                                    }
                                }
                                p = found + 1;
                            }
                        }
                        if (bestK >= 4 && bestCost7 < bestCost) {
                            bestCost = bestCost7;
                            mode = 7;
                            preLen = bestPos;
                            partLen = bestK;
                            partPos = bestTStart;
                            sufLen = Llen - bestPos - bestK;
                        }
                    }

                    if (mode != 0) {
                        out.push_back('['); out.push_back('[');
                        emit_escaped(out, T, Tlen);
                        out.push_back('|');
                        if (mode == 1) {
                            out.push_back(ESC); out.push_back(0x01);
                        } else if (mode == 2) {
                            out.push_back(ESC); out.push_back(0x02);
                            emit_escaped(out, L + Tlen, sufLen);
                        } else if (mode == 3) {
                            emit_escaped(out, L, preLen);
                            out.push_back(ESC); out.push_back(0x03);
                        } else if (mode == 4) {
                            emit_escaped(out, L, preLen);
                            out.push_back(ESC); out.push_back(0x04);
                            emit_escaped(out, L + preLen + Tlen, sufLen);
                        } else if (mode == 5) {
                            out.push_back(ESC); out.push_back(0x05);
                            emit_varint(out, partLen);
                            emit_escaped(out, L + partLen, sufLen);
                        } else if (mode == 6) {
                            emit_escaped(out, L, preLen);
                            out.push_back(ESC); out.push_back(0x06);
                            emit_varint(out, partLen);
                        } else if (mode == 7) {
                            emit_escaped(out, L, preLen);
                            out.push_back(ESC); out.push_back(0x07);
                            emit_varint(out, partPos);
                            emit_varint(out, partLen);
                            emit_escaped(out, L + preLen + partLen, sufLen);
                        }
                        out.push_back(']'); out.push_back(']');
                        i = lend + 2;
                        continue;
                    }
                }
            }
        }
        if (data[i] == '[' || data[i] == ESC) {
            uint8_t c = data[i];
            if (c == ESC) { out.push_back(ESC); out.push_back(0x00); }
            else out.push_back(c);
            i++;
            continue;
        }
        size_t start = i;
        i += scan2(data + i, n - i);
        out.insert(out.end(), data + start, data + i);
    }
}

static void decode(const vector<uint8_t> &in, vector<uint8_t> &out) {
    out.clear();
    out.reserve(in.size() + (in.size() >> 3) + 512);
    const uint8_t* data = in.data();
    size_t n = in.size();
    vector<uint8_t> target, pre, suf;
    target.reserve(256);
    pre.reserve(256);
    suf.reserve(256);

    auto emit_open = [&]() {
        out.push_back('['); out.push_back('[');
        out.insert(out.end(), target.begin(), target.end());
        out.push_back('|');
    };
    auto emit_close = [&]() {
        out.push_back(']'); out.push_back(']');
    };
    auto read_suffix = [&](size_t s, size_t &endpos) -> bool {
        suf.clear();
        while (s < n) {
            uint8_t c = data[s];
            if (c == ESC) {
                if (s + 1 < n && data[s+1] == 0x00) { suf.push_back(ESC); s += 2; }
                else return false;
            } else if (s + 1 < n && c == ']' && data[s+1] == ']') {
                endpos = s;
                return true;
            } else if (c == ']' || c == '[') {
                return false;
            } else {
                suf.push_back(c);
                s++;
            }
        }
        return false;
    };

    size_t i = 0;
    while (i < n) {
        if (data[i] == '[' && i + 1 < n && data[i+1] == '[') {
            size_t j = i + 2;
            target.clear();
            bool ok = true;
            while (j < n) {
                size_t adv = scan_target_dec(data + j, n - j);
                if (adv) {
                    target.insert(target.end(), data + j, data + j + adv);
                    j += adv;
                }
                if (j >= n) break;
                uint8_t c = data[j];
                if (c == ESC) {
                    if (j + 1 >= n) { ok = false; break; }
                    if (data[j+1] == 0x00) { target.push_back(ESC); j += 2; }
                    else { ok = false; break; }
                } else if (c == '|') break;
                else { ok = false; break; }
            }
            if (ok && j < n && data[j] == '|' && !target.empty()) {
                pre.clear();
                bool handled = false;
                size_t m = j + 1;
                while (m < n) {
                    uint8_t c = data[m];
                    if (c == ESC) {
                        if (m + 1 >= n) break;
                        uint8_t b = data[m+1];
                        if (b == 0x00) { pre.push_back(ESC); m += 2; continue; }
                        if (b == 0x01) {
                            if (m + 3 < n && data[m+2] == ']' && data[m+3] == ']') {
                                emit_open();
                                out.insert(out.end(), target.begin(), target.end());
                                emit_close();
                                i = m + 4;
                                handled = true;
                            }
                            break;
                        }
                        if (b == 0x02) {
                            size_t endpos = 0;
                            if (read_suffix(m + 2, endpos)) {
                                emit_open();
                                out.insert(out.end(), target.begin(), target.end());
                                out.insert(out.end(), suf.begin(), suf.end());
                                emit_close();
                                i = endpos + 2;
                                handled = true;
                            }
                            break;
                        }
                        if (b == 0x03) {
                            if (m + 3 < n && data[m+2] == ']' && data[m+3] == ']') {
                                emit_open();
                                out.insert(out.end(), pre.begin(), pre.end());
                                out.insert(out.end(), target.begin(), target.end());
                                emit_close();
                                i = m + 4;
                                handled = true;
                            }
                            break;
                        }
                        if (b == 0x04) {
                            size_t endpos = 0;
                            if (read_suffix(m + 2, endpos)) {
                                emit_open();
                                out.insert(out.end(), pre.begin(), pre.end());
                                out.insert(out.end(), target.begin(), target.end());
                                out.insert(out.end(), suf.begin(), suf.end());
                                emit_close();
                                i = endpos + 2;
                                handled = true;
                            }
                            break;
                        }
                        if (b == 0x05) {
                            size_t pos = m + 2;
                            size_t p;
                            if (!read_varint(in, pos, p)) break;
                            if (p == 0 || p > target.size()) break;
                            size_t endpos = 0;
                            if (read_suffix(pos, endpos)) {
                                emit_open();
                                out.insert(out.end(), target.begin(), target.begin() + (ptrdiff_t)p);
                                out.insert(out.end(), suf.begin(), suf.end());
                                emit_close();
                                i = endpos + 2;
                                handled = true;
                            }
                            break;
                        }
                        if (b == 0x06) {
                            size_t pos = m + 2;
                            size_t sz;
                            if (!read_varint(in, pos, sz)) break;
                            if (sz == 0 || sz > target.size()) break;
                            if (pos + 1 < n && data[pos] == ']' && data[pos+1] == ']') {
                                emit_open();
                                out.insert(out.end(), pre.begin(), pre.end());
                                out.insert(out.end(), target.end() - (ptrdiff_t)sz, target.end());
                                emit_close();
                                i = pos + 2;
                                handled = true;
                            }
                            break;
                        }
                        if (b == 0x07) {
                            size_t pos = m + 2;
                            size_t tpos, klen;
                            if (!read_varint(in, pos, tpos)) break;
                            if (!read_varint(in, pos, klen)) break;
                            if (tpos > target.size() || klen == 0 || klen > target.size() - tpos) break;
                            size_t endpos = 0;
                            if (read_suffix(pos, endpos)) {
                                emit_open();
                                out.insert(out.end(), pre.begin(), pre.end());
                                out.insert(out.end(), target.begin() + (ptrdiff_t)tpos,
                                           target.begin() + (ptrdiff_t)(tpos + klen));
                                out.insert(out.end(), suf.begin(), suf.end());
                                emit_close();
                                i = endpos + 2;
                                handled = true;
                            }
                            break;
                        }
                        pre.push_back(ESC); m++;
                        continue;
                    } else if (m + 1 < n && c == ']' && data[m+1] == ']') {
                        emit_open();
                        out.insert(out.end(), pre.begin(), pre.end());
                        emit_close();
                        i = m + 2;
                        handled = true;
                        break;
                    } else if (c == ']' || c == '[') {
                        break;
                    } else {
                        pre.push_back(c); m++;
                    }
                }
                if (handled) continue;
            }
        }
        if (data[i] == ESC) {
            if (i + 1 < n && data[i+1] == 0x00) { out.push_back(ESC); i += 2; continue; }
            out.push_back(ESC); i++; continue;
        }
        if (data[i] == '[') {
            out.push_back('['); i++; continue;
        }
        size_t start = i;
        i += scan2(data + i, n - i);
        out.insert(out.end(), data + start, data + i);
    }
}

static inline void norm_fill(const uint8_t* src, size_t len, int k, vector<uint8_t>& dst) {
    dst.resize(len + 35);
    for (size_t x = 0; x < len; x++) {
        uint8_t c = src[x];
        if (k & 1) { if (c == '_') c = ' '; }
        if (k >= 2) { if (c >= 'A' && c <= 'Z') c = (uint8_t)(c - 'A' + 'a'); }
        dst[x] = c;
    }
    if (k >= 4 && len > 0 && dst[0] >= 'a' && dst[0] <= 'z') dst[0] = (uint8_t)(dst[0] - 'a' + 'A');
}

static void encode_norm(const vector<uint8_t> &in, vector<uint8_t> &out) {
    out.clear();
    out.reserve(in.size());
    const uint8_t* data = in.data();
    size_t n = in.size();
    size_t i = 0, lit = 0;
    vector<uint8_t> B;
    while (i < n) {
        i += scan_link_start(data + i, n - i);
        if (i >= n) break;
        if (data[i] == ESC) {
            if (i > lit) out.insert(out.end(), data + lit, data + i);
            out.push_back(ESC); out.push_back(0x00);
            ++i;
            lit = i;
            continue;
        }
        if (!(i + 1 < n && data[i + 1] == '[')) { ++i; continue; }
        if (data[i] == '[' && i + 1 < n && data[i+1] == '[') {
            size_t j = i + 2;
            size_t tstart = j;
            j += scan_target_enc(data + j, n - j);
            size_t tend = j;
            if (j < n && data[j] == '|' && tend > tstart) {
                size_t lstart = j + 1;
                size_t k = lstart;
                while (k < n && is_link_char(data[k]) && data[k] != ']') k++;
                if (k + 1 < n && data[k] == ']' && data[k+1] == ']' && k > lstart) {
                    size_t lend = k;
                    const uint8_t* T = data + tstart;
                    size_t Tlen = tend - tstart;
                    const uint8_t* L = data + lstart;
                    size_t Llen = lend - lstart;

                    const bool LhasEsc = esc_len(L, Llen) != Llen;
                    auto escL = [&](const uint8_t* p, size_t len) -> size_t {
                        return LhasEsc ? esc_len(p, len) : len;
                    };
                    size_t bestCost = escL(L, Llen);
                    int bestMode = 0, bestK = 0;
                    size_t bPre = 0, bSuf = 0, bPart = 0, bPos = 0;

                    auto consider = [&](const uint8_t* Bp, int kk) {
                        auto upd = [&](size_t c, int mode, size_t pre, size_t suf, size_t part, size_t pos) {
                            if (c < bestCost) {
                                bestCost = c; bestMode = mode; bestK = kk;
                                bPre = pre; bSuf = suf; bPart = part; bPos = pos;
                            }
                        };
                        if (Llen == Tlen && memcmp(L, Bp, Tlen) == 0) {
                            if (2 < bestCost) upd(2, 1, 0, 0, 0, 0);
                        }
                        if (Llen > Tlen && memcmp(L, Bp, Tlen) == 0) {
                            size_t s = Llen - Tlen;
                            size_t c = 2 + escL(L + Tlen, s);
                            if (c < bestCost) upd(c, 2, 0, s, 0, 0);
                        }
                        if (Llen > Tlen && memcmp(L + (Llen - Tlen), Bp, Tlen) == 0) {
                            size_t p = Llen - Tlen;
                            size_t c = escL(L, p) + 2;
                            if (c < bestCost) upd(c, 3, p, 0, 0, 0);
                        }
                        if (Llen > Tlen) {
                            size_t pos;
                            if (find_sub(L, Llen, Bp, Tlen, pos)) {
                                size_t p = pos, s = Llen - pos - Tlen;
                                size_t c = escL(L, p) + 2 + escL(L + pos + Tlen, s);
                                if (c < bestCost) upd(c, 4, p, s, 0, 0);
                            }
                        }
                        {
                            size_t p = longest_common_prefix(L, Llen, Bp, Tlen);
                            if (p > 0 && p < Tlen && p <= Llen) {
                                size_t rest = Llen - p;
                                size_t c = 1 + varint_len(p) + escL(L + p, rest);
                                if (c < bestCost) upd(c, 5, 0, rest, p, 0);
                            }
                        }
                        {
                            size_t s = longest_common_suffix(L, Llen, Bp, Tlen);
                            if (s > 0 && s < Tlen && s <= Llen) {
                                size_t rest = Llen - s;
                                size_t c = escL(L, rest) + 1 + varint_len(s);
                                if (c < bestCost) upd(c, 6, rest, 0, s, 0);
                            }
                        }
                        if (Llen >= 4 && Tlen >= 4 && bestCost > 3) {
                            size_t bestK2 = 0, bestPos = 0, bestTStart = 0;
                            size_t bestCost7 = bestCost;
                            size_t maxK = min(Tlen, Llen);
                            size_t limitL = min(Llen - 3, (size_t)256);
                            size_t limitT = min(Tlen - 3, (size_t)256);
                            auto eval_match = [&](size_t iL, size_t iT, size_t preEsc) {
                                size_t kk2 = 4;
                                while (kk2 < maxK && iL + kk2 < Llen && iT + kk2 < Tlen &&
                                       L[iL + kk2] == Bp[iT + kk2]) kk2++;
                                size_t suf = Llen - iL - kk2;
                                size_t c = preEsc + 1 + varint_len(iT) + varint_len(kk2)
                                           + escL(L + iL + kk2, suf);
                                if (c < bestCost7) {
                                    bestCost7 = c; bestK2 = kk2;
                                    bestPos = iL; bestTStart = iT;
                                }
                            };
#if defined(__AVX2__)
                            if (limitT <= 32) {
                                alignas(32) uint8_t tpad[64];
                                const uint8_t* src = Bp;
                                if (Bp == T && (size_t)(T - data) + 35 > n) {
                                    const size_t need = limitT + 3;
                                    memcpy(tpad, Bp, need);
                                    memset(tpad + need, 0, 40 - need);
                                    src = tpad;
                                }
                                const __m256i b0 = _mm256_loadu_si256(reinterpret_cast<const __m256i*>(src));
                                const __m256i b1 = _mm256_loadu_si256(reinterpret_cast<const __m256i*>(src + 1));
                                const __m256i b2 = _mm256_loadu_si256(reinterpret_cast<const __m256i*>(src + 2));
                                const __m256i b3 = _mm256_loadu_si256(reinterpret_cast<const __m256i*>(src + 3));
                                const uint32_t valid = limitT == 32 ? 0xFFFFFFFFu : ((1u << limitT) - 1u);
                                for (size_t iL = 0; iL < limitL; iL++) {
                                    if (iL + 3 >= bestCost7) break;
                                    const __m256i v0 = _mm256_set1_epi8((char)L[iL]);
                                    const __m256i v1 = _mm256_set1_epi8((char)L[iL + 1]);
                                    const __m256i v2 = _mm256_set1_epi8((char)L[iL + 2]);
                                    const __m256i v3 = _mm256_set1_epi8((char)L[iL + 3]);
                                    __m256i m = _mm256_and_si256(_mm256_cmpeq_epi8(b0, v0), _mm256_cmpeq_epi8(b1, v1));
                                    m = _mm256_and_si256(m, _mm256_and_si256(_mm256_cmpeq_epi8(b2, v2), _mm256_cmpeq_epi8(b3, v3)));
                                    uint32_t msk = (uint32_t)_mm256_movemask_epi8(m) & valid;
                                    if (!msk) continue;
                                    const size_t preEsc = escL(L, iL);
                                    while (msk) {
                                        unsigned bit = (unsigned)__builtin_ctz(msk);
                                        msk &= msk - 1;
                                        eval_match(iL, bit, preEsc);
                                    }
                                }
                            } else
#endif
                            {
                                for (size_t iL = 0; iL < limitL; iL++) {
                                    if (iL + 3 >= bestCost7) break;
                                    const size_t preEsc = escL(L, iL);
                                    uint32_t keyL;
                                    memcpy(&keyL, L + iL, 4);
                                    for (size_t iT = 0; iT < limitT; ++iT) {
                                        uint32_t keyT;
                                        memcpy(&keyT, Bp + iT, 4);
                                        if (keyT != keyL) continue;
                                        eval_match(iL, iT, preEsc);
                                    }
                                }
                            }
                            if (bestK2 >= 4 && bestCost7 < bestCost) {
                                upd(bestCost7, 7, bestPos, Llen - bestPos - bestK2, bestK2, bestTStart);
                            }
                        }
                    };

                    consider(T, 0);
                    {
                        bool has_under = false, has_upper = false, has_upper_after0 = false;
                        for (size_t x = 0; x < Tlen; x++) {
                            uint8_t c = T[x];
                            if (c == '_') has_under = true;
                            else if (c >= 'A' && c <= 'Z') {
                                has_upper = true;
                                if (x > 0) has_upper_after0 = true;
                            }
                        }
                        const bool first_lower = Tlen > 0 && T[0] >= 'a' && T[0] <= 'z';
                        for (int kk = 1; kk <= 5 && bestCost > 2; kk++) {
                            bool changed;
                            if (kk == 1) changed = has_under;
                            else if (kk == 2) changed = has_upper;
                            else if (kk == 3) changed = has_under || has_upper;
                            else if (kk == 4) changed = has_upper_after0 || first_lower;
                            else changed = has_under || has_upper_after0 || first_lower;
                            if (!changed) continue;
                            norm_fill(T, Tlen, kk, B);
                            consider(B.data(), kk);
                        }
                    }
                    if (bestMode != 0) {
                        if (i > lit) out.insert(out.end(), data + lit, data + i);
                        int code = bestMode;
                        if (bestK > 0) code = 8 + (bestK - 1) * 7 + (bestMode - 1);
                        out.push_back('['); out.push_back('[');
                        emit_escaped(out, T, Tlen);
                        out.push_back('|');
                        if (bestMode == 1) {
                            out.push_back(ESC); out.push_back((uint8_t)code);
                        } else if (bestMode == 2) {
                            out.push_back(ESC); out.push_back((uint8_t)code);
                            emit_escaped(out, L + Tlen, bSuf);
                        } else if (bestMode == 3) {
                            emit_escaped(out, L, bPre);
                            out.push_back(ESC); out.push_back((uint8_t)code);
                        } else if (bestMode == 4) {
                            emit_escaped(out, L, bPre);
                            out.push_back(ESC); out.push_back((uint8_t)code);
                            emit_escaped(out, L + bPre + Tlen, bSuf);
                        } else if (bestMode == 5) {
                            out.push_back(ESC); out.push_back((uint8_t)code);
                            emit_varint(out, bPart);
                            emit_escaped(out, L + bPart, bSuf);
                        } else if (bestMode == 6) {
                            emit_escaped(out, L, bPre);
                            out.push_back(ESC); out.push_back((uint8_t)code);
                            emit_varint(out, bPart);
                        } else if (bestMode == 7) {
                            emit_escaped(out, L, bPre);
                            out.push_back(ESC); out.push_back((uint8_t)code);
                            emit_varint(out, bPos);
                            emit_varint(out, bPart);
                            emit_escaped(out, L + bPre + bPart, bSuf);
                        }
                        out.push_back(']'); out.push_back(']');
                        i = lend + 2;
                        lit = i;
                        continue;
                    }
                }
            }
        }
        ++i;
    }
    if (n > lit) out.insert(out.end(), data + lit, data + n);
}

static void decode_norm(const vector<uint8_t> &in, vector<uint8_t> &out) {
    out.clear();
    out.reserve(in.size() + (in.size() >> 3) + 512);
    const uint8_t* data = in.data();
    size_t n = in.size();
    vector<uint8_t> target, pre, suf, base;
    target.reserve(256);
    pre.reserve(256);
    suf.reserve(256);
    base.reserve(256);

    auto emit_begin = [&]() {
        out.push_back('['); out.push_back('[');
        out.insert(out.end(), target.begin(), target.end());
        out.push_back('|');
    };
    auto emit_end = [&]() {
        out.push_back(']'); out.push_back(']');
    };
    auto read_suffix = [&](size_t s, size_t &endpos) -> bool {
        suf.clear();
        while (s < n) {
            uint8_t c = data[s];
            if (c == ESC) {
                if (s + 1 < n && data[s+1] == 0x00) { suf.push_back(ESC); s += 2; }
                else return false;
            } else if (s + 1 < n && c == ']' && data[s+1] == ']') {
                endpos = s;
                return true;
            } else if (c == ']' || c == '[') {
                return false;
            } else {
                suf.push_back(c);
                s++;
            }
        }
        return false;
    };

    size_t i = 0;
    while (i < n) {
        if (data[i] == '[' && i + 1 < n && data[i+1] == '[') {
            size_t j = i + 2;
            target.clear();
            bool ok = true;
            while (j < n) {
                size_t adv = scan_target_dec(data + j, n - j);
                if (adv) {
                    target.insert(target.end(), data + j, data + j + adv);
                    j += adv;
                }
                if (j >= n) break;
                uint8_t c = data[j];
                if (c == ESC) {
                    if (j + 1 >= n) { ok = false; break; }
                    if (data[j+1] == 0x00) { target.push_back(ESC); j += 2; }
                    else { ok = false; break; }
                } else if (c == '|') break;
                else { ok = false; break; }
            }
            if (ok && j < n && data[j] == '|' && !target.empty()) {
                pre.clear();
                bool handled = false;
                size_t m = j + 1;
                while (m < n) {
                    uint8_t c = data[m];
                    if (c == ESC) {
                        if (m + 1 >= n) break;
                        uint8_t b = data[m+1];
                        if (b == 0x00) { pre.push_back(ESC); m += 2; continue; }
                        int kk = 0, mode = 0;
                        if (b >= 1 && b <= 7) { kk = 0; mode = b; }
                        else if (b >= 8 && b <= 42) {
                            int idx = b - 8;
                            kk = 1 + idx / 7;
                            mode = 1 + idx % 7;
                        }
                        if (mode == 0) {
                            pre.push_back(ESC); m++;
                            continue;
                        }
                        size_t Tlen = target.size();
                        const uint8_t* Bp = target.data();
                        if (kk > 0) {
                            norm_fill(target.data(), Tlen, kk, base);
                            Bp = base.data();
                        }
                        if (mode == 1) {
                            if (m + 3 < n && data[m+2] == ']' && data[m+3] == ']') {
                                emit_begin();
                                out.insert(out.end(), Bp, Bp + Tlen);
                                emit_end();
                                i = m + 4; handled = true;
                            }
                            break;
                        }
                        if (mode == 2) {
                            size_t endpos = 0;
                            if (read_suffix(m + 2, endpos)) {
                                emit_begin();
                                out.insert(out.end(), Bp, Bp + Tlen);
                                out.insert(out.end(), suf.begin(), suf.end());
                                emit_end();
                                i = endpos + 2; handled = true;
                            }
                            break;
                        }
                        if (mode == 3) {
                            if (m + 3 < n && data[m+2] == ']' && data[m+3] == ']') {
                                emit_begin();
                                out.insert(out.end(), pre.begin(), pre.end());
                                out.insert(out.end(), Bp, Bp + Tlen);
                                emit_end();
                                i = m + 4; handled = true;
                            }
                            break;
                        }
                        if (mode == 4) {
                            size_t endpos = 0;
                            if (read_suffix(m + 2, endpos)) {
                                emit_begin();
                                out.insert(out.end(), pre.begin(), pre.end());
                                out.insert(out.end(), Bp, Bp + Tlen);
                                out.insert(out.end(), suf.begin(), suf.end());
                                emit_end();
                                i = endpos + 2; handled = true;
                            }
                            break;
                        }
                        if (mode == 5) {
                            size_t pos = m + 2, p;
                            if (!read_varint(in, pos, p)) break;
                            if (p == 0 || p > Tlen) break;
                            size_t endpos = 0;
                            if (read_suffix(pos, endpos)) {
                                emit_begin();
                                out.insert(out.end(), Bp, Bp + p);
                                out.insert(out.end(), suf.begin(), suf.end());
                                emit_end();
                                i = endpos + 2; handled = true;
                            }
                            break;
                        }
                        if (mode == 6) {
                            size_t pos = m + 2, sz;
                            if (!read_varint(in, pos, sz)) break;
                            if (sz == 0 || sz > Tlen) break;
                            if (pos + 1 < n && data[pos] == ']' && data[pos+1] == ']') {
                                emit_begin();
                                out.insert(out.end(), pre.begin(), pre.end());
                                out.insert(out.end(), Bp + (Tlen - sz), Bp + Tlen);
                                emit_end();
                                i = pos + 2; handled = true;
                            }
                            break;
                        }
                        if (mode == 7) {
                            size_t pos = m + 2, tpos, klen;
                            if (!read_varint(in, pos, tpos)) break;
                            if (!read_varint(in, pos, klen)) break;
                            if (tpos > Tlen || klen == 0 || klen > Tlen - tpos) break;
                            size_t endpos = 0;
                            if (read_suffix(pos, endpos)) {
                                emit_begin();
                                out.insert(out.end(), pre.begin(), pre.end());
                                out.insert(out.end(), Bp + tpos, Bp + tpos + klen);
                                out.insert(out.end(), suf.begin(), suf.end());
                                emit_end();
                                i = endpos + 2; handled = true;
                            }
                            break;
                        }
                        break;
                    } else if (m + 1 < n && c == ']' && data[m+1] == ']') {
                        emit_begin();
                        out.insert(out.end(), pre.begin(), pre.end());
                        emit_end();
                        i = m + 2;
                        handled = true;
                        break;
                    } else if (c == ']' || c == '[') {
                        break;
                    } else {
                        pre.push_back(c); m++;
                    }
                }
                if (handled) continue;
            }
        }
        if (data[i] == ESC) {
            if (i + 1 < n && data[i+1] == 0x00) { out.push_back(ESC); i += 2; continue; }
            out.push_back(ESC); i++; continue;
        }
        if (data[i] == '[') {
            out.push_back('['); i++; continue;
        }
        size_t start = i;
        i += scan2(data + i, n - i);
        out.insert(out.end(), data + start, data + i);
    }
}

} // namespace wiki_link_echo

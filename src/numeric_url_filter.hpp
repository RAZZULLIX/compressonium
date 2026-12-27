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
using namespace std;
// Numeric / URL tokenizer v2: reversible, speed-tuned.
static inline void push_varint(vector<uint8_t> &out, uint32_t v) {
    while (v >= 0x80) { out.push_back(uint8_t((v & 0x7F) | 0x80)); v >>= 7; }
    out.push_back(uint8_t(v));
}
static inline bool read_varint(const vector<uint8_t> &in, size_t &p, uint32_t &v) {
    v = 0; int shift = 0;
    while (p < in.size()) {
        uint8_t b = in[p++];
        v |= uint32_t(b & 0x7F) << shift;
        if (!(b & 0x80)) return true;
        shift += 7;
        if (shift > 28) return false;
    }
    return false;
}
static inline uint32_t zigzag(int64_t v) {
    return uint32_t((uint64_t(v) << 1) ^ uint64_t(v >> 63));
}
static inline int64_t unzigzag(uint32_t v) {
    return int64_t(v >> 1) ^ -int64_t(v & 1);
}

static const uint8_t PREFIX      = 0x1E;
static const uint8_t T_LITERAL   = 0x00;
static const uint8_t T_DIGITS    = 0x01;
static const uint8_t T_DELTA     = 0x02;
static const uint8_t T_HTTP      = 0x03;
static const uint8_t T_HTTPS     = 0x04;
static const uint8_t T_WWW       = 0x05;
static const uint8_t T_COM       = 0x06;
static const uint8_t T_ORG       = 0x07;
static const uint8_t T_NET       = 0x08;
static const uint8_t T_HEX       = 0x09;
static const uint8_t T_DATE      = 0x0A;
static const uint8_t T_REPEAT    = 0x0B;
static const uint8_t T_COMMON    = 0x0C;
static const uint8_t T_BIGINT    = 0x0D;
static const uint8_t T_PREFIX_MO = 0x0E;
static const uint8_t T_PCT       = 0x0F;
static const uint8_t T_AMP       = 0x10;
static const uint8_t T_EQ        = 0x11;
static const uint8_t T_SLASH     = 0x12;
static const uint8_t T_DOT       = 0x13;
static const uint8_t T_COLON     = 0x14;
static const uint8_t T_DASH      = 0x15;
static const uint8_t T_UNDER     = 0x16;
static const uint8_t T_ZERO      = 0x17;

static inline void emit_digits(vector<uint8_t> &out, uint64_t v, int width) {
    char tmp[24]; int n = 0;
    if (v == 0) tmp[n++] = '0';
    else while (v) { tmp[n++] = char('0' + (v % 10)); v /= 10; }
    for (int k = n; k < width; ++k) out.push_back('0');
    for (int k = n - 1; k >= 0; --k) out.push_back(uint8_t(tmp[k]));
}

static inline int hexval(uint8_t c) {
    if (c >= '0' && c <= '9') return c - '0';
    if (c >= 'a' && c <= 'f') return c - 'a' + 10;
    if (c >= 'A' && c <= 'F') return c - 'A' + 10;
    return -1;
}

static inline size_t scan_numeric_special(const uint8_t* p, size_t n) {
    size_t i = 0;
#if defined(__AVX2__)
    const __m256i vzero = _mm256_set1_epi8('0');
    const __m256i vnine = _mm256_set1_epi8(9);
    const __m256i vpref = _mm256_set1_epi8((char)PREFIX);
    for (; i + 32 <= n; i += 32) {
        const __m256i v = _mm256_loadu_si256(reinterpret_cast<const __m256i*>(p + i));
        const __m256i x = _mm256_sub_epi8(v, vzero);
        __m256i m = _mm256_cmpeq_epi8(_mm256_min_epu8(x, vnine), x);
        m = _mm256_or_si256(m, _mm256_cmpeq_epi8(v, vpref));
        const unsigned mask = (unsigned)_mm256_movemask_epi8(m);
        if (mask) return i + (size_t)__builtin_ctz(mask);
    }
#endif
    for (; i < n; ++i) {
        uint8_t c = p[i];
        if ((uint8_t)(c - '0') <= 9 || c == PREFIX) return i;
    }
    return n;
}

static inline size_t find_url_pat(const uint8_t* d, size_t n, const char* pat, size_t plen, size_t from) {
    if (from + plen > n) return n;
    const uint8_t* q = (const uint8_t*)memmem(d + from, n - from, pat, plen);
    return q ? (size_t)(q - d) : n;
}

static inline bool valid_url_at(const uint8_t* d, size_t n, size_t pos) {
    if (pos + 7 <= n && memcmp(d + pos, "http://", 7) == 0) return true;
    if (pos + 8 <= n && memcmp(d + pos, "https://", 8) == 0) return true;
    if (pos + 4 <= n && memcmp(d + pos, "www.", 4) == 0) return true;
    return false;
}

static inline size_t find_next_url_fast(const uint8_t* d, size_t n, size_t from) {
    size_t i = from;
#if defined(__AVX2__)
    const __m256i vp1 = _mm256_set1_epi32(0x70747468); // "http"
    const __m256i vp2 = _mm256_set1_epi32(0x2e777777); // "www."
    for (; i + 35 <= n; i += 32) {
        const __m256i a0 = _mm256_loadu_si256(reinterpret_cast<const __m256i*>(d + i));
        const __m256i a1 = _mm256_loadu_si256(reinterpret_cast<const __m256i*>(d + i + 1));
        const __m256i a2 = _mm256_loadu_si256(reinterpret_cast<const __m256i*>(d + i + 2));
        const __m256i a3 = _mm256_loadu_si256(reinterpret_cast<const __m256i*>(d + i + 3));
        unsigned m = ((unsigned)_mm256_movemask_epi8(_mm256_cmpeq_epi32(a0, vp1)) & 0x11111111u);
        m |= ((unsigned)_mm256_movemask_epi8(_mm256_cmpeq_epi32(a1, vp1)) & 0x11111111u) << 1;
        m |= ((unsigned)_mm256_movemask_epi8(_mm256_cmpeq_epi32(a2, vp1)) & 0x11111111u) << 2;
        m |= ((unsigned)_mm256_movemask_epi8(_mm256_cmpeq_epi32(a3, vp1)) & 0x11111111u) << 3;
        m |= ((unsigned)_mm256_movemask_epi8(_mm256_cmpeq_epi32(a0, vp2)) & 0x11111111u);
        m |= ((unsigned)_mm256_movemask_epi8(_mm256_cmpeq_epi32(a1, vp2)) & 0x11111111u) << 1;
        m |= ((unsigned)_mm256_movemask_epi8(_mm256_cmpeq_epi32(a2, vp2)) & 0x11111111u) << 2;
        m |= ((unsigned)_mm256_movemask_epi8(_mm256_cmpeq_epi32(a3, vp2)) & 0x11111111u) << 3;
        while (m) {
            int off = __builtin_ctz(m);
            size_t pos = i + (size_t)off;
            if (valid_url_at(d, n, pos)) return pos;
            m &= m - 1;
        }
    }
#endif
    for (; i < n; ++i) {
        uint8_t c = d[i];
        if ((c == 'h' && i + 4 <= n && memcmp(d + i, "http", 4) == 0) ||
            (c == 'w' && i + 4 <= n && memcmp(d + i, "www.", 4) == 0)) {
            if (valid_url_at(d, n, i)) return i;
        }
    }
    return n;
}

// Fixed-width fast path for small numbers: single byte token for 0..15
static bool numeric_encode(const vector<uint8_t> &in, vector<uint8_t> &out) {
    out.clear();
    out.reserve(in.size() + in.size() / 48 + 32);
    const size_t n = in.size();
    size_t i = 0;
    bool have_prev = false;
    uint64_t prev_val = 0;
    uint32_t prev_len = 0;
    // Track a small "recent token" dictionary for identifiers (last 8 seen numeric strings)
    static const int RD = 8;
    uint64_t recent[RD]; uint32_t recent_len[RD]; int recent_n = 0; int recent_head = 0;

    auto find_recent = [&](uint64_t v, uint32_t len) -> int {
        for (int k = 0; k < recent_n; ++k) {
            int idx = (recent_head - 1 - k + RD * 4) % RD;
            if (recent[idx] == v && recent_len[idx] == len) return k;
        }
        return -1;
    };
    auto push_recent = [&](uint64_t v, uint32_t len) {
        recent[recent_head] = v;
        recent_len[recent_head] = len;
        recent_head = (recent_head + 1) % RD;
        if (recent_n < RD) recent_n++;
    };

    size_t pos_url = find_next_url_fast(in.data(), n, 0);
    while (i < n) {
        if (pos_url < i) pos_url = find_next_url_fast(in.data(), n, i);
        size_t next_url = pos_url;
        size_t ev = i + scan_numeric_special(in.data() + i, n - i);
        if (next_url < ev) ev = next_url;
        if (ev > i) {
            out.insert(out.end(), in.begin() + (ptrdiff_t)i, in.begin() + (ptrdiff_t)ev);
            i = ev;
        }
        if (i >= n) break;
        if (i == next_url) {
            if (i + 8 <= n && memcmp(in.data() + i, "https://", 8) == 0) {
                out.push_back(PREFIX); out.push_back(T_HTTPS); i += 8;
            } else if (i + 7 <= n && memcmp(in.data() + i, "http://", 7) == 0) {
                out.push_back(PREFIX); out.push_back(T_HTTP); i += 7;
            } else {
                out.push_back(PREFIX); out.push_back(T_WWW); i += 4;
            }
            pos_url = find_next_url_fast(in.data(), n, i);
            continue;
        }
        uint8_t c = in[i];
        if (c == PREFIX) {
            out.push_back(PREFIX); out.push_back(T_LITERAL); i++;
            continue;
        }

        // Hex 0x... token (disabled: stored nibbles lose digit case)
        if (false && c == '0' && i + 2 < n && (in[i+1] == 'x' || in[i+1] == 'X')) {
            size_t j = i + 2;
            while (j < n && hexval(in[j]) >= 0) j++;
            size_t hlen = j - (i + 2);
            if (hlen >= 4 && hlen <= 64) {
                out.push_back(PREFIX);
                out.push_back(T_HEX);
                out.push_back(uint8_t(in[i+1]));
                push_varint(out, uint32_t(hlen));
                size_t k = i + 2;
                while (k < j) {
                    int hi = hexval(in[k]);
                    if (k + 1 < j) {
                        int lo = hexval(in[k+1]);
                        out.push_back(uint8_t((hi << 4) | lo));
                        k += 2;
                    } else {
                        out.push_back(uint8_t(hi << 4));
                        k += 1;
                    }
                }
                i = j;
                continue;
            }
        }

        // Date YYYY-MM-DD or YYYY/MM/DD
        if (c >= '0' && c <= '9' && i + 10 <= n) {
            bool date_like = false;
            uint8_t sep = 0;
            if (in[i+4] == '-' && in[i+7] == '-') { date_like = true; sep = '-'; }
            else if (in[i+4] == '/' && in[i+7] == '/') { date_like = true; sep = '/'; }
            if (date_like) {
                bool ok = true;
                for (int k = 0; k < 4; ++k) if (in[i+k] < '0' || in[i+k] > '9') { ok = false; break; }
                if (ok) for (int k = 5; k < 7; ++k) if (in[i+k] < '0' || in[i+k] > '9') { ok = false; break; }
                if (ok) for (int k = 8; k < 10; ++k) if (in[i+k] < '0' || in[i+k] > '9') { ok = false; break; }
                if (ok && i + 10 < n && in[i+10] >= '0' && in[i+10] <= '9') ok = false;
                if (ok) {
                    uint32_t y = (in[i]-'0')*1000 + (in[i+1]-'0')*100 + (in[i+2]-'0')*10 + (in[i+3]-'0');
                    uint32_t mo = (in[i+5]-'0')*10 + (in[i+6]-'0');
                    uint32_t dd = (in[i+8]-'0')*10 + (in[i+9]-'0');
                    out.push_back(PREFIX);
                    out.push_back(T_DATE);
                    out.push_back(sep);
                    push_varint(out, y);
                    out.push_back(uint8_t(mo));
                    out.push_back(uint8_t(dd));
                    i += 10;
                    continue;
                }
            }
        }

        // Digits run
        if (c >= '0' && c <= '9') {
            size_t j = i;
            while (j < n && in[j] >= '0' && in[j] <= '9') j++;
            size_t len = j - i;
            if (len >= 4 && len <= 18) {
                uint64_t v = 0;
                bool fits = true;
                for (size_t k = i; k < j; ++k) {
                    uint64_t nv = v * 10 + uint64_t(in[k] - '0');
                    if (nv / 10 != v) { fits = false; break; }
                    v = nv;
                }
                if (fits && v < (uint64_t(1) << 60)) {
                    // recent dictionary check first
                    int rk = find_recent(v, uint32_t(len));
                    if (rk >= 0) {
                        out.push_back(PREFIX);
                        out.push_back(T_REPEAT);
                        out.push_back(uint8_t(rk));
                        prev_val = v; prev_len = uint32_t(len); have_prev = true;
                        push_recent(v, uint32_t(len));
                        i = j;
                        continue;
                    }
                    if (have_prev) {
                        int64_t d = int64_t(v) - int64_t(prev_val);
                        uint32_t z = zigzag(d);
                        if (d >= -32768 && d <= 32767) {
                            out.push_back(PREFIX);
                            out.push_back(T_DELTA);
                            push_varint(out, z);
                            out.push_back(uint8_t(len));
                            prev_val = v;
                            prev_len = uint32_t(len);
                            push_recent(v, uint32_t(len));
                            i = j;
                            continue;
                        }
                    }
                    out.push_back(PREFIX);
                    out.push_back(T_DIGITS);
                    push_varint(out, uint32_t(len));
                    out.insert(out.end(), in.begin() + i, in.begin() + j);
                    prev_val = v;
                    prev_len = uint32_t(len);
                    have_prev = true;
                    push_recent(v, uint32_t(len));
                    i = j;
                    continue;
                }
            }
            out.insert(out.end(), in.begin() + i, in.begin() + j);
            i = j;
            continue;
        }
        out.push_back(c);
        i++;
    }
    return true;
}

static bool numeric_decode(const vector<uint8_t> &in, vector<uint8_t> &out) {
    out.clear();
    out.reserve(in.size() + in.size() / 8 + 32);
    const size_t n = in.size();
    size_t i = 0;
    bool have_prev = false;
    uint64_t prev_val = 0;
    uint32_t prev_len = 0;
    static const int RD = 8;
    uint64_t recent[RD]; uint32_t recent_len[RD]; int recent_n = 0; int recent_head = 0;
    auto push_recent = [&](uint64_t v, uint32_t len) {
        recent[recent_head] = v;
        recent_len[recent_head] = len;
        recent_head = (recent_head + 1) % RD;
        if (recent_n < RD) recent_n++;
    };
    auto get_recent = [&](int k, uint64_t &v, uint32_t &len) -> bool {
        if (k < 0 || k >= recent_n) return false;
        int idx = (recent_head - 1 - k + RD * 4) % RD;
        v = recent[idx]; len = recent_len[idx];
        return true;
    };

    while (i < n) {
        const uint8_t* pp = (const uint8_t*)memchr(in.data() + i, PREFIX, n - i);
        if (!pp) {
            out.insert(out.end(), in.begin() + (ptrdiff_t)i, in.end());
            break;
        }
        size_t pos = (size_t)(pp - in.data());
        if (pos > i) {
            out.insert(out.end(), in.begin() + (ptrdiff_t)i, in.begin() + (ptrdiff_t)pos);
            i = pos;
        }
        i++;
        if (i >= n) return false;
        uint8_t t = in[i++];

        if (t == T_LITERAL) {
            out.push_back(PREFIX);
        } else if (t == T_HTTP) {
            static const char s[] = "http://";
            out.insert(out.end(), s, s + 7);
        } else if (t == T_HTTPS) {
            static const char s[] = "https://";
            out.insert(out.end(), s, s + 8);
        } else if (t == T_WWW) {
            static const char s[] = "www.";
            out.insert(out.end(), s, s + 4);
        } else if (t == T_COM) {
            static const char s[] = ".com";
            out.insert(out.end(), s, s + 4);
        } else if (t == T_ORG) {
            static const char s[] = ".org";
            out.insert(out.end(), s, s + 4);
        } else if (t == T_NET) {
            static const char s[] = ".net";
            out.insert(out.end(), s, s + 4);
        } else if (t == T_DIGITS) {
            uint32_t len;
            if (!read_varint(in, i, len)) return false;
            if (len > 0xFFFF) return false;
            if (i + len > n) return false;
            if (len >= 4 && len <= 18) {
                uint64_t v = 0;
                bool fits = true;
                for (uint32_t k = 0; k < len; ++k) {
                    uint64_t nv = v * 10 + uint64_t(in[i + k] - '0');
                    if (nv / 10 != v) { fits = false; break; }
                    v = nv;
                }
                if (fits) {
                    prev_val = v; prev_len = len; have_prev = true;
                    push_recent(v, len);
                }
            }
            out.insert(out.end(), in.begin() + i, in.begin() + i + len);
            i += len;
        } else if (t == T_DELTA) {
            uint32_t z;
            if (!read_varint(in, i, z)) return false;
            if (i >= n) return false;
            uint8_t width = in[i++];
            if (!have_prev) return false;
            int64_t d = unzigzag(z);
            int64_t v = int64_t(prev_val) + d;
            if (v < 0) return false;
            emit_digits(out, uint64_t(v), width);
            prev_val = uint64_t(v);
            prev_len = width;
            push_recent(uint64_t(v), width);
        } else if (t == T_REPEAT) {
            if (i >= n) return false;
            uint8_t k = in[i++];
            uint64_t v; uint32_t len;
            if (!get_recent(k, v, len)) return false;
            emit_digits(out, v, len);
            prev_val = v; prev_len = len; have_prev = true;
            push_recent(v, len);
        } else if (t == T_HEX) {
            if (i >= n) return false;
            uint8_t xch = in[i++];
            uint32_t hlen;
            if (!read_varint(in, i, hlen)) return false;
            if (hlen > 128) return false;
            out.push_back('0'); out.push_back(xch);
            uint32_t pairs = hlen / 2;
            for (uint32_t k = 0; k < pairs; ++k) {
                if (i >= n) return false;
                uint8_t b = in[i++];
                static const char hd[] = "0123456789abcdef";
                out.push_back(uint8_t(hd[b >> 4]));
                out.push_back(uint8_t(hd[b & 15]));
            }
            if (hlen & 1) {
                if (i >= n) return false;
                uint8_t b = in[i++];
                static const char hd[] = "0123456789abcdef";
                out.push_back(uint8_t(hd[b >> 4]));
            }
        } else if (t == T_DATE) {
            if (i >= n) return false;
            uint8_t sep = in[i++];
            uint32_t y;
            if (!read_varint(in, i, y)) return false;
            if (i + 1 >= n) return false;
            uint8_t mo = in[i++];
            uint8_t dd = in[i++];
            char buf[10];
            buf[0] = char('0' + (y / 1000) % 10);
            buf[1] = char('0' + (y / 100) % 10);
            buf[2] = char('0' + (y / 10) % 10);
            buf[3] = char('0' + y % 10);
            buf[4] = char(sep);
            buf[5] = char('0' + (mo / 10) % 10);
            buf[6] = char('0' + mo % 10);
            buf[7] = char(sep);
            buf[8] = char('0' + (dd / 10) % 10);
            buf[9] = char('0' + dd % 10);
            out.insert(out.end(), buf, buf + 10);
        } else {
            return false;
        }
    }
    return true;
}


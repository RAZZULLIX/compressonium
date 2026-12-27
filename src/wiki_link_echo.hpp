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
namespace wiki_link_echo {
using namespace std;

static vector<uint8_t> read_all(const string &path) {
    ifstream f(path, ios::binary);
    if (!f) { cerr << "cannot open " << path << "\n"; exit(1); }
    return vector<uint8_t>((istreambuf_iterator<char>(f)), istreambuf_iterator<char>());
}
static void write_all(const string &path, const vector<uint8_t> &v) {
    ofstream f(path, ios::binary);
    if (!f) { cerr << "cannot write " << path << "\n"; exit(1); }
    f.write(reinterpret_cast<const char*>(v.data()), (streamsize)v.size());
}

static const uint8_t ESC = 0x01;

static inline bool is_link_char(uint8_t c) {
    return c != '[' && c != ']' && c != '\n' && c != 0;
}

static inline void emit_escaped(vector<uint8_t> &out, const uint8_t *p, size_t len) {
    for (size_t i = 0; i < len; i++) {
        uint8_t c = p[i];
        if (c == ESC) { out.push_back(ESC); out.push_back(0x00); }
        else out.push_back(c);
    }
}

static inline size_t esc_len(const uint8_t *p, size_t len) {
    size_t c = 0;
    for (size_t x = 0; x < len; x++) c += (p[x] == ESC) ? 2 : 1;
    return c;
}

static bool find_sub(const uint8_t *hay, size_t hlen, const uint8_t *needle, size_t nlen, size_t &pos) {
    if (nlen == 0 || nlen > hlen) return false;
    for (size_t i = 0; i + nlen <= hlen; i++) {
        if (memcmp(hay + i, needle, nlen) == 0) { pos = i; return true; }
    }
    return false;
}

static size_t longest_common_prefix(const uint8_t *L, size_t Llen, const uint8_t *T, size_t Tlen) {
    size_t m = min(Llen, Tlen);
    if (m == 0) return 0;
    size_t lo = 0, hi = m;
    while (lo < hi) {
        size_t mid = (lo + hi + 1) / 2;
        if (memcmp(L, T, mid) == 0) lo = mid;
        else hi = mid - 1;
    }
    return lo;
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
        v |= (size_t)(b & 0x7F) << shift;
        if (b < 0x80) return true;
        shift += 7;
        if (shift > 63) return false;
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
    size_t n = in.size();
    size_t i = 0;
    while (i < n) {
        if (in[i] == '[' && i + 1 < n && in[i+1] == '[') {
            size_t j = i + 2;
            size_t tstart = j;
            while (j < n && is_link_char(in[j]) && in[j] != '|') j++;
            size_t tend = j;
            if (j < n && in[j] == '|' && tend > tstart) {
                size_t lstart = j + 1;
                size_t k = lstart;
                while (k < n && is_link_char(in[k]) && in[k] != ']') k++;
                if (k + 1 < n && in[k] == ']' && in[k+1] == ']' && k > lstart) {
                    size_t lend = k;
                    const uint8_t* T = in.data() + tstart;
                    size_t Tlen = tend - tstart;
                    const uint8_t* L = in.data() + lstart;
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
                        // For each possible start in T, find common substring with L.
                        // Cap search to avoid O(n^2) blowups: limit to lengths where savings possible.
                        size_t bestK = 0, bestPos = 0, bestTStart = 0;
                        size_t bestCost7 = bestCost;
                        size_t maxK = min(Tlen, Llen);
                        // Find longest common substring via DP would be O(Tlen*Llen); limit.
                        // Use heuristic: try starts in L within first 64 bytes and T starts within first 64.
                        size_t limitL = min(Llen, (size_t)256);
                        size_t limitT = min(Tlen, (size_t)256);
                        // Simple approach: for each pair (iL, iT), compute common prefix length.
                        // Prune: only consider if k >= 4 and saves.
                        for (size_t iL = 0; iL < limitL; iL++) {
                            for (size_t iT = 0; iT < limitT; iT++) {
                                size_t kk = 0;
                                while (kk < maxK && iL + kk < Llen && iT + kk < Tlen
                                       && L[iL + kk] == T[iT + kk]) kk++;
                                if (kk < 4) continue;
                                size_t pre = iL;
                                size_t suf = Llen - iL - kk;
                                // Cost: prefix + ESC 07 + varint(iT) + varint(kk) + suffix
                                size_t c = esc_len(L, pre) + 1 + varint_len(iT) + varint_len(kk)
                                           + esc_len(L + iL + kk, suf);
                                if (c < bestCost7) {
                                    bestCost7 = c;
                                    bestK = kk;
                                    bestPos = iL;
                                    bestTStart = iT;
                                }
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
        uint8_t c = in[i];
        if (c == ESC) { out.push_back(ESC); out.push_back(0x00); }
        else out.push_back(c);
        i++;
    }
}

static void decode(const vector<uint8_t> &in, vector<uint8_t> &out) {
    out.clear();
    out.reserve(in.size());
    size_t n = in.size();
    size_t i = 0;
    while (i < n) {
        if (in[i] == '[' && i + 1 < n && in[i+1] == '[') {
            size_t j = i + 2;
            vector<uint8_t> target;
            bool ok = true;
            while (j < n) {
                if (in[j] == ESC) {
                    if (j + 1 >= n) { ok = false; break; }
                    if (in[j+1] == 0x00) { target.push_back(ESC); j += 2; }
                    else { ok = false; break; }
                } else if (in[j] == '|') break;
                else if (in[j] == ']' || in[j] == '[' || in[j] == '\n' || in[j] == 0) { ok = false; break; }
                else { target.push_back(in[j]); j++; }
            }
            if (ok && j < n && in[j] == '|' && !target.empty()) {
                size_t k = j + 1;
                vector<uint8_t> pre;
                size_t m = k;
                bool handled = false;
                while (m < n) {
                    if (in[m] == ESC) {
                        if (m + 1 >= n) break;
                        uint8_t b = in[m+1];
                        if (b == 0x00) { pre.push_back(ESC); m += 2; continue; }
                        auto emit_link = [&](const vector<uint8_t> &label) {
                            out.push_back('['); out.push_back('[');
                            out.insert(out.end(), target.begin(), target.end());
                            out.push_back('|');
                            out.insert(out.end(), label.begin(), label.end());
                            out.push_back(']'); out.push_back(']');
                        };
                        auto read_suffix = [&](size_t start, vector<uint8_t> &suf, size_t &endpos) -> bool {
                            size_t s = start;
                            while (s < n) {
                                if (in[s] == ESC) {
                                    if (s + 1 < n && in[s+1] == 0x00) { suf.push_back(ESC); s += 2; }
                                    else return false;
                                } else if (s + 1 < n && in[s] == ']' && in[s+1] == ']') {
                                    endpos = s;
                                    return true;
                                } else if (in[s] == ']' || in[s] == '[') {
                                    return false;
                                } else { suf.push_back(in[s]); s++; }
                            }
                            return false;
                        };
                        if (b == 0x01) {
                            if (m + 3 < n && in[m+2] == ']' && in[m+3] == ']') {
                                vector<uint8_t> label = target;
                                emit_link(label);
                                i = m + 4;
                                handled = true;
                            }
                            break;
                        }
                        if (b == 0x02) {
                            vector<uint8_t> suf; size_t endpos = 0;
                            if (read_suffix(m + 2, suf, endpos)) {
                                vector<uint8_t> label = target;
                                label.insert(label.end(), suf.begin(), suf.end());
                                emit_link(label);
                                i = endpos + 2;
                                handled = true;
                            }
                            break;
                        }
                        if (b == 0x03) {
                            if (m + 3 < n && in[m+2] == ']' && in[m+3] == ']') {
                                vector<uint8_t> label = pre;
                                label.insert(label.end(), target.begin(), target.end());
                                emit_link(label);
                                i = m + 4;
                                handled = true;
                            }
                            break;
                        }
                        if (b == 0x04) {
                            vector<uint8_t> suf; size_t endpos = 0;
                            if (read_suffix(m + 2, suf, endpos)) {
                                vector<uint8_t> label = pre;
                                label.insert(label.end(), target.begin(), target.end());
                                label.insert(label.end(), suf.begin(), suf.end());
                                emit_link(label);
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
                            vector<uint8_t> suf; size_t endpos = 0;
                            if (read_suffix(pos, suf, endpos)) {
                                vector<uint8_t> label;
                                label.insert(label.end(), target.begin(), target.begin() + p);
                                label.insert(label.end(), suf.begin(), suf.end());
                                emit_link(label);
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
                            if (pos + 1 < n && in[pos] == ']' && in[pos+1] == ']') {
                                vector<uint8_t> label;
                                label.insert(label.end(), pre.begin(), pre.end());
                                label.insert(label.end(), target.end() - sz, target.end());
                                emit_link(label);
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
                            if (tpos + klen > target.size() || klen == 0) break;
                            vector<uint8_t> suf; size_t endpos = 0;
                            if (read_suffix(pos, suf, endpos)) {
                                vector<uint8_t> label = pre;
                                label.insert(label.end(), target.begin() + tpos,
                                             target.begin() + tpos + klen);
                                label.insert(label.end(), suf.begin(), suf.end());
                                emit_link(label);
                                i = endpos + 2;
                                handled = true;
                            }
                            break;
                        }
                        pre.push_back(ESC); m++;
                        continue;
                    } else if (m + 1 < n && in[m] == ']' && in[m+1] == ']') {
                        vector<uint8_t> label = pre;
                        out.push_back('['); out.push_back('[');
                        out.insert(out.end(), target.begin(), target.end());
                        out.push_back('|');
                        out.insert(out.end(), label.begin(), label.end());
                        out.push_back(']'); out.push_back(']');
                        i = m + 2;
                        handled = true;
                        break;
                    } else if (in[m] == ']' || in[m] == '[') {
                        break;
                    } else {
                        pre.push_back(in[m]); m++;
                    }
                }
                if (handled) continue;
            }
        }
        if (in[i] == ESC) {
            if (i + 1 < n && in[i+1] == 0x00) { out.push_back(ESC); i += 2; continue; }
            out.push_back(ESC); i++; continue;
        }
        out.push_back(in[i]);
        i++;
    }
}

} // namespace wiki_link_echo
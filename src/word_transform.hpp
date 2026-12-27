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
namespace word_transform {
using namespace std;

static inline bool is_letter(unsigned char c) {
    return (c >= 'A' && c <= 'Z') || (c >= 'a' && c <= 'z');
}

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

static void put16(vector<uint8_t> &o, uint32_t v) {
    o.push_back((uint8_t)(v & 255)); o.push_back((uint8_t)((v >> 8) & 255));
}
static uint32_t get16(const vector<uint8_t> &b, size_t &p) {
    if (p + 2 > b.size()) exit(1);
    uint32_t v = b[p] | ((uint32_t)b[p + 1] << 8); p += 2; return v;
}

struct Entry { string s; uint32_t freq; };

// Token layout:
//   0x00..0x7F : literal bytes (ASCII, including NUL)
//   0x80..0xBF : one-byte dictionary code (64 codes, ids 0..63)
//   0xC0..0xDF : two-byte dictionary code (32*256 = 8192 codes, ids 64..8255)
//   0xE0..0xFE : reserved / unused (treated as error on decode)
//   0xFF       : escape: next byte is a literal high byte (>=0x80)
static const uint32_t ONE_CODES = 64;
static const uint32_t TWO_CODES = 32 * 256;
static const uint32_t MAX_DICT = ONE_CODES + TWO_CODES;

static void encode(const vector<uint8_t> &in, vector<uint8_t> &out) {
    const size_t n = in.size();
    unordered_map<string, uint32_t> wfreq, bfreq;
    wfreq.reserve(n / 6 + 64);
    bfreq.reserve(n / 24 + 64);

    size_t prev_ws = SIZE_MAX, prev_we = SIZE_MAX;
    for (size_t i = 0; i < n; ) {
        if (!is_letter(in[i])) { ++i; continue; }
        size_t j = i;
        while (j < n && is_letter(in[j]) && j - i <= 32) ++j;
        size_t len = j - i;
        if (len >= 1 && len <= 32) {
            string w(reinterpret_cast<const char*>(&in[i]), len);
            ++wfreq[w];
            if (prev_we != SIZE_MAX && i == prev_we + 1 && prev_we < n && in[prev_we] == ' ') {
                string bw(reinterpret_cast<const char*>(&in[prev_ws]), prev_we - prev_ws);
                bw.push_back(' ');
                bw.append(w);
                ++bfreq[bw];
            }
            prev_ws = i; prev_we = j;
        }
        i = (j > i ? j : i + 1);
    }

    vector<Entry> cand;
    cand.reserve(wfreq.size() + bfreq.size());
    for (auto &kv : wfreq) {
        if (kv.first.size() < 2 || kv.second < 2) continue;
        cand.push_back({kv.first, kv.second});
    }
    for (auto &kv : bfreq) {
        if (kv.second < 2) continue;
        cand.push_back({kv.first, kv.second});
    }

    auto gain1 = [](const Entry &e) -> int64_t {
        return (int64_t)e.freq * ((int64_t)e.s.size() - 1) - (int64_t)e.s.size() - 1;
    };
    auto gain2 = [](const Entry &e) -> int64_t {
        return (int64_t)e.freq * ((int64_t)e.s.size() - 2) - (int64_t)e.s.size() - 1;
    };

    sort(cand.begin(), cand.end(), [&](const Entry &a, const Entry &b) {
        int64_t ga = gain1(a), gb = gain1(b);
        if (ga != gb) return ga > gb;
        if (a.freq != b.freq) return a.freq > b.freq;
        return a.s < b.s;
    });

    vector<Entry> chosen;
    if (cand.size() <= ONE_CODES) {
        chosen = cand;
    } else {
        chosen.assign(cand.begin(), cand.begin() + ONE_CODES);
        vector<Entry> rest(cand.begin() + ONE_CODES, cand.end());
        sort(rest.begin(), rest.end(), [&](const Entry &a, const Entry &b) {
            int64_t ga = gain2(a), gb = gain2(b);
            if (ga != gb) return ga > gb;
            if (a.freq != b.freq) return a.freq > b.freq;
            return a.s < b.s;
        });
        for (auto &e : rest) {
            if (chosen.size() >= MAX_DICT) break;
            if (gain2(e) <= 0) break;
            chosen.push_back(e);
        }
    }

    unordered_map<string, uint32_t> index;
    index.reserve(chosen.size() * 2 + 8);
    for (size_t i = 0; i < chosen.size(); ++i) index[chosen[i].s] = (uint32_t)i;

    out.insert(out.end(), {'W', 'R', 'T', '4'});
    put16(out, (uint32_t)chosen.size());
    // Front-coded dictionary
    string prev;
    for (auto &e : chosen) {
        size_t common = 0;
        size_t lim = min(prev.size(), e.s.size());
        while (common < lim && prev[common] == e.s[common]) ++common;
        out.push_back((uint8_t)common);
        out.push_back((uint8_t)(e.s.size() - common));
        out.insert(out.end(), e.s.begin() + common, e.s.end());
        prev = e.s;
    }

    auto emit_id = [&](uint32_t id) {
        if (id < ONE_CODES) {
            out.push_back((uint8_t)(0x80 + id));
        } else {
            uint32_t v = id - ONE_CODES;
            out.push_back((uint8_t)(0xC0 + (v >> 8)));
            out.push_back((uint8_t)(v & 255));
        }
    };

    for (size_t i = 0; i < n; ) {
        if (is_letter(in[i])) {
            size_t j = i;
            while (j < n && is_letter(in[j]) && j - i <= 32) ++j;
            size_t len = j - i;
            if (len >= 1 && len <= 32 && j < n && in[j] == ' ') {
                size_t k = j + 1;
                if (k < n && is_letter(in[k])) {
                    size_t m = k;
                    while (m < n && is_letter(in[m]) && m - k <= 32) ++m;
                    size_t len2 = m - k;
                    if (len2 >= 1 && len2 <= 32) {
                        string bw(reinterpret_cast<const char*>(&in[i]), len);
                        bw.push_back(' ');
                        bw.append(reinterpret_cast<const char*>(&in[k]), len2);
                        auto it = index.find(bw);
                        if (it != index.end()) {
                            emit_id(it->second);
                            i = m;
                            continue;
                        }
                    }
                }
            }
            if (len >= 2 && len <= 32) {
                string w(reinterpret_cast<const char*>(&in[i]), len);
                auto it = index.find(w);
                if (it != index.end()) {
                    emit_id(it->second);
                    i = j;
                    continue;
                }
            }
        }
        uint8_t b = in[i++];
        if (b >= 0x80) { out.push_back(0xFF); out.push_back(b); }
        else out.push_back(b);
    }
}

static void decode(const vector<uint8_t> &in, vector<uint8_t> &out) {
    if (in.size() < 6 || memcmp(in.data(), "WRT4", 4) != 0) { cerr << "bad magic\n"; exit(1); }
    size_t p = 4;
    uint32_t k = get16(in, p);
    vector<string> dict(k);
    string prev;
    for (uint32_t i = 0; i < k; ++i) {
        if (p + 2 > in.size()) exit(1);
        uint8_t common = in[p++];
        uint8_t suffix = in[p++];
        if (p + suffix > in.size()) exit(1);
        if (common > prev.size()) exit(1);
        string s = prev.substr(0, common);
        s.append(reinterpret_cast<const char*>(&in[p]), suffix);
        p += suffix;
        dict[i] = s;
        prev = s;
    }
    while (p < in.size()) {
        uint8_t b = in[p++];
        if (b < 0x80) {
            out.push_back(b);
        } else if (b == 0xFF) {
            if (p >= in.size()) exit(1);
            out.push_back(in[p++]);
        } else if (b >= 0x80 && b < 0xC0) {
            uint32_t id = b - 0x80;
            if (id >= dict.size()) exit(1);
            out.insert(out.end(), dict[id].begin(), dict[id].end());
        } else if (b >= 0xC0 && b < 0xE0) {
            if (p >= in.size()) exit(1);
            uint32_t hi = b - 0xC0;
            uint32_t lo = in[p++];
            uint32_t id = ONE_CODES + (hi << 8) + lo;
            if (id >= dict.size()) exit(1);
            out.insert(out.end(), dict[id].begin(), dict[id].end());
        } else {
            cerr << "bad token\n"; exit(1);
        }
    }
}

} // namespace word_transform
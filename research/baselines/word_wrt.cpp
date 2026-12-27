// Copyright (c) 2026 LABORATORI RAZZULLIX SRL <https://laboratorirazzullix.it>
// SPDX-License-Identifier: GPL-3.0-or-later
//
// This file is part of Compressonium. It is free software: you can redistribute
// it and/or modify it under the terms of the GNU General Public License as
// published by the Free Software Foundation, either version 3 of the License,
// or (at your option) any later version. Distributed WITHOUT ANY WARRANTY;
// see LICENSE for the full terms.
#include <bits/stdc++.h>
using namespace std;

static bool is_letter(unsigned char c) {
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

struct DictEntry { string word; uint32_t freq; };

static void encode(const vector<uint8_t> &in, vector<uint8_t> &out) {
    unordered_map<string, uint32_t> freq;
    freq.reserve(in.size() / 8 + 64);
    const size_t n = in.size();
    for (size_t i = 0; i < n; ) {
        if (!is_letter(in[i])) { ++i; continue; }
        size_t j = i;
        while (j < n && is_letter(in[j]) && j - i <= 32) ++j;
        size_t len = j - i;
        if (len >= 3 && len <= 32) {
            string w(reinterpret_cast<const char*>(&in[i]), len);
            ++freq[w];
        }
        i = (j > i ? j : i + 1);
    }
    vector<DictEntry> cand;
    cand.reserve(freq.size());
    for (auto &kv : freq) {
        if (kv.second < 3) continue;
        uint64_t gain = (uint64_t)(kv.second - 1) * (kv.first.size() > 2 ? kv.first.size() - 2 : 1);
        if (gain > kv.first.size() + 8) cand.push_back({kv.first, kv.second});
    }
    sort(cand.begin(), cand.end(), [](const DictEntry &a, const DictEntry &b) {
        if (a.freq != b.freq) return a.freq > b.freq;
        if (a.word.size() != b.word.size()) return a.word.size() < b.word.size();
        return a.word < b.word;
    });
    if (cand.size() > 382) cand.resize(382);
    unordered_map<string, uint16_t> index;
    index.reserve(cand.size() * 2 + 8);
    for (size_t i = 0; i < cand.size(); ++i) index[cand[i].word] = (uint16_t)i;

    out.insert(out.end(), {'W', 'R', 'T', '1'});
    put16(out, (uint32_t)cand.size());
    for (auto &e : cand) {
        out.push_back((uint8_t)e.word.size());
        out.insert(out.end(), e.word.begin(), e.word.end());
    }
    for (size_t i = 0; i < n; ) {
        if (is_letter(in[i])) {
            size_t j = i;
            while (j < n && is_letter(in[j]) && j - i <= 32) ++j;
            size_t len = j - i;
            if (len >= 3 && len <= 32) {
                string w(reinterpret_cast<const char*>(&in[i]), len);
                auto it = index.find(w);
                if (it != index.end()) {
                    uint16_t id = it->second;
                    if (id < 126) out.push_back((uint8_t)(0x80 + id));
                    else { out.push_back(0xFE); out.push_back((uint8_t)(id - 126)); }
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
    if (in.size() < 6 || memcmp(in.data(), "WRT1", 4) != 0) { cerr << "bad magic\n"; exit(1); }
    size_t p = 4;
    uint32_t k = get16(in, p);
    vector<string> dict(k);
    for (uint32_t i = 0; i < k; ++i) {
        if (p >= in.size()) exit(1);
        uint8_t len = in[p++];
        if (p + len > in.size()) exit(1);
        dict[i].assign(reinterpret_cast<const char*>(&in[p]), len);
        p += len;
    }
    while (p < in.size()) {
        uint8_t b = in[p++];
        if (b < 0x80) out.push_back(b);
        else if (b == 0xFF) {
            if (p >= in.size()) exit(1);
            out.push_back(in[p++]);
        } else if (b == 0xFE) {
            if (p >= in.size()) exit(1);
            uint32_t id = 126u + in[p++];
            if (id >= dict.size()) exit(1);
            out.insert(out.end(), dict[id].begin(), dict[id].end());
        } else {
            uint32_t id = b - 0x80;
            if (id >= dict.size()) exit(1);
            out.insert(out.end(), dict[id].begin(), dict[id].end());
        }
    }
}

int main(int argc, char **argv) {
    if (argc != 4) { cerr << "usage: word_wrt c|d in out\n"; return 2; }
    string mode = argv[1];
    vector<uint8_t> in = read_all(argv[2]), out;
    if (mode == "c") encode(in, out);
    else if (mode == "d") decode(in, out);
    else return 2;
    write_all(argv[3], out);
    return 0;
}

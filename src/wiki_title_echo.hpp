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
namespace wiki_title_echo {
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

static const uint8_t ESC = 0xFF;
static const uint8_t M_T = 0x00;
static const uint8_t M_L = 0x01;
static const uint8_t M_ESC = 0xFF;

static inline bool is_lower_eq(const vector<uint8_t>& t, const uint8_t* p, size_t n) {
    // check p[0..n) lowercased matches t
    if (n != t.size()) return false;
    for (size_t i = 0; i < n; i++) {
        uint8_t c = p[i];
        if (c >= 'A' && c <= 'Z') c = c - 'A' + 'a';
        if (c != t[i]) return false;
    }
    return true;
}

static inline bool is_exact(const vector<uint8_t>& t, const uint8_t* p, size_t n) {
    if (n != t.size()) return false;
    return memcmp(p, t.data(), n) == 0;
}

// find substring in buffer starting at pos, up to end. returns pos or npos
static size_t find_sub(const vector<uint8_t>& buf, size_t start, const vector<uint8_t>& pat) {
    if (pat.empty()) return string::npos;
    if (buf.size() < pat.size() || start > buf.size() - pat.size()) return string::npos;
    const uint8_t* base = buf.data();
    size_t endpos = buf.size() - pat.size();
    for (size_t i = start; i <= endpos; i++) {
        if (base[i] == pat[0] && memcmp(base + i, pat.data(), pat.size()) == 0)
            return i;
    }
    return string::npos;
}

static void encode(const vector<uint8_t> &in, vector<uint8_t> &out) {
    out.clear();
    out.reserve(in.size() + in.size() / 8 + 16);

    const uint8_t* data = in.data();
    size_t n = in.size();

    vector<uint8_t> title;      // current title bytes (exact)
    vector<uint8_t> lower_t;    // lowercase variant
    bool in_title = false;
    bool have_title = false;

    const char* TAG_OPEN = "<title>";
    const char* TAG_CLOSE = "</title>";
    size_t TAG_OPEN_LEN = 7, TAG_CLOSE_LEN = 8;

    size_t i = 0;
    while (i < n) {
        // Check for title open tag when not in title
        if (!in_title && i + TAG_OPEN_LEN <= n &&
            memcmp(data + i, TAG_OPEN, TAG_OPEN_LEN) == 0) {
            // Emit the open tag literally
            out.insert(out.end(), data + i, data + i + TAG_OPEN_LEN);
            i += TAG_OPEN_LEN;
            in_title = true;
            title.clear();
            continue;
        }
        if (in_title) {
            // Check for close tag
            if (i + TAG_CLOSE_LEN <= n &&
                memcmp(data + i, TAG_CLOSE, TAG_CLOSE_LEN) == 0) {
                out.insert(out.end(), data + i, data + i + TAG_CLOSE_LEN);
                i += TAG_CLOSE_LEN;
                in_title = false;
                // compute lowercase
                lower_t = title;
                for (auto &c : lower_t) if (c >= 'A' && c <= 'Z') c = c - 'A' + 'a';
                have_title = !title.empty();
                continue;
            }
            // literal title char (escape if 0xFF)
            uint8_t c = data[i];
            title.push_back(c);
            if (c == ESC) { out.push_back(ESC); out.push_back(M_ESC); }
            else out.push_back(c);
            i++;
            continue;
        }

        // Outside title: try to replace title or lowercase occurrences
        if (have_title && !title.empty()) {
            size_t tl = title.size();
            if (i + tl <= n && is_exact(title, data + i, tl)) {
                out.push_back(ESC);
                out.push_back(M_T);
                i += tl;
                continue;
            }
            if (i + tl <= n && is_exact(lower_t, data + i, tl)) {
                out.push_back(ESC);
                out.push_back(M_L);
                i += tl;
                continue;
            }
        }

        uint8_t c = data[i];
        if (c == ESC) { out.push_back(ESC); out.push_back(M_ESC); }
        else out.push_back(c);
        i++;
    }
}

static void decode(const vector<uint8_t> &in, vector<uint8_t> &out) {
    out.clear();
    out.reserve(in.size());

    const uint8_t* data = in.data();
    size_t n = in.size();

    vector<uint8_t> title;
    vector<uint8_t> lower_t;
    bool in_title = false;
    bool have_title = false;

    const char* TAG_OPEN = "<title>";
    const char* TAG_CLOSE = "</title>";
    size_t TAG_OPEN_LEN = 7, TAG_CLOSE_LEN = 8;

    size_t i = 0;
    while (i < n) {
        if (!in_title && i + TAG_OPEN_LEN <= n &&
            memcmp(data + i, TAG_OPEN, TAG_OPEN_LEN) == 0) {
            out.insert(out.end(), data + i, data + i + TAG_OPEN_LEN);
            i += TAG_OPEN_LEN;
            in_title = true;
            title.clear();
            continue;
        }
        if (in_title) {
            if (i + TAG_CLOSE_LEN <= n &&
                memcmp(data + i, TAG_CLOSE, TAG_CLOSE_LEN) == 0) {
                out.insert(out.end(), data + i, data + i + TAG_CLOSE_LEN);
                i += TAG_CLOSE_LEN;
                in_title = false;
                lower_t = title;
                for (auto &c : lower_t) if (c >= 'A' && c <= 'Z') c = c - 'A' + 'a';
                have_title = !title.empty();
                continue;
            }
            uint8_t c = data[i];
            if (c == ESC && i + 1 < n) {
                uint8_t m = data[i+1];
                if (m == M_ESC) {
                    title.push_back(ESC);
                    out.push_back(ESC);
                    i += 2;
                    continue;
                }
                // In title region only M_ESC expected, but handle others literally
                title.push_back(m);
                out.push_back(m);
                i += 2;
                continue;
            }
            title.push_back(c);
            out.push_back(c);
            i++;
            continue;
        }

        // Outside title
        uint8_t c = data[i];
        if (c == ESC && i + 1 < n) {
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
            if (m == M_ESC) {
                out.push_back(ESC);
                i += 2;
                continue;
            }
            // unknown marker: emit literally
            out.push_back(c);
            out.push_back(m);
            i += 2;
            continue;
        }
        out.push_back(c);
        i++;
    }
}

} // namespace wiki_title_echo
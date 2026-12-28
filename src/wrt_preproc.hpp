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
#include <unistd.h>
#include "repo_paths.hpp"
#include "third_party/fx2wrt/preprocessor.h"
#include "third_party/fx2wrt/dictionary.h"
#include <zlib.h>

// Reversible WRT/dictionary preprocessing adapted from fx2-cmix-transformer
// (GPLv3, vendored under src/third_party/fx2wrt). The dictionary is stored as
// a decompressor-side asset (src/third_party/fx2wrt/english.dic.zlib).
static inline string wrt_dict_path() {
    return repo_paths::find_readable("COMPRESSONIUM_FX2_DICT",
        {"src/third_party/fx2wrt/english.dic.zlib",
         "../src/third_party/fx2wrt/english.dic.zlib",
         "fx2wrt/english.dic.zlib",
         "src/third_party/fx2wrt/english.dic",
         "../src/third_party/fx2wrt/english.dic",
         "fx2wrt/english.dic"},
        "src/third_party/fx2wrt/english.dic.zlib");
}
static inline FILE* wrt_open_dict() {
    string p = wrt_dict_path();
    if (p.size() >= 5 && p.substr(p.size() - 5) == ".zlib") {
        ifstream f(p, ios::binary);
        if (!f) { cerr << "cannot open compressed fx2 dictionary: " << p << "\n"; exit(1); }
        vector<uint8_t> comp((istreambuf_iterator<char>(f)), {});
        if (comp.size() < 8) { cerr << "truncated fx2 dictionary\n"; exit(1); }
        uint64_t raw_len = 0;
        for (int i = 0; i < 8; ++i) raw_len |= (uint64_t)comp[i] << (8 * i);
        if (raw_len == 0 || raw_len > (1ull << 26)) { cerr << "bad fx2 dictionary length\n"; exit(1); }
        vector<uint8_t> raw((size_t)raw_len);
        uLongf dest_len = (uLongf)raw_len;
        int zrc = uncompress(raw.data(), &dest_len, comp.data() + 8, (uLong)(comp.size() - 8));
        if (zrc != Z_OK || dest_len != (uLongf)raw_len) {
            cerr << "fx2 dictionary inflate failed rc=" << zrc << "\n";
            exit(1);
        }
        FILE* tf = tmpfile();
        if (!tf) { cerr << "wrt dictionary tmpfile failed\n"; exit(1); }
        if (!raw.empty()) fwrite(raw.data(), 1, raw.size(), tf);
        rewind(tf);
        return tf;
    }
    FILE* f = fopen(p.c_str(), "rb");
    if (!f) { cerr << "cannot open fx2 dictionary: " << p << "\n"; exit(1); }
    return f;
}
static inline vector<uint8_t> wrt_read_stream(FILE* f) {
    if (fflush(f) != 0) { cerr << "wrt fflush failed\n"; exit(1); }
    if (fseek(f, 0, SEEK_END) != 0) { cerr << "wrt fseek failed\n"; exit(1); }
    long n = ftell(f);
    if (n < 0) { cerr << "wrt ftell failed\n"; exit(1); }
    rewind(f);
    vector<uint8_t> out((size_t)n);
    if (n && fread(out.data(), 1, (size_t)n, f) != (size_t)n) {
        cerr << "wrt fread failed\n"; exit(1);
    }
    return out;
}
// Derive the WRT-encoded representation of the literal page boundary
// "</page>\n" from the pinned fx2wrt dictionary. The word encoder emits
// dictionary codes and encode_text applies a fixed byte permutation; probing
// the same encoder keeps the helper pattern synchronized with the dictionary.
static inline vector<uint8_t> wrt_page_boundary_pattern() {
    FILE* fin = tmpfile();
    FILE* fout = tmpfile();
    if (!fin || !fout) { cerr << "wrt pattern tmpfile failed\n"; exit(1); }
    const char probe[] = "</page>\n";
    if (fwrite(probe, 1, sizeof(probe) - 1, fin) != sizeof(probe) - 1) {
        cerr << "wrt pattern probe write failed\n"; exit(1);
    }
    fflush(fin); rewind(fin);
    FILE* dict = wrt_open_dict();
    {
        preprocessor::Dictionary d(dict, true, false);
        d.Encode(fin, static_cast<int>(sizeof(probe) - 1), fout);
    }
    fclose(dict);
    if (fflush(fout) != 0 || fseek(fout, 0, SEEK_END) != 0) {
        cerr << "wrt pattern probe seek failed\n"; exit(1);
    }
    long n = ftell(fout);
    if (n <= 0 || n > 8) { cerr << "wrt pattern probe bad length\n"; exit(1); }
    rewind(fout);
    vector<uint8_t> pat((size_t)n);
    if (fread(pat.data(), 1, (size_t)n, fout) != (size_t)n) {
        cerr << "wrt pattern probe read failed\n"; exit(1);
    }
    fclose(fin); fclose(fout);
    // Same byte permutation as preprocessor::encode_text.
    for (auto& c : pat) {
        if (c >= '{' && c < 127) c = static_cast<uint8_t>(c + ('P' - '{'));
        else if (c >= 'P' && c < 'T') c = static_cast<uint8_t>(c - ('P' - '{'));
        else if ((c >= ':' && c <= '?') || (c >= 'J' && c <= 'O')) c ^= 0x70;
        if (c == 'X' || c == '`') c ^= static_cast<uint8_t>('X' ^ '`');
    }
    return pat;
}

static inline void wrt_encode(const vector<uint8_t>& in, vector<uint8_t>& out) {
    FILE* fin = tmpfile();
    FILE* fout = tmpfile();
    if (!fin || !fout) { cerr << "wrt tmpfile failed\n"; exit(1); }
    if (!in.empty()) fwrite(in.data(), 1, in.size(), fin);
    rewind(fin);
    // 5-byte storage header expected by preprocessor::Decode (skipped on restore)
    fputc(0x80, fout); fputc(0, fout); fputc(0, fout); fputc(0, fout); fputc(0, fout);
    FILE* dict = wrt_open_dict();
    preprocessor::Encode(fin, fout, (unsigned long long)in.size(), dict);
    fclose(dict);
    out = wrt_read_stream(fout);
    fclose(fin);
    fclose(fout);
}
static inline void wrt_decode(const vector<uint8_t>& in, vector<uint8_t>& out) {
    FILE* fin = tmpfile();
    FILE* fout = tmpfile();
    if (!fin || !fout) { cerr << "wrt tmpfile failed\n"; exit(1); }
    if (!in.empty()) fwrite(in.data(), 1, in.size(), fin);
    fflush(fin);
    if (in.size() < 5) { cerr << "wrt stream too short\n"; exit(1); }
    fseek(fin, 5, SEEK_SET);
    FILE* dict = wrt_open_dict();
    preprocessor::Decode(fin, fout, dict);
    fclose(dict);
    out = wrt_read_stream(fout);
    fclose(fin);
    fclose(fout);
}

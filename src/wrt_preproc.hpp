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
#include "mcm084_par.hpp"
#include "process_util.hpp"
#include "third_party/fx2wrt/preprocessor.h"
#include "third_party/fx2wrt/dictionary.h"
#include <zlib.h>

// Reversible WRT/dictionary preprocessing adapted from fx2-cmix-transformer
// (GPLv3, vendored under src/third_party/fx2wrt). The dictionary is stored as
// a decompressor-side asset (src/third_party/fx2wrt/english.dic.zlib).
static inline string wrt_dict_path() {
    return repo_paths::find_readable("COMPRESSONIUM_FX2_DICT",
        {"src/third_party/fx2wrt/english.dic.mcm",
         "../src/third_party/fx2wrt/english.dic.mcm",
         "fx2wrt/english.dic.mcm",
         "src/third_party/fx2wrt/english.dic.zlib",
         "../src/third_party/fx2wrt/english.dic.zlib",
         "fx2wrt/english.dic.zlib",
         "src/third_party/fx2wrt/english.dic",
         "../src/third_party/fx2wrt/english.dic",
         "fx2wrt/english.dic"},
        "src/third_party/fx2wrt/english.dic.mcm");
}
static inline string& wrt_cached_raw_path() { static string p; return p; }
static inline bool& wrt_cached_is_temp() { static bool t = false; return t; }
static inline void wrt_cleanup_cached() {
    string& p = wrt_cached_raw_path();
    if (!p.empty() && wrt_cached_is_temp()) ::unlink(p.c_str());
    p.clear();
    wrt_cached_is_temp() = false;
}
static inline string wrt_materialize_raw_dict() {
    string& cached = wrt_cached_raw_path();
    if (!cached.empty()) return cached;
    string p = wrt_dict_path();
    bool is_mcm = p.size() >= 4 && p.substr(p.size() - 4) == ".mcm";
    bool is_zlib = p.size() >= 5 && p.substr(p.size() - 5) == ".zlib";
    if (!is_mcm && !is_zlib) { cached = p; wrt_cached_is_temp() = false; return cached; }
    ifstream f(p, ios::binary);
    if (!f) { cerr << "cannot open compressed fx2 dictionary: " << p << "\n"; exit(1); }
    vector<uint8_t> comp((istreambuf_iterator<char>(f)), {});
    if (comp.size() < 8) { cerr << "truncated fx2 dictionary\n"; exit(1); }
    uint64_t raw_len = 0;
    for (int i = 0; i < 8; ++i) raw_len |= (uint64_t)comp[i] << (8 * i);
    if (raw_len == 0 || raw_len > (1ull << 26)) { cerr << "bad fx2 dictionary length\n"; exit(1); }
    char out_tpl[] = "/tmp/fx2dictrawXXXXXX";
    int out_fd = mkstemp(out_tpl);
    if (out_fd < 0) { cerr << "fx2 dictionary temp failed\n"; exit(1); }
    close(out_fd);
    string outpath(out_tpl);
    if (is_zlib) {
        vector<uint8_t> raw((size_t)raw_len);
        uLongf dest_len = (uLongf)raw_len;
        int zrc = uncompress(raw.data(), &dest_len, comp.data() + 8, (uLong)(comp.size() - 8));
        if (zrc != Z_OK || dest_len != (uLongf)raw_len) {
            ::unlink(outpath.c_str());
            cerr << "fx2 dictionary inflate failed rc=" << zrc << "\n";
            exit(1);
        }
        ofstream of(outpath, ios::binary);
        if (!raw.empty()) of.write(reinterpret_cast<const char*>(raw.data()), (streamsize)raw.size());
        if (!of) { ::unlink(outpath.c_str()); cerr << "fx2 dictionary write failed\n"; exit(1); }
    } else {
        char body_tpl[] = "/tmp/fx2dictbodyXXXXXX";
        int body_fd = mkstemp(body_tpl);
        if (body_fd < 0) { ::unlink(outpath.c_str()); cerr << "fx2 mcm body temp failed\n"; exit(1); }
        close(body_fd);
        string bodypath(body_tpl);
        {
            ofstream bf(bodypath, ios::binary);
            bf.write(reinterpret_cast<const char*>(comp.data() + 8), (streamsize)(comp.size() - 8));
            if (!bf) { ::unlink(bodypath.c_str()); ::unlink(outpath.c_str()); cerr << "fx2 mcm body write failed\n"; exit(1); }
        }
        const string helper = mcm084p::path();
        const int rc = process_util::run(helper,
            {"bodydec_qz", "-", "-", "0", bodypath, outpath, to_string(raw_len)},
            {}, {}, {{"GLIBC_TUNABLES", "glibc.malloc.hugetlb=1"}}, true);
        ::unlink(bodypath.c_str());
        if (rc != 0) { ::unlink(outpath.c_str()); cerr << "fx2 mcm dictionary decode failed rc=" << rc << "\n"; exit(1); }
    }
    cached = outpath;
    wrt_cached_is_temp() = true;
    atexit(wrt_cleanup_cached);
    return cached;
}
static inline const string& wrt_dict_cached_path() {
    wrt_materialize_raw_dict();
    return wrt_cached_raw_path();
}
static inline FILE* wrt_open_dict() {
    const string& p = wrt_dict_cached_path();
    FILE* f = fopen(p.c_str(), "rb");
    if (!f) { cerr << "cannot open materialized fx2 dictionary: " << p << "\n"; exit(1); }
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
    if (!in.empty() && fwrite(in.data(), 1, in.size(), fin) != in.size()) {
        cerr << "wrt input write failed\n"; exit(1);
    }
    rewind(fin);
    // 5-byte storage header expected by preprocessor::Decode (skipped on restore)
    if (fputc(0x80, fout) == EOF || fputc(0, fout) == EOF || fputc(0, fout) == EOF ||
        fputc(0, fout) == EOF || fputc(0, fout) == EOF) {
        cerr << "wrt header write failed\n"; exit(1);
    }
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
    if (!in.empty() && fwrite(in.data(), 1, in.size(), fin) != in.size()) {
        cerr << "wrt input write failed\n"; exit(1);
    }
    if (fflush(fin) != 0) { cerr << "wrt input flush failed\n"; exit(1); }
    if (in.size() < 5) { cerr << "wrt stream too short\n"; exit(1); }
    if (fseek(fin, 5, SEEK_SET) != 0) { cerr << "wrt input seek failed\n"; exit(1); }
    FILE* dict = wrt_open_dict();
    preprocessor::Decode(fin, fout, dict);
    fclose(dict);
    out = wrt_read_stream(fout);
    fclose(fin);
    fclose(fout);
}

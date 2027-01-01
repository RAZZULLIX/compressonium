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
#include <limits.h>
#include <errno.h>
#include <sys/stat.h>
#include <atomic>
#include <thread>
#include <filesystem>
#include "repo_paths.hpp"
#include "process_util.hpp"

namespace mcm084p {

static inline string path() {
    const char* env = getenv("COMPRESSONIUM_MCM084");
    if (env && *env) return string(env);
    // Packed wrapper layout: helper dispatch lives beside the wrapper binary.
    for (const auto& root : repo_paths::search_roots()) {
        string packed = root + "/mcm084/mcm-text";
        if (repo_paths::is_executable(packed)) return packed;
    }
    return repo_paths::find_executable(nullptr,
        {"src/third_party/mcm084/mcm-text",
         "../src/third_party/mcm084/mcm-text",
         "mcm084/mcm-text"},
        "src/third_party/mcm084/mcm-text");
}

static inline bool run(const vector<uint8_t>& in, vector<uint8_t>& out, bool decompress,
                       const char* enc_args = "-q12 ") {
    char tmpl[] = "/tmp/cmpmcm084_XXXXXX";
    char* d = mkdtemp(tmpl);
    if (!d) return false;
    string dir(d);
    string ip = dir + "/data.bin", ap = dir + "/archive.mcm";
    string put_path = decompress ? ap : ip;
    {
        ofstream f(put_path, ios::binary);
        if (!f) { filesystem::remove_all(dir); return false; }
        f.write(reinterpret_cast<const char*>(in.data()), (streamsize)in.size());
        if (!f.good()) { filesystem::remove_all(dir); return false; }
    }
    const string hp = path();
    vector<string> args;
    if (!decompress) {
        istringstream iss(enc_args ? enc_args : "");
        string tok;
        while (iss >> tok) args.push_back(tok);
        args.push_back("data.bin");
        args.push_back("archive.mcm");
    } else {
        args = {"d", "archive.mcm", "out"};
    }
    const int rc = process_util::run(hp, args, dir, {}, {{"GLIBC_TUNABLES", "glibc.malloc.hugetlb=1"}}, true);
    if (rc != 0) {
        cerr << "mcm084: helper failed rc=" << rc << "\n";
        filesystem::remove_all(dir);
        return false;
    }
    string read_path = decompress ? ip : ap;
    ifstream f(read_path, ios::binary | ios::ate);
    if (!f) { filesystem::remove_all(dir); return false; }
    const streamoff sz = f.tellg();
    if (sz < 0) { filesystem::remove_all(dir); return false; }
    out.resize((size_t)sz);
    f.seekg(0, ios::beg);
    if (sz > 0) f.read(reinterpret_cast<char*>(out.data()), (streamsize)sz);
    if (!f) { filesystem::remove_all(dir); return false; }
    f.close();
    filesystem::remove_all(dir);
    return true;
}

static inline void put_u32(vector<uint8_t>& o, uint32_t v) {
    for (int i = 0; i < 4; ++i) o.push_back((uint8_t)(v >> (8 * i)));
}
static inline void put_u64(vector<uint8_t>& o, uint64_t v) {
    for (int i = 0; i < 8; ++i) o.push_back((uint8_t)(v >> (8 * i)));
}
static inline bool get_u32(const vector<uint8_t>& b, size_t& p, uint32_t& v) {
    if (p + 4 > b.size()) return false;
    v = 0;
    for (int i = 0; i < 4; ++i) v |= (uint32_t)b[p++] << (8 * i);
    return true;
}
static inline bool get_u64(const vector<uint8_t>& b, size_t& p, uint64_t& v) {
    if (p + 8 > b.size()) return false;
    v = 0;
    for (int i = 0; i < 8; ++i) v |= (uint64_t)b[p++] << (8 * i);
    return true;
}

static constexpr uint32_t kMaxSplits = 64;

static inline bool parse_splits(const string& s, uint32_t& out) {
    if (s.empty()) return false;
    char* end = nullptr;
    errno = 0;
    unsigned long v = strtoul(s.c_str(), &end, 10);
    if (errno || end == s.c_str() || *end != '\0') return false;
    if (v < 1 || v > kMaxSplits) return false;
    out = (uint32_t)v;
    return true;
}

static inline uint32_t splits_from_env(uint32_t fallback = 1) {
    const char* env = getenv("COMPRESSONIUM_SPLITS");
    if (!env || !*env) return fallback;
    uint32_t v = fallback;
    if (!parse_splits(env, v)) {
        cerr << "mcm084: ignoring invalid COMPRESSONIUM_SPLITS=" << env << "\n";
        return fallback;
    }
    return v;
}

// Encoder-side split count. Default is 1 (best compression); the decoder
// always reads the split count from the archive header and has no split option.
static inline bool encode_parallel(const vector<uint8_t>& in, vector<uint8_t>& payload,
                                   uint32_t splits, const char* enc_args = "-q12 ") {
    if (splits < 1 || splits > kMaxSplits) return false;
    if (in.size() < splits) return false;
    vector<vector<uint8_t>> outs(splits);
    if (splits == 1) {
        if (!run(in, outs[0], false, enc_args)) return false;
    } else {
        vector<size_t> offsets(splits + 1, 0);
        const size_t base = in.size() / splits;
        const size_t rem = in.size() % splits;
        for (uint32_t i = 0; i < splits; ++i) {
            offsets[i + 1] = offsets[i] + base + (i < rem ? 1 : 0);
        }
        vector<char> ok(splits, 0);
        vector<thread> threads;
        threads.reserve(splits);
        for (uint32_t i = 0; i < splits; ++i) {
            threads.emplace_back([&, i] {
                vector<uint8_t> chunk(in.begin() + offsets[i], in.begin() + offsets[i + 1]);
                ok[i] = run(chunk, outs[i], false, enc_args) ? 1 : 0;
            });
        }
        for (auto& t : threads) t.join();
        for (char v : ok) if (!v) return false;
    }
    uint64_t total = 4 + 8ull * splits;
    for (const auto& o : outs) total += o.size();
    payload.clear();
    payload.reserve((size_t)total);
    put_u32(payload, splits);
    for (const auto& o : outs) put_u64(payload, (uint64_t)o.size());
    for (const auto& o : outs) payload.insert(payload.end(), o.begin(), o.end());
    return true;
}

static inline bool decode_parallel(const vector<uint8_t>& payload, vector<uint8_t>& out) {
    size_t p = 0;
    uint32_t n = 0;
    if (!get_u32(payload, p, n) || n < 1 || n > kMaxSplits) return false;
    const size_t header_end = 4 + 8ull * n;
    if (header_end > payload.size()) return false;
    vector<uint64_t> lens(n, 0);
    uint64_t total = 0;
    for (uint32_t i = 0; i < n; ++i) {
        if (!get_u64(payload, p, lens[i])) return false;
        if (lens[i] > payload.size() - p) return false;
        if (total > UINT64_MAX - lens[i]) return false;
        total += lens[i];
    }
    if (total != (uint64_t)(payload.size() - p)) return false;
    vector<vector<uint8_t>> ins(n), outs(n);
    for (uint32_t i = 0; i < n; ++i) {
        ins[i].assign(payload.begin() + p, payload.begin() + p + (size_t)lens[i]);
        p += (size_t)lens[i];
    }
    if (n == 1) {
        if (!run(ins[0], outs[0], true)) return false;
    } else {
        vector<char> ok(n, 0);
        vector<thread> threads;
        threads.reserve(n);
        for (uint32_t i = 0; i < n; ++i) {
            threads.emplace_back([&, i] { ok[i] = run(ins[i], outs[i], true) ? 1 : 0; });
        }
        for (auto& t : threads) t.join();
        for (char v : ok) if (!v) return false;
    }
    out.clear();
    size_t out_size = 0;
    for (const auto& o : outs) {
        if (o.size() > SIZE_MAX - out_size) return false;
        out_size += o.size();
    }
    out.reserve(out_size);
    for (const auto& o : outs) out.insert(out.end(), o.begin(), o.end());
    return true;
}

} // namespace mcm084p

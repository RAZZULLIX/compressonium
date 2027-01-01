// Copyright (c) 2026 LABORATORI RAZZULLIX SRL <https://laboratorirazzullix.it>
// SPDX-License-Identifier: GPL-3.0-or-later
//
// This file is part of Compressonium. It is free software: you can redistribute
// it and/or modify it under the terms of the GNU General Public License as
// published by the Free Software Foundation, either version 3 of the License,
// or (at your option) any later version. Distributed WITHOUT ANY WARRANTY;
// see LICENSE for the full terms.
#pragma once
// Communicating split codec: shared dictionary filter + shared tail primer.
//
// Stream layout (K chunks, original combined stream length L):
//   A0 (X0) | T (W) | C1 (X1) | ... | C_{K-1} (X_{K-1})
// Chunk 0 archive body is filtered(T || A0), primed by the shared dictionary
// header H.  Chunks i > 0 are filtered(C_i), primed by H + filtered(T), where
// filtered(T) is a prefix of the chunk 0 body and is decoded from the chunk 0
// body archive by each worker before switching range decoders.  All K workers
// therefore decode the same amount of filtered data (Tprefix + chunk body)
// independently.
#include <bits/stdc++.h>
#include <unistd.h>
#include <limits.h>
#include <sys/stat.h>
#include <thread>
#include <atomic>
#include "mcm084_par.hpp"
#include "wrt_candc.hpp"
#include "process_util.hpp"

namespace mcmcomm {

static constexpr uint8_t kMagicBytes[4] = {0x43u, 0x4Du, 0x53u, 0x31u}; // "CMS1"
static constexpr uint8_t kMagicBytesTuned[4] = {0x43u, 0x4Du, 0x53u, 0x32u}; // "CMS2"
static constexpr uint8_t kMagicWFork[4] = {0x43u, 0x4Du, 0x53u, 0x34u}; // "CMS4"
static constexpr uint8_t kMagicWForkP3[4] = {0x43u, 0x4Du, 0x53u, 0x41u}; // "CMSA"
static constexpr uint8_t kMagicBytesV2[4] = {0x43u, 0x4Du, 0x53u, 0x35u}; // "CMS5"
static constexpr uint8_t kMagicBytesTunedQz[4] = {0x43u, 0x4Du, 0x53u, 0x36u}; // "CMS6"
static constexpr uint8_t kMagicBytesV2Qz[4] = {0x43u, 0x4Du, 0x53u, 0x37u}; // "CMS7"
static constexpr uint8_t kMagicBytesTunedQzP3[4] = {0x43u, 0x4Du, 0x53u, 0x38u}; // "CMS8"
static constexpr uint8_t kMagicBytesV2QzP3[4] = {0x43u, 0x4Du, 0x53u, 0x39u}; // "CMS9"
static constexpr uint8_t kMagicBytesSplitLite[4] = {0x43u, 0x4Du, 0x53u, 0x4Cu}; // "CMSL"
static constexpr uint8_t kMagicBytesSplitLite4[4] = {0x43u, 0x4Du, 0x53u, 0x4Du}; // "CMSM"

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

static inline string helper_path() {
    string hp = mcm084p::path();
    char resolved[PATH_MAX];
    if (realpath(hp.c_str(), resolved)) hp = resolved;
    return hp;
}

static inline bool file_size(const string& path, uint64_t& n) {
    struct stat st;
    if (stat(path.c_str(), &st) != 0) return false;
    n = (uint64_t)st.st_size;
    return true;
}

static inline bool read_file_vec(const string& path, vector<uint8_t>& out) {
    ifstream f(path, ios::binary);
    if (!f) return false;
    out.assign((istreambuf_iterator<char>(f)), {});
    return true;
}

static inline bool write_slice(const string& path, const vector<uint8_t>& in, uint64_t off, uint64_t len, bool append = false) {
    ofstream f(path, ios::binary | (append ? ios::app : ios::trunc));
    if (!f) return false;
    if (len) f.write(reinterpret_cast<const char*>(in.data() + off), (streamsize)len);
    return f.good();
}

// Stream the candC byte relabelling directly to disk so the wrapper never
// holds a second full-size WRT stream copy in memory.
static inline bool write_slice_candc(const string& path, const vector<uint8_t>& in, uint64_t off, uint64_t len) {
    if (off > in.size() || len > in.size() - off) return false;
    ofstream f(path, ios::binary | ios::trunc);
    if (!f) return false;
    const auto& t = wrt_candc::table();
    constexpr uint64_t kChunk = 1ull << 20;
    vector<char> buf((size_t)std::min<uint64_t>(len, kChunk));
    uint64_t pos = 0;
    while (pos < len) {
        const size_t n = (size_t)std::min<uint64_t>(len - pos, kChunk);
        const uint8_t* src = in.data() + off + pos;
        for (size_t i = 0; i < n; ++i) buf[i] = (char)t[src[i]];
        if (!f.write(buf.data(), (streamsize)n)) return false;
        pos += n;
    }
    return f.good();
}

static inline bool run_helper(const string& helper, const string& dir, const vector<string>& args, bool qz = false, bool p3 = false, bool lite = false, const string& page_pat_file = "", bool order1_off = false, bool role = false, bool role_wrt = false, bool prec13 = false, bool markup = false, bool wordlabel = false, bool wordlabel_v2 = false, bool wordlabel_v3 = false, bool dmc = false, bool p7ctx = false, bool p7mem = false);

// Wmax fork codec: T is encoded as a standalone primer archive; after the
// master decodes T once, it forks three children on the same model state to
// decode A0, C1 and C2 in parallel.  This avoids replaying the large primer in
// every worker while keeping the archive ratio of the maximum-primer layout.
static inline bool encode_wfork(const vector<uint8_t>& in, vector<uint8_t>& payload) {
    const uint64_t L = (uint64_t)in.size();
    if (L < 16 * 1024 * 1024) return false;
    uint64_t W = L / 2;
    while (W > 0 && ((W >= L / 2) || ((L - W) % 3 != 0))) --W;
    if (W < 1024) return false;
    const uint64_t c = (L - W) / 3;
    const uint64_t a0_len = c, c1_len = c, c2_len = c;
    if (a0_len == 0) return false;
    char tmpl[] = "/tmp/cmpwforkXXXXXX";
    char* td = mkdtemp(tmpl);
    if (!td) return false;
    string dir(td);
    auto cleanup = [&]() {
        if (!getenv("MCMCOMM_KEEP")) filesystem::remove_all(dir);
        else cerr << "mcmcomm: kept " << dir << "\n";
    };
    auto H = [&](const string& f) { return dir + "/" + f; };
    if (!write_slice(H("comb.raw"), in, 0, L)) { cleanup(); return false; }
    if (!write_slice(H("A0.raw"), in, 0, a0_len) ||
        !write_slice(H("T.raw"), in, a0_len, W) ||
        !write_slice(H("C1.raw"), in, a0_len + W, c1_len) ||
        !write_slice(H("C2.raw"), in, a0_len + W + c1_len, c2_len)) {
        cleanup(); return false;
    }
    string helper = helper_path();
    if (!run_helper(helper, dir, {"dictgen", "comb.raw", "dict.txt", "hdr.bin"}, false, true)) { cleanup(); return false; }
    uint64_t hdr_len = 0;
    if (!file_size(H("hdr.bin"), hdr_len)) { cleanup(); return false; }
    atomic<bool> fok(true);
    vector<thread> fthreads;
    const char* segs[4] = {"A0", "T", "C1", "C2"};
    for (int i = 0; i < 4; ++i) {
        fthreads.emplace_back([&, i] {
            string raw = string(segs[i]) + ".raw";
            string filt = string(segs[i]) + ".filtered";
            string hc = "h" + string(segs[i]) + ".bin";
            if (!run_helper(helper, dir, {"dictfilter", "dict.txt", raw, filt, hc}, false, true)) fok = false;
        });
    }
    for (auto& th : fthreads) th.join();
    if (!fok) { cleanup(); return false; }
    vector<uint8_t> hdr_bytes;
    if (!read_file_vec(H("hdr.bin"), hdr_bytes)) { cleanup(); return false; }
    for (const char* s : segs) {
        vector<uint8_t> h;
        if (!read_file_vec(H("h" + string(s) + ".bin"), h) || h != hdr_bytes) { cleanup(); return false; }
    }
    // prime_T = H + filtered(T).
    {
        ifstream tf(H("T.filtered"), ios::binary);
        ofstream pf(H("prime_T.bin"), ios::binary | ios::trunc);
        if (!tf || !pf) { cleanup(); return false; }
        pf.write(reinterpret_cast<const char*>(hdr_bytes.data()), (streamsize)hdr_bytes.size());
        pf << tf.rdbuf();
        if (!pf.good()) { cleanup(); return false; }
    }
    // Header and T archives, then fork-encode A0/C1/C2 from the T state.
    if (!run_helper(helper, dir, {"bodyenc_tuned", "-", "hdr.bin", "hdr.arc"}, false, true)) { cleanup(); return false; }
    atomic<bool> eok(true);
    thread tT([&] {
        if (!run_helper(helper, dir, {"bodyenc_tuned", "hdr.bin", "T.filtered", "T.arc"}, false, true)) eok = false;
    });
    thread tF([&] {
        if (!run_helper(helper, dir, {"bodyenc_tuned_fork", "prime_T.bin", "3",
                                       "A0.filtered", "A0.arc",
                                       "C1.filtered", "C1.arc",
                                       "C2.filtered", "C2.arc"}, false, true)) eok = false;
    });
    tT.join(); tF.join();
    if (!eok) { cleanup(); return false; }
    uint64_t hdr_arc_len = 0, t_filt_len = 0, t_arc_len = 0;
    if (!file_size(H("hdr.arc"), hdr_arc_len) || !file_size(H("T.filtered"), t_filt_len) ||
        !file_size(H("T.arc"), t_arc_len)) { cleanup(); return false; }
    uint64_t filt_lens[3], arc_lens[3];
    const char* child[3] = {"A0", "C1", "C2"};
    for (int i = 0; i < 3; ++i) {
        if (!file_size(H(string(child[i]) + ".filtered"), filt_lens[i]) ||
            !file_size(H(string(child[i]) + ".arc"), arc_lens[i])) { cleanup(); return false; }
    }
    payload.clear();
    for (int i = 0; i < 4; ++i) payload.push_back(kMagicWForkP3[i]);
    put_u32(payload, 3);
    put_u64(payload, a0_len);
    put_u64(payload, W);
    put_u64(payload, c1_len);
    put_u64(payload, c2_len);
    put_u64(payload, hdr_len);
    put_u64(payload, hdr_arc_len);
    put_u64(payload, t_filt_len);
    put_u64(payload, t_arc_len);
    for (int i = 0; i < 3; ++i) {
        put_u64(payload, filt_lens[i]);
        put_u64(payload, arc_lens[i]);
    }
    auto append_file = [&](const string& path, uint64_t len) -> bool {
        ifstream f(path, ios::binary);
        if (!f) return false;
        size_t old = payload.size();
        payload.resize(old + (size_t)len);
        f.read(reinterpret_cast<char*>(payload.data() + old), (streamsize)len);
        return (uint64_t)f.gcount() == len;
    };
    if (!append_file(H("hdr.arc"), hdr_arc_len) ||
        !append_file(H("T.arc"), t_arc_len)) { cleanup(); return false; }
    for (int i = 0; i < 3; ++i) {
        if (!append_file(H(string(child[i]) + ".arc"), arc_lens[i])) { cleanup(); return false; }
    }
    cleanup();
    return true;
}

static inline bool decode_wfork(const vector<uint8_t>& payload, vector<uint8_t>& out, bool p3) {
    size_t p = 4;
    uint32_t splits = 0;
    if (!get_u32(payload, p, splits) || splits != 3) return false;
    uint64_t a0_len = 0, W = 0, c1_len = 0, c2_len = 0;
    if (!get_u64(payload, p, a0_len) || !get_u64(payload, p, W) ||
        !get_u64(payload, p, c1_len) || !get_u64(payload, p, c2_len)) return false;
    uint64_t hdr_len = 0, hdr_arc_len = 0, t_filt_len = 0, t_arc_len = 0;
    if (!get_u64(payload, p, hdr_len) || !get_u64(payload, p, hdr_arc_len) ||
        !get_u64(payload, p, t_filt_len) || !get_u64(payload, p, t_arc_len)) return false;
    uint64_t filt_lens[3], arc_lens[3];
    for (int i = 0; i < 3; ++i) {
        if (!get_u64(payload, p, filt_lens[i]) || !get_u64(payload, p, arc_lens[i])) return false;
    }
    if (a0_len == 0 || W == 0 || c1_len == 0 || c2_len == 0) return false;
    if (a0_len > UINT64_MAX - W || a0_len + W > UINT64_MAX - c1_len ||
        a0_len + W + c1_len > UINT64_MAX - c2_len) return false;
    if (hdr_len == 0 || hdr_len > (1ull << 30)) return false;
    if (t_filt_len == 0 || hdr_arc_len == 0 || t_arc_len == 0) return false;
    for (int i = 0; i < 3; ++i) {
        if (filt_lens[i] == 0 || arc_lens[i] == 0) return false;
    }
    uint64_t total = 0;
    auto add_len = [&](uint64_t x) -> bool {
        if (x == 0 || x > UINT64_MAX - total) return false;
        total += x;
        return true;
    };
    if (!add_len(hdr_arc_len) || !add_len(t_arc_len)) return false;
    for (int i = 0; i < 3; ++i) if (!add_len(arc_lens[i])) return false;
    if (total != (uint64_t)(payload.size() - p)) return false;

    char tmpl[] = "/tmp/cmpwforkdXXXXXX";
    char* td = mkdtemp(tmpl);
    if (!td) return false;
    string dir(td);
    auto cleanup = [&]() {
        if (!getenv("MCMCOMM_KEEP")) filesystem::remove_all(dir);
        else cerr << "mcmcomm: kept " << dir << "\n";
    };
    auto H = [&](const string& f) { return dir + "/" + f; };
    string helper = helper_path();
    auto write_blob = [&](const string& name, uint64_t len) -> bool {
        ofstream f(H(name), ios::binary);
        if (!f) return false;
        f.write(reinterpret_cast<const char*>(payload.data() + p), (streamsize)len);
        p += (size_t)len;
        return f.good();
    };
    if (!write_blob("hdr.arc", hdr_arc_len) || !write_blob("T.arc", t_arc_len)) {
        cleanup(); return false;
    }
    const char* child[3] = {"A0", "C1", "C2"};
    for (int i = 0; i < 3; ++i) {
        if (!write_blob(string(child[i]) + ".arc", arc_lens[i])) { cleanup(); return false; }
    }
    if (p != payload.size()) { cleanup(); return false; }
    if (!run_helper(helper, dir, {"bodydec_tuned", "-", "-", "0", "hdr.arc", "hdr.bin", to_string(hdr_len)}, false, p3)) {
        cleanup(); return false;
    }
    // Master decodes T, then forks A0/C1/C2 children on the post-T model state.
    vector<string> fargs = {"bodydec_tuned_fork1", "hdr.bin", "T.arc",
                            to_string(t_filt_len), "T.filtered", to_string(t_filt_len), "3",
                            "A0.arc", "A0.filtered", to_string(filt_lens[0]),
                            "C1.arc", "C1.filtered", to_string(filt_lens[1]),
                            "C2.arc", "C2.filtered", to_string(filt_lens[2])};
    if (!run_helper(helper, dir, fargs, false, p3)) { cleanup(); return false; }
    // Unfilter all four parts in parallel.
    atomic<bool> uok(true);
    vector<thread> th;
    const char* segs[4] = {"T", "A0", "C1", "C2"};
    for (int i = 0; i < 4; ++i) {
        th.emplace_back([&, i] {
            string s(segs[i]);
            if (!run_helper(helper, dir, {"dictunfilter", "hdr.bin", s + ".filtered", s + ".raw"})) uok = false;
        });
    }
    for (auto& t : th) t.join();
    if (!uok) { cleanup(); return false; }
    vector<uint8_t> a0, tv, c1, c2;
    if (!read_file_vec(H("A0.raw"), a0) || !read_file_vec(H("T.raw"), tv) ||
        !read_file_vec(H("C1.raw"), c1) || !read_file_vec(H("C2.raw"), c2)) {
        cleanup(); return false;
    }
    if (a0.size() != a0_len || tv.size() != W || c1.size() != c1_len || c2.size() != c2_len) {
        cleanup(); return false;
    }
    out.clear();
    out.reserve((size_t)(a0_len + W + c1_len + c2_len));
    out.insert(out.end(), a0.begin(), a0.end());
    out.insert(out.end(), tv.begin(), tv.end());
    out.insert(out.end(), c1.begin(), c1.end());
    out.insert(out.end(), c2.begin(), c2.end());
    cleanup();
    return true;
}

static inline bool run_helper(const string& helper, const string& dir, const vector<string>& args, bool qz, bool p3, bool lite, const string& page_pat_file, bool order1_off, bool role, bool role_wrt, bool prec13, bool markup, bool wordlabel, bool wordlabel_v2, bool wordlabel_v3, bool dmc, bool p7ctx, bool p7mem) {
    const vector<string> unset_env = {
        "MCM_WORDLABEL", "MCM_WORD_LABEL", "MCM_WORDLABEL_V2", "MCM_WORDLABEL_V3",
        "MCM_DMC", "MCM_P7_CTX_MODE", "MCM_P7_MEM_MODE", "MCM_P7_MEM_SLOT",
        "MCM_P7_DROP", "MCM_P7_DEBUG"};
    vector<pair<string, string>> set_env = {{"GLIBC_TUNABLES", "glibc.malloc.hugetlb=1"}};
    if (qz || p3 || lite) set_env.push_back({"MCM_BODY_QZ", "1"});
    if (p3) set_env.push_back({"MCM_BODY_P3", "1"});
    if (lite) set_env.push_back({"MCM_BODY_SPLIT_LITE", "1"});
    if (order1_off) set_env.push_back({"MCM_BODY_ORDER1_OFF", "1"});
    if (role) set_env.push_back({"MCM_BODY_ROLE", "1"});
    if (role_wrt) set_env.push_back({"MCM_BODY_ROLE_WRT", "1"});
    if (prec13) set_env.push_back({"MCM_PREC13", "1"});
    if (markup) set_env.push_back({"MCM_BODY_MARKUP", "1"});
    if (wordlabel) {
        set_env.push_back({"MCM_WORDLABEL", "1"});
        set_env.push_back({"MCM_WORD_LABEL", "1"});
    }
    if (wordlabel_v2) set_env.push_back({"MCM_WORDLABEL_V2", "1"});
    if (wordlabel_v3) set_env.push_back({"MCM_WORDLABEL_V3", "1"});
    if (dmc) set_env.push_back({"MCM_DMC", "1"});
    if (p7ctx) set_env.push_back({"MCM_P7_CTX_MODE", "6"});
    if (p7mem) {
        set_env.push_back({"MCM_P7_MEM_MODE", "1"});
        set_env.push_back({"MCM_P7_MEM_SLOT", "1"});
    }
    if (!page_pat_file.empty()) set_env.push_back({"MCM_PAGE_PATTERN_FILE", page_pat_file});
    const int rc = process_util::run(helper, args, dir, unset_env, set_env, true);
    return rc == 0;
}

// primer_mb < 0: automatic budget targeting 0.52 * L per-worker raw work.
// primer_mb == 0: classic independent split payload (returns false so caller uses legacy path).
static inline bool encode_comm(const vector<uint8_t>& in, vector<uint8_t>& payload,
                               uint32_t splits, int64_t primer_mb) {
    if (splits < 2 || primer_mb == 0) return false;
    if (splits == 3 && primer_mb < 0) {
        if (encode_wfork(in, payload)) return true;
    }
    const uint64_t L = (uint64_t)in.size();
    if (L < 1024 * 1024) return false;
    uint64_t W = 0;
    if (primer_mb > 0) {
        W = (uint64_t)primer_mb * 1024ull * 1024ull;
    } else {
        // Keep each worker's raw workload at 0.52 * L: about 4% more than one
        // worker's half of the classic two-stream layout.  This makes the
        // automatic primer budget roughly speed-neutral across split counts.
        const long double c = 0.520L;
        long double wf = (c * (long double)splits - 1.0L) / (long double)(splits - 1);
        if (wf > 0.49L) wf = 0.49L;
        W = (uint64_t)((long double)L * wf);
        uint64_t min_w = 1ull << 20;
        if (W < min_w) W = min_w;
    }
    if (W >= L / 2 || W < 1024) return false;
    const uint64_t rest = L - W;
    const uint64_t base = rest / splits;
    uint64_t extra = rest % splits;
    if (base == 0) return false;
    vector<uint64_t> c_lens(splits - 1, base);
    for (size_t i = 0; i < c_lens.size() && extra > 0; ++i, --extra) c_lens[i]++;
    const uint64_t a0_len = base;
    if (extra != 0) return false;

    char tmpl[] = "/tmp/cmpcommXXXXXX";
    char* td = mkdtemp(tmpl);
    if (!td) return false;
    string dir(td);
    auto cleanup = [&]() {
        if (!getenv("MCMCOMM_KEEP")) filesystem::remove_all(dir);
        else cerr << "mcmcomm: kept " << dir << "\n";
    };
    auto H = [&](const string& f) { return dir + "/" + f; };

    // Full raw stream for dictionary generation.
    if (!write_slice(H("comb.raw"), in, 0, L)) { cleanup(); return false; }
    string helper = helper_path();

    // Split raw segments.
    uint64_t pos = 0;
    uint64_t t_off = a0_len;
    // A0 is bytes [0,a0_len), T is [a0_len,a0_len+W), C's follow.
    // Chunk 0 reordered raw stream: T || A0.
    if (!write_slice(H("chunk0.raw"), in, t_off, W)) { cleanup(); return false; }
    if (!write_slice(H("chunk0.raw"), in, 0, a0_len, true)) { cleanup(); return false; }
    if (!write_slice(H("T.raw"), in, t_off, W)) { cleanup(); return false; }
    pos = t_off + W;
    for (uint32_t i = 1; i < splits; ++i) {
        if (!write_slice(H("c" + to_string(i) + ".raw"), in, pos, c_lens[i - 1])) { cleanup(); return false; }
        pos += c_lens[i - 1];
    }
    if (pos != L) { cleanup(); return false; }

    // Generate shared dictionary text + binary header.
    if (!run_helper(helper, dir, {"dictgen", "comb.raw", "dict.txt", "hdr.bin"}, false, false, true)) { cleanup(); return false; }
    uint64_t hdr_len = 0;
    if (!file_size(H("hdr.bin"), hdr_len)) { cleanup(); return false; }

    // Filter all chunk raw streams + T concurrently.
    auto filter_one = [&](const string& raw, const string& body, const string& hcheck) -> bool {
        return run_helper(helper, dir, {"dictfilter", "dict.txt", raw, body, hcheck}, false, false, true);
    };
    atomic<bool> filter_ok(true);
    vector<thread> fthreads;
    fthreads.emplace_back([&] { if (!filter_one("chunk0.raw", "b0.filtered", "h0.bin")) filter_ok = false; });
    fthreads.emplace_back([&] { if (!filter_one("T.raw", "t.filtered", "ht.bin")) filter_ok = false; });
    for (uint32_t i = 1; i < splits; ++i) {
        fthreads.emplace_back([&, i] {
            if (!filter_one("c" + to_string(i) + ".raw", "c" + to_string(i) + ".filtered",
                            "h" + to_string(i) + ".bin")) filter_ok = false;
        });
    }
    for (auto& t : fthreads) t.join();
    if (!filter_ok) { cleanup(); return false; }

    // All dictionary header copies must match hdr.bin.
    vector<uint8_t> hdr_bytes;
    if (!read_file_vec(H("hdr.bin"), hdr_bytes)) { cleanup(); return false; }
    for (const string& hn : {"h0.bin", "ht.bin"}) {
        vector<uint8_t> h;
        if (!read_file_vec(H(hn), h) || h != hdr_bytes) { cleanup(); return false; }
    }
    for (uint32_t i = 1; i < splits; ++i) {
        vector<uint8_t> h;
        if (!read_file_vec(H("h" + to_string(i) + ".bin"), h) || h != hdr_bytes) { cleanup(); return false; }
    }

    uint64_t p_len = 0, b0_len = 0;
    if (!file_size(H("t.filtered"), p_len) || p_len == 0) { cleanup(); return false; }
    if (!file_size(H("b0.filtered"), b0_len) || b0_len == 0) { cleanup(); return false; }
    // The dictionary filter is a streaming word coder; at the T|A0 boundary a
    // flushed standalone T can differ by a few bytes from the actual prefix of
    // b0.  Use the true b0 prefix so encoder and decoder states always match.
    if (p_len >= b0_len) p_len = b0_len - 1;
    if (p_len == 0) { cleanup(); return false; }

    // Header prime for non-first chunks: H || prefix(b0.filtered, p_len).
    if (!write_slice(H("prime_ht.bin"), hdr_bytes, 0, hdr_bytes.size())) { cleanup(); return false; }
    {
        ifstream b0(H("b0.filtered"), ios::binary);
        ofstream pf(H("prime_ht.bin"), ios::binary | ios::app);
        if (!b0 || !pf) { cleanup(); return false; }
        vector<char> buf(1 << 20);
        uint64_t left = p_len;
        while (left > 0) {
            size_t want = (size_t)min<uint64_t>(left, buf.size());
            b0.read(buf.data(), (streamsize)want);
            if ((size_t)b0.gcount() != want) { cleanup(); return false; }
            pf.write(buf.data(), (streamsize)want);
            left -= want;
        }
        if (!pf.good()) { cleanup(); return false; }
    }

    vector<uint64_t> body_filt_len(splits, 0), body_arc_len(splits, 0), chunk_arc_len(0);
    // Compress dictionary header archive.
    if (!run_helper(helper, dir, {"bodyenc_tuned", "-", "hdr.bin", "hdr.arc"}, true, false, true)) { cleanup(); return false; }
    uint64_t hdr_arc_len = 0;
    if (!file_size(H("hdr.arc"), hdr_arc_len)) { cleanup(); return false; }

    // Encode bodies concurrently.
    atomic<bool> ok(true);
    vector<thread> ethreads;
    for (uint32_t i = 0; i < splits; ++i) {
        ethreads.emplace_back([&, i] {
            string body = (i == 0) ? "b0.filtered" : ("c" + to_string(i) + ".filtered");
            string prime = (i == 0) ? "hdr.bin" : "prime_ht.bin";
            string arc = "a" + to_string(i) + ".arc";
            if (!run_helper(helper, dir, {"bodyenc_tuned", prime, body, arc}, true, false, true)) { ok = false; return; }
            if (!file_size(H(body), body_filt_len[i]) || !file_size(H(arc), body_arc_len[i])) ok = false;
        });
    }
    for (auto& t : ethreads) t.join();
    if (!ok) { cleanup(); return false; }

    uint64_t total = 4 + 4 + 8 * (2 + (splits - 1) + 3 + 2 * splits);
    total += hdr_arc_len;
    for (uint32_t i = 0; i < splits; ++i) total += body_arc_len[i];
    if (total > (uint64_t)SIZE_MAX) { cleanup(); return false; }
    payload.clear();
    payload.reserve((size_t)total);
    for (int i = 0; i < 4; ++i) payload.push_back((uint8_t)kMagicBytesSplitLite[i]);
    put_u32(payload, splits);
    put_u64(payload, a0_len);
    put_u64(payload, W);
    for (auto x : c_lens) put_u64(payload, x);
    put_u64(payload, hdr_len);
    put_u64(payload, p_len);
    put_u64(payload, hdr_arc_len);
    for (uint32_t i = 0; i < splits; ++i) {
        put_u64(payload, body_filt_len[i]);
        put_u64(payload, body_arc_len[i]);
    }
    auto append_file = [&](const string& path, uint64_t len) -> bool {
        ifstream f(path, ios::binary);
        if (!f) return false;
        size_t old = payload.size();
        payload.resize(old + (size_t)len);
        f.read(reinterpret_cast<char*>(payload.data() + old), (streamsize)len);
        return (uint64_t)f.gcount() == len;
    };
    if (!append_file(H("hdr.arc"), hdr_arc_len)) { cleanup(); return false; }
    for (uint32_t i = 0; i < splits; ++i) {
        if (!append_file(H("a" + to_string(i) + ".arc"), body_arc_len[i])) { cleanup(); return false; }
    }
    cleanup();
    return true;
}

static inline bool decode_comm4(const vector<uint8_t>& payload, vector<uint8_t>& out, bool qz = false, bool p3 = false, bool lite = false);

static inline bool is_comm_payload(const vector<uint8_t>& payload) {
    return payload.size() >= 8 &&
           (memcmp(payload.data(), kMagicBytes, 4) == 0 ||
            memcmp(payload.data(), kMagicBytesTuned, 4) == 0 ||
            memcmp(payload.data(), kMagicBytesTunedQz, 4) == 0 ||
            memcmp(payload.data(), kMagicBytesTunedQzP3, 4) == 0 ||
            memcmp(payload.data(), kMagicWFork, 4) == 0 ||
            memcmp(payload.data(), kMagicWForkP3, 4) == 0 ||
            memcmp(payload.data(), kMagicBytesV2, 4) == 0 ||
            memcmp(payload.data(), kMagicBytesV2Qz, 4) == 0 ||
            memcmp(payload.data(), kMagicBytesV2QzP3, 4) == 0 ||
            memcmp(payload.data(), kMagicBytesSplitLite, 4) == 0 ||
            memcmp(payload.data(), kMagicBytesSplitLite4, 4) == 0);
}

static inline bool decode_comm(const vector<uint8_t>& payload, vector<uint8_t>& out) {
    if (payload.size() >= 8 &&
        (memcmp(payload.data(), kMagicWFork, 4) == 0 ||
         memcmp(payload.data(), kMagicWForkP3, 4) == 0)) {
        const bool p3 = memcmp(payload.data(), kMagicWForkP3, 4) == 0;
        return decode_wfork(payload, out, p3);
    }
    if (payload.size() >= 8 && memcmp(payload.data(), kMagicBytesV2, 4) == 0) {
        return decode_comm4(payload, out, false, false);
    }
    if (payload.size() >= 8 && memcmp(payload.data(), kMagicBytesV2Qz, 4) == 0) {
        return decode_comm4(payload, out, true, false);
    }
    if (payload.size() >= 8 && memcmp(payload.data(), kMagicBytesV2QzP3, 4) == 0) {
        return decode_comm4(payload, out, true, true);
    }
    if (payload.size() >= 8 && memcmp(payload.data(), kMagicBytesSplitLite4, 4) == 0) {
        return decode_comm4(payload, out, true, false, true);
    }
    size_t p = 0;
    const bool lite = payload.size() >= 8 && memcmp(payload.data(), kMagicBytesSplitLite, 4) == 0;
    const bool p3 = payload.size() >= 8 && memcmp(payload.data(), kMagicBytesTunedQzP3, 4) == 0;
    const bool qz = p3 || lite || (payload.size() >= 8 && memcmp(payload.data(), kMagicBytesTunedQz, 4) == 0);
    const bool tuned = qz || (payload.size() >= 8 && memcmp(payload.data(), kMagicBytesTuned, 4) == 0);
    if (payload.size() < 8 ||
        (!tuned && memcmp(payload.data(), kMagicBytes, 4) != 0)) return false;
    p = 4;
    const char* dec_mode = tuned ? "bodydec_tuned" : "bodydec";
    uint32_t splits = 0;
    if (!get_u32(payload, p, splits) || splits < 2 || splits > mcm084p::kMaxSplits) return false;
    uint64_t a0_len = 0, W = 0;
    if (!get_u64(payload, p, a0_len) || !get_u64(payload, p, W)) return false;
    vector<uint64_t> c_lens(splits - 1, 0);
    for (uint32_t i = 1; i < splits; ++i) if (!get_u64(payload, p, c_lens[i - 1])) return false;
    uint64_t hdr_len = 0, p_len = 0, hdr_arc_len = 0;
    if (!get_u64(payload, p, hdr_len) || !get_u64(payload, p, p_len) || !get_u64(payload, p, hdr_arc_len)) return false;
    vector<uint64_t> body_filt_len(splits, 0), body_arc_len(splits, 0);
    for (uint32_t i = 0; i < splits; ++i) {
        if (!get_u64(payload, p, body_filt_len[i]) || !get_u64(payload, p, body_arc_len[i])) return false;
    }
    uint64_t total = hdr_arc_len;
    if (total > payload.size() - p) return false;
    for (uint32_t i = 0; i < splits; ++i) {
        if (body_arc_len[i] > payload.size() - p) return false;
        if (total > UINT64_MAX - body_arc_len[i]) return false;
        total += body_arc_len[i];
    }
    if (total != (uint64_t)(payload.size() - p)) return false;
    if (a0_len > UINT64_MAX - W) return false;
    const uint64_t L = a0_len + W;
    uint64_t sum_c = 0;
    for (auto x : c_lens) {
        if (sum_c > UINT64_MAX - x) return false;
        sum_c += x;
    }
    if (L > UINT64_MAX - sum_c) return false;
    if (a0_len == 0 || W == 0) return false;
    if (hdr_len == 0 || hdr_len > (1ull << 30) || hdr_arc_len == 0) return false;

    char tmpl[] = "/tmp/cmpcommdXXXXXX";
    char* td = mkdtemp(tmpl);
    if (!td) return false;
    string dir(td);
    auto cleanup = [&]() {
        if (!getenv("MCMCOMM_KEEP")) filesystem::remove_all(dir);
        else cerr << "mcmcomm: kept " << dir << "\n";
    };
    auto H = [&](const string& f) { return dir + "/" + f; };
    string helper = helper_path();
    auto write_blob = [&](const string& name, size_t& off, uint64_t len) -> bool {
        ofstream f(H(name), ios::binary);
        if (!f) return false;
        f.write(reinterpret_cast<const char*>(payload.data() + off), (streamsize)len);
        off += (size_t)len;
        return f.good();
    };
    size_t off = p;
    if (!write_blob("hdr.arc", off, hdr_arc_len)) { cleanup(); return false; }
    for (uint32_t i = 0; i < splits; ++i) {
        if (!write_blob("a" + to_string(i) + ".arc", off, body_arc_len[i])) { cleanup(); return false; }
    }
    if (off != payload.size()) { cleanup(); return false; }

    // Decode dictionary header.
    if (!run_helper(helper, dir, {dec_mode, "-", "-", "0", "hdr.arc", "hdr.bin", to_string(hdr_len)}, qz, p3, lite)) {
        cleanup(); return false;
    }
    // Decode and unfilter all chunks concurrently.  Chunk 0 archive also serves
    // as the prefix source for every i > 0 worker.
    atomic<bool> ok(true);
    vector<thread> threads;
    for (uint32_t i = 0; i < splits; ++i) {
        threads.emplace_back([&, i] {
            string arc = "a" + to_string(i) + ".arc";
            string prev = (i == 0) ? "-" : "a0.arc";
            string prefix = (i == 0) ? "0" : to_string(p_len);
            string filtered = "b" + to_string(i) + ".filtered";
            string raw = "r" + to_string(i) + ".raw";
            if (!run_helper(helper, dir, {dec_mode, "hdr.bin", prev, prefix, arc, filtered, to_string(body_filt_len[i])}, qz, p3, lite)) { ok = false; return; }
            if (!run_helper(helper, dir, {"dictunfilter", "hdr.bin", filtered, raw})) { ok = false; return; }
        });
    }
    for (auto& t : threads) t.join();
    if (!ok) { cleanup(); return false; }

    // Reassemble original stream: A0 | T | C1 | ... | C_{K-1}.
    vector<uint8_t> r0;
    if (!read_file_vec(H("r0.raw"), r0)) { cleanup(); return false; }
    if (r0.size() != L || W > r0.size()) { cleanup(); return false; }
    out.clear();
    const uint64_t out_len = L + sum_c;
    if (out_len > (uint64_t)SIZE_MAX) { cleanup(); return false; }
    out.reserve((size_t)out_len);
    // r0 is T||A0
    out.insert(out.end(), r0.begin() + (ptrdiff_t)W, r0.end());
    out.insert(out.end(), r0.begin(), r0.begin() + (ptrdiff_t)W);
    for (uint32_t i = 1; i < splits; ++i) {
        vector<uint8_t> ci;
        if (!read_file_vec(H("r" + to_string(i) + ".raw"), ci) || ci.size() != c_lens[i - 1]) {
            cleanup(); return false;
        }
        out.insert(out.end(), ci.begin(), ci.end());
    }
    cleanup();
    return out.size() == out_len;
}

// Fixed-layout communicating codec (CMS5):
//   chunk0 = T || A0 (raw), C1, C2 split into 4 equal filtered pieces.
//   a0 primed by H, a1 primed by H+T, C2 pieces primed by H+T+C1 via fork.
//   Decoder runs worker0 (chunk0) and the fork master (T prefix + C1 + pieces)
//   concurrently.  Layout parameters scale from enwik9's tuned ratios.
static inline bool concat_files(const vector<string>& srcs, const string& dst) {
    ofstream o(dst, ios::binary | ios::trunc);
    if (!o) return false;
    vector<char> buf(1 << 20);
    for (const auto& s : srcs) {
        ifstream f(s, ios::binary);
        if (!f) return false;
        while (f) {
            f.read(buf.data(), (streamsize)buf.size());
            streamsize n = f.gcount();
            if (n > 0) o.write(buf.data(), n);
        }
        if (!f.eof()) return false;
    }
    return o.good();
}

static inline bool encode_comm4(const vector<uint8_t>& in, vector<uint8_t>& payload) {
    const uint64_t L = (uint64_t)in.size();
    const uint64_t DS = 806500554ull;
    if (L < 16 * 1024 * 1024) return false;
    auto scale_len = [&](uint64_t num) -> uint64_t {
        unsigned __int128 p = (unsigned __int128)L * num + DS / 2;
        return (uint64_t)(p / DS);
    };
    const uint64_t a0_len = scale_len(228000000ull);
    const uint64_t W = scale_len(202000000ull);
    const uint64_t c1_len = scale_len(178000000ull);
    if (a0_len == 0 || W == 0 || c1_len == 0 ||
        a0_len + W + c1_len >= L) return false;
    const uint64_t c2_len = L - a0_len - W - c1_len;
    char tmpl[] = "/tmp/cmpcm4XXXXXX";
    char* td = mkdtemp(tmpl);
    if (!td) return false;
    string dir(td);
    auto cleanup = [&]() { filesystem::remove_all(dir); };
    auto H = [&](const string& f) { return dir + "/" + f; };

    if (!write_slice(H("comb.raw"), in, 0, L)) { cleanup(); return false; }
    // chunk0 raw order is T || A0; source raw order is A0 | T | C1 | C2.
    if (!write_slice(H("chunk0.raw"), in, a0_len, W)) { cleanup(); return false; }
    if (!write_slice(H("chunk0.raw"), in, 0, a0_len, true)) { cleanup(); return false; }
    if (!write_slice(H("T.raw"), in, a0_len, W)) { cleanup(); return false; }
    const uint64_t c1_off = a0_len + W;
    if (!write_slice(H("C1.raw"), in, c1_off, c1_len)) { cleanup(); return false; }
    if (!write_slice(H("C2.raw"), in, c1_off + c1_len, c2_len)) { cleanup(); return false; }

    string helper = helper_path();
    if (!run_helper(helper, dir, {"dictgen", "comb.raw", "dict.txt", "hdr.bin"}, false, false, true)) { cleanup(); return false; }
    uint64_t hdr_len = 0;
    if (!file_size(H("hdr.bin"), hdr_len)) { cleanup(); return false; }
    atomic<bool> fok(true);
    vector<thread> fthreads;
    const char* segs[4] = {"chunk0", "T", "C1", "C2"};
    for (int i = 0; i < 4; ++i) {
        fthreads.emplace_back([&, i] {
            string raw = string(segs[i]) + ".raw";
            string filt = string(segs[i]) + ".filtered";
            string hc = "h" + string(segs[i]) + ".bin";
            if (!run_helper(helper, dir, {"dictfilter", "dict.txt", raw, filt, hc}, false, false, true)) fok = false;
        });
    }
    for (auto& th : fthreads) th.join();
    if (!fok) { cleanup(); return false; }
    vector<uint8_t> hdr_bytes;
    if (!read_file_vec(H("hdr.bin"), hdr_bytes)) { cleanup(); return false; }
    for (const char* s : segs) {
        vector<uint8_t> h;
        if (!read_file_vec(H("h" + string(s) + ".bin"), h) || h != hdr_bytes) { cleanup(); return false; }
    }
    uint64_t p_len = 0, b0_len = 0, c1_filt_len = 0, c2_filt_len = 0;
    if (!file_size(H("T.filtered"), p_len) || p_len == 0 ||
        !file_size(H("chunk0.filtered"), b0_len) || b0_len <= p_len ||
        !file_size(H("C1.filtered"), c1_filt_len) || c1_filt_len == 0 ||
        !file_size(H("C2.filtered"), c2_filt_len) || c2_filt_len == 0) {
        cleanup(); return false;
    }
    // Build H+T and H+T+C1 primers from the exact b0 prefix.
    if (!write_slice(H("prime_ht.bin"), hdr_bytes, 0, hdr_bytes.size())) { cleanup(); return false; }
    {
        ifstream b0(H("chunk0.filtered"), ios::binary);
        ofstream pf(H("prime_ht.bin"), ios::binary | ios::app);
        if (!b0 || !pf) { cleanup(); return false; }
        vector<char> buf(1 << 20);
        uint64_t left = p_len;
        while (left > 0) {
            size_t want = (size_t)min<uint64_t>(left, buf.size());
            b0.read(buf.data(), (streamsize)want);
            if ((size_t)b0.gcount() != want) { cleanup(); return false; }
            pf.write(buf.data(), (streamsize)want);
            left -= want;
        }
        if (!pf.good()) { cleanup(); return false; }
    }
    {
        ifstream p(H("prime_ht.bin"), ios::binary);
        ifstream c1f(H("C1.filtered"), ios::binary);
        ofstream p2(H("prime_htc1.bin"), ios::binary | ios::trunc);
        if (!p || !c1f || !p2) { cleanup(); return false; }
        p2 << p.rdbuf();
        p2 << c1f.rdbuf();
        if (!p2.good()) { cleanup(); return false; }
    }
    // Split C2 filtered body into 4 pieces.
    uint64_t piece_lens[4];
    const uint64_t pbase = c2_filt_len / 4, prem = c2_filt_len % 4;
    for (int i = 0; i < 4; ++i) piece_lens[i] = pbase + ((uint64_t)i < prem ? 1 : 0);
    {
        ifstream cf(H("C2.filtered"), ios::binary);
        if (!cf) { cleanup(); return false; }
        for (int i = 0; i < 4; ++i) {
            ofstream pf(H("piece" + to_string(i) + ".filtered"), ios::binary | ios::trunc);
            if (!pf) { cleanup(); return false; }
            uint64_t left = piece_lens[i];
            vector<char> buf(1 << 20);
            while (left > 0) {
                size_t want = (size_t)min<uint64_t>(left, buf.size());
                cf.read(buf.data(), (streamsize)want);
                if ((size_t)cf.gcount() != want) { cleanup(); return false; }
                pf.write(buf.data(), (streamsize)want);
                left -= want;
            }
            if (!pf.good()) { cleanup(); return false; }
        }
    }
    if (!run_helper(helper, dir, {"bodyenc_tuned", "-", "hdr.bin", "hdr.arc"}, true, false, true)) { cleanup(); return false; }
    atomic<bool> eok(true);
    thread ta0([&] {
        if (!run_helper(helper, dir, {"bodyenc_tuned", "hdr.bin", "chunk0.filtered", "a0.arc"}, true, false, true)) eok = false;
    });
    thread ta1([&] {
        if (!run_helper(helper, dir, {"bodyenc_tuned", "prime_ht.bin", "C1.filtered", "a1.arc"}, true, false, true)) eok = false;
    });
    thread tfr([&] {
        vector<string> args = {"bodyenc_tuned_fork", "prime_htc1.bin", "4",
            "piece0.filtered", "a2_0.arc", "piece1.filtered", "a2_1.arc",
            "piece2.filtered", "a2_2.arc", "piece3.filtered", "a2_3.arc"};
        if (!run_helper(helper, dir, args, true, false, true)) eok = false;
    });
    ta0.join(); ta1.join(); tfr.join();
    if (!eok) { cleanup(); return false; }
    uint64_t hdr_arc_len = 0, a0_arc_len = 0, a1_arc_len = 0, piece_arc_lens[4] = {0,0,0,0};
    if (!file_size(H("hdr.arc"), hdr_arc_len) || !file_size(H("a0.arc"), a0_arc_len) ||
        !file_size(H("a1.arc"), a1_arc_len)) { cleanup(); return false; }
    for (int i = 0; i < 4; ++i)
        if (!file_size(H("a2_" + to_string(i) + ".arc"), piece_arc_lens[i])) { cleanup(); return false; }

    payload.clear();
    for (int i = 0; i < 4; ++i) payload.push_back(kMagicBytesSplitLite4[i]);
    put_u32(payload, 1);
    put_u64(payload, a0_len); put_u64(payload, W); put_u64(payload, c1_len); put_u64(payload, c2_len);
    put_u64(payload, hdr_len); put_u64(payload, p_len);
    put_u64(payload, b0_len); put_u64(payload, c1_filt_len); put_u64(payload, c2_filt_len);
    put_u64(payload, hdr_arc_len); put_u64(payload, a0_arc_len); put_u64(payload, a1_arc_len);
    for (int i = 0; i < 4; ++i) put_u64(payload, piece_arc_lens[i]);
    auto append_file = [&](const string& path, uint64_t len) -> bool {
        ifstream f(path, ios::binary);
        if (!f) return false;
        size_t old = payload.size();
        payload.resize(old + (size_t)len);
        f.read(reinterpret_cast<char*>(payload.data() + old), (streamsize)len);
        return (uint64_t)f.gcount() == len;
    };
    if (!append_file(H("hdr.arc"), hdr_arc_len) ||
        !append_file(H("a0.arc"), a0_arc_len) ||
        !append_file(H("a1.arc"), a1_arc_len)) { cleanup(); return false; }
    for (int i = 0; i < 4; ++i)
        if (!append_file(H("a2_" + to_string(i) + ".arc"), piece_arc_lens[i])) { cleanup(); return false; }
    cleanup();
    return true;
}

static inline bool decode_comm4(const vector<uint8_t>& payload, vector<uint8_t>& out, bool qz, bool p3, bool lite) {
    size_t p = 4;
    uint32_t ver = 0;
    if (!get_u32(payload, p, ver) || ver != 1) return false;
    uint64_t a0_len = 0, W = 0, c1_len = 0, c2_len = 0;
    uint64_t hdr_len = 0, p_len = 0, b0_filt_len = 0, c1_filt_len = 0, c2_filt_len = 0;
    uint64_t hdr_arc_len = 0, a0_arc_len = 0, a1_arc_len = 0;
    uint64_t piece_arc_lens[4] = {0,0,0,0};
    if (!get_u64(payload, p, a0_len) || !get_u64(payload, p, W) ||
        !get_u64(payload, p, c1_len) || !get_u64(payload, p, c2_len) ||
        !get_u64(payload, p, hdr_len) || !get_u64(payload, p, p_len) ||
        !get_u64(payload, p, b0_filt_len) || !get_u64(payload, p, c1_filt_len) ||
        !get_u64(payload, p, c2_filt_len) || !get_u64(payload, p, hdr_arc_len) ||
        !get_u64(payload, p, a0_arc_len) || !get_u64(payload, p, a1_arc_len)) return false;
    for (int i = 0; i < 4; ++i) if (!get_u64(payload, p, piece_arc_lens[i])) return false;
    if (a0_len == 0 || W == 0 || c1_len == 0 || c2_len == 0 ||
        hdr_len == 0 || hdr_len > (1ull << 30) || p_len == 0 || p_len >= b0_filt_len ||
        b0_filt_len == 0 || c1_filt_len == 0 || c2_filt_len == 0) return false;
    if (a0_len > UINT64_MAX - W || a0_len + W > UINT64_MAX - c1_len ||
        a0_len + W + c1_len > UINT64_MAX - c2_len) return false;
    uint64_t total_arc = hdr_arc_len;
    auto add_arc = [&](uint64_t x) -> bool {
        if (x > UINT64_MAX - total_arc) return false;
        total_arc += x; return true;
    };
    if (!add_arc(a0_arc_len) || !add_arc(a1_arc_len)) return false;
    for (int i = 0; i < 4; ++i) if (!add_arc(piece_arc_lens[i])) return false;
    if (total_arc != (uint64_t)(payload.size() - p)) return false;
    const uint64_t piece_fbase = c2_filt_len / 4, piece_frem = c2_filt_len % 4;
    uint64_t piece_filt_lens[4];
    for (int i = 0; i < 4; ++i) piece_filt_lens[i] = piece_fbase + ((uint64_t)i < piece_frem ? 1 : 0);

    char tmpl[] = "/tmp/cmpcm4dXXXXXX";
    char* td = mkdtemp(tmpl);
    if (!td) return false;
    string dir(td);
    auto cleanup = [&]() { filesystem::remove_all(dir); };
    auto H = [&](const string& f) { return dir + "/" + f; };
    string helper = helper_path();
    auto write_blob = [&](const string& name, uint64_t len) -> bool {
        if (len > payload.size() - p) return false;
        ofstream f(H(name), ios::binary | ios::trunc);
        if (!f) return false;
        f.write(reinterpret_cast<const char*>(payload.data() + p), (streamsize)len);
        p += (size_t)len;
        return f.good();
    };
    if (!write_blob("hdr.arc", hdr_arc_len) || !write_blob("a0.arc", a0_arc_len) ||
        !write_blob("a1.arc", a1_arc_len)) { cleanup(); return false; }
    for (int i = 0; i < 4; ++i)
        if (!write_blob("a2_" + to_string(i) + ".arc", piece_arc_lens[i])) { cleanup(); return false; }
    if (p != payload.size()) { cleanup(); return false; }

    if (!run_helper(helper, dir, {"bodydec_tuned", "-", "-", "0", "hdr.arc", "hdr.bin", to_string(hdr_len)}, qz, p3, lite)) {
        cleanup(); return false;
    }
    atomic<bool> ok(true);
    thread tw0([&] {
        if (!run_helper(helper, dir, {"bodydec_tuned", "hdr.bin", "-", "0", "a0.arc", "b0.filtered", to_string(b0_filt_len)}, qz, p3, lite)) ok = false;
    });
    thread tm([&] {
        vector<string> args = {"bodydec_tuned_fork", "hdr.bin", "a0.arc", to_string(p_len),
                               "a1.arc", to_string(c1_filt_len), "c1.filtered", to_string(c1_filt_len), "4",
                               "a2_0.arc", "piece0.filtered", to_string(piece_filt_lens[0]),
                               "a2_1.arc", "piece1.filtered", to_string(piece_filt_lens[1]),
                               "a2_2.arc", "piece2.filtered", to_string(piece_filt_lens[2]),
                               "a2_3.arc", "piece3.filtered", to_string(piece_filt_lens[3])};
        if (!run_helper(helper, dir, args, qz, p3, lite)) ok = false;
    });
    tw0.join(); tm.join();
    if (!ok) { cleanup(); return false; }
    if (!concat_files({H("piece0.filtered"), H("piece1.filtered"), H("piece2.filtered"), H("piece3.filtered")}, H("c2.filtered"))) {
        cleanup(); return false;
    }
    vector<thread> ut;
    atomic<bool> uok(true);
    const char* us[3][2] = {{"b0.filtered", "b0.raw"}, {"c1.filtered", "c1.raw"}, {"c2.filtered", "c2.raw"}};
    for (int i = 0; i < 3; ++i) {
        ut.emplace_back([&, i] {
            if (!run_helper(helper, dir, {"dictunfilter", "hdr.bin", us[i][0], us[i][1]})) uok = false;
        });
    }
    for (auto& t : ut) t.join();
    if (!uok) { cleanup(); return false; }
    vector<uint8_t> b0, c1r, c2r;
    if (!read_file_vec(H("b0.raw"), b0) || !read_file_vec(H("c1.raw"), c1r) || !read_file_vec(H("c2.raw"), c2r)) {
        cleanup(); return false;
    }
    if (b0.size() != W + a0_len || c1r.size() != c1_len || c2r.size() != c2_len) { cleanup(); return false; }
    out.clear();
    out.reserve((size_t)(a0_len + W + c1_len + c2_len));
    out.insert(out.end(), b0.begin() + (ptrdiff_t)W, b0.end());
    out.insert(out.end(), b0.begin(), b0.begin() + (ptrdiff_t)W);
    out.insert(out.end(), c1r.begin(), c1r.end());
    out.insert(out.end(), c2r.begin(), c2r.end());
    cleanup();
    return out.size() == b0.size() + c1r.size() + c2r.size();
}

static constexpr uint8_t kMagicWRS1[4] = {0x57u, 0x52u, 0x53u, 0x31u}; // "WRS1"
static constexpr uint8_t kMagicWRS2[4] = {0x57u, 0x52u, 0x53u, 0x32u}; // "WRS2"
static constexpr uint8_t kMagicWRS3[4] = {0x57u, 0x52u, 0x53u, 0x33u}; // "WRS3"
static constexpr uint8_t kMagicWRS4[4] = {0x57u, 0x52u, 0x53u, 0x34u}; // "WRS4" profile-id container
static constexpr uint8_t kMagicWRS5[4] = {0x57u, 0x52u, 0x53u, 0x35u}; // "WRS5" candC profile-id container
static constexpr uint8_t kMagicWRS6[4] = {0x57u, 0x52u, 0x53u, 0x36u}; // "WRS6" candC+stack container
static constexpr uint8_t kMagicCWR1[4] = {0x43u, 0x57u, 0x52u, 0x31u}; // "CWR1"
static constexpr uint8_t kMagicCWR2[4] = {0x43u, 0x57u, 0x52u, 0x32u}; // "CWR2"
static constexpr uint8_t kMagicCWR3[4] = {0x43u, 0x57u, 0x52u, 0x33u}; // "CWR3" profile-5/6 WRT split
// Profile IDs shared by WRS4 (legacy WRT) and WRS5 (candC WRT):
//  0 canonical p3d; 1 p3d + Order1-off; 2 M4b role; 3 M4b role + Order1-off.
static constexpr uint8_t kWrs4ProfileCanonical = 0;
static constexpr uint8_t kWrs4ProfileOrder1Off = 1;
static constexpr uint8_t kWrs4ProfileRole = 2;
static constexpr uint8_t kWrs4ProfileRoleOrder1Off = 3;
static constexpr uint8_t kWrs5ProfileCanonical = kWrs4ProfileCanonical;
// WRS6 stack profile 4: profile 3 plus markup-aware SSE3 context.
static constexpr uint8_t kWrs6ProfileStackMarkup = 4;
// WRS6 stack profile 5: profile 4 plus the online log-bilinear word-label model.
static constexpr uint8_t kWrs6ProfileStackWordLabel = 5;
// WRS6 stack profile 6: profile 5 plus active-label mixer init and the
// deterministic content-addressed word induction cache.
static constexpr uint8_t kWrs6ProfileStackWordLabelV2 = 6;
// WRS6 stack profile 7 (MCM 0.85): profile 6 plus the upgraded 2^19 2-way/
// 2-probe four-depth induction cache and the bitwise DMC state-graph input.
static constexpr uint8_t kWrs6ProfileStackWordLabelV3 = 7;
// WRS6 stack profile 8: profile 7 plus the general previous-line p15 context
// and the online number-memory fast path folded into the Word1 slot.
static constexpr uint8_t kWrs6ProfileStackWordLabelV3Ext = 8;

static inline bool is_wrt_payload(const vector<uint8_t>& payload) {
    return payload.size() >= 16 &&
           (memcmp(payload.data(), kMagicWRS1, 4) == 0 ||
            memcmp(payload.data(), kMagicWRS2, 4) == 0 ||
            memcmp(payload.data(), kMagicWRS3, 4) == 0 ||
            memcmp(payload.data(), kMagicWRS4, 4) == 0 ||
            memcmp(payload.data(), kMagicWRS5, 4) == 0 ||
            memcmp(payload.data(), kMagicWRS6, 4) == 0 ||
            memcmp(payload.data(), kMagicCWR1, 4) == 0 ||
            memcmp(payload.data(), kMagicCWR2, 4) == 0 ||
            memcmp(payload.data(), kMagicCWR3, 4) == 0);
}

static inline bool encode_wrt_single(const vector<uint8_t>& stream, vector<uint8_t>& payload,
                                     bool cwr2 = false, const vector<uint8_t>& page_pat = {},
                                     int8_t profile_id = -1, bool candc = false,
                                     const string& prime_path = {}, bool stack = false) {
    if (stream.empty()) return false;
    if (cwr2 && (page_pat.empty() || page_pat.size() > 8)) return false;
    if (candc && !cwr2) return false;
    if (stack && (prime_path.empty() || !candc)) return false;
    if (candc && profile_id < 0) profile_id = kWrs5ProfileCanonical;
    const bool is_wrs6_profile = (profile_id == kWrs6ProfileStackMarkup || profile_id == kWrs6ProfileStackWordLabel || profile_id == kWrs6ProfileStackWordLabelV2 || profile_id == kWrs6ProfileStackWordLabelV3 || profile_id == kWrs6ProfileStackWordLabelV3Ext);
    if (profile_id > kWrs6ProfileStackWordLabelV3Ext) return false;
    if (is_wrs6_profile && (!stack || !candc || !cwr2)) return false;
    if (profile_id >= 0 && (!cwr2 || (profile_id > kWrs4ProfileRoleOrder1Off && !is_wrs6_profile))) return false;
    char tmpl[] = "/tmp/cmpwrsXXXXXX";
    char* td = mkdtemp(tmpl);
    if (!td) return false;
    string dir(td);
    auto cleanup = [&]() { filesystem::remove_all(dir); };
    auto H = [&](const string& f) { return dir + "/" + f; };
    if (!(candc ? write_slice_candc(H("in.bin"), stream, 0, stream.size())
                : write_slice(H("in.bin"), stream, 0, stream.size()))) { cleanup(); return false; }
    string page_pat_file;
    if (cwr2) {
        page_pat_file = H("wrt_page_pat.bin");
        if (!write_slice(page_pat_file, page_pat, 0, page_pat.size())) { cleanup(); return false; }
    }
    string helper = helper_path();
    const bool markup = is_wrs6_profile;
    const bool wordlabel = (profile_id == kWrs6ProfileStackWordLabel || profile_id == kWrs6ProfileStackWordLabelV2 || profile_id == kWrs6ProfileStackWordLabelV3 || profile_id == kWrs6ProfileStackWordLabelV3Ext);
    const bool wordlabel_v2 = (profile_id == kWrs6ProfileStackWordLabelV2 || profile_id == kWrs6ProfileStackWordLabelV3 || profile_id == kWrs6ProfileStackWordLabelV3Ext);
    const bool wordlabel_v3 = (profile_id == kWrs6ProfileStackWordLabelV3 || profile_id == kWrs6ProfileStackWordLabelV3Ext);
    const bool dmc = (profile_id == kWrs6ProfileStackWordLabelV3 || profile_id == kWrs6ProfileStackWordLabelV3Ext);
    const bool p7ctx = (profile_id == kWrs6ProfileStackWordLabelV3Ext);
    const bool p7mem = (profile_id == kWrs6ProfileStackWordLabelV3Ext);
    const bool order1_off = (profile_id == kWrs4ProfileOrder1Off || profile_id == kWrs4ProfileRoleOrder1Off || markup);
    const bool role = (profile_id == kWrs4ProfileRole || profile_id == kWrs4ProfileRoleOrder1Off || markup);
    bool ok = cwr2
        ? run_helper(helper, dir, {"bodyenc", stack ? prime_path : string("-"), "in.bin", "out.arc"}, false, true, false, page_pat_file, order1_off, role, role, stack, markup, wordlabel, wordlabel_v2, wordlabel_v3, dmc, p7ctx, p7mem)
        : run_helper(helper, dir, {"bodyenc_qz", "-", "in.bin", "out.arc"});
    if (!ok) { cleanup(); return false; }
    vector<uint8_t> arc;
    if (!read_file_vec(H("out.arc"), arc) || arc.empty()) { cleanup(); return false; }
    payload.clear();
    const bool profile = (profile_id >= 0);
    payload.reserve((profile ? 13 : 12) + arc.size());
    const uint8_t* magic = stack ? kMagicWRS6 : (candc ? kMagicWRS5 : (profile ? kMagicWRS4 : (cwr2 ? kMagicWRS3 : kMagicWRS2)));
    for (int i = 0; i < 4; ++i) payload.push_back(magic[i]);
    put_u64(payload, (uint64_t)stream.size());
    if (profile) payload.push_back(static_cast<uint8_t>(profile_id));
    payload.insert(payload.end(), arc.begin(), arc.end());
    cleanup();
    return true;
}

static inline bool decode_wrt_single(const vector<uint8_t>& payload, vector<uint8_t>& out,
                                     const vector<uint8_t>& page_pat = {}, const string& prime_path = {}) {
    if (payload.size() < 12) return false;
    const bool is_wrs1 = memcmp(payload.data(), kMagicWRS1, 4) == 0;
    const bool is_wrs2 = memcmp(payload.data(), kMagicWRS2, 4) == 0;
    const bool is_wrs3 = memcmp(payload.data(), kMagicWRS3, 4) == 0;
    const bool is_wrs4 = memcmp(payload.data(), kMagicWRS4, 4) == 0;
    const bool is_wrs5 = memcmp(payload.data(), kMagicWRS5, 4) == 0;
    const bool is_wrs6 = memcmp(payload.data(), kMagicWRS6, 4) == 0;
    if (!is_wrs1 && !is_wrs2 && !is_wrs3 && !is_wrs4 && !is_wrs5 && !is_wrs6) return false;
    if ((is_wrs3 || is_wrs4 || is_wrs5 || is_wrs6) && (page_pat.empty() || page_pat.size() > 8)) return false;
    if (is_wrs6 && prime_path.empty()) return false;
    size_t p = 4;
    uint64_t raw_len = 0;
    if (!get_u64(payload, p, raw_len) || raw_len == 0 || raw_len > (1ull << 40)) return false;
    uint8_t profile_id = kWrs4ProfileCanonical;
    if (is_wrs4 || is_wrs5 || is_wrs6) {
        if (p >= payload.size()) return false;
        profile_id = payload[p++];
        if (profile_id > kWrs6ProfileStackWordLabelV3Ext) return false;
        if (profile_id >= kWrs6ProfileStackMarkup && !is_wrs6) return false;
    }
    vector<uint8_t> arc(payload.begin() + p, payload.end());
    if (arc.empty()) return false;
    char tmpl[] = "/tmp/cmpwrsdXXXXXX";
    char* td = mkdtemp(tmpl);
    if (!td) return false;
    string dir(td);
    auto cleanup = [&]() { filesystem::remove_all(dir); };
    auto H = [&](const string& f) { return dir + "/" + f; };
    if (!write_slice(H("in.arc"), arc, 0, arc.size())) { cleanup(); return false; }
    string helper = helper_path();
    string page_pat_file;
    if (is_wrs3 || is_wrs4 || is_wrs5 || is_wrs6) {
        page_pat_file = H("wrt_page_pat.bin");
        if (!write_slice(page_pat_file, page_pat, 0, page_pat.size())) { cleanup(); return false; }
    }
    const char* dec_mode = is_wrs2 ? "bodydec_qz" : "bodydec";
    const bool markup = (profile_id == kWrs6ProfileStackMarkup || profile_id == kWrs6ProfileStackWordLabel || profile_id == kWrs6ProfileStackWordLabelV2 || profile_id == kWrs6ProfileStackWordLabelV3 || profile_id == kWrs6ProfileStackWordLabelV3Ext);
    const bool wordlabel = (profile_id == kWrs6ProfileStackWordLabel || profile_id == kWrs6ProfileStackWordLabelV2 || profile_id == kWrs6ProfileStackWordLabelV3 || profile_id == kWrs6ProfileStackWordLabelV3Ext);
    const bool wordlabel_v2 = (profile_id == kWrs6ProfileStackWordLabelV2 || profile_id == kWrs6ProfileStackWordLabelV3 || profile_id == kWrs6ProfileStackWordLabelV3Ext);
    const bool wordlabel_v3 = (profile_id == kWrs6ProfileStackWordLabelV3 || profile_id == kWrs6ProfileStackWordLabelV3Ext);
    const bool dmc = (profile_id == kWrs6ProfileStackWordLabelV3 || profile_id == kWrs6ProfileStackWordLabelV3Ext);
    const bool p7ctx = (profile_id == kWrs6ProfileStackWordLabelV3Ext);
    const bool p7mem = (profile_id == kWrs6ProfileStackWordLabelV3Ext);
    const bool order1_off = (is_wrs4 || is_wrs5 || is_wrs6) &&
        (profile_id == kWrs4ProfileOrder1Off || profile_id == kWrs4ProfileRoleOrder1Off || markup);
    const bool role = (is_wrs4 || is_wrs5 || is_wrs6) &&
        (profile_id == kWrs4ProfileRole || profile_id == kWrs4ProfileRoleOrder1Off || markup);
    bool ok = (is_wrs3 || is_wrs4 || is_wrs5 || is_wrs6)
        ? run_helper(helper, dir, {dec_mode, is_wrs6 ? prime_path : string("-"), "-", "0", "in.arc", "out.raw", to_string(raw_len)}, false, true, false, page_pat_file, order1_off, role, role, is_wrs6, markup, wordlabel, wordlabel_v2, wordlabel_v3, dmc, p7ctx, p7mem)
        : run_helper(helper, dir, {dec_mode, "-", "-", "0", "in.arc", "out.raw", to_string(raw_len)});
    if (!ok) { cleanup(); return false; }
    if (!read_file_vec(H("out.raw"), out)) { cleanup(); return false; }
    cleanup();
    if (is_wrs5 || is_wrs6) wrt_candc::transform(out);
    return out.size() == raw_len;
}

static inline bool encode_comm_raw(const vector<uint8_t>& in, vector<uint8_t>& payload,
                                   uint32_t splits, int64_t primer_mb,
                                   const vector<uint8_t>& page_pat = {},
                                   int8_t profile_id = -1) {
    if (splits < 2 || primer_mb == 0) return false;
    if (profile_id >= 0 &&
        profile_id != kWrs6ProfileStackWordLabel &&
        profile_id != kWrs6ProfileStackWordLabelV2) return false;
    const bool wl_profile = (profile_id >= 0);
    const bool wordlabel = wl_profile;
    const bool wordlabel_v2 = (profile_id == kWrs6ProfileStackWordLabelV2);
    const bool markup = wl_profile;
    const bool prec13 = wl_profile;
    const bool order1_off = wl_profile;
    const bool role = wl_profile;
    const uint64_t L = (uint64_t)in.size();
    if (L < 1024 * 1024) return false;
    uint64_t W = 0;
    if (primer_mb > 0) {
        W = (uint64_t)primer_mb * 1024ull * 1024ull;
    } else {
        const long double c = 0.520L;
        long double wf = (c * (long double)splits - 1.0L) / (long double)(splits - 1);
        if (wf > 0.49L) wf = 0.49L;
        W = (uint64_t)((long double)L * wf);
        if (W < (1ull << 20)) W = (1ull << 20);
    }
    if (W >= L / 2 || W < 1024) return false;
    const uint64_t rest = L - W;
    const uint64_t base = rest / splits;
    uint64_t extra = rest % splits;
    if (base == 0) return false;
    vector<uint64_t> chunk_lens(splits, base);
    for (uint32_t i = 0; i < splits && extra > 0; ++i, --extra) chunk_lens[i]++;
    const uint64_t a0_len = chunk_lens[0];
    vector<uint64_t> c_lens(splits - 1, 0);
    for (uint32_t i = 1; i < splits; ++i) c_lens[i - 1] = chunk_lens[i];

    char tmpl[] = "/tmp/cmpcwrXXXXXX";
    char* td = mkdtemp(tmpl);
    if (!td) return false;
    string dir(td);
    auto cleanup = [&]() {
        if (!getenv("MCMCOMM_KEEP")) filesystem::remove_all(dir);
        else cerr << "mcmcomm: kept " << dir << "\n";
    };
    auto H = [&](const string& f) { return dir + "/" + f; };
    string helper = helper_path();
    string page_pat_file;
    if (page_pat.empty() || page_pat.size() > 8) { cleanup(); return false; }
    if (!page_pat.empty()) {
        page_pat_file = H("wrt_page_pat.bin");
        if (!write_slice(page_pat_file, page_pat, 0, page_pat.size())) { cleanup(); return false; }
    }

    uint64_t t_off = a0_len;
    if (!write_slice(H("T.raw"), in, t_off, W)) { cleanup(); return false; }
    if (!write_slice(H("body0.raw"), in, t_off, W)) { cleanup(); return false; }
    if (!write_slice(H("body0.raw"), in, 0, a0_len, true)) { cleanup(); return false; }
    uint64_t pos = t_off + W;
    for (uint32_t i = 1; i < splits; ++i) {
        if (!write_slice(H("c" + to_string(i) + ".raw"), in, pos, c_lens[i - 1])) { cleanup(); return false; }
        pos += c_lens[i - 1];
    }
    if (pos != L) { cleanup(); return false; }

    atomic<bool> ok(true);
    vector<uint64_t> body_arc_len(splits, 0);
    vector<thread> threads;
    threads.emplace_back([&] {
        if (!run_helper(helper, dir, {"bodyenc", "-", "body0.raw", "a0.arc"}, false, true, false, page_pat_file, order1_off, role, role, prec13, markup, wordlabel, wordlabel_v2)) { ok = false; return; }
        if (!file_size(H("a0.arc"), body_arc_len[0])) ok = false;
    });
    for (uint32_t i = 1; i < splits; ++i) {
        threads.emplace_back([&, i] {
            if (!run_helper(helper, dir, {"bodyenc", "T.raw", "c" + to_string(i) + ".raw", "a" + to_string(i) + ".arc"}, false, true, false, page_pat_file, order1_off, role, role, prec13, markup, wordlabel, wordlabel_v2)) { ok = false; return; }
            if (!file_size(H("a" + to_string(i) + ".arc"), body_arc_len[i])) ok = false;
        });
    }
    for (auto& t : threads) t.join();
    if (!ok) { cleanup(); return false; }

    uint64_t total = 4 + (wl_profile ? 1 : 0) + 4 + 8 * (2 + (splits - 1) + splits);
    for (auto x : body_arc_len) total += x;
    payload.clear();
    payload.reserve((size_t)total);
    const uint8_t* magic = wl_profile ? kMagicCWR3 : kMagicCWR2;
    for (int i = 0; i < 4; ++i) payload.push_back(magic[i]);
    if (wl_profile) payload.push_back(static_cast<uint8_t>(profile_id));
    put_u32(payload, splits);
    put_u64(payload, a0_len);
    put_u64(payload, W);
    for (auto x : c_lens) put_u64(payload, x);
    for (auto x : body_arc_len) put_u64(payload, x);
    for (uint32_t i = 0; i < splits; ++i) {
        vector<uint8_t> a;
        if (!read_file_vec(H("a" + to_string(i) + ".arc"), a)) { cleanup(); return false; }
        payload.insert(payload.end(), a.begin(), a.end());
    }
    cleanup();
    return true;
}

static inline bool decode_comm_raw(const vector<uint8_t>& payload, vector<uint8_t>& out,
                                   const vector<uint8_t>& page_pat = {}) {
    if (payload.size() < 16 ||
        (memcmp(payload.data(), kMagicCWR1, 4) != 0 &&
         memcmp(payload.data(), kMagicCWR2, 4) != 0 &&
         memcmp(payload.data(), kMagicCWR3, 4) != 0)) return false;
    const bool is_cwr3 = memcmp(payload.data(), kMagicCWR3, 4) == 0;
    const bool p3 = memcmp(payload.data(), kMagicCWR2, 4) == 0 || is_cwr3;
    if (p3 && (page_pat.empty() || page_pat.size() > 8)) return false;
    size_t p = 4;
    int8_t profile_id = -1;
    if (is_cwr3) {
        if (p >= payload.size()) return false;
        profile_id = static_cast<int8_t>(payload[p++]);
        if (profile_id != kWrs6ProfileStackWordLabel &&
            profile_id != kWrs6ProfileStackWordLabelV2) return false;
    }
    const bool wordlabel = is_cwr3;
    const bool wordlabel_v2 = (profile_id == kWrs6ProfileStackWordLabelV2);
    const bool markup = is_cwr3;
    const bool prec13 = is_cwr3;
    const bool order1_off = is_cwr3;
    const bool role = is_cwr3;
    uint32_t splits = 0;
    if (!get_u32(payload, p, splits) || splits < 2 || splits > mcm084p::kMaxSplits) return false;
    uint64_t a0_len = 0, W = 0;
    if (!get_u64(payload, p, a0_len) || !get_u64(payload, p, W)) return false;
    vector<uint64_t> c_lens(splits - 1, 0), body_arc_len(splits, 0);
    for (uint32_t i = 0; i < splits - 1; ++i) if (!get_u64(payload, p, c_lens[i])) return false;
    for (uint32_t i = 0; i < splits; ++i) if (!get_u64(payload, p, body_arc_len[i])) return false;
    uint64_t total = 0;
    for (uint32_t i = 0; i < splits; ++i) {
        if (body_arc_len[i] == 0 || body_arc_len[i] > payload.size() - p) return false;
        if (total > UINT64_MAX - body_arc_len[i]) return false;
        total += body_arc_len[i];
    }
    if (total != (uint64_t)(payload.size() - p)) return false;
    uint64_t sum_c = 0;
    for (auto x : c_lens) { if (sum_c > UINT64_MAX - x) return false; sum_c += x; }
    if (a0_len == 0 || W == 0 || sum_c == 0) return false;
    if (a0_len > UINT64_MAX - W || a0_len + W > UINT64_MAX - sum_c) return false;
    const uint64_t L = a0_len + W + sum_c;

    char tmpl[] = "/tmp/cmpcwrdXXXXXX";
    char* td = mkdtemp(tmpl);
    if (!td) return false;
    string dir(td);
    auto cleanup = [&]() {
        if (!getenv("MCMCOMM_KEEP")) filesystem::remove_all(dir);
        else cerr << "mcmcomm: kept " << dir << "\n";
    };
    auto H = [&](const string& f) { return dir + "/" + f; };
    string helper = helper_path();
    string page_pat_file;
    if (p3) {
        page_pat_file = H("wrt_page_pat.bin");
        if (!write_slice(page_pat_file, page_pat, 0, page_pat.size())) { cleanup(); return false; }
    }
    size_t off = p;
    for (uint32_t i = 0; i < splits; ++i) {
        vector<uint8_t> a(payload.begin() + off, payload.begin() + off + (size_t)body_arc_len[i]);
        if (!write_slice(H("a" + to_string(i) + ".arc"), a, 0, a.size())) { cleanup(); return false; }
        off += (size_t)body_arc_len[i];
    }
    atomic<bool> ok(true);
    vector<thread> threads;
    threads.emplace_back([&] {
        if (!run_helper(helper, dir, {"bodydec", "-", "-", "0", "a0.arc", "r0.raw", to_string(W + a0_len)}, false, p3, false, page_pat_file, order1_off, role, role, prec13, markup, wordlabel, wordlabel_v2)) ok = false;
    });
    for (uint32_t i = 1; i < splits; ++i) {
        threads.emplace_back([&, i] {
            if (!run_helper(helper, dir, {"bodydec", "-", "a0.arc", to_string(W), "a" + to_string(i) + ".arc", "r" + to_string(i) + ".raw", to_string(c_lens[i - 1])}, false, p3, false, page_pat_file, order1_off, role, role, prec13, markup, wordlabel, wordlabel_v2)) ok = false;
        });
    }
    for (auto& t : threads) t.join();
    if (!ok) { cleanup(); return false; }

    vector<uint8_t> r0;
    if (!read_file_vec(H("r0.raw"), r0) || r0.size() != W + a0_len) { cleanup(); return false; }
    if (L > (uint64_t)SIZE_MAX) { cleanup(); return false; }
    out.clear();
    out.reserve((size_t)L);
    out.insert(out.end(), r0.begin() + (ptrdiff_t)W, r0.end());
    out.insert(out.end(), r0.begin(), r0.begin() + (ptrdiff_t)W);
    for (uint32_t i = 1; i < splits; ++i) {
        vector<uint8_t> ci;
        if (!read_file_vec(H("r" + to_string(i) + ".raw"), ci) || ci.size() != c_lens[i - 1]) { cleanup(); return false; }
        out.insert(out.end(), ci.begin(), ci.end());
    }
    cleanup();
    return out.size() == L;
}

static inline bool decode_wrt_payload(const vector<uint8_t>& payload, vector<uint8_t>& out,
                                      const vector<uint8_t>& page_pat = {}, const string& prime_path = {}) {
    if (payload.size() < 16) return false;
    if (memcmp(payload.data(), kMagicWRS1, 4) == 0 ||
        memcmp(payload.data(), kMagicWRS2, 4) == 0 ||
        memcmp(payload.data(), kMagicWRS3, 4) == 0 ||
        memcmp(payload.data(), kMagicWRS4, 4) == 0 ||
        memcmp(payload.data(), kMagicWRS5, 4) == 0 ||
        memcmp(payload.data(), kMagicWRS6, 4) == 0) return decode_wrt_single(payload, out, page_pat, prime_path);
    if (memcmp(payload.data(), kMagicCWR1, 4) == 0 ||
        memcmp(payload.data(), kMagicCWR2, 4) == 0 ||
        memcmp(payload.data(), kMagicCWR3, 4) == 0) return decode_comm_raw(payload, out, page_pat);
    return false;
}

} // namespace mcmcomm

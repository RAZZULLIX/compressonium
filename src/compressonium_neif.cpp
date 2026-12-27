// Copyright (c) 2026 LABORATORI RAZZULLIX SRL <https://laboratorirazzullix.it>
// SPDX-License-Identifier: GPL-3.0-or-later
//
// This file is part of Compressonium. It is free software: you can redistribute
// it and/or modify it under the terms of the GNU General Public License as
// published by the Free Software Foundation, either version 3 of the License,
// or (at your option) any later version. Distributed WITHOUT ANY WARRANTY;
// see LICENSE for the full terms.
#include <cstdint>
#include <bits/stdc++.h>
#include <unistd.h>
#include <limits.h>
using namespace std;
#include "mcm084_par.hpp"
#include "mcm_comm.hpp"
#include "wrt_preproc.hpp"
#include "readalike_prepr/misc.h"
#include "readalike_prepr/phda9_preprocess.h"
#include "readalike_prepr/censblock_seite.h"
#include "readalike_prepr/komm_transform.h"
#include "readalike_prepr/article_reorder.h"
#include "readalike_prepr/census_transform.h"
#include "isbn_check.h"
namespace ppmd_page { void dyn_tick() {} }
static bool copy_isbn_unpack(const char* inpath, const char* outpath) {
    isbn_check::UnpackFile(inpath, outpath);
    return true;
}
static bool copy_file(const char* a, const char* b) {
    FILE* in = fopen(a, "rb"); FILE* out = fopen(b, "wb");
    if (!in || !out) return false;
    char buf[1<<20]; size_t n;
    while ((n = fread(buf, 1, sizeof buf, in)) > 0) if (fwrite(buf, 1, n, out) != n) return false;
    fclose(in); fclose(out); return true;
}
static bool post_process(const char* ready, const char* side, const char* out) {
    if (!copy_isbn_unpack(ready, ".input_decomp")) return false;
    split4Decomp();
    phda9_resto();
    if (!copy_file(side, ".censblock")) return false;
    if (!census_block::Setze(".main_decomp_restored", ".censblock", comment_form::DekodiereCb)) return false;
    sort();
    if (!census_file_chained(".intro_decomp", ".main_decomp_restored_sorted", ".coda_decomp", out)) return false;
    return true;
}
static inline void put_u64(vector<uint8_t>& o, uint64_t v) { for (int i=0;i<8;++i) o.push_back((uint8_t)(v>>(8*i))); }
static inline bool get_u64(const vector<uint8_t>& b, size_t& p, uint64_t& v) {
    if (p + 8 > b.size()) return false; v = 0;
    for (int i=0;i<8;++i) v |= (uint64_t)b[p++] << (8*i);
    return true;
}
static bool read_file(const char* path, vector<uint8_t>& out) {
    ifstream f(path, ios::binary); if (!f) return false;
    out.assign((istreambuf_iterator<char>(f)), {}); return true;
}
static bool write_file(const char* path, const vector<uint8_t>& v) {
    ofstream f(path, ios::binary); if (!f) return false;
    f.write((const char*)v.data(), (streamsize)v.size()); return f.good();
}
static string abs_path(const string& p) {
    if (!p.empty() && p[0] == '/') return p;
    char cwd[PATH_MAX]; if (!getcwd(cwd, sizeof cwd)) return p;
    return string(cwd) + "/" + p;
}
static string pre_dir() {
    string d = repo_paths::find_dir_with_executable("COMPRESSONIUM_CMIX_PRE",
        {"src/third_party/cmixneif/pre",
         "../src/third_party/cmixneif/pre",
         "cmixneif/pre"},
        "cmix_stream",
        "src/third_party/cmixneif/pre");
    return abs_path(d);
}
static bool encode_neif(const string& input, const string& output, uint32_t splits, int64_t primer_mb, bool use_wrt) {
    string pre = pre_dir();
    if (access((pre + "/cmix_stream").c_str(), X_OK) != 0) { cerr << "missing cmix_stream preprocessor: " << pre << "\n"; return false; }
    char tmpl[] = "/tmp/cmpneifXXXXXX";
    char* td = mkdtemp(tmpl);
    if (!td) return false;
    string dir(td);
    char cwd[PATH_MAX]; if (!getcwd(cwd, sizeof cwd)) return false;
    if (!copy_file((pre + "/.dict").c_str(), (dir + "/.dict").c_str())) return false;
    if (!copy_file((pre + "/.new_article_order").c_str(), (dir + "/.new_article_order").c_str())) return false;
    string cmd = "cd \"" + dir + "\" && NEIF_STOP_READY=1 \"" + pre + "/cmix_stream\" -e \"" + input + "\" out >/dev/null 2>&1";
    int rc = system(cmd.c_str());
    if (rc != 0) { cerr << "cmix_stream preprocessor failed rc=" << rc << "\n"; return false; }
    vector<uint8_t> ready, side1, side2;
    if (!read_file((dir + "/.ready4cmix").c_str(), ready)) return false;
    if (!read_file((dir + "/neif_side_censblockp").c_str(), side1)) return false;
    if (!read_file((dir + "/neif_side_censblock").c_str(), side2)) return false;
    vector<uint8_t> comb;
    comb.reserve(ready.size() + side1.size() + side2.size());
    comb.insert(comb.end(), ready.begin(), ready.end());
    comb.insert(comb.end(), side1.begin(), side1.end());
    comb.insert(comb.end(), side2.begin(), side2.end());
    uint64_t side_len = (uint64_t)side1.size() + side2.size();
    vector<uint8_t> payload;
    if (use_wrt) {
        vector<uint8_t> wcomb;
        wrt_encode(comb, wcomb);
        bool wrt_ok = false;
        if (splits == 1) {
            wrt_ok = mcmcomm::encode_wrt_single(wcomb, payload);
        } else if (primer_mb != 0) {
            wrt_ok = mcmcomm::encode_comm_raw(wcomb, payload, splits, primer_mb);
        }
        if (!wrt_ok) {
            cerr << "WRT compression failed (split count=" << splits << ")\n";
            system(("rm -rf \"" + dir + "\"").c_str());
            return false;
        }
    } else {
        bool comm_done = false;
        if (splits == 4 && primer_mb < 0) {
            if (mcmcomm::encode_comm4(comb, payload)) {
                comm_done = true;
            } else {
                cerr << "CMS5 communicating split encode failed\n";
                system(("rm -rf \"" + dir + "\"").c_str());
                return false;
            }
        }
        if (!comm_done && splits > 1 && primer_mb != 0) {
            if (mcmcomm::encode_comm(comb, payload, splits, primer_mb)) {
                comm_done = true;
            } else if (primer_mb > 0) {
                cerr << "communicating split encode failed\n";
                system(("rm -rf \"" + dir + "\"").c_str());
                return false;
            }
        }
        if (!comm_done && !mcm084p::encode_parallel(comb, payload, splits)) return false;
    }
    vector<uint8_t> arc;
    arc.reserve(12 + payload.size());
    arc.insert(arc.end(), {'N','E','I','F'});
    put_u64(arc, side_len);
    arc.insert(arc.end(), payload.begin(), payload.end());
    bool ok = write_file(output.c_str(), arc);
    system(("rm -rf \"" + dir + "\"").c_str());
    return ok;
}
static bool decode_neif(const string& input, const string& output) {
    vector<uint8_t> arc;
    if (!read_file(input.c_str(), arc)) return false;
    if (arc.size() < 12 || string((char*)arc.data(), 4) != "NEIF") { cerr << "bad NEIF archive\n"; return false; }
    size_t p = 4; uint64_t side_len = 0;
    if (!get_u64(arc, p, side_len)) return false;
    vector<uint8_t> payload(arc.begin() + p, arc.end());
    vector<uint8_t> comb;
    bool wrt_stream = false;
    if (mcmcomm::is_wrt_payload(payload)) {
        if (!mcmcomm::decode_wrt_payload(payload, comb)) { cerr << "WRT payload decode failed\n"; return false; }
        wrt_stream = true;
    } else if (mcmcomm::is_comm_payload(payload)) {
        if (!mcmcomm::decode_comm(payload, comb)) { cerr << "communicating split decode failed\n"; return false; }
    } else if (!mcm084p::decode_parallel(payload, comb)) {
        cerr << "MCM decode failed\n"; return false;
    }
    if (wrt_stream) {
        vector<uint8_t> raw;
        wrt_decode(comb, raw);
        comb.swap(raw);
    }
    if (side_len > comb.size() || comb.size() - side_len < 2) { cerr << "bad side length\n"; return false; }
    size_t ready_len = comb.size() - (size_t)side_len;
    char tmpl[] = "/tmp/cmpneifdXXXXXX";
    char* td = mkdtemp(tmpl);
    if (!td) return false;
    string dir(td);
    char cwd[PATH_MAX]; if (!getcwd(cwd, sizeof cwd)) return false;
    string out_abs = abs_path(output);
    vector<uint8_t> ready(comb.begin(), comb.begin() + ready_len);
    vector<uint8_t> side(comb.begin() + ready_len, comb.end());
    if (!write_file((dir + "/ready.bin").c_str(), ready)) return false;
    if (!write_file((dir + "/side.bin").c_str(), side)) return false;
    if (chdir(dir.c_str()) != 0) return false;
    bool ok = post_process("ready.bin", "side.bin", out_abs.c_str());
    if (chdir(cwd) != 0) return false;
    system(("rm -rf \"" + dir + "\"").c_str());
    return ok;
}
int main(int argc, char** argv) {
    vector<string> pos;
    uint32_t splits = mcm084p::splits_from_env(1);
    int64_t primer_mb = -1; // <0: auto (communicating splits); 0: classic independent chunks
    bool splits_cli = false;
    bool primer_cli = false;
    bool wrt_cli = false;
    bool use_wrt = false;
    if (const char* w = getenv("COMPRESSONIUM_WRT")) {
        if (*w && strcmp(w, "0") != 0) use_wrt = true;
    }
    for (int i = 1; i < argc; ++i) {
        string a = argv[i];
        if (a == "--splits" || a == "-splits") {
            if (i + 1 >= argc) { cerr << "missing value for --splits\n"; return 2; }
            uint32_t v = 0;
            if (!mcm084p::parse_splits(argv[++i], v)) {
                cerr << "invalid --splits (expected 1.." << mcm084p::kMaxSplits << ")\n";
                return 2;
            }
            splits = v;
            splits_cli = true;
        } else if (a.rfind("--splits=", 0) == 0) {
            uint32_t v = 0;
            if (!mcm084p::parse_splits(a.substr(9), v)) {
                cerr << "invalid --splits (expected 1.." << mcm084p::kMaxSplits << ")\n";
                return 2;
            }
            splits = v;
            splits_cli = true;
        } else if (a == "--primer-mb" || a == "-primer-mb") {
            if (i + 1 >= argc) { cerr << "missing value for --primer-mb\n"; return 2; }
            char* end = nullptr;
            long long v = strtoll(argv[++i], &end, 10);
            if (!end || *end || v < 0 || v > 100000) {
                cerr << "invalid --primer-mb (expected 0..100000)\n";
                return 2;
            }
            primer_mb = (int64_t)v;
            primer_cli = true;
        } else if (a.rfind("--primer-mb=", 0) == 0) {
            char* end = nullptr;
            long long v = strtoll(a.substr(12).c_str(), &end, 10);
            if (!end || *end || v < 0 || v > 100000) {
                cerr << "invalid --primer-mb (expected 0..100000)\n";
                return 2;
            }
            primer_mb = (int64_t)v;
            primer_cli = true;
        } else if (a == "--wrt") {
            use_wrt = true;
            wrt_cli = true;
        } else if (a == "--no-wrt") {
            use_wrt = false;
            wrt_cli = true;
        } else {
            pos.push_back(a);
        }
    }
    if (pos.size() != 3) {
        cerr << "usage: compressonium.neif c [--splits N] [--primer-mb MB] [--wrt] in out | d in out\n";
        return 2;
    }
    const string& cmd = pos[0];
    bool ok = false;
    if (cmd == "c" || cmd == "neif") {
        ok = encode_neif(abs_path(pos[1]), pos[2], splits, primer_mb, use_wrt);
    } else if (cmd == "d") {
        if (splits_cli || primer_cli || wrt_cli) {
            cerr << "--splits/--primer-mb/--wrt are encode-only; decoder reads format from the archive\n";
            return 2;
        }
        ok = decode_neif(abs_path(pos[1]), pos[2]);
    } else {
        cerr << "unknown command\n";
        return 2;
    }
    return ok ? 0 : 1;
}

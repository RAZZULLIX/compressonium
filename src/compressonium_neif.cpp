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
#include "preproc_transforms.hpp"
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
    ifstream f(path, ios::binary | ios::ate);
    if (!f) return false;
    const streamoff sz = f.tellg();
    if (sz < 0) return false;
    out.resize((size_t)sz);
    f.seekg(0, ios::beg);
    if (sz > 0) f.read(reinterpret_cast<char*>(out.data()), (streamsize)sz);
    return f.good() || (sz == 0 && f.eof());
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
static bool encode_neif(const string& input, const string& output, uint32_t splits, int64_t primer_mb, bool use_wrt, int profile_id = -1, bool use_candc = true) {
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
    vector<uint8_t> side;
    side.reserve(side1.size() + side2.size());
    side.insert(side.end(), side1.begin(), side1.end());
    side.insert(side.end(), side2.begin(), side2.end());
    vector<uint8_t> ready_t, side_t;
    if (!preproc_tf::wave7_ready_encode(ready, ready_t, false, false)) {
        cerr << "wave7 ready transform failed\n";
        system(("rm -rf \"" + dir + "\"").c_str());
        return false;
    }
    if (!preproc_tf::wave2_side_encode(side, side_t)) {
        cerr << "wave2 side transform failed\n";
        system(("rm -rf \"" + dir + "\"").c_str());
        return false;
    }
    vector<uint8_t> comb;
    comb.reserve(ready_t.size() + side_t.size());
    comb.insert(comb.end(), ready_t.begin(), ready_t.end());
    comb.insert(comb.end(), side_t.begin(), side_t.end());
    uint64_t side_len = (uint64_t)side_t.size();
    vector<uint8_t> payload;
    if (use_wrt) {
        vector<uint8_t> wcomb;
        wrt_encode(comb, wcomb);
        bool wrt_ok = false;
        vector<uint8_t> page_pat = wrt_page_boundary_pattern();
        const bool stack = (splits == 1 && (profile_id == 3 || profile_id == 4 || profile_id == 5 || profile_id == 6 || profile_id == 7 || profile_id == 8) && use_candc);
        string prime_path;
        if (stack) prime_path = wrt_dict_cached_path();
        if (splits == 1) {
            if (profile_id >= 0) {
                wrt_ok = mcmcomm::encode_wrt_single(wcomb, payload, true, page_pat,
                                                    static_cast<int8_t>(profile_id), use_candc,
                                                    prime_path, stack);
            } else {
                wrt_ok = mcmcomm::encode_wrt_single(wcomb, payload, true, page_pat);
            }
        } else if (primer_mb != 0) {
            const int8_t split_profile =
                (profile_id == 5 || profile_id == 6) ? static_cast<int8_t>(profile_id) : int8_t(-1);
            wrt_ok = mcmcomm::encode_comm_raw(wcomb, payload, splits, primer_mb, page_pat, split_profile);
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
            } else {
                cerr << "communicating split encode failed (split count=" << splits
                     << "); refusing silent fallback to classic chunks\n";
                system(("rm -rf \"" + dir + "\"").c_str());
                return false;
            }
        }
        // Only an explicit --primer-mb 0 (classic independent chunks) or
        // splits == 1 may use the classic parallel payload. A failed
        // communicating split must not silently change format/archive size.
        if (!comm_done && !mcm084p::encode_parallel(comb, payload, splits)) return false;
    }
    vector<uint8_t> arc;
    arc.reserve(12 + payload.size());
    arc.insert(arc.end(), {'N','E','I','9'});
    put_u64(arc, side_len);
    arc.insert(arc.end(), payload.begin(), payload.end());
    bool ok = write_file(output.c_str(), arc);
    system(("rm -rf \"" + dir + "\"").c_str());
    return ok;
}
static bool decode_neif(const string& input, const string& output) {
    vector<uint8_t> arc;
    if (!read_file(input.c_str(), arc)) return false;
    if (arc.size() < 12) { cerr << "bad NEIF archive\n"; return false; }
    string magic((char*)arc.data(), 4);
    bool nei9 = magic == "NEI9";
    bool wave7 = magic == "NEI8";
    bool wave6 = magic == "NEI7";
    bool wave5 = magic == "NEI6";
    bool wave4 = magic == "NEI5";
    bool wave3 = magic == "NEI4";
    bool wave2 = magic == "NEI3";
    bool transformed = nei9 || wave7 || wave6 || wave5 || wave4 || wave3 || wave2 || magic == "NEI2";
    if (!transformed && magic != "NEIF") { cerr << "bad NEIF archive\n"; return false; }
    size_t p = 4; uint64_t side_len = 0;
    if (!get_u64(arc, p, side_len)) return false;
    vector<uint8_t> payload(arc.begin() + p, arc.end());
    vector<uint8_t> comb;
    bool wrt_stream = false;
    if (mcmcomm::is_wrt_payload(payload)) {
        vector<uint8_t> page_pat = wrt_page_boundary_pattern();
        string prime_path;
        if (payload.size() >= 4 && memcmp(payload.data(), "WRS6", 4) == 0) prime_path = wrt_dict_cached_path();
        if (!mcmcomm::decode_wrt_payload(payload, comb, page_pat, prime_path)) { cerr << "WRT payload decode failed\n"; return false; }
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
    vector<uint8_t> ready, side;
    if (transformed) {
        vector<uint8_t> ready_t(comb.begin(), comb.begin() + ready_len);
        vector<uint8_t> side_t(comb.begin() + ready_len, comb.end());
        bool ok_inv = true;
        if (nei9) {
            ok_inv = preproc_tf::wave7_ready_decode(ready_t, ready, false, false) &&
                     preproc_tf::wave2_side_decode(side_t, side);
        } else if (wave7) {
            ok_inv = preproc_tf::wave7_ready_decode(ready_t, ready) &&
                     preproc_tf::wave2_side_decode(side_t, side);
        } else if (wave6) {
            ok_inv = preproc_tf::wave6_ready_decode(ready_t, ready) &&
                     preproc_tf::wave2_side_decode(side_t, side);
        } else if (wave5) {
            ok_inv = preproc_tf::wave5_ready_decode(ready_t, ready) &&
                     preproc_tf::wave2_side_decode(side_t, side);
        } else if (wave4) {
            ok_inv = preproc_tf::wave4_ready_decode(ready_t, ready) &&
                     preproc_tf::wave2_side_decode(side_t, side);
        } else if (wave3) {
            ok_inv = preproc_tf::wave3_ready_decode(ready_t, ready) &&
                     preproc_tf::wave2_side_decode(side_t, side);
        } else if (wave2) {
            ok_inv = preproc_tf::wave2_ready_decode(ready_t, ready) &&
                     preproc_tf::wave2_side_decode(side_t, side);
        } else {
            preproc_tf::titledup_decode(ready_t, ready);
            preproc_tf::rle_side_decode(side_t, side);
        }
        if (!ok_inv) { cerr << "preprocessing inverse failed\n"; return false; }
    } else {
        ready.assign(comb.begin(), comb.begin() + ready_len);
        side.assign(comb.begin() + ready_len, comb.end());
    }
    char tmpl[] = "/tmp/cmpneifdXXXXXX";
    char* td = mkdtemp(tmpl);
    if (!td) return false;
    string dir(td);
    char cwd[PATH_MAX]; if (!getcwd(cwd, sizeof cwd)) return false;
    string out_abs = abs_path(output);
    if (!write_file((dir + "/ready.bin").c_str(), ready)) return false;
    if (!write_file((dir + "/side.bin").c_str(), side)) return false;
    if (chdir(dir.c_str()) != 0) return false;
    bool ok = post_process("ready.bin", "side.bin", out_abs.c_str());
    if (chdir(cwd) != 0) return false;
    system(("rm -rf \"" + dir + "\"").c_str());
    return ok;
}

static bool encode_comb_proto(const string& input, const string& output, uint64_t side_len, uint32_t splits) {
    vector<uint8_t> comb;
    if (!read_file(input.c_str(), comb)) return false;
    if (side_len > comb.size()) return false;
    size_t ready_len = comb.size() - (size_t)side_len;
    vector<uint8_t> ready(comb.begin(), comb.begin() + ready_len);
    vector<uint8_t> side(comb.begin() + ready_len, comb.end());
    vector<uint8_t> ready_t, side_t;
    if (!preproc_tf::wave7_ready_encode(ready, ready_t, false, false)) return false;
    if (!preproc_tf::wave2_side_encode(side, side_t)) return false;
    vector<uint8_t> tcomb;
    tcomb.reserve(ready_t.size() + side_t.size());
    tcomb.insert(tcomb.end(), ready_t.begin(), ready_t.end());
    tcomb.insert(tcomb.end(), side_t.begin(), side_t.end());
    vector<uint8_t> payload;
    if (!mcm084p::encode_parallel(tcomb, payload, splits)) return false;
    vector<uint8_t> arc;
    arc.reserve(12 + payload.size());
    arc.insert(arc.end(), {'N', 'E', 'I', '9'});
    put_u64(arc, (uint64_t)side_t.size());
    arc.insert(arc.end(), payload.begin(), payload.end());
    return write_file(output.c_str(), arc);
}
static bool decode_comb_proto(const string& input, const string& output) {
    vector<uint8_t> arc;
    if (!read_file(input.c_str(), arc)) return false;
    if (arc.size() < 12) return false;
    string magic((char*)arc.data(), 4);
    bool nei9 = magic == "NEI9";
    bool wave7 = magic == "NEI8";
    bool wave6 = magic == "NEI7";
    bool wave5 = magic == "NEI6";
    bool wave4 = magic == "NEI5";
    bool wave3 = magic == "NEI4";
    bool wave2 = magic == "NEI3";
    bool transformed = nei9 || wave7 || wave6 || wave5 || wave4 || wave3 || wave2 || magic == "NEI2";
    if (!transformed && magic != "NEIF") return false;
    size_t p = 4; uint64_t side_len = 0;
    if (!get_u64(arc, p, side_len)) return false;
    vector<uint8_t> payload(arc.begin() + p, arc.end());
    vector<uint8_t> comb;
    if (!mcm084p::decode_parallel(payload, comb)) return false;
    if (!transformed) return write_file(output.c_str(), comb);
    if (side_len > comb.size()) return false;
    size_t ready_len = comb.size() - (size_t)side_len;
    vector<uint8_t> ready_t(comb.begin(), comb.begin() + ready_len);
    vector<uint8_t> side_t(comb.begin() + ready_len, comb.end());
    vector<uint8_t> ready, side;
    bool ok_inv = true;
    if (nei9) {
        ok_inv = preproc_tf::wave7_ready_decode(ready_t, ready, false, false) &&
                 preproc_tf::wave2_side_decode(side_t, side);
    } else if (wave7) {
        ok_inv = preproc_tf::wave7_ready_decode(ready_t, ready) &&
                 preproc_tf::wave2_side_decode(side_t, side);
    } else if (wave6) {
        ok_inv = preproc_tf::wave6_ready_decode(ready_t, ready) &&
                 preproc_tf::wave2_side_decode(side_t, side);
    } else if (wave5) {
        ok_inv = preproc_tf::wave5_ready_decode(ready_t, ready) &&
                 preproc_tf::wave2_side_decode(side_t, side);
    } else if (wave4) {
        ok_inv = preproc_tf::wave4_ready_decode(ready_t, ready) &&
                 preproc_tf::wave2_side_decode(side_t, side);
    } else if (wave3) {
        ok_inv = preproc_tf::wave3_ready_decode(ready_t, ready) &&
                 preproc_tf::wave2_side_decode(side_t, side);
    } else if (wave2) {
        ok_inv = preproc_tf::wave2_ready_decode(ready_t, ready) &&
                 preproc_tf::wave2_side_decode(side_t, side);
    } else {
        preproc_tf::titledup_decode(ready_t, ready);
        preproc_tf::rle_side_decode(side_t, side);
    }
    if (!ok_inv) return false;
    vector<uint8_t> out;
    out.reserve(ready.size() + side.size());
    out.insert(out.end(), ready.begin(), ready.end());
    out.insert(out.end(), side.begin(), side.end());
    return write_file(output.c_str(), out);
}
int main(int argc, char** argv) {
    if (argc == 2 && (!strcmp(argv[1], "--help") || !strcmp(argv[1], "-h"))) {
        cout << "usage: compressonium.neif c [options] in out | d in out\n"
             << "  c: encode; d: decode (profile and split count are read from the archive)\n"
             << "  in/out: positional paths; decoder takes archive out\n"
             << "options for c:\n"
             << "  --splits N           encoder split count 1..64 (default 1)\n"
             << "  --primer-mb MB       communicating-split primer size in MB (default auto; 0 classic chunks)\n"
             << "  --wrt | --no-wrt      force/skip WRT preprocessing\n"
             << "  --profile 0..8       explicit WRS/WRS6 profile (default single-stream profile 4; 5 word-label; 6 induction cache; 7 MCM 0.85 word-label + DMC; 8 profile 7 + previous-line context + online number memory)\n"
             << "  --role | --no-role    M4b role context toggle\n"
             << "  --order1-off | --no-order1-off  order-1 toggle\n"
             << "  --candc | --no-candc  reversible candC transform toggle\n"
             << "  --legacy-wrs3         emit legacy WRS3 format\n"
             << "  --profile 5|6 with --splits N requires --wrt (CWR3)\n"
             << "  env: COMPRESSONIUM_SPLITS, COMPRESSONIUM_ORDER1_OFF, COMPRESSONIUM_ROLE, COMPRESSONIUM_CANDC, COMPRESSONIUM_WRT\n"
             << "  subcommands: comb-c <side_len> <combined_in> <archive_out> | comb-d <archive_in> <combined_out>\n";
        return 0;
    }
    vector<string> pos;
    uint32_t splits = mcm084p::splits_from_env(1);
    int64_t primer_mb = -1; // <0: auto (communicating splits); 0: classic independent chunks
    bool splits_cli = false;
    bool primer_cli = false;
    bool wrt_cli = false;
    bool wrt_env = false;
    bool use_wrt = false;
    auto env_bool = [](const char* name, bool def) -> bool {
        const char* v = getenv(name);
        if (!v || !*v) return def;
        if (!strcmp(v, "0") || !strcmp(v, "false") || !strcmp(v, "off")) return false;
        if (!strcmp(v, "1") || !strcmp(v, "true") || !strcmp(v, "on")) return true;
        return def;
    };
    // Default single-stream profile is WRS5 profile 3 (candC + M4b role + Order1-off).
    bool order1_off = env_bool("COMPRESSONIUM_ORDER1_OFF", true);
    bool order1_cli = false;
    bool role_cli = false;
    bool role_env = false;
    bool use_role = env_bool("COMPRESSONIUM_ROLE", true);
    if (getenv("COMPRESSONIUM_ROLE")) role_env = true;
    bool candc_cli = false;
    bool candc_env = false;
    bool use_candc = env_bool("COMPRESSONIUM_CANDC", true);
    if (getenv("COMPRESSONIUM_CANDC")) candc_env = true;
    if (const char* w = getenv("COMPRESSONIUM_WRT")) {
        wrt_env = true;
        use_wrt = env_bool("COMPRESSONIUM_WRT", false);
    }
    int profile_id = 3;
    bool profile_cli = false;
    bool legacy_cli = false;
    bool legacy_wrs3 = false;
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
        } else if (a == "--order1-off") {
            order1_off = true;
            order1_cli = true;
        } else if (a == "--no-order1-off") {
            order1_off = false;
            order1_cli = true;
        } else if (a == "--role") {
            use_role = true;
            role_cli = true;
        } else if (a == "--no-role") {
            use_role = false;
            role_cli = true;
        } else if (a == "--candc") {
            use_candc = true;
            candc_cli = true;
        } else if (a == "--no-candc") {
            use_candc = false;
            candc_cli = true;
        } else if (a == "--profile") {
            if (i + 1 >= argc) { cerr << "missing value for --profile\n"; return 2; }
            char* end = nullptr;
            long v = strtol(argv[++i], &end, 10);
            if (!end || *end || v < 0 || v > 8) {
                cerr << "invalid --profile (expected 0..8)\n";
                return 2;
            }
            profile_id = (int)v;
            profile_cli = true;
        } else if (a.rfind("--profile=", 0) == 0) {
            char* end = nullptr;
            long v = strtol(a.substr(10).c_str(), &end, 10);
            if (!end || *end || v < 0 || v > 8) {
                cerr << "invalid --profile (expected 0..8)\n";
                return 2;
            }
            profile_id = (int)v;
            profile_cli = true;
        } else if (a == "--legacy-wrs3") {
            legacy_wrs3 = true;
            legacy_cli = true;
        } else {
            pos.push_back(a);
        }
    }
    // WRS5 single-stream WRT+candC platform is the default ratio-first max path.
    // Default encode: WRS5 profile 3 (candC + M4b role + Order1-off).
    // --no-wrt or COMPRESSONIUM_WRT=0 restores the plain NEI9 p3d default;
    // --no-candc selects WRS4 channel; --profile 0..3 selects explicit profile;
    // role/order flags toggle derived profile only when --profile is absent.
    if (!wrt_cli && !wrt_env && splits == 1) use_wrt = true;
    const bool any_profile_cli = profile_cli || role_cli || order1_cli || candc_cli || legacy_cli;
    if (legacy_cli && (profile_cli || role_cli || order1_cli || candc_cli)) {
        cerr << "--legacy-wrs3 cannot be combined with --profile/--role/--order1-off/--candc\n";
        return 2;
    }
    int eff_profile = legacy_wrs3 ? -1 : (profile_cli ? profile_id : ((use_role ? 2 : 0) + (order1_off ? 1 : 0)));
    // Default single-stream ratio-first path upgrades WRS6 stack profile 3
    // to profile 4 (markup-aware SSE3). Profile 5 (word-label), profile 6
    // (word-label + active mixer init + induction cache), profile 7
    // (MCM 0.85: upgraded induction cache + DMC state-graph input) and
    // profile 8 (profile 7 + previous-line context + online number memory)
    // are explicit opt-ins; --no-candc stays on WRS4.
    if (!legacy_wrs3 && !profile_cli && eff_profile == 3 && use_candc && splits == 1 && use_wrt)
        eff_profile = 4;
    bool eff_candc = legacy_wrs3 ? false : use_candc;
    if (!use_wrt && any_profile_cli) {
        cerr << "--profile/--role/--order1-off/--candc/--legacy-wrs3 require the WRT/WRS path\n";
        return 2;
    }
    const bool split_wl_profile = (splits != 1 && profile_cli && !role_cli && !order1_cli &&
                                   !candc_cli && !legacy_cli && use_wrt &&
                                   (profile_id == 5 || profile_id == 6));
    if (splits != 1 && any_profile_cli && !split_wl_profile) {
        cerr << "profile/profile flags require --splits 1, except --profile 5|6 with --splits N --wrt (WRS6 word-label split)\n";
        return 2;
    }
    if (!pos.empty() && (pos[0] == "comb-c" || pos[0] == "comb-d")) {
        if (any_profile_cli) {
            cerr << "--profile/--role/--candc/--order1-off/--legacy-wrs3 apply only to WRT wrapper encodes\n";
            return 2;
        }
        if (pos[0] == "comb-c" && pos.size() == 4) {
            char* end = nullptr;
            unsigned long long sl = strtoull(pos[1].c_str(), &end, 10);
            if (!end || *end) { cerr << "invalid side_len\n"; return 2; }
            return encode_comb_proto(abs_path(pos[2]), pos[3], (uint64_t)sl, splits) ? 0 : 1;
        }
        if (pos[0] == "comb-d" && pos.size() == 3) {
            return decode_comb_proto(abs_path(pos[1]), pos[2]) ? 0 : 1;
        }
        cerr << "usage: compressonium.neif comb-c <side_len> <combined_in> <archive_out> | comb-d <archive_in> <combined_out>\n";
        return 2;
    }
    if (pos.size() != 3) {
        cerr << "usage: compressonium.neif c [--splits N] [--primer-mb MB] [--wrt|--no-wrt] [--profile 0..8] [--role|--no-role] [--order1-off|--no-order1-off] [--candc|--no-candc] [--legacy-wrs3] in out | d in out\n"
                "       (single-stream c defaults to WRS6 profile 4: candC + M4b role + Order1-off + markup SSE3; --profile 5 opts into the word-label model; --profile 6 adds active mixer init + word induction cache; --profile 7 (MCM 0.85) upgrades the cache and adds the DMC state-graph input; --profile 8 adds the previous-line context and online number-memory fast path to profile 7; --profile 5|6 with --splits N requires --wrt; --no-candc selects WRS4; --profile 0..8 explicit profile; --no-wrt NEI9 p3d; --legacy-wrs3 legacy WRS3 encode)\n";
        return 2;
    }
    const string& cmd = pos[0];
    bool ok = false;
    if (cmd == "c" || cmd == "neif") {
        if (splits == 1) {
            ok = encode_neif(abs_path(pos[1]), pos[2], splits, primer_mb, use_wrt, eff_profile, eff_candc);
        } else {
            ok = encode_neif(abs_path(pos[1]), pos[2], splits, primer_mb, use_wrt,
                             split_wl_profile ? eff_profile : -1, false);
        }
    } else if (cmd == "d") {
        if (splits_cli || primer_cli || wrt_cli || order1_cli || role_cli || candc_cli || profile_cli || legacy_cli) {
            cerr << "--splits/--primer-mb/--wrt/--profile/--order1-off/--role/--candc/--legacy-wrs3 are encode-only; decoder reads format/profile from the archive\n";
            return 2;
        }
        ok = decode_neif(abs_path(pos[1]), pos[2]);
    } else {
        cerr << "unknown command\n";
        return 2;
    }
    return ok ? 0 : 1;
}

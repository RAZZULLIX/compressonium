// Copyright (c) 2026 LABORATORI RAZZULLIX SRL <https://laboratorirazzullix.it>
// SPDX-License-Identifier: GPL-3.0-or-later
//
// This file is part of Compressonium. It is free software: you can redistribute
// it and/or modify it under the terms of the GNU General Public License as
// published by the Free Software Foundation, either version 3 of the License,
// or (at your option) any later version. Distributed WITHOUT ANY WARRANTY;
// see LICENSE for the full terms.
#include <bits/stdc++.h>
#include <unistd.h>
#include "identity_fields_filter.hpp"
#include "wiki_echo_ref.hpp"
#include "mcm084_par.hpp"
using namespace std;

static string mcm083_path() {
    return repo_paths::find_executable("COMPRESSONIUM_MCM083",
        {"src/third_party/mcm083/mcm-text",
         "../src/third_party/mcm083/mcm-text",
         "mcm083/mcm-text"},
        "src/third_party/mcm083/mcm-text");
}
static bool helper083_run(const vector<uint8_t>& in, vector<uint8_t>& out, bool decomp) {
    static atomic_uint64_t seq{0};
    string base = "/tmp/cmpmax083_" + to_string((long)getpid()) + "_" + to_string(seq.fetch_add(1));
    string ip = base + ".in", op = base + ".out";
    { ofstream f(ip, ios::binary); if (!f) return false; f.write((const char*)in.data(), in.size()); }
    string cmd = "\"" + mcm083_path() + "\" " + (decomp ? "d " : "-x11 ");
    cmd += "\"" + ip + "\" \"" + op + "\" >/dev/null 2>&1";
    int rc = system(cmd.c_str());
    if (rc != 0) { ::unlink(ip.c_str()); ::unlink(op.c_str()); return false; }
    ifstream f(op, ios::binary);
    if (!f) { ::unlink(ip.c_str()); ::unlink(op.c_str()); return false; }
    out.assign((istreambuf_iterator<char>(f)), {});
    f.close(); ::unlink(ip.c_str()); ::unlink(op.c_str());
    return true;
}
static vector<uint8_t> read_all(const char* path) {
    ifstream f(path, ios::binary);
    if (!f) { cerr << "cannot open " << path << "\n"; exit(1); }
    return vector<uint8_t>((istreambuf_iterator<char>(f)), {});
}
static void write_all(const char* path, const vector<uint8_t>& v) {
    ofstream f(path, ios::binary);
    if (!f) { cerr << "cannot write " << path << "\n"; exit(1); }
    f.write((const char*)v.data(), v.size());
}
int main(int argc, char** argv) {
    if (argc != 4) {
        cerr << "usage: compressonium.max cmcm084fl|cmcm083fl|d in out\n"; return 2;
    }
    string cmd = argv[1];
    bool encode = (cmd == "cmcm084fl" || cmd == "cmcm083fl" || cmd == "c");
    bool decode = (cmd == "d");
    if (!encode && !decode) { cerr << "unknown command\n"; return 2; }
    int mode = (cmd == "cmcm084fl") ? 35 : 33;
    vector<uint8_t> in = read_all(argv[2]), out;
    if (encode) {
        vector<uint8_t> id, we, arc;
        if (!idfields::encode(in, id) || !wiki_echo_ref::encode(id, we)) {
            cerr << "max transform encode failed\n"; return 1;
        }
        bool ok = mode == 35 ? mcm084p::encode_parallel(we, arc, mcm084p::splits_from_env(1)) : helper083_run(we, arc, false);
        if (!ok) { cerr << "max backend encode failed\n"; return 1; }
        out.insert(out.end(), {'C','M','P','3'});
        out.push_back((uint8_t)mode);
        uint64_t sz = in.size();
        for (int i = 0; i < 8; ++i) out.push_back((uint8_t)(sz >> (8 * i)));
        out.insert(out.end(), arc.begin(), arc.end());
    } else {
        if (in.size() < 13 || string((char*)in.data(), 4) != "CMP3" ||
            (in[4] != 33 && in[4] != 35)) {
            cerr << "not a supported CMP3 archive\n"; return 1;
        }
        mode = in[4];
        uint64_t want = 0;
        for (int i = 0; i < 8; ++i) want |= (uint64_t)in[5 + i] << (8 * i);
        vector<uint8_t> arc(in.begin() + 13, in.end()), we, id;
        bool ok = mode == 35 ? mcm084p::decode_parallel(arc, we) : helper083_run(arc, we, true);
        if (!ok || !wiki_echo_ref::decode(we, id) || !idfields::decode(id, out)) {
            cerr << "max decode failed\n"; return 1;
        }
        if (out.size() != want) { cerr << "size mismatch\n"; return 1; }
    }
    write_all(argv[3], out);
    return 0;
}

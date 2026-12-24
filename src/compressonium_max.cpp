#include <bits/stdc++.h>
#include <unistd.h>
#include "identity_fields_filter.hpp"
#include "wiki_echo_ref.hpp"
using namespace std;

static string mcm083_path() {
    const char* env = getenv("COMPRESSONIUM_MCM083");
    if (env && *env) return string(env);
    const char* cands[] = {
        "src/third_party/mcm083/mcm-text",
        "../src/third_party/mcm083/mcm-text",
        "/home/raz/compressonium/compressonium/src/third_party/mcm083/mcm-text"
    };
    for (const char* c : cands) if (access(c, X_OK) == 0) return string(c);
    return cands[0];
}
static bool helper_run(const vector<uint8_t>& in, vector<uint8_t>& out, bool decomp) {
    static atomic_uint64_t seq{0};
    string base = "/tmp/cmpmax_" + to_string((long)getpid()) + "_" + to_string(seq.fetch_add(1));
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
    if (argc != 4 || (argv[1][0] != 'c' && argv[1][0] != 'd')) {
        cerr << "usage: compressonium.max c|d in out\n"; return 2;
    }
    vector<uint8_t> in = read_all(argv[2]), out;
    if (argv[1][0] == 'c') {
        vector<uint8_t> id, we, arc;
        if (!idfields::encode(in, id) || !wiki_echo_ref::encode(id, we) ||
            !helper_run(we, arc, false)) { cerr << "max encode failed\n"; return 1; }
        out.insert(out.end(), {'C','M','P','3'});
        out.push_back(33);
        uint64_t sz = in.size();
        for (int i = 0; i < 8; ++i) out.push_back((uint8_t)(sz >> (8 * i)));
        out.insert(out.end(), arc.begin(), arc.end());
    } else {
        if (in.size() < 13 || string((char*)in.data(), 4) != "CMP3" || in[4] != 33) {
            cerr << "not a CMP3 mode-33 archive\n"; return 1;
        }
        uint64_t want = 0;
        for (int i = 0; i < 8; ++i) want |= (uint64_t)in[5 + i] << (8 * i);
        vector<uint8_t> arc(in.begin() + 13, in.end()), we, id;
        if (!helper_run(arc, we, true) || !wiki_echo_ref::decode(we, id) ||
            !idfields::decode(id, out)) { cerr << "max decode failed\n"; return 1; }
        if (out.size() != want) { cerr << "size mismatch\n"; return 1; }
    }
    write_all(argv[3], out);
    return 0;
}

#include <bits/stdc++.h>
using namespace std;
#include "mcm_comm.hpp"
#include "wrt_preproc.hpp"
#include "legacy_fixtures.hpp"

static bool read_file(const char* p, vector<uint8_t>& out) {
    ifstream f(p, ios::binary | ios::ate);
    if (!f) return false;
    streamoff n = f.tellg(); if (n < 0) return false;
    out.resize((size_t)n); f.seekg(0, ios::beg);
    if (n) f.read((char*)out.data(), n);
    return f.good() || (n == 0 && f.eof());
}
static bool write_file(const char* p, const vector<uint8_t>& v) {
    ofstream f(p, ios::binary); if (!f) return false;
    f.write((const char*)v.data(), (streamsize)v.size()); return f.good();
}
static void put_u64_at(vector<uint8_t>& v, size_t off, uint64_t x) {
    for (int i = 0; i < 8; ++i) v[off+i] = (uint8_t)(x >> (8*i));
}
static vector<uint8_t> vec(const uint8_t* p, size_t n) { return vector<uint8_t>(p, p + n); }
int main() {
    using namespace legacy_fixtures;
    vector<uint8_t> pat = wrt_page_boundary_pattern();
    auto make_text = [](size_t n, const string& unit) {
        vector<uint8_t> v; v.reserve(n);
        while (v.size() < n) for (char c : unit) { v.push_back((uint8_t)c); if (v.size() == n) break; }
        return v;
    };
    auto mk_cwr2_expected = [&]() {
        auto v = make_text(4096, "WRT page boundary test. ");
        for (size_t i = 0; i + pat.size() <= v.size(); i += 512) copy(pat.begin(), pat.end(), v.begin() + i);
        return v;
    };
    int failures = 0;
    auto check = [&](bool cond, const string& what) {
        if (!cond) { cerr << "FAIL: " << what << "\n"; ++failures; }
        else cout << "ok: " << what << "\n";
    };
    {
        auto arc = vec(cwr1_payload, cwr1_payload_size);
        auto exp = make_text(4096, "Compressonium legacy CWR1 fixture text. The quick brown fox jumps over the lazy dog. ");
        vector<uint8_t> out;
        check(mcmcomm::is_wrt_payload(arc), "cwr1 magic dispatch");
        check(!mcmcomm::is_comm_payload(arc), "cwr1 not comm");
        check(mcmcomm::decode_wrt_payload(arc, out, {}) && out == exp, "cwr1 decode exact");
        out.clear();
        check(mcmcomm::decode_wrt_payload(arc, out, pat) && out == exp, "cwr1 decode ignores pattern exact");
        auto bad = arc; bad.resize(arc.size() / 2);
        check(!mcmcomm::decode_wrt_payload(bad, out, {}), "cwr1 truncated rejected");
    }
    {
        auto arc = vec(cwr2_payload, cwr2_payload_size);
        auto exp = mk_cwr2_expected();
        vector<uint8_t> out;
        check(mcmcomm::is_wrt_payload(arc), "cwr2 magic dispatch");
        check(pat.size() == 6 && pat[0] == 0x4c && pat[1] == 0x2f, "derived page pattern");
        check(mcmcomm::decode_wrt_payload(arc, out, pat) && out == exp, "cwr2 decode exact");
        out.clear();
        check(!mcmcomm::decode_wrt_payload(arc, out, {}), "cwr2 empty pattern rejected");
        vector<uint8_t> pat9 = pat; pat9.push_back(0); pat9.push_back(0); pat9.push_back(0); pat9.push_back(0); pat9.push_back(0);
        check(!mcmcomm::decode_wrt_payload(arc, out, pat9), "cwr2 oversize pattern rejected");
        auto bad = arc; bad.resize(arc.size() / 2);
        check(!mcmcomm::decode_wrt_payload(bad, out, pat), "cwr2 truncated rejected");
        bad = arc; put_u64_at(bad, 8, UINT64_MAX);
        check(!mcmcomm::decode_wrt_payload(bad, out, pat), "cwr2 overflow a0_len rejected");
        bad = arc; bad.push_back(0);
        check(!mcmcomm::decode_wrt_payload(bad, out, pat), "cwr2 trailing byte rejected");
    }
    {
        auto arc = vec(cms4_payload, cms4_payload_size);
        auto exp = make_text(4096, "CMS4 legacy wfork fixture text. The quick brown fox jumps over the lazy dog. ");
        vector<uint8_t> out;
        check(mcmcomm::is_comm_payload(arc), "cms4 magic dispatch");
        check(!mcmcomm::is_wrt_payload(arc), "cms4 not wrt");
        check(mcmcomm::decode_comm(arc, out) && out == exp, "cms4 decode exact");
        auto bad = arc; bad.resize(arc.size() / 2);
        check(!mcmcomm::decode_comm(bad, out), "cms4 truncated rejected");
        bad = arc; put_u64_at(bad, 48, UINT64_MAX);
        check(!mcmcomm::decode_comm(bad, out), "cms4 overflow hdr_arc_len rejected");
        bad = arc; bad.push_back(0);
        check(!mcmcomm::decode_comm(bad, out), "cms4 trailing byte rejected");
    }
    {
        auto arc = vec(cmsa_payload, cmsa_payload_size);
        auto exp = make_text(4096, "CMSA p3 legacy wfork fixture. </page>\nNext page text continues here. ");
        vector<uint8_t> out;
        check(mcmcomm::is_comm_payload(arc), "cmsa magic dispatch");
        check(mcmcomm::decode_comm(arc, out) && out == exp, "cmsa decode exact");
        auto bad = arc; bad.resize(arc.size() / 2);
        check(!mcmcomm::decode_comm(bad, out), "cmsa truncated rejected");
        bad = arc; put_u64_at(bad, 48, UINT64_MAX);
        check(!mcmcomm::decode_comm(bad, out), "cmsa overflow hdr_arc_len rejected");
    }
    {
        string tmp = "/tmp/fixpatcheck_" + to_string((long)getpid());
        filesystem::create_directories(tmp);
        vector<uint8_t> in(2048, 'a');
        write_file((tmp + "/in.raw").c_str(), in);
        vector<uint8_t> pat9 = pat; pat9.push_back(0); pat9.push_back(0); pat9.push_back(0);
        write_file((tmp + "/pat9.bin").c_str(), pat9);
        string helper = mcmcomm::helper_path();
        bool ok = mcmcomm::run_helper(helper, tmp, {"bodyenc", "-", "in.raw", "out.arc"}, false, true, false, tmp + "/pat9.bin");
        check(!ok, "helper rejects 9-byte page pattern");
        bool ok2 = mcmcomm::run_helper(helper, tmp, {"bodyenc", "-", "in.raw", "out2.arc"}, false, true, false, tmp + "/missing.bin");
        check(!ok2, "helper rejects missing page pattern file");
        filesystem::remove_all(tmp);
    }
    if (failures) { cerr << failures << " failures\n"; return 1; }
    cout << "ALL LEGACY FIXTURE CHECKS PASSED\n";
    return 0;
}

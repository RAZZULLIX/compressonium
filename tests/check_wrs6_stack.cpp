#include <bits/stdc++.h>
using namespace std;
#include "mcm_comm.hpp"
#include "wrt_preproc.hpp"
#include "wrt_candc.hpp"

int main() {
    int failures = 0;
    auto check = [&](bool cond, const string& what) {
        cout << (cond ? "ok: " : "FAIL: ") << what << "\n";
        if (!cond) ++failures;
    };
    vector<uint8_t> pat = wrt_page_boundary_pattern();
    check(pat.size() == 6 && pat[0] == 0x4c && pat[1] == 0x2f,
          "derived 6-byte WRT page pattern");
    string prime = wrt_dict_cached_path();
    check(!prime.empty(), "materialized dictionary path available");
    ifstream pf(prime, ios::binary | ios::ate);
    check(pf && pf.tellg() > 500000, "materialized dictionary is non-trivial");
    pf.close();

    vector<uint8_t> stream;
    const string unit = "The quick brown fox jumps over the lazy dog. WRS6 SCOWL stack fixture. : = ? UPPER Lower 0123456789\n";
    for (int i = 0; i < 48; ++i) stream.insert(stream.end(), unit.begin(), unit.end());
    for (uint8_t b : {0x40u, 0x3du, 0x0cu, 0x3fu, 0x07u, 0x3au}) stream.push_back(b);

    vector<uint8_t> payload, out;
    bool enc = mcmcomm::encode_wrt_single(stream, payload, true, pat, 3, true, prime, true);
    check(enc, "WRS6 stack encode succeeds");
    check(payload.size() >= 13 && memcmp(payload.data(), "WRS6", 4) == 0,
          "WRS6 stack encode magic");
    check(payload.size() >= 13 && payload[12] == mcmcomm::kWrs4ProfileRoleOrder1Off,
          "WRS6 stack profile id (profile 3)");
    check(mcmcomm::is_wrt_payload(payload), "WRS6 is_wrt_payload");
    check(!mcmcomm::decode_wrt_payload(payload, out, pat),
          "WRS6 decode without prime rejected");
    out.clear();
    check(mcmcomm::decode_wrt_payload(payload, out, pat, prime) && out == stream,
          "WRS6 stack decode exact");

    auto bad = payload;
    bad.resize(10);
    check(!mcmcomm::decode_wrt_payload(bad, out, pat, prime),
          "WRS6 short header rejected");
    bad = payload;
    bad.resize(13);
    check(!mcmcomm::decode_wrt_payload(bad, out, pat, prime),
          "WRS6 missing body rejected");
    bad = payload;
    bad[12] = 5;
    check(!mcmcomm::decode_wrt_payload(bad, out, pat, prime),
          "WRS6 unknown profile rejected");

    // Legacy WRS5 profile 3 path must remain intact when prime/stack are off.
    vector<uint8_t> legacy_payload, legacy_out;
    bool enc5 = mcmcomm::encode_wrt_single(stream, legacy_payload, true, pat, 3, true);
    check(enc5 && legacy_payload.size() >= 13 &&
          memcmp(legacy_payload.data(), "WRS5", 4) == 0,
          "legacy WRS5 profile3 encode magic");
    check(mcmcomm::decode_wrt_payload(legacy_payload, legacy_out, pat) &&
          legacy_out == stream,
          "legacy WRS5 profile3 decode exact");

    if (failures) { cerr << failures << " failures\n"; return 1; }
    cout << "ALL WRS6 STACK CHECKS PASSED\n";
    return 0;
}

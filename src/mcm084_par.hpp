#pragma once
#include <bits/stdc++.h>
#include <unistd.h>
#include <limits.h>
#include <errno.h>
#include <sys/stat.h>
#include <atomic>
#include <thread>
#include <filesystem>

namespace mcm084p {

static inline string path() {
    const char* env = getenv("COMPRESSONIUM_MCM084");
    if (env && *env) return string(env);
    const char* cands[] = {
        "src/third_party/mcm084/mcm-text",
        "../src/third_party/mcm084/mcm-text",
        "/home/raz/compressonium/compressonium/src/third_party/mcm084/mcm-text"
    };
    for (const char* c : cands) if (access(c, X_OK) == 0) return string(c);
    return cands[0];
}

static inline bool run(const vector<uint8_t>& in, vector<uint8_t>& out, bool decompress) {
    static atomic_uint64_t seq{0};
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
    }
    string hp = path();
    char resolved[PATH_MAX];
    if (realpath(hp.c_str(), resolved)) hp = resolved;
    string cmd = "cd \"" + dir + "\" && \"" + hp + "\" ";
    if (!decompress) cmd += "-x11 data.bin archive.mcm ";
    else cmd += "d archive.mcm out ";
    cmd += ">/dev/null 2>&1";
    int rc = system(cmd.c_str());
    if (rc != 0) {
        cerr << "mcm084: helper failed rc=" << rc << "\n";
        filesystem::remove_all(dir);
        return false;
    }
    string read_path = decompress ? ip : ap;
    ifstream f(read_path, ios::binary);
    if (!f) { filesystem::remove_all(dir); return false; }
    out.assign((istreambuf_iterator<char>(f)), {});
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

static inline bool encode_parallel2(const vector<uint8_t>& in, vector<uint8_t>& payload) {
    if (in.size() < 2) return false;
    // 80/20 split: a single MCM stream decodes slower than the 600 s ceiling,
    // while two equal halves lose ~3 MB to model resets. 80/20 keeps the
    // larger stream under the limit with much smaller reset loss.
    size_t mid = in.size() - in.size() / 5;
    vector<uint8_t> a(in.begin(), in.begin() + mid);
    vector<uint8_t> b(in.begin() + mid, in.end());
    vector<uint8_t> oa, ob;
    bool ok0 = false, ok1 = false;
    thread t0([&] { ok0 = run(a, oa, false); });
    thread t1([&] { ok1 = run(b, ob, false); });
    t0.join();
    t1.join();
    if (!ok0 || !ok1) return false;
    payload.clear();
    payload.reserve(20 + oa.size() + ob.size());
    put_u32(payload, 2);
    put_u64(payload, (uint64_t)oa.size());
    put_u64(payload, (uint64_t)ob.size());
    payload.insert(payload.end(), oa.begin(), oa.end());
    payload.insert(payload.end(), ob.begin(), ob.end());
    return true;
}

static inline bool decode_parallel2(const vector<uint8_t>& payload, vector<uint8_t>& out) {
    size_t p = 0;
    uint32_t n = 0;
    uint64_t l0 = 0, l1 = 0;
    if (!get_u32(payload, p, n) || n != 2) return false;
    if (!get_u64(payload, p, l0) || !get_u64(payload, p, l1)) return false;
    if (l0 > payload.size() - p || l1 > payload.size() - p - (size_t)l0) return false;
    vector<uint8_t> a(payload.begin() + p, payload.begin() + p + (size_t)l0);
    p += (size_t)l0;
    vector<uint8_t> b(payload.begin() + p, payload.begin() + p + (size_t)l1);
    vector<uint8_t> oa, ob;
    bool ok0 = false, ok1 = false;
    thread t0([&] { ok0 = run(a, oa, true); });
    thread t1([&] { ok1 = run(b, ob, true); });
    t0.join();
    t1.join();
    if (!ok0 || !ok1) return false;
    out.clear();
    out.reserve(oa.size() + ob.size());
    out.insert(out.end(), oa.begin(), oa.end());
    out.insert(out.end(), ob.begin(), ob.end());
    return true;
}

} // namespace mcm084p

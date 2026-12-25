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

namespace mcmcomm {

static constexpr uint8_t kMagicBytes[4] = {0x43u, 0x4Du, 0x53u, 0x31u}; // "CMS1"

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

static inline bool run_helper(const string& helper, const string& dir, const vector<string>& args) {
    string cmd = "cd \"" + dir + "\" && GLIBC_TUNABLES=glibc.malloc.hugetlb=1 \"" + helper + "\"";
    for (const auto& a : args) cmd += " \"" + a + "\"";
    cmd += " >/dev/null 2>&1";
    int rc = system(cmd.c_str());
    return rc == 0;
}

// primer_mb < 0: automatic budget targeting 0.52 * L per-worker raw work.
// primer_mb == 0: classic independent split payload (returns false so caller uses legacy path).
static inline bool encode_comm(const vector<uint8_t>& in, vector<uint8_t>& payload,
                               uint32_t splits, int64_t primer_mb) {
    if (splits < 2 || primer_mb == 0) return false;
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
    if (!run_helper(helper, dir, {"dictgen", "comb.raw", "dict.txt", "hdr.bin"})) { cleanup(); return false; }
    uint64_t hdr_len = 0;
    if (!file_size(H("hdr.bin"), hdr_len)) { cleanup(); return false; }

    // Filter all chunk raw streams + T concurrently.
    auto filter_one = [&](const string& raw, const string& body, const string& hcheck) -> bool {
        return run_helper(helper, dir, {"dictfilter", "dict.txt", raw, body, hcheck});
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
    if (!run_helper(helper, dir, {"bodyenc", "-", "hdr.bin", "hdr.arc"})) { cleanup(); return false; }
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
            if (!run_helper(helper, dir, {"bodyenc", prime, body, arc})) { ok = false; return; }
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
    for (int i = 0; i < 4; ++i) payload.push_back((uint8_t)kMagicBytes[i]);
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

static inline bool is_comm_payload(const vector<uint8_t>& payload) {
    return payload.size() >= 8 && memcmp(payload.data(), kMagicBytes, 4) == 0;
}

static inline bool decode_comm(const vector<uint8_t>& payload, vector<uint8_t>& out) {
    size_t p = 0;
    if (payload.size() < 8 || memcmp(payload.data(), kMagicBytes, 4) != 0) return false;
    p = 4;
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
    const uint64_t L = a0_len + W;
    uint64_t sum_c = 0;
    for (auto x : c_lens) sum_c += x;
    if (L > UINT64_MAX - sum_c) return false;
    if (L + sum_c != a0_len + W + sum_c) return false;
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
    if (!run_helper(helper, dir, {"bodydec", "-", "-", "0", "hdr.arc", "hdr.bin", to_string(hdr_len)})) {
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
            if (!run_helper(helper, dir, {"bodydec", "hdr.bin", prev, prefix, arc, filtered, to_string(body_filt_len[i])})) { ok = false; return; }
            if (!run_helper(helper, dir, {"dictunfilter", "hdr.bin", filtered, raw})) { ok = false; return; }
        });
    }
    for (auto& t : threads) t.join();
    if (!ok) { cleanup(); return false; }

    // Reassemble original stream: A0 | T | C1 | ... | C_{K-1}.
    vector<uint8_t> r0;
    if (!read_file_vec(H("r0.raw"), r0)) { cleanup(); return false; }
    if (r0.size() != W + a0_len) { cleanup(); return false; }
    out.clear();
    uint64_t out_len = a0_len + W + sum_c;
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

static constexpr uint8_t kMagicWRS1[4] = {0x57u, 0x52u, 0x53u, 0x31u}; // "WRS1"
static constexpr uint8_t kMagicCWR1[4] = {0x43u, 0x57u, 0x52u, 0x31u}; // "CWR1"

static inline bool is_wrt_payload(const vector<uint8_t>& payload) {
    return payload.size() >= 16 &&
           (memcmp(payload.data(), kMagicWRS1, 4) == 0 || memcmp(payload.data(), kMagicCWR1, 4) == 0);
}

static inline bool encode_wrt_single(const vector<uint8_t>& stream, vector<uint8_t>& payload) {
    if (stream.empty()) return false;
    char tmpl[] = "/tmp/cmpwrsXXXXXX";
    char* td = mkdtemp(tmpl);
    if (!td) return false;
    string dir(td);
    auto cleanup = [&]() { filesystem::remove_all(dir); };
    auto H = [&](const string& f) { return dir + "/" + f; };
    if (!write_slice(H("in.bin"), stream, 0, stream.size())) { cleanup(); return false; }
    string helper = helper_path();
    if (!run_helper(helper, dir, {"bodyenc", "-", "in.bin", "out.arc"})) { cleanup(); return false; }
    vector<uint8_t> arc;
    if (!read_file_vec(H("out.arc"), arc) || arc.empty()) { cleanup(); return false; }
    payload.clear();
    payload.reserve(12 + arc.size());
    for (int i = 0; i < 4; ++i) payload.push_back(kMagicWRS1[i]);
    put_u64(payload, (uint64_t)stream.size());
    payload.insert(payload.end(), arc.begin(), arc.end());
    cleanup();
    return true;
}

static inline bool decode_wrt_single(const vector<uint8_t>& payload, vector<uint8_t>& out) {
    if (payload.size() < 12 || memcmp(payload.data(), kMagicWRS1, 4) != 0) return false;
    size_t p = 4;
    uint64_t raw_len = 0;
    if (!get_u64(payload, p, raw_len) || raw_len == 0 || raw_len > (1ull << 40)) return false;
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
    if (!run_helper(helper, dir, {"bodydec", "-", "-", "0", "in.arc", "out.raw", to_string(raw_len)})) { cleanup(); return false; }
    if (!read_file_vec(H("out.raw"), out)) { cleanup(); return false; }
    cleanup();
    return out.size() == raw_len;
}

static inline bool encode_comm_raw(const vector<uint8_t>& in, vector<uint8_t>& payload,
                                   uint32_t splits, int64_t primer_mb) {
    if (splits < 2 || primer_mb == 0) return false;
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
        if (!run_helper(helper, dir, {"bodyenc", "-", "body0.raw", "a0.arc"})) { ok = false; return; }
        if (!file_size(H("a0.arc"), body_arc_len[0])) ok = false;
    });
    for (uint32_t i = 1; i < splits; ++i) {
        threads.emplace_back([&, i] {
            if (!run_helper(helper, dir, {"bodyenc", "T.raw", "c" + to_string(i) + ".raw", "a" + to_string(i) + ".arc"})) { ok = false; return; }
            if (!file_size(H("a" + to_string(i) + ".arc"), body_arc_len[i])) ok = false;
        });
    }
    for (auto& t : threads) t.join();
    if (!ok) { cleanup(); return false; }

    uint64_t total = 4 + 4 + 8 * (2 + (splits - 1) + splits);
    for (auto x : body_arc_len) total += x;
    payload.clear();
    payload.reserve((size_t)total);
    for (int i = 0; i < 4; ++i) payload.push_back(kMagicCWR1[i]);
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

static inline bool decode_comm_raw(const vector<uint8_t>& payload, vector<uint8_t>& out) {
    if (payload.size() < 16 || memcmp(payload.data(), kMagicCWR1, 4) != 0) return false;
    size_t p = 4;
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
    size_t off = p;
    for (uint32_t i = 0; i < splits; ++i) {
        vector<uint8_t> a(payload.begin() + off, payload.begin() + off + (size_t)body_arc_len[i]);
        if (!write_slice(H("a" + to_string(i) + ".arc"), a, 0, a.size())) { cleanup(); return false; }
        off += (size_t)body_arc_len[i];
    }
    atomic<bool> ok(true);
    vector<thread> threads;
    threads.emplace_back([&] {
        if (!run_helper(helper, dir, {"bodydec", "-", "-", "0", "a0.arc", "r0.raw", to_string(W + a0_len)})) ok = false;
    });
    for (uint32_t i = 1; i < splits; ++i) {
        threads.emplace_back([&, i] {
            if (!run_helper(helper, dir, {"bodydec", "-", "a0.arc", to_string(W), "a" + to_string(i) + ".arc", "r" + to_string(i) + ".raw", to_string(c_lens[i - 1])})) ok = false;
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

static inline bool decode_wrt_payload(const vector<uint8_t>& payload, vector<uint8_t>& out) {
    if (payload.size() < 16) return false;
    if (memcmp(payload.data(), kMagicWRS1, 4) == 0) return decode_wrt_single(payload, out);
    if (memcmp(payload.data(), kMagicCWR1, 4) == 0) return decode_comm_raw(payload, out);
    return false;
}

} // namespace mcmcomm

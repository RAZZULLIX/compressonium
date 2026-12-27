// Copyright (c) 2026 LABORATORI RAZZULLIX SRL <https://laboratorirazzullix.it>
// SPDX-License-Identifier: GPL-3.0-or-later
//
// This file is part of Compressonium. It is free software: you can redistribute
// it and/or modify it under the terms of the GNU General Public License as
// published by the Free Software Foundation, either version 3 of the License,
// or (at your option) any later version. Distributed WITHOUT ANY WARRANTY;
// see LICENSE for the full terms.
// Compressonium - hybrid BWT compressor and KAISEN feature testbed.
// Container v3: CMP3 | mode(1) | orig_size(8) | payload
//   0: own BWT context codec (raw)
//   1: record filter -> own BWT context codec
//   2: libbsc QLFC/BWT backend (raw)                         [default fast]
//   3: record filter -> libbsc QLFC/BWT backend             [record-like]
//   4: LZP goal winner -> adaptive order-0 range coder
//   5: dedup goal winner -> adaptive order-0 range coder
//   6: word transform goal winner -> adaptive order-0 range coder
//   7: PPMd order-2 goal winner (full codec)
//   8: context-mix goal winner (full codec)
//   9: logistic-mixer goal winner (full codec)
//  10: BWT -> MTF-RLE goal winner -> adaptive range coder
//  11: MCM 0.84 context-mixing backend (-m9)
//  12: MCM 0.84 context-mixing backend (-h9)
// 13: wiki title+link echo -> libbsc QLFC/BWT
// 36: page-id delta -> extended wiki title/link echo -> libbsc QLFC/BWT
// 37: page-id delta -> extended title/link echo -> numeric/URL tokenizer ->
//     libbsc QLFC/BWT
// 38: page-id delta -> extended title/link echo -> title-word echo ->
//     numeric/URL tokenizer -> libbsc QLFC/BWT
// 39: like 38 with exact/lower/Title/UPPER title-word case variants
//     (auto for wiki-like inputs)
// 40: like 39 with reversible XML page-header tokenization
//     (auto for wiki-like inputs)
//  14: wiki title echo -> libbsc QLFC/BWT
//  15: wiki link echo -> libbsc QLFC/BWT
// 16: fx2 WRT/dictionary preprocessing -> libbsc QLFC/BWT
// 17: wiki title+link echo -> fx2 WRT -> libbsc QLFC/BWT
// 27: wiki title+link echo -> numeric/url tokenizer -> fx2 WRT -> libbsc
// 29: census number rules -> wiki echo -> numeric -> fx2 WRT -> libbsc
// 30: revision-field predictor -> census rules -> wiki echo -> numeric -> WRT -> libbsc
// 31: pinned top-44 MCM 0.83 text backend (-x11)
// 33: top-44 revision fields + wiki echo -> MCM 0.83 (-x11)
// 35: top-44 revision fields + wiki echo -> MCM 0.84 (-x11)
#include "bwt_codec.hpp"
#include "filters.hpp"
#include "libbsc_backend.hpp"
#include "range_codec.hpp"
#include "lzp_filter.hpp"
#include "dedup_filter.hpp"
#include "word_transform.hpp"
#include "ppmd_codec.hpp"
#include "ctxmix_codec.hpp"
#include "logmix_codec.hpp"
#include "mtf_rle_filter.hpp"
#include "mcm_backend.hpp"
#include "wiki_title_echo.hpp"
#include "wiki_link_echo.hpp"
#include "wiki_word_echo.hpp"
#include "numeric_url_filter.hpp"
#include "census_filter.hpp"
#include "identity_fields_filter.hpp"
#include "wiki_echo_ref.hpp"
#include "mcm084_par.hpp"
#include "wrt_preproc.hpp"
#include "header_tokenize.hpp"
#if defined(__linux__)
#include <sys/mman.h>
#endif
static inline void* cmp_alloc_thp(size_t n, size_t align) {
#if defined(__linux__)
    if (n >= (2u << 20)) {
        size_t al = align > (2u << 20) ? align : (2u << 20);
        void* p = nullptr;
        if (posix_memalign(&p, al, n) == 0) {
            madvise(p, n, MADV_HUGEPAGE);
            return p;
        }
    }
#else
    (void)align;
#endif
    if (align <= alignof(max_align_t)) return malloc(n ? n : 1);
    void* p = nullptr;
    if (posix_memalign(&p, align, n ? n : 1) == 0) return p;
    return nullptr;
}
void* operator new(size_t n) {
    void* p = cmp_alloc_thp(n, alignof(max_align_t));
    if (!p) throw bad_alloc();
    return p;
}
void* operator new[](size_t n) {
    void* p = cmp_alloc_thp(n, alignof(max_align_t));
    if (!p) throw bad_alloc();
    return p;
}
void* operator new(size_t n, const nothrow_t&) noexcept { return cmp_alloc_thp(n, alignof(max_align_t)); }
void* operator new[](size_t n, const nothrow_t&) noexcept { return cmp_alloc_thp(n, alignof(max_align_t)); }
void* operator new(size_t n, align_val_t al) {
    void* p = cmp_alloc_thp(n, (size_t)al);
    if (!p) throw bad_alloc();
    return p;
}
void* operator new[](size_t n, align_val_t al) {
    void* p = cmp_alloc_thp(n, (size_t)al);
    if (!p) throw bad_alloc();
    return p;
}
void* operator new(size_t n, align_val_t al, const nothrow_t&) noexcept { return cmp_alloc_thp(n, (size_t)al); }
void* operator new[](size_t n, align_val_t al, const nothrow_t&) noexcept { return cmp_alloc_thp(n, (size_t)al); }
void operator delete(void* p) noexcept { free(p); }
void operator delete[](void* p) noexcept { free(p); }
void operator delete(void* p, size_t) noexcept { free(p); }
void operator delete[](void* p, size_t) noexcept { free(p); }
void operator delete(void* p, align_val_t) noexcept { free(p); }
void operator delete[](void* p, align_val_t) noexcept { free(p); }
void operator delete(void* p, size_t, align_val_t) noexcept { free(p); }
void operator delete[](void* p, size_t, align_val_t) noexcept { free(p); }

static string mcm083_path() {
    return repo_paths::find_executable("COMPRESSONIUM_MCM083",
        {"src/third_party/mcm083/mcm-text",
         "../src/third_party/mcm083/mcm-text",
         "mcm083/mcm-text"},
        "src/third_party/mcm083/mcm-text");
}
static bool mcm083_run(const vector<uint8_t> &in, vector<uint8_t> &out, bool decompress) {
    static atomic_uint64_t seq{0};
    string base = "/tmp/cmpmcm083_" + to_string((long)getpid()) + "_" + to_string(seq.fetch_add(1));
    string ip = base + ".in", op = base + ".out";
    {
        ofstream f(ip, ios::binary);
        if (!f) { cerr << "mcm083: cannot write temp input\n"; return false; }
        f.write(reinterpret_cast<const char*>(in.data()), (streamsize)in.size());
    }
    string cmd = "\"" + mcm083_path() + "\" ";
    if (!decompress) cmd += "-x11 ";
    else cmd += "d ";
    cmd += "\"" + ip + "\" \"" + op + "\" >/dev/null 2>&1";
    int rc = system(cmd.c_str());
    if (rc != 0) {
        cerr << "mcm083: helper failed rc=" << rc << "\n";
        ::unlink(ip.c_str()); ::unlink(op.c_str());
        return false;
    }
    ifstream f(op, ios::binary);
    if (!f) { ::unlink(ip.c_str()); ::unlink(op.c_str()); return false; }
    out.assign((istreambuf_iterator<char>(f)), istreambuf_iterator<char>());
    f.close();
    ::unlink(ip.c_str()); ::unlink(op.c_str());
    return true;
}

static bool has_pat(const vector<uint8_t> &in, const char *pat, size_t limit) {
    size_t n = strlen(pat);
    if (!n || in.size() < n) return false;
    size_t end = min(in.size(), limit);
    for (size_t i = 0; i + n <= end; ++i)
        if (memcmp(in.data() + i, pat, n) == 0) return true;
    return false;
}
static bool wiki_like(const vector<uint8_t> &in) {
    const size_t lim = min<size_t>(in.size(), 1u << 20);
    if (has_pat(in, "<mediawiki", lim)) return true;
    return has_pat(in, "<page>", lim) && has_pat(in, "<title>", lim);
}
static thread_local vector<uint8_t> g_wiki_tmp;
static void wiki_echo_encode(const vector<uint8_t> &in, vector<uint8_t> &out) {
    auto &tmp = g_wiki_tmp;
    tmp.clear();
    tmp.reserve(in.size() + (in.size() >> 3) + 512);
    wiki_title_echo::encode(in, tmp);
    out.clear();
    out.reserve(tmp.size() + (tmp.size() >> 3) + 512);
    wiki_link_echo::encode(tmp, out);
    vector<uint8_t>().swap(tmp);
}
static void wiki_echo_decode(const vector<uint8_t> &in, vector<uint8_t> &out) {
    auto &tmp = g_wiki_tmp;
    tmp.clear();
    tmp.reserve(in.size() + (in.size() >> 3) + 512);
    wiki_link_echo::decode(in, tmp);
    out.clear();
    out.reserve(tmp.size() + (tmp.size() >> 3) + 512);
    wiki_title_echo::decode(tmp, out);
    vector<uint8_t>().swap(tmp);
}

namespace pageid_delta {
static const uint8_t* find_bytes(const uint8_t* p, size_t n, const char* s, size_t slen) {
    if (slen == 0 || n < slen) return nullptr;
    const size_t last = n - slen;
    size_t i = 0;
    const uint8_t first = (uint8_t)s[0];
    while (i <= last) {
        const uint8_t* q = (const uint8_t*)memchr(p + i, first, last - i + 1);
        if (!q) return nullptr;
        if (memcmp(q, s, slen) == 0) return q;
        i = (size_t)(q - p) + 1;
    }
    return nullptr;
}
static bool parse_u64_canon(const uint8_t* p, size_t maxn, uint64_t& v, size_t& len) {
    if (maxn == 0 || p[0] < '0' || p[0] > '9') return false;
    uint64_t acc = 0;
    size_t i = 0;
    while (i < maxn && p[i] >= '0' && p[i] <= '9') {
        unsigned d = (unsigned)(p[i] - '0');
        if (acc > (ULLONG_MAX - d) / 10) return false;
        acc = acc * 10 + d;
        i++;
    }
    if (i > 1 && p[0] == '0') return false;
    if (acc > (uint64_t)LLONG_MAX) return false;
    v = acc; len = i;
    return true;
}
static bool encode(const vector<uint8_t>& in, vector<uint8_t>& out) {
    out.clear();
    out.reserve(in.size());
    const uint8_t* d = in.data();
    size_t n = in.size(), i = 0;
    long long prev = 0;
    while (i < n) {
        const uint8_t* pg = find_bytes(d + i, n - i, "<page>", 6);
        if (!pg) { out.insert(out.end(), d + i, d + n); break; }
        size_t pgpos = (size_t)(pg - d);
        out.insert(out.end(), d + i, d + pgpos + 6);
        i = pgpos + 6;
        const uint8_t* tx = find_bytes(d + i, n - i, "<text", 5);
        if (!tx) { out.insert(out.end(), d + i, d + n); i = n; break; }
        size_t txpos = (size_t)(tx - d);
        const uint8_t* idp = find_bytes(d + i, txpos - i, "<id>", 4);
        if (!idp) return false;
        const uint8_t* revp = find_bytes(d + i, txpos - i, "<revision>", 10);
        if (revp && revp < idp) return false;
        size_t ds = (size_t)(idp - d) + 4;
        uint64_t v; size_t dl;
        if (!parse_u64_canon(d + ds, txpos - ds, v, dl)) return false;
        if (ds + dl + 5 > txpos || memcmp(d + ds + dl, "</id>", 5) != 0) return false;
        out.insert(out.end(), d + i, d + ds);
        long long delta = (long long)v - prev;
        char nb[24];
        auto nc = to_chars(nb, nb + sizeof(nb), delta);
        out.insert(out.end(), reinterpret_cast<uint8_t*>(nb), reinterpret_cast<uint8_t*>(nc.ptr));
        out.insert(out.end(), d + ds + dl, d + txpos);
        prev = (long long)v;
        const uint8_t* pe = find_bytes(d + txpos, n - txpos, "</page>", 7);
        size_t pend = pe ? (size_t)(pe - d) + 7 : n;
        out.insert(out.end(), d + txpos, d + pend);
        i = pend;
    }
    return true;
}
static bool decode(const vector<uint8_t>& in, vector<uint8_t>& out) {
    out.clear();
    out.reserve(in.size() + 1024);
    const uint8_t* d = in.data();
    size_t n = in.size(), i = 0;
    long long prev = 0;
    while (i < n) {
        const uint8_t* pg = find_bytes(d + i, n - i, "<page>", 6);
        if (!pg) { out.insert(out.end(), d + i, d + n); break; }
        size_t pgpos = (size_t)(pg - d);
        out.insert(out.end(), d + i, d + pgpos + 6);
        i = pgpos + 6;
        const uint8_t* tx = find_bytes(d + i, n - i, "<text", 5);
        if (!tx) { out.insert(out.end(), d + i, d + n); i = n; break; }
        size_t txpos = (size_t)(tx - d);
        const uint8_t* idp = find_bytes(d + i, txpos - i, "<id>", 4);
        if (!idp) return false;
        const uint8_t* revp = find_bytes(d + i, txpos - i, "<revision>", 10);
        if (revp && revp < idp) return false;
        size_t ds = (size_t)(idp - d) + 4;
        size_t p = ds;
        bool neg = false;
        if (p < txpos && d[p] == '-') { neg = true; p++; }
        if (p >= txpos || d[p] < '0' || d[p] > '9') return false;
        unsigned long long acc = 0;
        while (p < txpos && d[p] >= '0' && d[p] <= '9') {
            unsigned dig = (unsigned)(d[p] - '0');
            if (acc > (ULLONG_MAX - dig) / 10) return false;
            acc = acc * 10 + dig;
            p++;
        }
        long long delta = (long long)acc;
        if (neg) delta = -delta;
        if (p + 5 > txpos || memcmp(d + p, "</id>", 5) != 0) return false;
        long long v = prev + delta;
        prev = v;
        out.insert(out.end(), d + i, d + ds);
        char nb[24];
        auto nc = to_chars(nb, nb + sizeof(nb), v);
        out.insert(out.end(), reinterpret_cast<uint8_t*>(nb), reinterpret_cast<uint8_t*>(nc.ptr));
        out.insert(out.end(), d + p, d + txpos);
        const uint8_t* pe = find_bytes(d + txpos, n - txpos, "</page>", 7);
        size_t pend = pe ? (size_t)(pe - d) + 7 : n;
        out.insert(out.end(), d + txpos, d + pend);
        i = pend;
    }
    return true;
}
} // namespace pageid_delta

static void encode(vector<uint8_t> &in, vector<uint8_t> &out, uint8_t req_mode, bool auto_mode) {
    uint8_t mode = req_mode;
    const uint64_t orig_size = (uint64_t)in.size();
    if (auto_mode) {
        if (record_filter_like(in)) mode = 3;
        else if (wiki_like(in)) mode = 40;
        else mode = 2;
    }
    vector<uint8_t> work, payload;
    if (mode == 0 || mode == 1) {
        if (mode == 1) record_filter_encode(in, work); else work = in;
        bwt_encode(work, payload);
    } else if (mode == 2 || mode == 3) {
        if (mode == 3) record_filter_encode(in, work); else work = in;
        bool all_stored = bsc_encode(work, payload);
        if (auto_mode && mode == 2 && all_stored) {
            vector<uint8_t> alt_payload, alt_work;
            bwt_encode(in, alt_payload);
            if (alt_payload.size() < payload.size()) {
                mode = 0;
                payload.swap(alt_payload);
            }
            lzp_filter::encode(in, alt_work);
            alt_payload.clear();
            rc_encode_stream(alt_work, alt_payload);
            if (alt_payload.size() < payload.size()) {
                mode = 4;
                payload.swap(alt_payload);
            }
        }
    } else if (mode == 4) {
        lzp_filter::encode(in, work);
        rc_encode_stream(work, payload);
    } else if (mode == 5) {
        dedup_filter::encode(in, work);
        rc_encode_stream(work, payload);
    } else if (mode == 6) {
        word_transform::encode(in, work);
        rc_encode_stream(work, payload);
    } else if (mode == 7) {
        ppmd_codec::encode(in, payload);
    } else if (mode == 8) {
        ctxmix_codec::encode(in, payload);
    } else if (mode == 9) {
        logmix_codec::encode(in, payload);
    } else if (mode == 10) {
        const size_t n = in.size();
        vector<uint8_t> U(n);
        vector<int32_t> A(n + 1, 0);
        int32_t freq[256] = {0};
        int32_t primary = 0;
        if (n) {
            primary = libsais_bwt(in.data(), U.data(), A.data(), (int32_t)n, 0, freq);
            if (primary < 0) { cerr << "libsais_bwt failed\n"; exit(1); }
        }
        vector<uint8_t> trans;
        mtf_rle_filter::encode(U, trans);
        vector<uint8_t> rcs;
        rc_encode_stream(trans, rcs);
        put_i32(payload, primary);
        payload.insert(payload.end(), rcs.begin(), rcs.end());
    } else if (mode == 11 || mode == 12) {
        mcm_codec(in, payload, false, mode == 11 ? "-m9" : "-h9");
    } else if (mode == 39 || mode == 40) {
        vector<uint8_t> idt;
        if (!pageid_delta::encode(in, idt)) {
            vector<uint8_t>().swap(idt);
            mode = 13;
            wiki_echo_encode(in, work);
            vector<uint8_t>().swap(in);
        } else {
            in.clear();
            wiki_title_echo::encode_extended(idt, in);
            wiki_link_echo::encode_norm(in, idt);
            wiki_word_echo::encode(idt, in);
            if (!numeric_encode(in, idt)) { cerr << "numeric encode failed\n"; exit(1); }
            vector<uint8_t>().swap(in);
            if (mode == 40) {
                if (!header_tokenize::encode_inplace(idt)) { cerr << "header tokenize failed\n"; exit(1); }
            }
            work.swap(idt);
        }
        bool all_stored = bsc_encode(work, payload);
        vector<uint8_t>().swap(work);
        (void)all_stored;
    } else if (mode == 37) {
        vector<uint8_t> idt;
        if (!pageid_delta::encode(in, idt)) {
            vector<uint8_t>().swap(idt);
            mode = 13;
            wiki_echo_encode(in, work);
            vector<uint8_t>().swap(in);
        } else {
            vector<uint8_t>().swap(in);
            wiki_title_echo::encode_extended(idt, work);
            vector<uint8_t>().swap(idt);
            vector<uint8_t> linkw;
            wiki_link_echo::encode_norm(work, linkw);
            vector<uint8_t>().swap(work);
            vector<uint8_t> numw;
            if (!numeric_encode(linkw, numw)) { cerr << "numeric encode failed\n"; exit(1); }
            vector<uint8_t>().swap(linkw);
            work.swap(numw);
        }
        bool all_stored = bsc_encode(work, payload);
        vector<uint8_t>().swap(work);
        (void)all_stored;
    } else if (mode == 36) {
        vector<uint8_t> idt;
        if (!pageid_delta::encode(in, idt)) {
            vector<uint8_t>().swap(idt);
            mode = 13;
            wiki_echo_encode(in, work);
            vector<uint8_t>().swap(in);
        } else {
            vector<uint8_t>().swap(in);
            wiki_title_echo::encode_extended(idt, work);
            vector<uint8_t>().swap(idt);
            vector<uint8_t> linkw;
            wiki_link_echo::encode_norm(work, linkw);
            vector<uint8_t>().swap(work);
            work.swap(linkw);
        }
        bool all_stored = bsc_encode(work, payload);
        vector<uint8_t>().swap(work);
        (void)all_stored;
    } else if (mode >= 13 && mode <= 15) {
        if (mode == 13) wiki_echo_encode(in, work);
        else if (mode == 14) wiki_title_echo::encode(in, work);
        else wiki_link_echo::encode(in, work);
        vector<uint8_t>().swap(in);
        bool all_stored = bsc_encode(work, payload);
        vector<uint8_t>().swap(work);
        (void)all_stored;
 } else if (mode == 16 || mode == 17) {
   if (mode == 17) wiki_echo_encode(in, work); else work = in;
   vector<uint8_t> pre;
   wrt_encode(work, pre);
   bool all_stored = bsc_encode(pre, payload);
   (void)all_stored;
 } else if (mode == 27) {
   wiki_echo_encode(in, work);
   vector<uint8_t> num, pre;
   if (!numeric_encode(work, num)) { cerr << "numeric encode failed\n"; exit(1); }
   wrt_encode(num, pre);
   bool all_stored = bsc_encode(pre, payload);
   (void)all_stored;
 } else if (mode == 29) {
   vector<uint8_t> cen;
   if (!census_transform_mem(in, cen, true)) { cerr << "census encode failed\n"; exit(1); }
   wiki_echo_encode(cen, work);
   vector<uint8_t> num, pre;
   if (!numeric_encode(work, num)) { cerr << "numeric encode failed\n"; exit(1); }
   wrt_encode(num, pre);
   bool all_stored = bsc_encode(pre, payload);
   (void)all_stored;
 } else if (mode == 30) {
   vector<uint8_t> ident;
   if (!idfields::encode(in, ident)) { cerr << "identity encode failed\n"; exit(1); }
   vector<uint8_t> cen;
   if (!census_transform_mem(ident, cen, true)) { cerr << "census encode failed\n"; exit(1); }
   wiki_echo_encode(cen, work);
   vector<uint8_t> num, pre;
   if (!numeric_encode(work, num)) { cerr << "numeric encode failed\n"; exit(1); }
   wrt_encode(num, pre);
   bool all_stored = bsc_encode(pre, payload);
   (void)all_stored;
 } else if (mode == 31) {
   if (!mcm083_run(in, payload, false)) { cerr << "mcm083 encode failed\n"; exit(1); }
 } else if (mode == 33) {
   vector<uint8_t> id, we;
   if (!idfields::encode(in, id)) { cerr << "identity encode failed\n"; exit(1); }
   if (!wiki_echo_ref::encode(id, we)) { cerr << "wiki echo encode failed\n"; exit(1); }
   if (!mcm083_run(we, payload, false)) { cerr << "mcm083 fl encode failed\n"; exit(1); }
 } else if (mode == 35) {
   vector<uint8_t> id, we;
   if (!idfields::encode(in, id)) { cerr << "identity encode failed\n"; exit(1); }
   if (!wiki_echo_ref::encode(id, we)) { cerr << "wiki echo encode failed\n"; exit(1); }
    if (!mcm084p::encode_parallel(we, payload, mcm084p::splits_from_env(1))) { cerr << "mcm084 fl encode failed\n"; exit(1); }
 } else {
        cerr << "unsupported encode mode\n";
        exit(1);
    }

    out.insert(out.end(), {'C', 'M', 'P', '3'});
    out.push_back(mode);
    put_u64(out, orig_size);
    out.insert(out.end(), payload.begin(), payload.end());
}

static void decode(vector<uint8_t> &in, vector<uint8_t> &out) {
    if (in.size() < 13 || memcmp(in.data(), "CMP3", 4) != 0) {
        cerr << "bad magic\n";
        exit(1);
    }
    uint8_t mode = in[4];
    size_t p = 5;
    uint64_t orig = get_u64(in, p);
    const uint8_t* pdata = in.data() + p;
    size_t plen = in.size() - p;
    bool bsc_span = (mode == 2 || mode == 3 || (mode >= 13 && mode <= 15) ||
                     mode == 36 || mode == 37 || mode == 38 || mode == 39 || mode == 40 ||
                     mode == 16 || mode == 17 || mode == 27 || mode == 29 || mode == 30);
    vector<uint8_t> payload;
    if (!bsc_span) payload.assign(in.begin() + (ptrdiff_t)p, in.end());
    vector<uint8_t> work;
    if (mode <= 1) {
        bwt_decode(payload, work);
        if (mode == 1) record_filter_decode(work, out);
        else out = std::move(work);
    } else if (mode <= 3) {
        bsc_decode_span(pdata, plen, work);
        vector<uint8_t>().swap(in);
        if (mode == 3) record_filter_decode(work, out);
        else out = std::move(work);
    } else if (mode == 4) {
        rc_decode_stream(payload, work);
        lzp_filter::decode(work, out);
    } else if (mode == 5) {
        rc_decode_stream(payload, work);
        dedup_filter::decode(work, out);
    } else if (mode == 6) {
        rc_decode_stream(payload, work);
        word_transform::decode(work, out);
    } else if (mode == 7) {
        ppmd_codec::decode(payload, out);
    } else if (mode == 8) {
        ctxmix_codec::decode(payload, out);
    } else if (mode == 9) {
        logmix_codec::decode(payload, out);
    } else if (mode == 10) {
        if (payload.size() < 4) { cerr << "truncated mtf stream\n"; exit(1); }
        size_t q = 0;
        int32_t primary = get_i32(payload, q);
        vector<uint8_t> rcs(payload.begin() + (ptrdiff_t)q, payload.end());
        vector<uint8_t> trans, U;
        rc_decode_stream(rcs, trans);
        mtf_rle_filter::decode(trans, U);
        const size_t n = (size_t)orig;
        if (U.size() != n) { cerr << "mtf size mismatch\n"; exit(1); }
        int32_t freq[256] = {0};
        for (uint8_t b : U) ++freq[b];
        vector<uint8_t> T(n);
        vector<int32_t> A(n + 1, 0);
        if (n) {
            int32_t rr = libsais_unbwt(U.data(), T.data(), A.data(), (int32_t)n, freq, primary);
            if (rr != 0) { cerr << "libsais_unbwt failed\n"; exit(1); }
        }
        out = std::move(T);
    } else if (mode == 11 || mode == 12) {
        mcm_codec(payload, out, true, "");
    } else if (mode == 38 || mode == 39 || mode == 40) {
        bsc_decode_span(pdata, plen, work);
        vector<uint8_t>().swap(in);
        if (mode == 40) {
            vector<uint8_t> untok;
            if (!header_tokenize::decode(work, untok)) { cerr << "header detokenize failed\n"; exit(1); }
            vector<uint8_t>().swap(work);
            work.swap(untok);
        }
        vector<uint8_t> numw, wordw, dt, idt;
        if (!numeric_decode(work, numw)) { cerr << "numeric decode failed\n"; exit(1); }
        vector<uint8_t>().swap(work);
        if (mode == 38) wiki_word_echo::decode_v1(numw, wordw);
        else wiki_word_echo::decode_v2(numw, wordw);
        vector<uint8_t>().swap(numw);
        wiki_link_echo::decode_norm(wordw, dt);
        vector<uint8_t>().swap(wordw);
        wiki_title_echo::decode(dt, idt);
        vector<uint8_t>().swap(dt);
        out.reserve((size_t)orig);
        if (!pageid_delta::decode(idt, out)) { cerr << "page-id decode failed\n"; exit(1); }
        vector<uint8_t>().swap(idt);
    } else if (mode == 37) {
        bsc_decode_span(pdata, plen, work);
        vector<uint8_t>().swap(in);
        vector<uint8_t> numw, dt, idt;
        if (!numeric_decode(work, numw)) { cerr << "numeric decode failed\n"; exit(1); }
        vector<uint8_t>().swap(work);
        wiki_link_echo::decode_norm(numw, dt);
        vector<uint8_t>().swap(numw);
        wiki_title_echo::decode(dt, idt);
        vector<uint8_t>().swap(dt);
        out.reserve((size_t)orig);
        if (!pageid_delta::decode(idt, out)) { cerr << "page-id decode failed\n"; exit(1); }
        vector<uint8_t>().swap(idt);
    } else if (mode == 36) {
        bsc_decode_span(pdata, plen, work);
        vector<uint8_t>().swap(in);
        vector<uint8_t> dt, idt;
        wiki_link_echo::decode_norm(work, dt);
        vector<uint8_t>().swap(work);
        wiki_title_echo::decode(dt, idt);
        vector<uint8_t>().swap(dt);
        out.reserve((size_t)orig);
        if (!pageid_delta::decode(idt, out)) { cerr << "page-id decode failed\n"; exit(1); }
        vector<uint8_t>().swap(idt);
    } else if (mode >= 13 && mode <= 15) {
        bsc_decode_span(pdata, plen, work);
        vector<uint8_t>().swap(in);
        if (mode == 13) wiki_echo_decode(work, out);
        else if (mode == 14) wiki_title_echo::decode(work, out);
        else wiki_link_echo::decode(work, out);
 } else if (mode == 16 || mode == 17) {
   bsc_decode_span(pdata, plen, work);
   vector<uint8_t>().swap(in);
   vector<uint8_t> raw;
   wrt_decode(work, raw);
   if (mode == 17) wiki_echo_decode(raw, out);
   else out = std::move(raw);
 } else if (mode == 27) {
   bsc_decode_span(pdata, plen, work);
   vector<uint8_t>().swap(in);
   vector<uint8_t> pre, num;
   wrt_decode(work, pre);
   if (!numeric_decode(pre, num)) { cerr << "numeric decode failed\n"; exit(1); }
   wiki_echo_decode(num, out);
 } else if (mode == 29) {
   bsc_decode_span(pdata, plen, work);
   vector<uint8_t>().swap(in);
   vector<uint8_t> pre, num, wik, raw;
   wrt_decode(work, pre);
   if (!numeric_decode(pre, num)) { cerr << "numeric decode failed\n"; exit(1); }
   wiki_echo_decode(num, wik);
   if (!census_transform_mem(wik, raw, false)) { cerr << "census decode failed\n"; exit(1); }
   out = std::move(raw);
 } else if (mode == 30) {
   bsc_decode_span(pdata, plen, work);
   vector<uint8_t>().swap(in);
   vector<uint8_t> pre, num, wik, cen, ident;
   wrt_decode(work, pre);
   if (!numeric_decode(pre, num)) { cerr << "numeric decode failed\n"; exit(1); }
   wiki_echo_decode(num, wik);
   if (!census_transform_mem(wik, cen, false)) { cerr << "census decode failed\n"; exit(1); }
   if (!idfields::decode(cen, out)) { cerr << "identity decode failed\n"; exit(1); }
 } else if (mode == 31) {
   if (!mcm083_run(payload, out, true)) { cerr << "mcm083 decode failed\n"; exit(1); }
 } else if (mode == 33) {
   vector<uint8_t> we, id;
   if (!mcm083_run(payload, we, true)) { cerr << "mcm083 fl decode failed\n"; exit(1); }
   if (!wiki_echo_ref::decode(we, id)) { cerr << "wiki echo decode failed\n"; exit(1); }
   if (!idfields::decode(id, out)) { cerr << "identity decode failed\n"; exit(1); }
 } else if (mode == 35) {
   vector<uint8_t> we, id;
    if (!mcm084p::decode_parallel(payload, we)) { cerr << "mcm084 fl decode failed\n"; exit(1); }
   if (!wiki_echo_ref::decode(we, id)) { cerr << "wiki echo decode failed\n"; exit(1); }
   if (!idfields::decode(id, out)) { cerr << "identity decode failed\n"; exit(1); }
 } else {
        cerr << "unsupported mode\n";
        exit(1);
    }
    if (out.size() != orig) { cerr << "size mismatch\n"; exit(1); }
}

int main(int argc, char **argv) {
    if (argc != 4) {
        cerr << "usage: compressonium c|cbwt|clzp|cdedup|cword|cppm|ccm|clogmix|cmtf|cmcm|cmcmh|cwiki|cwiki-title|cwiki-link|d in out\n";
        return 2;
    }
    string mode = argv[1];
    vector<uint8_t> in = read_all(argv[2]), out;
    if (mode == "c") encode(in, out, 0, true);
    else if (mode == "cbwt") encode(in, out, 0, false);
    else if (mode == "clzp") encode(in, out, 4, false);
    else if (mode == "cdedup") encode(in, out, 5, false);
    else if (mode == "cword") encode(in, out, 6, false);
    else if (mode == "cppm") encode(in, out, 7, false);
    else if (mode == "ccm") encode(in, out, 8, false);
    else if (mode == "clogmix") encode(in, out, 9, false);
    else if (mode == "cmtf") encode(in, out, 10, false);
    else if (mode == "cmcm") encode(in, out, 11, false);
    else if (mode == "cmcmh") encode(in, out, 12, false);
    else if (mode == "cwiki") encode(in, out, 13, false);
    else if (mode == "cwiki-title") encode(in, out, 14, false);
    else if (mode == "cwiki-link") encode(in, out, 15, false);
    else if (mode == "cwrt") encode(in, out, 16, false);
 else if (mode == "cwrtwiki") encode(in, out, 17, false);
 else if (mode == "cwrtwikinumeric") encode(in, out, 27, false);
 else if (mode == "cwrtwikinumericcensus") encode(in, out, 29, false);
 else if (mode == "cwrtwikinumericcensusrev") encode(in, out, 30, false);
 else if (mode == "cmcm083") encode(in, out, 31, false);
 else if (mode == "cmcm083fl") encode(in, out, 33, false);
 else if (mode == "cmcm084fl") encode(in, out, 35, false);
 else if (mode == "d") decode(in, out);
    else return 2;
    write_all(argv[3], out);
    return 0;
}

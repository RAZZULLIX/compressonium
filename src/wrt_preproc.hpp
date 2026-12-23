#pragma once
#include <bits/stdc++.h>
#include <unistd.h>
#include "third_party/fx2wrt/preprocessor.h"
#include "libbsc_backend.hpp"

// Reversible WRT/dictionary preprocessing adapted from fx2-cmix-transformer
// (GPLv3, vendored under src/third_party/fx2wrt). The dictionary is stored as
// a decompressor-side asset (src/third_party/fx2wrt/english.dic.libbsc).
static inline string wrt_dict_path() {
    const char* env = getenv("COMPRESSONIUM_FX2_DICT");
    if (env && *env) return string(env);
    const char* cands[] = {
        "src/third_party/fx2wrt/english.dic.libbsc",
        "../src/third_party/fx2wrt/english.dic.libbsc",
        "/home/raz/compressonium/compressonium/src/third_party/fx2wrt/english.dic.libbsc",
        "src/third_party/fx2wrt/english.dic",
        "../src/third_party/fx2wrt/english.dic",
        "/home/raz/compressonium/compressonium/src/third_party/fx2wrt/english.dic"
    };
    for (const char* c : cands) {
        FILE* f = fopen(c, "rb");
        if (f) { fclose(f); return string(c); }
    }
    return cands[0];
}
static inline FILE* wrt_open_dict() {
    string p = wrt_dict_path();
    if (p.size() >= 7 && p.substr(p.size() - 7) == ".libbsc") {
        ifstream f(p, ios::binary);
        if (!f) { cerr << "cannot open compressed fx2 dictionary: " << p << "\n"; exit(1); }
        vector<uint8_t> comp((istreambuf_iterator<char>(f)), {});
        vector<uint8_t> raw;
        bsc_decode(comp, raw);
        FILE* tf = tmpfile();
        if (!tf) { cerr << "wrt dictionary tmpfile failed\n"; exit(1); }
        if (!raw.empty()) fwrite(raw.data(), 1, raw.size(), tf);
        rewind(tf);
        return tf;
    }
    FILE* f = fopen(p.c_str(), "rb");
    if (!f) { cerr << "cannot open fx2 dictionary: " << p << "\n"; exit(1); }
    return f;
}
static inline vector<uint8_t> wrt_read_stream(FILE* f) {
    if (fflush(f) != 0) { cerr << "wrt fflush failed\n"; exit(1); }
    if (fseek(f, 0, SEEK_END) != 0) { cerr << "wrt fseek failed\n"; exit(1); }
    long n = ftell(f);
    if (n < 0) { cerr << "wrt ftell failed\n"; exit(1); }
    rewind(f);
    vector<uint8_t> out((size_t)n);
    if (n && fread(out.data(), 1, (size_t)n, f) != (size_t)n) {
        cerr << "wrt fread failed\n"; exit(1);
    }
    return out;
}
static inline void wrt_encode(const vector<uint8_t>& in, vector<uint8_t>& out) {
    FILE* fin = tmpfile();
    FILE* fout = tmpfile();
    if (!fin || !fout) { cerr << "wrt tmpfile failed\n"; exit(1); }
    if (!in.empty()) fwrite(in.data(), 1, in.size(), fin);
    rewind(fin);
    // 5-byte storage header expected by preprocessor::Decode (skipped on restore)
    fputc(0x80, fout); fputc(0, fout); fputc(0, fout); fputc(0, fout); fputc(0, fout);
    FILE* dict = wrt_open_dict();
    preprocessor::Encode(fin, fout, (unsigned long long)in.size(), dict);
    fclose(dict);
    out = wrt_read_stream(fout);
    fclose(fin);
    fclose(fout);
}
static inline void wrt_decode(const vector<uint8_t>& in, vector<uint8_t>& out) {
    FILE* fin = tmpfile();
    FILE* fout = tmpfile();
    if (!fin || !fout) { cerr << "wrt tmpfile failed\n"; exit(1); }
    if (!in.empty()) fwrite(in.data(), 1, in.size(), fin);
    fflush(fin);
    if (in.size() < 5) { cerr << "wrt stream too short\n"; exit(1); }
    fseek(fin, 5, SEEK_SET);
    FILE* dict = wrt_open_dict();
    preprocessor::Decode(fin, fout, dict);
    fclose(dict);
    out = wrt_read_stream(fout);
    fclose(fin);
    fclose(fout);
}

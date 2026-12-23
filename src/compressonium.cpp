 #include <bits/stdc++.h>
 #include "libsais.h"
 #include "filters.hpp"
 using namespace std;

// Baseline BWT compressor: libsais BWT -> MTF -> zero-run RLE -> adaptive
// order-0 range coder. Isolates the BWT/MTF/RLE/entropy pipeline; exact
// round-trip is required.

static const uint32_t TOP = 1u << 24;
static const uint32_t MAX_TOTAL = 16384;

struct FenwickModel {
    uint16_t freq[256];
    int32_t bit[257];
    uint32_t total;
    FenwickModel() { reset(); }
    void reset() {
        memset(bit, 0, sizeof(bit));
        total = 0;
        for (int i = 0; i < 256; ++i) { freq[i] = 1; total += 1; }
        for (int i = 1; i <= 256; ++i) {
            bit[i] += freq[i - 1];
            int j = i + (i & -i);
            if (j <= 256) bit[j] += bit[i];
        }
    }
    inline void add(int idx, int delta) {
        for (int i = idx + 1; i <= 256; i += i & -i) bit[i] += delta;
    }
    inline uint32_t prefix(int count) const {
        uint32_t s = 0;
        for (int i = count; i > 0; i -= i & -i) s += (uint32_t)bit[i];
        return s;
    }
    inline int find(uint32_t target) const {
        int idx = 0;
        for (int step = 256; step; step >>= 1) {
            int next = idx + step;
            if (next <= 256 && (uint32_t)bit[next] <= target) {
                idx = next;
                target -= (uint32_t)bit[next];
            }
        }
        return idx;
    }
    inline void update(int sym) {
        ++freq[sym]; ++total; add(sym, 1);
        if (total >= MAX_TOTAL) rescale();
    }
    void rescale() {
        memset(bit, 0, sizeof(bit));
        total = 0;
        for (int i = 0; i < 256; ++i) {
            freq[i] = (uint16_t)((freq[i] + 1) >> 1);
            if (freq[i] < 1) freq[i] = 1;
            total += freq[i];
        }
        for (int i = 1; i <= 256; ++i) {
            bit[i] += freq[i - 1];
            int j = i + (i & -i);
            if (j <= 256) bit[j] += bit[i];
        }
    }
};

struct RangeEncoder {
    uint64_t low = 0;
    uint32_t range = 0xFFFFFFFFu;
    uint8_t cache = 0;
    uint64_t cache_size = 1;
    vector<uint8_t> out;
    inline void shift_low() {
        if ((uint32_t)low < 0xFF000000u || (low >> 32) != 0) {
            uint8_t temp = cache;
            uint64_t carry = low >> 32;
            do { out.push_back((uint8_t)(temp + carry)); temp = 0xFF; } while (--cache_size != 0);
            cache = (uint8_t)((uint32_t)low >> 24);
        }
        ++cache_size;
        low = (uint64_t)((uint32_t)low << 8);
    }
    inline void encode(uint32_t start, uint32_t size, uint32_t total) {
        range /= total;
        low += (uint64_t)start * range;
        range *= size;
        while (range < TOP) { range <<= 8; shift_low(); }
    }
    inline void flush() { for (int i = 0; i < 5; ++i) shift_low(); }
};

struct RangeDecoder {
    uint32_t range = 0xFFFFFFFFu;
    uint32_t code = 0;
    size_t pos;
    const vector<uint8_t> &in;
    RangeDecoder(const vector<uint8_t> &buf, size_t start) : pos(start), in(buf) {
        for (int i = 0; i < 5; ++i) code = (code << 8) | next_byte();
    }
    inline uint8_t next_byte() { return pos < in.size() ? in[pos++] : 0; }
    inline uint32_t get_freq(uint32_t total) {
        range /= total;
        uint32_t v = code / range;
        return v < total ? v : total - 1;
    }
    inline void decode(uint32_t start, uint32_t size) {
        code -= start * range;
        range *= size;
        while (range < TOP) { code = (code << 8) | next_byte(); range <<= 8; }
    }
};

static vector<uint8_t> read_all(const string &path) {
    ifstream f(path, ios::binary);
    if (!f) { cerr << "cannot open " << path << "\n"; exit(1); }
    return vector<uint8_t>((istreambuf_iterator<char>(f)), istreambuf_iterator<char>());
}
static void write_all(const string &path, const vector<uint8_t> &v) {
    ofstream f(path, ios::binary);
    if (!f) { cerr << "cannot write " << path << "\n"; exit(1); }
    f.write(reinterpret_cast<const char*>(v.data()), (streamsize)v.size());
}
static void put_u64(vector<uint8_t> &o, uint64_t v) {
    for (int i = 0; i < 8; ++i) o.push_back((uint8_t)(v >> (8 * i)));
}
static uint64_t get_u64(const vector<uint8_t> &b, size_t &p) {
    uint64_t v = 0;
    for (int i = 0; i < 8; ++i) { if (p >= b.size()) exit(1); v |= ((uint64_t)b[p++] << (8 * i)); }
    return v;
}
static void put_i32(vector<uint8_t> &o, int32_t v) {
    uint32_t u = (uint32_t)v;
    for (int i = 0; i < 4; ++i) o.push_back((uint8_t)(u >> (8 * i)));
}
static int32_t get_i32(const vector<uint8_t> &b, size_t &p) {
    uint32_t u = 0;
    for (int i = 0; i < 4; ++i) { if (p >= b.size()) exit(1); u |= (uint32_t)b[p++] << (8 * i); }
    return (int32_t)u;
}
static void put_varint_vec(vector<uint8_t> &o, uint32_t v) {
    while (v >= 128) { o.push_back((uint8_t)((v & 127) | 128)); v >>= 7; }
    o.push_back((uint8_t)v);
}

static void bwt_encode(const vector<uint8_t> &in, vector<uint8_t> &out) {
    const size_t n = in.size();
    out.insert(out.end(), {'C', 'M', 'P', '1'});
    put_u64(out, (uint64_t)n);
    if (n == 0) { put_i32(out, 0); return; }
    if (n > 0x7FFFFFFFULL) exit(1);
    vector<uint8_t> U(n);
    vector<int32_t> A(n + 1, 0);
    int32_t freq[256] = {0};
    int32_t primary = libsais_bwt(in.data(), U.data(), A.data(), (int32_t)n, 0, freq);
    if (primary < 0) { cerr << "libsais_bwt failed\n"; exit(1); }
    put_i32(out, primary);

    // MTF
    vector<uint8_t> mtf_out;
    mtf_out.reserve(n);
    uint8_t mtf[256];
    for (int i = 0; i < 256; ++i) mtf[i] = (uint8_t)i;
    for (uint8_t ch : U) {
        int pos = 0;
        while (mtf[pos] != ch) ++pos;
        mtf_out.push_back((uint8_t)pos);
        if (pos > 0) {
            memmove(mtf + 1, mtf, (size_t)pos);
            mtf[0] = ch;
        }
    }
    // zero-run RLE into symbols
    vector<uint8_t> syms;
    syms.reserve(mtf_out.size());
    for (size_t i = 0; i < mtf_out.size(); ) {
        if (mtf_out[i] == 0) {
            size_t j = i;
            while (j < mtf_out.size() && mtf_out[j] == 0) ++j;
            syms.push_back(0);
            put_varint_vec(syms, (uint32_t)(j - i));
            i = j;
        } else {
            syms.push_back(mtf_out[i]);
            ++i;
        }
    }
    FenwickModel model;
    RangeEncoder rc;
    for (uint8_t s : syms) {
        uint32_t start = model.prefix(s);
        uint32_t f = model.freq[s];
        rc.encode(start, f, model.total);
        model.update(s);
    }
    rc.flush();
    out.insert(out.end(), rc.out.begin(), rc.out.end());
}

static void bwt_decode(const vector<uint8_t> &in, vector<uint8_t> &out) {
    if (in.size() < 16 || memcmp(in.data(), "CMP1", 4) != 0) { cerr << "bad magic\n"; exit(1); }
    size_t p = 4;
    uint64_t n = get_u64(in, p);
    int32_t primary = get_i32(in, p);
    if (n == 0) return;
    if (n > (uint64_t)1 << 30) exit(1);
    FenwickModel model;
    RangeDecoder rc(in, 16);
    auto decode_sym = [&]() -> uint8_t {
        uint32_t target = rc.get_freq(model.total);
        int sym = model.find(target);
        if (sym < 0 || sym > 255) exit(1);
        uint32_t start = model.prefix(sym);
        uint32_t f = model.freq[sym];
        rc.decode(start, f);
        model.update(sym);
        return (uint8_t)sym;
    };
    uint8_t mtf[256];
    for (int i = 0; i < 256; ++i) mtf[i] = (uint8_t)i;
    vector<uint8_t> U;
    U.reserve((size_t)n);
    while (U.size() < n) {
        uint8_t s = decode_sym();
        if (s == 0) {
            uint32_t run = 0; int shift = 0;
            while (true) {
                if (shift > 28) exit(1);
                uint8_t c = decode_sym();
                run |= (uint32_t)(c & 127) << shift;
                if (!(c & 128)) break;
                shift += 7;
            }
            if (run == 0 || U.size() + run > n) exit(1);
            uint8_t b = mtf[0];
            U.insert(U.end(), run, b);
        } else {
            uint8_t ch = mtf[s];
            memmove(mtf + 1, mtf, s);
            mtf[0] = ch;
            U.push_back(ch);
        }
    }
    int32_t freq[256] = {0};
    for (uint8_t b : U) ++freq[b];
    vector<uint8_t> T((size_t)n);
    vector<int32_t> A((size_t)n + 1, 0);
    int32_t rr = libsais_unbwt(U.data(), T.data(), A.data(), (int32_t)n, freq, primary);
    if (rr != 0) { cerr << "libsais_unbwt failed\n"; exit(1); }
    out = std::move(T);
}

// Outer container v2: CMP2 | mode(1) | orig_size(8) | inner BWT container.
// mode 0 = raw BWT; mode 1 = 64-byte record filter -> BWT.
static void encode(const vector<uint8_t> &in, vector<uint8_t> &out) {
    out.insert(out.end(), {'C', 'M', 'P', '2'});
    uint8_t mode = 0;
    vector<uint8_t> work = in;
    if (record_filter_like(in)) {
        mode = 1;
        work.clear();
        record_filter_encode(in, work);
    }
    out.push_back(mode);
    put_u64(out, (uint64_t)in.size());
    vector<uint8_t> inner;
    bwt_encode(work, inner);
    out.insert(out.end(), inner.begin(), inner.end());
}

static void decode(const vector<uint8_t> &in, vector<uint8_t> &out) {
    if (in.size() < 13 || memcmp(in.data(), "CMP2", 4) != 0) { cerr << "bad container magic\n"; exit(1); }
    uint8_t mode = in[4];
    size_t p = 5;
    uint64_t orig = 0;
    for (int i = 0; i < 8; ++i) orig |= ((uint64_t)in[p++]) << (8 * i);
    vector<uint8_t> inner(in.begin() + (long)p, in.end());
    vector<uint8_t> work;
    bwt_decode(inner, work);
    if (mode == 0) {
        out = std::move(work);
    } else if (mode == 1) {
        record_filter_decode(work, out);
    } else {
        cerr << "unsupported mode\n";
        exit(1);
    }
    if (out.size() != orig) { cerr << "size mismatch\n"; exit(1); }
}

int main(int argc, char **argv) {
    if (argc != 4) { cerr << "usage: compressonium c|d in out\n"; return 2; }
    string mode = argv[1];
    vector<uint8_t> in = read_all(argv[2]), out;
    if (mode == "c") encode(in, out);
    else if (mode == "d") decode(in, out);
    else return 2;
    write_all(argv[3], out);
    return 0;
}

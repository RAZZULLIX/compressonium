#pragma once
#include <bits/stdc++.h>
namespace ppmd_codec {
using namespace std;

static const uint32_t TOP = 1u << 24;

struct RangeEncoder {
    uint64_t low = 0;
    uint32_t range = 0xFFFFFFFFu;
    uint8_t cache = 0;
    uint64_t cache_size = 1;
    vector<uint8_t> out;
    inline void shift_low() {
        if ((uint32_t)low < 0xFF000000u || (low >> 32) != 0) {
            uint8_t temp = cache; uint64_t carry = low >> 32;
            do { out.push_back((uint8_t)(temp + carry)); temp = 0xFF; } while (--cache_size != 0);
            cache = (uint8_t)((uint32_t)low >> 24);
        }
        ++cache_size;
        low = (uint64_t)((uint32_t)low << 8);
    }
    inline void encode(uint32_t start, uint32_t size, uint32_t total) {
        range /= total; low += (uint64_t)start * range; range *= size;
        while (range < TOP) { range <<= 8; shift_low(); }
    }
    void flush() { for (int i = 0; i < 5; ++i) shift_low(); }
};
struct RangeDecoder {
    uint32_t range = 0xFFFFFFFFu, code = 0;
    size_t pos; const vector<uint8_t> &in;
    RangeDecoder(const vector<uint8_t> &buf, size_t start) : pos(start), in(buf) {
        for (int i = 0; i < 5; ++i) code = (code << 8) | next_byte();
    }
    inline uint8_t next_byte() { return pos < in.size() ? in[pos++] : 0; }
    inline uint32_t get_freq(uint32_t total) {
        range /= total; uint32_t v = code / range; return v < total ? v : total - 1;
    }
    inline void decode(uint32_t start, uint32_t size) {
        code -= start * range; range *= size;
        while (range < TOP) { code = (code << 8) | next_byte(); range <<= 8; }
    }
};

// Order-2 + order-1 PPM model with escape and exclusion.
// Order-2 context: (prev2, prev1) -> 256 symbols, stored sparsely via small
// hash table on (prev2<<8|prev1). Order-1 fallback: prev1 -> 256 symbols.
// Escape weight grows with distinct symbols seen (PPMD-like).
// Exclusion: symbols seen in order-2 are excluded from order-1 distribution.

static const uint32_t SCALE = 16;
static const uint32_t ESC_BASE = 1;
static const uint32_t RESCALE_LIMIT = 16384;

struct Order1Model {
    uint16_t count[256][256];
    uint32_t total[256];
    uint32_t seen_total[256];
    uint32_t nseen[256];
    uint8_t seen[256][256];
    Order1Model() {
        memset(count, 0, sizeof(count));
        memset(seen, 0, sizeof(seen));
        for (int c = 0; c < 256; ++c) {
            total[c] = ESC_BASE;
            seen_total[c] = 0;
            nseen[c] = 0;
        }
    }
    inline uint32_t freq_of(int c, int s) const {
        return (uint32_t)count[c][s] * SCALE + 1;
    }
    inline uint32_t esc_freq(int c) const {
        return ESC_BASE + nseen[c];
    }
    inline void add(int c, int s) {
        if (!seen[c][s]) {
            seen[c][s] = 1;
            ++nseen[c];
            uint32_t f = freq_of(c, s);
            seen_total[c] += f;
            total[c] += f;
            total[c] += 1;
        } else {
            uint32_t old = freq_of(c, s);
            ++count[c][s];
            uint32_t nw = freq_of(c, s);
            seen_total[c] += nw - old;
            total[c] += nw - old;
        }
        if (total[c] >= RESCALE_LIMIT) rescale(c);
    }
    void rescale(int c) {
        uint32_t st = 0;
        for (int s = 0; s < 256; ++s) {
            if (seen[c][s]) {
                count[c][s] = (uint16_t)((count[c][s] + 1) >> 1);
                uint32_t f = freq_of(c, s);
                st += f;
            }
        }
        seen_total[c] = st;
        total[c] = st + esc_freq(c);
    }
};

// Order-2 model: sparse contexts keyed by (prev2, prev1).
// Each context has counts for symbols seen after that pair.
struct Order2Ctx {
    uint16_t count[256];
    uint32_t seen_total;
    uint32_t nseen;
    uint8_t seen[256];
    uint32_t total;
    Order2Ctx() {
        memset(count, 0, sizeof(count));
        memset(seen, 0, sizeof(seen));
        seen_total = 0; nseen = 0; total = ESC_BASE;
    }
    inline uint32_t freq_of(int s) const { return (uint32_t)count[s] * SCALE + 1; }
    inline uint32_t esc_freq() const { return ESC_BASE + nseen; }
    inline void add(int s) {
        if (!seen[s]) {
            seen[s] = 1; ++nseen;
            uint32_t f = freq_of(s);
            seen_total += f; total += f + 1;
        } else {
            uint32_t old = freq_of(s);
            ++count[s];
            uint32_t nw = freq_of(s);
            seen_total += nw - old; total += nw - old;
        }
        if (total >= RESCALE_LIMIT) rescale();
    }
    void rescale() {
        uint32_t st = 0;
        for (int s = 0; s < 256; ++s) {
            if (seen[s]) {
                count[s] = (uint16_t)((count[s] + 1) >> 1);
                st += freq_of(s);
            }
        }
        seen_total = st;
        total = st + esc_freq();
    }
};

// Hash table of order-2 contexts. Key = (prev2<<8)|prev1.
struct Order2Table {
    static const uint32_t BITS = 16;
    static const uint32_t SIZE = 1u << BITS;
    static const uint32_t MASK = SIZE - 1;
    vector<uint16_t> key;      // 0xFFFF = empty
    vector<Order2Ctx> ctx;
    Order2Table() : key(SIZE, 0xFFFF), ctx(SIZE) {}
    inline uint32_t hash(uint32_t k) const {
        k *= 2654435761u;
        return (k >> (32 - BITS)) & MASK;
    }
    inline Order2Ctx* find(uint32_t k) {
        uint32_t h = hash(k);
        for (uint32_t i = 0; i < 8; ++i) {
            uint32_t idx = (h + i) & MASK;
            if (key[idx] == 0xFFFF) return nullptr;
            if (key[idx] == k) return &ctx[idx];
        }
        return nullptr;
    }
    inline Order2Ctx* find_or_create(uint32_t k) {
        uint32_t h = hash(k);
        for (uint32_t i = 0; i < 8; ++i) {
            uint32_t idx = (h + i) & MASK;
            if (key[idx] == 0xFFFF) {
                key[idx] = (uint16_t)k;
                ctx[idx] = Order2Ctx();
                return &ctx[idx];
            }
            if (key[idx] == k) return &ctx[idx];
        }
        // table full in probe window: overwrite first slot
        uint32_t idx = h & MASK;
        key[idx] = (uint16_t)k;
        ctx[idx] = Order2Ctx();
        return &ctx[idx];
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
static void put_u64(vector<uint8_t> &o, uint64_t v) { for (int i = 0; i < 8; ++i) o.push_back((uint8_t)(v >> (8 * i))); }
static uint64_t get_u64(const vector<uint8_t> &b, size_t &p) {
    uint64_t v = 0; for (int i = 0; i < 8; ++i) { if (p >= b.size()) exit(1); v |= ((uint64_t)b[p++] << (8 * i)); } return v;
}

// Encode one symbol with the PPM order-2 -> order-1 cascade, with exclusion.
static void encode_symbol(RangeEncoder &rc, Order1Model &o1, Order2Table &o2,
                          int prev2, int prev1, int b) {
    uint32_t key = ((uint32_t)prev2 << 8) | (uint32_t)prev1;
    Order2Ctx *c2 = o2.find(key);
    bool in2 = c2 && c2->seen[b];

    // Try order-2 first if it has any seen symbols.
    if (c2 && c2->nseen > 0) {
        if (in2) {
            uint32_t start = 0;
            for (int s = 0; s < b; ++s) if (c2->seen[s]) start += c2->freq_of(s);
            uint32_t esc = c2->esc_freq();
            uint32_t total = c2->seen_total + esc;
            rc.encode(start, c2->freq_of(b), total);
            return;
        } else {
            // Escape from order-2.
            uint32_t esc = c2->esc_freq();
            uint32_t total = c2->seen_total + esc;
            rc.encode(c2->seen_total, esc, total);
            // Fall through to order-1 with exclusion of c2's seen symbols.
        }
    }

    // Order-1 with exclusion of symbols seen in order-2.
    uint32_t excl_total = 0;
    uint32_t excl_nseen = 0;
    if (c2) {
        for (int s = 0; s < 256; ++s) {
            if (c2->seen[s] && o1.seen[prev1][s]) {
                excl_total += o1.freq_of(prev1, s);
                ++excl_nseen;
            }
        }
    }
    uint32_t eff_seen_total = o1.seen_total[prev1] - excl_total;
    uint32_t eff_nseen = o1.nseen[prev1] - excl_nseen;
    uint32_t esc1 = ESC_BASE + eff_nseen;

    if (o1.seen[prev1][b] && !(c2 && c2->seen[b])) {
        // b is in order-1 (and not excluded).
        uint32_t start = 0;
        for (int s = 0; s < b; ++s) {
            if (o1.seen[prev1][s] && !(c2 && c2->seen[s])) start += o1.freq_of(prev1, s);
        }
        uint32_t total = eff_seen_total + esc1;
        rc.encode(start, o1.freq_of(prev1, b), total);
        return;
    }

    // Escape from order-1 (either b unseen in o1, or excluded by order-2).
    if (eff_seen_total > 0) {
        uint32_t total = eff_seen_total + esc1;
        rc.encode(eff_seen_total, esc1, total);
    } else {
        // No symbols available in order-1 after exclusion: encode escape
        // with esc1 as total (still need to signal escape).
        rc.encode(0, esc1, esc1);
    }

    // Order-0: uniform over symbols not seen in order-1 (and not in order-2).
    uint32_t nunseen = 0;
    for (int s = 0; s < 256; ++s) {
        if (!o1.seen[prev1][s] && !(c2 && c2->seen[s])) ++nunseen;
    }
    uint32_t idx = 0;
    for (int s = 0; s < b; ++s) {
        if (!o1.seen[prev1][s] && !(c2 && c2->seen[s])) ++idx;
    }
    rc.encode(idx, 1, nunseen);
}

static int decode_symbol(RangeDecoder &rc, Order1Model &o1, Order2Table &o2,
                         int prev2, int prev1) {
    uint32_t key = ((uint32_t)prev2 << 8) | (uint32_t)prev1;
    Order2Ctx *c2 = o2.find(key);

    if (c2 && c2->nseen > 0) {
        uint32_t esc = c2->esc_freq();
        uint32_t total = c2->seen_total + esc;
        uint32_t target = rc.get_freq(total);
        if (target < c2->seen_total) {
            uint32_t cum = 0;
            for (int s = 0; s < 256; ++s) {
                if (c2->seen[s]) {
                    uint32_t f = c2->freq_of(s);
                    if (target < cum + f) { rc.decode(cum, f); return s; }
                    cum += f;
                }
            }
            exit(1);
        } else {
            rc.decode(c2->seen_total, esc);
            // fall through to order-1
        }
    }

    // Order-1 with exclusion.
    uint32_t excl_total = 0, excl_nseen = 0;
    if (c2) {
        for (int s = 0; s < 256; ++s) {
            if (c2->seen[s] && o1.seen[prev1][s]) {
                excl_total += o1.freq_of(prev1, s);
                ++excl_nseen;
            }
        }
    }
    uint32_t eff_seen_total = o1.seen_total[prev1] - excl_total;
    uint32_t eff_nseen = o1.nseen[prev1] - excl_nseen;
    uint32_t esc1 = ESC_BASE + eff_nseen;

    if (eff_seen_total > 0) {
        uint32_t total = eff_seen_total + esc1;
        uint32_t target = rc.get_freq(total);
        if (target < eff_seen_total) {
            uint32_t cum = 0;
            for (int s = 0; s < 256; ++s) {
                if (o1.seen[prev1][s] && !(c2 && c2->seen[s])) {
                    uint32_t f = o1.freq_of(prev1, s);
                    if (target < cum + f) { rc.decode(cum, f); return s; }
                    cum += f;
                }
            }
            exit(1);
        } else {
            rc.decode(eff_seen_total, esc1);
        }
    } else {
        // Consume the escape we encoded with total=esc1.
        uint32_t target = rc.get_freq(esc1);
        (void)target;
        rc.decode(0, esc1);
    }

    // Order-0 uniform over unseen (in o1 and not in c2).
    uint32_t nunseen = 0;
    for (int s = 0; s < 256; ++s) {
        if (!o1.seen[prev1][s] && !(c2 && c2->seen[s])) ++nunseen;
    }
    uint32_t idx = rc.get_freq(nunseen);
    rc.decode(idx, 1);
    uint32_t cnt = 0;
    for (int s = 0; s < 256; ++s) {
        if (!o1.seen[prev1][s] && !(c2 && c2->seen[s])) {
            if (cnt == idx) return s;
            ++cnt;
        }
    }
    exit(1);
}

static void encode(const vector<uint8_t> &in, vector<uint8_t> &out) {
    out.insert(out.end(), {'P', 'P', 'M', '2'});
    put_u64(out, (uint64_t)in.size());
    Order1Model o1;
    Order2Table o2;
    RangeEncoder rc;
    int prev2 = 0, prev1 = 0;
    for (uint8_t b : in) {
        encode_symbol(rc, o1, o2, prev2, prev1, b);
        uint32_t key = ((uint32_t)prev2 << 8) | (uint32_t)prev1;
        Order2Ctx *c2 = o2.find_or_create(key);
        c2->add(b);
        o1.add(prev1, b);
        prev2 = prev1;
        prev1 = b;
    }
    rc.flush();
    out.insert(out.end(), rc.out.begin(), rc.out.end());
}

static void decode(const vector<uint8_t> &in, vector<uint8_t> &out) {
    if (in.size() < 12 || memcmp(in.data(), "PPM2", 4) != 0) { cerr << "bad magic\n"; exit(1); }
    size_t p = 4;
    uint64_t n = get_u64(in, p);
    if (n > (uint64_t)1 << 30) exit(1);
    out.reserve((size_t)n);
    Order1Model o1;
    Order2Table o2;
    RangeDecoder rc(in, 12);
    int prev2 = 0, prev1 = 0;
    for (uint64_t i = 0; i < n; ++i) {
        int sym = decode_symbol(rc, o1, o2, prev2, prev1);
        uint32_t key = ((uint32_t)prev2 << 8) | (uint32_t)prev1;
        Order2Ctx *c2 = o2.find_or_create(key);
        c2->add(sym);
        o1.add(prev1, sym);
        out.push_back((uint8_t)sym);
        prev2 = prev1;
        prev1 = sym;
    }
}

} // namespace ppmd_codec
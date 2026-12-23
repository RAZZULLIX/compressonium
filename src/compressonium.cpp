// Compressonium - hybrid BWT compressor.
// Container v2: CMP2 | mode(1) | orig_size(8) | inner BWT stream.
//   mode 0: raw bytes -> BWT codec
//   mode 1: 64-byte record filter -> BWT codec
#include "bwt_codec.hpp"
#include "filters.hpp"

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

// Compressonium split-stream utility.
// Encodes with an explicit encoder-side split count; the payload records the
// split count and stream lengths, so decode needs no split argument.
//
// Build:
//   g++ -O3 -std=c++17 -pthread -Isrc scripts/split_stream.cpp -o build/split_stream
// Usage:
//   build/split_stream e <splits> <input> <archive>
//   build/split_stream d <archive> <restored>
// (the decode form ignores/accepts no split count; it reads it from archive)

#include <bits/stdc++.h>
using namespace std;
#include "mcm084_par.hpp"

static vector<uint8_t> read_all(const char* path) {
    ifstream f(path, ios::binary);
    if (!f) { cerr << "open failed: " << path << "\n"; exit(1); }
    return vector<uint8_t>((istreambuf_iterator<char>(f)), {});
}

static void write_all(const char* path, const vector<uint8_t>& v) {
    ofstream f(path, ios::binary);
    if (!f) { cerr << "write failed: " << path << "\n"; exit(1); }
    f.write(reinterpret_cast<const char*>(v.data()), (streamsize)v.size());
    if (!f) { cerr << "write failed: " << path << "\n"; exit(1); }
}

int main(int argc, char** argv) {
    if (argc == 5 && string(argv[1]) == "e") {
        uint32_t splits = 0;
        if (!mcm084p::parse_splits(argv[2], splits)) {
            cerr << "bad split count (expected 1.." << mcm084p::kMaxSplits << ")\n";
            return 2;
        }
        vector<uint8_t> in = read_all(argv[3]), out;
        if (!mcm084p::encode_parallel(in, out, splits)) { cerr << "encode failed\n"; return 1; }
        write_all(argv[4], out);
        return 0;
    }
    if (argc == 4 && string(argv[1]) == "d") {
        vector<uint8_t> in = read_all(argv[2]), out;
        if (!mcm084p::decode_parallel(in, out)) { cerr << "decode failed\n"; return 1; }
        write_all(argv[3], out);
        return 0;
    }
    cerr << "usage: split_stream e <splits> <in> <archive> | d <archive> <out>\n";
    return 2;
}

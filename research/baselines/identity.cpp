#include <bits/stdc++.h>
using namespace std;

// Identity transform baseline for transform-feature KAISEN projects.
// The harness scores candidate output after a fixed libbsc backend; `d`
// must restore the exact original bytes after `c` from any input.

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

static void encode(const vector<uint8_t> &in, vector<uint8_t> &out) {
    out = in;
}
static void decode(const vector<uint8_t> &in, vector<uint8_t> &out) {
    out = in;
}

int main(int argc, char **argv) {
    if (argc != 4) { cerr << "usage: identity c|d in out\n"; return 2; }
    string mode = argv[1];
    vector<uint8_t> in = read_all(argv[2]), out;
    if (mode == "c") encode(in, out);
    else if (mode == "d") decode(in, out);
    else return 2;
    write_all(argv[3], out);
    return 0;
}

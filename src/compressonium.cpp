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

static void encode(const vector<uint8_t> &in, vector<uint8_t> &out, uint8_t req_mode, bool auto_mode) {
    uint8_t mode = req_mode;
    if (auto_mode) {
        bool rec = record_filter_like(in);
        mode = rec ? 3 : 2;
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
    } else {
        cerr << "unsupported encode mode\n";
        exit(1);
    }

    out.insert(out.end(), {'C', 'M', 'P', '3'});
    out.push_back(mode);
    put_u64(out, (uint64_t)in.size());
    out.insert(out.end(), payload.begin(), payload.end());
}

static void decode(const vector<uint8_t> &in, vector<uint8_t> &out) {
    if (in.size() < 13 || memcmp(in.data(), "CMP3", 4) != 0) {
        cerr << "bad magic\n";
        exit(1);
    }
    uint8_t mode = in[4];
    size_t p = 5;
    uint64_t orig = get_u64(in, p);
    vector<uint8_t> payload(in.begin() + (ptrdiff_t)p, in.end());
    vector<uint8_t> work;
    if (mode <= 1) {
        bwt_decode(payload, work);
        if (mode == 1) record_filter_decode(work, out);
        else out = std::move(work);
    } else if (mode <= 3) {
        bsc_decode(payload, work);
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
    } else {
        cerr << "unsupported mode\n";
        exit(1);
    }
    if (out.size() != orig) { cerr << "size mismatch\n"; exit(1); }
}

int main(int argc, char **argv) {
    if (argc != 4) {
        cerr << "usage: compressonium c|cbwt|clzp|cdedup|cword|cppm|ccm|clogmix|d in out\n";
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
    else if (mode == "d") decode(in, out);
    else return 2;
    write_all(argv[3], out);
    return 0;
}

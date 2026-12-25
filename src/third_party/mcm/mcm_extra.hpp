// Extra Compressonium helper modes: shared dictionary filter + primed CM body codec.
// These modes use the MCM 0.84 max text model (13 inputs, SSE, mem level 11)
// directly on filtered bodies, without Archive framing.
#pragma once
#include <cstdio>
#include <cstdint>
#include <cstdlib>
#include <cstring>
#include <fstream>
#include <string>
#include <vector>
#include "CM-inl.hpp"
#include "Dict.hpp"

class MCMFileReadStream : public Stream {
  FILE* f_;
public:
  explicit MCMFileReadStream(FILE* f) : f_(f) {}
  int get() override { int c = fgetc(f_); return c == EOF ? EOF : (int)(uint8_t)c; }
  size_t read(uint8_t* buf, size_t n) override { return fread(buf, 1, n, f_); }
  void put(int) override {}
};

class MCMFileWriteStream : public WriteStream {
  FILE* f_;
public:
  explicit MCMFileWriteStream(FILE* f) : f_(f) {}
  void put(int c) override { fputc((uint8_t)c, f_); }
  void write(const uint8_t* buf, size_t n) override { fwrite(buf, 1, n, f_); }
};

static inline bool mcm_read_file(const char* path, std::vector<uint8_t>& out) {
  std::ifstream f(path, std::ios::binary);
  if (!f) return false;
  out.assign((std::istreambuf_iterator<char>(f)), {});
  return true;
}

static inline bool mcm_write_file(const char* path, const uint8_t* data, size_t n) {
  std::ofstream f(path, std::ios::binary);
  if (!f) return false;
  f.write(reinterpret_cast<const char*>(data), (std::streamsize)n);
  return f.good();
}

static inline bool mcm_load_dict_text(const std::string& path, Dict::CodeWordSet& cw) {
  std::ifstream fin(path, std::ios::binary);
  if (!fin) return false;
  size_t count = 0;
  unsigned n1 = 0, n2 = 0, n3 = 0;
  fin >> count >> n1 >> n2 >> n3;
  if (!fin || count == 0 || count > 10000000 || n1 > 255 || n2 > 255 || n3 > 255) return false;
  std::string rest;
  std::getline(fin, rest);
  cw.num1_ = n1; cw.num2_ = n2; cw.num3_ = n3;
  cw.codewords_.clear();
  cw.codewords_.reserve(count);
  std::string line;
  while (std::getline(fin, line)) {
    if (!line.empty()) cw.codewords_.emplace_back(line);
  }
  return cw.codewords_.size() == count;
}

static inline int mcm_dictgen(const char* input, const char* dict_path, const char* header_path) {
  FILE* fi = fopen(input, "rb");
  if (!fi) return 1;
  MCMFileReadStream in(fi);
  Dict::Builder builder;
  uint8_t buf[65536];
  size_t n;
  while ((n = in.read(buf, sizeof(buf))) != 0) {
    for (size_t i = 0; i < n; ++i) builder.AddChar(buf[i]);
  }
  fclose(fi);
  Dict::CodeWordGeneratorFast gen;
  Dict::CodeWordSet cw;
  CodeWordMap codes;
  codes.Add(128, 256);
  gen.Generate(builder, &cw, 5, 40, 32, codes.Count());
  {
    std::ofstream fout(dict_path, std::ios::binary);
    if (!fout) return 1;
    fout << cw.codewords_.size() << " " << cw.num1_ << " " << cw.num2_ << " " << cw.num3_ << "\n";
    for (auto& wc : cw.codewords_) fout << wc.Word() << "\n";
  }
  Dict::Filter probe(nullptr, 0x3, 0x4, 0x6);
  FrequencyCounter<256> freq;
  probe.AddCodeWords(cw.GetCodeWords(), (uint8_t)cw.num1_, (uint8_t)cw.num2_, (uint8_t)cw.num3_, &freq, codes.Count());
  const auto& hdr = probe.GetDictionaryBuffer();
  if (!mcm_write_file(header_path, hdr.data(), hdr.size())) return 1;
  return 0;
}

static inline int mcm_dictfilter(const char* dict_path, const char* input, const char* body_path, const char* header_path) {
  Dict::CodeWordSet cw;
  if (!mcm_load_dict_text(dict_path, cw)) return 1;
  FILE* fi = fopen(input, "rb");
  if (!fi) return 1;
  MCMFileReadStream in(fi);
  Dict::Filter filter(&in, 0x3, 0x4, 0x6);
  CodeWordMap codes;
  codes.Add(128, 256);
  FrequencyCounter<256> freq;
  filter.AddCodeWords(cw.GetCodeWords(), (uint8_t)cw.num1_, (uint8_t)cw.num2_, (uint8_t)cw.num3_, &freq, codes.Count());
  filter.SetFrequencies(freq);
  const auto& hdr = filter.GetDictionaryBuffer();
  if (!mcm_write_file(header_path, hdr.data(), hdr.size())) { fclose(fi); return 1; }
  FILE* fo = fopen(body_path, "wb");
  if (!fo) { fclose(fi); return 1; }
  size_t skip = hdr.size();
  std::vector<uint8_t> buf(1 << 20);
  for (;;) {
    size_t n = filter.read(buf.data(), buf.size());
    if (n == 0) break;
    size_t off = 0;
    if (skip) {
      size_t d = skip < n ? skip : n;
      skip -= d;
      off = d;
    }
    if (n > off) fwrite(buf.data() + off, 1, n - off, fo);
  }
  fclose(fo);
  fclose(fi);
  return skip == 0 ? 0 : 1;
}

static inline int mcm_dictunfilter(const char* header_path, const char* body_path, const char* output) {
  std::vector<uint8_t> h, body;
  if (!mcm_read_file(header_path, h) || !mcm_read_file(body_path, body)) return 1;
  FILE* fo = fopen(output, "wb");
  if (!fo) return 1;
  MCMFileWriteStream out(fo);
  Dict::Filter filter(&out);
  filter.write(h.data(), h.size());
  filter.write(body.data(), body.size());
  filter.flush();
  fclose(fo);
  return 0;
}

static inline cm::CM<13, true>* mcm_make_body_cm(const std::vector<uint8_t>& prime) {
  FrequencyCounter<256> freq;
  cm::CM<13, true>* cm = new cm::CM<13, true>(freq, 11, true, Detector::kProfileText);
  cm->setOpt(0);
  static size_t opts[256] = {};
  cm->setOpts(opts);
  cm->setPrimeBytes(prime);
  return cm;
}

static inline int mcm_bodyenc(const char* prime_path, const char* input, const char* output) {
  std::vector<uint8_t> prime;
  if (std::strcmp(prime_path, "-") != 0 && !mcm_read_file(prime_path, prime)) return 1;
  FILE* fi = fopen(input, "rb");
  if (!fi) return 1;
  FILE* fo = fopen(output, "wb");
  if (!fo) { fclose(fi); return 1; }
  MCMFileReadStream in(fi);
  MCMFileWriteStream out(fo);
  cm::CM<13, true>* cm = mcm_make_body_cm(prime);
  cm->compress_body(&in, &out, UINT64_MAX);
  delete cm;
  fclose(fi);
  fclose(fo);
  return 0;
}

static inline int mcm_bodydec(const char* prime_path, const char* prev_path, uint64_t prefix_count,
                              const char* input, const char* output, uint64_t out_count) {
  std::vector<uint8_t> prime;
  if (std::strcmp(prime_path, "-") != 0 && !mcm_read_file(prime_path, prime)) return 1;
  FILE* fp = nullptr;
  if (std::strcmp(prev_path, "-") != 0) {
    fp = fopen(prev_path, "rb");
    if (!fp) return 1;
  }
  FILE* fi = fopen(input, "rb");
  if (!fi) { if (fp) fclose(fp); return 1; }
  FILE* fo = fopen(output, "wb");
  if (!fo) { if (fp) fclose(fp); fclose(fi); return 1; }
  MCMFileReadStream* pstream = fp ? new MCMFileReadStream(fp) : nullptr;
  MCMFileReadStream in(fi);
  MCMFileWriteStream out(fo);
  cm::CM<13, true>* cm = mcm_make_body_cm(prime);
  cm->decompress_body(pstream, prefix_count, &in, &out, out_count);
  delete cm;
  delete pstream;
  if (fp) fclose(fp);
  fclose(fi);
  fclose(fo);
  return 0;
}

// Returns 1000 if argv does not name an extra mode, else the exit code.
static inline int mcm_extra_main(int argc, char** argv) {
  if (argc < 2) return 1000;
  std::string mode(argv[1]);
  if (mode == "dictgen" && argc == 5) {
    return mcm_dictgen(argv[2], argv[3], argv[4]);
  }
  if (mode == "dictfilter" && argc == 6) {
    return mcm_dictfilter(argv[2], argv[3], argv[4], argv[5]);
  }
  if (mode == "dictunfilter" && argc == 5) {
    return mcm_dictunfilter(argv[2], argv[3], argv[4]);
  }
  if (mode == "bodyenc" && argc == 5) {
    return mcm_bodyenc(argv[2], argv[3], argv[4]);
  }
  if (mode == "bodydec" && argc == 8) {
    char* end = nullptr;
    unsigned long long pc = strtoull(argv[4], &end, 10);
    if (!end || *end) return 2;
    unsigned long long oc = strtoull(argv[7], &end, 10);
    if (!end || *end) return 2;
    return mcm_bodydec(argv[2], argv[3], pc, argv[5], argv[6], oc);
  }
  return 1000;
}

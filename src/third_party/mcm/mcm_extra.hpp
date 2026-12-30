// Copyright (c) 2026 LABORATORI RAZZULLIX SRL <https://laboratorirazzullix.it>
// SPDX-License-Identifier: GPL-3.0-or-later
//
// This file is part of Compressonium. It is free software: you can redistribute
// it and/or modify it under the terms of the GNU General Public License as
// published by the Free Software Foundation, either version 3 of the License,
// or (at your option) any later version. Distributed WITHOUT ANY WARRANTY;
// see LICENSE for the full terms.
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
#include <unistd.h>
#include <sys/wait.h>
#include <sys/file.h>
#include <fcntl.h>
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

// MCM body I/O is already buffered at 4 KiB; disable stdio double-buffering on
// fork-path files and flush before fork so children inherit no pending buffers.
static inline void mcm_unbuffered(FILE* f) {
  if (f) setvbuf(f, nullptr, _IONBF, 0);
}
static inline void mcm_prefork_flush() { fflush(nullptr); }

static inline bool mcm_env_flag(const char* name) {
  const char* e = getenv(name);
  return e && e[0] && e[0] != '0';
}

static inline bool mcm_env_bool_override(const char* name, bool& out) {
  const char* e = getenv(name);
  if (!e || !*e) return false;
  if (!strcmp(e, "0") || !strcmp(e, "false") || !strcmp(e, "off")) out = false;
  else if (!strcmp(e, "1") || !strcmp(e, "true") || !strcmp(e, "on")) out = true;
  else return false;
  return true;
}

static inline bool mcm_env_u32(const char* name, uint32_t& out) {
  const char* e = getenv(name);
  if (!e || !*e) return false;
  char* end = nullptr;
  unsigned long v = strtoul(e, &end, 0);
  if (!end || end == e || *end != '\0' || v > 0xFFFFFFFFul) return false;
  out = static_cast<uint32_t>(v);
  return true;
}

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
  const bool p3 = mcm_env_flag("MCM_BODY_P3") || mcm_env_flag("MCM_BODY_SPLIT_LITE");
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
  if (p3) probe.setPageBypass(true);
  FrequencyCounter<256> freq;
  probe.AddCodeWords(cw.GetCodeWords(), (uint8_t)cw.num1_, (uint8_t)cw.num2_, (uint8_t)cw.num3_, &freq, codes.Count());
  const auto& hdr = probe.GetDictionaryBuffer();
  if (!mcm_write_file(header_path, hdr.data(), hdr.size())) return 1;
  return 0;
}

static inline int mcm_dictfilter(const char* dict_path, const char* input, const char* body_path, const char* header_path) {
  const bool p3 = mcm_env_flag("MCM_BODY_P3") || mcm_env_flag("MCM_BODY_SPLIT_LITE");
  Dict::CodeWordSet cw;
  if (!mcm_load_dict_text(dict_path, cw)) return 1;
  FILE* fi = fopen(input, "rb");
  if (!fi) return 1;
  MCMFileReadStream in(fi);
  Dict::Filter filter(&in, 0x3, 0x4, 0x6);
  if (p3) filter.setPageBypass(true);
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

static inline cm::CM<13, true>* mcm_make_body_cm(const std::vector<uint8_t>& prime,
                                                bool tuned = false,
                                                bool qz = false) {
  FrequencyCounter<256> freq;
  uint32_t mem_level = 12;
  if (const char* ml = getenv("MCM_BODY_MEM_LEVEL")) {
    int v = atoi(ml);
    if (v >= 11 && v <= 16) mem_level = (uint32_t)v;
  }
  cm::CM<13, true>* cm = new cm::CM<13, true>(freq, mem_level, true, Detector::kProfileText);
  cm->setOpt(0);
  static size_t opts[256] = {};
  cm->setOpts(opts);
  cm->setPrimeBytes(prime);
  const bool lite = mcm_env_flag("MCM_BODY_SPLIT_LITE");
  if (lite) { tuned = false; qz = true; }
  mcm_env_bool_override("MCM_BODY_TUNED", tuned);
  cm->setBodyTuned(tuned);
  const bool p3 = mcm_env_flag("MCM_BODY_P3");
  if (const char* e = getenv("MCM_BODY_QZ")) {
    if (e[0] && e[0] != '0') qz = true;
  }
  if (p3) qz = true;
  if (qz) {
    cm->qz_text_ext_ = true;
    cm->sse3_blend_ = 8;
    if (p3) {
      cm->qz_v2_ = true;
      cm->setPageReset(true);
    }
  }
  if (lite) {
    cm->qz_v2_ = false;
    cm->setPageReset(true);
  }
  mcm_env_bool_override("MCM_BODY_QZ_V2", cm->qz_v2_);
  mcm_env_bool_override("MCM_BODY_PAGE_RESET", cm->page_reset_enabled_);
  cm->order1_off_ = mcm_env_flag("MCM_BODY_ORDER1_OFF");
  if (mcm_env_flag("MCM_BODY_ROLE")) {
    cm->setRoleGating(true);
    cm->setRoleDictStream(mcm_env_flag("MCM_BODY_ROLE_DICT"));
    cm->setRoleWrt(mcm_env_flag("MCM_BODY_ROLE_WRT"));
  }
  if (mcm_env_flag("MCM_BODY_MARKUP")) cm->setMarkupMixer(true);
  uint32_t ui = 0;
  if (mcm_env_u32("MCM_BODY_SSE3_BLEND", ui)) {
    if (ui > 32) ui = 32;
    cm->sse3_blend_ = ui;
  }
  if (mcm_env_u32("MCM_P3_RESET_MASK", ui)) cm->setPageResetMask(ui);
  if (p3) {
    if (const char* pf = getenv("MCM_PAGE_PATTERN_FILE")) {
      if (*pf) {
        std::ifstream f(pf, std::ios::binary);
        std::vector<uint8_t> pat((std::istreambuf_iterator<char>(f)), {});
        if (!f.good() && !f.eof()) {
          std::cerr << "invalid page pattern file: " << pf << std::endl;
          delete cm;
          return nullptr;
        }
        if (pat.empty() || pat.size() > 8 || !cm->setPagePattern(pat.data(), pat.size())) {
          std::cerr << "invalid page pattern length: " << pat.size() << std::endl;
          delete cm;
          return nullptr;
        }
      }
    }
  }
  return cm;
}

static inline int mcm_bodyenc(const char* prime_path, const char* input, const char* output,
                              bool tuned = false, bool qz = false) {
    if (tuned || qz) {
      // Dictionary/other qz/tuned archives are canonical profile-4 payloads;
      // never let an inherited profile-5 word-label environment alter them.
      ::unsetenv("MCM_WORD_LABEL");
      ::unsetenv("MCM_WORDLABEL");
      ::unsetenv("MCM_WORDLABEL_V2");
      ::unsetenv("MCM_WORDLABEL_V3");
      ::unsetenv("MCM_DMC");
    }
  std::vector<uint8_t> prime;
  if (std::strcmp(prime_path, "-") != 0 && !mcm_read_file(prime_path, prime)) return 1;
  FILE* fi = fopen(input, "rb");
  if (!fi) return 1;
  FILE* fo = fopen(output, "wb");
  if (!fo) { fclose(fi); return 1; }
  MCMFileReadStream in(fi);
  MCMFileWriteStream out(fo);
  cm::CM<13, true>* cm = mcm_make_body_cm(prime, tuned, qz);
  if (!cm) { fclose(fi); fclose(fo); return 1; }
  cm->compress_body(&in, &out, UINT64_MAX);
  delete cm;
  fclose(fi);
  fclose(fo);
  return 0;
}

static inline int mcm_bodydec(const char* prime_path, const char* prev_path, uint64_t prefix_count,
                              const char* input, const char* output, uint64_t out_count,
                              bool tuned = false, bool qz = false) {
    if (tuned || qz) {
      // Dictionary/other qz/tuned archives are canonical profile-4 payloads;
      // never let an inherited profile-5 word-label environment alter them.
      ::unsetenv("MCM_WORD_LABEL");
      ::unsetenv("MCM_WORDLABEL");
      ::unsetenv("MCM_WORDLABEL_V2");
      ::unsetenv("MCM_WORDLABEL_V3");
      ::unsetenv("MCM_DMC");
    }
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
  cm::CM<13, true>* cm = mcm_make_body_cm(prime, tuned, qz);
  if (!cm) { delete pstream; if (fp) fclose(fp); fclose(fi); fclose(fo); return 1; }
  cm->decompress_body(pstream, prefix_count, &in, &out, out_count);
  delete cm;
  delete pstream;
  if (fp) fclose(fp);
  fclose(fi);
  fclose(fo);
  return 0;
}

static inline int mcm_bodydec_chain_tuned(
    const char* prime_path, const char* p1_path, uint64_t p1_count,
    const char* p2_path, uint64_t p2_count, const char* input,
    const char* output, uint64_t out_count) {
  std::vector<uint8_t> prime;
  if (std::strcmp(prime_path, "-") != 0 && !mcm_read_file(prime_path, prime)) return 1;
  FILE* fp1 = nullptr; FILE* fp2 = nullptr;
  if (std::strcmp(p1_path, "-") != 0 && !(fp1 = fopen(p1_path, "rb"))) return 1;
  if (std::strcmp(p2_path, "-") != 0 && !(fp2 = fopen(p2_path, "rb"))) {
    if (fp1) fclose(fp1); return 1;
  }
  FILE* fi = fopen(input, "rb");
  if (!fi) { if (fp1) fclose(fp1); if (fp2) fclose(fp2); return 1; }
  FILE* fo = fopen(output, "wb");
  if (!fo) { if (fp1) fclose(fp1); if (fp2) fclose(fp2); fclose(fi); return 1; }
  MCMFileReadStream* s1 = fp1 ? new MCMFileReadStream(fp1) : nullptr;
  MCMFileReadStream* s2 = fp2 ? new MCMFileReadStream(fp2) : nullptr;
  MCMFileReadStream in(fi);
  MCMFileWriteStream out(fo);
  cm::CM<13, true>* cm = mcm_make_body_cm(prime, true);
  cm->decompress_body_chain(s1, p1_count, s2, p2_count, &in, &out, out_count);
  delete cm; delete s1; delete s2;
  if (fp1) fclose(fp1); if (fp2) fclose(fp2); fclose(fi); fclose(fo);
  return 0;
}

// Hard resource gate for fork-after-prime jobs. Each forked child carries a
// copy-on-write snapshot of the ~6.4 GB model state. Keep at most 8 children,
// require headroom for every process plus margin, and serialize fork jobs.
struct ForkGuard {
  int fd = -1;
  bool ok = false;
  explicit ForkGuard(int total_processes) {
    long long avail_kb = -1;
    {
      std::ifstream mi("/proc/meminfo");
      std::string key;
      long long val = 0;
      std::string unit;
      while (mi >> key >> val >> unit) {
        if (key == "MemAvailable:") { avail_kb = val; break; }
      }
    }
    const long long need_kb = (long long)total_processes * 7000000LL;
    if (avail_kb < 0 || avail_kb < need_kb) {
      std::cerr << "mcm fork refused: MemAvailable=" << avail_kb
                << " kB < required " << need_kb << " kB for "
                << total_processes << " processes" << std::endl;
      return;
    }
    fd = open("/tmp/.mcm_fork_resource.lock", O_CREAT | O_RDWR, 0600);
    if (fd < 0) {
      std::cerr << "mcm fork refused: cannot open resource lock" << std::endl;
      return;
    }
    if (flock(fd, LOCK_EX | LOCK_NB) != 0) {
      std::cerr << "mcm fork refused: another fork job holds the lock" << std::endl;
      close(fd);
      fd = -1;
      return;
    }
    ok = true;
  }
  ~ForkGuard() {
    if (fd >= 0) {
      flock(fd, LOCK_UN);
      close(fd);
    }
  }
};

static inline int mcm_bodydec_fork_tuned(int argc, char** argv) {
  if (argc < 13) return 2;
  int m = atoi(argv[9]);
  if (m < 0 || m > 8 || argc != 10 + 3 * m) {
    std::cerr << "mcm fork refused: invalid child count m=" << m
              << " (max 8)" << std::endl;
    return 3;
  }
  auto parse_u64 = [&](const char* s, uint64_t& v) -> bool {
    char* end = nullptr;
    unsigned long long x = strtoull(s, &end, 10);
    if (!end || *end) return false;
    v = x;
    return true;
  };
  uint64_t p1_count = 0, p2_count = 0, c2out_count = 0;
  if (!parse_u64(argv[4], p1_count) || !parse_u64(argv[6], p2_count) ||
      !parse_u64(argv[8], c2out_count)) return 2;
  std::vector<uint64_t> piece_counts(m);
  for (int j = 0; j < m; ++j) {
    if (!parse_u64(argv[12 + 3 * j], piece_counts[j])) return 2;
  }
  ForkGuard guard(m + 2);
  if (!guard.ok) return 4;
  std::vector<uint8_t> prime;
  if (std::strcmp(argv[2], "-") != 0 && !mcm_read_file(argv[2], prime)) return 1;
  FILE* fp1 = fopen(argv[3], "rb");
  FILE* fp2 = fopen(argv[5], "rb");
  FILE* fo2 = fopen(argv[7], "wb");
  mcm_unbuffered(fp1);
  mcm_unbuffered(fp2);
  mcm_unbuffered(fo2);
  if (!fp1 || !fp2 || !fo2) {
    if (fp1) fclose(fp1);
    if (fp2) fclose(fp2);
    if (fo2) fclose(fo2);
    return 1;
  }
  MCMFileReadStream* s1 = new MCMFileReadStream(fp1);
  MCMFileReadStream* s2 = new MCMFileReadStream(fp2);
  MCMFileWriteStream* o2s = new MCMFileWriteStream(fo2);
  cm::CM<13, true>* cm = mcm_make_body_cm(prime, true);
  cm->decompress_body_chain_prime(s1, p1_count, s2, p2_count,
                                  c2out_count ? o2s : nullptr);
  delete s1; delete s2; delete o2s;
  fclose(fp1); fclose(fp2); fclose(fo2);
  mcm_prefork_flush();
  std::vector<pid_t> pids;
  pids.reserve(m > 0 ? m - 1 : 0);
  for (int j = 1; j < m; ++j) {
    const char* arc = argv[10 + 3 * j];
    const char* outpath = argv[11 + 3 * j];
    pid_t pid = fork();
    if (pid < 0) return 1;
    if (pid == 0) {
      FILE* fi = fopen(arc, "rb");
      FILE* fo = fopen(outpath, "wb");
      if (!fi || !fo) _exit(1);
      mcm_unbuffered(fi);
      mcm_unbuffered(fo);
      MCMFileReadStream in(fi);
      MCMFileWriteStream out(fo);
      cm->decompress_body_continuation(&in, &out, piece_counts[j]);
      fclose(fi);
      fclose(fo);
      _exit(0);
    }
    pids.push_back(pid);
  }
  bool ok = true;
  if (m > 0) {
    FILE* fi = fopen(argv[10], "rb");
    FILE* fo = fopen(argv[11], "wb");
    if (!fi || !fo) {
      if (fi) fclose(fi);
      if (fo) fclose(fo);
      ok = false;
    } else {
      mcm_unbuffered(fi);
      mcm_unbuffered(fo);
      MCMFileReadStream in(fi);
      MCMFileWriteStream out(fo);
      cm->decompress_body_continuation(&in, &out, piece_counts[0]);
      fclose(fi);
      fclose(fo);
    }
  }
  int status = 0;
  for (pid_t pid : pids) {
    if (waitpid(pid, &status, 0) < 0 || !WIFEXITED(status) || WEXITSTATUS(status) != 0) ok = false;
  }
  delete cm;
  return ok ? 0 : 1;
}

static inline int mcm_bodydec_fork1_tuned(int argc, char** argv) {
  if (argc < 11) return 2;
  int m = atoi(argv[7]);
  if (m < 0 || m > 8 || argc != 8 + 3 * m) {
    std::cerr << "mcm fork refused: invalid child count m=" << m
              << " (max 8)" << std::endl;
    return 3;
  }
  auto parse_u64 = [&](const char* s, uint64_t& v) -> bool {
    char* end = nullptr;
    unsigned long long x = strtoull(s, &end, 10);
    if (!end || *end) return false;
    v = x;
    return true;
  };
  uint64_t t_count = 0, t_out_count = 0;
  if (!parse_u64(argv[4], t_count) || !parse_u64(argv[6], t_out_count)) return 2;
  std::vector<uint64_t> piece_counts(m);
  for (int j = 0; j < m; ++j) {
    if (!parse_u64(argv[10 + 3 * j], piece_counts[j])) return 2;
  }
  ForkGuard guard(m + 2);
  if (!guard.ok) return 4;
  std::vector<uint8_t> prime;
  if (std::strcmp(argv[2], "-") != 0 && !mcm_read_file(argv[2], prime)) return 1;
  FILE* ft = fopen(argv[3], "rb");
  FILE* fot = fopen(argv[5], "wb");
  if (!ft || !fot) {
    if (ft) fclose(ft);
    if (fot) fclose(fot);
    return 1;
  }
  MCMFileReadStream* ts = new MCMFileReadStream(ft);
  MCMFileWriteStream* tos = new MCMFileWriteStream(fot);
  cm::CM<13, true>* cm = mcm_make_body_cm(prime, true);
  cm->decompress_body_prime_one(ts, t_count, t_out_count ? tos : nullptr);
  delete ts; delete tos;
  fclose(ft); fclose(fot);
  std::vector<pid_t> pids;
  pids.reserve(m);
  for (int j = 0; j < m; ++j) {
    const char* arc = argv[8 + 3 * j];
    const char* outpath = argv[9 + 3 * j];
    pid_t pid = fork();
    if (pid < 0) return 1;
    if (pid == 0) {
      FILE* fi = fopen(arc, "rb");
      FILE* fo = fopen(outpath, "wb");
      if (!fi || !fo) _exit(1);
      MCMFileReadStream in(fi);
      MCMFileWriteStream out(fo);
      cm->decompress_body_continuation(&in, &out, piece_counts[j]);
      fclose(fi);
      fclose(fo);
      _exit(0);
    }
    pids.push_back(pid);
  }
  int status = 0;
  bool ok = true;
  for (pid_t pid : pids) {
    if (waitpid(pid, &status, 0) < 0 || !WIFEXITED(status) || WEXITSTATUS(status) != 0) ok = false;
  }
  delete cm;
  return ok ? 0 : 1;
}

static inline int mcm_bodydec_stage_tuned(int argc, char** argv) {
  if (argc < 17) return 2;
  int m = atoi(argv[13]);
  if (m < 0 || m > 8 || argc != 14 + 3 * m) {
    std::cerr << "mcm fork refused: invalid child count m=" << m
              << " (max 8)" << std::endl;
    return 3;
  }
  auto parse_u64 = [&](const char* s, uint64_t& v) -> bool {
    char* end = nullptr;
    unsigned long long x = strtoull(s, &end, 10);
    if (!end || *end) return false;
    v = x;
    return true;
  };
  uint64_t t_count = 0, t_out_count = 0, a0_count = 0, c1_count = 0;
  if (!parse_u64(argv[4], t_count) || !parse_u64(argv[6], t_out_count) ||
      !parse_u64(argv[9], a0_count) || !parse_u64(argv[12], c1_count)) return 2;
  std::vector<uint64_t> c2_counts(m);
  for (int j = 0; j < m; ++j) {
    if (!parse_u64(argv[16 + 3 * j], c2_counts[j])) return 2;
  }
  ForkGuard guard(m + 3);
  if (!guard.ok) return 4;
  std::vector<uint8_t> prime;
  if (std::strcmp(argv[2], "-") != 0 && !mcm_read_file(argv[2], prime)) return 1;
  FILE* ft = fopen(argv[3], "rb");
  FILE* fot = fopen(argv[5], "wb");
  if (!ft || !fot) { if (ft) fclose(ft); if (fot) fclose(fot); return 1; }
  MCMFileReadStream* ts = new MCMFileReadStream(ft);
  MCMFileWriteStream* tos = new MCMFileWriteStream(fot);
  cm::CM<13, true>* cm = mcm_make_body_cm(prime, true);
  cm->decompress_body_prime_one(ts, t_count, t_out_count ? tos : nullptr);
  delete ts; delete tos;
  fclose(ft); fclose(fot);
  // A0 child runs concurrently with the parent's C1 decode.
  std::vector<pid_t> pids;
  pid_t pa0 = fork();
  if (pa0 < 0) return 1;
  if (pa0 == 0) {
    FILE* fi = fopen(argv[7], "rb");
    FILE* fo = fopen(argv[8], "wb");
    if (!fi || !fo) _exit(1);
    MCMFileReadStream in(fi);
    MCMFileWriteStream out(fo);
    cm->decompress_body_continuation(&in, &out, a0_count);
    fclose(fi); fclose(fo);
    _exit(0);
  }
  pids.push_back(pa0);
  // Parent continues from the post-T state to decode C1.
  {
    FILE* fi = fopen(argv[10], "rb");
    FILE* fo = fopen(argv[11], "wb");
    if (!fi || !fo) { if (fi) fclose(fi); if (fo) fclose(fo); return 1; }
    MCMFileReadStream in(fi);
    MCMFileWriteStream out(fo);
    cm->decompress_body_continuation(&in, &out, c1_count);
    fclose(fi); fclose(fo);
  }
  // Fork C2 children from the post-T+C1 state.
  for (int j = 0; j < m; ++j) {
    const char* arc = argv[14 + 3 * j];
    const char* outpath = argv[15 + 3 * j];
    pid_t pid = fork();
    if (pid < 0) return 1;
    if (pid == 0) {
      FILE* fi = fopen(arc, "rb");
      FILE* fo = fopen(outpath, "wb");
      if (!fi || !fo) _exit(1);
      MCMFileReadStream in(fi);
      MCMFileWriteStream out(fo);
      cm->decompress_body_continuation(&in, &out, c2_counts[j]);
      fclose(fi); fclose(fo);
      _exit(0);
    }
    pids.push_back(pid);
  }
  int status = 0;
  bool ok = true;
  for (pid_t pid : pids) {
    if (waitpid(pid, &status, 0) < 0 || !WIFEXITED(status) || WEXITSTATUS(status) != 0) ok = false;
  }
  delete cm;
  return ok ? 0 : 1;
}

static inline int mcm_bodyenc_fork_tuned(int argc, char** argv) {
  if (argc < 6) return 2;
  int m = atoi(argv[3]);
  if (m < 0 || m > 8 || argc != 4 + 2 * m) {
    std::cerr << "mcm fork refused: invalid child count m=" << m
              << " (max 8)" << std::endl;
    return 3;
  }
  ForkGuard guard(m + 3);
  if (!guard.ok) return 4;
  std::vector<uint8_t> prime;
  if (std::strcmp(argv[2], "-") != 0 && !mcm_read_file(argv[2], prime)) return 1;
  cm::CM<13, true>* cm = mcm_make_body_cm(prime, true);
  cm->compress_body_prime_only();
  std::vector<pid_t> pids;
  pids.reserve(m);
  for (int j = 0; j < m; ++j) {
    const char* inpath = argv[4 + 2 * j];
    const char* outpath = argv[5 + 2 * j];
    pid_t pid = fork();
    if (pid < 0) return 1;
    if (pid == 0) {
      FILE* fi = fopen(inpath, "rb");
      FILE* fo = fopen(outpath, "wb");
      if (!fi || !fo) _exit(1);
      MCMFileReadStream in(fi);
      MCMFileWriteStream out(fo);
      cm->compress_body_continuation(&in, &out, UINT64_MAX);
      fclose(fi);
      fclose(fo);
      _exit(0);
    }
    pids.push_back(pid);
  }
  int status = 0;
  bool ok = true;
  for (pid_t pid : pids) {
    if (waitpid(pid, &status, 0) < 0 || !WIFEXITED(status) || WEXITSTATUS(status) != 0) ok = false;
  }
  delete cm;
  return ok ? 0 : 1;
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
  if ((mode == "bodyenc" || mode == "bodyenc_tuned" || mode == "bodyenc_qz") && argc == 5) {
    return mcm_bodyenc(argv[2], argv[3], argv[4], mode == "bodyenc_tuned",
                       mode == "bodyenc_qz");
  }
  if (mode == "bodyenc_tuned_fork" && argc >= 6) {
    return mcm_bodyenc_fork_tuned(argc, argv);
  }
  if (mode == "bodydec_tuned_fork_stage" && argc >= 17) {
    return mcm_bodydec_stage_tuned(argc, argv);
  }
  if (mode == "bodydec_tuned_fork1" && argc >= 11) {
    return mcm_bodydec_fork1_tuned(argc, argv);
  }
  if (mode == "bodydec_tuned_fork" && argc >= 13) {
    return mcm_bodydec_fork_tuned(argc, argv);
  }
  if (mode == "bodydec_tuned_chain" && argc == 10) {
    char* end = nullptr;
    unsigned long long c1 = strtoull(argv[4], &end, 10);
    if (!end || *end) return 2;
    unsigned long long c2 = strtoull(argv[6], &end, 10);
    if (!end || *end) return 2;
    unsigned long long oc = strtoull(argv[9], &end, 10);
    if (!end || *end) return 2;
    return mcm_bodydec_chain_tuned(argv[2], argv[3], c1, argv[5], c2,
                                   argv[7], argv[8], oc);
  }
  if ((mode == "bodydec" || mode == "bodydec_tuned" || mode == "bodydec_qz") && argc == 8) {
    char* end = nullptr;
    unsigned long long pc = strtoull(argv[4], &end, 10);
    if (!end || *end) return 2;
    unsigned long long oc = strtoull(argv[7], &end, 10);
    if (!end || *end) return 2;
    return mcm_bodydec(argv[2], argv[3], pc, argv[5], argv[6], oc,
                       mode == "bodydec_tuned", mode == "bodydec_qz");
  }
  return 1000;
}

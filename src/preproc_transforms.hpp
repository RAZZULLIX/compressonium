// Copyright (c) 2026 LABORATORI RAZZULLIX SRL <https://laboratorirazzullix.it>
// SPDX-License-Identifier: GPL-3.0-or-later
//
// This file is part of Compressonium. It is free software: you can redistribute
// it and/or modify it under the terms of the GNU General Public License as
// published by the Free Software Foundation, either version 3 of the License,
// or (at your option) any later version. Distributed WITHOUT ANY WARRANTY;
// see LICENSE for the full terms.
//
// Reversible preprocessing transforms for NEIF v4.
//  - titledup_encode/decode: page-title backreference transform (min title len 6)
//  - rle_side_encode/decode: side-block run-length transform for tab/0x80/0x81
// Byte-exact match with the Python reference functions in make_transforms.py.
#pragma once
#include <cstdint>
#include <cstring>
#include <vector>
#include <algorithm>

namespace preproc_tf {

static constexpr uint8_t kEsc = 0x00;
static constexpr uint8_t kMarkTitle = 0x07;
static constexpr uint8_t kMarkBase = 0x08;  // reserved by titledup v1 too
static constexpr uint8_t kPageEnd[] = {' ', ' ', '<', '/', 'p', 'a', 'g', 'e', '>', '\n'};
static constexpr size_t kPageEndLen = 10;
static constexpr size_t kTitledupMinLen = 6;

struct LineRange {
  const uint8_t* p;
  const uint8_t* end;
  bool next(const uint8_t*& start, size_t& len) {
    if (p >= end) return false;
    start = p;
    const uint8_t* nl = static_cast<const uint8_t*>(std::memchr(p, '\n', static_cast<size_t>(end - p)));
    if (nl) {
      p = nl + 1;
      len = static_cast<size_t>(p - start);
    } else {
      p = end;
      len = static_cast<size_t>(end - start);
    }
    return true;
  }
};

static inline void unesc_line(const uint8_t* p, size_t n, std::vector<uint8_t>& out) {
  out.clear();
  for (size_t i = 0; i < n; ) {
    if (p[i] == kEsc) {
      if (i + 1 < n) { out.push_back(p[i + 1]); i += 2; }
      else { out.push_back(kEsc); ++i; }
    } else {
      out.push_back(p[i++]);
    }
  }
}

static inline void rstrip_crlf(std::vector<uint8_t>& v) {
  while (!v.empty() && (v.back() == '\r' || v.back() == '\n')) v.pop_back();
}

static inline void esc_append(const uint8_t* p, size_t n, std::vector<uint8_t>& out) {
  for (size_t i = 0; i < n; ++i) {
    const uint8_t c = p[i];
    if (c == kEsc || c == kMarkTitle || c == kMarkBase) out.push_back(kEsc);
    out.push_back(c);
  }
}

static inline bool valid_title(const std::vector<uint8_t>& t) {
  if (t.size() < kTitledupMinLen) return false;
  for (uint8_t c : t) if (c < 32 || c >= 127) return false;
  return true;
}

static inline bool is_page_end(const uint8_t* p, size_t n) {
  return n == kPageEndLen && std::memcmp(p, kPageEnd, kPageEndLen) == 0;
}

static inline void titledup_encode(const std::vector<uint8_t>& in, std::vector<uint8_t>& out) {
  out.clear();
  out.reserve(in.size() + 1024);
  bool awaiting_title = false;
  bool have_title = false;
  std::vector<uint8_t> title, un;
  uint64_t reps = 0;
  constexpr uint64_t kMaxOcc = 1000000;
  LineRange it{in.data(), in.data() + in.size()};
  const uint8_t* start = nullptr;
  size_t len = 0;
  while (it.next(start, len)) {
    if (awaiting_title) {
      unesc_line(start, len, un);
      rstrip_crlf(un);
      if (valid_title(un)) { title = un; have_title = true; reps = 0; }
      else { have_title = false; }
      esc_append(start, len, out);
      awaiting_title = false;
      continue;
    }
    if (is_page_end(start, len)) {
      esc_append(start, len, out);
      have_title = false;
      awaiting_title = true;
      continue;
    }
    if (have_title && reps < kMaxOcc) {
      const size_t tlen = title.size();
      const uint8_t* tptr = title.data();
      size_t i = 0;
      while (i < len) {
        if (i + tlen <= len && start[i] == tptr[0] &&
            std::memcmp(start + i, tptr, tlen) == 0) {
          out.push_back(kMarkTitle);
          i += tlen;
          ++reps;
          continue;
        }
        const uint8_t c = start[i++];
        if (c == kEsc || c == kMarkTitle || c == kMarkBase) out.push_back(kEsc);
        out.push_back(c);
      }
    } else {
      esc_append(start, len, out);
    }
  }
}

static inline void titledup_decode(const std::vector<uint8_t>& in, std::vector<uint8_t>& out) {
  out.clear();
  out.reserve(in.size());
  bool awaiting_title = false;
  bool have_title = false;
  std::vector<uint8_t> title, un;
  LineRange it{in.data(), in.data() + in.size()};
  const uint8_t* start = nullptr;
  size_t len = 0;
  while (it.next(start, len)) {
    if (awaiting_title) {
      unesc_line(start, len, un);
      size_t tend = un.size();
      while (tend > 0 && (un[tend - 1] == '\r' || un[tend - 1] == '\n')) --tend;
      std::vector<uint8_t> cand(un.begin(), un.begin() + tend);
      if (valid_title(cand)) { title = cand; have_title = true; }
      else { have_title = false; }
      out.insert(out.end(), un.begin(), un.end());
      awaiting_title = false;
      continue;
    }
    if (is_page_end(start, len)) {
      out.insert(out.end(), start, start + len);
      have_title = false;
      awaiting_title = true;
      continue;
    }
    for (size_t i = 0; i < len; ) {
      const uint8_t c = start[i];
      if (c == kEsc) {
        if (i + 1 < len) { out.push_back(start[i + 1]); i += 2; }
        else { out.push_back(kEsc); ++i; }
      } else if (c == kMarkTitle && have_title) {
        out.insert(out.end(), title.begin(), title.end());
        ++i;
      } else {
        out.push_back(c);
        ++i;
      }
    }
  }
}

// ---------- side-block RLE (rle_so_ascii) ----------
struct SideRleTables {
  uint8_t special_to_marker[256] = {};
  uint8_t marker_to_special[256] = {};
  uint8_t len_to_code[256] = {};
  uint8_t code_to_len[256] = {};
  bool reserved[256] = {};
  int maxlen = 0;
  SideRleTables() {
    special_to_marker[0x09] = 0x0c;
    special_to_marker[0x80] = 0x0d;
    special_to_marker[0x81] = 0x0e;
    marker_to_special[0x0c] = 0x09;
    marker_to_special[0x0d] = 0x80;
    marker_to_special[0x0e] = 0x81;
    reserved[kEsc] = true;
    reserved[0x0c] = true;
    reserved[0x0d] = true;
    reserved[0x0e] = true;
    std::vector<uint8_t> len_codes;
    for (int c = 0x20; c < 0x7f; ++c) {
      if (!((c >= 65 && c <= 90) || (c >= 97 && c <= 122))) len_codes.push_back((uint8_t)c);
    }
    maxlen = static_cast<int>(len_codes.size()) + 1;
    for (size_t i = 0; i < len_codes.size(); ++i) {
      const uint8_t code = len_codes[i];
      const int l = static_cast<int>(i) + 2;
      if (l <= 255) {
        len_to_code[l] = code;
        code_to_len[code] = static_cast<uint8_t>(l);
      }
    }
  }
};

static inline const SideRleTables& side_tables() {
  static const SideRleTables t;
  return t;
}

static inline void emit_side_lit(uint8_t b, const SideRleTables& t, std::vector<uint8_t>& out) {
  if (t.reserved[b]) out.push_back(kEsc);
  out.push_back(b);
}

static inline void rle_side_encode(const std::vector<uint8_t>& in, std::vector<uint8_t>& out) {
  const SideRleTables& t = side_tables();
  out.clear();
  out.reserve(in.size());
  const size_t n = in.size();
  size_t i = 0;
  while (i < n) {
    const uint8_t b = in[i];
    size_t j = i + 1;
    while (j < n && in[j] == b) ++j;
    size_t rem = j - i;
    if (t.special_to_marker[b] != 0 && rem >= 2) {
      const uint8_t marker = t.special_to_marker[b];
      while (rem > 0) {
        if (rem < 2) {
          emit_side_lit(b, t, out);
          --rem;
          continue;
        }
        size_t c = rem;
        if (c > static_cast<size_t>(t.maxlen)) c = static_cast<size_t>(t.maxlen);
        out.push_back(marker);
        out.push_back(t.len_to_code[c]);
        rem -= c;
      }
    } else {
      for (size_t k = 0; k < rem; ++k) emit_side_lit(b, t, out);
    }
    i = j;
  }
}

static inline void rle_side_decode(const std::vector<uint8_t>& in, std::vector<uint8_t>& out) {
  const SideRleTables& t = side_tables();
  out.clear();
  out.reserve(in.size());
  const size_t n = in.size();
  for (size_t i = 0; i < n; ) {
    const uint8_t b = in[i++];
    if (b == kEsc) {
      if (i < n) out.push_back(in[i++]);
    } else if (t.marker_to_special[b] != 0) {
      if (i >= n) break;
      const uint8_t code = in[i++];
      const size_t len = t.code_to_len[code];
      out.insert(out.end(), len, t.marker_to_special[b]);
    } else {
      out.push_back(b);
    }
  }
}

}  // namespace preproc_tf

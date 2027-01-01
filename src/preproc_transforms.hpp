// Copyright (c) 2026 LABORATORI RAZZULLIX SRL <https://laboratorirazzullix.it>
// SPDX-License-Identifier: GPL-3.0-or-later
//
// This file is part of Compressonium. It is free software: you can redistribute
// it and/or modify it under the terms of the GNU General Public License as
// published by the Free Software Foundation, either version 3 of the License,
// or (at your option) any later version. Distributed WITHOUT ANY WARRANTY;
// see LICENSE for the full terms.
//
// Reversible preprocessing transforms for NEIF v5.
//  - wave1..wave4 transforms including title/redirect/link-relation/header coding.
// Byte-exact match with the Python reference functions in make_transforms.py.
#pragma once
#include <cstdint>
#include <climits>
#include <cstring>
#include <vector>
#include <algorithm>
#include <map>
#include <string>
#include "third_party/cmixneif/computed_values.h"
#if defined(__AVX2__)
#include <immintrin.h>
#endif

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
  size_t i = 0;
  while (i < n) {
    const uint8_t* q0 = static_cast<const uint8_t*>(std::memchr(p + i, kEsc, n - i));
    const uint8_t* q7 = static_cast<const uint8_t*>(std::memchr(p + i, kMarkTitle, n - i));
    const uint8_t* q8 = static_cast<const uint8_t*>(std::memchr(p + i, kMarkBase, n - i));
    size_t pos = n;
    if (q0) pos = (size_t)(q0 - p);
    if (q7) { size_t x = (size_t)(q7 - p); if (x < pos) pos = x; }
    if (q8) { size_t x = (size_t)(q8 - p); if (x < pos) pos = x; }
    if (pos == n) {
      out.insert(out.end(), p + i, p + n);
      break;
    }
    if (pos > i) out.insert(out.end(), p + i, p + pos);
    out.push_back(kEsc);
    out.push_back(p[pos]);
    i = pos + 1;
  }
}

static inline bool valid_title(const std::vector<uint8_t>& t) {
  if (t.size() < kTitledupMinLen) return false;
  for (uint8_t c : t) if (c < 32 || c >= 127) return false;
  return true;
}

static inline bool valid_title_range(const uint8_t* p, size_t n) {
  if (n < kTitledupMinLen) return false;
  for (size_t i = 0; i < n; ++i) if (p[i] < 32 || p[i] >= 127) return false;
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
        size_t tmatch = len;
        if (i + tlen <= len) {
          size_t from = i;
          while (from + tlen <= len) {
            const uint8_t* q = static_cast<const uint8_t*>(
                std::memchr(start + from, tptr[0], len - tlen - from + 1));
            if (!q) break;
            const size_t pos = (size_t)(q - start);
            if (std::memcmp(start + pos, tptr, tlen) == 0) { tmatch = pos; break; }
            from = pos + 1;
          }
        }
        size_t spos = len;
        const uint8_t* q0 = static_cast<const uint8_t*>(std::memchr(start + i, kEsc, len - i));
        const uint8_t* q7 = static_cast<const uint8_t*>(std::memchr(start + i, kMarkTitle, len - i));
        const uint8_t* q8 = static_cast<const uint8_t*>(std::memchr(start + i, kMarkBase, len - i));
        if (q0) spos = (size_t)(q0 - start);
        if (q7) { size_t x = (size_t)(q7 - start); if (x < spos) spos = x; }
        if (q8) { size_t x = (size_t)(q8 - start); if (x < spos) spos = x; }
        const size_t next = tmatch < spos ? tmatch : spos;
        if (next >= len) {
          out.insert(out.end(), start + i, start + len);
          break;
        }
        if (next > i) out.insert(out.end(), start + i, start + next);
        if (next == tmatch) {
          out.push_back(kMarkTitle);
          i = next + tlen;
          ++reps;
        } else {
          out.push_back(kEsc);
          out.push_back(start[next]);
          i = next + 1;
        }
      }
    } else {
      esc_append(start, len, out);
    }
  }
}

static inline void titledup_decode(const std::vector<uint8_t>& in, std::vector<uint8_t>& out) {
  out.clear();
  out.reserve(in.size() + (in.size() >> 6) + 4096);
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
      if (valid_title_range(un.data(), tend)) {
        title.assign(un.begin(), un.begin() + tend);
        have_title = true;
      } else {
        have_title = false;
      }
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
    size_t i = 0;
    while (i < len) {
      const uint8_t* q0 = static_cast<const uint8_t*>(
          std::memchr(start + i, kEsc, len - i));
      const uint8_t* q7 = have_title
          ? static_cast<const uint8_t*>(std::memchr(start + i, kMarkTitle, len - i))
          : nullptr;
      size_t pos = len;
      if (q0) pos = (size_t)(q0 - start);
      if (q7) { size_t x = (size_t)(q7 - start); if (x < pos) pos = x; }
      if (pos >= len) {
        out.insert(out.end(), start + i, start + len);
        break;
      }
      if (pos > i) out.insert(out.end(), start + i, start + pos);
      if (start[pos] == kEsc) {
        if (pos + 1 < len) { out.push_back(start[pos + 1]); i = pos + 2; }
        else { out.push_back(kEsc); i = pos + 1; }
      } else {
        out.insert(out.end(), title.begin(), title.end());
        i = pos + 1;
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

// ===================== wave2 transforms (NEI3) =====================
//  - header_id_delta_encode/decode: in-place contributor-ID delta transform over
//    the metadata header prefix emitted by cmix_stream; wrapped in W2HS/W2H2.
//  - redirdup_encode/decode: per-redirect-page target backreferences applied
//    after titledup_encode (markers 0x0f bracketed, 0x0e bare).
//  - side_coltrans_encode/decode: schema-grouped columnar transpose of the
//    census side records, applied before rle_side_encode.
// All byte formats match the Python reference implementations in preproc2/src.

static inline void w2_put_le32(std::vector<uint8_t>& o, uint32_t v) {
  for (int i = 0; i < 4; ++i) o.push_back((uint8_t)(v >> (8 * i)));
}

static inline void w2_put_le64(std::vector<uint8_t>& o, uint64_t v) {
  for (int i = 0; i < 8; ++i) o.push_back((uint8_t)(v >> (8 * i)));
}

static inline bool w2_get_le32(const std::vector<uint8_t>& b, size_t& p, uint32_t& v) {
  if (p + 4 > b.size()) return false;
  v = 0;
  for (int i = 0; i < 4; ++i) v |= (uint32_t)b[p++] << (8 * i);
  return true;
}

static inline bool w2_get_le64(const std::vector<uint8_t>& b, size_t& p, uint64_t& v) {
  if (p + 8 > b.size()) return false;
  v = 0;
  for (int i = 0; i < 8; ++i) v |= (uint64_t)b[p++] << (8 * i);
  return true;
}

static inline void w2_put_varint(std::vector<uint8_t>& o, uint64_t v) {
  while (v >= 0x80) {
    o.push_back((uint8_t)((v & 0x7f) | 0x80));
    v >>= 7;
  }
  o.push_back((uint8_t)v);
}

static inline bool w2_get_varint(const std::vector<uint8_t>& b, size_t& p, uint64_t& v) {
  v = 0;
  int shift = 0;
  while (p < b.size()) {
    const uint8_t c = b[p++];
    v |= (uint64_t)(c & 0x7f) << shift;
    if (!(c & 0x80)) return true;
    shift += 7;
    if (shift > 63) return false;
  }
  return false;
}

static inline void w2_append_decimal(std::vector<uint8_t>& o, int64_t v) {
  char buf[32];
  int n = 0;
  const bool neg = v < 0;
  uint64_t uv = neg ? (uint64_t)(-v) : (uint64_t)v;
  do {
    buf[n++] = (char)('0' + (int)(uv % 10));
    uv /= 10;
  } while (uv);
  if (neg) o.push_back('-');
  for (int i = n - 1; i >= 0; --i) o.push_back((uint8_t)buf[i]);
}

static inline bool w2_parse_int64(const uint8_t* p, size_t n, int64_t& v) {
  if (n == 0) return false;
  size_t i = 0;
  bool neg = false;
  if (p[0] == '-') {
    neg = true;
    i = 1;
  } else if (p[0] == '+') {
    i = 1;
  }
  if (i >= n) return false;
  uint64_t uv = 0;
  for (; i < n; ++i) {
    if (p[i] < '0' || p[i] > '9') return false;
    if (uv > 922337203685477580ULL) return false;
    uv = uv * 10 + (uint64_t)(p[i] - '0');
  }
  if (neg) {
    if (uv > 9223372036854775808ULL) return false;
    if (uv == 9223372036854775808ULL) { v = (-9223372036854775807LL - 1LL); return true; }
    v = -(int64_t)uv;
  } else {
    if (uv > 9223372036854775807ULL) return false;
    v = (int64_t)uv;
  }
  return true;
}

static inline bool w2_line_bounds(const std::vector<uint8_t>& d, size_t pos,
                                  size_t& end, size_t& next) {
  if (pos >= d.size()) return false;
  const uint8_t* base = d.data();
  const uint8_t* nl = static_cast<const uint8_t*>(
      std::memchr(base + pos, '\n', d.size() - pos));
  if (nl) {
    end = (size_t)(nl - base);
    next = end + 1;
  } else {
    end = d.size();
    next = end;
  }
  return true;
}

static inline bool w2_first_field_has_colon(const std::vector<uint8_t>& d,
                                            size_t pos, size_t end) {
  const uint8_t* p = d.data() + pos;
  const uint8_t* e = d.data() + end;
  const uint8_t* tab = static_cast<const uint8_t*>(
      std::memchr(p, '\t', (size_t)(e - p)));
  const uint8_t* fe = tab ? tab : e;
  return std::memchr(p, ':', (size_t)(fe - p)) != nullptr;
}

// Locate the header end offset (start of first page title) and optionally the
// start of the contributor block. Returns 0 when the header shape is absent.
static inline size_t w2_find_header_end(const std::vector<uint8_t>& d,
                                        size_t* contrib_off_out = nullptr) {
  size_t pos = 0, end = 0, next = 0;
  for (int i = 0; i < 3; ++i) {
    if (!w2_line_bounds(d, pos, end, next)) return 0;
    pos = next;
  }
  size_t line_idx = 3;
  size_t contrib_start = 0;
  size_t n_pairs = 0;
  while (true) {
    if (!w2_line_bounds(d, pos, end, next)) return 0;
    if (pos == end) return 0;
    if (w2_first_field_has_colon(d, pos, end)) {
      contrib_start = pos;
      n_pairs = line_idx - 3;
      break;
    }
    const uint8_t* p = d.data() + pos;
    const uint8_t* e = d.data() + end;
    if (!std::memchr(p, '\t', (size_t)(e - p))) return 0;
    pos = next;
    ++line_idx;
  }
  if (n_pairs == 0) return 0;
  size_t cpos = contrib_start;
  for (size_t k = 0; k < n_pairs; ++k) {
    if (!w2_line_bounds(d, cpos, end, next)) return 0;
    if (cpos == end) return 0;
    const uint8_t* p = d.data() + cpos;
    const uint8_t* e = d.data() + end;
    const uint8_t* tab = static_cast<const uint8_t*>(
        std::memchr(p, '\t', (size_t)(e - p)));
    if (!tab) return 0;
    const uint8_t* colon = static_cast<const uint8_t*>(
        std::memchr(p, ':', (size_t)(tab - p)));
    if (!colon || colon == p || colon + 1 == tab) return 0;
    int64_t pv = 0, iv = 0;
    if (!w2_parse_int64(p, (size_t)(colon - p), pv)) return 0;
    if (!w2_parse_int64(colon + 1, (size_t)(tab - colon - 1), iv)) return 0;
    cpos = next;
  }
  if (contrib_off_out) *contrib_off_out = contrib_start;
  return cpos;
}

static inline bool w2_header_core_encode(const std::vector<uint8_t>& core,
                                         size_t contrib_off,
                                         std::vector<uint8_t>& out) {
  out.clear();
  out.reserve(core.size() + 64);
  out.insert(out.end(), {'W', '2', 'H', '2'});
  out.push_back(2);  // flags: contributor-ID delta
  w2_put_le64(out, (uint64_t)core.size());
  out.insert(out.end(), core.begin(), core.begin() + contrib_off);
  size_t pos = contrib_off;
  const size_t n = core.size();
  int64_t prev = 0;
  while (pos < n) {
    size_t end = 0, next = 0;
    if (!w2_line_bounds(core, pos, end, next)) return false;
    const uint8_t* p = core.data() + pos;
    const uint8_t* e = core.data() + end;
    const uint8_t* tab = static_cast<const uint8_t*>(
        std::memchr(p, '\t', (size_t)(e - p)));
    if (!tab) return false;
    const uint8_t* colon = static_cast<const uint8_t*>(
        std::memchr(p, ':', (size_t)(tab - p)));
    if (!colon || colon == p || colon + 1 == tab) return false;
    int64_t iv = 0;
    if (!w2_parse_int64(colon + 1, (size_t)(tab - colon - 1), iv)) return false;
    const int64_t delta = iv - prev;
    prev = iv;
    out.insert(out.end(), p, colon);
    out.push_back(':');
    w2_append_decimal(out, delta);
    out.insert(out.end(), tab, core.data() + next);
    pos = next;
  }
  return true;
}

static inline bool header_id_delta_encode(const std::vector<uint8_t>& in,
                                          std::vector<uint8_t>& out) {
  out.clear();
  size_t contrib_off = 0;
  const size_t hdr_end = w2_find_header_end(in, &contrib_off);
  if (hdr_end == 0) {
    // Non-matching input fallback: identity with zero-length wrapper.
    out.reserve(16 + in.size());
    out.insert(out.end(), {'W', '2', 'H', 'S'});
    w2_put_le64(out, 0);
    w2_put_le32(out, 0);
    out.insert(out.end(), in.begin(), in.end());
    return true;
  }
  std::vector<uint8_t> core(in.begin(), in.begin() + hdr_end);
  std::vector<uint8_t> enc;
  if (!w2_header_core_encode(core, contrib_off, enc)) return false;
  out.reserve(16 + enc.size() + (in.size() - hdr_end));
  out.insert(out.end(), {'W', '2', 'H', 'S'});
  w2_put_le64(out, (uint64_t)hdr_end);
  w2_put_le32(out, (uint32_t)enc.size());
  out.insert(out.end(), enc.begin(), enc.end());
  out.insert(out.end(), in.begin() + hdr_end, in.end());
  return true;
}

static inline bool header_id_delta_decode(const std::vector<uint8_t>& in,
                                          std::vector<uint8_t>& out) {
  out.clear();
  if (in.size() < 16 || std::memcmp(in.data(), "W2HS", 4) != 0) return false;
  size_t p = 4;
  uint64_t hlen = 0;
  uint32_t elen = 0;
  if (!w2_get_le64(in, p, hlen) || !w2_get_le32(in, p, elen)) return false;
  if (p != 16) return false;
  if ((size_t)elen > in.size() - 16) return false;
  if (hlen == 0 && elen == 0) {
    out.assign(in.begin() + 16, in.end());
    return true;
  }
  const uint8_t* blob = in.data() + 16;
  if (elen < 13 || std::memcmp(blob, "W2H2", 4) != 0 || blob[4] != 2) return false;
  std::vector<uint8_t> bvec(blob, blob + elen);
  size_t bp = 5;
  uint64_t orig_len = 0;
  if (!w2_get_le64(bvec, bp, orig_len)) return false;
  const std::vector<uint8_t> body(bvec.begin() + 13, bvec.end());
  size_t pos = 0, end = 0, next = 0;
  for (int i = 0; i < 3; ++i) {
    if (!w2_line_bounds(body, pos, end, next)) return false;
    pos = next;
  }
  bool found = false;
  size_t contrib_start = 0;
  while (pos < body.size()) {
    if (!w2_line_bounds(body, pos, end, next)) return false;
    if (w2_first_field_has_colon(body, pos, end)) {
      contrib_start = pos;
      found = true;
      break;
    }
    pos = next;
  }
  if (!found) return false;
  out.reserve(body.size() + (in.size() - 16 - (size_t)elen));
  out.insert(out.end(), body.begin(), body.begin() + contrib_start);
  pos = contrib_start;
  int64_t prev = 0;
  while (pos < body.size()) {
    size_t end2 = 0, next2 = 0;
    if (!w2_line_bounds(body, pos, end2, next2)) return false;
    const uint8_t* lp = body.data() + pos;
    const uint8_t* le = body.data() + end2;
    const uint8_t* tab = static_cast<const uint8_t*>(
        std::memchr(lp, '\t', (size_t)(le - lp)));
    if (!tab) return false;
    const uint8_t* colon = static_cast<const uint8_t*>(
        std::memchr(lp, ':', (size_t)(tab - lp)));
    if (!colon || colon == lp || colon + 1 == tab) return false;
    int64_t delta = 0;
    if (!w2_parse_int64(colon + 1, (size_t)(tab - colon - 1), delta)) return false;
    int64_t id = 0;
    if (__builtin_add_overflow(prev, delta, &id) || id < 0) return false;
    prev = id;
    out.insert(out.end(), lp, colon);
    out.push_back(':');
    w2_append_decimal(out, id);
    out.insert(out.end(), tab, body.data() + next2);
    pos = next2;
  }
  if (out.size() != (size_t)orig_len) return false;
  out.insert(out.end(), in.begin() + 16 + elen, in.end());
  return true;
}

// ---------- redirect target backreference ----------
static inline const uint8_t* w2_find_page_end(const uint8_t* base, size_t pos, size_t n) {
  if (pos + kPageEndLen > n) return nullptr;
  const uint8_t* h = base + pos + 2;
  const uint8_t* qmax = base + n - 8;
  if (h > qmax) return nullptr;
  while (h <= qmax) {
    const uint8_t* q = static_cast<const uint8_t*>(
        std::memchr(h, '<', (size_t)(qmax - h + 1)));
    if (!q) return nullptr;
    if (q[-1] == ' ' && q[-2] == ' ' &&
        std::memcmp(q, "</page>\n", 8) == 0) {
      return q - 2;
    }
    h = q + 1;
  }
  return nullptr;
}

static inline const uint8_t* w2_find_bytes(const uint8_t* h, size_t n,
                                           const uint8_t* needle, size_t m) {
  if (m == 0) return h;
  if (n < m) return nullptr;
  const uint8_t* end = h + (n - m + 1);
  while (h < end) {
    const uint8_t* q = static_cast<const uint8_t*>(
        std::memchr(h, needle[0], (size_t)(end - h)));
    if (!q) return nullptr;
    if (m == 1 || std::memcmp(q, needle, m) == 0) return q;
    h = q + 1;
  }
  return nullptr;
}

static inline bool w2_redir_segment(const uint8_t* p, size_t n, bool decode,
                                    std::vector<uint8_t>& out) {
  const uint8_t* nl = n ? static_cast<const uint8_t*>(std::memchr(p, '\n', n)) : nullptr;
  if (!nl) {
    out.insert(out.end(), p, p + n);
    return true;
  }
  const size_t nl_off = (size_t)(nl - p);
  if (nl_off + 1 >= n) {
    out.insert(out.end(), p, p + n);
    return true;
  }
  const uint8_t* p2 = p + nl_off + 1;
  const size_t rem = n - (nl_off + 1);
  const uint8_t* nl2 = static_cast<const uint8_t*>(std::memchr(p2, '\n', rem));
  const size_t line2_len = nl2 ? (size_t)(nl2 - p2) : rem;
  const uint8_t* st = p2;
  size_t stlen = line2_len;
  if (stlen >= 2 && st[0] == 'r' && st[1] == ' ') {
    st += 2;
    stlen -= 2;
  }
  const uint8_t* tgt_p = nullptr;
  size_t tgt_len = 0;
  const uint8_t* bare_p = nullptr;
  size_t bare_len = 0;
  bool have_tgt = false;
  if (stlen >= 2 && st[0] == ' ' && st[1] == '[' &&
      std::memchr(st, ']', stlen) != nullptr) {
    const uint8_t* lb = static_cast<const uint8_t*>(
        std::memchr(st, '[', stlen));
    if (lb) {
      const size_t lb_off = (size_t)(lb - st);
      const uint8_t* rb = (lb_off + 1 < stlen)
          ? static_cast<const uint8_t*>(std::memchr(lb + 1, ']', stlen - (lb_off + 1)))
          : nullptr;
      if (rb && rb > lb && (size_t)(rb - lb) >= 3) {
        bool ok = true;
        for (const uint8_t* q = lb; q <= rb; ++q) {
          const uint8_t c = *q;
          if (c == 0 || c == 0x0f || c == 0x0e) { ok = false; break; }
        }
        if (ok) {
          tgt_p = lb;
          tgt_len = (size_t)(rb - lb + 1);
          bare_p = lb + 1;
          bare_len = tgt_len - 2;
          if (bare_len < 4) {
            bare_p = nullptr;
            bare_len = 0;
          } else {
            for (const uint8_t* q = bare_p; q < bare_p + bare_len; ++q) {
              const uint8_t c = *q;
              if (c >= 127 || c < 32) {
                bare_p = nullptr;
                bare_len = 0;
                break;
              }
            }
          }
          have_tgt = true;
        }
      }
    }
  }
  if (!have_tgt) {
    out.insert(out.end(), p, p + n);
    return true;
  }
  const size_t head_end = nl2 ? (nl_off + 1 + line2_len + 1) : n;
  out.insert(out.end(), p, p + head_end);
  size_t i = head_end;
  if (!decode) {
    size_t nz = n, nt = n, nb = n;
    auto find_from = [&](size_t pos) {
      const uint8_t* q0 = pos < n ? static_cast<const uint8_t*>(
          std::memchr(p + pos, 0, n - pos)) : nullptr;
      const uint8_t* qt = pos < n ? w2_find_bytes(p + pos, n - pos, tgt_p, tgt_len) : nullptr;
      const uint8_t* qb = (pos < n && bare_len) ? w2_find_bytes(p + pos, n - pos, bare_p, bare_len) : nullptr;
      nz = q0 ? (size_t)(q0 - p) : n;
      nt = qt ? (size_t)(qt - p) : n;
      nb = qb ? (size_t)(qb - p) : n;
    };
    find_from(i);
    while (i < n) {
      if (nz < i || nt < i || nb < i) {
        if (nz < i) { const uint8_t* q = static_cast<const uint8_t*>(std::memchr(p + i, 0, n - i)); nz = q ? (size_t)(q - p) : n; }
        if (nt < i) { const uint8_t* q = w2_find_bytes(p + i, n - i, tgt_p, tgt_len); nt = q ? (size_t)(q - p) : n; }
        if (nb < i) { const uint8_t* q = bare_len ? w2_find_bytes(p + i, n - i, bare_p, bare_len) : nullptr; nb = q ? (size_t)(q - p) : n; }
      }
      size_t next = nz;
      if (nt < next) next = nt;
      if (nb < next) next = nb;
      if (next > i) out.insert(out.end(), p + i, p + next);
      if (next >= n) break;
      i = next;
      if (nz == i) {
        out.push_back(0);
        out.push_back(i + 1 < n ? p[i + 1] : 0);
        i += 2;
      } else if (nt == i) {
        out.push_back(0x0f);
        i += tgt_len;
      } else {
        out.push_back(0x0e);
        i += bare_len;
      }
    }
  } else {
    size_t nz = n, nf = n, ne = n;
    auto refresh = [&](size_t pos, int which) {
      if (which == 0) {
        const uint8_t* q = pos < n ? static_cast<const uint8_t*>(std::memchr(p + pos, 0, n - pos)) : nullptr;
        nz = q ? (size_t)(q - p) : n;
      } else if (which == 1) {
        const uint8_t* q = pos < n ? static_cast<const uint8_t*>(std::memchr(p + pos, 0x0f, n - pos)) : nullptr;
        nf = q ? (size_t)(q - p) : n;
      } else {
        const uint8_t* q = (pos < n && bare_len) ? static_cast<const uint8_t*>(std::memchr(p + pos, 0x0e, n - pos)) : nullptr;
        ne = q ? (size_t)(q - p) : n;
      }
    };
    refresh(i, 0); refresh(i, 1); refresh(i, 2);
    while (i < n) {
      if (nz < i) refresh(i, 0);
      if (nf < i) refresh(i, 1);
      if (ne < i) refresh(i, 2);
      size_t next = nz;
      if (nf < next) next = nf;
      if (ne < next) next = ne;
      if (next > i) out.insert(out.end(), p + i, p + next);
      if (next >= n) break;
      i = next;
      if (nz == i) {
        out.push_back(0);
        out.push_back(i + 1 < n ? p[i + 1] : 0);
        i += 2;
      } else if (nf == i) {
        out.insert(out.end(), tgt_p, tgt_p + tgt_len);
        ++i;
      } else {
        out.insert(out.end(), bare_p, bare_p + bare_len);
        ++i;
      }
    }
  }
  return true;
}

static inline bool w2_redir_transform(const std::vector<uint8_t>& in,
                                      std::vector<uint8_t>& out, bool decode) {
  out.clear();
  out.reserve(in.size() + (decode ? (in.size() >> 4) + 4096 : 0));
  const size_t n = in.size();
  const uint8_t* base = in.data();
  size_t pos = 0;
  while (pos <= n) {
    const uint8_t* hit = w2_find_page_end(base, pos, n);
    if (!hit) {
      if (!w2_redir_segment(base + pos, n - pos, decode, out)) return false;
      break;
    }
    const size_t off = (size_t)(hit - base);
    if (!w2_redir_segment(base + pos, off - pos, decode, out)) return false;
    out.insert(out.end(), kPageEnd, kPageEnd + kPageEndLen);
    pos = off + kPageEndLen;
  }
  return true;
}

static inline bool redirdup_encode(const std::vector<uint8_t>& in,
                                   std::vector<uint8_t>& out) {
  return w2_redir_transform(in, out, false);
}

static inline bool redirdup_decode(const std::vector<uint8_t>& in,
                                   std::vector<uint8_t>& out) {
  return w2_redir_transform(in, out, true);
}

// ---------- census side schema columnar transpose ----------
struct W2Slice {
  size_t off;
  size_t len;
};

struct W2SideRec {
  int code;
  W2Slice pre;
  std::vector<W2Slice> fields;
};

static inline size_t w2_find_side_split(const std::vector<uint8_t>& d) {
  const size_t n = d.size();
  const uint8_t* base = d.data();
  size_t pos = 0;
  while (pos <= n) {
    const uint8_t* hit = (pos < n)
        ? static_cast<const uint8_t*>(std::memchr(base + pos, 0x0b, n - pos))
        : nullptr;
    if (!hit) return (size_t)-1;
    const size_t nxt = (size_t)(hit - base);
    const size_t start = nxt + 1;
    const uint8_t* endp = (start < n)
        ? static_cast<const uint8_t*>(std::memchr(base + start, 0x0b, n - start))
        : nullptr;
    const size_t end = endp ? (size_t)(endp - base) : n;
    if (start < end &&
        std::memchr(base + start, '\t', end - start) != nullptr) {
      return start;
    }
    pos = nxt + 1;
  }
  return (size_t)-1;
}

static inline bool w2_side_parse(const std::vector<uint8_t>& d, size_t& boundary,
                                 std::vector<W2SideRec>& recs) {
  boundary = w2_find_side_split(d);
  if (boundary == (size_t)-1) return false;
  recs.clear();
  recs.reserve(4096);
  const uint8_t* base = d.data();
  const size_t n = d.size();
  size_t pos = boundary;
  while (pos <= n) {
    const uint8_t* hit = (pos < n)
        ? static_cast<const uint8_t*>(std::memchr(base + pos, 0x0b, n - pos))
        : nullptr;
    const size_t end = hit ? (size_t)(hit - base) : n;
    W2SideRec r;
    r.code = 0;
    const uint8_t* tab = (pos < end)
        ? static_cast<const uint8_t*>(std::memchr(base + pos, '\t', end - pos))
        : nullptr;
    if (!tab) {
      r.pre.off = pos;
      r.pre.len = end - pos;
    } else {
      const size_t t = (size_t)(tab - base);
      r.pre.off = pos;
      r.pre.len = t - pos;
      size_t fpos = t + 1;
      while (true) {
        const uint8_t* ft = (fpos < end)
            ? static_cast<const uint8_t*>(std::memchr(base + fpos, '\t', end - fpos))
            : nullptr;
        const size_t fend = ft ? (size_t)(ft - base) : end;
        W2Slice s{fpos, fend - fpos};
        r.fields.push_back(s);
        if (!ft) break;
        fpos = fend + 1;
      }
      r.code = (int)r.fields.size() + 1;
    }
    recs.push_back(std::move(r));
    if (!hit) break;
    pos = end + 1;
  }
  return true;
}

static inline bool side_coltrans_encode(const std::vector<uint8_t>& in,
                                        std::vector<uint8_t>& out) {
  size_t boundary = 0;
  std::vector<W2SideRec> recs;
  if (!w2_side_parse(in, boundary, recs)) return false;
  std::map<int, std::vector<size_t> > groups;
  for (size_t i = 0; i < recs.size(); ++i) groups[recs[i].code].push_back(i);
  out.clear();
  out.reserve(in.size() + 256);
  out.insert(out.end(), {'W', '2', 'S', '5'});
  w2_put_le64(out, (uint64_t)boundary);
  w2_put_le32(out, (uint32_t)recs.size());
  out.insert(out.end(), in.begin(), in.begin() + boundary);
  for (size_t i = 0; i < recs.size(); ++i) w2_put_varint(out, (uint64_t)recs[i].code);
  w2_put_varint(out, (uint64_t)groups.size());
  for (std::map<int, std::vector<size_t> >::const_iterator it = groups.begin();
       it != groups.end(); ++it) {
    w2_put_varint(out, (uint64_t)it->first);
    w2_put_varint(out, (uint64_t)it->second.size());
  }
  for (std::map<int, std::vector<size_t> >::const_iterator it = groups.begin();
       it != groups.end(); ++it) {
    for (size_t k = 0; k < it->second.size(); ++k) {
      const W2Slice& pre = recs[it->second[k]].pre;
      out.insert(out.end(), in.begin() + pre.off, in.begin() + pre.off + pre.len);
      out.push_back('\t');
    }
  }
  int maxnf = 0;
  for (std::map<int, std::vector<size_t> >::const_iterator it = groups.begin();
       it != groups.end(); ++it) {
    if (it->first > 0) maxnf = std::max(maxnf, it->first - 1);
  }
  for (int j = 0; j < maxnf; ++j) {
    for (std::map<int, std::vector<size_t> >::const_iterator it = groups.begin();
         it != groups.end(); ++it) {
      const int code = it->first;
      if (code == 0 || code - 1 <= j) continue;
      for (size_t k = 0; k < it->second.size(); ++k) {
        const W2Slice& f = recs[it->second[k]].fields[(size_t)j];
        out.insert(out.end(), in.begin() + f.off, in.begin() + f.off + f.len);
        out.push_back('\t');
      }
    }
  }
  return true;
}

struct W2ColGroup {
  int code;
  size_t cnt;
  std::vector<W2Slice> pres;
  std::vector<std::vector<W2Slice> > cols;
};

static inline bool w2_read_tab_slice(const std::vector<uint8_t>& b, size_t& p,
                                     W2Slice& s) {
  if (p >= b.size()) return false;
  const uint8_t* base = b.data();
  const uint8_t* hit = static_cast<const uint8_t*>(
      std::memchr(base + p, '\t', b.size() - p));
  if (!hit) return false;
  const size_t j = (size_t)(hit - base);
  s.off = p;
  s.len = j - p;
  p = j + 1;
  return true;
}

static inline bool side_coltrans_decode(const std::vector<uint8_t>& in,
                                        std::vector<uint8_t>& out) {
  out.clear();
  if (in.size() < 16 || std::memcmp(in.data(), "W2S5", 4) != 0) return false;
  size_t p = 4;
  uint64_t head_len = 0;
  uint32_t nrec = 0;
  if (!w2_get_le64(in, p, head_len) || !w2_get_le32(in, p, nrec)) return false;
  if (head_len > in.size() - p) return false;
  const size_t head_off = p;
  p += (size_t)head_len;
  if (nrec > in.size() - p) return false;
  std::vector<int> codes;
  codes.reserve(nrec);
  for (uint32_t i = 0; i < nrec; ++i) {
    uint64_t c = 0;
    if (!w2_get_varint(in, p, c) || c > (uint64_t)INT_MAX) return false;
    codes.push_back((int)c);
  }
  uint64_t ng = 0;
  if (!w2_get_varint(in, p, ng)) return false;
  if (ng > (uint64_t)(in.size() - p) / 2 || ng > 65536u) return false;
  std::vector<W2ColGroup> groups;
  groups.reserve((size_t)ng);
  uint64_t total_pres = 0;
  uint64_t total_cols = 0;
  for (uint64_t gi = 0; gi < ng; ++gi) {
    uint64_t c = 0, cnt = 0;
    if (!w2_get_varint(in, p, c) || !w2_get_varint(in, p, cnt)) return false;
    if (c > (uint64_t)INT_MAX || c > (uint64_t)in.size() + 1) return false;
    if (cnt > (uint64_t)in.size()) return false;
    if (cnt == 0 && c > 1) return false;
    if (total_pres > UINT64_MAX - cnt) return false;
    total_pres += cnt;
    if (c > 1 && cnt > 0) {
      const uint64_t nf = c - 1;
      if (nf > (UINT64_MAX - total_cols) / cnt) return false;
      total_cols += nf * cnt;
    }
    W2ColGroup g;
    g.code = (int)c;
    g.cnt = (size_t)cnt;
    groups.push_back(std::move(g));
  }
  if (total_pres > (uint64_t)(in.size() - p)) return false;
  for (size_t gi = 0; gi < groups.size(); ++gi) {
    if (groups[gi].cnt > in.size() - p) return false;
    groups[gi].pres.reserve(groups[gi].cnt);
    for (size_t k = 0; k < groups[gi].cnt; ++k) {
      W2Slice s;
      if (!w2_read_tab_slice(in, p, s)) return false;
      groups[gi].pres.push_back(s);
    }
  }
  if (total_cols > (uint64_t)(in.size() - p)) return false;
  int maxnf = 0;
  for (size_t gi = 0; gi < groups.size(); ++gi) {
    if (groups[gi].code > 0) maxnf = std::max(maxnf, groups[gi].code - 1);
  }
  for (size_t gi = 0; gi < groups.size(); ++gi) {
    if (groups[gi].code > 0) groups[gi].cols.resize((size_t)(groups[gi].code - 1));
  }
  for (int j = 0; j < maxnf; ++j) {
    for (size_t gi = 0; gi < groups.size(); ++gi) {
      W2ColGroup& g = groups[gi];
      if (g.code == 0 || g.code - 1 <= j) continue;
      if (g.cnt > in.size() - p) return false;
      g.cols[(size_t)j].reserve(g.cnt);
      for (size_t k = 0; k < g.cnt; ++k) {
        W2Slice s;
        if (!w2_read_tab_slice(in, p, s)) return false;
        g.cols[(size_t)j].push_back(s);
      }
    }
  }
  if (p != in.size()) return false;
  std::map<int, size_t> gidx;
  for (size_t gi = 0; gi < groups.size(); ++gi) gidx[groups[gi].code] = gi;
  std::vector<size_t> cursors(groups.size(), 0);
  out.reserve(head_len + in.size());
  out.insert(out.end(), in.begin() + head_off, in.begin() + head_off + (size_t)head_len);
  for (size_t ri = 0; ri < codes.size(); ++ri) {
    if (ri) out.push_back(0x0b);
    std::map<int, size_t>::const_iterator it = gidx.find(codes[ri]);
    if (it == gidx.end()) return false;
    const size_t gi = it->second;
    const size_t k = cursors[gi]++;
    const W2ColGroup& g = groups[gi];
    if (k >= g.cnt) return false;
    const W2Slice& pre = g.pres[k];
    out.insert(out.end(), in.begin() + pre.off, in.begin() + pre.off + pre.len);
    if (g.code > 0) {
      out.push_back('\t');
      const int nf = g.code - 1;
      for (int j = 0; j < nf; ++j) {
        if (j) out.push_back('\t');
        const W2Slice& f = g.cols[(size_t)j][k];
        out.insert(out.end(), in.begin() + f.off, in.begin() + f.off + f.len);
      }
    }
  }
  for (size_t gi = 0; gi < groups.size(); ++gi) {
    if (cursors[gi] != groups[gi].cnt) return false;
  }
  return true;
}

// ---------- composed wave2 codecs ----------
static inline bool wave2_ready_encode(const std::vector<uint8_t>& ready,
                                      std::vector<uint8_t>& out,
                                      bool use_titledup = true,
                                      bool use_redirdup = true) {
  std::vector<uint8_t> a, b;
  const size_t cap = ready.size() + 1024;
  a.reserve(cap);
  b.reserve(cap);
  if (use_titledup) titledup_encode(ready, a);
  else a = ready;
  if (!header_id_delta_encode(a, b)) return false;
  if (use_redirdup) {
    if (!redirdup_encode(b, a)) return false;
  } else {
    a.swap(b);
  }
  out.swap(a);
  return true;
}

static inline bool wave2_ready_decode(const std::vector<uint8_t>& in,
                                      std::vector<uint8_t>& out,
                                      bool use_titledup = true,
                                      bool use_redirdup = true) {
  std::vector<uint8_t> a, b;
  const size_t cap = in.size() + (in.size() >> 4) + 4096;
  a.reserve(cap);
  b.reserve(cap);
  if (use_redirdup) {
    if (!redirdup_decode(in, a)) return false;
  } else {
    a = in;
  }
  if (!header_id_delta_decode(a, b)) return false;
  if (use_titledup) {
    titledup_decode(b, a);
    out.swap(a);
  } else {
    out.swap(b);
  }
  return true;
}

static inline bool wave2_ready_decode_reuse(std::vector<uint8_t>& inout,
                                            std::vector<uint8_t>& out,
                                            bool use_titledup = true,
                                            bool use_redirdup = true) {
  const size_t cap = inout.size() + (inout.size() >> 4) + 4096;
  out.clear();
  out.reserve(cap);
  if (use_redirdup) {
    if (!redirdup_decode(inout, out)) return false;
  } else {
    out = inout;
  }
  inout.clear();
  if (!header_id_delta_decode(out, inout)) return false;
  if (use_titledup) titledup_decode(inout, out);
  else out.swap(inout);
  return true;
}

static inline bool wave2_side_encode(const std::vector<uint8_t>& side,
                                     std::vector<uint8_t>& out) {
  std::vector<uint8_t> s1, s2;
  if (!side_coltrans_encode(side, s1)) return false;
  rle_side_encode(s1, s2);
  out.swap(s2);
  return true;
}

static inline bool wave2_side_decode(const std::vector<uint8_t>& in,
                                     std::vector<uint8_t>& out) {
  std::vector<uint8_t> s1, s2;
  rle_side_decode(in, s1);
  if (!side_coltrans_decode(s1, s2)) return false;
  out.swap(s2);
  return true;
}

// ===================== wave3 transforms (NEI4) =====================
//  - w3_header_encode/decode: W2H2 -> W3H3 consecutive timestamp-day-part and
//    author markers (0x02 / 0x01).
//  - w3_redir_body_transform: block-restricted redirect target extension on the
//    first 71148 pages (markers 0x1a bracketed, 0x1b bare, 0x1c previous target).
//  - w3_pipe_encode/decode: piped-link label relation coding (markers 0x10..0x1e).
// Combined ready stream is wrapped in W3HS instead of W2HS; side unchanged.

static constexpr uint8_t kW3MarkAPrev = 0x01;
static constexpr uint8_t kW3MarkPPrev = 0x02;
static constexpr size_t kW3BlockPages = 71148;

static constexpr uint8_t kW3MarkExact = 0x10;
static constexpr uint8_t kW3MarkPref = 0x11;
static constexpr uint8_t kW3MarkSuff = 0x12;
static constexpr uint8_t kW3MarkLPre = 0x13;
static constexpr uint8_t kW3MarkLSuf = 0x14;
static constexpr uint8_t kW3MarkPrefParen = 0x15;
static constexpr uint8_t kW3MarkPrefComma = 0x16;
static constexpr uint8_t kW3MarkSuffColon = 0x17;
static constexpr uint8_t kW3MarkSuffSlash = 0x18;
static constexpr uint8_t kW3MarkSuffSpace = 0x19;
static constexpr uint8_t kW3MarkPrefSp1 = 0x1d;
static constexpr uint8_t kW3MarkPrefSpL = 0x1e;
static constexpr uint8_t kW3MarkBr = 0x1a;
static constexpr uint8_t kW3MarkBare = 0x1b;
static constexpr uint8_t kW3MarkTPrev = 0x1c;

static inline bool w3_pipe_marker(uint8_t b) {
  return (b >= 0x10 && b <= 0x19) || b == 0x1d || b == 0x1e;
}

static inline bool w3_pipe_marker_check(const uint8_t* p, size_t n) {
  size_t i = 0;
#if defined(__AVX2__)
  const __m256i bias = _mm256_set1_epi8((char)0x80);
  const __m256i lo = _mm256_set1_epi8((char)(0x0f ^ 0x80));
  const __m256i hi = _mm256_set1_epi8((char)(0x1a ^ 0x80));
  const __m256i m1d = _mm256_set1_epi8((char)0x1d);
  const __m256i m1e = _mm256_set1_epi8((char)0x1e);
  for (; i + 32 <= n; i += 32) {
    const __m256i v = _mm256_loadu_si256(reinterpret_cast<const __m256i*>(p + i));
    const __m256i x = _mm256_xor_si256(v, bias);
    __m256i m = _mm256_and_si256(_mm256_cmpgt_epi8(x, lo), _mm256_cmpgt_epi8(hi, x));
    m = _mm256_or_si256(m, _mm256_cmpeq_epi8(v, m1d));
    m = _mm256_or_si256(m, _mm256_cmpeq_epi8(v, m1e));
    if (!_mm256_testz_si256(m, m)) return false;
  }
#endif
  for (; i < n; ++i) {
    const uint8_t b = p[i];
    if ((uint8_t)(b - 0x10) <= 9 || b == 0x1d || b == 0x1e) return false;
  }
  return true;
}

static inline size_t w3_find_byte(const uint8_t* p, size_t n, uint8_t c) {
  const uint8_t* q = static_cast<const uint8_t*>(std::memchr(p, c, n));
  return q ? (size_t)(q - p) : (size_t)-1;
}

static inline size_t w3_rfind_byte(const uint8_t* p, size_t n, uint8_t c) {
  for (size_t i = n; i > 0; --i) {
    if (p[i - 1] == c) return i - 1;
  }
  return (size_t)-1;
}

static inline size_t w3_find_seq(const uint8_t* p, size_t n,
                                 const uint8_t* q, size_t m) {
  const uint8_t* hit = w2_find_bytes(p, n, q, m);
  return hit ? (size_t)(hit - p) : (size_t)-1;
}

struct W3SafeLen {
  uint8_t safe[91];
  uint8_t map[91];
  int rev[256];
  uint8_t esc;
  W3SafeLen() {
    int k = 0;
    for (int c = 0x21; c < 0x7f; ++c) {
      if (c == 0x5b || c == 0x5d || c == 0x7c) continue;
      safe[k++] = (uint8_t)c;
    }
    for (int i = 0; i < 256; ++i) rev[i] = 0;
    for (int L = 1; L <= 90; ++L) {
      map[L - 1] = safe[L - 1];
      rev[safe[L - 1]] = L;
    }
    esc = safe[90];
  }
};

static inline const W3SafeLen& w3_safe_len() {
  static const W3SafeLen t;
  return t;
}

static inline size_t w3_enc_len_buf(size_t L, uint8_t* dst) {
  const W3SafeLen& t = w3_safe_len();
  if (L >= 1 && L <= 90) {
    dst[0] = t.map[L - 1];
    return 1;
  }
  dst[0] = t.esc;
  char buf[32];
  int n = 0;
  size_t v = L;
  do {
    buf[n++] = (char)('0' + (int)(v % 10));
    v /= 10;
  } while (v);
  for (int i = n - 1; i >= 0; --i) dst[1 + (n - 1 - i)] = (uint8_t)buf[i];
  return 1 + (size_t)n;
}

static inline void w3_enc_len(size_t L, std::vector<uint8_t>& o) {
  uint8_t buf[32];
  const size_t n = w3_enc_len_buf(L, buf);
  o.insert(o.end(), buf, buf + n);
}

static inline bool w3_dec_len(const uint8_t* rest, size_t rlen,
                              size_t& L, size_t& consumed) {
  const W3SafeLen& t = w3_safe_len();
  if (rlen == 0) return false;
  const uint8_t b = rest[0];
  if (b == t.esc) {
    if (rlen < 2) return false;
    size_t v = 0;
    for (size_t i = 1; i < rlen; ++i) {
      if (rest[i] < '0' || rest[i] > '9') return false;
      if (v > (size_t)1000000000ULL) return false;
      v = v * 10 + (size_t)(rest[i] - '0');
    }
    L = v;
    consumed = rlen;
    return true;
  }
  const int v = t.rev[b];
  if (v <= 0) return false;
  L = (size_t)v;
  consumed = 1;
  return true;
}

static inline bool w3_enc_label3(const uint8_t* tgt, size_t tlen,
                                 const uint8_t* lab, size_t llen,
                                 std::vector<uint8_t>& best) {
  best.clear();
  if (llen == tlen && (llen == 0 || std::memcmp(tgt, lab, llen) == 0)) {
    if (llen > 1) {
      best.push_back(kW3MarkExact);
      return true;
    }
    return false;
  }
  const bool pref_eq = llen <= tlen && (llen == 0 || std::memcmp(tgt, lab, llen) == 0);
  if (llen > 1 && pref_eq) {
    size_t idx = w3_find_seq(tgt, tlen, reinterpret_cast<const uint8_t*>(" ("), 2);
    if (idx == llen && idx > 0) { best.push_back(kW3MarkPrefParen); return true; }
    idx = w3_find_seq(tgt, tlen, reinterpret_cast<const uint8_t*>(", "), 2);
    if (idx == llen && idx > 0) { best.push_back(kW3MarkPrefComma); return true; }
    idx = w3_find_byte(tgt, tlen, ' ');
    if (idx == llen && idx > 0) { best.push_back(kW3MarkPrefSp1); return true; }
    idx = w3_rfind_byte(tgt, tlen, ' ');
    if (idx == llen && idx > 0) { best.push_back(kW3MarkPrefSpL); return true; }
  }
  if (llen > 1) {
    const bool suf_ok_tlen = tlen > llen;
    if (suf_ok_tlen) {
      size_t pos = w3_rfind_byte(tgt, tlen, ':');
      if (pos != (size_t)-1 && tlen - (pos + 1) == llen &&
          std::memcmp(tgt + pos + 1, lab, llen) == 0) {
        best.push_back(kW3MarkSuffColon);
        return true;
      }
      pos = w3_rfind_byte(tgt, tlen, '/');
      if (pos != (size_t)-1 && tlen - (pos + 1) == llen &&
          std::memcmp(tgt + pos + 1, lab, llen) == 0) {
        best.push_back(kW3MarkSuffSlash);
        return true;
      }
      pos = w3_rfind_byte(tgt, tlen, ' ');
      if (pos != (size_t)-1 && tlen - (pos + 1) == llen &&
          std::memcmp(tgt + pos + 1, lab, llen) == 0) {
        best.push_back(kW3MarkSuffSpace);
        return true;
      }
    }
  }
  size_t best_n = (size_t)-1;
  int kind = 0;  // 1=Pref, 2=Suff, 3=LPre, 4=LSuf
  uint8_t lenbuf[32];
  size_t lenbuf_n = 0;
  if (llen >= 3 && pref_eq) {
    lenbuf_n = w3_enc_len_buf(llen, lenbuf);
    const size_t n = 1 + lenbuf_n;
    if (n < llen) { best_n = n; kind = 1; }
  }
  if (llen >= 3 && llen <= tlen &&
      (llen == 0 || std::memcmp(tgt + tlen - llen, lab, llen) == 0)) {
    uint8_t sbuf[32];
    const size_t sn = w3_enc_len_buf(llen, sbuf);
    const size_t n = 1 + sn;
    if (n < llen && n < best_n) {
      best_n = n;
      kind = 2;
      lenbuf_n = sn;
      std::memcpy(lenbuf, sbuf, sn);
    }
  }
  if (tlen >= 2 && llen >= tlen) {
    const size_t slen = llen - tlen;
    if (1 + slen < llen && 1 + slen < best_n &&
        std::memcmp(lab, tgt, tlen) == 0) {
      bool ok = true;
      for (size_t i = 0; i < slen; ++i) {
        const uint8_t b = lab[tlen + i];
        if (b >= 0x10 && b <= 0x19) { ok = false; break; }
      }
      if (ok) { best_n = 1 + slen; kind = 3; }
    }
    const size_t plen = llen - tlen;
    if (1 + plen < llen && 1 + plen < best_n &&
        std::memcmp(lab + llen - tlen, tgt, tlen) == 0) {
      bool ok = true;
      for (size_t i = 0; i < plen; ++i) {
        const uint8_t b = lab[i];
        if (b >= 0x10 && b <= 0x19) { ok = false; break; }
      }
      if (ok) { best_n = 1 + plen; kind = 4; }
    }
  }
  if (kind == 0) return false;
  if (kind == 1) {
    best.push_back(kW3MarkPref);
    best.insert(best.end(), lenbuf, lenbuf + lenbuf_n);
  } else if (kind == 2) {
    best.push_back(kW3MarkSuff);
    best.insert(best.end(), lenbuf, lenbuf + lenbuf_n);
  } else if (kind == 3) {
    best.push_back(kW3MarkLPre);
    best.insert(best.end(), lab + tlen, lab + llen);
  } else {
    best.push_back(kW3MarkLSuf);
    best.insert(best.end(), lab, lab + llen - tlen);
  }
  return true;
}

static inline bool w3_dec_label3(const uint8_t* tgt, size_t tlen,
                                 const uint8_t* rest, size_t rlen,
                                 std::vector<uint8_t>& out) {
  out.clear();
  if (rlen == 0) return false;
  const uint8_t m = rest[0];
  switch (m) {
    case kW3MarkExact:
      out.assign(tgt, tgt + tlen);
      return true;
    case kW3MarkPref: {
      size_t L = 0, cons = 0;
      if (!w3_dec_len(rest + 1, rlen - 1, L, cons)) return false;
      if (L > tlen) L = tlen;
      out.assign(tgt, tgt + L);
      return true;
    }
    case kW3MarkSuff: {
      size_t L = 0, cons = 0;
      if (!w3_dec_len(rest + 1, rlen - 1, L, cons)) return false;
      if (L == 0) return true;
      if (L > tlen) L = tlen;
      out.assign(tgt + tlen - L, tgt + tlen);
      return true;
    }
    case kW3MarkLPre:
      out.assign(tgt, tgt + tlen);
      out.insert(out.end(), rest + 1, rest + rlen);
      return true;
    case kW3MarkLSuf:
      out.insert(out.end(), rest + 1, rest + rlen);
      out.insert(out.end(), tgt, tgt + tlen);
      return true;
    case kW3MarkPrefParen: {
      size_t idx = w3_find_seq(tgt, tlen, reinterpret_cast<const uint8_t*>(" ("), 2);
      if (idx == (size_t)-1 || idx == 0) return false;
      out.assign(tgt, tgt + idx);
      return true;
    }
    case kW3MarkPrefComma: {
      size_t idx = w3_find_seq(tgt, tlen, reinterpret_cast<const uint8_t*>(", "), 2);
      if (idx == (size_t)-1 || idx == 0) return false;
      out.assign(tgt, tgt + idx);
      return true;
    }
    case kW3MarkSuffColon: {
      size_t pos = w3_rfind_byte(tgt, tlen, ':');
      if (pos == (size_t)-1) return false;
      out.assign(tgt + pos + 1, tgt + tlen);
      return true;
    }
    case kW3MarkSuffSlash: {
      size_t pos = w3_rfind_byte(tgt, tlen, '/');
      if (pos == (size_t)-1) return false;
      out.assign(tgt + pos + 1, tgt + tlen);
      return true;
    }
    case kW3MarkSuffSpace: {
      size_t pos = w3_rfind_byte(tgt, tlen, ' ');
      if (pos == (size_t)-1) return false;
      out.assign(tgt + pos + 1, tgt + tlen);
      return true;
    }
    case kW3MarkPrefSp1: {
      size_t idx = w3_find_byte(tgt, tlen, ' ');
      if (idx == (size_t)-1 || idx == 0) return false;
      out.assign(tgt, tgt + idx);
      return true;
    }
    case kW3MarkPrefSpL: {
      size_t idx = w3_rfind_byte(tgt, tlen, ' ');
      if (idx == (size_t)-1 || idx == 0) return false;
      out.assign(tgt, tgt + idx);
      return true;
    }
    default:
      return false;
  }
}

static inline bool w3_pipe_encode_core(const uint8_t* base, size_t n,
                                       std::vector<uint8_t>& out, bool append) {
  if (!w3_pipe_marker_check(base, n)) return false;
  if (!append) {
    out.clear();
    out.reserve(n);
  }
  std::vector<uint8_t> enc;
  size_t i = 0;
  while (i < n) {
    const uint8_t* q = static_cast<const uint8_t*>(
        std::memchr(base + i, '[', n - i));
    if (!q) {
      out.insert(out.end(), base + i, base + n);
      break;
    }
    const size_t br = (size_t)(q - base);
    if (br > i) out.insert(out.end(), base + i, base + br);
    i = br;
    const uint8_t* nl = (i + 1 < n)
        ? static_cast<const uint8_t*>(std::memchr(base + i + 1, '\n', n - (i + 1)))
        : nullptr;
    const uint8_t* j = (i + 1 < n)
        ? static_cast<const uint8_t*>(std::memchr(base + i + 1, ']', n - (i + 1)))
        : nullptr;
    if (j && (!nl || j < nl)) {
      const size_t cstart = i + 1;
      const size_t clen = (size_t)(j - base) - cstart;
      if (std::memchr(base + cstart, '[', clen) == nullptr) {
        const uint8_t* pipe = static_cast<const uint8_t*>(
            std::memchr(base + cstart, '|', clen));
        if (pipe) {
          const size_t pidx = (size_t)(pipe - base) - cstart;
          if (pidx > 0 && pidx + 1 < clen) {
            const uint8_t* tgt = base + cstart;
            const size_t tlen = pidx;
            const uint8_t* lab = pipe + 1;
            const size_t llen = clen - pidx - 1;
            if (w3_enc_label3(tgt, tlen, lab, llen, enc)) {
              out.push_back('[');
              out.insert(out.end(), tgt, tgt + tlen);
              out.push_back('|');
              out.insert(out.end(), enc.begin(), enc.end());
              out.push_back(']');
              i = (size_t)(j - base) + 1;
              continue;
            }
          }
        }
      }
    }
    out.push_back(base[i++]);
  }
  return true;
}

static inline bool w3_pipe_encode_ptr(const uint8_t* base, size_t n,
                                      std::vector<uint8_t>& out) {
  return w3_pipe_encode_core(base, n, out, false);
}

static inline bool w3_pipe_decode_ptr(const uint8_t* base, size_t n,
                                      std::vector<uint8_t>& out) {
  out.clear();
  out.reserve(n + (n >> 4) + 4096);
  std::vector<uint8_t> lab;
  size_t i = 0;
  while (i < n) {
    const uint8_t* q = static_cast<const uint8_t*>(
        std::memchr(base + i, '[', n - i));
    if (!q) {
      out.insert(out.end(), base + i, base + n);
      break;
    }
    const size_t br = (size_t)(q - base);
    if (br > i) out.insert(out.end(), base + i, base + br);
    i = br;
    const uint8_t* nl = (i + 1 < n)
        ? static_cast<const uint8_t*>(std::memchr(base + i + 1, '\n', n - (i + 1)))
        : nullptr;
    const uint8_t* j = (i + 1 < n)
        ? static_cast<const uint8_t*>(std::memchr(base + i + 1, ']', n - (i + 1)))
        : nullptr;
    if (j && (!nl || j < nl)) {
      const size_t cstart = i + 1;
      const size_t clen = (size_t)(j - base) - cstart;
      if (std::memchr(base + cstart, '[', clen) == nullptr) {
        const uint8_t* pipe = static_cast<const uint8_t*>(
            std::memchr(base + cstart, '|', clen));
        if (pipe) {
          const size_t pidx = (size_t)(pipe - base) - cstart;
          if (pidx > 0 && pidx + 1 < clen && w3_pipe_marker(pipe[1])) {
            const uint8_t* tgt = base + cstart;
            const size_t tlen = pidx;
            const uint8_t* rest = pipe + 1;
            const size_t rlen = clen - pidx - 1;
            if (w3_dec_label3(tgt, tlen, rest, rlen, lab)) {
              out.push_back('[');
              out.insert(out.end(), tgt, tgt + tlen);
              out.push_back('|');
              out.insert(out.end(), lab.begin(), lab.end());
              out.push_back(']');
              i = (size_t)(j - base) + 1;
              continue;
            }
          }
        }
      }
    }
    out.push_back(base[i++]);
  }
  return true;
}

struct W3Line {
  size_t off;
  size_t len;
};

static inline bool w3_split_lines(const std::vector<uint8_t>& d, size_t start,
                                  std::vector<W3Line>& lines, bool& trail) {
  lines.clear();
  const size_t n = d.size();
  if (start > n) return false;
  trail = (n > start && d[n - 1] == '\n');
  const size_t content_end = trail ? n - 1 : n;
  size_t pos = start;
  while (true) {
    const uint8_t* base = d.data();
    const uint8_t* nl = (pos < content_end)
        ? static_cast<const uint8_t*>(std::memchr(base + pos, '\n', content_end - pos))
        : nullptr;
    if (nl) {
      const size_t end = (size_t)(nl - base);
      lines.push_back(W3Line{pos, end - pos});
      pos = end + 1;
    } else {
      lines.push_back(W3Line{pos, content_end - pos});
      break;
    }
  }
  return true;
}

static inline bool w3_header_encode(const std::vector<uint8_t>& in,
                                    std::vector<uint8_t>& out) {
  if (in.size() < 13 || std::memcmp(in.data(), "W2H2", 4) != 0) return false;
  const uint8_t flags = in[4];
  size_t p = 5;
  uint64_t orig_len = 0;
  if (!w2_get_le64(in, p, orig_len)) return false;
  if (std::memchr(in.data() + 13, kW3MarkAPrev, in.size() - 13) != nullptr) return false;
  if (std::memchr(in.data() + 13, kW3MarkPPrev, in.size() - 13) != nullptr) return false;
  std::vector<W3Line> lines;
  bool trail = false;
  if (!w3_split_lines(in, 13, lines, trail)) return false;
  size_t split_idx = lines.size();
  for (size_t i = 3; i < lines.size(); ++i) {
    const uint8_t* lp = in.data() + lines[i].off;
    const size_t ll = lines[i].len;
    const uint8_t* tab = static_cast<const uint8_t*>(std::memchr(lp, '\t', ll));
    const size_t f0 = tab ? (size_t)(tab - lp) : ll;
    if (std::memchr(lp, ':', f0) != nullptr) { split_idx = i; break; }
  }
  if (split_idx == lines.size()) return false;
  out.clear();
  out.reserve(in.size() + 16);
  out.insert(out.end(), {'W', '3', 'H', '3'});
  out.push_back(flags);
  w2_put_le64(out, orig_len);
  bool prev_name_set = false, prev_p_set = false;
  std::vector<uint8_t> prev_name, prev_p;
  for (size_t idx = 0; idx < lines.size(); ++idx) {
    const uint8_t* lp = in.data() + lines[idx].off;
    const size_t ll = lines[idx].len;
    if (idx < split_idx) {
      out.insert(out.end(), lp, lp + ll);
    } else {
      const uint8_t* tab1 = static_cast<const uint8_t*>(std::memchr(lp, '\t', ll));
      if (!tab1) return false;
      const size_t f0_end = (size_t)(tab1 - lp);
      const uint8_t* colon = static_cast<const uint8_t*>(std::memchr(lp, ':', f0_end));
      if (!colon) return false;
      const size_t colon_off = (size_t)(colon - lp);
      if (prev_p_set && colon_off == prev_p.size() &&
          (colon_off == 0 || std::memcmp(lp, prev_p.data(), colon_off) == 0)) {
        out.push_back(kW3MarkPPrev);
      } else {
        out.insert(out.end(), lp, lp + colon_off);
        prev_p.assign(lp, lp + colon_off);
        prev_p_set = true;
      }
      out.insert(out.end(), lp + colon_off, lp + f0_end);
      out.push_back('\t');
      const uint8_t* f1_start = tab1 + 1;
      const uint8_t* tab2 = static_cast<const uint8_t*>(
          std::memchr(f1_start, '\t', (size_t)((lp + ll) - f1_start)));
      const size_t f1_end = tab2 ? (size_t)(tab2 - lp) : ll;
      const size_t f1_len = f1_end - f0_end - 1;
      if (prev_name_set && f1_len == prev_name.size() &&
          (f1_len == 0 || std::memcmp(f1_start, prev_name.data(), f1_len) == 0)) {
        out.push_back(kW3MarkAPrev);
      } else {
        out.insert(out.end(), f1_start, f1_start + f1_len);
        prev_name.assign(f1_start, f1_start + f1_len);
        prev_name_set = true;
      }
      if (tab2) out.insert(out.end(), lp + f1_end, lp + ll);
    }
    if (idx + 1 < lines.size() || trail) out.push_back('\n');
  }
  return true;
}

static inline bool w3_header_decode(const std::vector<uint8_t>& in,
                                    std::vector<uint8_t>& out) {
  if (in.size() < 13 || std::memcmp(in.data(), "W3H3", 4) != 0) return false;
  const uint8_t flags = in[4];
  size_t p = 5;
  uint64_t orig_len = 0;
  if (!w2_get_le64(in, p, orig_len)) return false;
  std::vector<W3Line> lines;
  bool trail = false;
  if (!w3_split_lines(in, 13, lines, trail)) return false;
  size_t split_idx = lines.size();
  for (size_t i = 3; i < lines.size(); ++i) {
    const uint8_t* lp = in.data() + lines[i].off;
    const size_t ll = lines[i].len;
    const uint8_t* tab = static_cast<const uint8_t*>(std::memchr(lp, '\t', ll));
    const size_t f0 = tab ? (size_t)(tab - lp) : ll;
    if (std::memchr(lp, ':', f0) != nullptr) { split_idx = i; break; }
  }
  if (split_idx == lines.size()) return false;
  out.clear();
  out.reserve(in.size() + 16);
  out.insert(out.end(), {'W', '2', 'H', '2'});
  out.push_back(flags);
  w2_put_le64(out, orig_len);
  bool prev_name_set = false, prev_p_set = false;
  std::vector<uint8_t> prev_name, prev_p;
  for (size_t idx = 0; idx < lines.size(); ++idx) {
    const uint8_t* lp = in.data() + lines[idx].off;
    const size_t ll = lines[idx].len;
    if (idx < split_idx) {
      out.insert(out.end(), lp, lp + ll);
    } else {
      const uint8_t* tab1 = static_cast<const uint8_t*>(std::memchr(lp, '\t', ll));
      if (!tab1) return false;
      const size_t f0_end = (size_t)(tab1 - lp);
      const uint8_t* colon = static_cast<const uint8_t*>(std::memchr(lp, ':', f0_end));
      if (!colon) return false;
      const size_t colon_off = (size_t)(colon - lp);
      if (colon_off == 1 && lp[0] == kW3MarkPPrev) {
        if (!prev_p_set) return false;
        out.insert(out.end(), prev_p.begin(), prev_p.end());
      } else {
        out.insert(out.end(), lp, lp + colon_off);
        prev_p.assign(lp, lp + colon_off);
        prev_p_set = true;
      }
      out.insert(out.end(), lp + colon_off, lp + f0_end);
      out.push_back('\t');
      const uint8_t* f1_start = tab1 + 1;
      const uint8_t* tab2 = static_cast<const uint8_t*>(
          std::memchr(f1_start, '\t', (size_t)((lp + ll) - f1_start)));
      const size_t f1_end = tab2 ? (size_t)(tab2 - lp) : ll;
      const size_t f1_len = f1_end - f0_end - 1;
      if (f1_len == 1 && f1_start[0] == kW3MarkAPrev) {
        if (!prev_name_set) return false;
        out.insert(out.end(), prev_name.begin(), prev_name.end());
      } else {
        out.insert(out.end(), f1_start, f1_start + f1_len);
        prev_name.assign(f1_start, f1_start + f1_len);
        prev_name_set = true;
      }
      if (tab2) out.insert(out.end(), lp + f1_end, lp + ll);
    }
    if (idx + 1 < lines.size() || trail) out.push_back('\n');
  }
  return true;
}

struct W3Target {
  size_t lb_off;
  size_t tgt_len;
  size_t bare_len;
  bool use_bare;
};

static inline bool w3_find_target(const uint8_t* l2, size_t n, W3Target& t) {
  const uint8_t* lb = static_cast<const uint8_t*>(std::memchr(l2, '[', n));
  if (!lb) return false;
  const size_t lb_off = (size_t)(lb - l2);
  if (lb_off > 2) return false;
  for (size_t i = 0; i < lb_off; ++i) {
    const uint8_t c = l2[i];
    if (c != ' ' && c != 'r' && c != 'R') return false;
  }
  const uint8_t* rb = (lb_off + 1 < n)
      ? static_cast<const uint8_t*>(std::memchr(lb + 1, ']', n - (lb_off + 1)))
      : nullptr;
  if (!rb) return false;
  const size_t rb_off = (size_t)(rb - l2);
  if (rb_off < lb_off + 3) return false;
  for (size_t q = lb_off; q <= rb_off; ++q) {
    const uint8_t c = l2[q];
    if (c == 0 || c == 0x0f || c == 0x0e || c == 0x1a || c == 0x1b || c == 0x1c)
      return false;
  }
  t.lb_off = lb_off;
  t.tgt_len = rb_off - lb_off + 1;
  t.bare_len = t.tgt_len - 2;
  t.use_bare = t.bare_len >= 4;
  if (t.use_bare) {
    for (size_t q = lb_off + 1; q < rb_off; ++q) {
      const uint8_t c = l2[q];
      if (c < 32 || c >= 127) { t.use_bare = false; break; }
    }
  }
  return true;
}

static inline bool w3_page_redir_enc(const uint8_t* p, size_t n, size_t page_idx,
                                     bool& have_prev, std::vector<uint8_t>& prev,
                                     std::vector<uint8_t>& out) {
  if (page_idx >= kW3BlockPages) {
    out.insert(out.end(), p, p + n);
    have_prev = false;
    prev.clear();
    return true;
  }
  const uint8_t* nl = n ? static_cast<const uint8_t*>(std::memchr(p, '\n', n)) : nullptr;
  if (!nl) {
    out.insert(out.end(), p, p + n);
    have_prev = false;
    prev.clear();
    return true;
  }
  const size_t nl_off = (size_t)(nl - p);
  const uint8_t* p2 = p + nl_off + 1;
  const size_t rem = n - (nl_off + 1);
  const uint8_t* nl2 = rem
      ? static_cast<const uint8_t*>(std::memchr(p2, '\n', rem)) : nullptr;
  const size_t line2_len = nl2 ? (size_t)(nl2 - p2) : rem;
  W3Target t;
  if (!w3_find_target(p2, line2_len, t)) {
    out.insert(out.end(), p, p + n);
    have_prev = false;
    prev.clear();
    return true;
  }
  const uint8_t* tgt = p2 + t.lb_off;
  const uint8_t* bare = tgt + 1;
  const size_t head_end = nl2 ? (nl_off + 1 + line2_len + 1) : n;
  const bool same = have_prev && prev.size() == t.tgt_len &&
      (t.tgt_len == 0 || std::memcmp(prev.data(), tgt, t.tgt_len) == 0);
  if (same) {
    out.insert(out.end(), p, p + nl_off + 1);
    out.insert(out.end(), p2, p2 + t.lb_off);
    out.push_back(kW3MarkTPrev);
    out.insert(out.end(), p2 + t.lb_off + t.tgt_len, p2 + line2_len);
    if (nl2) out.push_back('\n');
  } else {
    out.insert(out.end(), p, p + head_end);
  }
  size_t i = head_end;
  {
    size_t nz = n, nt = n, nb = n;
    auto refresh_one = [&](size_t pos, int which) {
      if (which == 0) {
        const uint8_t* q = pos < n ? static_cast<const uint8_t*>(std::memchr(p + pos, 0, n - pos)) : nullptr;
        nz = q ? (size_t)(q - p) : n;
      } else if (which == 1) {
        const uint8_t* q = pos < n ? w2_find_bytes(p + pos, n - pos, tgt, t.tgt_len) : nullptr;
        nt = q ? (size_t)(q - p) : n;
      } else {
        const uint8_t* q = (pos < n && t.use_bare) ? w2_find_bytes(p + pos, n - pos, bare, t.bare_len) : nullptr;
        nb = q ? (size_t)(q - p) : n;
      }
    };
    refresh_one(i, 0); refresh_one(i, 1); refresh_one(i, 2);
    while (i < n) {
      if (nz < i) refresh_one(i, 0);
      if (nt < i) refresh_one(i, 1);
      if (nb < i) refresh_one(i, 2);
      size_t next = nz;
      if (nt < next) next = nt;
      if (nb < next) next = nb;
      if (next > i) out.insert(out.end(), p + i, p + next);
      if (next >= n) break;
      i = next;
      if (nz == i) {
        out.push_back(0);
        out.push_back(i + 1 < n ? p[i + 1] : 0);
        i += 2;
      } else if (nt == i) {
        out.push_back(kW3MarkBr);
        i += t.tgt_len;
      } else {
        out.push_back(kW3MarkBare);
        i += t.bare_len;
      }
    }
  }
  prev.assign(tgt, tgt + t.tgt_len);
  have_prev = true;
  return true;
}

static inline bool w3_page_redir_dec(const uint8_t* p, size_t n, size_t page_idx,
                                     bool& have_prev, std::vector<uint8_t>& prev,
                                     std::vector<uint8_t>& out) {
  if (page_idx >= kW3BlockPages) {
    out.insert(out.end(), p, p + n);
    have_prev = false;
    prev.clear();
    return true;
  }
  const uint8_t* nl = n ? static_cast<const uint8_t*>(std::memchr(p, '\n', n)) : nullptr;
  if (!nl) {
    out.insert(out.end(), p, p + n);
    have_prev = false;
    prev.clear();
    return true;
  }
  size_t nl_off = (size_t)(nl - p);
  const uint8_t* p2 = p + nl_off + 1;
  size_t rem = n - (nl_off + 1);
  const uint8_t* nl2 = rem
      ? static_cast<const uint8_t*>(std::memchr(p2, '\n', rem)) : nullptr;
  size_t line2_len = nl2 ? (size_t)(nl2 - p2) : rem;
  const uint8_t* curp = p;
  size_t curn = n;
  std::vector<uint8_t> pmod;
  const uint8_t* mk = line2_len
      ? static_cast<const uint8_t*>(std::memchr(p2, kW3MarkTPrev, line2_len))
      : nullptr;
  if (mk) {
    if (!have_prev) return false;
    const size_t pos = (size_t)(mk - p2);
    const size_t old_head_end = nl2 ? (nl_off + 1 + line2_len + 1) : n;
    pmod.clear();
    pmod.reserve(n + prev.size());
    pmod.insert(pmod.end(), p, p + nl_off + 1);
    pmod.insert(pmod.end(), p2, p2 + pos);
    pmod.insert(pmod.end(), prev.begin(), prev.end());
    pmod.insert(pmod.end(), p2 + pos + 1, p2 + line2_len);
    if (nl2) pmod.push_back('\n');
    pmod.insert(pmod.end(), p + old_head_end, p + n);
    curp = pmod.data();
    curn = pmod.size();
    p2 = curp + nl_off + 1;
    rem = curn - (nl_off + 1);
    nl2 = rem ? static_cast<const uint8_t*>(std::memchr(p2, '\n', rem)) : nullptr;
    line2_len = nl2 ? (size_t)(nl2 - p2) : rem;
  }
  W3Target t;
  if (!w3_find_target(p2, line2_len, t)) {
    out.insert(out.end(), curp, curp + curn);
    have_prev = false;
    prev.clear();
    return true;
  }
  const uint8_t* tgt = p2 + t.lb_off;
  const uint8_t* bare = tgt + 1;
  const size_t head_end = nl2 ? (nl_off + 1 + line2_len + 1) : curn;
  out.insert(out.end(), curp, curp + head_end);
  size_t i = head_end;
  {
    size_t nz = curn, nb = curn, nba = curn;
    auto refresh_one = [&](size_t pos, int which) {
      if (which == 0) {
        const uint8_t* q = pos < curn ? static_cast<const uint8_t*>(std::memchr(curp + pos, 0, curn - pos)) : nullptr;
        nz = q ? (size_t)(q - curp) : curn;
      } else if (which == 1) {
        const uint8_t* q = pos < curn ? static_cast<const uint8_t*>(std::memchr(curp + pos, kW3MarkBr, curn - pos)) : nullptr;
        nb = q ? (size_t)(q - curp) : curn;
      } else {
        const uint8_t* q = (pos < curn && t.use_bare) ? static_cast<const uint8_t*>(std::memchr(curp + pos, kW3MarkBare, curn - pos)) : nullptr;
        nba = q ? (size_t)(q - curp) : curn;
      }
    };
    refresh_one(i, 0); refresh_one(i, 1); refresh_one(i, 2);
    while (i < curn) {
      if (nz < i) refresh_one(i, 0);
      if (nb < i) refresh_one(i, 1);
      if (nba < i) refresh_one(i, 2);
      size_t next = nz;
      if (nb < next) next = nb;
      if (nba < next) next = nba;
      if (next > i) out.insert(out.end(), curp + i, curp + next);
      if (next >= curn) break;
      i = next;
      if (nz == i) {
        out.push_back(0);
        out.push_back(i + 1 < curn ? curp[i + 1] : 0);
        i += 2;
      } else if (nb == i) {
        out.insert(out.end(), tgt, tgt + t.tgt_len);
        ++i;
      } else {
        out.insert(out.end(), bare, bare + t.bare_len);
        ++i;
      }
    }
  }
  prev.assign(tgt, tgt + t.tgt_len);
  have_prev = true;
  return true;
}

static inline bool w3_redir_body_transform_core(const uint8_t* base, size_t n,
                                                std::vector<uint8_t>& out,
                                                bool decode, bool append) {
  if (!append) {
    out.clear();
    out.reserve(n + (decode ? (n >> 4) + 4096 : 0));
  }
  size_t pos = 0;
  size_t page_idx = 0;
  bool have_prev = false;
  std::vector<uint8_t> prev;
  while (true) {
    const uint8_t* hit = (pos < n)
        ? w2_find_page_end(base, pos, n) : nullptr;
    const size_t seg_len = hit
        ? (size_t)((hit - base) - pos) : (n - pos);
    if (decode) {
      if (!w3_page_redir_dec(base + pos, seg_len, page_idx,
                             have_prev, prev, out)) return false;
    } else {
      if (!w3_page_redir_enc(base + pos, seg_len, page_idx,
                             have_prev, prev, out)) return false;
    }
    if (!hit) break;
    out.insert(out.end(), kPageEnd, kPageEnd + kPageEndLen);
    pos += seg_len + kPageEndLen;
    ++page_idx;
  }
  return true;
}

static inline bool w3_redir_body_transform(const uint8_t* base, size_t n,
                                           std::vector<uint8_t>& out, bool decode) {
  return w3_redir_body_transform_core(base, n, out, decode, false);
}

static inline bool wave3_ready_post_encode(const std::vector<uint8_t>& w2,
                                           std::vector<uint8_t>& out) {
  if (w2.size() < 16 || std::memcmp(w2.data(), "W2HS", 4) != 0) return false;
  size_t p = 4;
  uint64_t hlen = 0;
  uint32_t elen = 0;
  if (!w2_get_le64(w2, p, hlen) || !w2_get_le32(w2, p, elen)) return false;
  if (p != 16 || (size_t)elen > w2.size() - 16) return false;
  std::vector<uint8_t> e(w2.begin() + 16, w2.begin() + 16 + elen);
  std::vector<uint8_t> e3;
  if (!w3_header_encode(e, e3)) return false;
  const uint8_t* restp = w2.data() + 16 + elen;
  const size_t restn = w2.size() - 16 - elen;
  std::vector<uint8_t> body1;
  if (!w3_redir_body_transform(restp, restn, body1, false)) return false;
  out.clear();
  out.reserve(16 + e3.size() + body1.size());
  out.insert(out.end(), {'W', '3', 'H', 'S'});
  w2_put_le64(out, hlen);
  w2_put_le32(out, (uint32_t)e3.size());
  out.insert(out.end(), e3.begin(), e3.end());
  if (!w3_pipe_encode_core(body1.data(), body1.size(), out, true)) return false;
  return true;
}

static inline bool wave3_ready_post_encode_reuse(std::vector<uint8_t>& w2,
                                                 std::vector<uint8_t>& out) {
  if (w2.size() < 16 || std::memcmp(w2.data(), "W2HS", 4) != 0) return false;
  size_t p = 4;
  uint64_t hlen = 0;
  uint32_t elen = 0;
  if (!w2_get_le64(w2, p, hlen) || !w2_get_le32(w2, p, elen)) return false;
  if (p != 16 || (size_t)elen > w2.size() - 16) return false;
  std::vector<uint8_t> e(w2.begin() + 16, w2.begin() + 16 + elen);
  std::vector<uint8_t> e3;
  if (!w3_header_encode(e, e3)) return false;
  const uint8_t* restp = w2.data() + 16 + elen;
  const size_t restn = w2.size() - 16 - elen;
  std::vector<uint8_t> body1;
  if (!w3_redir_body_transform(restp, restn, body1, false)) return false;
  w2.clear();
  w2.reserve(16 + e3.size() + body1.size());
  w2.insert(w2.end(), {'W', '3', 'H', 'S'});
  w2_put_le64(w2, hlen);
  w2_put_le32(w2, (uint32_t)e3.size());
  w2.insert(w2.end(), e3.begin(), e3.end());
  if (!w3_pipe_encode_core(body1.data(), body1.size(), w2, true)) return false;
  out.swap(w2);
  return true;
}

static inline bool wave3_ready_post_decode(const std::vector<uint8_t>& in,
                                           std::vector<uint8_t>& out) {
  if (in.size() < 16 || std::memcmp(in.data(), "W3HS", 4) != 0) return false;
  size_t p = 4;
  uint64_t hlen = 0;
  uint32_t elen = 0;
  if (!w2_get_le64(in, p, hlen) || !w2_get_le32(in, p, elen)) return false;
  if (p != 16 || (size_t)elen > in.size() - 16) return false;
  std::vector<uint8_t> e3(in.begin() + 16, in.begin() + 16 + elen);
  const uint8_t* body = in.data() + 16 + elen;
  const size_t bodyn = in.size() - 16 - elen;
  std::vector<uint8_t> body1, e2;
  if (!w3_pipe_decode_ptr(body, bodyn, body1)) return false;
  if (!w3_header_decode(e3, e2)) return false;
  out.clear();
  out.reserve(16 + e2.size() + body1.size() + (body1.size() >> 6) + 4096);
  out.insert(out.end(), {'W', '2', 'H', 'S'});
  w2_put_le64(out, hlen);
  w2_put_le32(out, (uint32_t)e2.size());
  out.insert(out.end(), e2.begin(), e2.end());
  if (!w3_redir_body_transform_core(body1.data(), body1.size(), out, true, true)) return false;
  return true;
}

static inline bool wave3_ready_encode(const std::vector<uint8_t>& ready,
                                      std::vector<uint8_t>& out,
                                      bool use_titledup = true,
                                      bool use_redirdup = true) {
  std::vector<uint8_t> w2, w3;
  if (!wave2_ready_encode(ready, w2, use_titledup, use_redirdup)) return false;
  if (!wave3_ready_post_encode_reuse(w2, w3)) return false;
  out.swap(w3);
  return true;
}

static inline bool wave3_ready_decode(const std::vector<uint8_t>& in,
                                      std::vector<uint8_t>& out,
                                      bool use_titledup = true,
                                      bool use_redirdup = true) {
  std::vector<uint8_t> w2, raw;
  if (!wave3_ready_post_decode(in, w2)) return false;
  if (!wave2_ready_decode_reuse(w2, raw, use_titledup, use_redirdup)) return false;
  out.swap(raw);
  return true;
}

// ===================== wave4 transforms (NEI5) =====================
// W3H3 -> W4H1 revision-ID interpolation residual on header part-A revids.
// Mirrors preproc4/src/w4_hdr_revid_codec.py exactly.

static inline int64_t w4_floor_div(int64_t num, int64_t den) {
  // den > 0
  if (num >= 0) return num / den;
  return -(((-num) + den - 1) / den);
}

struct W4RevidForecast {
  std::map<int64_t, int64_t> rv;
  bool get(int64_t p, int64_t& out) const {
    std::map<int64_t, int64_t>::const_iterator it2 = rv.lower_bound(p);
    const bool h2 = it2 != rv.end();
    int64_t q2 = 0, r2 = 0;
    if (h2) { q2 = it2->first; r2 = it2->second; }
    const bool h1 = it2 != rv.begin();
    int64_t q1 = 0, r1 = 0;
    if (h1) {
      std::map<int64_t, int64_t>::const_iterator it1 = it2;
      --it1;
      q1 = it1->first; r1 = it1->second;
    }
    if (h1 && h2) {
      const int64_t den = q2 - q1;
      if (den <= 0) return false;
      const int64_t num = (p - q1) * (r2 - r1);
      out = r1 + w4_floor_div(num, den);
    } else if (h1) {
      out = r1 + (p - q1);
    } else if (h2) {
      out = r2 - (q2 - p);
    } else {
      out = 15898943LL;
    }
    return true;
  }
  void put(int64_t p, int64_t r) { rv[p] = r; }
};

static inline bool w4_header_encode(const std::vector<uint8_t>& in,
                                    std::vector<uint8_t>& out) {
  if (in.size() < 13 || std::memcmp(in.data(), "W3H3", 4) != 0) return false;
  std::vector<W3Line> lines;
  bool trail = false;
  if (!w3_split_lines(in, 13, lines, trail)) return false;
  if (lines.size() < 4) return false;
  size_t split_idx = lines.size();
  for (size_t i = 3; i < lines.size(); ++i) {
    const uint8_t* lp = in.data() + lines[i].off;
    const size_t ll = lines[i].len;
    const uint8_t* tab = static_cast<const uint8_t*>(std::memchr(lp, '\t', ll));
    const size_t f0 = tab ? (size_t)(tab - lp) : ll;
    if (std::memchr(lp, ':', f0) != nullptr) { split_idx = i; break; }
  }
  if (split_idx == lines.size()) return false;
  out.clear();
  out.reserve(in.size() + 16);
  out.insert(out.end(), {'W', '4', 'H', '1'});
  out.insert(out.end(), in.begin() + 4, in.begin() + 13);
  W4RevidForecast fc;
  int64_t pid = 0;
  for (size_t idx = 0; idx < lines.size(); ++idx) {
    const uint8_t* lp = in.data() + lines[idx].off;
    const size_t ll = lines[idx].len;
    if (idx >= 3 && idx < split_idx) {
      const uint8_t* tab1 = static_cast<const uint8_t*>(std::memchr(lp, '\t', ll));
      if (!tab1) return false;
      const size_t f0_len = (size_t)(tab1 - lp);
      int64_t dp = 0;
      if (!w2_parse_int64(lp, f0_len, dp)) return false;
      if (__builtin_add_overflow(pid, dp, &pid)) return false;
      const uint8_t* f1 = tab1 + 1;
      const uint8_t* tab2 = static_cast<const uint8_t*>(
          std::memchr(f1, '\t', (size_t)((lp + ll) - f1)));
      const size_t f1_len = tab2 ? (size_t)(tab2 - f1) : (size_t)((lp + ll) - f1);
      int64_t rv = 0;
      if (!w2_parse_int64(f1, f1_len, rv)) return false;
      out.insert(out.end(), lp, tab1 + 1);
      if (rv > 0 && rv < 17000000LL) {
        int64_t f = 0;
        if (!fc.get(pid, f)) return false;
        const int64_t res = rv - f;
        if (res == 0) {
          out.push_back('+');
        } else if (res > 0) {
          out.push_back('+');
          w2_append_decimal(out, res);
        } else {
          out.push_back('-');
          w2_append_decimal(out, -res);
        }
        fc.put(pid, rv);
      } else {
        out.insert(out.end(), f1, f1 + f1_len);
      }
      if (tab2) out.insert(out.end(), tab2, lp + ll);
    } else {
      out.insert(out.end(), lp, lp + ll);
    }
    if (idx + 1 < lines.size() || trail) out.push_back('\n');
  }
  return true;
}

static inline bool w4_header_decode(const std::vector<uint8_t>& in,
                                    std::vector<uint8_t>& out) {
  if (in.size() < 13 || std::memcmp(in.data(), "W4H1", 4) != 0) return false;
  std::vector<W3Line> lines;
  bool trail = false;
  if (!w3_split_lines(in, 13, lines, trail)) return false;
  if (lines.size() < 4) return false;
  size_t split_idx = lines.size();
  for (size_t i = 3; i < lines.size(); ++i) {
    const uint8_t* lp = in.data() + lines[i].off;
    const size_t ll = lines[i].len;
    const uint8_t* tab = static_cast<const uint8_t*>(std::memchr(lp, '\t', ll));
    const size_t f0 = tab ? (size_t)(tab - lp) : ll;
    if (std::memchr(lp, ':', f0) != nullptr) { split_idx = i; break; }
  }
  if (split_idx == lines.size()) return false;
  out.clear();
  out.reserve(in.size() + 16);
  out.insert(out.end(), {'W', '3', 'H', '3'});
  out.insert(out.end(), in.begin() + 4, in.begin() + 13);
  W4RevidForecast fc;
  int64_t pid = 0;
  for (size_t idx = 0; idx < lines.size(); ++idx) {
    const uint8_t* lp = in.data() + lines[idx].off;
    const size_t ll = lines[idx].len;
    if (idx >= 3 && idx < split_idx) {
      const uint8_t* tab1 = static_cast<const uint8_t*>(std::memchr(lp, '\t', ll));
      if (!tab1) return false;
      const size_t f0_len = (size_t)(tab1 - lp);
      int64_t dp = 0;
      if (!w2_parse_int64(lp, f0_len, dp)) return false;
      if (__builtin_add_overflow(pid, dp, &pid)) return false;
      const uint8_t* f1 = tab1 + 1;
      const uint8_t* tab2 = static_cast<const uint8_t*>(
          std::memchr(f1, '\t', (size_t)((lp + ll) - f1)));
      const size_t f1_len = tab2 ? (size_t)(tab2 - f1) : (size_t)((lp + ll) - f1);
      if (f1_len == 0) return false;
      out.insert(out.end(), lp, tab1 + 1);
      if (f1[0] == '+' || f1[0] == '-') {
        int64_t res = 0;
        if (f1_len == 1 && f1[0] == '+') {
          res = 0;
        } else if (!w2_parse_int64(f1, f1_len, res)) {
          return false;
        }
        int64_t f = 0;
        if (!fc.get(pid, f)) return false;
        int64_t rv = 0;
        if (__builtin_add_overflow(f, res, &rv)) return false;
        fc.put(pid, rv);
        w2_append_decimal(out, rv);
      } else {
        out.insert(out.end(), f1, f1 + f1_len);
      }
      if (tab2) out.insert(out.end(), tab2, lp + ll);
    } else {
      out.insert(out.end(), lp, lp + ll);
    }
    if (idx + 1 < lines.size() || trail) out.push_back('\n');
  }
  return true;
}

static inline bool wave4_ready_post_encode(const std::vector<uint8_t>& in,
                                           std::vector<uint8_t>& out) {
  if (in.size() < 16 || std::memcmp(in.data(), "W3HS", 4) != 0) return false;
  size_t p = 4;
  uint64_t hlen = 0;
  uint32_t elen = 0;
  if (!w2_get_le64(in, p, hlen) || !w2_get_le32(in, p, elen)) return false;
  if (p != 16 || (size_t)elen > in.size() - 16) return false;
  std::vector<uint8_t> hdr(in.begin() + 16, in.begin() + 16 + (size_t)elen);
  std::vector<uint8_t> hdr2;
  if (hdr.size() >= 4 && std::memcmp(hdr.data(), "W3H3", 4) == 0) {
    if (!w4_header_encode(hdr, hdr2)) return false;
  } else {
    hdr2 = hdr;
  }
  out.clear();
  out.reserve(16 + hdr2.size() + (in.size() - 16 - (size_t)elen));
  out.insert(out.end(), {'W', '4', 'H', 'S'});
  w2_put_le64(out, hlen);
  w2_put_le32(out, (uint32_t)hdr2.size());
  out.insert(out.end(), hdr2.begin(), hdr2.end());
  out.insert(out.end(), in.begin() + 16 + (size_t)elen, in.end());
  return true;
}

static inline bool wave4_ready_post_decode(const std::vector<uint8_t>& in,
                                           std::vector<uint8_t>& out) {
  if (in.size() < 16 || std::memcmp(in.data(), "W4HS", 4) != 0) return false;
  size_t p = 4;
  uint64_t hlen = 0;
  uint32_t elen = 0;
  if (!w2_get_le64(in, p, hlen) || !w2_get_le32(in, p, elen)) return false;
  if (p != 16 || (size_t)elen > in.size() - 16) return false;
  std::vector<uint8_t> hdr(in.begin() + 16, in.begin() + 16 + (size_t)elen);
  std::vector<uint8_t> hdr2;
  if (hdr.size() >= 4 && std::memcmp(hdr.data(), "W4H1", 4) == 0) {
    if (!w4_header_decode(hdr, hdr2)) return false;
  } else {
    hdr2 = hdr;
  }
  out.clear();
  out.reserve(16 + hdr2.size() + (in.size() - 16 - (size_t)elen));
  out.insert(out.end(), {'W', '3', 'H', 'S'});
  w2_put_le64(out, hlen);
  w2_put_le32(out, (uint32_t)hdr2.size());
  out.insert(out.end(), hdr2.begin(), hdr2.end());
  out.insert(out.end(), in.begin() + 16 + (size_t)elen, in.end());
  return true;
}

static inline bool wave4_ready_encode(const std::vector<uint8_t>& ready,
                                      std::vector<uint8_t>& out,
                                      bool use_titledup = true,
                                      bool use_redirdup = true) {
  std::vector<uint8_t> w3, w4;
  if (!wave3_ready_encode(ready, w3, use_titledup, use_redirdup)) return false;
  if (!wave4_ready_post_encode(w3, w4)) return false;
  out.swap(w4);
  return true;
}

static inline bool wave4_ready_decode(const std::vector<uint8_t>& in,
                                      std::vector<uint8_t>& out,
                                      bool use_titledup = true,
                                      bool use_redirdup = true) {
  std::vector<uint8_t> w3, raw;
  if (!wave4_ready_post_decode(in, w3)) return false;
  if (!wave3_ready_decode(w3, raw, use_titledup, use_redirdup)) return false;
  out.swap(raw);
  return true;
}

// ===================== wave5 extended title echo (NEI6) =====================
// Mirrors agent_model_arch/ext_title_echo.py byte-for-byte:
// page split on "  </page>\n"; exact/lowercase/space->underscore/lowercase-underscore
// title markers with single-byte markers 0x06/0x08/0x0c/0x0d and escape 0x1f.
// Streaming/no-allocation implementation: patterns are prepared on the stack
// once per page; body bytes are scanned directly into the output vector.

static constexpr uint8_t kExtTitleEsc = 0x1F;
static constexpr uint8_t kExtTitleMark0 = 0x06;
static constexpr uint8_t kExtTitleMark1 = 0x08;
static constexpr uint8_t kExtTitleMark2 = 0x0C;
static constexpr uint8_t kExtTitleMark3 = 0x0D;

static inline bool ext_title_is_reserved(uint8_t c) {
  return c == kExtTitleEsc || c == kExtTitleMark0 || c == kExtTitleMark1 ||
         c == kExtTitleMark2 || c == kExtTitleMark3;
}

static inline bool ext_title_valid(const uint8_t* p, size_t n) {
  if (n < 3 || n > 255) return false;
  for (size_t i = 0; i < n; ++i) {
    const uint8_t c = p[i];
    if (c < 32 || c >= 127 || c == '<' || c == '>') return false;
  }
  return true;
}

// Build up to four title variants in the same order as ext_title_echo.py:
// exact, lowercase, spaces->underscores, lowercase+spaces->underscores;
// duplicates are skipped; all variants have the title length so Python's
// stable length sort preserves this order.
static inline void ext_title_build_variants(const uint8_t* T, size_t n,
                                            uint8_t pats[4][256],
                                            uint8_t codes[4], int& np) {
  np = 0;
  uint8_t low[256], usc[256], low_usc[256];
  for (size_t i = 0; i < n; ++i) {
    const uint8_t c = T[i];
    const uint8_t lc = (c >= 'A' && c <= 'Z') ? static_cast<uint8_t>(c + 32) : c;
    low[i] = lc;
    usc[i] = (c == ' ') ? static_cast<uint8_t>('_') : c;
    low_usc[i] = (lc == ' ') ? static_cast<uint8_t>('_') : lc;
  }
  auto add = [&](uint8_t code, const uint8_t* v) {
    for (int k = 0; k < np; ++k)
      if (std::memcmp(pats[k], v, n) == 0) return;
    std::memcpy(pats[np], v, n);
    codes[np] = code;
    ++np;
  };
  add(kExtTitleMark0, T);
  add(kExtTitleMark1, low);
  add(kExtTitleMark2, usc);
  add(kExtTitleMark3, low_usc);
}

static inline void ext_title_echo_encode_part(const uint8_t* part, size_t n,
                                              std::vector<uint8_t>& out) {
  const uint8_t* nl = static_cast<const uint8_t*>(std::memchr(part, '\n', n));
  if (!nl || nl == part) {
    out.insert(out.end(), part, part + n);
    return;
  }
  const size_t tl = static_cast<size_t>(nl - part);
  if (!ext_title_valid(part, tl)) {
    out.insert(out.end(), part, part + n);
    return;
  }
  out.insert(out.end(), part, nl + 1);
  const size_t bstart = tl + 1;
  if (bstart >= n) return;
  const uint8_t* body = part + bstart;
  const size_t bn = n - bstart;
  uint8_t pats[4][256];
  uint8_t codes[4];
  int np = 0;
  ext_title_build_variants(part, tl, pats, codes, np);
  size_t i = 0, run = 0;
  while (i < bn) {
    const uint8_t c = body[i];
    if (ext_title_is_reserved(c)) {
      if (i > run) out.insert(out.end(), body + run, body + i);
      out.push_back(kExtTitleEsc);
      out.push_back(c);
      ++i;
      run = i;
      continue;
    }
    bool hit = false;
    if (i + tl <= bn) {
      for (int k = 0; k < np; ++k) {
        if (c == pats[k][0] && std::memcmp(body + i, pats[k], tl) == 0) {
          if (i > run) out.insert(out.end(), body + run, body + i);
          out.push_back(codes[k]);
          i += tl;
          run = i;
          hit = true;
          break;
        }
      }
    }
    if (!hit) ++i;
  }
  if (bn > run) out.insert(out.end(), body + run, body + bn);
}

static inline void ext_title_echo_decode_part(const uint8_t* part, size_t n,
                                              std::vector<uint8_t>& out) {
  const uint8_t* nl = static_cast<const uint8_t*>(std::memchr(part, '\n', n));
  if (!nl || nl == part) {
    out.insert(out.end(), part, part + n);
    return;
  }
  const size_t tl = static_cast<size_t>(nl - part);
  if (!ext_title_valid(part, tl)) {
    out.insert(out.end(), part, part + n);
    return;
  }
  out.insert(out.end(), part, nl + 1);
  const size_t bstart = tl + 1;
  if (bstart >= n) return;
  const uint8_t* body = part + bstart;
  const size_t bn = n - bstart;
  uint8_t pats[4][256];
  uint8_t codes[4];
  int np = 0;
  ext_title_build_variants(part, tl, pats, codes, np);
  const uint8_t* p06 = nullptr;
  const uint8_t* p08 = nullptr;
  const uint8_t* p0c = nullptr;
  const uint8_t* p0d = nullptr;
  for (int k = 0; k < np; ++k) {
    if (codes[k] == kExtTitleMark0) p06 = pats[k];
    else if (codes[k] == kExtTitleMark1) p08 = pats[k];
    else if (codes[k] == kExtTitleMark2) p0c = pats[k];
    else if (codes[k] == kExtTitleMark3) p0d = pats[k];
  }
  const bool has_esc = std::memchr(body, kExtTitleEsc, bn) != nullptr;
  size_t i = 0, run = 0;
  if (!has_esc) {
    while (i < bn) {
      const uint8_t c = body[i];
      const uint8_t* rep = nullptr;
      if (c == kExtTitleMark0) rep = p06;
      else if (c == kExtTitleMark1) rep = p08;
      else if (c == kExtTitleMark2) rep = p0c;
      else if (c == kExtTitleMark3) rep = p0d;
      if (rep) {
        if (i > run) out.insert(out.end(), body + run, body + i);
        out.insert(out.end(), rep, rep + tl);
        ++i;
        run = i;
      } else {
        ++i;
      }
    }
    if (bn > run) out.insert(out.end(), body + run, body + bn);
    return;
  }
  while (i < bn) {
    const uint8_t c = body[i];
    if (c == kExtTitleEsc) {
      if (i > run) out.insert(out.end(), body + run, body + i);
      if (i + 1 < bn) out.push_back(body[i + 1]);
      i += 2;
      run = i < bn ? i : bn;
      continue;
    }
    const uint8_t* rep = nullptr;
    if (c == kExtTitleMark0) rep = p06;
    else if (c == kExtTitleMark1) rep = p08;
    else if (c == kExtTitleMark2) rep = p0c;
    else if (c == kExtTitleMark3) rep = p0d;
    if (rep) {
      if (i > run) out.insert(out.end(), body + run, body + i);
      out.insert(out.end(), rep, rep + tl);
      ++i;
      run = i;
    } else {
      ++i;
    }
  }
  if (bn > run) out.insert(out.end(), body + run, body + bn);
}

static inline bool ext_title_has_reserved(const uint8_t* p, size_t n) {
  if (n == 0) return false;
  return std::memchr(p, kExtTitleEsc, n) != nullptr ||
         std::memchr(p, kExtTitleMark0, n) != nullptr ||
         std::memchr(p, kExtTitleMark1, n) != nullptr ||
         std::memchr(p, kExtTitleMark2, n) != nullptr ||
         std::memchr(p, kExtTitleMark3, n) != nullptr;
}

// Fast path for the normal case where the input contains none of the reserved
// bytes. Output is then guaranteed to be no larger than the input (title
// replacements shrink), so it is written directly into a pre-sized buffer.
static inline void ext_title_echo_encode_part_fast(const uint8_t* part, size_t n,
                                                   uint8_t* dst, size_t& op) {
  const uint8_t* nl = static_cast<const uint8_t*>(std::memchr(part, '\n', n));
  if (!nl || nl == part) {
    if (n) std::memcpy(dst + op, part, n);
    op += n;
    return;
  }
  const size_t tl = static_cast<size_t>(nl - part);
  if (!ext_title_valid(part, tl)) {
    std::memcpy(dst + op, part, n);
    op += n;
    return;
  }
  const size_t hdr = tl + 1;
  std::memcpy(dst + op, part, hdr);
  op += hdr;
  if (hdr >= n) return;
  const uint8_t* body = part + hdr;
  const size_t bn = n - hdr;
  uint8_t pats[4][256];
  uint8_t codes[4];
  int np = 0;
  ext_title_build_variants(part, tl, pats, codes, np);
  uint8_t fbs[4];
  int nfb = 0;
  for (int k = 0; k < np; ++k) {
    const uint8_t fb = pats[k][0];
    bool seen = false;
    for (int f = 0; f < nfb; ++f) if (fbs[f] == fb) { seen = true; break; }
    if (!seen) fbs[nfb++] = fb;
  }
  size_t i = 0, run = 0;
  while (i < bn) {
    const uint8_t* best = nullptr;
    for (int f = 0; f < nfb; ++f) {
      const uint8_t* q = static_cast<const uint8_t*>(
          std::memchr(body + i, fbs[f], bn - i));
      if (q && (!best || q < best)) best = q;
    }
    if (!best) break;
    const size_t qpos = static_cast<size_t>(best - body);
    bool hit = false;
    if (qpos + tl <= bn) {
      const uint8_t fc = body[qpos];
      for (int k = 0; k < np; ++k) {
        if (pats[k][0] == fc && std::memcmp(body + qpos, pats[k], tl) == 0) {
          if (qpos > run) {
            std::memcpy(dst + op, body + run, qpos - run);
            op += qpos - run;
          }
          dst[op++] = codes[k];
          i = qpos + tl;
          run = i;
          hit = true;
          break;
        }
      }
    }
    if (!hit) i = qpos + 1;
  }
  if (bn > run) {
    std::memcpy(dst + op, body + run, bn - run);
    op += bn - run;
  }
}

static inline void ext_title_echo_encode(const std::vector<uint8_t>& in,
                                         std::vector<uint8_t>& out) {
  out.clear();
  if (in.empty()) return;
  const uint8_t* base = in.data();
  const size_t n = in.size();
  if (!ext_title_has_reserved(base, n)) {
    out.resize(n);
    uint8_t* dst = out.data();
    size_t op = 0;
    const uint8_t* first = w2_find_page_end(base, 0, n);
    if (!first) {
      std::memcpy(dst, base, n);
      out.resize(n);
      return;
    }
    const size_t pre = static_cast<size_t>(first - base);
    if (pre) { std::memcpy(dst, base, pre); op = pre; }
    const uint8_t* cur = first;
    while (cur) {
      std::memcpy(dst + op, kPageEnd, kPageEndLen);
      op += kPageEndLen;
      const size_t start = static_cast<size_t>(cur - base) + kPageEndLen;
      const uint8_t* next = (start < n) ? w2_find_page_end(base, start, n) : nullptr;
      const size_t end = next ? static_cast<size_t>(next - base) : n;
      ext_title_echo_encode_part_fast(base + start, end - start, dst, op);
      cur = next;
    }
    out.resize(op);
    return;
  }
  out.reserve(in.size() + 1024);
  const uint8_t* first = w2_find_page_end(base, 0, n);
  if (!first) {
    out.insert(out.end(), base, base + n);
    return;
  }
  out.insert(out.end(), base, first);
  const uint8_t* cur = first;
  while (cur) {
    out.insert(out.end(), kPageEnd, kPageEnd + kPageEndLen);
    const size_t start = static_cast<size_t>(cur - base) + kPageEndLen;
    const uint8_t* next = (start < n) ? w2_find_page_end(base, start, n) : nullptr;
    const size_t end = next ? static_cast<size_t>(next - base) : n;
    ext_title_echo_encode_part(base + start, end - start, out);
    cur = next;
  }
}

static inline void ext_title_echo_decode(const std::vector<uint8_t>& in,
                                         std::vector<uint8_t>& out) {
  out.clear();
  out.reserve(in.size() + in.size() / 64 + 1024);
  if (in.empty()) return;
  const uint8_t* base = in.data();
  const size_t n = in.size();
  const uint8_t* first = w2_find_page_end(base, 0, n);
  if (!first) {
    out.insert(out.end(), base, base + n);
    return;
  }
  out.insert(out.end(), base, first);
  const uint8_t* cur = first;
  while (cur) {
    out.insert(out.end(), kPageEnd, kPageEnd + kPageEndLen);
    const size_t start = static_cast<size_t>(cur - base) + kPageEndLen;
    const uint8_t* next = (start < n) ? w2_find_page_end(base, start, n) : nullptr;
    const size_t end = next ? static_cast<size_t>(next - base) : n;
    ext_title_echo_decode_part(base + start, end - start, out);
    cur = next;
  }
}

static inline bool wave5_ready_encode(const std::vector<uint8_t>& ready,
                                      std::vector<uint8_t>& out,
                                      bool use_titledup = true,
                                      bool use_redirdup = true) {
  std::vector<uint8_t> w4;
  if (!wave4_ready_encode(ready, w4, use_titledup, use_redirdup)) return false;
  ext_title_echo_encode(w4, out);
  return true;
}

static inline bool wave5_ready_decode(const std::vector<uint8_t>& in,
                                      std::vector<uint8_t>& out,
                                      bool use_titledup = true,
                                      bool use_redirdup = true) {
  std::vector<uint8_t> w4, raw;
  ext_title_echo_decode(in, w4);
  if (!wave4_ready_decode(w4, raw, use_titledup, use_redirdup)) return false;
  out.swap(raw);
  return true;
}

// ===================== wave6 header timestamp predictor (NEI7) =====================
// Mirrors preproc6/src/w7_hdr_tspred_b.py / w7_full_tspred.py:
// timestamps in W4H1 header part B are replaced by residuals against a
// metablock-style median-slope predictor driven by the sorted part-A revids.
// Outer header magic W4HS becomes W7HS; inner W4H1 stays W4H1.

static constexpr uint8_t kW6Mark0 = 0x7F;  // residual == 0
static constexpr uint8_t kW6MarkP = 0xDD;  // residual > 0, decimal follows
static constexpr uint8_t kW6MarkN = 0xDF;  // residual < 0, decimal magnitude follows

static inline uint32_t w6_rd32(const uint8_t* p) {
  return (uint32_t)p[0] | ((uint32_t)p[1] << 8) |
         ((uint32_t)p[2] << 16) | ((uint32_t)p[3] << 24);
}
static inline uint64_t w6_rd64(const uint8_t* p) {
  return (uint64_t)w6_rd32(p) | ((uint64_t)w6_rd32(p + 4) << 32);
}
static inline void w6_put32(std::vector<uint8_t>& v, uint32_t x) {
  v.push_back((uint8_t)(x & 0xFF));
  v.push_back((uint8_t)((x >> 8) & 0xFF));
  v.push_back((uint8_t)((x >> 16) & 0xFF));
  v.push_back((uint8_t)((x >> 24) & 0xFF));
}
static inline void w6_put64(std::vector<uint8_t>& v, uint64_t x) {
  w6_put32(v, (uint32_t)(x & 0xFFFFFFFFULL));
  w6_put32(v, (uint32_t)(x >> 32));
}

static inline int64_t w6_fdiv128(__int128 num, int64_t den) {
  __int128 q = num / (__int128)den;
  __int128 r = num % (__int128)den;
  if (r != 0 && ((r < 0) != (den < 0))) --q;
  return (int64_t)q;
}

static inline int64_t w6_days_from_civil(int64_t y, int64_t m, int64_t d) {
  if (m <= 2) --y;
  const int64_t era = w4_floor_div(y, 400);
  const int64_t yoe = y - era * 400;
  const int64_t doy = (153 * (m + (m > 2 ? -3 : 9)) + 2) / 5 + d - 1;
  const int64_t doe = yoe * 365 + yoe / 4 - yoe / 100 + doy;
  return era * 146097 + doe - 719468;
}
static inline void w6_civil_from_days(int64_t z, int64_t& y, int64_t& m, int64_t& d) {
  z += 719468;
  const int64_t era = w4_floor_div(z, 146097);
  const int64_t doe = z - era * 146097;
  const int64_t yoe = (doe - doe / 1460 + doe / 36524 - doe / 146096) / 365;
  y = yoe + era * 400;
  const int64_t doy = doe - (365 * yoe + yoe / 4 - yoe / 100);
  const int64_t mp = (5 * doy + 2) / 153;
  d = doy - (153 * mp + 2) / 5 + 1;
  m = mp + (mp < 10 ? 3 : -9);
  if (m <= 2) ++y;
}
static inline int64_t w6_ts_zu_sek(int64_t yy, int64_t mt, int64_t sek) {
  const int64_t jahr = 2001 + yy;
  const int64_t monat = w4_floor_div(mt, 31) + 1;
  const int64_t tag = mt - (monat - 1) * 31 + 1;
  return (w6_days_from_civil(jahr, monat, tag) - 11323) * 86400 + sek;
}
static inline void w6_sek_zu_ts(int64_t t, int64_t& yy, int64_t& mt, int64_t& sek) {
  const int64_t tage = w4_floor_div(t, 86400);
  sek = t - tage * 86400;
  int64_t y = 0, m = 0, d = 0;
  w6_civil_from_days(tage + 11323, y, m, d);
  yy = y - 2001;
  mt = m * 31 + d - 32;
}

struct W6Schaetzer {
  int64_t fen[32];
  int nfen = 0;
  int pos = 0;
  bool leer = true;
  int64_t t_letzt = 0;
  int64_t rev_letzt = 0;
  void push(int64_t r) {
    if (nfen < 32) {
      fen[nfen++] = r;
    } else {
      fen[pos] = r;
      pos = (pos + 1) % 32;
    }
  }
  int64_t prognose(int64_t rev) const {
    if (leer) return 0;
    if (nfen == 0) return t_letzt;
    int64_t a[32];
    for (int i = 0; i < nfen; ++i) a[i] = fen[i];
    std::nth_element(a, a + nfen / 2, a + nfen);
    const int64_t med = a[nfen / 2];
    const int64_t drev = rev - rev_letzt;
    return t_letzt + w6_fdiv128((__int128)drev * (__int128)med, 1LL << 20);
  }
  void beobachte(int64_t rev, int64_t t) {
    if (!leer) {
      int64_t dr = rev - rev_letzt;
      if (dr <= 0) dr = 1;
      const int64_t r = w6_fdiv128((__int128)(t - t_letzt) * (__int128)(1LL << 20), dr);
      push(r);
    }
    leer = false;
    t_letzt = t;
    rev_letzt = rev;
  }
};

static inline bool w6_collect_revids(const std::vector<uint8_t>& in,
                                     const std::vector<W3Line>& lines,
                                     size_t split_idx,
                                     std::vector<int64_t>& revs) {
  W4RevidForecast fc;
  int64_t pid = 0;
  revs.clear();
  revs.reserve(split_idx > 3 ? split_idx - 3 : 0);
  for (size_t idx = 3; idx < split_idx; ++idx) {
    const uint8_t* lp = in.data() + lines[idx].off;
    const size_t ll = lines[idx].len;
    const uint8_t* tab1 = static_cast<const uint8_t*>(std::memchr(lp, '\t', ll));
    if (!tab1) return false;
    int64_t dp = 0;
    if (!w2_parse_int64(lp, (size_t)(tab1 - lp), dp)) return false;
    pid += dp;
    const uint8_t* f1 = tab1 + 1;
    const uint8_t* tab2 = static_cast<const uint8_t*>(
        std::memchr(f1, '\t', (size_t)((lp + ll) - f1)));
    const size_t f1_len = tab2 ? (size_t)(tab2 - f1) : (size_t)((lp + ll) - f1);
    if (f1_len == 0) return false;
    int64_t rv = 0;
    if (f1[0] == '+' || f1[0] == '-') {
      int64_t res = 0;
      if (f1_len == 1 && f1[0] == '+') {
        res = 0;
      } else if (!w2_parse_int64(f1, f1_len, res)) {
        return false;
      }
      int64_t f = 0;
      if (!fc.get(pid, f)) return false;
      rv = f + res;
      if (rv > 0 && rv < 17000000LL) fc.put(pid, rv);
    } else {
      if (!w2_parse_int64(f1, f1_len, rv)) return false;
    }
    revs.push_back(rv);
  }
  std::sort(revs.begin(), revs.end());
  return true;
}

static inline bool w6_header_ts_encode(const std::vector<uint8_t>& in,
                                       std::vector<uint8_t>& out) {
  if (in.size() < 13 || std::memcmp(in.data(), "W4H1", 4) != 0) return false;
  for (size_t i = 0; i < in.size(); ++i) {
    const uint8_t b = in[i];
    if (b == kW6Mark0 || b == kW6MarkP || b == kW6MarkN) return false;
  }
  std::vector<W3Line> lines;
  bool trail = false;
  if (!w3_split_lines(in, 13, lines, trail)) return false;
  if (lines.size() < 4) return false;
  size_t split_idx = lines.size();
  for (size_t i = 3; i < lines.size(); ++i) {
    const uint8_t* lp = in.data() + lines[i].off;
    const size_t ll = lines[i].len;
    const uint8_t* tab = static_cast<const uint8_t*>(std::memchr(lp, '\t', ll));
    const size_t f0 = tab ? (size_t)(tab - lp) : ll;
    if (std::memchr(lp, ':', f0) != nullptr) { split_idx = i; break; }
  }
  if (split_idx == lines.size()) return false;
  std::vector<int64_t> revs;
  if (!w6_collect_revids(in, lines, split_idx, revs)) return false;
  if (revs.size() != lines.size() - split_idx) return false;
  W6Schaetzer sch;
  std::vector<uint8_t> prev_p;
  std::vector<uint8_t> p_act;
  int64_t prev_sec = 0;
  out.clear();
  out.reserve(in.size() + 1024);
  out.insert(out.end(), in.begin(), in.begin() + 13);
  size_t ri = 0;
  for (size_t idx = 0; idx < lines.size(); ++idx) {
    const uint8_t* lp = in.data() + lines[idx].off;
    const size_t ll = lines[idx].len;
    if (idx < 3 || idx < split_idx) {
      out.insert(out.end(), lp, lp + ll);
    } else {
      const uint8_t* tab = static_cast<const uint8_t*>(std::memchr(lp, '\t', ll));
      const size_t f0 = tab ? (size_t)(tab - lp) : ll;
      const uint8_t* colon = static_cast<const uint8_t*>(std::memchr(lp, ':', f0));
      if (!colon) return false;
      const size_t p_len = (size_t)(colon - lp);
      if (p_len == 1 && lp[0] == 0x02) {
        if (prev_p.empty()) return false;
        p_act = prev_p;
      } else {
        p_act.assign(lp, lp + p_len);
      }
      if (p_act.size() < 3) return false;
      if (p_act[0] < '0' || p_act[0] > '9' || p_act[1] < '0' || p_act[1] > '9')
        return false;
      const int64_t yy = (p_act[0] - '0') * 10 + (p_act[1] - '0');
      int64_t mt = 0;
      if (!w2_parse_int64(p_act.data() + 2, p_act.size() - 2, mt)) return false;
      int64_t sec_delta = 0;
      const uint8_t* secp = colon + 1;
      const size_t seclen = f0 - (size_t)(secp - lp);
      if (!w2_parse_int64(secp, seclen, sec_delta)) return false;
      const int64_t sec = prev_sec + sec_delta;
      const int64_t t = w6_ts_zu_sek(yy, mt, sec);
      const int64_t pred = sch.prognose(revs[ri]);
      const int64_t res = t - pred;
      sch.beobachte(revs[ri], t);
      ++ri;
      if (res == 0) {
        out.push_back(kW6Mark0);
      } else if (res > 0) {
        out.push_back(kW6MarkP);
        w2_append_decimal(out, res);
      } else {
        out.push_back(kW6MarkN);
        w2_append_decimal(out, -res);
      }
      if (tab) out.insert(out.end(), tab, lp + ll);
      prev_p.swap(p_act);
      prev_sec = sec;
    }
    if (idx + 1 < lines.size() || trail) out.push_back('\n');
  }
  return true;
}

static inline bool w6_header_ts_decode(const std::vector<uint8_t>& in,
                                       std::vector<uint8_t>& out) {
  if (in.size() < 13 || std::memcmp(in.data(), "W4H1", 4) != 0) return false;
  std::vector<W3Line> lines;
  bool trail = false;
  if (!w3_split_lines(in, 13, lines, trail)) return false;
  if (lines.size() < 4) return false;
  size_t split_idx = lines.size();
  for (size_t i = 3; i < lines.size(); ++i) {
    const uint8_t* lp = in.data() + lines[i].off;
    const size_t ll = lines[i].len;
    const uint8_t* tab = static_cast<const uint8_t*>(std::memchr(lp, '\t', ll));
    const size_t f0 = tab ? (size_t)(tab - lp) : ll;
    if (std::memchr(lp, ':', f0) != nullptr ||
        (f0 >= 1 && (lp[0] == kW6Mark0 || lp[0] == kW6MarkP || lp[0] == kW6MarkN))) {
      split_idx = i;
      break;
    }
  }
  if (split_idx == lines.size()) return false;
  std::vector<int64_t> revs;
  if (!w6_collect_revids(in, lines, split_idx, revs)) return false;
  if (revs.size() != lines.size() - split_idx) return false;
  W6Schaetzer sch;
  std::vector<uint8_t> prev_p;
  std::vector<uint8_t> p_act;
  int64_t prev_sec = 0;
  out.clear();
  out.reserve(in.size() + 1024);
  out.insert(out.end(), in.begin(), in.begin() + 13);
  size_t ri = 0;
  for (size_t idx = 0; idx < lines.size(); ++idx) {
    const uint8_t* lp = in.data() + lines[idx].off;
    const size_t ll = lines[idx].len;
    if (idx < 3 || idx < split_idx) {
      out.insert(out.end(), lp, lp + ll);
    } else {
      const uint8_t* tab = static_cast<const uint8_t*>(std::memchr(lp, '\t', ll));
      const size_t f0 = tab ? (size_t)(tab - lp) : ll;
      if (f0 == 0) return false;
      int64_t res = 0;
      if (lp[0] == kW6Mark0) {
        if (f0 != 1) return false;
        res = 0;
      } else if (lp[0] == kW6MarkP) {
        if (!w2_parse_int64(lp + 1, f0 - 1, res)) return false;
      } else if (lp[0] == kW6MarkN) {
        int64_t mag = 0;
        if (!w2_parse_int64(lp + 1, f0 - 1, mag)) return false;
        if (mag == INT64_MIN) return false;
        res = -mag;
      } else {
        return false;
      }
      const int64_t pred = sch.prognose(revs[ri]);
      int64_t t = 0;
      if (__builtin_add_overflow(pred, res, &t)) return false;
      sch.beobachte(revs[ri], t);
      ++ri;
      int64_t yy = 0, mt = 0, sek = 0;
      w6_sek_zu_ts(t, yy, mt, sek);
      p_act.clear();
      if (yy < 0) return false;
      if (yy < 10) p_act.push_back('0');
      w2_append_decimal(p_act, yy);
      w2_append_decimal(p_act, mt);
      int64_t delta = 0;
      if (__builtin_sub_overflow(sek, prev_sec, &delta)) return false;
      if (ri > 1 && p_act == prev_p) {
        out.push_back(0x02);
      } else {
        out.insert(out.end(), p_act.begin(), p_act.end());
      }
      out.push_back(':');
      w2_append_decimal(out, delta);
      if (tab) out.insert(out.end(), tab, lp + ll);
      prev_p.swap(p_act);
      prev_sec = sek;
    }
    if (idx + 1 < lines.size() || trail) out.push_back('\n');
  }
  return true;
}

static inline bool w6_ready_post_encode(const std::vector<uint8_t>& in,
                                        std::vector<uint8_t>& out) {
  if (in.size() < 16 || std::memcmp(in.data(), "W4HS", 4) != 0) return false;
  const uint64_t hlen = w6_rd64(in.data() + 4);
  const uint32_t elen = w6_rd32(in.data() + 12);
  if ((uint64_t)elen > (uint64_t)in.size() - 16) return false;
  std::vector<uint8_t> inner(in.begin() + 16, in.begin() + 16 + elen);
  bool clean = true;
  for (size_t i = 0; i < inner.size(); ++i) {
    const uint8_t b = inner[i];
    if (b == kW6Mark0 || b == kW6MarkP || b == kW6MarkN) { clean = false; break; }
  }
  if (!clean) {
    out = in;
    return true;
  }
  std::vector<uint8_t> inner_t;
  if (!w6_header_ts_encode(inner, inner_t)) return false;
  out.clear();
  out.reserve(in.size() - inner.size() + inner_t.size());
  out.insert(out.end(), {'W', '7', 'H', 'S'});
  w6_put64(out, hlen);
  w6_put32(out, (uint32_t)inner_t.size());
  out.insert(out.end(), inner_t.begin(), inner_t.end());
  out.insert(out.end(), in.begin() + 16 + elen, in.end());
  return true;
}

static inline bool w6_ready_post_decode(const std::vector<uint8_t>& in,
                                        std::vector<uint8_t>& out) {
  if (in.size() >= 4 && std::memcmp(in.data(), "W4HS", 4) == 0) {
    out = in;
    return true;
  }
  if (in.size() < 16 || std::memcmp(in.data(), "W7HS", 4) != 0) return false;
  const uint64_t hlen = w6_rd64(in.data() + 4);
  const uint32_t new_elen = w6_rd32(in.data() + 12);
  if ((uint64_t)new_elen > (uint64_t)in.size() - 16) return false;
  std::vector<uint8_t> inner_t(in.begin() + 16, in.begin() + 16 + new_elen);
  std::vector<uint8_t> inner;
  if (!w6_header_ts_decode(inner_t, inner)) return false;
  out.clear();
  out.reserve(in.size() - inner_t.size() + inner.size());
  out.insert(out.end(), {'W', '4', 'H', 'S'});
  w6_put64(out, hlen);
  w6_put32(out, (uint32_t)inner.size());
  out.insert(out.end(), inner.begin(), inner.end());
  out.insert(out.end(), in.begin() + 16 + new_elen, in.end());
  return true;
}

static inline bool wave6_ready_encode(const std::vector<uint8_t>& ready,
                                      std::vector<uint8_t>& out,
                                      bool use_titledup = true,
                                      bool use_redirdup = true) {
  std::vector<uint8_t> w5;
  if (!wave5_ready_encode(ready, w5, use_titledup, use_redirdup)) return false;
  return w6_ready_post_encode(w5, out);
}

static inline bool wave6_ready_decode(const std::vector<uint8_t>& in,
                                      std::vector<uint8_t>& out,
                                      bool use_titledup = true,
                                      bool use_redirdup = true) {
  std::vector<uint8_t> w5, raw;
  if (!w6_ready_post_decode(in, w5)) return false;
  if (!wave5_ready_decode(w5, raw, use_titledup, use_redirdup)) return false;
  out.swap(raw);
  return true;
}

// ===================== wave7 body echo transform (NEI8) =====================
// Combined right-side page-body preprocessing:
//  - title-derived category sort-key echo (8 rules, suffix marker after '|')
//  - lead birth/death year echo in [Category:YYYY births/deaths]
//  - numeric-only unit-conversion echo using upstream computed_values tables/math
// Markers are disjoint from wave6 header markers 0x7F/0xDD/0xDF:
//   F1-F6/FA/FB sort-key rules, F8/F9 category years, FC unit numeric echo.
// The W7HS/W4HS outer header (including part B parsed by wave6) is copied verbatim.

static constexpr uint8_t kSkPageEnd[] = {' ',' ','<','/','p','a','g','e','>','\n'};
static constexpr size_t kSkPageEndLen = 10;
static constexpr uint8_t kSkMarkLastFirst = 0xF1;
static constexpr uint8_t kSkMarkTheEnd = 0xF2;
static constexpr uint8_t kSkMarkLastOnly = 0xF3;
static constexpr uint8_t kSkMarkStripLastFirst = 0xF4;
static constexpr uint8_t kSkMarkLastOnlyUC = 0xF5;
static constexpr uint8_t kSkMarkStripTheEnd = 0xF6;
static constexpr uint8_t kSkMarkBirth = 0xF8;
static constexpr uint8_t kSkMarkDeath = 0xF9;
static constexpr uint8_t kSkMarkLastFirstUC = 0xFA;
static constexpr uint8_t kSkMarkExact = 0xFB;
static constexpr uint8_t kSkMarkUnit = 0xFC;
static constexpr uint8_t kSkReservedArr[] = {0xF1,0xF2,0xF3,0xF4,0xF5,0xF6,0xF8,0xF9,0xFA,0xFB,0xFC};
static inline bool sk_is_reserved(uint8_t c) {
  const uint32_t d = static_cast<uint32_t>(c) - 0xF1u;
  return d < 12u && ((0xFBFu >> d) & 1u) != 0;
}
static inline bool sk_has_reserved(const std::string& s) {
  for (unsigned char c : s) if (sk_is_reserved(c)) return true;
  return false;
}
// ---- numeric-only unit conversion echo (uses upstream computed_values tables/math) ----

static size_t sk_match_number_at(const uint8_t* d, size_t n, size_t pos) {
  size_t k = pos;
  if (k < n && d[k] == '-') ++k;
  if (k >= n || d[k] < '0' || d[k] > '9') return (size_t)-1;
  size_t save = k;
  // grouped alternative: 1..3 digits then one or more comma+3 digits
  size_t g = k; size_t gd = 0;
  while (g < n && gd < 3 && d[g] >= '0' && d[g] <= '9') { ++g; ++gd; }
  bool grouped = false;
  if (gd > 0) {
    size_t p = g; int groups = 0;
    while (p + 3 < n && d[p] == ',' && d[p+1] >= '0' && d[p+1] <= '9' && d[p+2] >= '0' && d[p+2] <= '9' && d[p+3] >= '0' && d[p+3] <= '9') {
      p += 4; groups++;
    }
    if (groups > 0) { g = p; grouped = true; }
  }
  size_t e;
  if (grouped) e = g;
  else {
    size_t p = save;
    while (p < n && d[p] >= '0' && d[p] <= '9') ++p;
    e = p;
  }
  // optional decimal [.,]digits
  if (e + 1 < n && (d[e] == '.' || d[e] == ',') && d[e+1] >= '0' && d[e+1] <= '9') {
    size_t p = e + 1;
    while (p < n && d[p] >= '0' && d[p] <= '9') ++p;
    e = p;
  }
  return e;
}

struct SkUnitTrig { size_t endtoken; int f; size_t k0; };
static bool sk_find_unit_trigger(const uint8_t* seg, size_t segn, SkUnitTrig& out) {
  bool have = false; SkUnitTrig best;
  auto consider = [&](size_t endtoken, int f, size_t k0) {
    if (!have || endtoken < best.endtoken || (endtoken == best.endtoken && f < best.f) ||
        (endtoken == best.endtoken && f == best.f && k0 < best.k0)) {
      best = {endtoken, f, k0}; have = true;
    }
  };
  for (size_t i = 0; i < segn; ++i) {
    if (seg[i] == '(') { consider(i+1, 0, i); break; }
  }
  if (segn >= 4) {
    const uint8_t* p = (const uint8_t*)memmem(seg, segn, " or ", 4);
    if (p) { size_t k = (size_t)(p - seg); consider(k+4, 1, k); }
    p = (const uint8_t*)memmem(seg, segn, " ||", 3);
    if (p) { size_t k = (size_t)(p - seg); consider(k+3, 4, k); }
  } else if (segn >= 3) {
    const uint8_t* p = (const uint8_t*)memmem(seg, segn, " ||", 3);
    if (p) { size_t k = (size_t)(p - seg); consider(k+3, 4, k); }
  }
  if (segn >= 2) {
    const uint8_t* p = (const uint8_t*)memmem(seg, segn, " /", 2);
    if (p) { size_t k = (size_t)(p - seg); consider(k+2, 2, k); }
    p = (const uint8_t*)memmem(seg, segn, " =", 2);
    if (p) { size_t k = (size_t)(p - seg); consider(k+2, 3, k); }
  }
  if (!have) return false;
  out = best;
  return true;
}

static std::string sk_unit_predict(const computed_values::Zahl& x, const uint8_t* ub, size_t ubn) {
  size_t a = 0, b = ubn;
  while (a < b && (ub[a] == ' ' || ub[a] == '\t')) ++a;
  while (b > a && (ub[b-1] == ' ' || ub[b-1] == '\t')) --b;
  if (a >= b || b - a > 44) return "";
  int si = computed_values::Aut::Schreibung(ub + a, (int)(b - a));
  if (si < 0) return "";
  int u1 = computed_values::Aut::Einheit(si);
  if (u1 < 0 || u1 >= 41) return "";
  int u2 = computed_values::kZiel[u1];
  if (u2 < 0) return "";
  uint64_t N=0, D=0; int yneg=0;
  if (!computed_values::ValueOf(x.m, x.dx, x.neg, u1, u2, &N, &D, &yneg)) return "";
  int r = 0;
  for (int i = 0; i < 38; ++i) {
    if (computed_values::kRegel[i][0] == u1 && computed_values::kRegel[i][1] == u2) { r = computed_values::kRegel[i][2]; break; }
  }
  int dd;
  if (r == 0) dd = x.dx < 4 ? x.dx : 4;
  else if (r == 4) dd = 0;
  else if (r == 5) dd = 1;
  else {
    int s = r == 1 ? x.sig : (r == 2 ? (x.sig > 2 ? x.sig : 2) : (x.sig > 3 ? x.sig : 3));
    dd = N ? s - 1 - computed_values::Exponent(N, D) : 0;
  }
  int intx = (int)x.nd - (int)x.dx;
  int tk = x.tk || (computed_values::Exponent(N ? N : 1, D) >= 4 && !(intx >= 4 && !x.tk));
  unsigned char o[64]; int n = 0;
  if (yneg && N) o[n++] = '-';
  int k = computed_values::Schreiben(N, D, dd, tk, x.dk, o + n);
  if (!k) return "";
  bool nonzero = false;
  for (int i = 0; i < k; ++i) if (o[n+i] >= '1' && o[n+i] <= '9') { nonzero = true; break; }
  if (!nonzero) return "";
  return std::string((const char*)o, (size_t)(n + k));
}

static bool sk_unit_encode(const uint8_t* d, size_t n, std::vector<uint8_t>& out) {
  size_t cursor = 0;
  size_t search = 0;
  while (search < n) {
    // find next number match start at or after search
    size_t start = (size_t)-1, mend = (size_t)-1;
    for (size_t s = search; s < n; ++s) {
      if (d[s] != '-' && !(d[s] >= '0' && d[s] <= '9')) continue;
      size_t e = sk_match_number_at(d, n, s);
      if (e != (size_t)-1 && e > s) { start = s; mend = e; break; }
    }
    if (start == (size_t)-1) break;
    search = mend;
    if (start < cursor) continue;
    if (start > 0) {
      uint8_t p = d[start-1];
      if ((p >= '0' && p <= '9') || (p >= 'a' && p <= 'z') || p == '.' || p == ',') continue;
    }
    bool neg = (d[start] == '-');
    size_t zs = start + (neg ? 1 : 0);
    computed_values::Zahl x;
    if (!computed_values::Lesen(d + zs, (int)(mend - zs), &x)) continue;
    x.neg = neg ? 1 : 0;
    size_t segn = n - mend; if (segn > 48) segn = 48;
    const uint8_t* seg = d + mend;
    const uint8_t* nl = (const uint8_t*)memchr(seg, '\n', segn);
    if (nl) segn = (size_t)(nl - seg);
    SkUnitTrig tg;
    if (!sk_find_unit_trigger(seg, segn, tg)) continue;
    std::string y = sk_unit_predict(x, seg, tg.k0);
    if (y.size() <= 1) continue;
    size_t p2 = mend + tg.endtoken;
    if (p2 + y.size() > n) continue;
    if (memcmp(d + p2, y.data(), y.size()) != 0) continue;
    out.insert(out.end(), d + cursor, d + p2);
    out.push_back(kSkMarkUnit);
    cursor = p2 + y.size();
  }
  out.insert(out.end(), d + cursor, d + n);
  return true;
}

static bool sk_unit_decode(const uint8_t* in, size_t in_len, std::vector<uint8_t>& out) {
  out.clear();
  out.reserve(in_len + (in_len >> 6));
  for (size_t idx = 0; idx < in_len; ++idx) {
    uint8_t b = in[idx];
    if (b != kSkMarkUnit) { out.push_back(b); continue; }
    size_t n = out.size();
    int f = -1; size_t ts = 0;
    if (n >= 1 && out[n-1] == '(') { f = 0; ts = n - 1; }
    else if (n >= 4 && memcmp(out.data()+n-4, " or ", 4) == 0) { f = 1; ts = n - 4; }
    else if (n >= 2 && memcmp(out.data()+n-2, " /", 2) == 0) { f = 2; ts = n - 2; }
    else if (n >= 2 && memcmp(out.data()+n-2, " =", 2) == 0) { f = 3; ts = n - 2; }
    else if (n >= 3 && memcmp(out.data()+n-3, " ||", 3) == 0) { f = 4; ts = n - 3; }
    if (f < 0) return false;
    std::string y;
    bool found = false;
    size_t lo = ts > 48 ? ts - 48 : 0;
    for (size_t s = ts; s-- > lo; ) {
      const uint8_t* ub = out.data() + s;
      size_t ubn = ts - s;
      size_t a = 0, b = ubn;
      while (a < b && (ub[a] == ' ' || ub[a] == '\t')) ++a;
      while (b > a && (ub[b-1] == ' ' || ub[b-1] == '\t')) --b;
      if (a >= b || b - a > 44) continue;
      size_t pre_start = s > 40 ? s - 40 : 0;
      size_t pre_end = s;
      while (pre_end > pre_start && (out[pre_end-1] == ' ' || out[pre_end-1] == '\t')) --pre_end;
      size_t pre_len = pre_end - pre_start;
      if (!pre_len) continue;
      // find regex match ending at pre_len (leftmost start that reaches end)
      size_t mstart = (size_t)-1;
      for (size_t st = 0; st < pre_len; ++st) {
        uint8_t c0 = out[pre_start + st];
        if (c0 != '-' && !(c0 >= '0' && c0 <= '9')) continue;
        size_t me = sk_match_number_at(out.data() + pre_start, pre_len, st);
        if (me == pre_len) { mstart = st; break; }
      }
      if (mstart == (size_t)-1) continue;
      bool neg = (out[pre_start + mstart] == '-');
      size_t zs = pre_start + mstart + (neg ? 1 : 0);
      size_t ze = pre_start + pre_len;
      computed_values::Zahl x;
      if (!computed_values::Lesen(out.data() + zs, (int)(ze - zs), &x)) continue;
      x.neg = neg ? 1 : 0;
      std::string pot = sk_unit_predict(x, ub + a, b - a);
      if (!pot.empty()) { y = pot; found = true; break; }
    }
    if (!found) return false;
    out.insert(out.end(), y.begin(), y.end());
  }
  return true;
}


static inline bool is_ws(uint8_t c) { return c==' '||c=='\t'||c=='\n'||c=='\r'||c=='\x0b'||c=='\x0c'; }
static inline uint8_t up1(uint8_t c) { return (c>='a'&&c<='z')? (uint8_t)(c-32): c; }
static inline bool ieq3(const std::string& s, const char* lit3) {
  return s.size()==3 && (uint8_t)s[0]==(uint8_t)lit3[0] && (uint8_t)s[1]==(uint8_t)lit3[1] && (uint8_t)s[2]==(uint8_t)lit3[2];
}
static inline bool starts_with(const uint8_t* p, size_t n, const char* lit, size_t l) {
  return n>=l && memcmp(p, lit, l)==0;
}

static void sk_lead_years(const uint8_t* page, size_t n, int& jb, int& jd) {
  jb = jd = 0;
  size_t i = 0; int ls = 0; size_t lti = 0; int ltief = 0, lstrich = 0, lgeb = 0, ljn = 0; int lj[2] = {0,0};
  while (i < n) {
    uint8_t c = page[i];
    if (ls == 0) {
      if (c == 39 && i >= 2 && page[i-2]=='\'' && page[i-1]=='\'' && page[i]=='\'') { ls = 1; lti = i; }
    } else if (ls == 1) {
      if (c == 40) { ls = 2; ltief = 1; lti = i; ljn = 0; lstrich = 0; lgeb = 0; }
      else if (i - lti > 400 || (c == '=' && i >= 1 && page[i-1] == '\n')) { ls = 3; }
    } else if (ls == 2) {
      if (c == 40) ltief++;
      else if (c == 41) {
        ltief--;
        if (ltief == 0) {
          ls = 3;
          if (ljn >= 2 && lstrich && !lgeb && lj[1] > lj[0] && lj[1]-lj[0] <= 120) { jb=lj[0]; jd=lj[1]; return; }
          if (ljn == 1 && lgeb) { jb=lj[0]; jd=0; return; }
          return;
        }
      } else if (i - lti > 400) { return; }
      else {
        if (c >= '0' && c <= '9' && (i == 0 || !(page[i-1] >= '0' && page[i-1] <= '9'))) {
          size_t j = i;
          while (j < n && page[j] >= '0' && page[j] <= '9') ++j;
          size_t nd = j - i;
          if ((nd == 3 || nd == 4) && (j >= n || !(page[j] >= '0' && page[j] <= '9'))) {
            int y = 0;
            for (size_t k=i;k<j;++k) y = y*10 + (page[k]-'0');
            if (y >= 100 && y <= 2010) {
              if (ljn < 2) lj[ljn] = y; else lj[1] = y;
              ljn++;
            }
          }
          i = j - 1;
        }
        bool dash = (c == '-');
        if (!dash && i >= 2) {
          if (page[i-2]=='&' && page[i-1]=='&' && (page[i]=='*'||page[i]=='^')) dash = true;
        }
        if (!dash && i + 4 <= n && memcmp(page+i, "died", 4)==0) dash = true;
        if (!dash && i + 2 <= n && page[i]=='d' && page[i+1]=='.') dash = true;
        if (!dash && i + 4 <= n && memcmp(page+i, " to ", 4)==0) dash = true;
        if (dash) lstrich = 1;
        if (i + 4 <= n && memcmp(page+i, "born", 4)==0) lgeb = 1;
        if (c == 'b' && i + 1 < n && page[i+1] == '.' && (i == 0 || !((page[i-1]>='A'&&page[i-1]<='Z') || (page[i-1]>='a'&&page[i-1]<='z')))) lgeb = 1;
      }
    }
    ++i;
  }
}

static void sk_split_tokens(const std::string& s, std::vector<std::string>& toks) {
  toks.clear();
  size_t i = 0, n = s.size();
  while (i < n) {
    while (i < n && is_ws((uint8_t)s[i])) ++i;
    if (i >= n) break;
    size_t j = i;
    while (j < n && !is_ws((uint8_t)s[j])) ++j;
    toks.emplace_back(s.data()+i, j-i);
    i = j;
  }
}

static std::string sk_stripped_title(const std::string& t) {
  if (t.empty() || t.back() != ')') return "";
  // find last '(' with no '(' or ')' strictly between it and the final ')'
  size_t n = t.size();
  size_t open = std::string::npos;
  for (size_t k = n - 1; k > 0; --k) {
    char c = t[k-1];
    if (c == ')') return "";
    if (c == '(') { open = k - 1; break; }
  }
  if (open == std::string::npos) return "";
  std::string pre = t.substr(0, open);
  if (!pre.empty() && pre.back() == ' ') pre.pop_back();
  return pre;
}

struct SkDerivation { uint8_t marker; std::string bytes; };
// Python derivations order with duplicate suppression; returns all derivations mapped to markers
static void sk_build_derivations(const std::string& title, std::vector<SkDerivation>& out) {
  out.clear();
  auto add_raw = [&](uint8_t marker, const std::string& s) {
    if (s.empty()) return;
    for (auto& e : out) if (e.bytes == s) return;
    out.push_back({marker, s});
  };
  std::vector<std::string> toks;
  sk_split_tokens(title, toks);
  std::string stripped = sk_stripped_title(title);
  add_raw(kSkMarkExact, title);
  if (toks.size() >= 2) {
    std::string lf = toks.back();
    lf += ", ";
    for (size_t k=0;k+1<toks.size();++k) { if (k) lf += ' '; lf += toks[k]; }
    add_raw(kSkMarkLastFirst, lf);
    add_raw(kSkMarkLastOnly, toks.back());
    if (ieq3(toks[0], "the") || (toks[0].size()>=3 && (toks[0][0]|32)=='t' && (toks[0][1]|32)=='h' && (toks[0][2]|32)=='e' && toks[0].size()==3)) {
      // Python lower()==b'the' means size==3 exact
      if (toks[0].size()==3 && (toks[0][0]|32)=='t' && (toks[0][1]|32)=='h' && (toks[0][2]|32)=='e') {
        std::string rest = title.substr(toks[0].size() + 1);
        std::string v = rest + ", " + toks[0];
        add_raw(kSkMarkTheEnd, v);
      }
    }
    std::string lfuc = lf; lfuc[0] = (char)up1((uint8_t)lfuc[0]);
    add_raw(kSkMarkLastFirstUC, lfuc);
    std::string louc = toks.back(); louc[0] = (char)up1((uint8_t)louc[0]);
    add_raw(kSkMarkLastOnlyUC, louc);
  }
  if (!stripped.empty()) {
    std::vector<std::string> st;
    sk_split_tokens(stripped, st);
    if (st.size() >= 2) {
      std::string slf = st.back(); slf += ", ";
      for (size_t k=0;k+1<st.size();++k) { if (k) slf += ' '; slf += st[k]; }
      add_raw(kSkMarkStripLastFirst, slf);
      if (st[0].size()==3 && (st[0][0]|32)=='t' && (st[0][1]|32)=='h' && (st[0][2]|32)=='e') {
        std::string rest = stripped.substr(st[0].size() + 1);
        std::string v = rest + ", " + st[0];
        add_raw(kSkMarkStripTheEnd, v);
      }
    }
  }
  size_t w = 0;
  for (size_t i = 0; i < out.size(); ++i) {
    if (!out[i].bytes.empty() && !sk_has_reserved(out[i].bytes)) {
      if (w != i) out[w] = std::move(out[i]);
      ++w;
    }
  }
  out.resize(w);
}

static void sk_encode_sortkey_page(const uint8_t* p, size_t n, std::vector<uint8_t>& out) {
  size_t nl = n;
  for (size_t i=0;i<n;++i) if (p[i]=='\n') { nl=i; break; }
  if (nl == n) { out.insert(out.end(), p, p+n); return; }
  std::string title((const char*)p, nl);
  const uint8_t* body = p + nl + 1;
  size_t blen = n - (nl + 1);
  std::vector<SkDerivation> derivs;
  sk_build_derivations(title, derivs);
  int jb=0, jd=0;
  sk_lead_years(p, n, jb, jd);
  if (derivs.empty() && !jb && !jd) { out.insert(out.end(), p, p+n); return; }
  out.insert(out.end(), p, p+nl+1); // title + newline
  size_t i = 0;
  const char* cat = "[Category:";
  while (true) {
    // find [Category:
    const uint8_t* hit = (const uint8_t*)memmem(body+i, blen-i, cat, 10);
    if (!hit) { out.insert(out.end(), body+i, body+blen); break; }
    size_t ci = (size_t)(hit - body);
    const uint8_t* rb = (const uint8_t*)memchr(body+ci, ']', blen-ci);
    if (!rb) { out.insert(out.end(), body+i, body+blen); break; }
    size_t cj = (size_t)(rb - body);
    out.insert(out.end(), body+i, body+ci);
    out.insert(out.end(), body+ci, body+ci+10); // "[Category:"
    size_t cs = ci + 10, ce = cj;
    // year prefix
    size_t cpos = cs;
    if (cs < ce && body[cs] >= '0' && body[cs] <= '9') {
      size_t d = cs;
      while (d < ce && body[d] >= '0' && body[d] <= '9') ++d;
      size_t nd = d - cs;
      if ((nd == 3 || nd == 4) && d < ce && body[d] == ' ') {
        size_t ks = d + 1;
        if (ks + 6 <= ce && memcmp(body+ks, "births", 6)==0) {
          int y = 0;
          for (size_t k=cs;k<d;++k) y = y*10 + (body[k]-'0');
          if (jb && y == jb) { out.push_back(kSkMarkBirth); cpos = ks + 6; }
        } else if (ks + 6 <= ce && memcmp(body+ks, "deaths", 6)==0) {
          int y = 0;
          for (size_t k=cs;k<d;++k) y = y*10 + (body[k]-'0');
          if (jd && y == jd) { out.push_back(kSkMarkDeath); cpos = ks + 6; }
        }
      }
    }
    // remaining content after potential year marker
    size_t rem_start = cpos, rem_end = ce;
    // find '|' in remaining original content
    const uint8_t* pipe = (const uint8_t*)memchr(body+rem_start, '|', rem_end-rem_start);
    if (pipe) {
      size_t pp = (size_t)(pipe - body);
      // copy target+pipe
      out.insert(out.end(), body+rem_start, body+pp+1);
      // key
      uint8_t mk = 0; bool found=false;
      for (auto& e : derivs) {
        if (e.bytes.size() == rem_end - (pp+1) && memcmp(e.bytes.data(), body+pp+1, e.bytes.size())==0) {
          mk = e.marker; found=true; break;
        }
      }
      size_t klen = rem_end - (pp+1);
      if (found && klen > 1) out.push_back(mk);
      else out.insert(out.end(), body+pp+1, body+rem_end);
    } else {
      out.insert(out.end(), body+rem_start, body+rem_end);
    }
    out.push_back(']');
    i = cj + 1;
  }
}

static void sk_decode_sortkey_page(const uint8_t* p, size_t n, std::vector<uint8_t>& out) {
  size_t nl = n;
  for (size_t i=0;i<n;++i) if (p[i]=='\n') { nl=i; break; }
  if (nl == n) { out.insert(out.end(), p, p+n); return; }
  std::string title((const char*)p, nl);
  const uint8_t* body = p + nl + 1;
  size_t blen = n - (nl + 1);
  std::vector<SkDerivation> derivs;
  sk_build_derivations(title, derivs);
  int jb=0,jd=0;
  sk_lead_years(p, n, jb, jd);
  out.insert(out.end(), p, p+nl+1);
  size_t i = 0;
  const char* cat = "[Category:";
  while (true) {
    const uint8_t* hit = (const uint8_t*)memmem(body+i, blen-i, cat, 10);
    if (!hit) { out.insert(out.end(), body+i, body+blen); break; }
    size_t ci = (size_t)(hit - body);
    const uint8_t* rb = (const uint8_t*)memchr(body+ci, ']', blen-ci);
    if (!rb) { out.insert(out.end(), body+i, body+blen); break; }
    size_t cj = (size_t)(rb - body);
    out.insert(out.end(), body+i, body+ci);
    out.insert(out.end(), body+ci, body+ci+10);
    size_t cs = ci + 10, ce = cj;
    size_t pos = cs;
    // expand year marker at start
    if (cs < ce && (body[cs] == kSkMarkBirth || body[cs] == kSkMarkDeath)) {
      int y = (body[cs]==kSkMarkBirth) ? jb : jd;
      std::string ys = std::to_string(y);
      out.insert(out.end(), ys.begin(), ys.end());
      const char* word = (body[cs]==kSkMarkBirth) ? " births" : " deaths";
      out.insert(out.end(), word, word+7);
      pos++;
    }
    // remaining content [pos,ce)
    // find '|'
    const uint8_t* pipe = (const uint8_t*)memchr(body+pos, '|', ce-pos);
    if (pipe) {
      size_t pp = (size_t)(pipe - body);
      out.insert(out.end(), body+pos, body+pp+1);
      size_t ks = pp + 1;
      size_t klen = ce - ks;
      bool expanded=false;
      if (klen == 1) {
        for (auto& e : derivs) {
          if (e.marker == body[ks]) { out.insert(out.end(), e.bytes.begin(), e.bytes.end()); expanded=true; break; }
        }
      }
      if (!expanded) out.insert(out.end(), body+ks, body+ce);
    } else {
      out.insert(out.end(), body+pos, body+ce);
    }
    out.push_back(']');
    i = cj + 1;
  }
}


// page-level combined encode/decode (sort-key/year then numeric unit echo)
static inline bool sk_encode_page(const uint8_t* p, size_t n, std::vector<uint8_t>& scratch, std::vector<uint8_t>& out) {
  scratch.clear();
  sk_encode_sortkey_page(p, n, scratch);
  return sk_unit_encode(scratch.data(), scratch.size(), out);
}
static inline bool sk_decode_page(const uint8_t* p, size_t n, std::vector<uint8_t>& scratch, std::vector<uint8_t>& out) {
  if (!sk_unit_decode(p, n, scratch)) return false;
  sk_decode_sortkey_page(scratch.data(), scratch.size(), out);
  return true;
}

static inline bool sk_ready_encode(const std::vector<uint8_t>& in, std::vector<uint8_t>& out) {
  size_t hlen = 0;
  bool has_hdr = false;
  if (in.size() >= 4 && (memcmp(in.data(), "W7HS", 4) == 0 || memcmp(in.data(), "W4HS", 4) == 0)) {
    if (in.size() < 16) return false;
    const uint32_t elen = w6_rd32(in.data() + 12);
    if ((uint64_t)elen > (uint64_t)in.size() - 16) return false;
    hlen = 16 + (size_t)elen;
    has_hdr = true;
  }
  for (size_t i = hlen; i < in.size(); ++i) if (sk_is_reserved(in[i])) return false;
  out.clear();
  out.reserve(in.size());
  std::vector<uint8_t> scratch;
  if (has_hdr) out.insert(out.end(), in.begin(), in.begin() + hlen);
  const size_t n = in.size();
  size_t pos = hlen;
  while (true) {
    const uint8_t* hit = (pos < n) ? w2_find_page_end(in.data(), pos, n) : nullptr;
    const size_t end = hit ? (size_t)(hit - in.data()) : n;
    const size_t plen = end - pos;
    if (plen) { if (!sk_encode_page(in.data() + pos, plen, scratch, out)) return false; }
    if (!hit) break;
    out.insert(out.end(), kPageEnd, kPageEnd + kPageEndLen);
    pos = end + kPageEndLen;
    if (pos >= n) break;
  }
  return true;
}

static inline bool sk_ready_decode(const std::vector<uint8_t>& in, std::vector<uint8_t>& out) {
  size_t hlen = 0;
  bool has_hdr = false;
  if (in.size() >= 4 && (memcmp(in.data(), "W7HS", 4) == 0 || memcmp(in.data(), "W4HS", 4) == 0)) {
    if (in.size() < 16) return false;
    const uint32_t elen = w6_rd32(in.data() + 12);
    if ((uint64_t)elen > (uint64_t)in.size() - 16) return false;
    hlen = 16 + (size_t)elen;
    has_hdr = true;
  }
  out.clear();
  out.reserve(in.size() + (in.size() >> 3) + 4096);
  std::vector<uint8_t> scratch;
  if (has_hdr) out.insert(out.end(), in.begin(), in.begin() + hlen);
  const size_t n = in.size();
  size_t pos = hlen;
  while (true) {
    const uint8_t* hit = (pos < n) ? w2_find_page_end(in.data(), pos, n) : nullptr;
    const size_t end = hit ? (size_t)(hit - in.data()) : n;
    const size_t plen = end - pos;
    if (plen) { if (!sk_decode_page(in.data() + pos, plen, scratch, out)) return false; }
    if (!hit) break;
    out.insert(out.end(), kPageEnd, kPageEnd + kPageEndLen);
    pos = end + kPageEndLen;
    if (pos >= n) break;
  }
  return true;
}

static inline bool wave7_ready_encode(const std::vector<uint8_t>& ready,
                                      std::vector<uint8_t>& out,
                                      bool use_titledup = true,
                                      bool use_redirdup = true) {
  std::vector<uint8_t> w6;
  if (!wave6_ready_encode(ready, w6, use_titledup, use_redirdup)) return false;
  return sk_ready_encode(w6, out);
}

static inline bool wave7_ready_decode(const std::vector<uint8_t>& in,
                                      std::vector<uint8_t>& out,
                                      bool use_titledup = true,
                                      bool use_redirdup = true) {
  std::vector<uint8_t> w6, raw;
  if (!sk_ready_decode(in, w6)) return false;
  if (!wave6_ready_decode(w6, raw, use_titledup, use_redirdup)) return false;
  out.swap(raw);
  return true;
}

}  // namespace preproc_tf

// Copyright (c) 2026 LABORATORI RAZZULLIX SRL <https://laboratorirazzullix.it>
// SPDX-License-Identifier: GPL-3.0-or-later
//
// This file is part of Compressonium. It is free software: you can redistribute
// it and/or modify it under the terms of the GNU General Public License as
// published by the Free Software Foundation, either version 3 of the License,
// or (at your option) any later version. Distributed WITHOUT ANY WARRANTY;
// see LICENSE for the full terms.
//
// Reversible preprocessing prototype for NEIF v4 (isolated copy).
//  - titledup_encode/decode: page-title backreference transform (min title len 6)
//  - rle_side_encode/decode: side-block run-length transform for tab/0x80/0x81
// Byte-exact match with the Python reference functions in make_transforms.py.
#pragma once
#include <cstdint>
#include <cstring>
#include <vector>
#include <algorithm>
#include <map>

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
  out.reserve((size_t)orig_len + 64);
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
    const int64_t id = prev + delta;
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
    while (i < n) {
      const uint8_t b = p[i];
      if (b == 0) {
        out.push_back(0);
        out.push_back(i + 1 < n ? p[i + 1] : 0);
        i += 2;
        continue;
      }
      if (i + tgt_len <= n && std::memcmp(p + i, tgt_p, tgt_len) == 0) {
        out.push_back(0x0f);
        i += tgt_len;
        continue;
      }
      if (bare_len && i + bare_len <= n &&
          std::memcmp(p + i, bare_p, bare_len) == 0) {
        out.push_back(0x0e);
        i += bare_len;
        continue;
      }
      out.push_back(b);
      ++i;
    }
  } else {
    while (i < n) {
      const uint8_t b = p[i];
      if (b == 0) {
        out.push_back(0);
        out.push_back(i + 1 < n ? p[i + 1] : 0);
        i += 2;
        continue;
      }
      if (b == 0x0f) {
        out.insert(out.end(), tgt_p, tgt_p + tgt_len);
        ++i;
        continue;
      }
      if (b == 0x0e && bare_len) {
        out.insert(out.end(), bare_p, bare_p + bare_len);
        ++i;
        continue;
      }
      out.push_back(b);
      ++i;
    }
  }
  return true;
}

static inline bool w2_redir_transform(const std::vector<uint8_t>& in,
                                      std::vector<uint8_t>& out, bool decode) {
  out.clear();
  out.reserve(in.size());
  const size_t n = in.size();
  const uint8_t* base = in.data();
  size_t pos = 0;
  while (pos <= n) {
    const uint8_t* hit = w2_find_bytes(base + pos, n - pos, kPageEnd, kPageEndLen);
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
  std::vector<int> codes;
  codes.reserve(nrec);
  for (uint32_t i = 0; i < nrec; ++i) {
    uint64_t c = 0;
    if (!w2_get_varint(in, p, c)) return false;
    codes.push_back((int)c);
  }
  uint64_t ng = 0;
  if (!w2_get_varint(in, p, ng)) return false;
  std::vector<W2ColGroup> groups;
  groups.reserve((size_t)ng);
  for (uint64_t gi = 0; gi < ng; ++gi) {
    uint64_t c = 0, cnt = 0;
    if (!w2_get_varint(in, p, c) || !w2_get_varint(in, p, cnt)) return false;
    W2ColGroup g;
    g.code = (int)c;
    g.cnt = (size_t)cnt;
    groups.push_back(std::move(g));
  }
  for (size_t gi = 0; gi < groups.size(); ++gi) {
    groups[gi].pres.reserve(groups[gi].cnt);
    for (size_t k = 0; k < groups[gi].cnt; ++k) {
      W2Slice s;
      if (!w2_read_tab_slice(in, p, s)) return false;
      groups[gi].pres.push_back(s);
    }
  }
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
                                      std::vector<uint8_t>& out) {
  std::vector<uint8_t> r1, r2, r3;
  titledup_encode(ready, r1);
  if (!header_id_delta_encode(r1, r2)) return false;
  if (!redirdup_encode(r2, r3)) return false;
  out.swap(r3);
  return true;
}

static inline bool wave2_ready_decode(const std::vector<uint8_t>& in,
                                      std::vector<uint8_t>& out) {
  std::vector<uint8_t> r1, r2, r3;
  if (!redirdup_decode(in, r1)) return false;
  if (!header_id_delta_decode(r1, r2)) return false;
  titledup_decode(r2, r3);
  out.swap(r3);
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
  for (size_t i = 0; i < n; ++i) {
    if (w3_pipe_marker(p[i])) return false;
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

static inline void w3_enc_len(size_t L, std::vector<uint8_t>& o) {
  const W3SafeLen& t = w3_safe_len();
  if (L >= 1 && L <= 90) {
    o.push_back(t.map[L - 1]);
    return;
  }
  o.push_back(t.esc);
  char buf[32];
  int n = 0;
  size_t v = L;
  do {
    buf[n++] = (char)('0' + (int)(v % 10));
    v /= 10;
  } while (v);
  for (int i = n - 1; i >= 0; --i) o.push_back((uint8_t)buf[i]);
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
  bool have = false;
  auto add = [&](const uint8_t* p, size_t n) {
    if (n < llen && (!have || n < best.size())) {
      best.assign(p, p + n);
      have = true;
    }
  };
  auto add_one = [&](uint8_t m) {
    uint8_t tmp[1] = {m};
    add(tmp, 1);
  };
  auto add_marker = [&](uint8_t m, const uint8_t* p, size_t n) {
    if (1 + n < llen && (!have || 1 + n < best.size())) {
      best.clear();
      best.push_back(m);
      best.insert(best.end(), p, p + n);
      have = true;
    }
  };
  if (llen == tlen && (llen == 0 || std::memcmp(tgt, lab, llen) == 0)) {
    if (llen > 1) {
      best.clear();
      best.push_back(kW3MarkExact);
      return true;
    }
    return false;
  }
  if (llen > 1) {
    size_t idx = w3_find_seq(tgt, tlen, reinterpret_cast<const uint8_t*>(" ("), 2);
    if (idx == llen && idx > 0 && std::memcmp(tgt, lab, llen) == 0)
      add_one(kW3MarkPrefParen);
    idx = w3_find_seq(tgt, tlen, reinterpret_cast<const uint8_t*>(", "), 2);
    if (idx == llen && idx > 0 && std::memcmp(tgt, lab, llen) == 0)
      add_one(kW3MarkPrefComma);
    idx = w3_find_byte(tgt, tlen, ' ');
    if (idx == llen && idx > 0 && std::memcmp(tgt, lab, llen) == 0)
      add_one(kW3MarkPrefSp1);
    idx = w3_rfind_byte(tgt, tlen, ' ');
    if (idx == llen && idx > 0 && std::memcmp(tgt, lab, llen) == 0)
      add_one(kW3MarkPrefSpL);
  }
  if (llen <= tlen && (llen == 0 || std::memcmp(tgt, lab, llen) == 0)) {
    std::vector<uint8_t> tmp;
    tmp.push_back(kW3MarkPref);
    w3_enc_len(llen, tmp);
    add(tmp.data(), tmp.size());
  }
  if (llen > 1) {
    size_t pos = w3_rfind_byte(tgt, tlen, ':');
    if (pos != (size_t)-1 && tlen - (pos + 1) == llen &&
        std::memcmp(tgt + pos + 1, lab, llen) == 0)
      add_one(kW3MarkSuffColon);
    pos = w3_rfind_byte(tgt, tlen, '/');
    if (pos != (size_t)-1 && tlen - (pos + 1) == llen &&
        std::memcmp(tgt + pos + 1, lab, llen) == 0)
      add_one(kW3MarkSuffSlash);
    pos = w3_rfind_byte(tgt, tlen, ' ');
    if (pos != (size_t)-1 && tlen - (pos + 1) == llen &&
        std::memcmp(tgt + pos + 1, lab, llen) == 0)
      add_one(kW3MarkSuffSpace);
  }
  if (llen <= tlen && (llen == 0 || std::memcmp(tgt + tlen - llen, lab, llen) == 0)) {
    std::vector<uint8_t> tmp;
    tmp.push_back(kW3MarkSuff);
    w3_enc_len(llen, tmp);
    add(tmp.data(), tmp.size());
  }
  if (llen >= tlen && (tlen == 0 || std::memcmp(lab, tgt, tlen) == 0)) {
    size_t slen = llen - tlen;
    bool ok = true;
    for (size_t i = 0; i < slen; ++i) {
      const uint8_t b = lab[tlen + i];
      if (b >= 0x10 && b <= 0x19) { ok = false; break; }
    }
    if (ok) add_marker(kW3MarkLPre, lab + tlen, slen);
  }
  if (llen >= tlen && (tlen == 0 || std::memcmp(lab + llen - tlen, tgt, tlen) == 0)) {
    size_t plen = llen - tlen;
    bool ok = true;
    for (size_t i = 0; i < plen; ++i) {
      const uint8_t b = lab[i];
      if (b >= 0x10 && b <= 0x19) { ok = false; break; }
    }
    if (ok) add_marker(kW3MarkLSuf, lab, plen);
  }
  return have;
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

static inline bool w3_pipe_encode_ptr(const uint8_t* base, size_t n,
                                      std::vector<uint8_t>& out) {
  if (!w3_pipe_marker_check(base, n)) return false;
  out.clear();
  out.reserve(n);
  std::vector<uint8_t> enc;
  size_t i = 0;
  while (i < n) {
    if (base[i] != '[') {
      out.push_back(base[i++]);
      continue;
    }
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

static inline bool w3_pipe_decode_ptr(const uint8_t* base, size_t n,
                                      std::vector<uint8_t>& out) {
  out.clear();
  out.reserve(n);
  std::vector<uint8_t> lab;
  size_t i = 0;
  while (i < n) {
    if (base[i] != '[') {
      out.push_back(base[i++]);
      continue;
    }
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
  while (i < n) {
    const uint8_t b = p[i];
    if (b == 0) {
      out.push_back(0);
      out.push_back(i + 1 < n ? p[i + 1] : 0);
      i += 2;
      continue;
    }
    if (i + t.tgt_len <= n && std::memcmp(p + i, tgt, t.tgt_len) == 0) {
      out.push_back(kW3MarkBr);
      i += t.tgt_len;
      continue;
    }
    if (t.use_bare && i + t.bare_len <= n &&
        std::memcmp(p + i, bare, t.bare_len) == 0) {
      out.push_back(kW3MarkBare);
      i += t.bare_len;
      continue;
    }
    out.push_back(b);
    ++i;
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
  while (i < curn) {
    const uint8_t b = curp[i];
    if (b == 0) {
      out.push_back(0);
      out.push_back(i + 1 < curn ? curp[i + 1] : 0);
      i += 2;
      continue;
    }
    if (b == kW3MarkBr) {
      out.insert(out.end(), tgt, tgt + t.tgt_len);
      ++i;
      continue;
    }
    if (b == kW3MarkBare && t.use_bare) {
      out.insert(out.end(), bare, bare + t.bare_len);
      ++i;
      continue;
    }
    out.push_back(b);
    ++i;
  }
  prev.assign(tgt, tgt + t.tgt_len);
  have_prev = true;
  return true;
}

static inline bool w3_redir_body_transform(const uint8_t* base, size_t n,
                                           std::vector<uint8_t>& out, bool decode) {
  out.clear();
  out.reserve(n);
  size_t pos = 0;
  size_t page_idx = 0;
  bool have_prev = false;
  std::vector<uint8_t> prev;
  while (true) {
    const uint8_t* hit = (pos < n)
        ? w2_find_bytes(base + pos, n - pos, kPageEnd, kPageEndLen) : nullptr;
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
  std::vector<uint8_t> body1, body2;
  if (!w3_redir_body_transform(restp, restn, body1, false)) return false;
  if (!w3_pipe_encode_ptr(body1.data(), body1.size(), body2)) return false;
  out.clear();
  out.reserve(16 + e3.size() + body2.size());
  out.insert(out.end(), {'W', '3', 'H', 'S'});
  w2_put_le64(out, hlen);
  w2_put_le32(out, (uint32_t)e3.size());
  out.insert(out.end(), e3.begin(), e3.end());
  out.insert(out.end(), body2.begin(), body2.end());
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
  std::vector<uint8_t> body1, body2, e2;
  if (!w3_pipe_decode_ptr(body, bodyn, body1)) return false;
  if (!w3_redir_body_transform(body1.data(), body1.size(), body2, true)) return false;
  if (!w3_header_decode(e3, e2)) return false;
  out.clear();
  out.reserve(16 + e2.size() + body2.size());
  out.insert(out.end(), {'W', '2', 'H', 'S'});
  w2_put_le64(out, hlen);
  w2_put_le32(out, (uint32_t)e2.size());
  out.insert(out.end(), e2.begin(), e2.end());
  out.insert(out.end(), body2.begin(), body2.end());
  return true;
}

static inline bool wave3_ready_encode(const std::vector<uint8_t>& ready,
                                      std::vector<uint8_t>& out) {
  std::vector<uint8_t> w2, w3;
  if (!wave2_ready_encode(ready, w2)) return false;
  if (!wave3_ready_post_encode(w2, w3)) return false;
  out.swap(w3);
  return true;
}

static inline bool wave3_ready_decode(const std::vector<uint8_t>& in,
                                      std::vector<uint8_t>& out) {
  std::vector<uint8_t> w2, raw;
  if (!wave3_ready_post_decode(in, w2)) return false;
  if (!wave2_ready_decode(w2, raw)) return false;
  out.swap(raw);
  return true;
}

}  // namespace preproc_tf

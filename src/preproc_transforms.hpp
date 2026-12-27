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
//  - wave1: titledup_len6 ready + rle_so_ascii side
//  - wave2: header contributor-ID delta, redirect target backrefs, side columnar transpose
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

}  // namespace preproc_tf

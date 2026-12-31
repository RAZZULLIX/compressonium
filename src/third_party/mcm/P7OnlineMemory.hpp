// Copyright (c) 2026 LABORATORI RAZZULLIX SRL <https://laboratorirazzullix.it>
// SPDX-License-Identifier: GPL-3.0-or-later
// This file is part of Compressonium. It is free software: you can redistribute
// it and/or modify it under the terms of the GNU General Public License as
// published by the Free Software Foundation, either version 3 of the License,
// or (at your option) any later version. Distributed WITHOUT ANY WARRANTY;
// see LICENSE for the full terms.
//
// Compressonium prototype: cheap online memories built from the decoded WRT
// stream (number memory, word/sentence/type context, article seen-word memory).
// Used only when MCM_P7_MEM_MODE != 0; otherwise inert so legacy profiles stay
// bit-identical.
//
// The profile-7 body stream is candC(P(fx2wrt_encoded)) where P is the fx2wrt
// byte permutation (NextChar) and candC swaps three flag bytes.  raw_to_b_
// composes the two involutions so each input byte maps to the fx2wrt decoder
// byte stream B' that Dictionary::Decode consumes.
#ifndef P7_ONLINE_MEMORY_HPP_
#define P7_ONLINE_MEMORY_HPP_

#include <algorithm>
#include <cstdint>
#include <cstring>
#include <vector>

class P7OnlineMemory {
 public:
  // mode bitmask
  //  1: number memory (previous/current number digit context)
  //  2: word bigram context (prev word identity + current word prefix)
  //  4: word-type/sentence structure context (type history, sentence pos, stem)
  //  8: article memory (seen-on-page word/number count)
  // 16: sentence content word-stream hash
  int mode_ = 0;
  bool tables_ok_ = false;

  // ---- metadata tables keyed by WRT rank (built from the dictionary prime) ----
  std::vector<uint32_t> rank_word_hash_;
  std::vector<uint32_t> rank_stem_hash_;
  std::vector<uint8_t> rank_len_;
  std::vector<uint8_t> rank_stop_;
  std::vector<uint32_t> stop_hashes_;

  // raw body byte -> B' decoder byte (candC then fx2wrt NextChar)
  uint8_t raw_to_b_[256] = {};

  // ---- per-page seen tables (16 KiB each, 8-bit generation) ----
  struct SeenTable {
    static const uint32_t kSize = 4096;
    uint32_t t_[kSize] = {};
    uint32_t gen_ = 1;
    void ResetAll() {
      std::memset(t_, 0, sizeof(t_));
      gen_ = 1;
    }
    void NextPage() {
      ++gen_;
      if (gen_ > 255) {
        std::memset(t_, 0, sizeof(t_));
        gen_ = 1;
      }
    }
    uint8_t Touch(uint32_t h) {
      h = Mix32(h);
      const uint32_t slot = h & (kSize - 1);
      const uint16_t tag = static_cast<uint16_t>((h >> 12) & 0xFFFFu);
      const uint32_t e = t_[slot];
      uint32_t cnt;
      if ((e & 0xFFu) == (gen_ & 0xFFu) &&
          static_cast<uint16_t>((e >> 16) & 0xFFFFu) == tag) {
        cnt = ((e >> 8) & 0xFFu) + 1u;
        if (cnt > 255u) cnt = 255u;
      } else {
        cnt = 1u;
      }
      t_[slot] = (static_cast<uint32_t>(tag) << 16) | (cnt << 8) | (gen_ & 0xFFu);
      return static_cast<uint8_t>(cnt);
    }
    static uint32_t Mix32(uint32_t x) {
      x ^= x >> 16;
      x *= 0x7feb352du;
      x ^= x >> 15;
      x *= 0x846ca68bu;
      x ^= x >> 16;
      return x;
    }
  };
  SeenTable seen_word_;
  SeenTable seen_num_;

  // ---- WRT decoder state (operates on B' bytes) ----
  uint8_t wr_need_ = 0;       // extra codeword bytes still expected
  uint8_t wr_b0_ = 0;
  uint8_t wr_b1_ = 0;
  bool wr_cap_ = false;
  bool wr_up_ = false;
  bool wr_esc_ = false;

  // ---- literal (non-codeword) word accumulator ----
  uint32_t lit_hash_ = 0;
  uint8_t lit_len_ = 0;
  bool lit_first_cap_ = false;
  bool lit_all_up_ = true;
  char lit_buf_[24] = {};

  // ---- word stream state ----
  uint32_t prev_word_hash_ = 0;
  uint32_t prev2_word_hash_ = 0;
  uint32_t prev_stem_hash_ = 0;
  uint32_t prev2_stem_hash_ = 0;
  uint8_t prev_type_ = 0;
  uint8_t prev2_type_ = 0;
  uint8_t prev_stop_ = 0;
  uint8_t prev2_stop_ = 0;
  uint32_t type_hist_ = 0;
  uint32_t sent_pos_ = 0;
  uint32_t sent_content_hash_ = 0;
  uint8_t last_word_seen_ = 0;
  uint8_t sent_end_pending_ = 0;

  // ---- number memory state ----
  bool num_in_ = false;
  bool num_just_done_ = false;
  bool num_match_prev_ = false;
  uint8_t num_len_ = 0;
  uint32_t cur_num_hash_ = 0;
  uint8_t cur_num_digits_[24] = {};
  uint32_t prev_num_hash_ = 0;
  uint32_t prev2_num_hash_ = 0;
  uint8_t prev_num_len_ = 0;
  uint8_t prev_num_seen_ = 0;
  uint8_t prev_num_digits_[24] = {};
  uint8_t page_num_seen_ = 0;

  // ---- last decoded class ----
  uint8_t last_class_ = 0;
  uint8_t last_lit_ = 0;

  static inline uint32_t Mix32(uint32_t x) {
    x ^= x >> 16;
    x *= 0x7feb352du;
    x ^= x >> 15;
    x *= 0x846ca68bu;
    x ^= x >> 16;
    return x;
  }
  static inline uint32_t Mix(uint32_t h, uint32_t x) {
    h ^= x + 0x9E3779B9u + (h << 6) + (h >> 2);
    return h;
  }
  static inline uint32_t HashWord(const char* s, size_t n) {
    uint32_t h = 2166136261u;
    for (size_t i = 0; i < n; ++i) {
      h ^= static_cast<uint8_t>(s[i]);
      h *= 16777619u;
    }
    return h ? h : 1u;
  }
  static inline uint32_t StemHash(const char* s, size_t n) {
    size_t m = n;
    if (m > 4 && s[m - 1] == 's') {
      if (m > 5 && s[m - 2] == 'e' && s[m - 3] == 'i') m -= 3;  // ies
      else if (!(m > 3 && s[m - 2] == 's')) m -= 1;
    }
    if (m > 5 && std::memcmp(s + m - 3, "ing", 3) == 0) m -= 3;
    else if (m > 5 && std::memcmp(s + m - 4, "tion", 4) == 0) m -= 4;
    else if (m > 4 && std::memcmp(s + m - 2, "ed", 2) == 0) m -= 2;
    else if (m > 4 && std::memcmp(s + m - 2, "ly", 2) == 0) m -= 2;
    else if (m > 4 && std::memcmp(s + m - 2, "er", 2) == 0) m -= 2;
    if (m < 1) m = 1;
    return HashWord(s, m);
  }

  static void BuildRawTable(uint8_t* t) {
    for (int i = 0; i < 256; ++i) {
      uint8_t c = static_cast<uint8_t>(i);
      // candC involution
      if (c == 0x40u) c = 0x3du;
      else if (c == 0x3du) c = 0x40u;
      else if (c == 0x0cu) c = 0x3fu;
      else if (c == 0x3fu) c = 0x0cu;
      else if (c == 0x07u) c = 0x3au;
      else if (c == 0x3au) c = 0x07u;
      // fx2wrt NextChar permutation (involution)
      if (c >= '{' && c < 127) c = static_cast<uint8_t>(c + ('P' - '{'));
      else if (c >= 'P' && c < 'T') c = static_cast<uint8_t>(c - ('P' - '{'));
      else if ((c >= ':' && c <= '?') || (c >= 'J' && c <= 'O')) c ^= 0x70;
      if (c == 'X' || c == '`') c ^= static_cast<uint8_t>('X' ^ '`');
      t[i] = c;
    }
  }

  void BuildStopHashes() {
    static const char* kStop[] = {
      "the","of","and","in","to","a","is","was","for","that","with","as","on","by",
      "at","from","it","this","be","are","were","or","an","which","also","has","had",
      "not","but","they","he","she","his","her","its","their","we","you","i","one",
      "two","new","first","may","can","will","would","could","should","been","more",
      "than","then","when","where","while","into","over","after","before","between",
      "under","about","such","some","other","these","those","there","here","only",
      "own","same","so","too","very","just","now","all","any","each","most","many",
      "much","no","nor","if","because","during","against","other","another","every",
      "no","up","out","off","down","again","further","once","both","few","several"
    };
    stop_hashes_.clear();
    for (size_t i = 0; i < sizeof(kStop) / sizeof(kStop[0]); ++i) {
      stop_hashes_.push_back(HashWord(kStop[i], std::strlen(kStop[i])));
    }
    std::sort(stop_hashes_.begin(), stop_hashes_.end());
    stop_hashes_.erase(std::unique(stop_hashes_.begin(), stop_hashes_.end()),
                       stop_hashes_.end());
  }
  bool IsStopHash(uint32_t h) const {
    return std::binary_search(stop_hashes_.begin(), stop_hashes_.end(), h);
  }

  void BuildTables(const std::vector<uint8_t>& prime) {
    rank_word_hash_.clear();
    rank_stem_hash_.clear();
    rank_len_.clear();
    rank_stop_.clear();
    BuildStopHashes();
    const size_t n = prime.size();
    size_t start = 0;
    bool in = false;
    for (size_t i = 0; i <= n; ++i) {
      const uint8_t c = (i < n) ? prime[i] : 0;
      if (c >= 'a' && c <= 'z') {
        if (!in) { start = i; in = true; }
      } else if (in) {
        const size_t len = i - start;
        const char* s = reinterpret_cast<const char*>(prime.data() + start);
        const uint32_t wh = HashWord(s, len);
        rank_word_hash_.push_back(wh);
        rank_stem_hash_.push_back(StemHash(s, len));
        rank_len_.push_back(static_cast<uint8_t>(len > 255 ? 255 : len));
        rank_stop_.push_back(IsStopHash(wh) ? 1u : 0u);
        in = false;
        if (rank_word_hash_.size() >= 65360u) break;
      }
    }
    tables_ok_ = !rank_word_hash_.empty();
  }

  void Init(const std::vector<uint8_t>& prime, int mode) {
    mode_ = mode;
    BuildRawTable(raw_to_b_);
    BuildTables(prime);
    ResetAll();
  }

  void ResetAll() {
    wr_need_ = 0; wr_b0_ = 0; wr_b1_ = 0;
    wr_cap_ = false; wr_up_ = false; wr_esc_ = false;
    lit_hash_ = 0; lit_len_ = 0; lit_first_cap_ = false; lit_all_up_ = true;
    std::memset(lit_buf_, 0, sizeof(lit_buf_));
    prev_word_hash_ = prev2_word_hash_ = 0;
    prev_stem_hash_ = prev2_stem_hash_ = 0;
    prev_type_ = prev2_type_ = 0;
    prev_stop_ = prev2_stop_ = 0;
    type_hist_ = 0; sent_pos_ = 0; sent_content_hash_ = 0;
    last_word_seen_ = 0; sent_end_pending_ = 0;
    num_in_ = false; num_just_done_ = false; num_match_prev_ = false;
    num_len_ = 0; cur_num_hash_ = 0;
    std::memset(cur_num_digits_, 0, sizeof(cur_num_digits_));
    prev_num_hash_ = prev2_num_hash_ = 0;
    prev_num_len_ = 0; prev_num_seen_ = 0;
    std::memset(prev_num_digits_, 0, sizeof(prev_num_digits_));
    page_num_seen_ = 0;
    last_class_ = 0; last_lit_ = 0;
    seen_word_.ResetAll();
    seen_num_.ResetAll();
  }

  void ResetPage() {
    type_hist_ = 0; sent_pos_ = 0; sent_content_hash_ = 0;
    sent_end_pending_ = 0;
    prev_word_hash_ = prev2_word_hash_ = 0;
    prev_stem_hash_ = prev2_stem_hash_ = 0;
    prev_type_ = prev2_type_ = 0;
    prev_stop_ = prev2_stop_ = 0;
    lit_hash_ = 0; lit_len_ = 0;
    last_word_seen_ = 0;
    prev_num_hash_ = prev2_num_hash_ = 0;
    prev_num_len_ = 0; prev_num_seen_ = 0;
    num_in_ = false; num_just_done_ = false; num_match_prev_ = false;
    num_len_ = 0; cur_num_hash_ = 0;
    page_num_seen_ = 0;
    std::memset(prev_num_digits_, 0, sizeof(prev_num_digits_));
    seen_word_.NextPage();
    seen_num_.NextPage();
  }

  bool ContextActive() const {
    if (!mode_) return false;
    if ((mode_ & ~1) == 0) return num_in_ || num_just_done_;
    return true;
  }

  // Context hash for the NEXT byte, computed from state before the byte.
  uint32_t ContextHash(uint32_t cur_wm_hash, uint32_t cur_wm_len) const {
    if (!mode_) return 0;
    if ((mode_ & 1) && (num_in_ || num_just_done_)) {
      uint32_t h = 0x1B873593u;
      if (num_in_) {
        const uint8_t pred = (num_len_ < prev_num_len_) ? prev_num_digits_[num_len_] : 0xFFu;
        h = Mix(h, 0x100u + num_len_);
        h = Mix(h, 0x200u + pred);
        h = Mix(h, 0x300u + (num_match_prev_ ? 1u : 0u));
        h = Mix(h, 0x400u + prev_num_len_);
        if (mode_ & 8) h = Mix(h, 0x500u + prev_num_seen_);
      } else {
        h = Mix(h, 0x600u + prev_num_len_);
        h = Mix(h, 0x700u + last_class_);
        if (mode_ & 8) h = Mix(h, 0x800u + prev_num_seen_);
      }
      if (mode_ & 4) h = Mix(h, 0x900u + (type_hist_ & 0xFFu));
      return Mix32(h);
    }
    if (mode_ & (2 | 4 | 8 | 16)) {
      uint32_t h = 0x9E3779B9u;
      if (mode_ & 2) {
        h = Mix(h, prev_word_hash_ + 0x11u);
        h = Mix(h, cur_wm_hash + 0x22u);
        h = Mix(h, (cur_wm_len << 8) + 0x33u);
        h = Mix(h, 0x44u + prev_type_);
      }
      if (mode_ & 4) {
        h = Mix(h, 0x55u + (type_hist_ & 0xFFFu));
        h = Mix(h, 0x66u + (sent_pos_ > 15u ? 15u : sent_pos_));
        h = Mix(h, prev_stem_hash_ + 0x77u);
        h = Mix(h, 0x88u + prev_stop_);
      }
      if (mode_ & 8) {
        h = Mix(h, 0x99u + last_word_seen_);
        h = Mix(h, 0xAAu + prev_num_seen_);
      }
      if (mode_ & 16) {
        h = Mix(h, sent_content_hash_);
        h = Mix(h, cur_wm_hash + 0xBBu);
      }
      if (!(mode_ & (2 | 4))) h = Mix(h, cur_wm_hash + 0xCCu);
      return Mix32(h);
    }
    return 0;
  }

  // ---- stream parser ----
  void UpdateByte(uint8_t raw) {
    if (!mode_) return;
    const uint8_t b = raw_to_b_[raw];
    // Consume the one-byte post-number marker; EndNumber may set it again.
    num_just_done_ = false;
    if ((mode_ & ~1) == 0) {
      UpdateByteNumberOnly(b);
      return;
    }
    ProcessB(b);
  }

  // Number-only fast path: digits are literal bytes in the body stream, so no
  // full WRT/word decode is needed (the word parser is skipped entirely).
  void UpdateByteNumberOnly(uint8_t b) {
    if (b >= '0' && b <= '9') {
      OnDigit(static_cast<uint8_t>(b - '0'));
      last_class_ = 2;
      last_lit_ = b;
      return;
    }
    EndNumber();
    if (b >= 0x80u) {
      if (wr_need_ == 0) {
        if (b > 0xcfu) wr_need_ = 1;
        else last_class_ = 1;
      } else if (wr_need_ == 1) {
        if (b > 0xcfu) wr_need_ = 2;
        else { wr_need_ = 0; last_class_ = 1; }
      } else {
        wr_need_ = 0;
        last_class_ = 1;
      }
      return;
    }
    if (wr_need_ != 0) wr_need_ = 0;
    if (b == 0x0cu || b == 0x07u || b == 0x40u || b == 0x06u) return;
    if (b == '.' || b == '!' || b == '?') last_class_ = 4;
    else if (b == '\n') last_class_ = 5;
    else if (b == ' ' || b == '\t' || b == '\r') last_class_ = 3;
    else if (b == '[' || b == ']' || b == '{' || b == '}' || b == '<' || b == '>')
      last_class_ = 6;
    else last_class_ = 4;
  }

  int DecodeRank(uint8_t b0, uint8_t b1, uint8_t b2, int nbytes) const {
    if (nbytes == 1) {
      if (b0 < 0x80u || b0 > 0xcfu) return -1;
      return static_cast<int>(b0 - 0x80u);
    }
    if (nbytes == 2) {
      if (b0 < 0xd0u || b1 < 0x80u || b1 > 0xcfu) return -1;
      return 80 + static_cast<int>(b0 - 0xd0u) * 80 + static_cast<int>(b1 - 0x80u);
    }
    if (b2 < 0x80u || b2 > 0xcfu) return -1;
    if (b1 <= 0xefu) {
      if (b0 < 0xf0u || b1 < 0xd0u) return -1;
      return 3920 + static_cast<int>(b0 - 0xf0u) * 2560 +
             static_cast<int>(b1 - 0xd0u) * 80 + static_cast<int>(b2 - 0x80u);
    }
    if (b0 < 0xf0u || b1 < 0xf0u) return -1;
    return 44880 + static_cast<int>(b0 - 0xf0u) * 1280 +
           static_cast<int>(b1 - 0xf0u) * 80 + static_cast<int>(b2 - 0x80u);
  }

  void ProcessB(uint8_t b) {
    if (wr_esc_) {
      wr_esc_ = false;
      OnLiteralChar(b);
      return;
    }
    if (b == 0x0cu) { wr_up_ = false; wr_esc_ = true; return; }
    if (b == 0x07u) { wr_up_ = true; return; }
    if (b == 0x40u) { wr_cap_ = true; return; }
    if (b == 0x06u) { wr_up_ = false; return; }
    if (b >= 0x80u) {
      if (wr_need_ == 0) {
        if (b <= 0xcfu) { OnCodeword(b, 0, 0, 1); }
        else { wr_b0_ = b; wr_need_ = 1; }
      } else if (wr_need_ == 1) {
        wr_b1_ = b;
        if (b > 0xcfu) { wr_need_ = 2; }
        else { OnCodeword(wr_b0_, b, 0, 2); wr_need_ = 0; }
      } else {
        OnCodeword(wr_b0_, wr_b1_, b, 3);
        wr_need_ = 0;
        wr_b1_ = 0;
      }
      return;
    }
    if (wr_need_ != 0) wr_need_ = 0;  // resynced after malformed sequence
    const bool is_letter = (b >= 'a' && b <= 'z') || (b >= 'A' && b <= 'Z');
    if (!is_letter) wr_up_ = false;
    uint8_t c = b;
    if (wr_cap_ || wr_up_) {
      if (b >= 'a' && b <= 'z') c = static_cast<uint8_t>(b - 32);
    }
    wr_cap_ = false;
    OnLiteralChar(c);
  }

  void OnCodeword(uint8_t b0, uint8_t b1, uint8_t b2, int nbytes) {
    EndNumber();
    if (lit_len_) FinishLiteralWord();
    const int r = DecodeRank(b0, b1, b2, nbytes);
    uint32_t wh, stem;
    uint8_t len, stop;
    if (r >= 0 && static_cast<size_t>(r) < rank_word_hash_.size()) {
      wh = rank_word_hash_[static_cast<size_t>(r)];
      stem = rank_stem_hash_[static_cast<size_t>(r)];
      len = rank_len_[static_cast<size_t>(r)];
      stop = rank_stop_[static_cast<size_t>(r)];
    } else {
      wh = Mix32(0x80000000u ^ static_cast<uint32_t>(b0) ^
                 (static_cast<uint32_t>(b1) << 8) ^ (static_cast<uint32_t>(b2) << 16));
      stem = Mix32(wh ^ 0x5bd1e995u);
      len = 1;
      stop = 0;
    }
    const uint8_t type = wr_cap_ ? 2u : (wr_up_ ? 3u : 1u);
    wr_cap_ = false;
    last_class_ = 1;
    OnWord(wh, stem, type, len, stop);
  }

  void OnLiteralChar(uint8_t c) {
    if (c >= '0' && c <= '9') {
      if (lit_len_) FinishLiteralWord();
      OnDigit(static_cast<uint8_t>(c - '0'));
      last_class_ = 2;
      last_lit_ = c;
      sent_end_pending_ = 0;
      return;
    }
    EndNumber();
    if ((c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z')) {
      const bool up = (c >= 'A' && c <= 'Z');
      const uint8_t lc = up ? static_cast<uint8_t>(c + 32) : c;
      if (lit_len_ == 0) {
        lit_hash_ = 2166136261u;
        lit_first_cap_ = up;
        lit_all_up_ = up;
      } else if (!up) {
        lit_all_up_ = false;
      }
      lit_hash_ = (lit_hash_ ^ lc) * 16777619u;
      if (lit_len_ < 24) lit_buf_[lit_len_] = static_cast<char>(lc);
      if (lit_len_ < 255) ++lit_len_;
      last_class_ = 1;
      last_lit_ = lc;
      if (sent_end_pending_) {
        sent_end_pending_ = 0;  // abbreviation/decimal continuation? keep sent
      }
      return;
    }
    if (lit_len_) FinishLiteralWord();
    last_lit_ = c;
    // sentence / paragraph markers
    if (c == '.' || c == '!' || c == '?') {
      sent_end_pending_ = 1;
      last_class_ = 4;
    } else if (c == '\n') {
      sent_end_pending_ = 0;
      EndSentence();
      last_class_ = 5;
    } else {
      if (sent_end_pending_) {
        sent_end_pending_ = 0;
        if (c == ' ' || c == '\t' || c == '\r' || c == '\'' || c == '"' ||
            c == '[' || c == ']' || c == ')' || c == '(') {
          EndSentence();
        }
      }
      if (c == ' ' || c == '\t' || c == '\r') last_class_ = 3;
      else if (c == '[' || c == ']' || c == '{' || c == '}' || c == '<' || c == '>')
        last_class_ = 6;
      else last_class_ = 4;
    }
  }

  void EndSentence() {
    type_hist_ = 0;
    sent_pos_ = 0;
    sent_content_hash_ = 0;
  }

  void FinishLiteralWord() {
    const uint32_t wh = lit_hash_ ? lit_hash_ : 1u;
    const size_t slen = lit_len_ < 24 ? lit_len_ : 24;
    const uint32_t stem = StemHash(lit_buf_, slen);
    const uint8_t len = lit_len_;
    const uint8_t type = (lit_len_ > 1 && lit_all_up_) ? 3u : (lit_first_cap_ ? 2u : 1u);
    const uint8_t stop = IsStopHash(wh) ? 1u : 0u;
    lit_len_ = 0;
    lit_hash_ = 0;
    OnWord(wh, stem, type, len, stop);
  }

  void OnWord(uint32_t wh, uint32_t stem, uint8_t type, uint8_t len, uint8_t stop) {
    last_class_ = 1;
    sent_content_hash_ = Mix(sent_content_hash_, wh + 0x2545F491u);
    if (sent_pos_ < 63u) ++sent_pos_;
    uint32_t cls;
    if (stop) cls = 0;
    else if (type == 2) cls = 2;
    else if (type == 3) cls = 3;
    else cls = 1;
    type_hist_ = ((type_hist_ << 2) | cls) & 0xFFFu;
    const uint8_t seen = seen_word_.Touch(wh);
    prev2_word_hash_ = prev_word_hash_;
    prev2_stem_hash_ = prev_stem_hash_;
    prev2_type_ = prev_type_;
    prev2_stop_ = prev_stop_;
    prev_word_hash_ = wh;
    prev_stem_hash_ = stem;
    prev_type_ = type;
    prev_stop_ = stop;
    last_word_seen_ = seen > 3u ? 3u : seen;
    (void)len;
  }

  void OnDigit(uint8_t d) {
    if (!num_in_) {
      num_in_ = true;
      num_len_ = 0;
      cur_num_hash_ = 2166136261u;
      num_match_prev_ = (prev_num_len_ != 0);
    }
    if (num_match_prev_) {
      if (num_len_ >= prev_num_len_ || (d + '0') != prev_num_digits_[num_len_])
        num_match_prev_ = false;
    }
    cur_num_hash_ = (cur_num_hash_ ^ d) * 16777619u;
    if (num_len_ < 24) cur_num_digits_[num_len_] = static_cast<uint8_t>(d + '0');
    if (num_len_ < 255) ++num_len_;
  }

  void EndNumber() {
    if (!num_in_) return;
    const uint32_t nh = Mix32(cur_num_hash_ ^ (static_cast<uint32_t>(num_len_) << 24) ^
                              0xA5A5A5A5u);
    prev2_num_hash_ = prev_num_hash_;
    prev_num_hash_ = nh;
    prev_num_len_ = num_len_ < 24 ? num_len_ : 24;
    std::memcpy(prev_num_digits_, cur_num_digits_, prev_num_len_);
    prev_num_seen_ = seen_num_.Touch(nh);
    num_in_ = false;
    num_just_done_ = true;
    num_match_prev_ = false;
    (void)page_num_seen_;
  }
};

#endif  // P7_ONLINE_MEMORY_HPP_

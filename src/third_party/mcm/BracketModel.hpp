/* Compressonium modifications Copyright (c) 2026 LABORATORI RAZZULLIX SRL
   <https://laboratorirazzullix.it>. Released under GPL-3.0-or-later.
   See COPYRIGHT and THIRD_PARTY_NOTICES.md. */
/*	MCM file compressor

  Copyright (C) 2016, Google Inc.
  Authors: Mathieu Chartier

  LICENSE

    This file is part of the MCM file compressor.

    MCM is free software: you can redistribute it and/or modify
    it under the terms of the GNU General Public License as published by
    the Free Software Foundation, either version 3 of the License, or
    (at your option) any later version.

    MCM is distributed in the hope that it will be useful,
    but WITHOUT ANY WARRANTY; without even the implied warranty of
    MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE.  See the
    GNU General Public License for more details.

    You should have received a copy of the GNU General Public License
    along with MCM.  If not, see <http://www.gnu.org/licenses/>.
*/

#ifndef _BRACKET_MODEL_HPP_
#define _BRACKET_MODEL_HPP_

#include <algorithm>
#include <cstring>

#include "Reorder.hpp"
#include "UTF8.hpp"

// Keep track of last special char + o0
class LastSpecialCharModel {
public:
  bool important_map_[256] = {};
  uint8_t last_important_char_ = 0;
  size_t* opts_ = 0;

  void Init(const ReorderMap<uint8_t, 256>& reorder) {
    last_important_char_ = 0;
    std::fill_n(important_map_, 256, false);
  }

  void SetOpts(size_t* opts) {
    opts_ = opts;
  }

  void Update(uint8_t c) {
    if (important_map_[c]) {
      last_important_char_ = c;
    }
  }

  uint32_t GetHash() const {
    uint32_t hash = static_cast<uint32_t>(last_important_char_) * 71231;
    return hash + 123119912;
  }
};

class BracketModel {
private:
  static constexpr size_t kStackSize = 256;
  uint8_t stack_[kStackSize];
  bool special_map_[256];
  size_t stack_pos_ = 0;
  uint32_t len_ = 0;
  uint32_t last_char_ = 0;
  size_t* opts_ = 0;
  uint32_t last_notable_ = 0;
  ReorderMap<uint8_t, 256> reorder_;
  static constexpr size_t kLineBuf = 512;
  uint8_t cur_line_[kLineBuf] = {};
  uint8_t prev_line_[kLineBuf] = {};
  size_t col_ = 0, prev_len_ = 0;
  uint8_t nl_ = 0, tab_ = 0;
  bool cur_tab_ = false, prev_tab_ = false;

  void Push(uint8_t c) {
    if (stack_pos_ >= kStackSize) {
      stack_pos_ = 0;
    }
    stack_[stack_pos_++] = c;
  }

  uint8_t StackPop() {
    return (stack_pos_ == 0) ? 0 : stack_[--stack_pos_];
  }

  uint8_t StackTop() const {
    return stack_pos_ == 0 ? '\0' : stack_[stack_pos_ - 1];
  }

public:
  void Update(uint8_t c) {
    const int enabled_brackets = 0xF;
    if (
      (c == reorder_['['] && (enabled_brackets & 1)) ||
      (c == reorder_['('] && (enabled_brackets & 2)) ||
      (c == reorder_['{'] && (enabled_brackets & 4)) ||
      (c == reorder_['<'] && (enabled_brackets & 8)) ||
      special_map_[c]
      ) {
      len_ = 0;
      Push(c);
    } else if (c == reorder_[']'] && (enabled_brackets & 1)) {
      len_ = 0;
      if (StackPop() != reorder_['[']) {
        stack_pos_ = 0;
      }
    } else if (c == reorder_[')'] && (enabled_brackets & 2)) {
      len_ = 0;
      if (StackPop() != reorder_['(']) {
        stack_pos_ = 0;
      }
    } else if (c == reorder_['}'] && (enabled_brackets & 4)) {
      len_ = 0;
      if (StackPop() != reorder_['{']) {
        stack_pos_ = 0;
      }
    } else if (c == reorder_['>'] && (enabled_brackets & 8)) {
      len_ = 0;
      if (StackPop() != reorder_['<']) {
        stack_pos_ = 0;
      }
    } else {
      ++len_;
    }
    last_char_ = c;
    if (c == tab_) cur_tab_ = true;
    if (c == nl_) {
      memcpy(prev_line_, cur_line_, std::min(col_, kLineBuf));
      prev_len_ = std::min(col_, kLineBuf);
      memset(cur_line_, 0, std::min(col_, kLineBuf));
      col_ = 0;
      prev_tab_ = cur_tab_;
      cur_tab_ = false;
    } else {
      if (col_ < kLineBuf) cur_line_[col_] = c;
      ++col_;
    }
  }

  void SetOpts(size_t* opts) {
    opts_ = opts;
  }

  uint32_t GetPrevLineHash() const {
    const uint32_t above = (col_ < prev_len_) ? prev_line_[col_] : 0;
    const uint32_t above_left = (col_ > 0 && col_ - 1 < prev_len_) ? prev_line_[col_ - 1] : 0;
    uint32_t hash = last_char_;
    hash = hash * 16777619u ^ (above + 1u);
    hash = hash * 16777619u ^ (above_left + 1u);
    hash = hash * 16777619u ^ std::min<uint32_t>((uint32_t)col_, 255u);
    return hash;
  }

  uint32_t GetPrevLineHashVariant(int mode) const {
    const uint32_t above = (col_ < prev_len_) ? prev_line_[col_] : 0;
    const uint32_t above_left = (col_ > 0 && col_ - 1 < prev_len_) ? prev_line_[col_ - 1] : 0;
    const uint32_t above_right = (col_ + 1 < prev_len_) ? prev_line_[col_ + 1] : 0;
    uint32_t hash = (mode == 5 || mode == 7) ? 0u : last_char_;
    hash = hash * 16777619u ^ (above + 1u);
    hash = hash * 16777619u ^ (above_left + 1u);
    if (mode == 5 || mode == 6) hash = hash * 16777619u ^ (above_right + 1u);
    if (mode == 8) hash = hash * 16777619u ^ (std::min<uint32_t>((uint32_t)col_, 255u) |
                                              (std::min<uint32_t>((uint32_t)prev_len_, 255u) << 8));
    else hash = hash * 16777619u ^ std::min<uint32_t>((uint32_t)col_, 255u);
    return hash;
  }

  uint32_t GetHash() const {
    uint32_t hash = last_char_;
    hash = (hash << 8) | StackTop();
    // hash = (hash << 8) | last_notable_;
    hash = (hash << 1) | std::min(len_, 1u);
    if (prev_tab_ || cur_tab_) {
      const uint32_t above = (col_ < prev_len_) ? prev_line_[col_] : 0;
      const uint32_t above_left = (col_ > 0 && col_ - 1 < prev_len_) ? prev_line_[col_ - 1] : 0;
      hash = hash * 16777619u ^ (above * 257u + above_left);
      hash = hash * 16777619u ^ (std::min<uint32_t>((uint32_t)col_, 255u));
    }
    return hash;
  }

  void Init(const ReorderMap<uint8_t, 256>& reorder) {
    stack_pos_ = 0;
    len_ = 0;
    last_char_ = 0;
    last_notable_ = 0;
    reorder_ = reorder;
    nl_ = reorder_['\n'];
    tab_ = reorder_['\t'];
    col_ = 0; prev_len_ = 0;
    cur_tab_ = prev_tab_ = false;
    std::fill_n(cur_line_, kLineBuf, 0);
    std::fill_n(prev_line_, kLineBuf, 0);
    std::fill_n(special_map_, 256, false);
    uint8_t chars[] = { 42,62,36,92,34,72,10 };
    for (auto c : chars) special_map_[reorder[c]] = true;
    // for (size_t i = 0; i < 10; ++i) if (opts_[i]) special_map_[reorder[opts_[i]]] = true;
  }
};

#endif
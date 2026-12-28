/* Compressonium modifications Copyright (c) 2026 LABORATORI RAZZULLIX SRL
   <https://laboratorirazzullix.it>. Released under GPL-3.0-or-later.
   See COPYRIGHT and THIRD_PARTY_NOTICES.md. */
/* M4b: fixed-buffer causal page/field-role FSM tailored to the actual NEI9
   preprocessed comb stream.  The stream has literal </page>\n boundaries,
   single/double bracketed wiki links, single/double linked templates,
   line-start == headings, and rare <...> tags.  Starts in BODY; resets structural
   state at </page>\n and marks the following first line as title/meta.
   Coarse role (3 bits):
     0 header/out (dictionary header bytes)
     1 title/heading metadata line
     2 body prose
     3 wiki/external link
     4 template/table/brace region
     5 markup tag
   The filtered CM byte stream is parsed directly: structural bytes are never
   dictionary-coded or escaped, so no dictionary word expansion is required.
   No heap work per byte; deterministic and reversible model-only gating. */
#ifndef ROLE_MODEL_HPP_
#define ROLE_MODEL_HPP_

#include <cstdint>
#include "Reorder.hpp"
#include "Util.hpp"

class RoleModel {
public:
  enum RoleId {
    kRoleOut = 0,
    kRolePageHdr,
    kRoleTitle,
    kRoleHdrId,
    kRoleHdrTime,
    kRoleHdrUser,
    kRoleHdrComment,
    kRoleTextAttr,
    kRoleBodyProse,
    kRoleBodyLink,
    kRoleBodyCat,
    kRoleBodyTemplate,
    kRoleBodyTag,
    kRoleBodyHeading,
    kRolePostText,
    kRoleUnused
  };

  void Init(const ReorderMap<uint8_t, 256>& reorder, bool dict_stream, bool wrt_perm = false) {
    reorder_ = reorder;
    dict_stream_ = dict_stream;
    wrt_perm_ = wrt_perm;
    header_state_ = dict_stream_ ? 0 : 2;
    header_got_ = 0;
    header_size_ = 0;
    header_remaining_ = 0;
    ResetData();
  }

  void ResetPage() {
    if (header_state_ != 2) return;
    link_depth_ = 0;
    brace_depth_ = 0;
    in_tag_ = false;
    tag_len_ = 0;
    page_pending_nl_ = false;
    page_start_ = true;
    line_start_ = false;
    heading_cand_ = 0;
    heading_ = false;
    coarse_role_ = 1;
    role_dirty_ = false;
  }

  ALWAYS_INLINE uint8_t CoarseRole() const {
    return coarse_role_;
  }

  ALWAYS_INLINE uint8_t Role() const {
    switch (coarse_role_) {
      case 0: return kRoleOut;
      case 1: return kRoleTitle;
      case 3: return kRoleBodyLink;
      case 4: return kRoleBodyTemplate;
      case 5: return kRoleBodyTag;
      default: return kRoleBodyProse;
    }
  }

  ALWAYS_INLINE static uint8_t WrtUnpermute(uint8_t c) {
    // Self-inverse byte permutation from fx2wrt preprocessor::encode_text.
    if (c >= '{' && c < 127) c = static_cast<uint8_t>(c + ('P' - '{'));
    else if (c >= 'P' && c < 'T') c = static_cast<uint8_t>(c - ('P' - '{'));
    else if ((c >= ':' && c <= '?') || (c >= 'J' && c <= 'O')) c ^= 0x70;
    if (c == 'X' || c == '`') c ^= static_cast<uint8_t>('X' ^ '`');
    return c;
  }

  ALWAYS_INLINE void Update(uint8_t c) {
    uint8_t raw = reorder_.Backward(c);
    if (UNLIKELY(wrt_perm_)) raw = WrtUnpermute(raw);
    if (dict_stream_ && UNLIKELY(header_state_ != 2)) {
      UpdateHeader(raw);
      return;
    }
    if (LIKELY(!in_tag_ && !page_pending_nl_ && !line_start_ && !page_start_ &&
               raw != '<' && raw != '[' && raw != ']' &&
               raw != '{' && raw != '}' && raw != '\n')) {
      return;
    }
    ProcessByte(raw);
    if (UNLIKELY(role_dirty_)) {
      coarse_role_ = ComputeCoarseRole();
      role_dirty_ = false;
    }
  }

private:
  inline void ResetData() {
    link_depth_ = 0;
    brace_depth_ = 0;
    in_tag_ = false;
    tag_len_ = 0;
    page_pending_nl_ = false;
    page_start_ = false;
    line_start_ = false;
    heading_cand_ = 0;
    heading_ = false;
    coarse_role_ = (header_state_ == 2) ? 2 : 0;
    role_dirty_ = false;
  }

  ALWAYS_INLINE void UpdateHeader(uint8_t raw) {
    if (header_state_ == 0) {
      header_size_ = (header_size_ << 8) | raw;
      if (++header_got_ == 4) {
        if (header_size_ <= 4 || header_size_ < 11) {
          header_state_ = 2;
          ResetData();
        } else {
          header_remaining_ = header_size_ - 4;
          header_state_ = 1;
        }
      }
      return;
    }
    if (--header_remaining_ == 0) {
      header_state_ = 2;
      ResetData();
    }
  }

  ALWAYS_INLINE uint8_t ComputeCoarseRole() const {
    if (in_tag_) return 5;
    if (link_depth_ > 0) return 3;
    if (brace_depth_ > 0) return 4;
    if (page_start_ || heading_) return 1;
    return 2;
  }

  ALWAYS_INLINE void StartTag(uint8_t raw) {
    in_tag_ = true;
    tag_len_ = 0;
    tag_buf_[tag_len_++] = raw;
    role_dirty_ = true;
    line_start_ = false;
    heading_cand_ = 0;
  }

  ALWAYS_INLINE void TagByte(uint8_t raw) {
    if (raw == '>') {
      const bool page_close = (tag_len_ == 6 &&
        tag_buf_[0] == '<' && tag_buf_[1] == '/' &&
        tag_buf_[2] == 'p' && tag_buf_[3] == 'a' &&
        tag_buf_[4] == 'g' && tag_buf_[5] == 'e');
      in_tag_ = false;
      tag_len_ = 0;
      page_pending_nl_ = page_close;
      role_dirty_ = true;
      return;
    }
    if (tag_len_ < 7) tag_buf_[tag_len_++] = raw;
  }

  inline void ProcessByte(uint8_t raw) {
    if (UNLIKELY(page_pending_nl_)) {
      if (raw == '\n') {
        page_pending_nl_ = false;
        link_depth_ = 0;
        brace_depth_ = 0;
        in_tag_ = false;
        tag_len_ = 0;
        heading_ = false;
        heading_cand_ = 0;
        page_start_ = true;
        line_start_ = false;
        role_dirty_ = true;
        return;
      }
      page_pending_nl_ = false;
    }
    if (UNLIKELY(in_tag_)) {
      TagByte(raw);
      return;
    }
    if (raw == '\n') {
      if (heading_) {
        heading_ = false;
        role_dirty_ = true;
      }
      page_start_ = false;
      line_start_ = true;
      heading_cand_ = 0;
      return;
    }
    if (raw == '<') {
      StartTag(raw);
      return;
    }
    if (raw == '[') {
      if (link_depth_ < 255) ++link_depth_;
      if (link_depth_ == 1) role_dirty_ = true;
      page_start_ = false;
      line_start_ = false;
      heading_cand_ = 0;
      return;
    }
    if (raw == ']') {
      if (link_depth_ > 0) --link_depth_;
      if (link_depth_ == 0) role_dirty_ = true;
      page_start_ = false;
      line_start_ = false;
      heading_cand_ = 0;
      return;
    }
    if (raw == '{') {
      if (brace_depth_ < 255) ++brace_depth_;
      if (brace_depth_ == 1) role_dirty_ = true;
      page_start_ = false;
      line_start_ = false;
      heading_cand_ = 0;
      return;
    }
    if (raw == '}') {
      if (brace_depth_ > 0) --brace_depth_;
      if (brace_depth_ == 0) role_dirty_ = true;
      page_start_ = false;
      line_start_ = false;
      heading_cand_ = 0;
      return;
    }
    if (page_start_) {
      line_start_ = false;
      heading_cand_ = 0;
      return;
    }
    if (line_start_) {
      if (raw == '=') {
        ++heading_cand_;
        if (heading_cand_ >= 2) {
          if (!heading_) {
            heading_ = true;
            role_dirty_ = true;
          }
          line_start_ = false;
        }
        return;
      }
      line_start_ = false;
      heading_cand_ = 0;
      return;
    }
    if (raw == '=') {
      heading_cand_ = 0;
    }
  }

  ReorderMap<uint8_t, 256> reorder_;
  uint8_t tag_buf_[8] = {};
  uint8_t tag_len_ = 0;
  uint8_t link_depth_ = 0;
  uint8_t brace_depth_ = 0;
  uint8_t heading_cand_ = 0;
  uint8_t coarse_role_ = 2;
  uint8_t header_state_ = 2;
  uint8_t header_got_ = 0;
  uint32_t header_size_ = 0;
  uint32_t header_remaining_ = 0;
  bool dict_stream_ = false;
  bool wrt_perm_ = false;
  bool in_tag_ = false;
  bool page_pending_nl_ = false;
  bool page_start_ = false;
  bool line_start_ = false;
  bool heading_ = false;
  bool role_dirty_ = false;
};

#endif  // ROLE_MODEL_HPP_

/* Compressonium modifications Copyright (c) 2026 LABORATORI RAZZULLIX SRL
   <https://laboratorirazzullix.it>. Released under GPL-3.0-or-later.
   See COPYRIGHT and THIRD_PARTY_NOTICES.md. */
/*	MCM file compressor

  Copyright (C) 2013, Google Inc.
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

#ifndef _CM_HPP_
#define _CM_HPP_

#include <cstdlib>
#include <type_traits>
#include <vector>

#include "BracketModel.hpp"
#include "RoleModel.hpp"
#include "Detector.hpp"
#include "DivTable.hpp"
#include "Entropy.hpp"
#include "Huffman.hpp"
#include "Log.hpp"
#include "MatchModel.hpp"
#include "Memory.hpp"
#include "Mixer.hpp"
#include "Model.hpp"
#include "ProbMap.hpp"
#include "Range.hpp"
#include "Reorder.hpp"
#include "StateMap.hpp"
#include "Util.hpp"
#include "WordModel.hpp"
#include "WordLabelModel.h"
#include "DmcModel.hpp"
#include "P7OnlineMemory.hpp"
#include "SSE.hpp"

// Selected gating variant: skip the text-profile Order7 hash lookup on
// non-markup, no-match bytes (equivalent to the tested mask 256).
// Build with -DMCM_SKIP_TEXT_ORDER7=0 to reproduce the original behavior.
#ifndef MCM_SKIP_TEXT_ORDER7
#define MCM_SKIP_TEXT_ORDER7 1
#endif

namespace cm {
  // Flags for which models are enabled.
  enum ModelType {
    kModelOrder0,
    kModelOrder1,
    kModelOrder2,
    kModelOrder3,
    kModelOrder4,

    kModelOrder5,
    kModelOrder6,
    kModelOrder7,
    kModelOrder8,
    kModelOrder9,

    kModelOrder10,
    kModelOrder11,
    kModelOrder12,
    kModelBracket,
    kModelSparse2,

    kModelSparse3,
    kModelSparse4,
    kModelSparse23,
    kModelSparse34,
    kModelWord1,

    kModelWord2,
    kModelWord12,
    kModelInterval,
    kModelInterval2,
    kModelInterval3,
    kModelSpecialChar,

    kModelQzWordSkip,
    kModelQzInd1,
    kModelQzW1O2,
    kModelInd0,
    kModelP7CTX,

    kModelCount,
  };

  class CMProfile {
    static constexpr size_t kMaxOrder = 12;
  public:
    ALWAYS_INLINE bool ModelEnabled(ModelType model, ModelType*& out) const {
      bool enabled = ModelEnabled(model);
      if (enabled && out != nullptr) *(out++) = model;
      return enabled;
    }
    ALWAYS_INLINE bool ModelEnabled(ModelType model) const {
      return (enabled_models_ & (1U << static_cast<uint32_t>(model))) != 0;
    }

    ALWAYS_INLINE void EnableModel(ModelType model) {
      enabled_models_ |= 1 << static_cast<size_t>(model);
      CalculateMaxOrder();
    }

    ALWAYS_INLINE void DisableModel(ModelType model) {
      enabled_models_ &= ~(uint64_t(1) << static_cast<size_t>(model));
      CalculateMaxOrder();
    }

    template <typename T>
    void EnableModels(const T* models, size_t count) {
      for (size_t i = 0; i < count; ++i) {
        EnableModel(static_cast<ModelType>(models[i]));
      }
    }

    void CalculateMaxOrder() {
      max_model_order_ = 0;
      for (size_t order = 0; order <= kMaxOrder; ++order) {
        if (ModelEnabled(static_cast<ModelType>(kModelOrder0 + order))) {
          max_model_order_ = order;
        }
      }
      max_order_ = std::max(max_model_order_, match_model_order_);
    }

    void SetMinLZPLen(size_t len) {
      min_lzp_len_ = len;
    }

    size_t MinLZPLen() const {
      return min_lzp_len_;
    }

    void SetMatchModelOrder(size_t order) {
      match_model_order_ = order ? order - 1 : 0;
      max_order_ = std::max(max_model_order_, match_model_order_);
    }

    size_t MatchModelOrder() const {
      return match_model_order_;
    }

    size_t MaxModelOrder() const {
      return max_model_order_;
    }

    size_t MaxOrder() const {
      return max_order_;
    }

    void SetMissFastPath(size_t len) {
      miss_fast_path_ = len;
    }

    size_t MissFastPath() {
      return miss_fast_path_;
    }

    static CMProfile CreateSimple(size_t inputs, size_t min_lzp_len = 10) {
      CMProfile base;
      base.EnableModel(kModelOrder0);
      size_t idx = 0;
      if (inputs > idx++) base.EnableModel(kModelOrder0);
      if (inputs > idx++) base.EnableModel(kModelOrder1);
      if (inputs > idx++) base.EnableModel(kModelOrder2);
      if (inputs > idx++) base.EnableModel(kModelOrder3);
      if (inputs > idx++) base.EnableModel(kModelOrder4);
      if (inputs > idx++) base.EnableModel(kModelOrder6);
      if (inputs > idx++) base.EnableModel(kModelOrder7);
      if (inputs > idx++) base.EnableModel(kModelOrder8);
      if (inputs > idx++) base.EnableModel(kModelOrder9);
      base.SetMatchModelOrder(8);
      base.SetMinLZPLen(min_lzp_len);
      return base;
    }

  private:
    // Parameters.
    uint64_t enabled_models_ = 0;
    size_t min_lzp_len_ = 0xFFFFFFFF;
    size_t miss_fast_path_ = 0xFFFFFFFF;

    // Calculated.
    size_t max_model_order_ = 0;
    size_t match_model_order_ = 0;
    size_t max_order_ = 0;
  };

  class ByteStateMap {
  public:
    ALWAYS_INLINE static bool IsLeaf(uint32_t state) {
      return (state >> 8) != 0;
    }

    ALWAYS_INLINE uint32_t Next(uint32_t state, uint32_t bit) const {
      return next_[state][bit];
    }

    ALWAYS_INLINE uint32_t GetBits(uint32_t state) {
      return bits_[state];
    }

    ALWAYS_INLINE void SetBits(uint32_t state, uint32_t bits) {
      bits_[state] = bits;
    }

    void SetNext(uint32_t state, uint32_t bit, uint32_t next) {
      next_[state][bit] = next;
    }

  private:
    uint16_t next_[256][2] = {};
    uint8_t bits_[256] = {};
  };

  class VoidHistoryWriter {
  public:
    uint32_t end() { return 0u; }
    void emplace(uint32_t e, uint32_t a, uint32_t b) {}
  };

  template <size_t kInputs, bool kUseSSE, typename HistoryType = VoidHistoryWriter>
  class CM : public Compressor {
  public:
    ~CM() {
      if (wl_state_ != nullptr) {
        word_label::Destroy(wl_state_);
        wl_state_ = nullptr;
      }
    }
    // Internal set of special profiles.
    enum DataProfile {
      kProfileText,
      kProfileBinary,
      kProfileSimple,
      kProfileCount,
    };

    // Flags
    static const bool kStatistics = false;
    static const bool kFastStats = true;
    static const bool kFixedProbs = false;
    static const bool kUseLZP = true;
    static const bool kUseLZPSSE = true;
    // Prefetching related flags.
    static const bool kUsePrefetch = true;
    static const bool kPrefetchMatchModel = true;
    static const bool kPrefetchWordModel = true;
    static const bool kFixedMatchProbs = false;

    // SS table
    static const uint32_t kShift = 12;
    static const int kMaxValue = 1 << kShift;
    static const int kMinST = -kMaxValue / 2;
    static const int kMaxST = kMaxValue / 2;
    typedef ss_table<short, kMaxValue, kMinST, kMaxST, 8> SSTable;
    SSTable table_;

    typedef safeBitModel<unsigned short, kShift, 5, 15> BitModel;
    typedef fastBitModel<int, kShift, 9, 30> StationaryModel;
    typedef fastBitModel<int, kShift, 9, 30> HPStationaryModel;

    // Word model
    // XMLWordModel word_model_;
    // WordModel word_model_;
    DictXMLModel word_model_;
    size_t word_model_ctx_map_[WordModel::kMaxLen + 1];

    // Bracket model
    BracketModel bracket_;
    RoleModel role_model_;
    LastSpecialCharModel special_char_model_;

    FrequencyCounter<256> frequencies_;

    Range7 ent;

    typedef MatchModel<HPStationaryModel> MatchModelType;
    MatchModelType match_model_;
    std::vector<int> fixed_match_probs_;

    // Hash table
    size_t hash_mask_;
    size_t hash_alloc_size_;
    MemMap hash_storage_;
    uint8_t *hash_table_;

    // If LZP, need extra bit for the 256 ^ o0 ctx
    static const uint32_t o0size = 0x100 * (kUseLZP ? 2 : 1);
    static const uint32_t o1size = o0size * 0x100;
    static const uint32_t o2size = o0size * 0x100 * 0x100;

    // o0, o1, o2, s1, s2, s3, s4
    static const size_t o0pos = 0;
    static const size_t o1pos = o0pos + o0size; // Order 1 == sparse 1
    static const size_t o2pos = o1pos + o1size;
    static const size_t s2pos = o2pos + o2size; // Sparse 2
    static const size_t s3pos = s2pos + o1size; // Sparse 3
    static const size_t s4pos = s3pos + o1size; // Sparse 4
    static const size_t kHashStart = s4pos + o1size;

    // Maps from uint8_t to 4 bit identifier.
    uint8_t* current_interval_map_;
    uint8_t* current_interval_map2_;
    uint8_t* current_small_interval_map_;
    uint8_t binary_interval_map_[256];
    uint8_t binary_small_interval_map_[256];
    uint8_t text_interval_map_[256];
    uint8_t text_interval_map2_[256];
    uint8_t text_small_interval_map_[256];
    uint64_t interval_mask_ = 0;
    uint64_t interval2_mask_ = 0;

    // Mixers (p14 DMC, p15 optional extra context)
    typedef Mixer<int, kInputs + 3> CMMixer;
    static constexpr size_t kNumMixers = 1;
    // Per-mixer learn rate kept beside the 64-byte mixer arrays.
    std::vector<uint8_t> mixer_learn_;
    static constexpr size_t kMixerBits16 = 15;
    static constexpr size_t kMixerBits32 = 17;
    static constexpr size_t kMixerBits = kMixerBits32;
    MixerArray<CMMixer> mixers_[kNumMixers];
    size_t interval_mixer_mask_;
    uint8_t mixer_text_learn_[kModelCount];
    uint8_t mixer_binary_learn_[kModelCount];

    // Stage 
    typedef Mixer<int, kNumMixers> CMMixer2;
    MixerArray<CMMixer2> mix2_;
    uint32_t mixer_match_ = 0;
    static const size_t kMaxLearn = 256;
    int mixer_update_rate_[kMaxLearn];

    // 8 recently seen bytes.
    uint64_t last_bytes_;

    // Rotating buffer.
    CyclicBuffer<uint8_t> buffer_;

    // Options
    uint64_t opt_var_ = 0;
    size_t dummy_opts[256] = {};
    size_t* opts_;

    // CM state table.
    static const uint32_t kNumStates = 256;
    uint8_t state_trans_[2][kNumStates];

    // Huffman preprocessing.
    static const bool use_huffman = false;
    static const uint32_t huffman_len_limit = 16;
    Huffman huff;

    // If force profile is true then we dont use a detector.
    bool force_profile_;
    bool body_tuned_ = false;
    bool qz_text_ext_ = false;
    bool qz_v2_ = false;
    bool prec13_ = false;
    bool order1_off_ = false;
    // WRS6 word-label input (upstream cmix-neif log-bilinear WRT word model).
    bool wl_enabled_ = false;
    bool wl_v2_ = false;
    bool wl_v3_ = false;
    bool wl_byte_high_ = false;
    bool wl_advanced_ = false;
    word_label::State* wl_state_ = nullptr;
    // WRS6 profile 7: compact bitwise DMC state-graph input (mixer slot p14).
    bool dmc_enabled_ = false;
    DmcHistModel dmc_;
    // WRS6 profile 4: SSE3 context bit 1 splits markup depth instead of
    // long-match length (markup vs body text), keeping all legacy profiles
    // bit-identical when disabled.
    bool markup_mixer_ = false;
    bool page_reset_enabled_ = false;
    uint32_t page_reset_mask_ = 0x7Fu;
    bool drop_match_w1o2_ = false;
    bool role_gating_ = false;
    bool role_dict_stream_ = false;
    bool role_wrt_ = false;
    uint64_t page_pat64_ = 0;
    uint64_t page_pat_mask_ = ~0ull;
    uint8_t page_pat_len_ = 8;
    uint8_t page_pat_bytes_[8] = {'<', '/', 'p', 'a', 'g', 'e', '>', '\n'};
    uint8_t page_nl_reordered_ = 0;
    uint32_t markup_depth_ = 0;

    // CM profiles.
    CMProfile text_profile_;
    CMProfile text_match_profile_;
    CMProfile binary_profile_;
    CMProfile binary_match_profile_;
    CMProfile simple_profile_;

    // QZip-style text contexts: order-2 indirect follower table + skip-bigram word contexts.
    bool qz_ind_on_ = false;
    bool qz_ctx_valid_ = false;
    bool qz_need_wordskip_ = false;
    bool qz_need_ind1_ = false;
    bool qz_need_w1o2_ = false;
    // R-052: precomputed two-bit-ahead nonzero hash-line representatives.
    // The byte state tree maps hashtable lines by (state >> 6); line 0 is
    // prefetched per byte by PrefetchNextByteContexts and stays hot through
    // the first nibble. Descendants two bits ahead span at most two nonzero
    // lines for every reachable state.
    uint8_t pf2_cnt_[256] = {};
    uint8_t pf2_r0_[256] = {};
    uint8_t pf2_r1_[256] = {};
    void SetupPf2Table() {
      for (size_t s = 0; s < 256; ++s) {
        const size_t c0 = ctx_state_.Next(s, 0), c1 = ctx_state_.Next(s, 1);
        const size_t g[4] = {ctx_state_.Next(c0, 0), ctx_state_.Next(c0, 1),
                             ctx_state_.Next(c1, 0), ctx_state_.Next(c1, 1)};
        uint8_t reps[4]; uint8_t nr = 0;
        for (size_t j = 0; j < 4; ++j) {
          const size_t h = g[j] >> 6;
          if (h == 0) continue;
          bool seen = false;
          for (size_t q = 0; q < nr; ++q) if ((reps[q] >> 6) == h) { seen = true; break; }
          if (!seen && nr < 4) reps[nr++] = static_cast<uint8_t>(g[j]);
        }
        pf2_cnt_[s] = nr;
        pf2_r0_[s] = nr > 0 ? reps[0] : 0;
        pf2_r1_[s] = nr > 1 ? reps[1] : 0;
      }
    }
    uint32_t qz_ctx_idx_[3] = {};
    uint16_t qz_ind1_[65536] = {};
    uint16_t qz_dirty_[65536] = {};
    uint32_t qz_dirty_count_ = 0;
    uint16_t ind0_[256] = {};

    // Current (active) profile.
    CMProfile cur_profile_;
    CMProfile cur_match_profile_;

    // Interval model.
    uint64_t interval_model_ = 0;
    uint64_t interval_model2_ = 0;
    uint64_t small_interval_model_ = 0;
    uint32_t p7_word_case_ = 0;
    bool p7_word_upper_[256] = {};
    uint32_t p7_field_hash_ = 0;
    bool p7_field_reset_[256] = {};
    int p7_ctx_mode_ = 0;
    uint32_t p7_base_slot_ = 0;
    bool p7_ctx_active_ = false;
    bool p7_slot_valid_ = false;
    P7OnlineMemory p7_mem_;
    int p7_mem_mode_ = 0;
    int p7_mem_slot_ = 0;
    bool p7_mem_priming_ = false;

    // LZP
    bool lzp_enabled_;
    static const size_t kMaxMatch = 100;

    // SM
    typedef StationaryModel PredModel;
    static const size_t kProbCtxPer = kInputs + 1;
    static const size_t kProbCtx = kProbCtxPer * 2;
    //FastProbMap<StationaryModel, 256> probs_[kProbCtx];
    // DynamicProbMap<StationaryModel, 256> probs_[kProbCtx];
    uint32_t prob_p_[kProbCtx][256];
    int16_t stp_p_[kProbCtx][256];
    uint8_t learn_p_[kProbCtx];
    int16_t fast_probs_[256];
    uint32_t prob_ctx_add_ = 0;

    // Ctx state map
    using ByteState = ByteStateMap;
    ByteState ctx_state_;

    // SSE
    SSE<kShift> sse_;
    SSE<kShift> sse2_;
    // SSE<kShift> sse3_;
    SSE<kShift> sse3_;
    // MixSSE<kShift> sse3_;
    // APM2 sse3_;
    size_t sse_ctx_;
    size_t mixer_sse_ctx_;
    uint32_t sse3_blend_ = 14;

    // Reorder
    ReorderMap<uint8_t, 256> reorder_;
    uint8_t text_reorder_[256];
    uint8_t binary_reorder_[256];

    // Active data profile.
    DataProfile data_profile_;

    // Fast mode. TODO split this in another compressor?
    // Quickly create a probability from a 2d array.
    HPStationaryModel fast_mix_[256 * 256];

    static_assert(kModelCount <= 32, "no room in word");

    // Statistics
    uint64_t mixer_skip_[2];
    uint64_t match_count_, non_match_count_, other_count_;
    uint64_t lzp_bit_match_bytes_, lzp_bit_miss_bytes_, lzp_miss_bytes_, normal_bytes_;
    uint64_t match_hits_[kMaxMatch], match_miss_[kMaxMatch];
    static const size_t kDiffCounter = 256;
    uint64_t ctx_count_[kDiffCounter] = {};

    static const uint64_t kMaxMiss = 512;
    uint64_t miss_len_;
    uint64_t miss_count_[kMaxMiss];
    uint64_t fast_bytes_;

    size_t mem_level_ = 0;
    std::vector<uint8_t> prime_bytes_;

    HistoryType* out_history_ = nullptr;

    ALWAYS_INLINE uint32_t HashLookup(hash_t hash, bool prefetch_addr) {
      hash &= hash_mask_;
      const uint32_t ret = hash + kHashStart;
      if (prefetch_addr && kUsePrefetch) {
        if (opt_var_ & 1) {
          Prefetch(hash_table_ + ret);
        } else {
          Prefetch(hash_table_ + (ret & ~(kCacheLineSize - 1)));
        }
      }
      return ret;
    }

    void SetOutHistory(HistoryType* out_history) {
      out_history_ = out_history;
    }

    void setPrimeBytes(const std::vector<uint8_t>& b) {
      prime_bytes_ = b;
    }
    ALWAYS_INLINE uint32_t p7_mem_context_hash() const {
      return p7_mem_.ContextHash(word_model_.getHash(),
                                 static_cast<uint32_t>(word_model_.getLength()));
    }
    ALWAYS_INLINE bool p7_mem_context_active() const {
      return p7_mem_mode_ != 0 && p7_mem_.ContextActive();
    }
    ALWAYS_INLINE void p7_mem_end_prime() {
      if (p7_mem_mode_ != 0) {
        p7_mem_priming_ = false;
        p7_mem_.ResetAll();
      }
    }
    void setBodyTuned(bool v) {
      body_tuned_ = v;
    }
    void setPageReset(bool v) {
      page_reset_enabled_ = v;
    }
    void setPageResetMask(uint32_t mask) {
      page_reset_mask_ = mask & 0x7Fu;
    }
    void setRoleGating(bool v) {
      role_gating_ = v;
    }
    void setRoleDictStream(bool v) {
      role_dict_stream_ = v;
    }
    void setRoleWrt(bool v) {
      role_wrt_ = v;
    }
    void setMarkupMixer(bool v) {
      markup_mixer_ = v;
    }
    bool setPagePattern(const uint8_t* pattern, size_t len) {
      if (pattern == nullptr || len == 0 || len > 8) return false;
      for (size_t i = 0; i < len; ++i) page_pat_bytes_[i] = pattern[i];
      page_pat_len_ = static_cast<uint8_t>(len);
      return true;
    }
    void compress_body(Stream* in_stream, Stream* out_stream, uint64_t max_count);
    void compress_body_prime_only();
    void compress_body_continuation(Stream* in_stream, Stream* out_stream, uint64_t max_count);
    void decompress_body(Stream* prefix_stream, uint64_t prefix_count,
                         Stream* in_stream, Stream* out_stream, uint64_t out_count);
    void decompress_body_chain(Stream* prefix1_stream, uint64_t prefix1_count,
                               Stream* prefix2_stream, uint64_t prefix2_count,
                               Stream* in_stream, Stream* out_stream, uint64_t out_count);
    void decompress_body_chain_prime(Stream* prefix1_stream, uint64_t prefix1_count,
                                     Stream* prefix2_stream, uint64_t prefix2_count,
                                     Stream* out_prefix2);
    void decompress_body_prime_one(Stream* prefix_stream, uint64_t prefix_count,
                                   Stream* out_prefix);
    void decompress_body_continuation(Stream* in_stream, Stream* out_stream,
                                      uint64_t out_count);

    CM(const FrequencyCounter<256>& freq,
       uint32_t mem_level = 8,
       bool lzp_enabled = true,
       Detector::Profile profile = Detector::kProfileDetect);

    bool setOpt(uint32_t var) OVERRIDE {
      opt_var_ = var;
      word_model_.setOpt(var);
      match_model_.setOpt(var);
      // opt_var_ = var;
      // sse3_.setOpt(var);
      return true;
    }

    virtual bool setOpts(size_t* opts) OVERRIDE {
      if (opts != nullptr) opts_ = opts;
      special_char_model_.SetOpts(opts);
      bracket_.SetOpts(opts);
      word_model_.SetOpts(opts);
      return true;
    }

    void init();

    ALWAYS_INLINE uint32_t HashFunc(uint64_t a, uint64_t b) const {
      b += a;
      b += rotate_left(b * 7, 11);
      return b ^ (b >> 13);
    }

    void SetStates(const uint32_t* remap);
    void SetUpCtxState();
    void OptimalCtxState();

    void CalcMixerBase() {
      uint32_t mixer_ctx = 0;
      auto mm_len = match_model_.getLength();
      if (current_interval_map_ == binary_interval_map_) {
        mixer_ctx = interval_model_ & interval_mixer_mask_;
        // mixer_ctx = last_bytes_ & 0xFF;
        if (false) {
          mixer_ctx = (mixer_ctx << 2);
          // mixer_ctx |= (mm_len >= 0) + (mm_len >= match_model_.kMinMatch);
          mixer_ctx |= (mm_len > 0) +
            (mm_len >= match_model_.kMinMatch + 1) + 
					  (mm_len >= match_model_.kMinMatch + 4);
        } else {
          mixer_ctx = (mixer_ctx << 1) + (mm_len > 0);
        }
      } else {
        const size_t current_interval = small_interval_model_ & interval_mixer_mask_;
        mixer_ctx = current_interval;
        const uint32_t flag = (mm_len > 0 || word_model_.getLength() > 6) ? 1u : 0u;
        if (role_gating_) {
          // S5: swap oldest 3 interval-class bits for 3-bit coarse page/field role.
          mixer_ctx = (mixer_ctx << 4) |
                      (static_cast<uint32_t>(role_model_.CoarseRole()) << 1) | flag;
        } else if (markup_mixer_) {
          mixer_ctx = (mixer_ctx << 2) |
                      ((markup_depth_ != 0 ? 2u : 0u) | flag);
        } else {
          mixer_ctx = (mixer_ctx << 1) | flag;
        }
      }
      mixers_[0].SetContext(mixer_ctx << 8);
    }

    ALWAYS_INLINE uint8_t NextState(uint32_t* probs, int16_t* stps, uint8_t learn, const uint8_t* trans, uint8_t state, size_t updater, size_t update = 9) {
      if (!kFixedProbs) {
        const uint32_t lower = probs[state];
        probs[state] = lower + static_cast<uint32_t>((static_cast<uint64_t>(updater) - lower) >> learn);
        stps[state] = static_cast<int16_t>(table_.st(lower >> (31 - 12)));
      }
      return trans[state];
    }

    ALWAYS_INLINE int getP(uint8_t state, uint32_t ctx) const {
      return prob_p_[ctx + kProbCtxPer][state] >> (31 - 12);
    }

    ALWAYS_INLINE size_t Sse3Context(size_t mixer_ctx, size_t mml) const {
      const size_t flags = markup_mixer_
          ? ((mml > 0 ? 1u : 0u) | (markup_depth_ != 0 ? 2u : 0u) |
             ((mml >= 8 || word_model_.getLength() > 1) ? 4u : 0u))
          : ((mml > 0 ? 1 : 0) | (mml >= 8 ? 2 : 0) | (word_model_.getLength() > 1 ? 4 : 0));
      return ((((last_bytes_ & 0xFF) << 3) | flags) * 256) + mixer_ctx;
    }

    ALWAYS_INLINE size_t Sse3NextContext(size_t mixer_ctx, uint32_t bit) const {
      const size_t cur_len = match_model_.getLength();
      const size_t next_len = (cur_len > 0 && bit == match_model_.GetExpectedBit()) ? cur_len : 0;
      return Sse3Context(mixer_ctx, next_len);
    }

    enum BitType {
      kBitTypeLZP,
      kBitTypeNormal,
      kBitTypeNormalSSE,
    };

    uint64_t IntervalHash(uint64_t model) {
      return hashify(model);
    }

		static ALWAYS_INLINE uint32_t WidenP13(uint32_t p) {
			if (p <= 1) return 1u;
			if (p >= 4094) return 8191u;
			return p * 2u;
		}

		template <const bool kDecode, BitType kBitType, size_t kBits, bool kSkipOrder7 = false, bool kDmc = false, bool kDropSlot10 = false, bool kP7Ctx = false, typename TStream>
		size_t ProcessBits(TStream& stream, const size_t c, size_t* base_contexts, size_t ctx_add) {
			uint32_t code = 0;
			if (!kDecode) {
        code = c << (sizeof(uint32_t) * kBitsPerByte - kBits);
			}
      size_t cur_ctx = 0;
      size_t bits = kBits;
      const size_t ctx_off = (kBits == kBitsPerByte) ? 0 : ctx_add;
      CMMixer* __restrict const mixer_base = mixers_[0].GetMixer();
      Prefetch(mixer_base);
      const size_t mixer_learn_base = mixers_[0].GetContext();
      __builtin_prefetch(&mixer_learn_[mixer_learn_base]);
      const size_t sse3_base = (last_bytes_ & 0xFF) << 11;
      const size_t sse3_word_flag = (word_model_.getLength() > 1) ? 4 : 0;
      constexpr uint32_t kSse3Div = 32;
      const uint32_t sse3_blend = sse3_blend_;
      const uint32_t sse3_unblend = kSse3Div - sse3_blend;
      if (kUseSSE && kBitType == kBitTypeNormal) {
        const size_t cur_len = match_model_.getLength();
        const size_t flags = markup_mixer_
            ? ((cur_len > 0 ? 1u : 0u) | (markup_depth_ != 0 ? 2u : 0u) |
               (cur_len >= 8 ? 4u : 0u) | sse3_word_flag)
            : ((cur_len > 0 ? 1 : 0) | (cur_len >= 8 ? 2 : 0) | sse3_word_flag);
        sse3_.prefetchContext(sse3_base + (flags << 8));
      }
      uint32_t (* __restrict const prob_maps)[256] = &prob_p_[prob_ctx_add_];
      int16_t (* __restrict const stp_maps)[256] = &stp_p_[prob_ctx_add_];
      uint8_t* __restrict const learned = &learn_p_[prob_ctx_add_];
      constexpr bool drop_slot10 = kDropSlot10;
			do {
        const size_t mixer_ctx = cur_ctx;
        const size_t ctx = mixer_ctx + ctx_off;
				size_t bit = 0;
        size_t next_ctx = cur_ctx;
				if (!kDecode) {
          bit = code >> (sizeof(uint32_t) * 8 - 1);
          code <<= 1;
          if (kBits == kBitsPerByte && bits > 1) {
            next_ctx = ctx_state_.Next(cur_ctx, bit);
            const size_t cur_len = match_model_.getLength();
            // R-052d: one-bit lead for the first bit, then two-bit-ahead
            // prefetch of the known encode path (mixer + SSE3 + hash lines).
            if (bits == kBitsPerByte) {
              if (kUseSSE && kBitType == kBitTypeNormal) {
                const size_t next_len = (cur_len > 0 && bit == match_model_.GetExpectedBit()) ? cur_len : 0;
                const size_t flags = markup_mixer_
                    ? ((next_len > 0 ? 1u : 0u) | (markup_depth_ != 0 ? 2u : 0u) |
                       (next_len >= 8 ? 4u : 0u) | sse3_word_flag)
                    : ((next_len > 0 ? 1 : 0) | (next_len >= 8 ? 2 : 0) | sse3_word_flag);
                sse3_.prefetchContext(sse3_base + (flags << 8) + next_ctx);
              }
              Prefetch(mixer_base + next_ctx);
              Prefetch(reinterpret_cast<const uint8_t*>(mixer_base + next_ctx) + sizeof(CMMixer) - 1);
              __builtin_prefetch(&mixer_learn_[mixer_learn_base + next_ctx]);
            }
            if (bits > 2) {
              const size_t next2_ctx = ctx_state_.Next(next_ctx, code >> (sizeof(uint32_t) * 8 - 1));
              if (kUseSSE && kBitType == kBitTypeNormal) {
                const uint32_t ep = (cur_len > 0) ? match_model_.GetExpectedPair() : 0;
                const size_t b0 = bit;
                const size_t b1 = code >> (sizeof(uint32_t) * 8 - 1);
                const size_t next2_len = (cur_len > 0 && b0 == (ep >> 1) && b1 == (ep & 1)) ? cur_len : 0;
                const size_t flags2 = markup_mixer_
                    ? ((next2_len > 0 ? 1u : 0u) | (markup_depth_ != 0 ? 2u : 0u) |
                       (next2_len >= 8 ? 4u : 0u) | sse3_word_flag)
                    : ((next2_len > 0 ? 1 : 0) | (next2_len >= 8 ? 2 : 0) | sse3_word_flag);
                sse3_.prefetchContext(sse3_base + (flags2 << 8) + next2_ctx);
              }
              Prefetch(mixer_base + next2_ctx);
              Prefetch(reinterpret_cast<const uint8_t*>(mixer_base + next2_ctx) + sizeof(CMMixer) - 1);
              __builtin_prefetch(&mixer_learn_[mixer_learn_base + next2_ctx]);
              // Line 0 (state < 64, first nibble) is already prefetched by
              // GetHashes for this byte; only prefetch nonzero hash lines.
              if ((next2_ctx >> 6) != 0) {
                const size_t next2_off = next2_ctx + ctx_off;
                if (kDropSlot10) {
                  for (size_t i = 0; i < kInputs && i < 10; ++i) Prefetch(hash_table_ + (base_contexts[i] ^ next2_off));
                  for (size_t i = 11; i < kInputs; ++i) Prefetch(hash_table_ + (base_contexts[i] ^ next2_off));
                } else {
                  for (size_t i = 0; i < kInputs; ++i) Prefetch(hash_table_ + (base_contexts[i] ^ next2_off));
                }
                if (kP7Ctx) Prefetch(hash_table_ + (p7_base_slot_ ^ next2_off));
              }
            }
          }
				}
				const auto mm_l = match_model_.getLength();
				uint8_t
					*rst sp0, *rst sp1, *rst sp2, *rst sp3, *rst sp4, *rst sp5, *rst sp6, *rst sp7,
					*rst sp8, *rst sp9, *rst sp10, *rst sp11, *rst sp12, *rst sp13, *rst sp14, *rst sp15;
				uint8_t
					s0 = 0, s1 = 0, s2 = 0, s3 = 0, s4 = 0, s5 = 0, s6 = 0, s7 = 0,
					s8 = 0, s9 = 0, s10 = 0, s11 = 0, s12 = 0, s13 = 0, s14 = 0, s15 = 0;

				uint32_t p;
				int32_t
					p0 = 0, p1 = 0, p2 = 0, p3 = 0, p4 = 0, p5 = 0, p6 = 0, p7 = 0,
					p8 = 0, p9 = 0, p10 = 0, p11 = 0, p12 = 0, p13 = 0, p14 = 0, p15 = 0;
				constexpr bool kUseAdd = false;
				auto ctx_xor = kUseAdd ? 0 : ctx;
				uint8_t* __restrict const ht = kUseAdd ? hash_table_ + ctx : hash_table_;
				if (kBitType == kBitTypeLZP) {
					if (kInputs > 0) {
						if (kFixedMatchProbs) {
							p0 = fixed_match_probs_[mm_l * 2 + 1];
						} else {
							p0 = match_model_.getP(table_.getStretchPtr(), 1);
						}
					}
				} else if (mm_l == 0) {
					if (kInputs > 0) {
						sp0 = &ht[base_contexts[0] ^ ctx_xor];
						s0 = *sp0;
						p0 = stp_maps[0][s0];
					}
				} else {
					if (kInputs > 0) {
						if (kFixedMatchProbs) {
							p0 = fixed_match_probs_[mm_l * 2 + match_model_.GetExpectedBit()];
						} else {
							p0 = match_model_.getP(table_.getStretchPtr(), match_model_.GetExpectedBit());
						}
					}
				}
				if (kInputs > 1) s1 = *(sp1 = &ht[base_contexts[1] ^ ctx_xor]);
				if (kInputs > 2) s2 = *(sp2 = &ht[base_contexts[2] ^ ctx_xor]);
				if (kInputs > 3) s3 = *(sp3 = &ht[base_contexts[3] ^ ctx_xor]);
				if (kInputs > 4) s4 = *(sp4 = &ht[base_contexts[4] ^ ctx_xor]);
				if (kInputs > 5) s5 = *(sp5 = &ht[base_contexts[5] ^ ctx_xor]);
				if (kInputs > 6) s6 = *(sp6 = &ht[base_contexts[6] ^ ctx_xor]);
				if (kInputs > 7) s7 = *(sp7 = &ht[base_contexts[7] ^ ctx_xor]);
				if (kInputs > 8 && !kSkipOrder7) s8 = *(sp8 = &ht[base_contexts[8] ^ ctx_xor]);
				if (kInputs > 9) s9 = *(sp9 = &ht[base_contexts[9] ^ ctx_xor]);
				if (kInputs > 10 && !drop_slot10) s10 = *(sp10 = &ht[base_contexts[10] ^ ctx_xor]);
				if (kInputs > 11) s11 = *(sp11 = &ht[base_contexts[11] ^ ctx_xor]);
				if (kInputs > 12) s12 = *(sp12 = &ht[base_contexts[12] ^ ctx_xor]);
				if (kInputs > 13) s13 = *(sp13 = &ht[base_contexts[13] ^ ctx_xor]);
				if (kInputs > 14) s14 = *(sp14 = &ht[base_contexts[14] ^ ctx_xor]);
				if (kInputs > 15) s15 = *(sp15 = &ht[base_contexts[15] ^ ctx_xor]);

				if (kInputs > 1) p1 = stp_maps[1][s1];
				if (kInputs > 2) p2 = stp_maps[2][s2];
				if (kInputs > 3) p3 = stp_maps[3][s3];
				if (kInputs > 4) p4 = stp_maps[4][s4];
				if (kInputs > 5) p5 = stp_maps[5][s5];
				if (kInputs > 6) p6 = stp_maps[6][s6];
				if (kInputs > 7) p7 = stp_maps[7][s7];
				if (kInputs > 8 && !kSkipOrder7) p8 = stp_maps[8][s8];
				if (kInputs > 9) p9 = stp_maps[9][s9];
				if (kInputs > 10 && !drop_slot10) p10 = stp_maps[10][s10];
				if (kInputs > 11) p11 = stp_maps[11][s11];
				if (kInputs > 12) p12 = stp_maps[12][s12];
				if (kInputs > 13) p13 = stp_maps[13][s13];
				if (kInputs > 14) p14 = stp_maps[14][s14];
				if (kInputs > 15) p15 = stp_maps[15][s15];
        if (wl_enabled_ && kBits == kBitsPerByte && kBitType != kBitTypeLZP && wl_byte_high_) {
          const float zl = word_label::Forward(wl_state_);
          const bool wl_live = word_label::Live(wl_state_);
          if (wl_live && zl != 0.0f) {
            const float pp = word_label::LastLiveProbability(wl_state_);
            int q = static_cast<int>(pp * 4095.0f + 0.5f);
            if (q < 1) q = 1;
            else if (q > 4095) q = 4095;
            p13 = table_.st(static_cast<uint32_t>(q));
          } else {
            p13 = 0;
          }
        }
        if (kDmc && kBits == kBitsPerByte && kBitType != kBitTypeLZP) {
          p14 = table_.st(static_cast<uint32_t>(dmc_.PredictP()));
        }
        if (kP7Ctx) {
          sp15 = &ht[p7_base_slot_ ^ ctx_xor];
          s15 = *sp15;
          p15 = stp_maps[13][s15];
        }
				int m0p, m1p, m2p, stage2p;
				CMMixer* m0 = mixer_base + mixer_ctx;
				m0p = m0->template P<kDmc>(kMixerBits, p0, p1, p2, p3, p4, p5, p6, p7, p8, p9, p10, p11, p12, p13, p14, p15);
				int stp = m0p;
				int mixer_p = table_.sqfast(stp); // Mix probabilities.
				p = mixer_p;
				bool sse3 = false;
				if (kUseLZP) {
					if (kUseLZPSSE) {
						if (kBitType == kBitTypeLZP || kBitType == kBitTypeNormalSSE) {
							stp = Clamp(stp, kMinST, kMaxST - 1);
              if (kBitType == kBitTypeLZP) {
                p = sse2_.p(stp + kMaxValue / 2, sse_ctx_ + mm_l);
              } else {
                p = sse_.p(stp + kMaxValue / 2, sse_ctx_ + mixer_ctx);
              }
              p += p == 0;
            } else if (kUseSSE) {
              stp = Clamp(stp, kMinST, kMaxST - 1);
              int input_p = stp + kMaxValue / 2;
							const size_t flags = markup_mixer_
								? ((mm_l > 0 ? 1u : 0u) | (markup_depth_ != 0 ? 2u : 0u) |
								   (mm_l >= 8 ? 4u : 0u) | sse3_word_flag)
								: ((mm_l > 0 ? 1 : 0) | (mm_l >= 8 ? 2 : 0) | sse3_word_flag);
							p = (p * sse3_blend + sse3_.p(input_p, sse3_base + (flags << 8) + mixer_ctx) * sse3_unblend) / kSse3Div;
							// p = (p * opt_var_ + sse3_.p(stp + kMaxValue / 2, (interval_model_ & 0xFF) * 256 + mixer_ctx) * (kDiv - opt_var_)) / kDiv;
							// p = sse3_.p(stp + kMaxValue / 2, (interval_model_ & 0xFF) * 256 + mixer_ctx);
							// p = sse3_.p(stp + kMaxValue / 2, mixer_ctx);
							// p = (p * 1 + sse3_.p(stp + kMaxValue / 2, (mix1_.GetContext() & 0xFF00) + mixer_ctx) * 15) / 16;
							p += p == 0;
							mixer_p = p;
							sse3 = true;
						}
					}
				}
				else if (true) {
					p = (p * 1 + sse3_.p(stp + kMaxValue / 2, (last_bytes_ & 0xFF) * 256 + mixer_ctx) * 15) / 16;
					p += p == 0;
					// mixer_p = p;
					sse3 = true;
				}

				if (kDecode && kBits == kBitsPerByte && bits > 1) {
					const size_t c0 = ctx_state_.Next(cur_ctx, 0) + ctx_off;
					const size_t c1 = ctx_state_.Next(cur_ctx, 1) + ctx_off;
					Prefetch(mixer_base + c0);
					Prefetch(reinterpret_cast<const uint8_t*>(mixer_base + c0) + sizeof(CMMixer) - 1);
					__builtin_prefetch(&mixer_learn_[mixer_learn_base + c0]);
					Prefetch(mixer_base + c1);
					Prefetch(reinterpret_cast<const uint8_t*>(mixer_base + c1) + sizeof(CMMixer) - 1);
					__builtin_prefetch(&mixer_learn_[mixer_learn_base + c1]);
					if (kUseSSE && kBitType == kBitTypeNormal) {
						const size_t cur_mm = match_model_.getLength();
						size_t len0 = 0, len1 = 0;
						if (cur_mm > 0) {
							if (match_model_.GetExpectedBit() == 0) len0 = cur_mm;
							else len1 = cur_mm;
						}
						const size_t flags0 = markup_mixer_
							? ((len0 > 0 ? 1u : 0u) | (markup_depth_ != 0 ? 2u : 0u) |
							   (len0 >= 8 ? 4u : 0u) | sse3_word_flag)
							: ((len0 > 0 ? 1 : 0) | (len0 >= 8 ? 2 : 0) | sse3_word_flag);
						const size_t flags1 = markup_mixer_
							? ((len1 > 0 ? 1u : 0u) | (markup_depth_ != 0 ? 2u : 0u) |
							   (len1 >= 8 ? 4u : 0u) | sse3_word_flag)
							: ((len1 > 0 ? 1 : 0) | (len1 >= 8 ? 2 : 0) | sse3_word_flag);
						sse3_.prefetchContext(sse3_base + (flags0 << 8) + c0);
						sse3_.prefetchContext(sse3_base + (flags1 << 8) + c1);
					}
					// R-052: two-bit-ahead hash prefetch of nonzero block lines.
					if (bits > 2 && bits < kBitsPerByte - 1) {
						const uint32_t s = static_cast<uint32_t>(cur_ctx);
						const uint32_t cnt = pf2_cnt_[s];
						if (cnt == 1) {
							const size_t r0 = pf2_r0_[s];
							if (kDropSlot10) {
								for (size_t i = 0; i < kInputs && i < 10; ++i) Prefetch(hash_table_ + (base_contexts[i] ^ r0));
								for (size_t i = 11; i < kInputs; ++i) Prefetch(hash_table_ + (base_contexts[i] ^ r0));
							} else {
								for (size_t i = 0; i < kInputs; ++i) Prefetch(hash_table_ + (base_contexts[i] ^ r0));
							}
							if (kP7Ctx) Prefetch(hash_table_ + (p7_base_slot_ ^ r0));
						} else if (cnt >= 2) {
							const size_t r0 = pf2_r0_[s], r1 = pf2_r1_[s];
							if (kDropSlot10) {
								for (size_t i = 0; i < kInputs && i < 10; ++i) {
									Prefetch(hash_table_ + (base_contexts[i] ^ r0));
									Prefetch(hash_table_ + (base_contexts[i] ^ r1));
								}
								for (size_t i = 11; i < kInputs; ++i) {
									Prefetch(hash_table_ + (base_contexts[i] ^ r0));
									Prefetch(hash_table_ + (base_contexts[i] ^ r1));
								}
							} else {
								for (size_t i = 0; i < kInputs; ++i) {
									Prefetch(hash_table_ + (base_contexts[i] ^ r0));
									Prefetch(hash_table_ + (base_contexts[i] ^ r1));
								}
							}
							if (kP7Ctx) {
								Prefetch(hash_table_ + (p7_base_slot_ ^ r0));
								Prefetch(hash_table_ + (p7_base_slot_ ^ r1));
							}
						}
					}
				}
				if (kDecode) {
					bit = prec13_ ? ent.getDecodedBit(WidenP13(p), 13) : ent.getDecodedBit(p, kShift);
					if (kBits == kBitsPerByte) {
						next_ctx = ctx_state_.Next(cur_ctx, bit);
					}
				}
				dcheck(bit < 2);
				if (wl_enabled_ && kBits == kBitsPerByte && kBitType != kBitTypeLZP) {
					if (bits == kBitsPerByte) {
						if (bit) {
							wl_byte_high_ = true;
							wl_advanced_ = true;
							word_label::Perceive(wl_state_, 1);
						}
					} else if (wl_byte_high_) {
						word_label::Perceive(wl_state_, static_cast<int>(bit));
					}
				}
				if (kDmc && kBits == kBitsPerByte && kBitType != kBitTypeLZP) {
					dmc_.Update(static_cast<int>(bit));
				}

				const size_t kLimit = kMaxLearn - 1;
				const size_t kDelta = 5;
				uint8_t& learn_rate = mixer_learn_[mixer_learn_base + mixer_ctx];
				// Returns false if we skipped the update due to a low error, should happen moderately frequently on highly compressible files.
				bool ret = m0->template Update<kDmc>(
					mixer_p, bit, learn_rate,
					kShift, kLimit, 600, 1,
					mixer_update_rate_[learn_rate], 16,
					p0, p1, p2, p3, p4, p5, p6, p7, p8, p9, p10, p11, p12, p13, p14, p15
				);
				// Only update the states / predictions if the mixer was far enough from the bounds, helps 60k on enwik8 and 1-2sec.
				const bool kOptP = false;
				if (ret) {
					const size_t updater = bit << 31;
          const uint8_t* __restrict const trans = state_trans_[bit];
          if (kBitType != kBitTypeLZP && mm_l == 0) {
            if (kInputs > 0) *sp0 = NextState(prob_maps[0], stp_maps[0], learned[0], trans, s0, updater, kOptP ? opts_[0] : 23);
          }
					if (kInputs > 1) *sp1 = NextState(prob_maps[1], stp_maps[1], learned[1], trans, s1, updater, kOptP ? opts_[1] : 10);
					if (kInputs > 2) *sp2 = NextState(prob_maps[2], stp_maps[2], learned[2], trans, s2, updater, kOptP ? opts_[2] : 9);
					if (kInputs > 3) *sp3 = NextState(prob_maps[3], stp_maps[3], learned[3], trans, s3, updater, kOptP ? opts_[3] : 9);
					if (kInputs > 4) *sp4 = NextState(prob_maps[4], stp_maps[4], learned[4], trans, s4, updater, kOptP ? opts_[4] : 9);
					if (kInputs > 5) *sp5 = NextState(prob_maps[5], stp_maps[5], learned[5], trans, s5, updater, kOptP ? opts_[5] : 9);
					if (kInputs > 6) *sp6 = NextState(prob_maps[6], stp_maps[6], learned[6], trans, s6, updater, kOptP ? opts_[6] : 9);
					if (kInputs > 7) *sp7 = NextState(prob_maps[7], stp_maps[7], learned[7], trans, s7, updater, kOptP ? opts_[7] : 9);
					if (kInputs > 8 && !kSkipOrder7) *sp8 = NextState(prob_maps[8], stp_maps[8], learned[8], trans, s8, updater, kOptP ? opts_[8] : 9);
					if (kInputs > 9) *sp9 = NextState(prob_maps[9], stp_maps[9], learned[9], trans, s9, updater, kOptP ? opts_[9] : 9);
					if (kInputs > 10 && !drop_slot10) *sp10 = NextState(prob_maps[10], stp_maps[10], learned[10], trans, s10, updater, kOptP ? opts_[10] : 9);
					if (kInputs > 11) *sp11 = NextState(prob_maps[11], stp_maps[11], learned[11], trans, s11, updater, kOptP ? opts_[11] : 9);
					if (kInputs > 12) *sp12 = NextState(prob_maps[12], stp_maps[12], learned[12], trans, s12, updater, kOptP ? opts_[12] : 9);
					if (kInputs > 13) *sp13 = NextState(prob_maps[13], stp_maps[13], learned[13], trans, s13, updater, kOptP ? opts_[13] : 9);
					if (kInputs > 14) *sp14 = NextState(prob_maps[14], stp_maps[14], learned[14], trans, s14, updater, kOptP ? opts_[14] : 9);
					if (kInputs > 15) *sp15 = NextState(prob_maps[15], stp_maps[15], learned[15], trans, s15, updater, kOptP ? opts_[15] : 9);
					if (kP7Ctx) *sp15 = NextState(prob_maps[13], stp_maps[13], learned[13], trans, s15, updater, kOptP ? opts_[13] : 9);
				}
				if (kUseLZP) {
					if (kUseLZPSSE) {
						if (kBitType == kBitTypeLZP) {
							sse2_.update(bit);
						} else if (kBitType == kBitTypeNormalSSE) {
							sse_.update(bit);
						}
					}
				}
				if (sse3) {
					sse3_.update(bit);
				}
				if (kBitType != kBitTypeLZP) {
					match_model_.UpdateBit(bit, true, 7);
				}
				if (kStatistics) ++mixer_skip_[ret];

				if (kDecode) {
					ent.Normalize(stream);
				} else {
					if (prec13_) ent.encode(stream, bit, WidenP13(p), 13);
					else ent.encode(stream, bit, p, kShift);
				}
        if (bits == 1) {
          // ++ctx_count_[cur_ctx];  // Only for last context.
        }
        if (kBits == kBitsPerByte) {
          cur_ctx = next_ctx;
        } else {
          cur_ctx = ctx_state_.Next(cur_ctx, bit);
        }
        if (kDecode) {
          code = (code << 1) | bit;
        }
        if (--bits == 4) {
          auto nibble = ctx_state_.GetBits(cur_ctx);
          if (!kDecode) {
            dcheck(nibble == c / 16);
          }
          if (kPrefetchMatchModel) {
            match_model_.Fetch(nibble << 4);
          }
        }
			} while (bits != 0);
			return kDecode ? code : c;
		}

    uint64_t opt_op(uint64_t a, uint64_t b) const {
      if (opt_var_ & 1) {
        a ^= b >> (opt_var_ / 2);
      } else {
        a += b >> (opt_var_ / 2);
      }
      return a;
    }

    uint32_t hashify(uint64_t h) const {
      if (false) {
        h += h >> 29;
        h += h >> 1;
        h += h >> 2;
      } else {
        // 29
        // h ^= h * (24 * opt_var + 45);
        // h ^= (h >> opt_var_);
        h ^= h >> 9;
        // h ^= h * ((1 << 0) - 5 + 96);
        h ^= h * (1 + 2 * 174 + 34 * 191 + 94);
        h += h >> 13;
      }
      return h;
    }

    void SetMixerUpdateRates(size_t max_stem, size_t base_stem) {
      for (size_t i = 0; i < kMaxLearn; ++i) {
        mixer_update_rate_[i] = base_stem + max_stem / (3 + i);
      }
    }

    ALWAYS_INLINE uint32_t ComputeP7Hash() const {
      if (p7_ctx_mode_ == 2) {
        return hashify(bracket_.GetPrevLineHash() + 0x71C3A5Bu);
      }
      if (p7_ctx_mode_ >= 5 && p7_ctx_mode_ <= 8) {
        return hashify(bracket_.GetPrevLineHashVariant(p7_ctx_mode_) + 0x71C3A5Bu);
      }
      if (p7_ctx_mode_ == 9) {
        uint32_t wh = (static_cast<uint32_t>(word_model_.getLength()) << 24) ^
                      (p7_word_case_ << 8) ^
                      (static_cast<uint8_t>(last_bytes_) + 1u);
        uint32_t pl = bracket_.GetPrevLineHashVariant(6);
        return hashify((static_cast<uint64_t>(wh) * 1000003ULL) ^ pl);
      }
      if (p7_ctx_mode_ == 4) {
        return hashify(p7_field_hash_ + 0x2D17B93u);
      }
      uint32_t wh = (static_cast<uint32_t>(word_model_.getLength()) << 24) ^
                    (p7_word_case_ << 8) ^
                    (static_cast<uint8_t>(last_bytes_) + 1u);
      if (p7_ctx_mode_ == 3) {
        uint32_t pl = bracket_.GetPrevLineHash();
        return hashify((static_cast<uint64_t>(wh) * 1000003ULL) ^ pl);
      }
      return hashify(wh + 0x51A3F19u);
    }

    ALWAYS_INLINE void GetHashes(uint32_t& h, const CMProfile& cur, size_t* ctx_ptr, ModelType* enabled, bool do_prefetch = true) {
      const size_t
        p0 = static_cast<uint8_t>(last_bytes_ >> 0),
        p1 = static_cast<uint8_t>(last_bytes_ >> 8),
        p2 = static_cast<uint8_t>(last_bytes_ >> 16),
        p3 = static_cast<uint8_t>(last_bytes_ >> 24);

      if (cur.ModelEnabled(kModelOrder0, enabled)) {
        *(ctx_ptr++) = o0pos;
      }
      if (cur.ModelEnabled(kModelSpecialChar, enabled)) {
        *(ctx_ptr++) = HashLookup(special_char_model_.GetHash(), do_prefetch);
      }
      if (cur.ModelEnabled(kModelOrder1, enabled)) {
        *(ctx_ptr++) = o1pos + p0 * o0size;
      }
      if (cur.ModelEnabled(kModelSparse2, enabled)) {
        *(ctx_ptr++) = s2pos + p1 * o0size;
      }
      if (cur.ModelEnabled(kModelSparse3, enabled)) {
        *(ctx_ptr++) = s3pos + p2 * o0size;
      }
      if (cur.ModelEnabled(kModelSparse4, enabled)) {
        *(ctx_ptr++) = s4pos + p3 * o0size;
      }
      if (cur.ModelEnabled(kModelSparse23, enabled)) {
        *(ctx_ptr++) = HashLookup(HashFunc(p2, HashFunc(p1, 0x37220B98)), false); // Order 23
      }
      if (cur.ModelEnabled(kModelSparse34, enabled)) {
        *(ctx_ptr++) = HashLookup(HashFunc(p3, HashFunc(p2, 0x651A833E)), false); // Order 34
      }
      if (cur.ModelEnabled(kModelOrder2, enabled)) {
        const size_t base = o2pos + (last_bytes_ & 0xFFFF) * o0size;
        if (do_prefetch) Prefetch(hash_table_ + base);
        *(ctx_ptr++) = base;
      }
      uint32_t order = 3;
      const size_t bpos = buffer_.Pos();
      const uint32_t max_order = cur.MaxOrder();
      if (max_order == 7) {
        h = HashFunc(buffer_[bpos - 3], h);
        if (cur.ModelEnabled(kModelOrder3, enabled)) *(ctx_ptr++) = HashLookup(h, do_prefetch);
        h = HashFunc(buffer_[bpos - 4], h);
        if (cur.ModelEnabled(kModelOrder4, enabled)) *(ctx_ptr++) = HashLookup(h, do_prefetch);
        h = HashFunc(buffer_[bpos - 5], h);
        if (cur.ModelEnabled(kModelOrder5, enabled)) *(ctx_ptr++) = HashLookup(h, do_prefetch);
        h = HashFunc(buffer_[bpos - 6], h);
        if (cur.ModelEnabled(kModelOrder6, enabled)) *(ctx_ptr++) = HashLookup(h, do_prefetch);
        h = HashFunc(buffer_[bpos - 7], h);
        if (cur.ModelEnabled(kModelOrder7, enabled)) *(ctx_ptr++) = HashLookup(h, do_prefetch);
        order = 8;
      }
      for (; order <= max_order; ++order) {
        h = HashFunc(buffer_[bpos - order], h);
        if (cur.ModelEnabled(static_cast<ModelType>(kModelOrder0 + order), enabled)) {
          *(ctx_ptr++) = HashLookup(h, do_prefetch);
        }
      }
      if (cur.ModelEnabled(kModelWord1, enabled)) {
        if (p7_mem_mode_ != 0 && p7_mem_slot_ == 1 && p7_mem_context_active()) {
          *(ctx_ptr++) = HashLookup(
              HashFunc(word_model_.getMixedHash() + 99912312,
                       p7_mem_context_hash() * 0x9E3779B1u + 0x1234u),
              do_prefetch);
        } else {
          *(ctx_ptr++) = HashLookup(word_model_.getMixedHash() + 99912312, do_prefetch);
        }
      }
      if (cur.ModelEnabled(kModelWord2, enabled)) {
        *(ctx_ptr++) = HashLookup(word_model_.getPrevHash() + 111992, false);
      }
      if (cur.ModelEnabled(kModelWord12, enabled)) {
        *(ctx_ptr++) = HashLookup(word_model_.get01Hash() + 5111321, false); // Already prefetched.
      }
      if (cur.ModelEnabled(kModelInterval, enabled)) {
        uint64_t hash = interval_model_ & interval_mask_;
        // hash = hash
        const uint32_t interval_add = 7 * 0x97654321;
        *(ctx_ptr++) = HashLookup(IntervalHash(hash) + interval_add, do_prefetch);
      }
      if (cur.ModelEnabled(kModelInterval2, enabled)) {
        *(ctx_ptr++) = HashLookup(hashify(interval_model2_ & interval2_mask_) + (22 * 123456781 + 1), do_prefetch);
      }
      if (cur.ModelEnabled(kModelBracket, enabled)) {
        auto hash = bracket_.GetHash();
        *(ctx_ptr++) = HashLookup(hashify(hash + 82123123 * 9) + 0x20019412, do_prefetch);
      }
      if (cur.ModelEnabled(kModelQzWordSkip, enabled)) {
        // current word + word two back (skip-bigram)
        if (qz_ind_on_ && qz_ctx_valid_) {
          *(ctx_ptr++) = qz_ctx_idx_[0];
        } else {
          *(ctx_ptr++) = HashLookup(HashFunc(word_model_.getHash(), word_model_.getPrev2Hash() + 0x0BADF00D), do_prefetch);
        }
      }
      if (cur.ModelEnabled(kModelQzInd1, enabled)) {
        // indirect: last byte + the two bytes that followed previous occurrences of this order-2 context
        if (qz_ind_on_ && qz_ctx_valid_) {
          *(ctx_ptr++) = qz_ctx_idx_[1];
        } else {
          *(ctx_ptr++) = HashLookup(HashFunc((p0 << 16) | qz_ind1_[last_bytes_ & 0xFFFF], 0x3779B97F), do_prefetch);
        }
      }
      if (cur.ModelEnabled(kModelQzW1O2, enabled)) {
        // previous word + order 2
        if (drop_match_w1o2_) {
          *(ctx_ptr++) = 0;
        } else if (qz_ind_on_ && qz_ctx_valid_) {
          *(ctx_ptr++) = qz_ctx_idx_[2];
        } else {
          *(ctx_ptr++) = HashLookup(HashFunc(last_bytes_ & 0xFFFF, word_model_.getPrevHash() * 7 + 0x6A09E667), do_prefetch);
        }
      }
      if (cur.ModelEnabled(kModelInd0, enabled)) {
        const uint32_t lb = static_cast<uint8_t>(last_bytes_ & 0xFF);
        uint64_t hv = (static_cast<uint64_t>(lb) << 16) | ind0_[lb];
        uint64_t salt = 0x7F4A7C15;
        if (p7_mem_mode_ != 0 && p7_mem_slot_ == 3 && p7_mem_context_active()) {
          salt ^= static_cast<uint64_t>(p7_mem_context_hash()) * 0x9E3779B1u;
        }
        *(ctx_ptr++) = HashLookup(HashFunc(hv, salt), do_prefetch);
      }
      if (cur.ModelEnabled(kModelP7CTX, enabled)) {
        *(ctx_ptr++) = HashLookup(ComputeP7Hash(), do_prefetch);
      }
    }

    ALWAYS_INLINE void PrefetchNextByteContexts() {
      const CMProfile& c0 = cur_profile_;
      const CMProfile& c1 = cur_match_profile_;
      auto need = [&](ModelType m) {
        if (drop_match_w1o2_ && m == kModelQzW1O2) return false;
        return c0.ModelEnabled(m) || c1.ModelEnabled(m);
      };
      const size_t bpos = buffer_.Pos();
      const size_t lb64 = last_bytes_;
      const uint8_t p0 = static_cast<uint8_t>(lb64 >> 0);
      const uint8_t p1 = static_cast<uint8_t>(lb64 >> 8);
      const uint8_t p2 = static_cast<uint8_t>(lb64 >> 16);
      const uint8_t p3 = static_cast<uint8_t>(lb64 >> 24);
      if (need(kModelOrder0)) Prefetch(hash_table_ + o0pos);
      if (need(kModelOrder1)) Prefetch(hash_table_ + o1pos + p0 * o0size);
      if (need(kModelSparse2)) Prefetch(hash_table_ + s2pos + p1 * o0size);
      if (need(kModelSparse3)) Prefetch(hash_table_ + s3pos + p2 * o0size);
      if (need(kModelSparse4)) Prefetch(hash_table_ + s4pos + p3 * o0size);
      if (need(kModelSparse23)) HashLookup(HashFunc(p2, HashFunc(p1, 0x37220B98)), true);
      if (need(kModelSparse34)) HashLookup(HashFunc(p3, HashFunc(p2, 0x651A833E)), true);
      if (need(kModelOrder2)) {
        const size_t base = o2pos + (lb64 & 0xFFFF) * o0size;
        Prefetch(hash_table_ + base);
      }
      uint32_t h = HashFunc((lb64 & 0xFFFF) * 3, 0x4ec457c1 * 19);
      const uint32_t max_order = std::max(c0.MaxOrder(), c1.MaxOrder());
      for (uint32_t order = 3; order <= max_order && order <= 9; ++order) {
        h = HashFunc(buffer_[bpos - order], h);
        if (need(static_cast<ModelType>(kModelOrder0 + order))) HashLookup(h, true);
      }
      if (need(kModelSpecialChar)) HashLookup(special_char_model_.GetHash(), true);
      if (need(kModelWord1)) {
        if (p7_mem_mode_ != 0 && p7_mem_slot_ == 1 && p7_mem_context_active()) {
          HashLookup(HashFunc(word_model_.getMixedHash() + 99912312,
                              p7_mem_context_hash() * 0x9E3779B1u + 0x1234u), true);
        } else {
          HashLookup(word_model_.getMixedHash() + 99912312, true);
        }
      }
      if (need(kModelWord2)) HashLookup(word_model_.getPrevHash() + 111992, true);
      if (need(kModelWord12)) HashLookup(word_model_.get01Hash() + 5111321, true);
      if (need(kModelInterval)) {
        const uint64_t hash = interval_model_ & interval_mask_;
        const uint32_t interval_add = 7 * 0x97654321;
        HashLookup(IntervalHash(hash) + interval_add, true);
      }
      if (need(kModelInterval2)) {
        HashLookup(hashify(interval_model2_ & interval2_mask_) + (22 * 123456781 + 1), true);
      }
      if (need(kModelBracket)) {
        auto hash = bracket_.GetHash();
        HashLookup(hashify(hash + 82123123 * 9) + 0x20019412, true);
      }
      if (need(kModelQzWordSkip)) {
        if (qz_ind_on_ && qz_ctx_valid_) {
          Prefetch(hash_table_ + qz_ctx_idx_[0]);
        } else {
          HashLookup(HashFunc(word_model_.getHash(), word_model_.getPrev2Hash() + 0x0BADF00D), true);
        }
      }
      if (need(kModelQzInd1)) {
        if (qz_ind_on_ && qz_ctx_valid_) {
          Prefetch(hash_table_ + qz_ctx_idx_[1]);
        } else {
          HashLookup(HashFunc((p0 << 16) | qz_ind1_[lb64 & 0xFFFF], 0x3779B97F), true);
        }
      }
      if (need(kModelQzW1O2)) {
        if (qz_ind_on_ && qz_ctx_valid_) {
          Prefetch(hash_table_ + qz_ctx_idx_[2]);
        } else {
          HashLookup(HashFunc(lb64 & 0xFFFF, word_model_.getPrevHash() * 7 + 0x6A09E667), true);
        }
      }
      if (need(kModelInd0)) {
        const uint32_t lb = static_cast<uint8_t>(lb64 & 0xFF);
        uint64_t hv = (static_cast<uint64_t>(lb) << 16) | ind0_[lb];
        uint64_t salt = 0x7F4A7C15;
        if (p7_mem_mode_ != 0 && p7_mem_slot_ == 3 && p7_mem_context_active()) {
          salt ^= static_cast<uint64_t>(p7_mem_context_hash()) * 0x9E3779B1u;
        }
        HashLookup(HashFunc(hv, salt), true);
      }
      if (p7_ctx_active_) {
        p7_base_slot_ = HashLookup(ComputeP7Hash(), true);
        p7_slot_valid_ = true;
      }
      if (p7_mem_mode_ != 0 && p7_mem_slot_ == 0 && p7_mem_context_active()) {
        HashLookup(hashify(p7_mem_context_hash() + 0x51A3F19u), true);
      }
    }

    // Optimal leaf algorithm.
    uint64_t DPOptimalLeaves(const uint64_t*, int64_t*, int, int) const { return 0; }
     uint64_t SolveOptimalLeaves(const uint64_t* cost) {
      // DP array [node][remain] = max leaf values
      static const size_t kCount = 1 << 16;
      int64_t total[kCount];
      std::fill_n(total, kCount, -1);
      return DPOptimalLeaves(cost, total, 0, 64);
    }

    int NextNibbleLeaf(int node, size_t next) {
      // 0
      // 1(1) 2(10)
      // 3(11) 4 (100) 5 (101) 6 (110)
      // 7-14
      // 15-30
      size_t first_nibble = 0;
      size_t second_nibble = 0;
      if (node < 15) {
        node = node * 2 + next + 1;
        if (node < 15) {
          return node;
        }
        first_nibble = (node + 1) ^ 16;
        second_nibble = 0;
      } else {
        first_nibble = node / 15 - 1;
        second_nibble = node % 15;
        second_nibble = second_nibble * 2 + next + 1;
        if (second_nibble >= 15) {
          return 256 + first_nibble * 16 + ((1 + second_nibble) ^ 16);
        }
      }
      return (first_nibble + 1) * 15 + second_nibble;
    }

    uint64_t OptimalByteStates(const int64_t* cost, int64_t* total, size_t node, size_t remain) {
      auto& slot = total[256 * node + remain];
      if (slot != -1) {
        return slot;
      }
      if (remain == 0) {
        return 0;
      }
      int64_t base_cost = cost[node];
      if (base_cost == -1) {
        base_cost = 0;
      } else {
        // -1 means we don't need to add.
        --remain;
      }
      // Try all combinations left and right.
      const auto next_a = node * 2 + 1;
      const auto next_b = node * 2 + 2;
      for (size_t i = 0; i <= remain; ++i) {
        int64_t cur = base_cost;
        if (next_a < 255) {
          cur += OptimalByteStates(cost, total, next_a, i);
        }
        if (next_b < 255) {
          cur += OptimalByteStates(cost, total, next_b, remain - i);
        }
        slot = std::max(slot, cur);
      }
      return slot;
    }

    template <const bool kDecode, BitType kBitType, size_t kBits, bool kSkipOrder7 = false, bool kDmc = false, bool kDropSlot10 = false, typename TStream>
    ALWAYS_INLINE size_t ProcessBitsDispatch(TStream& stream, const size_t c, size_t* base_contexts, size_t ctx_add) {
      if (p7_ctx_active_) {
        return ProcessBits<kDecode, kBitType, kBits, kSkipOrder7, kDmc, kDropSlot10, true>(stream, c, base_contexts, ctx_add);
      }
      return ProcessBits<kDecode, kBitType, kBits, kSkipOrder7, kDmc, kDropSlot10, false>(stream, c, base_contexts, ctx_add);
    }

    template <const bool decode, typename TStream>
    size_t processByte(TStream& stream, uint32_t c = 0) {
      wl_byte_high_ = false;
      wl_advanced_ = false;
      size_t base_contexts[kInputs] = {};
      auto* ctx_ptr = base_contexts;

      const size_t bpos = buffer_.Pos();

      size_t expected_char = 0;
      size_t mm_len = 0;
      const size_t mm_order = cur_profile_.MatchModelOrder();
      if (mm_order != 0) {
        match_model_.update(buffer_);
        if (mm_len = match_model_.getLength()) {
          miss_len_ = 0;
          match_model_.setCtx(interval_model_ & 0xFF);
          match_model_.updateCurMdl();
          expected_char = match_model_.getExpectedChar(buffer_);
          uint32_t expected_bits = use_huffman ? huff.getCode(expected_char).length : 8;
          size_t expected_code = use_huffman ? huff.getCode(expected_char).value : expected_char;
          match_model_.updateExpectedCode(expected_code, expected_bits);
        }
      }

      uint32_t h = HashFunc((last_bytes_ & 0xFFFF) * 3, 0x4ec457c1 * 19);
      if (mm_len == 0) {
        ++miss_len_;
        if (kStatistics) {
          ++other_count_;
          ++miss_count_[std::min(kMaxMiss - 1, miss_len_ / 32)];
        }
        if (miss_len_ >= cur_profile_.MissFastPath() && !dmc_enabled_) {
          if (kStatistics) ++fast_bytes_;

          uint32_t mm_hash = h;
          for (size_t order = 3; order <= mm_order; ++order) {
            mm_hash = HashFunc(buffer_[bpos - order], mm_hash);
          }
          match_model_.setHash(mm_hash);

          if (false) {
            if (decode) {
              c = ent.DecodeDirectBits(stream, 8);
            } else {
              ent.EncodeBits(stream, c, 8);
            }
          } else {
            const size_t p0 = static_cast<uint8_t>(last_bytes_ >> 0);
            auto* s0 = &hash_table_[o2pos + (last_bytes_ & 0xFFFF) * o0size];
            auto* s1 = &hash_table_[o1pos + p0 * o0size];
            auto* s2 = &hash_table_[o0pos];
            size_t ctx = 1;
            uint32_t ch = c << 24;
            bool second_nibble = false;
            size_t base_ctx = 0;
            for (;;) {
              auto* st0 = s0 + ctx;
              auto* st1 = s1 + ctx;
              auto* st2 = s2 + ctx;
              uint32_t idx0 = (fast_probs_[*st0] + 2048) >> (4 + 4);
              uint32_t idx1 = (fast_probs_[*st1] + 2048) >> (4 + 4);
              uint32_t idx2 = (fast_probs_[*st2] + 2048) >> (4 + 4);
              size_t cur = idx0;
              cur = (cur << 4) | idx1;
              cur = (cur << 4) | idx2;
              // if (opt_var_ == 0) cur = (cur << 8) | (base_ctx + ctx);
              // else if (opt_var_ == 1) cur = (cur << 8) | idx2;
              auto* pr = &fast_mix_[cur];
              auto p = pr->getP();
              p += p == 0;
              p -= p == kMaxValue;
              size_t bit;
              if (decode) {
                bit = prec13_ ? ent.getDecodedBit(WidenP13(p), 13) : ent.getDecodedBit(p, kShift);
                ent.Normalize(stream);
              } else {
                bit = ch >> 31;
                if (prec13_) ent.encode(stream, bit, WidenP13(p), 13);
                else ent.encode(stream, bit, p, kShift);
                ch <<= 1;
              }
              pr->update(bit, 10);
              *st0 = state_trans_[bit][*st0];
              *st1 = state_trans_[bit][*st1];
              *st2 = state_trans_[bit][*st2];
              ctx += ctx + bit;
              if (ctx & 0x10) {
                if (second_nibble) {
                  break;
                }
                base_ctx = 15 + (ctx ^ 0x10) * 15;
                s0 += base_ctx;
                s1 += base_ctx;
                s2 += base_ctx;
                ctx = 1;
                second_nibble = true;
              }
            }
            if (decode) {
              c = ctx & 0xFF;
            }
          }
          return c;
        }
      }

      const CMProfile& cur = (mm_len != 0) ? cur_match_profile_ : cur_profile_;
      prob_ctx_add_ = (mm_len != 0) ? kProbCtxPer : 0;
      GetHashes(h, cur, ctx_ptr, nullptr, !decode);
      if (p7_ctx_active_) {
        if (!p7_slot_valid_) p7_base_slot_ = HashLookup(ComputeP7Hash(), !decode);
        p7_slot_valid_ = false;
        Prefetch(hash_table_ + p7_base_slot_);
      }
      if (kInputs == 13 && p7_mem_mode_ != 0 && p7_mem_slot_ == 0) {
        if (p7_mem_context_active()) {
          base_contexts[12] = HashLookup(hashify(p7_mem_context_hash() + 0x51A3F19u), !decode);
        } else {
          base_contexts[12] = 0;
        }
      }
      match_model_.setHash(h);
      dcheck(ctx_ptr - base_contexts <= kInputs + 1);
      sse_ctx_ = 0;

      uint64_t cur_pos = kStatistics ? stream.tell() : 0;

      CalcMixerBase();
      if (mm_len > 0) {
        if (kStatistics) {
          if (!decode) {
            ++(expected_char == c ? match_count_ : non_match_count_);
          }
        }
        if (mm_len >= cur_profile_.MinLZPLen()) {
          dcheck(mm_len >= match_model_.getMinMatch());
          size_t bit = decode ? 0 : expected_char == c;
          sse_ctx_ = 256 * (1 + expected_char);
          const bool drop_lzp = drop_match_w1o2_ && (mm_len != 0);
          bit = drop_lzp ?
            ProcessBitsDispatch<decode, kBitTypeLZP, 1u, false, false, true>(stream, bit, base_contexts, expected_char ^ 256) :
            ProcessBitsDispatch<decode, kBitTypeLZP, 1u, false, false, false>(stream, bit, base_contexts, expected_char ^ 256);
          // CalcMixerBase(false);
          if (kStatistics) {
            const uint64_t after_pos = kStatistics ? stream.tell() : 0;
            (bit ? lzp_bit_match_bytes_ : lzp_bit_miss_bytes_) += after_pos - cur_pos;
            cur_pos = after_pos;
            ++(bit ? match_hits_ : match_miss_)[mm_len + cur_profile_.MatchModelOrder() - 4];
          }
          if (bit) {
            if (dmc_enabled_) dmc_.UpdateByte(static_cast<uint8_t>(expected_char));
            return expected_char;
          }
        }
      }
      if (false) {
        match_model_.resetMatch();
        return c;
      }
      // Non match, do normal encoding.
      const bool skip_text_order7 =
        (MCM_SKIP_TEXT_ORDER7 != 0) && body_tuned_ && mm_len == 0 && markup_depth_ == 0;
      const bool drop10 = drop_match_w1o2_ && (mm_len != 0);
      size_t n;
      if (dmc_enabled_) {
        if (drop10) {
          n = (sse_ctx_ != 0) ?
            ProcessBitsDispatch<decode, kBitTypeNormalSSE, kBitsPerByte, false, true, true>(stream, c, base_contexts, 0) :
            (skip_text_order7 ?
              ProcessBitsDispatch<decode, kBitTypeNormal, kBitsPerByte, true, true, true>(stream, c, base_contexts, 0) :
              ProcessBitsDispatch<decode, kBitTypeNormal, kBitsPerByte, false, true, true>(stream, c, base_contexts, 0));
        } else {
          n = (sse_ctx_ != 0) ?
            ProcessBitsDispatch<decode, kBitTypeNormalSSE, kBitsPerByte, false, true, false>(stream, c, base_contexts, 0) :
            (skip_text_order7 ?
              ProcessBitsDispatch<decode, kBitTypeNormal, kBitsPerByte, true, true, false>(stream, c, base_contexts, 0) :
              ProcessBitsDispatch<decode, kBitTypeNormal, kBitsPerByte, false, true, false>(stream, c, base_contexts, 0));
        }
      } else {
        n = (sse_ctx_ != 0) ?
          ProcessBitsDispatch<decode, kBitTypeNormalSSE, kBitsPerByte, false, false, false>(stream, c, base_contexts, 0) :
          (skip_text_order7 ?
            ProcessBitsDispatch<decode, kBitTypeNormal, kBitsPerByte, true, false, false>(stream, c, base_contexts, 0) :
            ProcessBitsDispatch<decode, kBitTypeNormal, kBitsPerByte, false, false, false>(stream, c, base_contexts, 0));
      }
      if (decode) {
				c = n;
      }
      if (kStatistics) {
        (sse_ctx_ != 0 ? lzp_miss_bytes_ : normal_bytes_) += stream.tell() - cur_pos;
      }

      return c;
    }

    static DataProfile profileForDetectorProfile(Detector::Profile profile) {
      switch (profile) {
      case Detector::kProfileText: return kProfileText;
      case Detector::kProfileSimple: return kProfileSimple;
      }
      return kProfileBinary;
    }

    void UpdateLearnRates() {
      size_t base_ctx[kInputs] = {};
      ModelType enabled[kInputs] = {};
      ModelType match_enabled[kInputs] = {};
      uint8_t* learn = (current_interval_map_ == text_interval_map_) ? mixer_text_learn_ : mixer_binary_learn_;
      uint32_t h = 0;
      GetHashes(h, cur_profile_, base_ctx, enabled);
      GetHashes(h, cur_match_profile_, base_ctx, match_enabled);
      for (size_t i = 0; i < kInputs; ++i) {
        learn_p_[i] = learn[static_cast<size_t>(enabled[i])];
        learn_p_[i + kProbCtxPer] = learn[static_cast<size_t>(match_enabled[i])];
      }
    }

    void SetDataProfile(DataProfile new_profile) {
      if (!force_profile_) {
        data_profile_ = new_profile;
      }
      interval_model_ = 0;
      small_interval_model_ = 0;
      p7_word_case_ = 0;
      p7_field_hash_ = 0;
      word_model_.reset();
      current_interval_map_ = binary_interval_map_;
      current_interval_map2_ = binary_interval_map_;
      current_small_interval_map_ = binary_small_interval_map_;
      interval_mask_ = (static_cast<uint64_t>(1) << static_cast<uint64_t>(32)) - 1;
      interval2_mask_ = (static_cast<uint64_t>(1) << static_cast<uint64_t>(4 * 8)) - 1;
      const size_t mixer_n_ctx = mixers_[0].Size() / 256;
      interval_mixer_mask_ = (mixer_n_ctx / 4) - 1;
      uint8_t* reorder = text_reorder_;
      SetMixerUpdateRates(31 * 100, 60);
      switch (data_profile_) {
      case kProfileSimple:
        cur_match_profile_ = cur_profile_ = simple_profile_;
        cur_profile_ = text_profile_;
        break;
      case kProfileText:
        interval_mixer_mask_ = role_gating_
            ? (mixer_n_ctx / 16 - 1)
            : ((markup_mixer_ ? mixer_n_ctx / 4 : mixer_n_ctx / 2) - 1);
        cur_profile_ = text_profile_;
        cur_match_profile_ = text_match_profile_;
        current_interval_map_ = text_interval_map_;
        current_interval_map2_ = text_interval_map2_;
        current_small_interval_map_ = text_small_interval_map_;
        interval_mask_ = (static_cast<uint64_t>(1) << static_cast<uint64_t>(49)) - 1;
        SetMixerUpdateRates(1800, 34);
        break;
      default:  // Binary.
        cur_profile_ = binary_profile_;
        cur_match_profile_ = binary_match_profile_;
        reorder = binary_reorder_;
        break;
      }
      reorder_.Copy(reorder);
      role_model_.Init(reorder_, role_dict_stream_, role_wrt_);
      {
        uint64_t pat = 0;
        for (uint8_t i = 0; i < page_pat_len_; ++i) {
          pat = (pat << 8) | static_cast<uint64_t>(reorder_[page_pat_bytes_[i]]);
        }
        page_pat64_ = pat;
        page_pat_mask_ = (page_pat_len_ >= 8)
          ? ~0ull : ((1ull << (8 * page_pat_len_)) - 1ull);
        page_nl_reordered_ = reorder_[page_pat_bytes_[page_pat_len_ - 1]];
      }
      UpdateLearnRates();
    }

    ALWAYS_INLINE void qz_ind1_update(uint32_t idx, uint8_t c) {
      uint16_t& slot = qz_ind1_[idx];
      if (page_reset_enabled_ && (page_reset_mask_ & 8u) && slot == 0 && c != 0) {
        if (qz_dirty_count_ >= 65536) {
          memset(qz_ind1_, 0, sizeof(qz_ind1_));
          qz_dirty_count_ = 0;
        }
        qz_dirty_[qz_dirty_count_++] = static_cast<uint16_t>(idx);
      }
      slot = static_cast<uint16_t>((slot << 8) | c);
    }

    void qz_ind1_clear() {
      for (uint32_t i = 0; i < qz_dirty_count_; ++i) {
        qz_ind1_[qz_dirty_[i]] = 0;
      }
      qz_dirty_count_ = 0;
    }

    ALWAYS_INLINE void applyPageReset() {
      const uint32_t mask = page_reset_mask_;
      if (mask & 1u) word_model_.resetPage();
      if (mask & 2u) {
        interval_model_ = 0;
        interval_model2_ = 0;
        small_interval_model_ = 0;
      }
      if (mask & 64u) qz_ctx_valid_ = false;
      if (mask & 4u) {
        match_model_.resetMatch();
        miss_len_ = 0;
      }
      if (mask & 8u) {
        qz_ind1_clear();
        qz_ctx_valid_ = false;
      }
      if (mask & 16u) memset(ind0_, 0, sizeof(ind0_));
      if (mask & 32u) {
        last_bytes_ = 0;
        qz_ctx_valid_ = false;
      }
      if (role_gating_) role_model_.ResetPage();
      if (p7_mem_mode_ != 0) p7_mem_.ResetPage();
    }

    static ALWAYS_INLINE uint8_t WlUndoCandC(uint8_t b) {
      if (b == 0x3du) return 0x40u;
      if (b == 0x40u) return 0x3du;
      if (b == 0x3fu) return 0x0cu;
      if (b == 0x0cu) return 0x3fu;
      if (b == 0x3au) return 0x07u;
      if (b == 0x07u) return 0x3au;
      return b;
    }

    void update(uint32_t c) {
      p7_slot_valid_ = false;
      if (wl_enabled_ && !wl_advanced_) {
                const uint8_t raw_in = static_cast<uint8_t>(reorder_.Backward(c));
                const uint8_t wrt = WlUndoCandC(raw_in);
                if (!word_label::ObserveNonLive(wl_state_, static_cast<int>(wrt))) {
                    for (int bi = 7; bi >= 0; --bi) {
                        word_label::Forward(wl_state_);
                        word_label::Perceive(wl_state_, (wrt >> bi) & 1);
                    }
                }
      }
      if (role_gating_) role_model_.Update(static_cast<uint8_t>(c));
      if (c == reorder_['['] || c == reorder_['{'] || c == reorder_['<']) {
        ++markup_depth_;
      } else if (c == reorder_[']'] || c == reorder_['}'] || c == reorder_['>']) {
        if (markup_depth_ != 0) --markup_depth_;
      }
      if (c == reorder_['\n']) markup_depth_ = 0;
      word_model_.update(c);
      if (word_model_.getLength() > 0) {
        p7_word_case_ = ((p7_word_case_ << 1) | (p7_word_upper_[c] ? 1u : 0u)) & 0xFFu;
      } else {
        p7_word_case_ = 0;
      }
      if (p7_field_reset_[c]) p7_field_hash_ = 0;
      else p7_field_hash_ = p7_field_hash_ * 257u + c + 1u;
      if (kPrefetchWordModel && word_model_.getLength() > 2) {
        HashLookup(word_model_.getHash(), true);
      }
      if (kPrefetchWordModel && cur_profile_.ModelEnabled(kModelWord12)) {
        HashLookup(word_model_.get01Hash(), true);
      }
      buffer_.Push(c);
      interval_model_ = (interval_model_ << 4) | current_interval_map_[c];
      interval_model2_ = (interval_model2_ << 4) | current_interval_map2_[c];
      small_interval_model_ = (small_interval_model_ * 8) + current_small_interval_map_[c];
      {
        uint16_t& slot0 = ind0_[last_bytes_ & 0xFF];
        slot0 = static_cast<uint16_t>((slot0 << 8) | static_cast<uint8_t>(c));
      }
      if (qz_need_ind1_) {
        // Order-2 context (the two bytes before c) -> append c to its follower history.
        qz_ind1_update(static_cast<uint32_t>(last_bytes_ & 0xFFFF), static_cast<uint8_t>(c));
      }
      last_bytes_ = (last_bytes_ << 8) | static_cast<uint8_t>(c);
      if (qz_ind_on_) {
        const uint32_t p0n = static_cast<uint8_t>(last_bytes_);
        if (qz_need_wordskip_) qz_ctx_idx_[0] = HashLookup(HashFunc(word_model_.getHash(), word_model_.getPrev2Hash() + 0x0BADF00D), true);
        if (qz_need_ind1_) qz_ctx_idx_[1] = HashLookup(HashFunc((p0n << 16) | qz_ind1_[last_bytes_ & 0xFFFF], 0x3779B97F), true);
        if (qz_need_w1o2_) qz_ctx_idx_[2] = HashLookup(HashFunc(last_bytes_ & 0xFFFF, word_model_.getPrevHash() * 7 + 0x6A09E667), true);
        qz_ctx_valid_ = true;
      }
      bracket_.Update(c);
      special_char_model_.Update(c);
      if (p7_mem_mode_ != 0 && !p7_mem_priming_) {
        p7_mem_.UpdateByte(static_cast<uint8_t>(reorder_.Backward(c)));
      }
      if (page_reset_enabled_ && ((last_bytes_ & page_pat_mask_) == page_pat64_)) {
        applyPageReset();
      }
    }

    virtual void compress(Stream* in_stream, Stream* out_stream, uint64_t max_count);
    virtual void decompress(Stream* in_stream, Stream* out_stream, uint64_t max_count);
  };

}

std::ostream& operator << (std::ostream& sout, const cm::CMProfile& pattern);

#endif

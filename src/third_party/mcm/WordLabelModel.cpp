// Implementation of the log-bilinear word model; the header describes the
// mechanism, the declared divergences from the zmix instrument and the memory.
//
//   Origin: zmix 1.0 (James Byrne), GPL-3.0-or-later, build option -Dwordlbl
//   (src/models/wordlbl.zig).  Mechanism and swept hyper-parameters taken;
//   the code below is a port of that source, stamped onto OUR codeword geometry.
//
// Built as a separate translation unit with strict FP semantics (build.sh and
// Makefile: -ffp-contract=off -fno-math-errno -fno-builtin, no PGO, no LTO).
// The scalar and AVX Forward dot reductions share one fixed grouping/order so
// every WORDLABEL_AVX2/WORDLABEL_LOWBYTE build computes bit-identical values.

#include "WordLabelModel.h"

#include <cmath>
#include <cstdint>
#include <cstdlib>
#include <cstring>
#if defined(__linux__)
#include <sys/mman.h>
#endif
#if defined(__AVX2__)
#include <immintrin.h>
#endif

#ifndef WL_AVX2
#define WL_AVX2 1
#endif
#ifndef WL_LOWBYTE
#define WL_LOWBYTE 1
#endif

namespace word_label {
namespace {

// Deterministic content-addressed induction/last-occurrence cache.
// Profile 6: direct-mapped 64K slots, bigram/trigram with single-word
// fallback, bias 3.0.  Profile 7: 2^19 slots per table, 2-way/2-probe,
// bigram/trigram/3-word/4-word keys with fallback across depths, bias 2.5.
// key compare prevents collision hits; val stores rank+1 (0 = empty).
static uint32_t g_ind_bits = 16;
static uint32_t g_ind_size = 1u << 16;
static uint32_t g_ind_ways = 1;
static uint32_t g_ind_probes = 1;
static uint32_t g_ind_fallback = 0;
static uint32_t g_ind_k3 = 0;
static uint32_t g_ind_k4 = 0;
static uint32_t g_ind_clock = 0;
struct IndEntry {
  uint32_t key;
  uint32_t val;
  uint32_t stamp;
};
static_assert(sizeof(IndEntry) == 12, "induction cache entry layout");
static IndEntry* g_ind_tab1 = nullptr;
static IndEntry* g_ind_tab2 = nullptr;
static IndEntry* g_ind_tab3 = nullptr;
static IndEntry* g_ind_tab4 = nullptr;
struct IndEntry8 {
  uint32_t key;
  uint32_t val;
};
static_assert(sizeof(IndEntry8) == 8, "direct induction entry layout");
static constexpr uint32_t kV3IndBits = 19;
static constexpr uint32_t kV3IndSize = 1u << kV3IndBits;
static constexpr uint32_t kV3IndMask = kV3IndSize - 1u;
static IndEntry8* g_v3_tab1 = nullptr;
static IndEntry8* g_v3_tab2 = nullptr;
static IndEntry8* g_v3_tab3 = nullptr;
static IndEntry8* g_v3_tab4 = nullptr;
static bool g_ind_v3 = false;
static int g_ind_mode = 0;
static float g_ind_bias = 2.0f;

static inline void AdviseHuge(void* p, size_t bytes) {
#if defined(__linux__)
  if (!p || bytes < 2u * 1024u * 1024u) return;
  uintptr_t a = reinterpret_cast<uintptr_t>(p);
  uintptr_t start = (a + 4095u) & ~static_cast<uintptr_t>(4095u);
  uintptr_t end = (a + bytes) & ~static_cast<uintptr_t>(4095u);
  if (end > start) {
    ::madvise(reinterpret_cast<void*>(start), end - start, MADV_HUGEPAGE);
  }
#else
  (void)p;
  (void)bytes;
#endif
}

static inline uint32_t IndHash32(uint32_t x) {
  x *= 0x9E3779B1u;
  x ^= x >> 15;
  x *= 0x85EBCA6Bu;
  x ^= x >> 13;
  return x;
}

static inline int RankToCode(uint32_t r, uint8_t b[3]) {
  if (r < 80u) { b[0] = static_cast<uint8_t>(0x80u + r); return 1; }
  if (r < 3920u) {
    r -= 80u;
    b[0] = static_cast<uint8_t>(0xD0u + r / 80u);
    b[1] = static_cast<uint8_t>(0x80u + r % 80u);
    return 2;
  }
  if (r < 44880u) {
    r -= 3920u;
    b[0] = static_cast<uint8_t>(0xF0u + r / (32u * 80u));
    r %= 32u * 80u;
    b[1] = static_cast<uint8_t>(0xD0u + r / 80u);
    b[2] = static_cast<uint8_t>(0x80u + r % 80u);
    return 3;
  }
  if (r < 65360u) {
    r -= 44880u;
    b[0] = static_cast<uint8_t>(0xF0u + r / (16u * 80u));
    r %= 16u * 80u;
    b[1] = static_cast<uint8_t>(0xF0u + r / 80u);
    b[2] = static_cast<uint8_t>(0x80u + r % 80u);
    return 3;
  }
  return 0;
}


// --------------------------------------------------------------------------
// Geometry and constants of the fixed form (header: FIXED FORM).
// --------------------------------------------------------------------------
constexpr int kD = 96;            // embedding / weight-row width (zmix sweep:
                                  // 97.7 % of the value of 192 at half the RAM)
constexpr int kNodeBits = 17;     // log2 of the trie-node table
constexpr uint32_t kNodeMask = (1u << kNodeBits) - 1u;
constexpr uint32_t kNodeCount = kNodeMask + 1u;
// Byte-0 nodes are 1..127, byte-1 nodes 128..16639, byte-2 nodes start here.
constexpr uint32_t kNodeBase2 = 16640u;
constexpr int kCtx = 16;          // words in the tied-decay context
// The literals are the correctly rounded floats of 60/1000, 30/1000 and
// 850/1000, i.e. the very values (float)N / 1000.0f had as build parameters.
constexpr float kEtaN = 0.060f;   // node rows and biases (all depths)
constexpr float kEtaE = 0.030f;   // embedding rows
constexpr float kLambda = 0.85f;  // decay per context word
static_assert(kD % 8 == 0, "the elementwise loops have no scalar tail");

// The three numbers the instrument does not expose as build options; they are
// constants here, not switches, because nothing was ever swept over them.
constexpr float kTopicRate = 0.004f;   // topic EMA (wordlbl.zig tokenDone)
constexpr float kTopicW = 0.25f;       // topic weight inside cvec
constexpr float kGradClamp = 0.5f;     // elementwise embedding-gradient clamp
constexpr float kLogitClamp = 20.0f;   // node logit clamp before the squash
constexpr double kInitScale = 0.05;    // embedding init half-width (mode 1)
constexpr uint64_t kSeed = 0x243F6A8885A308D3ull;  // instrument rnd() seed
inline float SquashF(float x) {
  // No +-30 clamp as in the instrument: the one caller (Forward) clamps the
  // logit to +-kLogitClamp (20) first, so it could never act.
  const float e = (float)std::exp((double)(-x));
  return 1.0f / (1.0f + e);
}

// splitmix-style avalanche with two constants of splitmix64 (public domain),
// then an AND with a NON-power-of-2 mask; the zmix source does exactly this
// at the byte-2 call site, so the port keeps it.
inline uint32_t Hsh(uint64_t x, uint32_t mask) {
  x *= 0x9E3779B97F4A7C15ull;
  x ^= x >> 29;
  x *= 0xBF58476D1CE4E5B9ull;
  x ^= x >> 32;
  return (uint32_t)x & mask;
}

// Node id: exact for codeword byte 0 and byte 1, hashed for byte 2.
inline uint32_t NodeId(int bytepos, uint32_t b0, uint32_t b1, uint32_t nodeix) {
  if (bytepos == 0) return nodeix;                        // 1..127
  if (bytepos == 1) return 128u + (b0 - 128u) * 128u + nodeix;  // <= 16639
  return kNodeBase2 +
      Hsh(((uint64_t)b0 << 20) ^ ((uint64_t)b1 << 8) ^ (uint64_t)nodeix,
          kNodeMask - kNodeBase2);
}

}  // namespace

// --------------------------------------------------------------------------
// The state.
// --------------------------------------------------------------------------
// The scalars stand first: their offsets fit a one-byte displacement on the
// per-bit path.  The state heads the one block of Create(); the tables follow.
struct State {
  // learned tables (inside the block, behind the state)
  float* nd;      // [kNodeCount][kD]  trie-node weight rows
  float* nb;      // [kNodeCount]      trie-node biases
  float* e1;      // [kVMax][kD]       the shared embedding table

  // per-bit state carried from Forward() to Perceive()
  uint32_t nodeix;
  uint32_t nid;
  float plbl;
  bool live;

  bool cvec_valid;
  bool escape_next;

  // causal parse of the coded byte stream (see the geometry note below)
  uint32_t breg;      // partial-byte register, 1 = byte boundary, >= 256 = full
  int first_bit;      // MSB of the current byte
  int expecting;      // 0 = token boundary, 1/2 = awaiting continuation byte
  uint32_t pfx0, pfx1;

  // word history
  uint32_t ring[kCtx];            // ring[0] = most recent
  float lampow[kCtx];             // lambda^s by iterated f32 multiply
  // per-token induction cache: resolved once per ring state, reused per bit
  uint8_t ind_code[4][3];
  uint8_t ind_nb[4];
  uint32_t ind_slot[4];
  uint8_t ind_cand_n;
  bool ind_ready;

  // per-token working state
  float topic[kD];
  float cvec[kD];
  float gacc[kD];

  // glibc hands a large calloc out at mmap + 16; with sizeof(State) = 48 mod
  // 64 the node and embedding rows (384 B) start on a cache line: 6 lines per
  // row instead of 7.  Layout only, no value depends on it.
  char pad_[12];
};
static_assert(sizeof(State) % 64 == 48, "rows on cache lines (see pad_)");

namespace {

static inline IndEntry* IndTab(int which) {
  if (which == 1) return g_ind_tab1;
  if (which == 2) return g_ind_tab2;
  if (which == 3) return g_ind_tab3;
  return g_ind_tab4;
}

static inline uint32_t IndKey3(const State* s) {
  uint32_t h = s->ring[0] * 0x9E3779B1u;
  h ^= s->ring[1] * 0x85EBCA6Bu + 0x7F4A7C15u;
  h ^= (s->ring[2] * 0xC2B2AE35u) >> 7;
  return h;
}

static inline uint32_t IndKey4(const State* s) {
  uint32_t h = IndKey3(s);
  h ^= (s->ring[3] * 0x27D4EB2Fu) + (h >> 11);
  h *= 0x165667B1u;
  return h ^ (h >> 15);
}

static inline uint32_t IndKeyFor(const State* s, int which) {
  if (which == 1) return s->ring[0];
  if (which == 2) return (s->ring[0] << 16) | (s->ring[1] & 0xFFFFu);
  if (which == 3) return IndKey3(s);
  return IndKey4(s);
}

static inline IndEntry8* V3Tab(int which) {
  if (which == 1) return g_v3_tab1;
  if (which == 2) return g_v3_tab2;
  if (which == 3) return g_v3_tab3;
  return g_v3_tab4;
}

static inline bool IndFindV3(State* s, int which, uint32_t& rank) {
  const uint32_t key = IndKeyFor(s, which);
  const uint32_t sl = IndHash32(key) & kV3IndMask;
  s->ind_slot[which - 1] = sl;
  const IndEntry8& e = V3Tab(which)[sl];
  if (e.val != 0 && e.key == key) {
    rank = e.val - 1u;
    return true;
  }
  return false;
}

static inline uint32_t IndSetBase(uint32_t key, uint32_t probe, uint32_t sets) {
  uint32_t h = (probe == 0) ? IndHash32(key)
                            : IndHash32(key ^ (0x9E3779B9u * (probe + 1u)));
  return (h & (sets - 1u)) * g_ind_ways;
}

// Find a key in one table and record the slot the next store will use.
static inline bool IndFindAndSlot(State* s, int which, uint32_t& rank) {
  const IndEntry* t = IndTab(which);
  uint32_t key;
  if (which == 1) key = s->ring[0];
  else if (which == 2) key = (s->ring[0] << 16) | (s->ring[1] & 0xFFFFu);
  else if (which == 3) key = IndKey3(s);
  else key = IndKey4(s);
  const uint32_t sets = g_ind_size / g_ind_ways;
  if (g_ind_ways == 1 && g_ind_probes == 1) {
    const uint32_t sl = IndSetBase(key, 0, sets);
    s->ind_slot[which - 1] = sl;
    const IndEntry& e = t[sl];
    if (e.val != 0 && e.key == key) {
      rank = e.val - 1u;
      return true;
    }
    return false;
  }
  uint32_t empty = 0xFFFFFFFFu;
  uint32_t victim = 0xFFFFFFFFu;
  uint32_t victim_stamp = 0xFFFFFFFFu;
  for (uint32_t p = 0; p < g_ind_probes; ++p) {
    const uint32_t base = IndSetBase(key, p, sets);
    for (uint32_t w = 0; w < g_ind_ways; ++w) {
      const uint32_t sl = base + w;
      const IndEntry& e = t[sl];
      const uint32_t v0 = e.val;
      if (v0 != 0 && e.key == key) {
        s->ind_slot[which - 1] = sl;
        rank = v0 - 1u;
        return true;
      }
      if (v0 == 0 && empty == 0xFFFFFFFFu) {
        empty = sl;
      }
      if (v0 != 0 && e.stamp < victim_stamp) {
        victim_stamp = e.stamp;
        victim = sl;
      }
    }
  }
  s->ind_slot[which - 1] = (empty != 0xFFFFFFFFu) ? empty : victim;
  return false;
}

// Warm the hash slots for the current word history so the next Forward()
// does not stall on the four induction tables.
static inline void PrefetchInd(const State* s) {
  if (g_ind_v3) {
    for (int lv = 1; lv <= 4; ++lv) {
      const uint32_t sl = IndHash32(IndKeyFor(s, lv)) & kV3IndMask;
      __builtin_prefetch(&V3Tab(lv)[sl]);
    }
    return;
  }
  const uint32_t sets = g_ind_size / g_ind_ways;
  const int start = g_ind_k4 ? 4 : (g_ind_k3 ? 3 : 2);
  for (int lv = start; lv >= 1; --lv) {
    const IndEntry* t = IndTab(lv);
    uint32_t key;
    if (lv == 1) key = s->ring[0];
    else if (lv == 2) key = (s->ring[0] << 16) | (s->ring[1] & 0xFFFFu);
    else if (lv == 3) key = IndKey3(s);
    else key = IndKey4(s);
    for (uint32_t p = 0; p < g_ind_probes; ++p) {
      const uint32_t base = IndSetBase(key, p, sets);
      __builtin_prefetch(&t[base]);
      if (g_ind_ways > 1) __builtin_prefetch(&t[base + g_ind_ways - 1]);
    }
  }
}

// Resolve the ordered follower-rank candidates for the current word history.
// The ring and tables are constant between TokenDone() calls, so this runs
// once per token instead of on every coded bit.
static inline void ResolveInd(State* s) {
  s->ind_cand_n = 0;
  s->ind_ready = true;
  if (g_ind_v3) {
    static const int v3order[4] = {4, 3, 2, 1};
    for (int i = 0; i < 4; ++i) {
      uint32_t rank = 0;
      if (!IndFindV3(s, v3order[i], rank)) continue;
      uint8_t b[3] = {0, 0, 0};
      const int nb = RankToCode(rank, b);
      const uint32_t ci = s->ind_cand_n++;
      s->ind_nb[ci] = static_cast<uint8_t>(nb > 0 ? nb : 0);
      if (nb > 0) {
        s->ind_code[ci][0] = b[0];
        if (nb > 1) s->ind_code[ci][1] = b[1];
        if (nb > 2) s->ind_code[ci][2] = b[2];
      }
    }
    return;
  }
  int order[4];
  int n = 0;
  if (g_ind_k3) {
    if (g_ind_k4) order[n++] = 4;
    order[n++] = 3;
  }
  order[n++] = 2;
  order[n++] = 1;
  bool matched_any = false;
  uint32_t rank = 0;
  for (int i = 0; i < n; ++i) {
    const bool hit = IndFindAndSlot(s, order[i], rank);
    if (hit && (g_ind_fallback || !matched_any)) {
      uint8_t b[3] = {0, 0, 0};
      const int nb = RankToCode(rank, b);
      const uint32_t ci = s->ind_cand_n++;
      s->ind_nb[ci] = static_cast<uint8_t>(nb > 0 ? nb : 0);
      if (nb > 0) {
        s->ind_code[ci][0] = b[0];
        if (nb > 1) s->ind_code[ci][1] = b[1];
        if (nb > 2) s->ind_code[ci][2] = b[2];
      }
      matched_any = true;
    }
  }
}

static inline void IndStore(State* s, uint32_t rank) {
  if (g_ind_mode == 0) return;
  if (!s->ind_ready) ResolveInd(s);
  const uint32_t v = rank + 1u;
  if (g_ind_v3) {
    for (int lv = 1; lv <= 4; ++lv) {
      const uint32_t sl = s->ind_slot[lv - 1];
      const uint32_t key = IndKeyFor(s, lv);
      IndEntry8& e = V3Tab(lv)[sl];
      e.key = key;
      e.val = v;
    }
    return;
  }
  for (int lv = 1; lv <= 4; ++lv) {
    if (lv == 3 && !g_ind_k3) continue;
    if (lv == 4 && !g_ind_k4) continue;
    const uint32_t sl = s->ind_slot[lv - 1];
    ++g_ind_clock;
    if (sl == 0xFFFFFFFFu) continue;
    IndEntry* t = IndTab(lv);
    uint32_t key;
    if (lv == 1) key = s->ring[0];
    else if (lv == 2) key = (s->ring[0] << 16) | (s->ring[1] & 0xFFFFu);
    else if (lv == 3) key = IndKey3(s);
    else key = IndKey4(s);
    t[sl].key = key;
    t[sl].val = v;
    t[sl].stamp = g_ind_clock;
  }
}

static inline int IndNextBitCode(const State* s, const uint8_t* b, int nb) {
  const int bp = s->expecting;
  if (nb == 0 || bp >= nb) return -1;
  if (bp == 1 && s->pfx0 != b[0]) return -1;
  if (bp == 2 && (s->pfx0 != b[0] || s->pfx1 != b[1])) return -1;
  const uint32_t br = s->breg;
  const int lg = 31 - __builtin_clz(br);
  const int k = lg - 1;  // payload bits already coded in this byte (0..6)
  const uint32_t mask = (1u << k) - 1u;
  const uint32_t cur_prefix = s->nodeix - (1u << k);
  const uint8_t cbyte = b[bp];
  const uint32_t cprefix = (static_cast<uint32_t>(cbyte) >> (7 - k)) & mask;
  if (cur_prefix != cprefix) return -1;
  const int shift = 6 - k;
  return (cbyte >> shift) & 1;
}

// The instrument rnd(): a fixed-seed xorshift64 mapped to [0,1).
inline double Rnd(uint64_t* st) {
  *st ^= *st << 13;
  *st ^= *st >> 7;
  *st ^= *st << 17;
  return (double)(*st >> 11) / 9007199254740992.0;
}

inline void BuildCvec(State* s) {
  // tied decay: topic term first, then the ring, s ascending -- the same f32
  // order as the instrument.  Rebuilt once per token, lazily.
#if WL_AVX2 && defined(__AVX2__)
  const __m256 tw = _mm256_set1_ps(kTopicW);
  for (int k = 0; k < kD; k += 8) {
    _mm256_storeu_ps(s->cvec + k, _mm256_mul_ps(tw, _mm256_loadu_ps(s->topic + k)));
  }
  for (int sx = 0; sx < kCtx; ++sx) {
    const float w = s->lampow[sx];
    const float* e = s->e1 + (size_t)s->ring[sx] * kD;
    const __m256 wv = _mm256_set1_ps(w);
    for (int k = 0; k < kD; k += 8) {
      __m256 cv = _mm256_loadu_ps(s->cvec + k);
      __m256 ev = _mm256_loadu_ps(e + k);
      cv = _mm256_add_ps(cv, _mm256_mul_ps(wv, ev));
      _mm256_storeu_ps(s->cvec + k, cv);
    }
  }
#else
  for (int k = 0; k < kD; ++k) s->cvec[k] = kTopicW * s->topic[k];
  for (int sx = 0; sx < kCtx; ++sx) {
    const float w = s->lampow[sx];
    const float* e = s->e1 + (size_t)s->ring[sx] * kD;
    for (int k = 0; k < kD; ++k) s->cvec[k] += w * e[k];
  }
#endif
  s->cvec_valid = true;
}

// Back to the token boundary; the token gradient is spent.  The common end of
// TokenDone() and of a parse abort, therefore not inlined.
__attribute__((noinline)) void TokenEnde(State* s) {
  s->expecting = 0;
  s->cvec_valid = false;
  memset(s->gacc, 0, sizeof(s->gacc));
}

inline void ParseAbort(State* s) {
  // Invalid continuation: treat the bytes as literals and never reach token
  // end; discard the aborted token gradient and reset.  No abort occurred on
  // the measured inputs, so this is armour, not a hot path.
  TokenEnde(s);
}

void TokenDone(State* s, uint32_t r) {
  const size_t ri = (r < (uint32_t)kVMax) ? (size_t)r : (size_t)(kVMax - 1);
  // Each ring word descends the lambda^s-WEIGHTED gradient, clamped per
  // element AFTER the weighting; duplicates in the ring update sequentially.
#if WL_AVX2 && defined(__AVX2__)
  const __m256 clp = _mm256_set1_ps(kGradClamp);
  const __m256 nclp = _mm256_set1_ps(-kGradClamp);
  for (int sx = 0; sx < kCtx; ++sx) {
    const float w = s->lampow[sx];
    const float ew = kEtaE * w;
    float* e = s->e1 + (size_t)s->ring[sx] * kD;
    const __m256 ewv = _mm256_set1_ps(ew);
    for (int k = 0; k < kD; k += 8) {
      __m256 gk = _mm256_mul_ps(ewv, _mm256_loadu_ps(s->gacc + k));
      gk = _mm256_min_ps(gk, clp);
      gk = _mm256_max_ps(gk, nclp);
      __m256 ev = _mm256_loadu_ps(e + k);
      _mm256_storeu_ps(e + k, _mm256_sub_ps(ev, gk));
    }
  }
  {
    const float* er = s->e1 + ri * kD;
    const __m256 rv = _mm256_set1_ps(kTopicRate);
    for (int k = 0; k < kD; k += 8) {
      __m256 tv = _mm256_loadu_ps(s->topic + k);
      __m256 ev = _mm256_loadu_ps(er + k);
      _mm256_storeu_ps(s->topic + k, _mm256_add_ps(tv, _mm256_mul_ps(rv, _mm256_sub_ps(ev, tv))));
    }
  }
#else
  for (int sx = 0; sx < kCtx; ++sx) {
    const float w = s->lampow[sx];
    float* e = s->e1 + (size_t)s->ring[sx] * kD;
    for (int k = 0; k < kD; ++k) {
      float gk = kEtaE * w * s->gacc[k];
      gk = gk > kGradClamp ? kGradClamp : gk;     // two selections: the same
      gk = gk < -kGradClamp ? -kGradClamp : gk;   // values as if / else if
      e[k] -= gk;
    }
  }
  {   // topic EMA from the completed token row, read AFTER the updates
    const float* er = s->e1 + ri * kD;
    for (int k = 0; k < kD; ++k) s->topic[k] += kTopicRate * (er[k] - s->topic[k]);
  }
#endif
  if (g_ind_mode != 0) IndStore(s, static_cast<uint32_t>(ri));
  memmove(&s->ring[1], &s->ring[0], (kCtx - 1) * sizeof(s->ring[0]));
  s->ring[0] = (uint32_t)ri;
  s->ind_ready = false;
  if (g_ind_mode != 0) PrefetchInd(s);
  TokenEnde(s);   // also clears expecting, which nothing above reads
}

void ByteDone(State* s, uint32_t byte) {
  if (s->escape_next) {           // the escaped literal: consumed, no effect
    s->escape_next = false;
    return;
  }
  if (s->expecting == 0) {
    if (byte == 0x0Cu) {
      s->escape_next = true;
    } else if (byte < 0x80u) {
      // literal: the model uses only word history
    } else if (byte <= 0xCFu) {
      TokenDone(s, byte - 0x80u);                       // band 1
    } else {
      s->pfx0 = byte;                                   // continuation follows
      s->expecting = 1;
    }
    return;
  }
  if (s->expecting == 1) {
    if (byte >= 0x80u && byte <= 0xCFu) {
      TokenDone(s, 80u + (s->pfx0 - 0xD0u) * 80u + (byte - 0x80u));   // band 2
    } else if (byte >= 0xD0u) {
      s->pfx1 = byte;
      s->expecting = 2;
    } else {
      ParseAbort(s);
    }
    return;
  }
  // expecting == 2
  if (byte >= 0x80u && byte <= 0xCFu) {
    if (s->pfx0 >= 0xF0u && s->pfx1 <= 0xEFu) {
      TokenDone(s, 3920u + 80u * (32u * (s->pfx0 - 0xF0u) + (s->pfx1 - 0xD0u))
                + (byte - 0x80u));                                    // band 3
    } else if (s->pfx0 >= 0xF0u) {
      TokenDone(s, 44880u + (s->pfx0 - 0xF0u) * 1280u
                + (s->pfx1 - 0xF0u) * 80u + (byte - 0x80u));           // band 4
    } else {
      ParseAbort(s);
    }
  } else {
    ParseAbort(s);
  }
  // every branch above ends in TokenEnde(): expecting is 0 here
}

}  // namespace

// --------------------------------------------------------------------------
// Public interface.
// --------------------------------------------------------------------------

State* Create() {
  // ONE allocation: the state, then node rows, embeddings and biases.  calloc
  // hands out zero pages that stay lazy until touched (header, divergence C),
  // and a reset gives the whole block back with one free().
  constexpr size_t kNd = (size_t)kNodeCount * kD;
  constexpr size_t kE = (size_t)kVMax * kD;
  constexpr size_t kBytes = sizeof(State) + (kNd + kE + kNodeCount) * sizeof(float);
  State* s = (State*)calloc(kBytes, 1);
  if (s == nullptr) abort();   // no 76 MB: a host fault, SIGABRT is loud
  AdviseHuge(s, kBytes);
  float* t = (float*)(s + 1);
  s->nd = t;
  s->e1 = t + kNd;
  s->nb = t + kNd + kE;
  // Fixed-seed xorshift, the instrument draw order, no burn-in.
  uint64_t st = kSeed;
  // The factor 2.0 * kInitScale folds to the double 0.1 exactly and x * 2.0
  // is exact, so the product is the instrument's (x * 2.0) * kInitScale.
  for (size_t i = 0; i < kE; ++i)
    s->e1[i] = (float)((Rnd(&st) - 0.5) * (2.0 * kInitScale));
  float w = 1.0f;
  for (int i = 0; i < kCtx; ++i) { s->lampow[i] = w; w *= kLambda; }
  g_ind_mode = 0;
  g_ind_bias = 2.0f;
  s->breg = 1;
  s->nodeix = 1;
  return s;
}

void Destroy(State* s) { free(s); }

static void ConfigureInd(uint32_t bits, uint32_t ways, uint32_t probes,
                         uint32_t fallback, uint32_t k3, uint32_t k4,
                         float bias) {
  g_ind_bits = bits;
  g_ind_size = 1u << bits;
  g_ind_ways = ways;
  g_ind_probes = probes;
  g_ind_fallback = fallback;
  g_ind_k3 = k3;
  g_ind_k4 = k4;
  g_ind_bias = bias;
  g_ind_clock = 0;
  free(g_ind_tab1); free(g_ind_tab2); free(g_ind_tab3); free(g_ind_tab4);
  g_ind_tab1 = g_ind_tab2 = g_ind_tab3 = g_ind_tab4 = nullptr;
  const size_t nslots = g_ind_size;
  g_ind_tab1 = (IndEntry*)calloc(nslots, sizeof(IndEntry));
  g_ind_tab2 = (IndEntry*)calloc(nslots, sizeof(IndEntry));
  if (g_ind_k3) g_ind_tab3 = (IndEntry*)calloc(nslots, sizeof(IndEntry));
  if (g_ind_k4) g_ind_tab4 = (IndEntry*)calloc(nslots, sizeof(IndEntry));
  if (!g_ind_tab1 || !g_ind_tab2 ||
      (g_ind_k3 && !g_ind_tab3) || (g_ind_k4 && !g_ind_tab4)) abort();
  const size_t tbytes = nslots * sizeof(IndEntry);
  AdviseHuge(g_ind_tab1, tbytes);
  AdviseHuge(g_ind_tab2, tbytes);
  if (g_ind_k3) AdviseHuge(g_ind_tab3, tbytes);
  if (g_ind_k4) AdviseHuge(g_ind_tab4, tbytes);
}

void SetV2(State* s, bool enabled) {
  (void)s;
  g_ind_v3 = false;
  g_ind_mode = enabled ? 3 : 0;
  if (!enabled) {
    g_ind_bias = 2.0f;
    return;
  }
  g_ind_mode = 3;
  ConfigureInd(16, 1, 1, 0, 0, 0, 3.0f);
}

void SetV3(State* s) {
  (void)s;
  g_ind_v3 = true;
  g_ind_mode = 3;
  g_ind_bias = 2.5f;
  free(g_ind_tab1); free(g_ind_tab2); free(g_ind_tab3); free(g_ind_tab4);
  g_ind_tab1 = g_ind_tab2 = g_ind_tab3 = g_ind_tab4 = nullptr;
  free(g_v3_tab1); free(g_v3_tab2); free(g_v3_tab3); free(g_v3_tab4);
  g_v3_tab1 = g_v3_tab2 = g_v3_tab3 = g_v3_tab4 = nullptr;
  const size_t bytes = static_cast<size_t>(kV3IndSize) * sizeof(IndEntry8);
  g_v3_tab1 = (IndEntry8*)calloc(kV3IndSize, sizeof(IndEntry8));
  g_v3_tab2 = (IndEntry8*)calloc(kV3IndSize, sizeof(IndEntry8));
  g_v3_tab3 = (IndEntry8*)calloc(kV3IndSize, sizeof(IndEntry8));
  g_v3_tab4 = (IndEntry8*)calloc(kV3IndSize, sizeof(IndEntry8));
  if (!g_v3_tab1 || !g_v3_tab2 || !g_v3_tab3 || !g_v3_tab4) abort();
  AdviseHuge(g_v3_tab1, bytes);
  AdviseHuge(g_v3_tab2, bytes);
  AdviseHuge(g_v3_tab3, bytes);
  AdviseHuge(g_v3_tab4, bytes);
}

void ResetContext(State* s) {
  memset(s->ring, 0, sizeof(s->ring));
  s->ind_ready = false;
  s->ind_cand_n = 0;
  memset(s->topic, 0, sizeof(s->topic));
  memset(s->cvec, 0, sizeof(s->cvec));
  memset(s->gacc, 0, sizeof(s->gacc));
  s->cvec_valid = false;
  s->live = false;
  s->escape_next = false;
  s->expecting = 0;
  s->pfx0 = s->pfx1 = 0;
  s->nodeix = 1;
  s->breg = 1;
  s->first_bit = 0;
  s->nid = 0;
  s->plbl = 0.0f;
}

float Forward(State* s) {
  s->live = false;
  if (s->breg == 1) return 0.0f;       // the MSB: codeword / literal flag
  if (s->escape_next) return 0.0f;     // the escaped literal byte
  const int bp = s->expecting;
  if (bp == 0 && s->first_bit == 0) return 0.0f;   // literal byte
  if (!s->cvec_valid) BuildCvec(s);
  const uint32_t nid = NodeId(bp, s->pfx0, s->pfx1, s->nodeix);
  const float* nv = s->nd + (size_t)nid * kD;
  float zl = s->nb[nid];
#if WL_AVX2 && defined(__AVX2__)
  // Fixed 4-accumulator reduction order (deterministic encode/decode).
  __m256 acc0 = _mm256_setzero_ps();
  __m256 acc1 = _mm256_setzero_ps();
  __m256 acc2 = _mm256_setzero_ps();
  __m256 acc3 = _mm256_setzero_ps();
  for (int k = 0; k < kD; k += 32) {
    acc0 = _mm256_add_ps(acc0, _mm256_mul_ps(_mm256_loadu_ps(s->cvec + k), _mm256_loadu_ps(nv + k)));
    if (k + 8 < kD) acc1 = _mm256_add_ps(acc1, _mm256_mul_ps(_mm256_loadu_ps(s->cvec + k + 8), _mm256_loadu_ps(nv + k + 8)));
    if (k + 16 < kD) acc2 = _mm256_add_ps(acc2, _mm256_mul_ps(_mm256_loadu_ps(s->cvec + k + 16), _mm256_loadu_ps(nv + k + 16)));
    if (k + 24 < kD) acc3 = _mm256_add_ps(acc3, _mm256_mul_ps(_mm256_loadu_ps(s->cvec + k + 24), _mm256_loadu_ps(nv + k + 24)));
  }
  __m256 acc = _mm256_add_ps(_mm256_add_ps(acc0, acc1), _mm256_add_ps(acc2, acc3));
  alignas(32) float tmp[8];
  _mm256_store_ps(tmp, acc);
  zl += (((((tmp[0] + tmp[1]) + tmp[2]) + tmp[3]) + tmp[4]) + tmp[5]) + tmp[6] + tmp[7];
#else
  // Same fixed grouping as the AVX path: four sets of eight lane
  // accumulators over k += 32, lane-wise ((acc0+acc1)+(acc2+acc3)), then
  // left-to-right 8-lane sum added once to the bias. Do not reassociate.
  float acc0[8] = {}, acc1[8] = {}, acc2[8] = {}, acc3[8] = {};
  for (int k = 0; k < kD; k += 32) {
    for (int j = 0; j < 8; ++j) {
      acc0[j] += s->cvec[k + j] * nv[k + j];
      if (k + 8 < kD) acc1[j] += s->cvec[k + 8 + j] * nv[k + 8 + j];
      if (k + 16 < kD) acc2[j] += s->cvec[k + 16 + j] * nv[k + 16 + j];
      if (k + 24 < kD) acc3[j] += s->cvec[k + 24 + j] * nv[k + 24 + j];
    }
  }
  float tmp[8];
  for (int j = 0; j < 8; ++j) tmp[j] = (acc0[j] + acc1[j]) + (acc2[j] + acc3[j]);
  zl += ((((((tmp[0] + tmp[1]) + tmp[2]) + tmp[3]) + tmp[4]) + tmp[5]) + tmp[6]) + tmp[7];
#endif
  if (g_ind_mode != 0) {
    if (!s->ind_ready) ResolveInd(s);
    int pb = -1;
    for (uint32_t i = 0; i < s->ind_cand_n; ++i) {
      pb = IndNextBitCode(s, s->ind_code[i], s->ind_nb[i]);
      if (pb >= 0) break;
    }
    if (pb == 0) zl -= g_ind_bias;
    else if (pb == 1) zl += g_ind_bias;
  }
  zl = zl > kLogitClamp ? kLogitClamp : zl;
  zl = zl < -kLogitClamp ? -kLogitClamp : zl;
  s->nid = nid;
  s->plbl = SquashF(zl);
  s->live = true;
  return zl;
}

void Perceive(State* s, int bit) {
  const int y = bit & 1;
  if (s->live) {
    const float g = s->plbl - (float)y;
    float* nv = s->nd + (size_t)s->nid * kD;
    const float ge = kEtaN * g;
    // Instrument order: gacc from the OLD node row, then descend that row.
#if WL_AVX2 && defined(__AVX2__)
    const __m256 gv = _mm256_set1_ps(g);
    const __m256 gev = _mm256_set1_ps(ge);
    for (int k = 0; k < kD; k += 8) {
      __m256 old = _mm256_loadu_ps(nv + k);
      __m256 ga = _mm256_loadu_ps(s->gacc + k);
      __m256 cv = _mm256_loadu_ps(s->cvec + k);
      ga = _mm256_add_ps(ga, _mm256_mul_ps(gv, old));
      _mm256_storeu_ps(s->gacc + k, ga);
      _mm256_storeu_ps(nv + k, _mm256_sub_ps(old, _mm256_mul_ps(gev, cv)));
    }
#else
    for (int k = 0; k < kD; ++k) {
      s->gacc[k] += g * nv[k];
      nv[k] -= ge * s->cvec[k];
    }
#endif
    s->nb[s->nid] -= ge;
    s->nodeix = s->nodeix * 2u + (uint32_t)y;
    s->live = false;
  }
  if (s->breg == 1) s->first_bit = y;
  s->breg = (s->breg << 1) | (uint32_t)y;
  if (s->breg < 256u) {
    if (!s->escape_next && !(s->expecting == 0 && s->first_bit == 0)) {
      const uint32_t nid = NodeId(s->expecting, s->pfx0, s->pfx1, s->nodeix);
      const float* nv = s->nd + (size_t)nid * kD;
      for (int k = 0; k < kD; k += 16) __builtin_prefetch(nv + k, 0, 3);
      __builtin_prefetch(&s->nb[nid], 0, 3);
    }
    return;
  }
  const uint32_t byte = s->breg & 0xFFu;
  s->breg = 1;
  s->nodeix = 1;
  ByteDone(s, byte);
}

bool Live(const State* s) { return s->live; }
float LastLiveProbability(const State* s) { return s->plbl; }

bool ObserveNonLive(State* s, int byte) {
#if WL_LOWBYTE
  if ((byte & 0x80) != 0 && !s->escape_next) return false;
  // Bitwise replay for a non-live byte only mutates first_bit / breg / nodeix
  // and then calls ByteDone(); reproduce that state transition directly.
  s->first_bit = (byte >> 7) & 1;
  s->breg = 1;
  s->nodeix = 1;
  ByteDone(s, (uint32_t)(byte & 0xFF));
  return true;
#else
  (void)s; (void)byte;
  return false;
#endif
}

}  // namespace word_label

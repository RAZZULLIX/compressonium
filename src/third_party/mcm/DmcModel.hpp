// Compact bitwise DMC model for the WRS6 profile 7 CM input.
// Mechanism ported from hook/ocamyd (DMC) and paq8px DmcModel:
// bytewise order-1 initial state graph, adaptive fixed-point transition
// counts, state cloning with proportional count redistribution, and a
// ramping cloning threshold.  Counts-only prediction; node prefetch hides
// most of the state-graph access latency, and cloning checks are skipped
// once the fixed node table is full.
#pragma once
#include <cstdint>
#include <vector>
#if defined(__linux__)
#include <sys/mman.h>
#endif

class DmcHistModel {
public:
  static constexpr uint32_t kDefaultNodeBits = 21;  // 2^21 * 12 B = 24 MiB
  static constexpr uint32_t kDefaultThreshold = 512;

  struct Node {
    uint32_t nx0;
    uint32_t nx1;
    uint16_t c0;
    uint16_t c1;
  };
  static_assert(sizeof(Node) == 12, "DMC node must stay 12 bytes");

private:
  std::vector<Node> t_;
  uint32_t top_ = 0;
  uint32_t curr_ = 0;
  uint32_t threshold_ = 2;
  uint32_t thresholdFine_ = 0;
  bool full_ = false;
  bool ready_ = false;

public:
  void Configure(uint32_t node_bits, uint32_t th_start) {
    if (node_bits > 24u) node_bits = 24u;
    const uint32_t nodes = 1u << node_bits;
    if (t_.size() != nodes) t_.resize(nodes);
#if defined(__linux__)
    const size_t bytes = t_.size() * sizeof(Node);
    if (bytes >= 2u * 1024u * 1024u) {
      uintptr_t a = reinterpret_cast<uintptr_t>(t_.data());
      uintptr_t start = (a + 4095u) & ~static_cast<uintptr_t>(4095u);
      uintptr_t end = (a + bytes) & ~static_cast<uintptr_t>(4095u);
      if (end > start) {
        ::madvise(reinterpret_cast<void*>(start), end - start, MADV_HUGEPAGE);
      }
    }
#endif
    ResetGraph(th_start);
    ready_ = true;
  }

  void ResetGraph(uint32_t th_start) {
    if (th_start < 1) th_start = 1;
    if (th_start > 8192) th_start = 8192;
    top_ = curr_ = 0;
    full_ = false;
    threshold_ = th_start;
    thresholdFine_ = th_start << 11;
    const uint16_t init_c = th_start < 1024 ? 2048u : 512u;
    for (uint32_t j = 0; j < 256u; ++j) {
      for (uint32_t i = 0; i < 255u; ++i) {
        Node& nd = t_[top_];
        if (i < 127u) {
          nd.nx0 = top_ + i + 1u;
          nd.nx1 = top_ + i + 2u;
        } else {
          const uint32_t linked = (i - 127u) * 2u * 255u;
          nd.nx0 = linked;
          nd.nx1 = linked + 255u;
        }
        nd.c0 = init_c;
        nd.c1 = init_c;
        ++top_;
      }
    }
  }

  bool Ready() const { return ready_; }

  // 12-bit probability that the next bit is 1 at the current DMC state.
  inline int PredictP() const {
    const Node& nd = t_[curr_];
    __builtin_prefetch(&t_[nd.nx0]);
    if (nd.nx1 != nd.nx0) __builtin_prefetch(&t_[nd.nx1]);
    const uint32_t n0 = static_cast<uint32_t>(nd.c0) + 1u;
    const uint32_t n1 = static_cast<uint32_t>(nd.c1) + 1u;
    uint32_t p = (n1 << 12) / (n0 + n1);
    if (p < 1u) p = 1u;
    else if (p > 4094u) p = 4094u;
    return static_cast<int>(p);
  }

  inline void Update(int bit) {
    Node& cur = t_[curr_];
    uint32_t c0 = cur.c0;
    uint32_t c1 = cur.c1;
    const uint32_t ub = static_cast<uint32_t>(bit) & 1u;
    const uint32_t n = ub ? c1 : c0;  // pre-update chosen-transition count
    c0 = c0 - (c0 >> 6);
    c1 = c1 - (c1 >> 6);
    c1 += ub << 10;
    c0 += (ub ^ 1u) << 10;
    if (c0 > 65535u) c0 = 65535u;
    if (c1 > 65535u) c1 = 65535u;
    cur.c0 = static_cast<uint16_t>(c0);
    cur.c1 = static_cast<uint16_t>(c1);

    if (!full_ && n > threshold_) {
      const uint32_t next = bit ? cur.nx1 : cur.nx0;
      Node& nx = t_[next];
      uint32_t nc0 = nx.c0;
      uint32_t nc1 = nx.c1;
      const uint32_t nn = nc0 + nc1;
      if (nn > n + threshold_) {
        const uint32_t c0Top =
            static_cast<uint32_t>((static_cast<uint64_t>(nc0) * n) / nn);
        const uint32_t c1Top =
            static_cast<uint32_t>((static_cast<uint64_t>(nc1) * n) / nn);
        nx.c0 = static_cast<uint16_t>(nc0 - c0Top);
        nx.c1 = static_cast<uint16_t>(nc1 - c1Top);
        Node& top = t_[top_];
        top.c0 = static_cast<uint16_t>(c0Top);
        top.c1 = static_cast<uint16_t>(c1Top);
        top.nx0 = nx.nx0;
        top.nx1 = nx.nx1;
        if (bit) cur.nx1 = top_;
        else cur.nx0 = top_;
        ++top_;
        if (top_ >= t_.size()) full_ = true;
        if (threshold_ < 8u * 1024u) {
          ++thresholdFine_;
          threshold_ = thresholdFine_ >> 11;
        }
      }
    }
    curr_ = bit ? cur.nx1 : cur.nx0;
  }

  inline void UpdateByte(uint8_t c) {
    for (int b = 7; b >= 0; --b) Update((c >> b) & 1);
  }
};

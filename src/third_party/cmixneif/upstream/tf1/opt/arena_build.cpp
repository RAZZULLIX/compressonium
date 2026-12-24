// Change in this file: mlp_width() and the mlp.up / mlp.down sites can take
// the layer's neuron count from the tensor form instead of the constant DMLP
// (layers with removed neurons); additive only.

// Origin: fx2-cmix-transformer by Vladimir Ivanov, GPL-3.0, file cpp_infer/src/opt/arena_build.cpp.
// Ported and modified for this entry in 2026; the changes are listed in
// sections 3 and 4 of README.md and of the README of cmix-neif-1.0.
#include "../../meld.h"
#include "arena_build.h"

#include <sys/mman.h>

#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <string>

#include "../weights_io.h"
#include "glue.h"
#include "../../page_registry.h"
#include "attn.h"   // attention window (ATTN_WIN)

namespace fx2 {
namespace opt {

namespace {

[[noreturn]] void die(const char* msg) {
  std::fprintf(stderr, "%s\n", msg);
  std::exit(1);
}

constexpr size_t round64(size_t x) { return (x + 63) & ~size_t(63); }

}  // namespace

void* MapNull(size_t n) {
  void* m = ::mmap(nullptr, n, PROT_READ | PROT_WRITE,
                   MAP_PRIVATE | MAP_ANONYMOUS, -1, 0);
  if (m == MAP_FAILED) msg_stop(187);
  return m;
}

void HugeBuf::alloc(size_t n) {
  bytes = (n + (size_t(2) << 20) - 1) & ~((size_t(2) << 20) - 1);
  void* m = MapNull(bytes);
  ::madvise(m, bytes, MADV_HUGEPAGE);
  std::memset(m, 0, bytes);  // touch every page
  p = static_cast<uint8_t*>(m);
  PAGE_REGISTRY_ADD(p, bytes);
}

void HugeBuf::trim(size_t keep) {
  const size_t k = (keep + 4095) & ~size_t(4095);
  if (p && k < bytes) ::madvise(p + k, bytes - k, MADV_DONTNEED);
}

HugeBuf::~HugeBuf() {
  if (p) ::munmap(p, bytes);
}

// The buffers the vectors held (operator delete of a null
// pointer does nothing)
OptModel::~OptModel() {
  ::operator delete(rope_sin);
  ::operator delete(rope_cos);
  for (int i = 0; i < NVAN; i++) ::operator delete(van[i].ve);
#if TRAIN_MODE == 2 || TRAIN_MODE == 3
#else
  ::operator delete(unembed_f32);
#endif
}

namespace {
// N floats from operator new, as vector<float>(n) took them;
// every caller writes all of them
float* FloatPuffer(size_t n) { return static_cast<float*>(::operator new(sizeof(float) * n)); }
}  // namespace
#if TRAIN_MODE == 2 || TRAIN_MODE == 3
#else
static_assert(TID_OPT("skip_connection_weights.value") < 0 &&
                  TID_OPT("blocks.#.residual_stream_coefficient.value") < 0 &&
                  TID_OPT("blocks.#.token_embedding_coefficient.value") < 0,
              "AttnRes build, but the container has U-Net skips / residual / token coefficients (E264)");
static_assert(TID_OPT("embedding.last_table.weight.q") < 0 || TID_OPT("embedding.last_projection.weight.q") >= 0,
              "container has last_table but no last_projection (E192)");
static_assert(TID_OPT("embedding.match_table.weight.q") < 0 || TID_OPT("embedding.match_projection.weight.q") >= 0,
              "container has match_table but no match_projection (E193)");
#endif

void OptModel::load(const char* weights_path) {
  WeightsFile wf = WeightsFile::load_compressed(weights_path);

#if TRAIN_MODE == 2 || TRAIN_MODE == 3
  {  // config sanity (same checks as the naive loader)
    const WTensor& ci = wf.get("config.ints", DT_I32, {11});
#else
  {  // config sanity: the line against the container
    const int32_t* ci = wf.T(TID("config.ints")).i32();
#endif
    const int32_t want[11] = {V, D, NL, DH, NH, DMLP, ATTN_WIN,
                              DH, NH, 4, 10000};
#if TRAIN_MODE == 2 || TRAIN_MODE == 3
    for (int i = 0; i < 11; i++) {
      if (ci.i32()[i] == want[i]) continue;
      msg_stop(184);
    }
    const WTensor& ck = wf.get("config.kimi", DT_I32, {NL});
#else
    for (int i = 0; i < 11; i++)
      if (ci[i] != want[i]) msg_stop(184);
    const int32_t* ck = wf.T(TID("config.kimi")).i32();
#endif
    for (int i = 0; i < NL; i++)
#if TRAIN_MODE == 2 || TRAIN_MODE == 3
      if ((ck.i32()[i] != 0) != KIMI_L[i]) msg_stop(185);
#else
      if ((ck[i] != 0) != KIMI_L[i]) msg_stop(185);
#endif
  }

#if TRAIN_MODE == 2 || TRAIN_MODE == 3
  paket.emb_rows = V;   // The start the member initialiser had
  const bool want_last = wf.has("embedding.last_table.weight.q");
  const bool want_match = wf.has("embedding.match_table.weight.q");
#else
  constexpr bool want_last = TID_OPT("embedding.last_table.weight.q") >= 0;
  constexpr bool want_match = TID_OPT("embedding.match_table.weight.q") >= 0;
#endif
  paket.present = want_last || want_match;
#if TRAIN_MODE == 2 || TRAIN_MODE == 3
#else
  paket.emb_rows = V;
#endif
  const int emb_rows = paket.present ? 216 : V;
#if TRAIN_MODE == 2 || TRAIN_MODE == 3
  // the extra tables are ~220 KB; give them their own room instead of eating
  // into the tail slack of the weight stream
#endif
  pool.alloc(size_t(paket.present ? 20 : 16) << 20);
  size_t off = 0;
  auto take = [&](size_t n) -> uint8_t* {
    off = round64(off);
    uint8_t* q = pool.p + off;
    off += n;
#if TRAIN_MODE == 2 || TRAIN_MODE == 3
    if (off + QMAT_TAIL_SLACK > pool.bytes) msg_stop(188);
#endif
    return q;
  };

#if TRAIN_MODE == 2 || TRAIN_MODE == 3
  // dense arena site in stream order
  auto qsite = [&](const std::string& prefix, int d_out, int d_in,
                   bool biased) -> QSite {
    const WTensor& wq =
        wf.get(prefix + ".weight.q", DT_I8,
               {static_cast<uint32_t>(d_out), static_cast<uint32_t>(d_in)});
    const WTensor& ws = wf.get(prefix + ".weight.scale", DT_BF16,
                               {static_cast<uint32_t>(d_out)});
    const WTensor& sa =
        wf.get(prefix + ".quantize_activation.scale", DT_BF16, {1});
#else
  // dense arena site in stream order; iq/is/ia: weight.q, weight.scale,
  // quantize_activation.scale of one site
  auto qsite = [&](int iq, int is, int ia, int blk, int d_out, int d_in) -> QSite {
#endif
    QSite s;
#if TRAIN_MODE == 2 || TRAIN_MODE == 3
    s.s_act = bf16_to_f32(sa.bf16_bits()[0]);
    if (!(s.s_act > 0.0f)) msg_stop(183);
    float fold[DMLP > V ? DMLP : V];   // D_out <= max(DMLP, V)
    for (int o = 0; o < d_out; o++)
      fold[o] = s.s_act * bf16_to_f32(ws.bf16_bits()[o]);
#else
    s.s_act = bf16_to_f32(wf.T(ia, blk).bf16_bits()[0]);
    const uint16_t* ws = wf.T(is, blk).bf16_bits();
    float fold[DMLP > V ? DMLP : V];
    for (int o = 0; o < d_out; o++) fold[o] = s.s_act * bf16_to_f32(ws[o]);
#endif
    uint8_t* dst = take(qdense_bytes(d_out, d_in));
#if TRAIN_MODE == 2 || TRAIN_MODE == 3
    s.m = qdense_build(dst, wq.i8(), fold, d_out, d_in, biased);
#else
    s.m = qdense_build(dst, wf.T(iq, blk).i8(), fold, d_out, d_in, true);
#endif
    return s;
  };
#if TRAIN_MODE == 2 || TRAIN_MODE == 3

  // int4 sparse-column arena site (d_out must be 192): [fold | cols]
  auto qsp4 = [&](const std::string& prefix, int d_in,
                  float* s_act_out) -> QSparse4 {
    const WTensor& wq =
        wf.get(prefix + ".weight.q", DT_I8,
               {static_cast<uint32_t>(D), static_cast<uint32_t>(d_in)});
    const WTensor& ws = wf.get(prefix + ".weight.scale", DT_BF16,
                               {static_cast<uint32_t>(D)});
    const WTensor& sa =
        wf.get(prefix + ".quantize_activation.scale", DT_BF16, {1});
    float s_act = bf16_to_f32(sa.bf16_bits()[0]);
    if (!(s_act > 0.0f)) msg_stop(183);
#else
  // int4 sparse-column arena site (d_out 192): [fold | cols]
  auto qsp4 = [&](int iq, int is, int ia, int blk, int d_in, float* s_act_out) -> QSparse4 {
    const float s_act = bf16_to_f32(wf.T(ia, blk).bf16_bits()[0]);
#endif
    *s_act_out = s_act;
#if TRAIN_MODE == 2 || TRAIN_MODE == 3
#else
    const uint16_t* ws = wf.T(is, blk).bf16_bits();
#endif
    float fold[D];
#if TRAIN_MODE == 2 || TRAIN_MODE == 3
    for (int o = 0; o < D; o++)
      fold[o] = s_act * bf16_to_f32(ws.bf16_bits()[o]);
#else
    for (int o = 0; o < D; o++) fold[o] = s_act * bf16_to_f32(ws[o]);
#endif
    float* foldp = reinterpret_cast<float*>(take(sizeof(float) * D));
    uint8_t* cols = take(qsparse4_bytes(d_in));
#if TRAIN_MODE == 2 || TRAIN_MODE == 3
    return qsparse4_build(cols, foldp, wq.i8(), fold, D, d_in);
#else
    return qsparse4_build(cols, foldp, wf.T(iq, blk).i8(), fold, D, d_in);
#endif
  };
#if TRAIN_MODE == 2 || TRAIN_MODE == 3

  auto mlp_width = [&](const std::string& b) -> int {
    const WTensor& up = wf.get(b + "mlp.up.weight.q");
    if (up.dtype != DT_I8 || up.shape.size() != 2 ||
        up.shape[1] != static_cast<uint32_t>(D))
      msg_stop(189);
    const int d = static_cast<int>(up.shape[0]);
    if (d < 1 || d > DMLP) msg_stop(190);
    const WTensor& dn = wf.get(b + "mlp.down.weight.q");
    if (dn.dtype != DT_I8 || dn.shape.size() != 2 ||
        dn.shape[0] != static_cast<uint32_t>(D) ||
        dn.shape[1] != static_cast<uint32_t>(d))
      msg_stop(191);
    return d;
  };

#else
#define TF_QSITE(p, blk, d_out, d_in) \
  qsite(TID(p ".weight.q"), TID(p ".weight.scale"), TID(p ".quantize_activation.scale"), blk, d_out, d_in)
#define TF_QSP4(p, blk, d_in, s_act_out) \
  qsp4(TID(p ".weight.q"), TID(p ".weight.scale"), TID(p ".quantize_activation.scale"), blk, d_in, s_act_out)
#endif
  auto f32block = [&](const float* src, size_t n) -> float* {
    float* p = reinterpret_cast<float*>(take(sizeof(float) * n));
    std::memcpy(p, src, sizeof(float) * n);
    return p;
  };

  // ---- stream, in per-token consumption order ----
#if TRAIN_MODE == 2 || TRAIN_MODE == 3
  prior = qsp4("prior_embedding", V, &prior_s_act);

  // AttnRes replace mode (after arena_build.cpp of cmix-neif-beehive).
  // The form is told by the tensors: a container that still carries the U-Net
  // skips or the residual/token coefficients is refused.
  if (wf.has("skip_connection_weights.value") ||
      wf.has("blocks.0.residual_stream_coefficient.value") ||
      wf.has("blocks.0.token_embedding_coefficient.value"))
    msg_stop(264);
  {
    auto q192 = [&](const std::string& name, float* dst) {
      const WTensor& w = wf.get(name, DT_F32, {static_cast<uint32_t>(D)});
      std::memcpy(dst, w.f32(), sizeof(float) * D);
    };
    for (int l = 0; l < NL; l++) {
      const std::string b = "blocks." + std::to_string(l) + ".";
      q192(b + "q_mix.w", ar_q_mix[l]);
      q192(b + "q_mlp.w", ar_q_mlp[l]);
    }
    q192("blocks." + std::to_string(NL - 1) + ".q_final.w", ar_q_final);
#else
  prior = TF_QSP4("prior_embedding", -1, V, &prior_s_act);
  // AttnRes replace mode (after cmix-neif-beehive): one depth-mix query per sub-layer read, the final read
  for (int l = 0; l < NL; l++) {
    std::memcpy(ar_q_mix[l], wf.T(TID("blocks.#.q_mix.w"), l).f32(), sizeof(float) * D);
    std::memcpy(ar_q_mlp[l], wf.T(TID("blocks.#.q_mlp.w"), l).f32(), sizeof(float) * D);
#endif
  }
#if TRAIN_MODE == 2 || TRAIN_MODE == 3
#else
  std::memcpy(ar_q_final, wf.T(TID("blocks.#.q_final.w"), NL - 1).f32(), sizeof(float) * D);
  static_assert(NVAN == 4, "four value embeddings");
  static constexpr int kVeQ[4] = {TID("value_embeddings.0.inner.weight.q"), TID("value_embeddings.1.inner.weight.q"),
                                  TID("value_embeddings.2.inner.weight.q"), TID("value_embeddings.3.inner.weight.q")};
  static constexpr int kVeS[4] = {TID("value_embeddings.0.inner.weight.scale"), TID("value_embeddings.1.inner.weight.scale"),
                                  TID("value_embeddings.2.inner.weight.scale"), TID("value_embeddings.3.inner.weight.scale")};
#endif

  int ki = 0, vi = 0;
  for (int l = 0; l < NL; l++) {
#if TRAIN_MODE == 2 || TRAIN_MODE == 3
    std::string b = "blocks." + std::to_string(l) + ".";
    std::string a = b + "attention.";

#endif
    if (KIMI_L[l]) {
      KimiArenas& L = kimi[ki];
      layer2kimi[l] = ki;
#if TRAIN_MODE == 2 || TRAIN_MODE == 3
      L.qp = qsite(a + "query_projection", D, D, true);
      L.kp = qsite(a + "key_projection", D, D, true);
      L.vp = qsite(a + "value_projection", D, D, true);
      L.fg_up = qsite(a + "forget_gate_projection.up", DH, D, true);
      L.fg_down = qsite(a + "forget_gate_projection.down", D, DH, true);
      L.og_up = qsite(a + "output_gate_projection.up", DH, D, true);
      L.og_down = qsite(a + "output_gate_projection.down", D, DH, true);

      {
        const WTensor& bw =
            wf.get(a + "beta_projection.weight", DT_F32, {NH, D});
        L.beta_w = f32block(bw.f32(), size_t(NH) * D);
      }
      const char* convs[3] = {"query_convolution.weight",
                              "key_convolution.weight",
                              "value_convolution.weight"};
#else
      L.qp = TF_QSITE("blocks.#.attention.query_projection", l, D, D);
      L.kp = TF_QSITE("blocks.#.attention.key_projection", l, D, D);
      L.vp = TF_QSITE("blocks.#.attention.value_projection", l, D, D);
      L.fg_up = TF_QSITE("blocks.#.attention.forget_gate_projection.up", l, DH, D);
      L.fg_down = TF_QSITE("blocks.#.attention.forget_gate_projection.down", l, D, DH);
      L.og_up = TF_QSITE("blocks.#.attention.output_gate_projection.up", l, DH, D);
      L.og_down = TF_QSITE("blocks.#.attention.output_gate_projection.down", l, D, DH);
      L.beta_w = f32block(wf.T(TID("blocks.#.attention.beta_projection.weight"), l).f32(), size_t(NH) * D);
      static constexpr int kConv[3] = {TID("blocks.#.attention.query_convolution.weight"),
                                       TID("blocks.#.attention.key_convolution.weight"),
                                       TID("blocks.#.attention.value_convolution.weight")};
#endif
      for (int c = 0; c < 3; c++) {
#if TRAIN_MODE == 2 || TRAIN_MODE == 3
        const WTensor& cw = wf.get(a + convs[c], DT_F32, {D, 4});
#else
        const float* cw = wf.T(kConv[c], l).f32();
#endif
        float* wt = reinterpret_cast<float*>(take(sizeof(float) * 4 * D));
        for (int j = 0; j < 4; j++)  // tap-major repack, same as naive
#if TRAIN_MODE == 2 || TRAIN_MODE == 3
          for (int ch = 0; ch < D; ch++) wt[j * D + ch] = cw.f32()[ch * 4 + j];
#else
          for (int ch = 0; ch < D; ch++) wt[j * D + ch] = cw[ch * 4 + j];
#endif
        L.kw.conv_w[c] = wt;
      }
#if TRAIN_MODE == 2 || TRAIN_MODE == 3
      {
        const WTensor& dt = wf.get(a + "dt_bias", DT_F32, {D});
        L.kw.dt_bias = f32block(dt.f32(), D);
      }
      {
        const WTensor& gw =
            wf.get(a + "output_fused_norm_gate.weight", DT_F32, {DH});
        L.kw.gn_w = f32block(gw.f32(), DH);
      }
      {
        const WTensor& al = wf.get(a + "log_baseline_decay_rate", DT_F32, {NH});
        for (int h = 0; h < NH; h++) L.kw.a_neg[h] = -std::exp(al.f32()[h]);
      }
      L.op = qsite(a + "output_projection", D, D, true);
#else
      L.kw.dt_bias = f32block(wf.T(TID("blocks.#.attention.dt_bias"), l).f32(), D);
      L.kw.gn_w = f32block(wf.T(TID("blocks.#.attention.output_fused_norm_gate.weight"), l).f32(), DH);
      const float* al = wf.T(TID("blocks.#.attention.log_baseline_decay_rate"), l).f32();
      for (int h = 0; h < NH; h++) L.kw.a_neg[h] = -std::exp(al[h]);
      L.op = TF_QSITE("blocks.#.attention.output_projection", l, D, D);
#endif
      ki++;
    } else {
      VanArenas& L = van[vi];
      layer2van[l] = vi;
#if TRAIN_MODE == 2 || TRAIN_MODE == 3
      L.qp = qsite(a + "query_projection", D, D, true);
      constexpr int KVH = 1;
      L.kp = qsite(a + "key_projection", KVH * DH, D, true);
      L.vp = qsite(a + "value_projection", KVH * DH, D, true);
      L.op = qsite(a + "output_projection", D, D, true);
      const WTensor& qs = wf.get(a + "quantize_queries.scale", DT_BF16, {NH});
      const WTensor& ks = wf.get(a + "quantize_keys.scale", DT_BF16, {KVH});
      const WTensor& vs = wf.get(a + "quantize_values.scale", DT_BF16, {KVH});
#else
      L.qp = TF_QSITE("blocks.#.attention.query_projection", l, D, D);
      constexpr int KVH = 1;   // query head h reads K/V head h % KVH
      L.kp = TF_QSITE("blocks.#.attention.key_projection", l, KVH * DH, D);
      L.vp = TF_QSITE("blocks.#.attention.value_projection", l, KVH * DH, D);
      L.op = TF_QSITE("blocks.#.attention.output_projection", l, D, D);
      const uint16_t* qs = wf.T(TID("blocks.#.attention.quantize_queries.scale"), l).bf16_bits();
      const uint16_t* ks = wf.T(TID("blocks.#.attention.quantize_keys.scale"), l).bf16_bits();
      const uint16_t* vs = wf.T(TID("blocks.#.attention.quantize_values.scale"), l).bf16_bits();
#endif
      for (int h = 0; h < NH; h++) {
#if TRAIN_MODE == 2 || TRAIN_MODE == 3
        L.sq[h] = bf16_to_f32(qs.bf16_bits()[h]);
        L.sk[h] = bf16_to_f32(ks.bf16_bits()[h % KVH]);
        L.sv[h] = bf16_to_f32(vs.bf16_bits()[h % KVH]);
#else
        L.sq[h] = bf16_to_f32(qs[h]);
        L.sk[h] = bf16_to_f32(ks[h % KVH]);
        L.sv[h] = bf16_to_f32(vs[h % KVH]);
#endif
        L.coef[h] = 0.125f * L.sq[h] * L.sk[h];
      }
      {
#if TRAIN_MODE == 2 || TRAIN_MODE == 3
        // value embedding of window layer vi (after arena_build.cpp of
        // cmix-neif-beehive): two mixing coefficients and a
        // V x (KVH*64) table, row = int8 value * bf16 row scale
#else
        // value embedding of window layer vi (after cmix-neif-beehive): two mixing
        // coefficients and a V x (KVH*64) table, row = int8 value * bf16 row scale
#endif
        constexpr int W = 1 * DH;
#if TRAIN_MODE == 2 || TRAIN_MODE == 3
        const WTensor& vc = wf.get(a + "value_embedding_coefficients.value", DT_F32, {2});
        L.ve_c0 = vc.f32()[0];
        L.ve_c1 = vc.f32()[1];
        const std::string vp = "value_embeddings." + std::to_string(vi) + ".inner";
        const WTensor& q = wf.get(vp + ".weight.q", DT_I8,
                                  {static_cast<uint32_t>(V), static_cast<uint32_t>(W)});
        const WTensor& sc = wf.get(vp + ".weight.scale", DT_BF16, {static_cast<uint32_t>(V)});
        L.ve = FloatPuffer(size_t(V) * W);   // The loop writes every value
#else
        const float* vc = wf.T(TID("blocks.#.attention.value_embedding_coefficients.value"), l).f32();
        L.ve_c0 = vc[0];
        L.ve_c1 = vc[1];
        const int8_t* q = wf.T(kVeQ[vi]).i8();
        const uint16_t* sc = wf.T(kVeS[vi]).bf16_bits();
        L.ve = FloatPuffer(size_t(V) * W);   // the loop writes every value
#endif
        for (int r = 0; r < V; r++) {
#if TRAIN_MODE == 2 || TRAIN_MODE == 3
          const float f = bf16_to_f32(sc.bf16_bits()[r]);
#else
          const float f = bf16_to_f32(sc[r]);
#endif
          for (int i = 0; i < W; i++)
#if TRAIN_MODE == 2 || TRAIN_MODE == 3
            L.ve[size_t(r) * W + i] = static_cast<float>(q.i8()[size_t(r) * W + i]) * f;
#else
            L.ve[size_t(r) * W + i] = static_cast<float>(q[size_t(r) * W + i]) * f;
#endif
        }
      }
      vi++;
    }
#if TRAIN_MODE == 2 || TRAIN_MODE == 3

    const int d_mlp = mlp_width(b);
    mlp[l].up = qsite(b + "mlp.up", d_mlp, D, true);
    mlp[l].down = qsp4(b + "mlp.down", d_mlp, &mlp[l].down_s_act);
#else
    const int d_mlp = static_cast<int>(wf.T(TID("blocks.#.mlp.up.weight.q"), l).shape[0]);
    mlp[l].up = TF_QSITE("blocks.#.mlp.up", l, d_mlp, D);
    mlp[l].down = TF_QSP4("blocks.#.mlp.down", l, d_mlp, &mlp[l].down_s_act);
#endif
  }
#if TRAIN_MODE == 2 || TRAIN_MODE == 3
  if (ki != OptModel::NKIMI || vi != OptModel::NVAN)
    msg_stop(186);
#endif

#if TRAIN_MODE == 2 || TRAIN_MODE == 3
  unembed = qsite("unembedding", V, D, true);
#else
  unembed = TF_QSITE("unembedding", -1, V, D);
  std::memcpy(plm_w, wf.T(TID("logit_mixing_head.weight")).f32(), sizeof(float) * D);
#endif
  {
#if TRAIN_MODE == 2 || TRAIN_MODE == 3
    if (!wf.has("logit_mixing_head.weight"))
      msg_stop(265);
    const WTensor& hw = wf.get("logit_mixing_head.weight", DT_F32, {1, static_cast<uint32_t>(D)});
    std::memcpy(plm_w, hw.f32(), sizeof(float) * D);
#else
    const int8_t* uq = wf.T(TID("unembedding.weight.q")).i8();
    const uint16_t* us = wf.T(TID("unembedding.weight.scale")).bf16_bits();
    unembed_f32 = FloatPuffer(size_t(V) * D);   // the loop writes every value
    for (int o = 0; o < V; o++) {
      const float sc = bf16_to_f32(us[o]);
      for (int i = 0; i < D; i++)
        unembed_f32[size_t(o) * D + i] = float(uq[size_t(o) * D + i]) * sc;
    }
#endif
  }
  stream_bytes = round64(off);

#if TRAIN_MODE == 2 || TRAIN_MODE == 3
  // ---- non-stream data: tail slack gap, then the normed embedding table ----
#else
  // ---- non-stream data: tail slack gap, then the embedding table ----
#endif
  off += QMAT_TAIL_SLACK;
  {
#if TRAIN_MODE == 2 || TRAIN_MODE == 3
    const WTensor& eq = wf.get("embedding.weight.q", DT_I8,
                               {static_cast<uint32_t>(emb_rows),
                                static_cast<uint32_t>(D)});
    const WTensor& es = wf.get("embedding.weight.scale", DT_BF16,
                               {static_cast<uint32_t>(emb_rows)});
    float rs[V + 8];   // Emb_rows <= V + NSENT
    for (int c = 0; c < emb_rows; c++) rs[c] = bf16_to_f32(es.bf16_bits()[c]);
    float* table =
        reinterpret_cast<float*>(take(sizeof(float) * emb_rows * D));
#else
    const int8_t* eq = wf.T(TID("embedding.weight.q")).i8();
    const uint16_t* es = wf.T(TID("embedding.weight.scale")).bf16_bits();
    float rs[V + 8];
    for (int c = 0; c < emb_rows; c++) rs[c] = bf16_to_f32(es[c]);
    float* table = reinterpret_cast<float*>(take(sizeof(float) * emb_rows * D));
#endif
    if (paket.present) {
#if TRAIN_MODE == 2 || TRAIN_MODE == 3
      // Rows without norm: the embedding norm runs per step, after the two
      // projection terms, as in the training model.
#else
      // rows without norm: the embedding norm runs per step, after the two
      // projection terms, as in the training model
#endif
      for (int c = 0; c < emb_rows; c++) {
        float* row = table + static_cast<size_t>(c) * D;
#if TRAIN_MODE == 2 || TRAIN_MODE == 3
        const int8_t* src = eq.i8() + static_cast<size_t>(c) * D;
#else
        const int8_t* src = eq + static_cast<size_t>(c) * D;
#endif
        for (int i = 0; i < D; i++) row[i] = static_cast<float>(src[i]) * rs[c];
      }
      paket.emb_rows = emb_rows;
      paket.emb_raw = table;
    }
    tok_table = table;
  }

  if (paket.present) {
#if TRAIN_MODE == 2 || TRAIN_MODE == 3
    // dequantized channel tables (row = int4 value * per-row bf16 scale, the
    // same fake-quantized row CastedEmbedding.forward() hands out)
    auto rows = [&](const std::string& prefix, int n_rows, int d) -> float* {
      const WTensor& q = wf.get(prefix + ".weight.q", DT_I8,
                                {static_cast<uint32_t>(n_rows),
                                 static_cast<uint32_t>(d)});
      const WTensor& s = wf.get(prefix + ".weight.scale", DT_BF16,
                                {static_cast<uint32_t>(n_rows)});
      float* p = reinterpret_cast<float*>(
          take(sizeof(float) * size_t(n_rows) * d));
#else
    // dequantized channel tables (row = int4 value * per-row bf16 scale)
    auto rows = [&](int iq, int is, int n_rows, int d) -> float* {
      const int8_t* q = wf.T(iq).i8();
      const uint16_t* s = wf.T(is).bf16_bits();
      float* p = reinterpret_cast<float*>(take(sizeof(float) * size_t(n_rows) * d));
#endif
      for (int r = 0; r < n_rows; r++) {
#if TRAIN_MODE == 2 || TRAIN_MODE == 3
        const float sc = bf16_to_f32(s.bf16_bits()[r]);
        for (int i = 0; i < d; i++)
          p[size_t(r) * d + i] =
              static_cast<float>(q.i8()[size_t(r) * d + i]) * sc;
#else
        const float sc = bf16_to_f32(s[r]);
        for (int i = 0; i < d; i++) p[size_t(r) * d + i] = static_cast<float>(q[size_t(r) * d + i]) * sc;
#endif
      }
      return p;
    };
    // a projection site: int4 weights kept raw, the row scale folded with the
#if TRAIN_MODE == 2 || TRAIN_MODE == 3
    // activation scale exactly as qsite() does it for the big matmuls
    auto proj = [&](const std::string& prefix, int d_in, const int8_t** q_out,
                    const float** fold_out, float* s_act_out) {
      const WTensor& wq = wf.get(prefix + ".weight.q", DT_I8,
                                 {static_cast<uint32_t>(D),
                                  static_cast<uint32_t>(d_in)});
      const WTensor& ws = wf.get(prefix + ".weight.scale", DT_BF16,
                                 {static_cast<uint32_t>(D)});
      const WTensor& sa =
          wf.get(prefix + ".quantize_activation.scale", DT_BF16, {1});
      const float s_act = bf16_to_f32(sa.bf16_bits()[0]);
      if (!(s_act > 0.0f)) msg_stop(183);
#else
    // activation scale exactly as qsite() does it
    auto proj = [&](int iq, int is, int ia, int d_in, const int8_t** q_out, const float** fold_out,
                    float* s_act_out) {
      const float s_act = bf16_to_f32(wf.T(ia).bf16_bits()[0]);
#endif
      int8_t* q = reinterpret_cast<int8_t*>(take(size_t(D) * d_in));
#if TRAIN_MODE == 2 || TRAIN_MODE == 3
      std::memcpy(q, wq.i8(), size_t(D) * d_in);
#else
      std::memcpy(q, wf.T(iq).i8(), size_t(D) * d_in);
#endif
      float* fold = reinterpret_cast<float*>(take(sizeof(float) * D));
#if TRAIN_MODE == 2 || TRAIN_MODE == 3
      for (int o = 0; o < D; o++)
        fold[o] = s_act * bf16_to_f32(ws.bf16_bits()[o]);
#else
      const uint16_t* ws = wf.T(is).bf16_bits();
      for (int o = 0; o < D; o++) fold[o] = s_act * bf16_to_f32(ws[o]);
#endif
      *q_out = q;
      *fold_out = fold;
      *s_act_out = s_act;
    };
    if (want_last) {
#if TRAIN_MODE == 2 || TRAIN_MODE == 3
      if (!wf.has("embedding.last_projection.weight.q"))
        msg_stop(192);
      paket.last_rows = rows("embedding.last_table",
                             PaketArenas::X *
                                 (emb_rows + 1),
                             PaketArenas::DSLOT);
      proj("embedding.last_projection", PaketArenas::DIN_LAST, &paket.last_q,
#else
      paket.last_rows = rows(TID("embedding.last_table.weight.q"), TID("embedding.last_table.weight.scale"),
                             PaketArenas::X * (emb_rows + 1), PaketArenas::DSLOT);
      proj(TID("embedding.last_projection.weight.q"), TID("embedding.last_projection.weight.scale"),
           TID("embedding.last_projection.quantize_activation.scale"), PaketArenas::DIN_LAST, &paket.last_q,
#endif
           &paket.last_fold, &paket.last_s_act);
      paket.has_last = true;
    }
    if (want_match) {
#if TRAIN_MODE == 2 || TRAIN_MODE == 3
      if (!wf.has("embedding.match_projection.weight.q"))
        msg_stop(193);
      paket.match_rows = rows("embedding.match_table",
                              PaketArenas::NMATCH + PaketArenas::NLEN,
                              PaketArenas::DSLOT);
      proj("embedding.match_projection", PaketArenas::DIN_MATCH,
           &paket.match_q, &paket.match_fold, &paket.match_s_act);
#else
      paket.match_rows = rows(TID("embedding.match_table.weight.q"), TID("embedding.match_table.weight.scale"),
                              PaketArenas::NMATCH + PaketArenas::NLEN, PaketArenas::DSLOT);
      proj(TID("embedding.match_projection.weight.q"), TID("embedding.match_projection.weight.scale"),
           TID("embedding.match_projection.quantize_activation.scale"), PaketArenas::DIN_MATCH, &paket.match_q,
           &paket.match_fold, &paket.match_s_act);
#endif
      paket.has_match = true;
    }
#if TRAIN_MODE == 2 || TRAIN_MODE == 3
    std::fprintf(stderr,
        "package head, embedding rows %d (V=%d + %d "
        "sentinel), last=%d match=%d, d_slot=%d\n",
        paket.emb_rows, V, PaketArenas::NSENT, (int)paket.has_last,
        (int)paket.has_match, PaketArenas::DSLOT);
#endif
  }
#if TRAIN_MODE == 2 || TRAIN_MODE == 3
#else
#undef TF_QSITE
#undef TF_QSP4
#endif

  {
#if TRAIN_MODE == 2 || TRAIN_MODE == 3
    const WTensor& fi = wf.get("rope.inv_freq", DT_F32, {32});
    std::memcpy(inv_freq, fi.f32(), sizeof(inv_freq));
    const WTensor& si = wf.get("rope.sin", DT_F32,
                               {static_cast<uint32_t>(ROPE_LEN), 32});
    const WTensor& co = wf.get("rope.cos", DT_F32,
                               {static_cast<uint32_t>(ROPE_LEN), 32});
    // Own copies as the vectors made them (one operator new
    // of 16 MiB each, sin first), so the heap sees the same requests
#else
    std::memcpy(inv_freq, wf.T(TID("rope.inv_freq")).f32(), sizeof(inv_freq));
    // own copies as the vectors made them (one operator new of 16 MiB each,
    // sin first), so the heap sees the same requests as before
#endif
    rope_sin = FloatPuffer(size_t(ROPE_LEN) * 32);
#if TRAIN_MODE == 2 || TRAIN_MODE == 3
    std::memcpy(rope_sin, si.f32(), sizeof(float) * size_t(ROPE_LEN) * 32);
#else
    std::memcpy(rope_sin, wf.T(TID("rope.sin")).f32(), sizeof(float) * size_t(ROPE_LEN) * 32);
#endif
    rope_cos = FloatPuffer(size_t(ROPE_LEN) * 32);
#if TRAIN_MODE == 2 || TRAIN_MODE == 3
    std::memcpy(rope_cos, co.f32(), sizeof(float) * size_t(ROPE_LEN) * 32);
#else
    std::memcpy(rope_cos, wf.T(TID("rope.cos")).f32(), sizeof(float) * size_t(ROPE_LEN) * 32);
#endif
    PAGE_REGISTRY_ADD(rope_sin, size_t(ROPE_LEN) * 32 * sizeof(float));
    PAGE_REGISTRY_ADD(rope_cos, size_t(ROPE_LEN) * 32 * sizeof(float));
  }
  pool.trim(off + QMAT_TAIL_SLACK);
}

}  // namespace opt
}  // namespace fx2

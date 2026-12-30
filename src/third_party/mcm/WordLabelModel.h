// The word-identity distributed-representation expert.  Implementation in
// src/third_party/mcm/WordLabelModel.cpp; integration hooks in CM.hpp,
// CM-inl.hpp and mcm_extra.hpp (WRS6 body helper, profile 5).
//
// ---------------------------------------------------------------------------
// ATTRIBUTION
//   Origin: zmix 1.0 (James Byrne), GPL-3.0-or-later, build option -Dwordlbl
//   with -Dwordlbl-ctx>0, the tied-decay variant (src/models/wordlbl.zig).
//   The MECHANISM and the swept hyper-parameters (D=96, eta_N=0.060,
//   eta_E=0.030, lambda=0.85) are taken from there; the C++ below is a port
//   of that Zig source and is stamped onto OUR dictionary geometry, not
//   theirs.  zmix in turn cites
//     Mnih and Hinton 2007, "Three New Graphical Models for Statistical
//       Language Modelling" (the log-bilinear context model), and
//     Morin and Bengio 2005, "Hierarchical Probabilistic Neural Network
//       Language Model" (the hierarchical softmax over a word tree).
//   Profile 6 adds the cheap content-addressed induction/last-occurrence cache
//   as a deterministic extension; profile 5 keeps it disabled.  Profile 7
//   upgrades that cache to 2^19 slots, 2-way/2-probe, four context depths
//   (2/3/4-word keys with single-word fallback) and bias 2.5.
//
// ---------------------------------------------------------------------------
// WHAT IT DOES, IN ONE PARAGRAPH
//   Every word model in the PAQ -> lpaq -> cmix -> fxcm lineage estimates word
//   identity through HASHED LOOKUP TABLES: each of our 65,360 dictionary words
//   is learned on its own, and nothing learned about one word transfers to a
//   word that behaves alike.  This module adds the one parameterisation that
//   DOES share: an online LOG-BILINEAR model.  Every word rank r owns a dense
//   embedding row E[r] of D floats; the context vector is the decayed sum of
//   the embeddings of the previous 16 words plus a topic average; a trie node
//   n owns a weight row N[n] plus a bias, and the probability of the next
//   coded bit of the current WRT codeword is squash(bias[n] + <cvec, N[n]>).
//   The trie is the codeword's own mixed-radix digit tree, so the cost is
//   O(D) per coded bit and never O(V).  Learning is plain SGD (NO AdaGrad, NO
//   momentum): the node row descends eta_N * g * cvec, the bias descends
//   eta_N * g, and the per-token gradient accumulated over the codeword's bits
//   descends into the embedding rows with eta_E, clamped elementwise at
//   +-0.5.  The single output is ONE layer-0 mixer input carrying the raw
//   logit (0.0 on every bit the expert cannot speak about, so a quiescent bit
//   is exactly the neutral input).
//
// ---------------------------------------------------------------------------
// WHERE OUR PORT DIFFERS FROM the zmix instrument (declared, as zmix declares
// its own divergences from wordlbl.c):
//   A. CODEWORD GEOMETRY.  zmix parses three bands (1 byte 0x80..0xCF,
//      2 bytes, 3 bytes with b1 in 0xD0..0xEF), max rank 44,879.  OUR
//      65,360-word fx2/SCOWL dictionary uses four bands (max rank 65,359);
//      the parser here follows CodeWord() in src/third_party/fx2wrt/dictionary.cpp
//      band for band.
//   B. exp.  zmix calls its vendored f64 exp and casts to f32.  We call
//      std::exp(double) from a strict-FP translation unit (-ffp-contract=off,
//      -fno-math-errno, -fno-builtin); encoder and decoder use the same build.
//   C. ONE calloc for the state and all tables instead of alloc+memset per
//      table.  zmix allocates and then memsets to zero, which makes the
//      48 MiB node table resident before the first byte; calloc'd pages are
//      already zero and stay lazy until touched.  Identical values, smaller
//      working set.
//   D. The embedding table is seeded from the SAME fixed-seed xorshift in
//      the SAME draw order as the instrument, so the initial state is a pure
//      function of D and VMAX -- no entropy, no clock, no file.
//
// ---------------------------------------------------------------------------
// FIXED FORM: the tied-decay context over 16 words, D = 96, 2^17 trie nodes,
// 65,360 embedding rows, eta_N 0.060 (also for the byte-0 nodes), eta_E
// 0.030, lambda 0.85; constants of this unit, not build options.
// MEMORY: one zero-initialized block of about 76 MB (node rows 48 MiB,
// embeddings 23.9 MiB, biases 0.5 MiB, the state); pages stay lazy until used.
#ifndef WORD_LABEL_MODEL_H_
#define WORD_LABEL_MODEL_H_

namespace word_label {

// Number of embedding rows.  Must cover every rank our encoder can assign,
// i.e. the canonical 65,360-word dictionary in src/third_party/fx2wrt/.
constexpr int kVMax = 65360;

// Opaque; the state lives entirely inside WordLabelModel.cpp, so CM.hpp only
// holds a pointer and its layout does not depend on the model geometry.
struct State;

// Cold: allocate and seed.  Aborts loudly on an allocation failure rather
// than running with a null table.
State* Create();
// Free a state created by Create(); safe on null.
void Destroy(State* s);
// Clear the per-page word-history context/ring (causal on encode and decode).
void ResetContext(State* s);
// Select the profile-6 extended model: active-word-label mixer weighting and
// the deterministically baked content-addressed induction cache.
void SetV2(State* s, bool enabled);
// Select the profile-7 cache geometry on top of the enabled model.
void SetV3(State* s);

// Hot: the MCM mixer input (p13) for THIS coded bit.  Returns the raw logit
// on the payload bits (bits 6..0) of a WRT codeword byte and EXACTLY 0.0f on
// every other bit -- so on a quiescent bit the slot carries a neutral 0.0f.
// Call once per bit, before Mix(); read LastLiveProbability() only when
// Live() is true.
float Forward(State* s);
bool Live(const State* s);
float LastLiveProbability(const State* s);
// Advance the parser by one non-live byte (low literal or escaped byte).
// Returns false if the byte can become live and must be replayed bitwise.
bool ObserveNonLive(State* s, int byte);

// Hot: train on the observed bit and advance the causal codeword parse.  Call
// once per bit, after the bit is known, in CM::ProcessBits() (high bytes) or
// after replaying the raw byte in CM::update() (low/LZP-hit bytes).
void Perceive(State* s, int bit);

}  // namespace word_label

#endif

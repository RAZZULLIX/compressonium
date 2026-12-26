# Bandit Search Doctrine

Standing operating instructions for Compressonium algorithm research.
Read this before designing or running any compression experiment.

## Core law

Every research path is an **arm in a heavy-tailed multi-armed bandit**.

- **Arm** = a search direction or representation choice, not a single line edit.
- **Reward** = real archive reduction after exactness, decode-time, RSS, and
  software-size accounting. A dead arm has negative or zero reward.
- **Cost** = engineer time, CPU hours, full-run time, memory, and added assets.
- **Signal** = both the mean reward and its **variance across strata**.

Do not assume a smooth local gradient. Compression improvements are
heavy-tailed: most arms are flat, a few move the objective by several percent.
The bandit rule is to spend cheap probes on arms with **high upside variance**
and kill flat arms quickly.

### What variance means

If an arm's smoke tests across representative strata give tiny deltas with
tiny spread, for example `+0.3%, +0.5%, +0.2%`, the arm is on a flat plateau.
Tuning it is hill-climbing a local optimum. Stop.

If an arm gives volatile results, for example `+0.3%, +33%, +2%`, that
volatility is a reason to investigate: the mechanism can move the objective
by a lot, even if only on some data. Check whether the volatility is real
leverage or a stratum artifact before promoting it.

Formally, exploration value resembles an optimistic upper bound:

```
UCB_i ~= mean_i + c * spread_i / sqrt(n_i)
```

plus a bonus for a genuinely different mechanism and a penalty for cost.
High-variance arms get more exploration budget. Flat arms get killed.

## Mandatory preflight

Before touching code or launching a test, answer these six questions:

1. **Is this a new arm or tuning an existing flat arm?**
   Tuning a flat arm is forbidden unless the mechanism itself changed.
2. **What representation-level hypothesis could produce a large jump?**
   Context tweaks, learning-rate nudges, and small parameter sweeps are
   low-variance arms. Word-class models, renamed-repeat models,
   context-selected mixers, neural/attention predictors, and new stream
   transforms are high-variance arms.
3. **What is the cheapest discriminating test?**
   Use representative fixed slices before any full enwik9 run. Typical:
   16 MiB metadata/header slice, 16 MiB at page offset 128 MiB, 16 MiB at
   384 MiB, and 16 MiB at 640 MiB. Run independent arms in parallel when
   memory allows.
4. **What are the baseline and acceptance numbers?**
   Record exact baseline bytes per slice and full-archive baseline before
   running. Never compare from memory.
5. **What is the kill threshold?**
   Kill an arm after one smoke batch when all representative strata are
   within ~0.5% and the spread across strata is under ~1% (or when the
   weighted projected full-archive gain is under ~0.5%). Do not run a
   second micro-variant of the same flat arm.
6. **What is the upside case?**
   State the expected tail: a 1-5% or larger move on at least one
   representative stratum, or a structural change with a credible path to
   multiple megabytes on full enwik9.

## Timing definition

**Encode** means full end-to-end wall time from the raw 1,000,000,000-byte
enwik9 input to the final maximum-compression archive, including all
preprocessing, compression, and container assembly. **Decode** means full
end-to-end wall time from that maximum-compression archive back to the exact
1,000,000,000-byte output, including all decompression, inverse preprocessing,
postprocessing, and assembly. Stage-only measurements (for example MCM helper
time or preprocessing time) must be reported explicitly as stage times, never
as Encode or Decode.

## Experiment protocol

1. **Log first.** Write the arm and hypothesis in
   `research/experiment-log.tsv` before running.
2. **Smoke fast.** Use fixed slices and cheap smoke runs. Never launch a
   15-minute full enwik9 encode/decode to learn whether a tweak is flat.
3. **Measure deltas per stratum.** Record bytes and percent change for each
   slice, plus wall time and RSS if relevant.
4. **Classify the arm before deciding:**
   - **Flat/dead:** small deltas everywhere, small spread. Kill immediately.
   - **Volatile/interesting:** large spread or one stratum >=1-2% better.
     Inspect the mechanism and replicate on another slice or second variant
     that tests the same mechanism, not a blind hyperparameter sweep.
   - **Tail/elite:** weighted projection shows a material full-archive win
     or the arm is a new architecture. Promote to full verification.
5. **One full verification per elite arm.** Full gate:
   - archive shrinks materially and is exact SHA-256 round-trip
   - decode wall time < 600 s
   - peak RSS <= 24 GB
   - archive + required software accounting reported
   - `make test` and `git diff --check` clean
6. **Log the decision.** Record `keep`, `repeat`, or `kill` and the reason.

## Anti-patterns that violate the bandit

- Repeatedly adding one more context, flag, learning-rate value, or split
  ratio after the previous attempts all moved the objective by <0.2%.
- Calling a 0.03% archive gain a victory when the goal gap is ~11 MB.
- Testing only the one slice that makes an arm look good.
- Averaging away an outlier instead of asking whether it is a real tail.
- Running expensive full-corpus tests as smoke tests.
- Confusing easy engineering with high expected value.
- Reopening a killed arm without a new mechanism.

## Compressonium reference points

Production baseline at commit `5b63cb85`:

- archive: 131,202,289 B
- packed MCM helper: 187,536 B
- NEIF wrapper: 112,452 B
- archive + scored software: 131,502,277 B
- decode: ~350 s (ceiling 600 s), RSS ~6.30 GB per helper
- target: <= 120,000,000 B archive (gap ~11.2 MB)

Known flat/dead arms (do not repeat without a new mechanism):

- MCM raw extra contexts: Word2, Word12, Sparse23, Sparse34.
- MCM capital/subword splitting and naive previous-class word contexts.
- Naive APM stack and ungated line-column contexts on prose.
- FLZ token cells as a replacement backend on a page slice:
  3.7 MB vs MCM 2.99 MB.
- FLZ word-list dictionary injection for the production NEIF path (its `-e`
  dictionary derivation overwrites the copied dictionary; no ready-stream
  effect measured).

High-variance arms worth probing (in priority order):

1. FLZ-inspired **word-class conditional model** using distributional
   classes, replacing exact-word sparsity rather than adding another noisy
   context.
2. FLZ-inspired **context-selected mixer weight sets** / small integer
   network/attention over word state and match context.
3. **Renamed-repeat / parameterized match** model for wiki templates.
4. Any representation-level transform or alternate stream decomposition
   with a credible multi-megabyte tail.

## The one-line reminder

**Variance is the signal: probe cheaply, kill flat arms, spend full runs
only on the tails.**

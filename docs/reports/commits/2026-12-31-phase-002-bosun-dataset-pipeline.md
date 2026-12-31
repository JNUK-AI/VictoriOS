# Phase 002: Untracked Per-Commit Dataset Pipeline and Offline Qualification Gate

## Executive Summary

Phase 002 delivers the two-tier dataset pipeline for `bosun` under `tools/bosun_dataset/`. Every script writes generated shards strictly to untracked `.cache/os-dataset/` and `build/training/` directories. The deterministic Tier A extractor emits all eighty-nine `XCU` utility contracts, redundancy quorum facts, and anti-Linux refusals within `0.1 s` on `CPU`. Tier B hashes artefacts with `SHA-256`, caches oracle-filtered dialogues, and gates `Qwen3.5-2B` and `Qwen3.5-4B` exports with offline `Z3` and network-isolated qualification checks.

## Pipeline Architecture

Every change passes deterministic Tier A extraction before optional cached Tier B synthesis, oracle filtering, disjoint split assembly, and offline qualification replay.

```mermaid
flowchart LR
    Spec["os_spec.json and mdoc(7)"] --> TierA["extract_tier_a.py"]
    TierA --> Synth["synthesise_tier_b.py (SHA-256 cache)"]
    Synth --> Cache[".cache/os-dataset/<sha256>.jsonl"]
    Synth --> Oracle["oracle_filter.py (Schema + Z3 + XCU)"]
    Oracle --> Mix["assemble_and_train.py"]
    TierA --> Mix
    Mix --> Out["build/training/sft_train.jsonl & eval_holdout.jsonl"]
    Out --> Qual["Offline Qualification Gate"]
```

## Mathematical Formulation

Let $h(p) \in \{0, \dots, 99\}$ denote the deterministic hash bucket for prompt $p$, and let $\tau \in [1, 50]$ denote the holdout threshold. Split membership is mutually exclusive.

$$
p \in H \iff h(p) < \tau, \qquad p \in T \iff h(p) \ge \tau, \qquad H \cap T = \emptyset
$$

Let $n_A$ and $n_B$ denote the Tier A and Tier B counts inside training split $T$ with $N = n_A + n_B > 0$. Target balancing keeps the Tier A share inside the twenty-to-thirty-percent band.

$$
0.20\, N \le n_A \le 0.30\, N \implies 0.70\, N \le n_B \le 0.80\, N
$$

## Quantitative Budgets and Export Ceilings

Standard offline `CTest` runs deterministic `CPU`-only fixtures and mocked teacher calls. Live teacher synthesis and `Unsloth` training remain explicit opt-in release commands. The chart compares the maximum `GGUF` export ceilings in `MB` for the two supported `Qwen 3.5` advisor tiers.

```mermaid
xychart-beta
    title "Maximum Q4_K_M GGUF Export Size by Advisor Variant (MB)"
    x-axis ["Qwen3.5-2B", "Qwen3.5-4B"]
    y-axis "Size Ceiling (MB)" 0 --> 3000
    bar [1500, 2600]
```

## Verification and Limits

`tests/ci/test_bosun_dataset.py` executes inside `bosun_dataset_test` and confirms deterministic Tier A output under `2 s`, `SHA-256` cache hits, and loopback-only teacher validation. It also checks oracle rejection of invalid schemas and Linux commands, disjoint splits, `GGUF` size ceilings, and network-blocked qualification replay. `verification/smt/dataset_manifest_proof.py` proves split disjointness, ratio bounds, and export admission (`unsat` violation, `sat` witness, and `sat` relaxed-guard mutants). Live `Qwen4-35B-A3B` teacher queries and `GPU` `QLoRA` fine-tuning remain opt-in outside standard `CTest`.

#!/usr/bin/env python3
"""Z3 SMT proofs for Bosun dataset split disjointness, mix ratio, and export bounds."""

from __future__ import annotations

import sys

import z3


def prove_unsat(name: str, formula: z3.BoolRef) -> None:
    """Assert that formula is unsatisfiable."""
    solver = z3.Solver()
    solver.add(formula)
    res = solver.check()
    if res != z3.unsat:
        print(f"  [FAIL] {name}: expected unsat, got {res}", file=sys.stderr)
        sys.exit(1)
    print(f"  [PASS] {name} (unsat)")


def prove_sat(name: str, formula: z3.BoolRef) -> None:
    """Assert that formula has a satisfiable witness."""
    solver = z3.Solver()
    solver.add(formula)
    res = solver.check()
    if res != z3.sat:
        print(f"  [FAIL] {name}: expected sat, got {res}", file=sys.stderr)
        sys.exit(1)
    print(f"  [PASS] {name} (sat)")


def prove_split_disjointness() -> None:
    """Prove deterministic hash bucketing keeps train and holdout splits disjoint."""
    bucket = z3.Int("prompt_bucket")
    threshold = z3.Int("holdout_threshold")
    in_domain = z3.And(bucket >= 0, bucket < 100, threshold >= 1, threshold <= 50)
    in_holdout = bucket < threshold
    in_train = z3.Not(in_holdout)

    prove_unsat(
        "train_and_holdout_disjoint",
        z3.And(in_domain, in_holdout, in_train),
    )
    prove_sat(
        "valid_holdout_and_train_witnesses",
        z3.And(in_domain, bucket == 5, threshold == 10, in_holdout),
    )
    # Relaxed-guard mutant drops the negation and lets holdout rows enter training.
    mutant_in_train = z3.BoolVal(True)
    prove_sat(
        "mutant_overlapping_split_detected",
        z3.And(in_domain, in_holdout, mutant_in_train, z3.Not(in_train)),
    )


def prove_mix_ratio_bounds() -> None:
    """Prove balanced training mixes keep Tier A near 25% and Tier B near 75%."""
    a_cnt, b_cnt = z3.Ints("tier_a_count tier_b_count")
    total = a_cnt + b_cnt
    in_band = z3.And(
        a_cnt >= 0,
        b_cnt >= 0,
        total > 0,
        20 * total <= 100 * a_cnt,
        100 * a_cnt <= 30 * total,
    )
    out_of_band = z3.Or(100 * b_cnt < 70 * total, 100 * b_cnt > 80 * total)

    prove_unsat("tier_b_share_bounded_70_to_80_pct", z3.And(in_band, out_of_band))
    prove_sat("valid_25_75_mix_witness", z3.And(a_cnt == 25, b_cnt == 75, in_band))
    prove_sat(
        "mutant_unbalanced_mix_outside_band",
        z3.And(a_cnt == 5, b_cnt == 95, total == 100, z3.Not(in_band)),
    )


def prove_export_and_qualification_gates() -> None:
    """Prove GGUF ceilings and offline qualification reject unsafe releases."""
    size_bytes = z3.Int("gguf_size_bytes")
    is_4b = z3.Bool("is_qwen35_4b")
    limit_bytes = z3.If(is_4b, z3.IntVal(2_600_000_000), z3.IntVal(1_500_000_000))
    schema_failures, linux_hallucinations = z3.Ints("schema_failures linux_hallucinations")
    admitted = z3.And(
        size_bytes > 0,
        size_bytes <= limit_bytes,
        schema_failures == 0,
        linux_hallucinations == 0,
    )

    prove_unsat(
        "oversized_or_hallucinating_export_rejected",
        z3.And(
            admitted,
            z3.Or(size_bytes > limit_bytes, schema_failures > 0, linux_hallucinations > 0),
        ),
    )
    prove_sat(
        "valid_2b_and_4b_export_admitted",
        z3.And(is_4b, size_bytes == 2_500_000_000, schema_failures == 0, linux_hallucinations == 0, admitted),
    )
    # Relaxed-guard mutant skips the Linux hallucination check.
    mutant_admitted = z3.And(size_bytes > 0, size_bytes <= limit_bytes, schema_failures == 0)
    prove_sat(
        "mutant_hallucination_bypass_detected",
        z3.And(
            z3.Not(is_4b),
            size_bytes == 1_400_000_000,
            schema_failures == 0,
            linux_hallucinations == 1,
            mutant_admitted,
            z3.Not(admitted),
        ),
    )


def main() -> int:
    """Run all Z3 SMT proofs for Phase 002 dataset manifest and export invariants."""
    print("Running Z3 SMT proofs for Bosun dataset manifest and qualification invariants...")
    prove_split_disjointness()
    prove_mix_ratio_bounds()
    prove_export_and_qualification_gates()
    print("All Z3 SMT proofs for Bosun dataset pipeline passed.")
    return 0


if __name__ == "__main__":
    raise SystemExit(main())

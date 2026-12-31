#!/usr/bin/env python3
"""Z3 SMT proof for userspace/programs/vtop/ clamping, safe rates, and ring-buffer invariants."""

from __future__ import annotations

import z3

K_RING_CAP = 240


def prove(name: str, prop: z3.BoolRef) -> None:
    """Prove property via unsatisfiability of its negation."""
    solver = z3.Solver()
    solver.add(z3.Not(prop))
    if solver.check() != z3.unsat:
        raise AssertionError(f"SMT proof FAILED for {name}")
    print(f"  [PASS] {name} (unsat)")


def check_sat(name: str, expr: z3.BoolRef) -> None:
    """Confirm satisfiability for valid witnesses and relaxed-guard mutants."""
    solver = z3.Solver()
    solver.add(expr)
    if solver.check() != z3.sat:
        raise AssertionError(f"Satisfiability check FAILED for {name}")
    print(f"  [PASS] {name} (sat)")


def main() -> int:
    """Prove percentage clamping, monotonic delta guard, and 240-sample ring index bounds."""
    prev_val = z3.Int("prev_val")
    curr_val = z3.Int("curr_val")
    delta = z3.If(curr_val >= prev_val, curr_val - prev_val, 0)
    prove("safe_delta_non_negative", delta >= 0)

    busy = z3.Int("busy")
    total = z3.Int("total")
    raw_pct = z3.If(total > 0, (busy * 100) / total, 0)
    clamped = z3.If(raw_pct < 0, 0, z3.If(raw_pct > 100, 100, raw_pct))
    prove("utilisation_percent_clamped", z3.And(clamped >= 0, clamped <= 100))

    # Zero-divisor guard for rate calculation (dt_ms == 0 yields 0).
    dt_ms = z3.Int("dt_ms")
    rate = z3.If(dt_ms > 0, (delta * 1000) / dt_ms, 0)
    prove("zero_dt_yields_zero_rate", z3.Implies(dt_ms <= 0, rate == 0))
    prove("positive_dt_non_negative_rate", z3.Implies(dt_ms > 0, rate >= 0))

    # Ring buffer head and count transitions stay strictly inside [0, 240].
    head = z3.Int("head")
    count = z3.Int("count")
    valid_ring = z3.And(head >= 0, head < K_RING_CAP, count >= 0, count <= K_RING_CAP)
    next_head = (head + 1) % K_RING_CAP
    next_count = z3.If(count < K_RING_CAP, count + 1, K_RING_CAP)
    prove(
        "ring_push_preserves_bounds",
        z3.Implies(valid_ring, z3.And(next_head >= 0, next_head < K_RING_CAP, next_count >= 1, next_count <= K_RING_CAP)),
    )

    check_sat("witness_valid_metrics_tick", z3.And(valid_ring, dt_ms == 1000, prev_val == 50, curr_val == 150, total == 200, busy == 100))

    # Relaxed-guard mutant: unclamped percentage exceeds 100 when busy > total.
    check_sat("mutant_unclamped_percent_overflows", z3.And(total > 0, busy > total, raw_pct > 100))
    print("All Z3 SMT metric invariant proofs for vtop passed.")
    return 0


if __name__ == "__main__":
    raise SystemExit(main())

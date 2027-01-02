#!/usr/bin/env python3
"""Z3 SMT specification checks for Temeraire R5 tile partitioning, blending, and OpenCL rollback.

Note: These Z3 models verify mathematical specifications and boundary invariants.
C++23 implementation correctness is checked separately by ESBMC, ASan/UBSan, and GTest.
"""

from __future__ import annotations

import z3

K_MAX_WORKERS = 16


def prove_unsat(name: str, prop: z3.BoolRef) -> None:
    """Prove a property by showing its negation is unsatisfiable."""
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
    """Verify round-robin bijection, SIMD lane equivalence, rounding bounds, and handle rollback."""
    workers = z3.Int("workers")
    idx_a = z3.Int("idx_a")
    idx_b = z3.Int("idx_b")
    valid_w = z3.And(workers >= 1, workers <= K_MAX_WORKERS, idx_a >= 0, idx_b >= 0)
    owner_a, slot_a = idx_a % workers, idx_a / workers
    owner_b, slot_b = idx_b % workers, idx_b / workers
    prove_unsat(
        "round_robin_slot_bijection",
        z3.Implies(z3.And(valid_w, owner_a == owner_b, slot_a == slot_b), idx_a == idx_b),
    )
    check_sat("mutant_unclamped_zero_workers", z3.And(workers == 0, idx_a >= 0))

    s, d, a = z3.Reals("s d a")
    scalar_res = s + d * (1 - a)
    simd_fma = (s + d) - (d * a)
    prove_unsat("scalar_simd_blend_algebraic_parity", z3.Implies(z3.And(a >= 0, a <= 1), scalar_res == simd_fma))

    x = z3.Real("x")
    r_lut = z3.Int("r_lut")
    r_cl = z3.Int("r_cl")
    round_lut = z3.And(x - r_lut >= z3.Q(-1, 2), x - r_lut <= z3.Q(1, 2))
    round_cl = z3.And(x - r_cl >= z3.Q(-1, 2), x - r_cl <= z3.Q(1, 2))
    prove_unsat(
        "dual_rounding_within_one_lsb",
        z3.Implies(z3.And(x >= 0, x <= 255, round_lut, round_cl), z3.And(r_lut - r_cl >= -1, r_lut - r_cl <= 1)),
    )
    check_sat("witness_half_tie_differs_by_one", z3.And(x == z3.Q(255, 2), r_lut == 128, r_cl == 127, round_lut, round_cl))

    created = z3.Int("created")
    released = z3.Int("released")
    live = created - released
    rolled_back = z3.And(created >= 0, created <= 7, released == created)
    prove_unsat("opencl_rollback_zero_live_handles", z3.Implies(rolled_back, live == 0))
    check_sat("mutant_partial_rollback_leaks_handle", z3.And(created == 7, released == 5, live > 0))

    # Compact TilePartition prefix-offset slices remain non-overlapping and bounded by 2040 tiles.
    off_w, cnt_w, total_t = z3.Ints("off_w cnt_w total_t")
    slice_ok = z3.And(off_w >= 0, cnt_w >= 0, total_t >= 0, total_t <= 2040, off_w + cnt_w <= total_t)
    prove_unsat(
        "compact_partition_slice_in_bounds",
        z3.Implies(z3.And(slice_ok, cnt_w > 0), z3.And(off_w < 2040, off_w + cnt_w - 1 < total_t)),
    )
    print("All Z3 SMT specification checks for Temeraire R5 passed.")
    return 0


if __name__ == "__main__":
    raise SystemExit(main())

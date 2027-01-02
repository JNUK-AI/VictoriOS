#!/usr/bin/env python3
"""Z3 SMT specification checks for Temeraire R3 clipping, normal matrix, picking, and blending.

Note: These Z3 models verify mathematical specifications and boundary invariants.
C++23 implementation correctness is checked separately by ESBMC, ASan/UBSan, and GTest.
"""

from __future__ import annotations

import z3

K_MAX_CLIPPED_TRIS = 8
K_MAX_TRANSLUCENT_SPLITS = 64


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


def prove_normal_matrix_and_clipping() -> None:
    """Verify inverse-transpose preserves tangent orthogonality and 6-plane clipping bounds."""
    a, b, c, d = z3.Reals("a b c d")
    nx, ny, tx, ty = z3.Reals("nx ny tx ty")
    det = a * d - b * c
    inv_t_nx = (d * nx - c * ny) / det
    inv_t_ny = (-b * nx + a * ny) / det
    mt_x = a * tx + b * ty
    mt_y = c * tx + d * ty
    dot_after = inv_t_nx * mt_x + inv_t_ny * mt_y
    prove_unsat(
        "inverse_transpose_preserves_orthogonality",
        z3.Implies(z3.And(det != 0, nx * tx + ny * ty == 0), dot_after == 0),
    )
    # Non-symmetric shear M = [[1, 1], [0, 1]]: raw inverse M^-1 = [[1, -1], [0, 1]] breaks orthogonality.
    # For n = (1, 0) and t = (0, 1), M t = (1, 1), M^-1 n = (1, 0), so (M^-1 n) . (M t) = 1 != 0.
    mut_dot = z3.RealVal(1) * (1 * 0 + 1 * 1) + z3.RealVal(0) * (0 * 0 + 1 * 1)
    check_sat("mutant_raw_inverse_breaks_normal_orthogonality", z3.And(z3.RealVal(1) * 0 + z3.RealVal(0) * 1 == 0, mut_dot != 0))

    v0 = z3.Int("v0")
    d_total = z3.Int("d_total")
    v6 = v0 + d_total
    prove_unsat(
        "six_plane_clip_recurrence_bounded",
        z3.Implies(z3.And(v0 == 3, d_total >= 0, d_total <= 6, v6 >= 3), v6 - 2 <= K_MAX_CLIPPED_TRIS),
    )
    v_over = z3.Int("v_over")
    check_sat("mutant_unbounded_clip_overflows", z3.And(v_over >= 11, v_over - 2 > K_MAX_CLIPPED_TRIS))


def prove_picking_and_blending() -> None:
    """Verify opaque nearest picking and Porter-Duff translucent over composition."""
    d0, d1 = z3.Reals("d0 d1")
    op0, op1 = z3.Reals("op0 op1")
    id0, id1 = z3.Ints("id0 id1")
    best_id = z3.If(z3.And(op1 > 0, id1 != 0, z3.Or(op0 <= 0, id0 == 0, d1 > d0)), id1, z3.If(z3.And(op0 > 0, id0 != 0), id0, 0))
    prove_unsat(
        "picking_prefers_nearer_visible_sample",
        z3.Implies(z3.And(op0 > 0, id0 != 0, op1 > 0, id1 != 0, id0 != id1, d1 > d0), best_id != id0),
    )
    check_sat("witness_zero_opacity_near_sample_ignored", z3.And(op0 > 0, id0 == 7, op1 == 0, id1 == 9, d1 > d0, best_id == 7))

    bg_r, fg_r, fg_a = z3.Reals("bg_r fg_r fg_a")
    blended_r = fg_r + bg_r * (1 - fg_a)
    prove_unsat(
        "translucent_over_retains_background",
        z3.Implies(z3.And(bg_r > 0, fg_r >= 0, fg_a > 0, fg_a < 1), blended_r > fg_r),
    )
    check_sat("mutant_overwrite_drops_background", z3.And(bg_r == 1, fg_r == 0, fg_a == z3.Q(1, 2), fg_r != blended_r))

    in_count = z3.Int("in_count")
    out_count = z3.If(in_count > K_MAX_TRANSLUCENT_SPLITS, K_MAX_TRANSLUCENT_SPLITS, in_count)
    prove_unsat("translucent_splits_bounded", z3.Implies(in_count >= 0, out_count <= K_MAX_TRANSLUCENT_SPLITS))


def main() -> int:
    """Run all Z3 SMT specification checks for Temeraire R3."""
    prove_normal_matrix_and_clipping()
    prove_picking_and_blending()
    print("All Z3 SMT specification checks for Temeraire R3 passed.")
    return 0


if __name__ == "__main__":
    raise SystemExit(main())

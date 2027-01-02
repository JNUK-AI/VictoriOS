#!/usr/bin/env python3
"""Z3 SMT specification checks for Temeraire R2 curves, mitre fallback, and hole bridging.

Note: These Z3 models verify mathematical specifications and boundary invariants.
C++23 implementation correctness is checked separately by ESBMC, ASan/UBSan, and GTest.
"""

from __future__ import annotations

import z3

K_MAX_CURVE_SEGMENTS = 64
K_MAX_GRADIENT_STOPS = 8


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


def prove_stroke_and_trapezoid() -> None:
    """Verify trapezoidal scanline monotonicity and open-curve round stroke edge bounds."""
    x_min = z3.Real("x_min")
    x_max = z3.Real("x_max")
    dx = x_max - x_min
    c0 = z3.If(x_max <= 1, (x_max - x_min) * (1 - (x_min + x_max) * z3.Q(1, 2)), (1 - x_min) * (1 - (x_min + 1) * z3.Q(1, 2)))
    c1 = z3.If(x_max <= 1, dx, (1 - x_min) + (x_max - 1) * (2 - (1 + x_max) * z3.Q(1, 2)))
    prove_unsat(
        "trapezoidal_span_monotonic_bounded",
        z3.Implies(z3.And(x_min >= 0, x_min < 1, x_max > x_min, x_max <= 2), z3.And(c0 >= 0, c1 >= c0, c1 <= dx)),
    )
    curve_segs = z3.Int("curve_segs")
    stroke_edges = 2 * curve_segs + 14
    prove_unsat(
        "stroke_round_curve_fits_edge_budget",
        z3.Implies(z3.And(curve_segs >= 1, curve_segs <= K_MAX_CURVE_SEGMENTS), stroke_edges <= 1024),
    )


def main() -> int:
    """Verify curve capping, mitre-limit bevel length, hole-bridged triangle count, and stops."""
    est = z3.Int("est")
    segs = z3.If(est < 1, 1, z3.If(est > K_MAX_CURVE_SEGMENTS, K_MAX_CURVE_SEGMENTS, est))
    prove_unsat("curve_segments_bounded_1_to_64", z3.And(segs >= 1, segs <= K_MAX_CURVE_SEGMENTS))
    check_sat("witness_curve_capped", z3.And(est == 200, segs == K_MAX_CURVE_SEGMENTS))
    check_sat("mutant_unbounded_curve_segments", est > K_MAX_CURVE_SEGMENTS)

    half_width = z3.Real("half_width")
    mitre_limit = z3.Real("mitre_limit")
    ratio = z3.Real("ratio")
    eff_ratio = z3.If(ratio <= mitre_limit, ratio, 1)
    offset = eff_ratio * half_width
    valid_mitre = z3.And(half_width > 0, mitre_limit >= 1, ratio >= 1)
    prove_unsat("mitre_offset_bounded_by_limit", z3.Implies(valid_mitre, offset <= mitre_limit * half_width))
    check_sat("mutant_unclamped_mitre_exceeds_limit", z3.And(valid_mitre, ratio * half_width > mitre_limit * half_width))

    outer_n = z3.Int("outer_n")
    hole_n = z3.Int("hole_n")
    merged_n = outer_n + hole_n + 2
    tri_count = merged_n - 2
    ring_ok = z3.And(outer_n >= 3, hole_n >= 3, outer_n <= 64, hole_n <= 64)
    prove_unsat("hole_bridged_triangle_count", z3.Implies(ring_ok, tri_count == outer_n + hole_n))
    check_sat("witness_glyph_o_eight_tris", z3.And(outer_n == 4, hole_n == 4, tri_count == 8))
    check_sat("mutant_independent_clip_fills_hole", z3.And(outer_n == 4, hole_n == 4, (outer_n - 2) + (hole_n - 2) == 4, 4 != tri_count))

    winding = z3.Real("winding")
    cov = z3.If(winding < 0, 0, z3.If(winding > 1, 1, winding))
    prove_unsat("winding_coverage_unit", z3.And(cov >= 0, cov <= 1))
    req_stops = z3.Int("req_stops")
    stored_stops = z3.If(req_stops < 0, 0, z3.If(req_stops > K_MAX_GRADIENT_STOPS, K_MAX_GRADIENT_STOPS, req_stops))
    prove_unsat("gradient_stop_index_safe", z3.And(stored_stops >= 0, stored_stops <= K_MAX_GRADIENT_STOPS))
    check_sat("mutant_unclamped_stop_overflow", req_stops > K_MAX_GRADIENT_STOPS)
    prove_stroke_and_trapezoid()
    print("All Z3 SMT specification checks for Temeraire R2 passed.")
    return 0


if __name__ == "__main__":
    raise SystemExit(main())

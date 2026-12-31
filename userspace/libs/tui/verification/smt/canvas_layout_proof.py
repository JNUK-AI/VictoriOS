#!/usr/bin/env python3
"""Z3 SMT proof for userspace/libs/tui/ canvas bounds and layout area conservation."""

from __future__ import annotations

import z3

K_MAX_COLS = 320
K_MAX_ROWS = 120


def prove(name: str, prop: z3.BoolRef) -> None:
    """Prove property via unsatisfiability of its negation."""
    solver = z3.Solver()
    solver.add(z3.Not(prop))
    if solver.check() != z3.unsat:
        raise AssertionError(f"SMT proof FAILED for {name}")
    print(f"  [PASS] {name} (unsat)")


def check_sat(name: str, expr: z3.BoolRef) -> None:
    """Confirm satisfiability for valid models and relaxed-guard mutants."""
    solver = z3.Solver()
    solver.add(expr)
    if solver.check() != z3.sat:
        raise AssertionError(f"Satisfiability check FAILED for {name}")
    print(f"  [PASS] {name} (sat)")


def main() -> int:
    """Prove canvas clamping, cell index safety, and layout conservation."""
    raw_cols = z3.Int("raw_cols")
    raw_rows = z3.Int("raw_rows")
    cols = z3.If(raw_cols <= 0, 1, z3.If(raw_cols > K_MAX_COLS, K_MAX_COLS, raw_cols))
    rows = z3.If(raw_rows <= 0, 1, z3.If(raw_rows > K_MAX_ROWS, K_MAX_ROWS, raw_rows))

    x = z3.Int("x")
    y = z3.Int("y")
    in_bounds = z3.And(x >= 0, x < cols, y >= 0, y < rows)
    flat_idx = y * cols + x

    prove(
        "canvas_clamped_capacity_bounded",
        z3.And(cols >= 1, cols <= K_MAX_COLS, rows >= 1, rows <= K_MAX_ROWS, cols * rows <= K_MAX_COLS * K_MAX_ROWS),
    )
    prove(
        "canvas_in_bounds_index_safe",
        z3.Implies(in_bounds, z3.And(flat_idx >= 0, flat_idx < cols * rows)),
    )

    # Relaxed-guard mutant: omitting x < cols allows out-of-bounds write.
    relaxed_guard = z3.And(x >= 0, y >= 0, y < rows)
    check_sat(
        "mutant_canvas_relaxed_x_escapes_row",
        z3.And(relaxed_guard, flat_idx >= cols * rows),
    )

    # Layout partition conservation for two weighted slices summing to parent span.
    span = z3.Int("span")
    w1 = z3.Int("w1")
    w2 = z3.Int("w2")
    valid_split = z3.And(span >= 0, span <= K_MAX_COLS, w1 >= 1, w2 >= 1)
    first = (span * w1) / (w1 + w2)
    second = span - first
    prove(
        "layout_two_way_conservation",
        z3.Implies(valid_split, z3.And(first >= 0, second >= 0, first + second == span)),
    )
    check_sat("witness_valid_canvas_and_split", z3.And(in_bounds, valid_split, span == 128, w1 == 3, w2 == 2))

    # Relaxed-guard mutant: independent floor division loses remainder cells.
    bad_second = (span * w2) / (w1 + w2)
    check_sat(
        "mutant_layout_floor_loses_remainder",
        z3.And(valid_split, first + bad_second != span),
    )
    print("All Z3 SMT proofs for userspace/libs/tui passed.")
    return 0


if __name__ == "__main__":
    raise SystemExit(main())

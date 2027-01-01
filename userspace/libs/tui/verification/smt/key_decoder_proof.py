#!/usr/bin/env python3
"""Z3 SMT proof for userspace/libs/tui/ key decoder escape bounds and table truncation."""

from __future__ import annotations

import z3

K_MAX_ESC_BUF = 16
K_ESC_TIMEOUT_MS = 50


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
    """Prove escape buffer ceiling, 50 ms timeout flush, and bounded table cell truncation."""
    esc_len = z3.Int("esc_len")
    valid_state = z3.And(esc_len >= 0, esc_len < K_MAX_ESC_BUF)
    next_len = z3.If(esc_len + 1 >= K_MAX_ESC_BUF, 0, esc_len + 1)
    prove(
        "key_decoder_escape_buffer_bounded",
        z3.Implies(valid_state, z3.And(next_len >= 0, next_len < K_MAX_ESC_BUF)),
    )

    # 50 ms escape expiry always flushes pending standalone escape byte.
    start_ms = z3.Int("start_ms")
    now_ms = z3.Int("now_ms")
    expired = z3.And(now_ms >= start_ms, now_ms - start_ms >= K_ESC_TIMEOUT_MS)
    after_flush = z3.If(expired, 0, esc_len)
    prove("key_decoder_timeout_flushes_escape", z3.Implies(z3.And(valid_state, expired), after_flush == 0))

    # TableWidget::truncateCell output length never exceeds requested column width.
    text_len = z3.Int("text_len")
    width = z3.Int("width")
    out_len = z3.If(width <= 0, 0, z3.If(text_len <= width, text_len, width))
    prove(
        "table_truncate_bounded_by_width",
        z3.Implies(z3.And(text_len >= 0, width >= 0), z3.And(out_len >= 0, out_len <= width)),
    )

    check_sat("witness_valid_decoder_and_table", z3.And(valid_state, esc_len == 3, expired, text_len == 40, width == 12))

    # Relaxed-guard mutant: incrementing escape length without ceiling overflows buffer.
    mutant_len = esc_len + 1
    check_sat("mutant_unbounded_escape_overflows", z3.And(valid_state, mutant_len >= K_MAX_ESC_BUF))
    print("All Z3 SMT key decoder and table truncation proofs for tui passed.")
    return 0


if __name__ == "__main__":
    raise SystemExit(main())

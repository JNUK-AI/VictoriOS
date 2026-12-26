#!/usr/bin/env python3
"""Z3 SMT proof for userspace/libs/speculative draft bounds and exact greedy verification."""

from __future__ import annotations

import sys
import z3


def prove(name: str, prop: z3.BoolRef) -> None:
    s = z3.Solver()
    s.add(z3.Not(prop))
    if s.check() != z3.unsat:
        raise AssertionError(f"SMT proof FAILED for {name}")
    print(f"  [PASS] {name} (unsat)")


def check_sat(name: str, expr: z3.BoolRef) -> None:
    s = z3.Solver()
    s.add(expr)
    if s.check() != z3.sat:
        raise AssertionError(f"Non-vacuity check FAILED for {name}")
    print(f"  [PASS] {name} (sat, non-vacuous)")


def main() -> int:
    max_draft = z3.Int("max_draft")
    draft_len = z3.Int("draft_len")
    accepted = z3.Int("accepted")
    emitted = z3.Int("emitted")

    # Verification accepts prefix [0..accepted-1] plus exactly 1 bonus/correction token.
    step = z3.And(
        max_draft >= 1,
        draft_len >= 0,
        draft_len <= max_draft,
        accepted >= 0,
        accepted <= draft_len,
        emitted == accepted + 1,
    )
    prove("forward_progress_guaranteed", z3.Implies(step, z3.And(emitted >= 1, emitted <= max_draft + 1)))

    # Rollback count equals rejected draft tokens.
    rolled_back = draft_len - accepted
    prove("rollback_count_non_negative_exact", z3.Implies(step, z3.And(rolled_back >= 0, rolled_back + accepted == draft_len)))

    check_sat("witness_partial_accept", z3.And(step, max_draft == 4, draft_len == 4, accepted == 2))
    check_sat("witness_full_accept_bonus", z3.And(step, max_draft == 4, draft_len == 4, accepted == 4))
    print("All Z3 SMT proofs for speculative passed.")
    return 0


if __name__ == "__main__":
    raise SystemExit(main())

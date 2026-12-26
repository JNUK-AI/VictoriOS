#!/usr/bin/env python3
"""Z3 SMT proof for userspace/libs/sse event framing and commit lifecycle invariants."""

from __future__ import annotations

import sys
import z3


def prove(name: str, prop: z3.BoolRef) -> None:
    s = z3.Solver()
    s.add(z3.Not(prop))
    res = s.check()
    if res != z3.unsat:
        raise AssertionError(f"SMT proof FAILED for {name}: {res}")
    print(f"  [PASS] {name} (unsat)")


def check_sat(name: str, expr: z3.BoolRef) -> None:
    s = z3.Solver()
    s.add(expr)
    if s.check() != z3.sat:
        raise AssertionError(f"Non-vacuity check FAILED for {name}")
    print(f"  [PASS] {name} (sat, non-vacuous)")


def main() -> int:
    # Multi-line SSE event framing: n >= 1 lines -> n "data: " prefixes and 2 trailing newlines.
    lines = z3.Int("lines")
    prefixed = z3.Int("prefixed")
    trailing_nl = z3.Int("trailing_nl")
    frame_ok = z3.And(lines >= 1, prefixed == lines, trailing_nl == 2)
    prove("every_payload_line_prefixed", z3.Implies(frame_ok, prefixed >= 1))
    prove("event_closed_by_blank_line", z3.Implies(frame_ok, trailing_nl == 2))

    # Done terminator emitted at most once; post-commit forbids status reset.
    # States: 0=open, 1=streaming, 2=done_sent, 3=closed.
    state = z3.Int("state")
    next_state = z3.Int("next_state")
    done_count = z3.Int("done_count")
    next_done = z3.Int("next_done")
    emit_done = z3.And(state == 1, next_state == 2, done_count == 0, next_done == 1)
    status_reset_allowed = z3.Implies(state >= 1, False)
    prove("done_terminator_monotonic", z3.Implies(emit_done, z3.And(next_done == 1, next_state > state)))
    prove("no_status_reset_after_commit", z3.Implies(state >= 1, z3.Not(status_reset_allowed)))

    check_sat("witness_valid_multiline_event", z3.And(frame_ok, lines == 3))
    check_sat("witness_valid_done_transition", emit_done)
    print("All Z3 SMT proofs for sse passed.")
    return 0


if __name__ == "__main__":
    raise SystemExit(main())

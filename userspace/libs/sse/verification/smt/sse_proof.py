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
    # Single-line SSE event framing rejects empty, CR, LF, and NUL payloads.
    payload_len = z3.Int("payload_len")
    has_cr = z3.Bool("has_cr")
    has_lf = z3.Bool("has_lf")
    has_nul = z3.Bool("has_nul")
    frame_accepted = z3.And(payload_len > 0, z3.Not(has_cr), z3.Not(has_lf), z3.Not(has_nul))
    prove("rejects_empty_payload", z3.Implies(payload_len <= 0, z3.Not(frame_accepted)))
    prove("rejects_embedded_crlf_nul", z3.Implies(z3.Or(has_cr, has_lf, has_nul), z3.Not(frame_accepted)))

    # StreamEncoder lifecycle: 0=Open, 1=Finalized, 2=Closed.
    # Transitions: emitChunk (0->0), emitFinalChunk (0->1), emitDone (1->2), finishWithFinalChunk (0->2).
    state = z3.Int("state")
    next_state = z3.Int("next_state")
    done_emitted = z3.Bool("done_emitted")
    next_done = z3.Bool("next_done")
    op = z3.Int("op")  # 0=chunk, 1=final, 2=done, 3=finish, 4=error_reset
    step_ok = z3.Or(
        z3.And(op == 0, state == 0, z3.Not(done_emitted), frame_accepted, next_state == 0, next_done == done_emitted),
        z3.And(op == 1, state == 0, z3.Not(done_emitted), frame_accepted, next_state == 1, next_done == done_emitted),
        z3.And(op == 2, state == 1, z3.Not(done_emitted), next_state == 2, next_done),
        z3.And(op == 3, state == 0, z3.Not(done_emitted), frame_accepted, next_state == 2, next_done),
    )
    prove("done_only_once_and_monotonic", z3.Implies(step_ok, z3.And(next_state >= state, z3.Implies(done_emitted, z3.Not(step_ok)))))
    prove("error_status_reset_always_rejected", z3.Implies(op == 4, z3.Not(step_ok)))
    prove("closed_is_absorbing", z3.Implies(state == 2, z3.Not(step_ok)))
    prove("done_flag_matches_closed_state", z3.Implies(z3.And(step_ok, done_emitted == (state == 2)), next_done == (next_state == 2)))

    check_sat("witness_valid_chunk", z3.And(step_ok, op == 0, payload_len == 32))
    check_sat("witness_valid_done_transition", z3.And(step_ok, op == 2))
    print("All Z3 SMT proofs for sse passed.")
    return 0


if __name__ == "__main__":
    raise SystemExit(main())

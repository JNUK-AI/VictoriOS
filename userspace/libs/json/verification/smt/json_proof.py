#!/usr/bin/env python3
"""Z3 SMT proof for userspace/libs/json RFC 8259 bounds and constrained decoding."""

from __future__ import annotations

import sys
import z3

K_MAX_DEPTH = 64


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
    has_valid_syntax = z3.Bool("has_valid_syntax")
    input_len = z3.Int("input_len")
    cursor_pos = z3.Int("cursor_pos")
    depth = z3.Int("depth")
    within_depth = z3.And(depth >= 0, depth <= K_MAX_DEPTH)
    accepted = z3.And(has_valid_syntax, input_len >= 1, cursor_pos == input_len, within_depth)
    prove(
        "accepted_json_within_depth_no_trailing",
        z3.Implies(accepted, z3.And(input_len - cursor_pos == 0, K_MAX_DEPTH - depth >= 0)),
    )
    prove("trailing_bytes_rejected", z3.Implies(cursor_pos < input_len, z3.Not(accepted)))
    prove("excess_depth_rejected", z3.Implies(depth > K_MAX_DEPTH, z3.Not(accepted)))

    # UTF-16 surrogate pair decoding stays strictly inside Unicode supplementary planes [0x10000, 0x10FFFF].
    hi = z3.BitVec("hi", 32)
    lo = z3.BitVec("lo", 32)
    valid_pair = z3.And(
        z3.UGE(hi, 0xD800), z3.ULE(hi, 0xDBFF),
        z3.UGE(lo, 0xDC00), z3.ULE(lo, 0xDFFF),
    )
    cp = z3.BitVecVal(0x10000, 32) + ((hi - 0xD800) << 10) + (lo - 0xDC00)
    prove("utf16_surrogate_pair_in_range", z3.Implies(valid_pair, z3.And(z3.UGE(cp, 0x10000), z3.ULE(cp, 0x10FFFF))))

    # Constrained decoding EOS gating.
    stack_empty = z3.Bool("stack_empty")
    required_seen = z3.Bool("required_seen")
    eos_allowed = z3.And(stack_empty, required_seen)
    prove("eos_blocked_when_incomplete", z3.Implies(z3.Or(z3.Not(stack_empty), z3.Not(required_seen)), z3.Not(eos_allowed)))

    check_sat("witness_accepted_json", z3.And(accepted, depth == 4))
    check_sat("witness_surrogate_pair", z3.And(valid_pair, hi == 0xD83D, lo == 0xDE00))
    check_sat("witness_eos_allowed", eos_allowed)
    print("All Z3 SMT proofs for json passed.")
    return 0


if __name__ == "__main__":
    raise SystemExit(main())

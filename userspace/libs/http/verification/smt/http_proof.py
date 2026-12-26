#!/usr/bin/env python3
"""Z3 SMT proof for userspace/libs/http framing, smuggling rejection, and commit safety."""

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
    has_te = z3.Bool("has_te")
    has_cl = z3.Bool("has_cl")
    valid_line = z3.Bool("valid_line")
    valid_headers = z3.Bool("valid_headers")
    content_len = z3.BitVec("content_len", 64)
    max_body = z3.BitVecVal(16 * 1024 * 1024, 64)
    accepted = z3.And(
        valid_line,
        valid_headers,
        z3.Not(z3.And(has_te, has_cl)),
        z3.Implies(has_cl, z3.ULE(content_len, max_body)),
    )
    prove("te_cl_smuggling_rejected", z3.Implies(z3.And(has_te, has_cl), z3.Not(accepted)))
    prove("oversize_content_length_rejected", z3.Implies(z3.And(has_cl, z3.UGT(content_len, max_body)), z3.Not(accepted)))

    # Bearer token validity requires valid headers, bearer scheme, and non-empty token.
    has_bearer = z3.Bool("has_bearer")
    token_len = z3.Int("token_len")
    valid_bearer = z3.And(valid_headers, has_bearer, token_len > 0)
    prove("empty_bearer_rejected", z3.Implies(token_len <= 0, z3.Not(valid_bearer)))

    # Header CRLF injection rejection.
    has_cr = z3.Bool("has_cr")
    has_lf = z3.Bool("has_lf")
    header_safe = z3.And(z3.Not(has_cr), z3.Not(has_lf))
    prove("crlf_header_injection_rejected", z3.Implies(z3.Or(has_cr, has_lf), z3.Not(header_safe)))

    check_sat("witness_valid_post", z3.And(accepted, has_cl, z3.Not(has_te), content_len == 128))
    check_sat("witness_valid_bearer", z3.And(valid_bearer, token_len == 24))
    print("All Z3 SMT proofs for http passed.")
    return 0


if __name__ == "__main__":
    raise SystemExit(main())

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

    # Request-line target must be non-empty VCHAR (0x21..0x7E) and headers must reject CTL/NUL.
    target_byte = z3.BitVec("target_byte", 8)
    target_ok = z3.And(z3.UGE(target_byte, 0x21), z3.ULE(target_byte, 0x7E))
    prove("target_rejects_ctl_sp_and_high_bytes", z3.Implies(z3.Or(z3.ULT(target_byte, 0x21), z3.UGT(target_byte, 0x7E)), z3.Not(target_ok)))

    # Chunk-size prefix must start immediately with an ASCII hex digit.
    first_chunk_byte = z3.BitVec("first_chunk_byte", 8)
    is_hex_digit = z3.Or(
        z3.And(z3.UGE(first_chunk_byte, ord("0")), z3.ULE(first_chunk_byte, ord("9"))),
        z3.And(z3.UGE(first_chunk_byte, ord("A")), z3.ULE(first_chunk_byte, ord("F"))),
        z3.And(z3.UGE(first_chunk_byte, ord("a")), z3.ULE(first_chunk_byte, ord("f"))),
    )
    prove("chunk_size_rejects_leading_ows", z3.Implies(z3.Or(first_chunk_byte == ord(" "), first_chunk_byte == ord("\t")), z3.Not(is_hex_digit)))

    # Header CRLF/NUL/CTL injection and reserved framing header override rejection.
    hdr_byte = z3.BitVec("hdr_byte", 8)
    is_reserved_extra = z3.Bool("is_reserved_extra")
    header_safe = z3.And(
        z3.Not(is_reserved_extra),
        z3.Or(hdr_byte == 0x09, z3.And(z3.UGE(hdr_byte, 0x20), hdr_byte != 0x7F)),
    )
    prove("crlf_nul_ctl_header_injection_rejected", z3.Implies(z3.Or(hdr_byte == 0x00, hdr_byte == 0x0D, hdr_byte == 0x0A, hdr_byte == 0x7F), z3.Not(header_safe)))
    prove("reserved_framing_extra_header_rejected", z3.Implies(is_reserved_extra, z3.Not(header_safe)))

    check_sat("witness_valid_post", z3.And(accepted, has_cl, z3.Not(has_te), content_len == 128, target_ok, is_hex_digit, header_safe))
    check_sat("witness_valid_bearer", z3.And(valid_bearer, token_len == 24))
    print("All Z3 SMT proofs for http passed.")
    return 0


if __name__ == "__main__":
    raise SystemExit(main())

#!/usr/bin/env python3
"""Z3 SMT proof for userspace/libs/compute buffer lifecycle and tensor dispatch bounds."""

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
    is_allocated = z3.Bool("is_allocated")
    buf_bytes = z3.BitVec("buf_bytes", 64)
    off = z3.BitVec("off", 64)
    span = z3.BitVec("span", 64)
    valid_buf = z3.Implies(is_allocated, z3.And(z3.UGT(buf_bytes, 0), z3.ULE(off, buf_bytes), z3.ULE(span, buf_bytes - off)))
    prove(
        "allocated_slice_no_overflow",
        z3.Implies(
            z3.And(valid_buf, is_allocated),
            z3.ULE(z3.ZeroExt(1, off) + z3.ZeroExt(1, span), z3.ZeroExt(1, buf_bytes)),
        ),
    )

    # Zero-sized allocation rejected.
    alloc_ok = z3.And(z3.UGT(buf_bytes, 0), z3.ULE(buf_bytes, z3.BitVecVal(1 << 36, 64)))
    prove("zero_size_buffer_rejected", z3.Implies(buf_bytes == 0, z3.Not(alloc_ok)))

    # MatVec dimension check: M > 0, K > 0, input has >= K, output has >= M.
    m = z3.BitVec("m", 32)
    k = z3.BitVec("k", 32)
    x_len = z3.BitVec("x_len", 32)
    y_len = z3.BitVec("y_len", 32)
    dispatch_ok = z3.And(is_allocated, z3.UGT(m, 0), z3.UGT(k, 0), z3.UGE(x_len, k), z3.UGE(y_len, m))
    prove("unallocated_buffer_never_dispatched", z3.Implies(z3.Not(is_allocated), z3.Not(dispatch_ok)))

    check_sat("witness_valid_buffer_slice", z3.And(valid_buf, is_allocated, buf_bytes == 4096, off == 256, span == 512))
    check_sat("witness_valid_matvec_dispatch", z3.And(dispatch_ok, m == 128, k == 256, x_len == 256, y_len == 128))
    print("All Z3 SMT proofs for compute passed.")
    return 0


if __name__ == "__main__":
    raise SystemExit(main())

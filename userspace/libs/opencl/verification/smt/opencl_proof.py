#!/usr/bin/env python3
"""Z3 SMT proof for userspace/libs/opencl work-size rounding and device buffer bounds."""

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
    # General integer quotient-remainder work-size rounding.
    ni, lsi, q, r = z3.Ints("ni lsi q r")
    valid_int = z3.And(ni > 0, lsi >= 1, lsi <= 1024, ni + lsi - 1 == q * lsi + r, r >= 0, r < lsi)
    gs_int = q * lsi
    prove("global_work_size_covers_n_and_aligns_int", z3.Implies(valid_int, z3.And(gs_int >= ni, gs_int - ni < lsi)))

    # Power-of-two 64-bit BitVec workgroup rounding.
    n = z3.BitVec("n", 64)
    shift = z3.BitVec("shift", 64)
    valid_ws = z3.And(
        z3.UGT(n, 0),
        z3.ULE(n, z3.BitVecVal(1 << 32, 64)),
        z3.ULE(shift, 10),
    )
    local_sz = z3.BitVecVal(1, 64) << shift
    mask = local_sz - 1
    global_sz = (n + mask) & ~mask
    prove("global_work_size_covers_n_and_aligns_pow2", z3.Implies(valid_ws, z3.And(z3.UGE(global_sz, n), (global_sz & mask) == 0)))

    # Device buffer sub-range bounds check prevents wraparound.
    cap = z3.BitVec("cap", 64)
    off = z3.BitVec("off", 64)
    sz = z3.BitVec("sz", 64)
    ok = z3.And(z3.ULE(off, cap), z3.ULE(sz, cap - off))
    prove("device_buffer_transfer_in_bounds", z3.Implies(ok, z3.ULE(z3.ZeroExt(1, off) + z3.ZeroExt(1, sz), z3.ZeroExt(1, cap))))

    check_sat("witness_valid_int_work_size", z3.And(valid_int, ni == 1000, lsi == 64, gs_int == 1024))
    check_sat("witness_valid_pow2_work_size", z3.And(valid_ws, n == 1000, shift == 6, global_sz == 1024))
    check_sat("witness_valid_device_transfer", z3.And(ok, cap == 8192, off == 1024, sz == 2048))
    print("All Z3 SMT proofs for opencl passed.")
    return 0


if __name__ == "__main__":
    raise SystemExit(main())

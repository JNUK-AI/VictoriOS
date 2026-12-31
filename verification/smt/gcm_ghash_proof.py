#!/usr/bin/env python3
"""Z3 SMT proofs for AES-GCM GF(2^128) bit-by-bit reduction step."""

from __future__ import annotations

import sys

import z3

MASK_128 = (1 << 128) - 1
R_POLY = 0xE1000000000000000000000000000000


def prove_unsat(name: str, formula: z3.BoolRef) -> None:
    """Assert that formula is unsatisfiable."""
    solver = z3.Solver()
    solver.add(formula)
    res = solver.check()
    if res != z3.unsat:
        print(f"  [FAIL] {name}: expected unsat, got {res}", file=sys.stderr)
        sys.exit(1)
    print(f"  [PASS] {name} (unsat)")


def prove_sat(name: str, formula: z3.BoolRef) -> None:
    """Assert that formula has a satisfiable witness."""
    solver = z3.Solver()
    solver.add(formula)
    res = solver.check()
    if res != z3.sat:
        print(f"  [FAIL] {name}: expected sat, got {res}", file=sys.stderr)
        sys.exit(1)
    print(f"  [PASS] {name} (sat)")


def main() -> int:
    """Verify branchless GF(2^128) x-shift reduction matches conditional reduction."""
    print("Running Z3 SMT proofs for AES-GCM GF(2^128) GHASH reduction...")
    v_hi = z3.BitVec("v_hi", 64)
    v_lo = z3.BitVec("v_lo", 64)
    lsb = v_lo & z3.BitVecVal(1, 64)
    lsb_mask = z3.BitVecVal(0, 64) - lsb
    carry = (v_hi & z3.BitVecVal(1, 64)) << 63
    ct_hi = z3.LShR(v_hi, 1) ^ (lsb_mask & z3.BitVecVal(0xE100000000000000, 64))
    ct_lo = z3.LShR(v_lo, 1) | carry
    ref_hi = z3.If(lsb == 1, z3.LShR(v_hi, 1) ^ z3.BitVecVal(0xE100000000000000, 64), z3.LShR(v_hi, 1))
    ref_lo = z3.LShR(v_lo, 1) | carry

    prove_unsat("ghash_branchless_step_matches_spec", z3.Or(ct_hi != ref_hi, ct_lo != ref_lo))
    prove_sat("ghash_reduction_witness_lsb_one", z3.And(lsb == 1, ct_hi == ref_hi, ct_lo == ref_lo))
    bad_hi = z3.LShR(v_hi, 1) ^ (lsb_mask & z3.BitVecVal(0xE000000000000000, 64))
    prove_sat("mutant_wrong_ghash_poly_detected", bad_hi != ref_hi)
    print("All Z3 SMT proofs for GHASH passed.")
    return 0


if __name__ == "__main__":
    raise SystemExit(main())

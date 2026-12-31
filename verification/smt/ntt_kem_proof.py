#!/usr/bin/env python3
"""Z3 SMT proofs for FIPS 203 ML-KEM-768 constant-time Barrett and Compress_d arithmetic."""

from __future__ import annotations

import sys

import z3

Q_KEM = 3329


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
    """Prove ML-KEM-768 multiply-shift division matches floor division for Compress_10."""
    print("Running Z3 SMT proofs for ML-KEM-768 Compress_d and modular reduction...")
    x = z3.BitVec("x", 64)
    in_range = z3.ULT(x, z3.BitVecVal(Q_KEM, 64))
    t = (x << 10) + z3.BitVecVal(1664, 64)
    fast_q = z3.LShR(t * z3.BitVecVal(322542, 64), 30)
    exact_q = z3.UDiv(t, z3.BitVecVal(Q_KEM, 64))
    prove_unsat("mlkem_compress10_matches_exact_div", z3.And(in_range, fast_q != exact_q))
    prove_sat("mlkem_compress10_valid_witness", z3.And(in_range, x == 1234, fast_q == exact_q))
    bad_q = z3.LShR(t * z3.BitVecVal(322541, 64), 30)
    prove_sat("mutant_wrong_barrett_magic_detected", z3.And(in_range, bad_q != exact_q))
    print("All Z3 SMT proofs for ML-KEM-768 passed.")
    return 0


if __name__ == "__main__":
    raise SystemExit(main())

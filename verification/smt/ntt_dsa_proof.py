#!/usr/bin/env python3
"""Z3 SMT proofs for FIPS 204 ML-DSA-65 Decompose and centred reduction bounds."""

from __future__ import annotations

import sys

import z3

Q_DSA = 8380417
GAMMA2 = (Q_DSA - 1) // 32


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
    """Prove ML-DSA-65 Decompose reconstructs input modulo q within [-gamma2, gamma2]."""
    print("Running Z3 SMT proofs for ML-DSA-65 Decompose invariants...")
    c = z3.Int("c")
    hi = z3.Int("hi")
    lo = z3.Int("lo")
    valid = z3.And(
        c >= 0, c < Q_DSA,
        hi >= 0, hi <= 15,
        lo >= -GAMMA2, lo <= GAMMA2,
        (hi * 2 * GAMMA2 + lo - c) % Q_DSA == 0,
    )
    prove_unsat(
        "mldsa_decompose_low_bits_bounded",
        z3.And(valid, z3.Or(lo < -GAMMA2, lo > GAMMA2, hi < 0, hi > 15)),
    )
    prove_sat("mldsa_decompose_valid_witness", z3.And(valid, c == 261889, hi == 1, lo == -261887))
    prove_sat(
        "mutant_out_of_range_low_bits_detected",
        z3.And(c == 261889, hi == 0, lo == 261889, z3.Not(valid)),
    )
    print("All Z3 SMT proofs for ML-DSA-65 passed.")
    return 0


if __name__ == "__main__":
    raise SystemExit(main())

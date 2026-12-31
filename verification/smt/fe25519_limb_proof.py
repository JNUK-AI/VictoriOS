#!/usr/bin/env python3
"""Z3 SMT proofs for Fe25519 16-limb carry folding modulo 2^255 - 19."""

from __future__ import annotations

import sys

import z3

P25519 = (1 << 255) - 19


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
    """Prove 2^256 folding by 38 preserves residues modulo 2^255 - 19."""
    print("Running Z3 SMT proofs for Fe25519 limb reduction...")
    low, high = z3.Ints("low high")
    in_bounds = z3.And(low >= -(1 << 40), low < (1 << 40), high >= -(1 << 40), high < (1 << 40))
    raw = low + high * (1 << 256)
    folded = low + high * 38
    prove_unsat("fe25519_fold_256_to_38_exact", z3.And(in_bounds, (raw - folded) % P25519 != 0))
    prove_sat("fe25519_fold_valid_witness", z3.And(in_bounds, high == 7, (raw - folded) % P25519 == 0))
    mutant = low + high * 19
    prove_sat("mutant_wrong_fold_constant_19_detected", z3.And(in_bounds, high == 1, (raw - mutant) % P25519 != 0))
    print("All Z3 SMT proofs for Fe25519 passed.")
    return 0


if __name__ == "__main__":
    raise SystemExit(main())

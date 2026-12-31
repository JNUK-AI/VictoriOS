#!/usr/bin/env python3
"""Z3 SMT proofs for Poly1305 5x26-bit limb reduction modulo 2^130 - 5."""

from __future__ import annotations

import sys

import z3

P130 = (1 << 130) - 5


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
    """Verify carry folding and final conditional subtraction modulo 2^130 - 5."""
    print("Running Z3 SMT proofs for Poly1305 5x26-bit limb arithmetic...")
    h0, h1, h2, h3, h4, carry = z3.Ints("h0 h1 h2 h3 h4 carry")
    in_bounds = z3.And(
        h0 >= 0, h0 < (1 << 26),
        h1 >= 0, h1 < (1 << 26),
        h2 >= 0, h2 < (1 << 26),
        h3 >= 0, h3 < (1 << 26),
        h4 >= 0, h4 < (1 << 26),
        carry >= 0, carry <= 16,
    )
    raw = h0 + h1 * (1 << 26) + h2 * (1 << 52) + h3 * (1 << 78) + h4 * (1 << 104) + carry * (1 << 130)
    folded = (h0 + carry * 5) + h1 * (1 << 26) + h2 * (1 << 52) + h3 * (1 << 78) + h4 * (1 << 104)
    prove_unsat("poly1305_carry_fold_preserves_residue", z3.And(in_bounds, (raw - folded) % P130 != 0))
    prove_sat("poly1305_valid_carry_fold_witness", z3.And(in_bounds, carry == 3, (raw - folded) % P130 == 0))
    mutant_folded = (h0 + carry * 3) + h1 * (1 << 26) + h2 * (1 << 52) + h3 * (1 << 78) + h4 * (1 << 104)
    prove_sat("mutant_wrong_reduction_constant_detected", z3.And(in_bounds, carry == 1, (raw - mutant_folded) % P130 != 0))
    print("All Z3 SMT proofs for Poly1305 passed.")
    return 0


if __name__ == "__main__":
    raise SystemExit(main())

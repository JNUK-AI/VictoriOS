#!/usr/bin/env python3
"""Z3 SMT formal proofs for userspace/drivers/ras/intel/xeon_pcu_ras."""

from __future__ import annotations

import sys
import z3


def prove(name: str, prop: z3.BoolRef) -> None:
    """Assert that the negation of a proof obligation is unsatisfiable."""
    solver = z3.Solver()
    solver.add(z3.Not(prop))
    result = solver.check()
    if result != z3.unsat:
        model = solver.model() if result == z3.sat else None
        raise AssertionError(f"SMT proof FAILED for {name}: {result}, counterexample={model}")
    print(f"  [PASS] {name} (unsat)")


def check_sat(name: str, expr: z3.BoolRef) -> None:
    """Verify that assumptions admit a concrete non-vacuous witness."""
    solver = z3.Solver()
    solver.add(expr)
    if solver.check() != z3.sat:
        raise AssertionError(f"Non-vacuity check FAILED for {name}")
    print(f"  [PASS] {name} (sat, non-vacuous)")


def main() -> int:
    """Execute all Z3 SMT obligations for Xeon PCU RAS."""
    print("Running Z3 SMT proofs for userspace/drivers/ras/intel/xeon_pcu_ras...")
    reg = z3.BitVec("reg", 32)
    caterr = (reg & (1 << 31)) != 0
    int_ierr = (reg & (1 << 29)) != 0
    ext_ierr = (reg & (1 << 28)) != 0
    int_mcerr = (reg & (1 << 27)) != 0
    ext_mcerr = (reg & (1 << 26)) != 0
    any_latched = z3.Or(caterr, int_ierr, ext_ierr, int_mcerr, ext_mcerr)
    prove("pcu_err_src_mask_sound", any_latched == ((reg & z3.BitVecVal(0xBC000000, 32)) != 0))
    prove("pcu_caterr_implies_latched", z3.Implies(caterr, any_latched))

    check_sat("witness_caterr_and_int_mcerr", z3.And(caterr, int_mcerr))
    print("All Z3 SMT proofs for xeon_pcu_ras passed.")
    return 0


if __name__ == "__main__":
    try:
        raise SystemExit(main())
    except AssertionError as exc:
        print(str(exc), file=sys.stderr)
        raise SystemExit(1)

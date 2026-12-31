#!/usr/bin/env python3
"""Layer 1 Z3 SMT formal proof for include/victorios/hal/UsbHidBoot.hpp."""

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
    """Run all Z3 SMT proof obligations for UsbHidBoot.hpp."""
    print("Running Z3 SMT proofs for include/victorios/hal/UsbHidBoot.hpp...")
    offset, total, desc_len = z3.BitVecs("offset total desc_len", 32)
    step_ok = z3.And(z3.ULT(offset, total), z3.UGE(total - offset, 2), z3.UGE(desc_len, 2), z3.ULE(desc_len, total - offset))
    prove("usb_desc_strict_progress", z3.Implies(step_ok, z3.UGT(offset + desc_len, offset)))
    prove("usb_desc_stays_bounded", z3.Implies(step_ok, z3.ULE(offset + desc_len, total)))

    usage = z3.BitVec("usage", 8)
    is_letter = z3.And(z3.UGE(usage, 0x04), z3.ULE(usage, 0x1D))
    idx = z3.ZeroExt(24, usage) - z3.BitVecVal(0x04, 32)
    prove("usb_letter_index_bounded", z3.Implies(is_letter, z3.ULT(idx, 26)))

    check_sat("non_vacuous_desc_step", z3.And(step_ok, offset == 9, total == 41, desc_len == 9))
    print("All Z3 SMT proofs for UsbHidBoot.hpp passed.")
    return 0


if __name__ == "__main__":
    try:
        raise SystemExit(main())
    except AssertionError as exc:
        print(str(exc), file=sys.stderr)
        raise SystemExit(1)

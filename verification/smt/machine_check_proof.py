#!/usr/bin/env python3
"""Z3 SMT formal proofs for include/victorios/arch/x86_64/MachineCheck.hpp."""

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


def _prove_mca_bounds() -> z3.BoolRef:
    raw_cap = z3.BitVec("raw_cap", 64)
    raw_cnt = raw_cap & z3.BitVecVal(0xFF, 64)
    banks = z3.If(z3.UGT(raw_cnt, 32), z3.BitVecVal(32, 64), raw_cnt)
    prove("mca_bank_count_clamped_32", z3.ULE(banks, 32))

    bank = z3.BitVec("bank", 32)
    base = z3.BitVecVal(0x400, 32) + bank * 4
    prove("mca_bank_msr_stride_no_overlap", z3.Implies(z3.ULT(bank, 32), z3.ULT(base + 3, 0x480)))

    status = z3.BitVec("status", 64)
    val = (status & (z3.BitVecVal(1, 64) << 63)) != 0
    uc = (status & (z3.BitVecVal(1, 64) << 61)) != 0
    code = status & z3.BitVecVal(0xFFFF, 64)
    is_mc = z3.And(z3.UGE(code, 0x0080), z3.ULE(code, 0x00FF))
    is_cache = z3.And(z3.UGE(code, 0x0100), z3.ULE(code, 0x01FF))
    is_bus = z3.And(z3.UGE(code, 0x0800), z3.ULE(code, 0x0FFF))
    prove("mca_categories_pairwise_disjoint", z3.And(z3.Not(z3.And(is_mc, is_cache)), z3.Not(z3.And(is_mc, is_bus)), z3.Not(z3.And(is_cache, is_bus))))
    return z3.And(val, uc, is_mc, z3.ULT(bank, 32))


def main() -> int:
    """Execute all Z3 SMT proof obligations for MachineCheck.hpp."""
    print("Running Z3 SMT proofs for include/victorios/arch/x86_64/MachineCheck.hpp...")
    witness = _prove_mca_bounds()
    check_sat("witness_uncorrected_dram_mc_fault", witness)
    print("All Z3 SMT proofs for MachineCheck.hpp passed.")
    return 0


if __name__ == "__main__":
    try:
        raise SystemExit(main())
    except AssertionError as exc:
        print(str(exc), file=sys.stderr)
        raise SystemExit(1)

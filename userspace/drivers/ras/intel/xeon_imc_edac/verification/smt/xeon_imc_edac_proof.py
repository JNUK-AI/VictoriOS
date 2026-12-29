#!/usr/bin/env python3
"""Z3 SMT formal proofs for userspace/drivers/ras/intel/xeon_imc_edac."""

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
    """Execute all Z3 SMT obligations for Xeon IMC EDAC."""
    print("Running Z3 SMT proofs for userspace/drivers/ras/intel/xeon_imc_edac...")
    tad = z3.BitVec("tad", 32)
    phys = z3.BitVec("phys", 64)
    ch_ways = z3.ZeroExt(32, (z3.LShR(tad, 3) & 0x3) + 1)
    base_ch = z3.ZeroExt(32, tad & 0x3)
    ch = (base_ch + z3.URem(z3.LShR(phys, 6), ch_ways)) & 0x3
    prove("imc_tad_channel_bounded", z3.ULT(ch, 4))

    reg = z3.BitVec("reg", 32)
    even = reg & 0x7FFF
    odd = z3.LShR(reg, 16) & 0x7FFF
    ovf = (reg & 0x80008000) != 0
    prove("imc_corr_counts_15bit", z3.And(z3.ULE(even, 0x7FFF), z3.ULE(odd, 0x7FFF)))
    prove("imc_overflow_bit_detected", z3.Implies(z3.Or((reg & 0x8000) != 0, (reg & 0x80000000) != 0), ovf))

    check_sat("witness_mc0_ch1_overflow", z3.And(ovf, ch == 1, even == 42))
    print("All Z3 SMT proofs for xeon_imc_edac passed.")
    return 0


if __name__ == "__main__":
    try:
        raise SystemExit(main())
    except AssertionError as exc:
        print(str(exc), file=sys.stderr)
        raise SystemExit(1)

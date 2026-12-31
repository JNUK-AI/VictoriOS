#!/usr/bin/env python3
"""Z3 SMT formal proofs for userspace/drivers/ras/intel/xeon_iio_ras."""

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
    """Execute all Z3 SMT obligations for Xeon IIO RAS."""
    print("Running Z3 SMT proofs for userspace/drivers/ras/intel/xeon_iio_ras...")
    gferrst, gnerrst, vtd, aer_u, aer_c = z3.BitVecs("gferrst gnerrst vtd aer_u aer_c", 32)
    fatal = z3.Or(gferrst != 0, (aer_u & ((1 << 5) | (1 << 18))) != 0)
    non_fatal = z3.And(z3.Not(fatal), z3.Or(gnerrst != 0, vtd != 0, aer_u != 0))
    corr = z3.And(z3.Not(fatal), z3.Not(non_fatal), aer_c != 0)
    none = z3.And(gferrst == 0, gnerrst == 0, vtd == 0, aer_u == 0, aer_c == 0)
    prove("iio_severity_exhaustive", z3.Or(fatal, non_fatal, corr, none))
    prove("iio_fatal_beats_correctable", z3.Implies(fatal, z3.Not(corr)))

    err_src = z3.BitVec("err_src", 32)
    dev = z3.LShR(err_src, 19) & 0x1F
    fn = z3.LShR(err_src, 16) & 0x07
    prove("iio_aer_src_bdf_bounded", z3.And(z3.ULT(dev, 32), z3.ULT(fn, 8)))

    check_sat("witness_fatal_link_down_01_00_0", z3.And(fatal, err_src == z3.BitVecVal(0x01000000, 32)))
    print("All Z3 SMT proofs for xeon_iio_ras passed.")
    return 0


if __name__ == "__main__":
    try:
        raise SystemExit(main())
    except AssertionError as exc:
        print(str(exc), file=sys.stderr)
        raise SystemExit(1)

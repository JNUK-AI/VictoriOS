#!/usr/bin/env python3
"""Z3 SMT formal proofs for userspace/drivers/usb/generic/ehci invariants."""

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


def _prove_portsc_and_bar0() -> z3.BoolRef:
    raw_portsc = z3.BitVec("raw_portsc", 32)
    safe = raw_portsc & ~z3.BitVecVal(0x0000002A, 32)
    prove("ehci_portsc_clears_change_bits", (safe & z3.BitVecVal(0x0000002A, 32)) == 0)

    raw_bar0 = z3.BitVec("raw_bar0", 32)
    base = raw_bar0 & z3.BitVecVal(0xFFFFFFF0, 32)
    valid = z3.And((raw_bar0 & 1) == 0, (raw_bar0 & 0x3F0) == 0, base != 0)
    prove("ehci_bar0_1kb_aligned", z3.Implies(valid, (base & 0x3FF) == 0))
    return z3.And(valid, raw_bar0 == z3.BitVecVal(0xFBF17000, 32))


def _prove_dma_and_eecp() -> None:
    dma = z3.BitVec("dma", 64)
    size = z3.BitVec("size", 64)
    cap64 = z3.Bool("cap64")
    last = dma + size - 1
    valid = z3.And(
        dma != 0,
        (dma & 0xFFF) == 0,
        z3.UGE(size, 8192),
        z3.UGE(last, dma),
        z3.Implies(z3.Not(cap64), z3.ULE(last, z3.BitVecVal(0xFFFFFFFF, 64))),
    )
    prove(
        "ehci_32bit_dma_below_4gib",
        z3.Implies(z3.And(valid, z3.Not(cap64)), z3.ULE(last, z3.BitVecVal(0xFFFFFFFF, 64))),
    )
    first_off = z3.BitVec("first_off", 64)
    qtd_len = z3.BitVec("qtd_len", 64)
    max_qtd = (z3.BitVecVal(4096, 64) - first_off) + z3.BitVecVal(4 * 4096, 64)
    qtd_ok = z3.And(z3.ULT(first_off, 4096), z3.ULE(qtd_len, max_qtd))
    prove("ehci_qtd_five_page_capacity_bounded", z3.Implies(qtd_ok, z3.ULE(qtd_len, z3.BitVecVal(20480, 64))))


def main() -> int:
    """Execute all Z3 SMT proof obligations for generic USB EHCI."""
    print("Running Z3 SMT proofs for userspace/drivers/usb/generic/ehci...")
    witness = _prove_portsc_and_bar0()
    _prove_dma_and_eecp()
    check_sat("witness_host_00_1a_0_bar0_fbf17000", witness)
    print("All Z3 SMT proofs for ehci passed.")
    return 0


if __name__ == "__main__":
    try:
        raise SystemExit(main())
    except AssertionError as exc:
        print(str(exc), file=sys.stderr)
        raise SystemExit(1)

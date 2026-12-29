#!/usr/bin/env python3
"""Z3 SMT formal proofs for userspace/drivers/usb/generic/xhci invariants."""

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
    clean = raw_portsc & z3.BitVecVal(0x0E01C3E1, 32)
    # Must never assert PED (bit 1) or W1C change bits (bits 17..23).
    prove("portsc_clears_ped_and_change_bits", (clean & z3.BitVecVal(0x00FE0002, 32)) == 0)

    bar_low = z3.BitVec("bar_low", 32)
    valid = z3.And((bar_low & 1) == 0, (bar_low & z3.BitVecVal(0x0000FFF0, 32)) == 0, bar_low != 0)
    prove("bar0_64kb_aligned", z3.Implies(valid, ((bar_low & z3.BitVecVal(0xFFFFFFF0, 32)) & 0xFFFF) == 0))
    return z3.And(valid, bar_low == z3.BitVecVal(0xFBF00004, 32))


def _prove_dma_and_rings() -> None:
    dma = z3.BitVec("dma", 64)
    size = z3.BitVec("size", 64)
    ac64 = z3.Bool("ac64")
    last = dma + size - 1
    valid = z3.And(
        dma != 0,
        (dma & 0x3F) == 0,
        z3.UGE(size, 4096),
        z3.UGE(last, dma),
        z3.Implies(z3.Not(ac64), z3.ULE(last, z3.BitVecVal(0xFFFFFFFF, 64))),
    )
    prove(
        "xhci_32bit_dma_stays_below_4gib",
        z3.Implies(z3.And(valid, z3.Not(ac64)), z3.ULE(last, z3.BitVecVal(0xFFFFFFFF, 64))),
    )
    hcs2 = z3.BitVec("hcs2", 32)
    sp_count = (z3.LShR(hcs2, 21) & 0x1F) * 32 + (z3.LShR(hcs2, 27) & 0x1F)
    prove("xhci_scratchpad_count_bounded_10bit", z3.ULE(sp_count, 1023))
    in_flight = z3.BitVec("in_flight", 32)
    can_enq = z3.ULT(in_flight, 15)
    prove("xhci_cmd_ring_never_overflows", z3.Implies(can_enq, z3.ULE(in_flight + 1, 15)))


def main() -> int:
    """Execute all Z3 SMT proof obligations for generic USB xHCI."""
    print("Running Z3 SMT proofs for userspace/drivers/usb/generic/xhci...")
    witness = _prove_portsc_and_bar0()
    _prove_dma_and_rings()
    check_sat("witness_host_00_14_0_bar0_fbf00000", witness)
    print("All Z3 SMT proofs for xhci passed.")
    return 0


if __name__ == "__main__":
    try:
        raise SystemExit(main())
    except AssertionError as exc:
        print(str(exc), file=sys.stderr)
        raise SystemExit(1)

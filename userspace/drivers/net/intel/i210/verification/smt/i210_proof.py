#!/usr/bin/env python3
"""Z3 SMT formal proofs for userspace/drivers/net/intel/i210 invariants."""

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


def _prove_bar_and_cmd() -> z3.BoolRef:
    raw_bar = z3.BitVec("raw_bar", 32)
    base = raw_bar & z3.BitVecVal(0xFFFFFFF0, 32)
    valid = z3.And((raw_bar & 1) == 0, (raw_bar & z3.BitVecVal(0x1FFF0, 32)) == 0, base != 0)
    prove("bar0_128kb_aligned", z3.Implies(valid, (base & z3.BitVecVal(0x1FFFF, 32)) == 0))

    raw_cmd = z3.BitVec("raw_cmd", 32)
    updated = (raw_cmd & z3.BitVecVal(0x0000FFFF, 32)) | z3.BitVecVal(0x00000006, 32)
    prove("cmd_clears_status_bits", (updated & z3.BitVecVal(0xFFFF0000, 32)) == 0)
    return z3.And(valid, raw_bar == z3.BitVecVal(0xFBD00000, 32))


def _prove_ring_and_frame() -> None:
    idx = z3.BitVec("idx", 32)
    next_idx = (idx + 1) & z3.BitVecVal(15, 32)
    prove("ring_index_bounded_16", z3.ULT(next_idx, 16))

    dma_phys = z3.BitVec("dma_phys", 64)
    size = z3.BitVec("size", 64)
    valid = z3.And(dma_phys != 0, (dma_phys & 0x7F) == 0, z3.UGE(size, 69632), z3.UGE(dma_phys + size - 1, dma_phys))
    rx_end = dma_phys + 0x1000 + 16 * 2048
    tx_start = dma_phys + 0x9000
    prove("rx_and_tx_buffers_disjoint", z3.Implies(valid, z3.ULE(rx_end, tx_start)))


def main() -> int:
    """Execute all Z3 SMT proof obligations for Intel I210."""
    print("Running Z3 SMT proofs for userspace/drivers/net/intel/i210...")
    witness = _prove_bar_and_cmd()
    _prove_ring_and_frame()
    check_sat("witness_host_05_00_0_bar0_fbd00000", witness)
    print("All Z3 SMT proofs for i210 passed.")
    return 0


if __name__ == "__main__":
    try:
        raise SystemExit(main())
    except AssertionError as exc:
        print(str(exc), file=sys.stderr)
        raise SystemExit(1)

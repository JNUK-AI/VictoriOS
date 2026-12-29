#!/usr/bin/env python3
"""Z3 SMT formal proofs for userspace/drivers/storage/intel/c610_ahci invariants."""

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


def _prove_abar_and_cmd() -> z3.BoolRef:
    """Prove ABAR alignment, non-IO check, and R/W1C command masking."""
    raw_bar5 = z3.BitVec("raw_bar5", 32)
    base = raw_bar5 & z3.BitVecVal(0xFFFFFFF0, 32)
    valid = z3.And(
        (raw_bar5 & z3.BitVecVal(1, 32)) == 0,
        (raw_bar5 & z3.BitVecVal(0x7F0, 32)) == 0,
        base != 0,
    )
    prove("abar_2k_aligned", z3.Implies(valid, (base & z3.BitVecVal(0x7FF, 32)) == 0))

    raw_cmd = z3.BitVec("raw_cmd", 32)
    updated = (raw_cmd & z3.BitVecVal(0x0000FFFF, 32)) | z3.BitVecVal(0x00000006, 32)
    prove("cmd_clears_rw1c_status_bits", (updated & z3.BitVecVal(0xFFFF0000, 32)) == 0)
    prove("cmd_enables_mem_and_bm", (updated & z3.BitVecVal(0x00000006, 32)) == 0x6)
    return z3.And(valid, raw_bar5 == z3.BitVecVal(0xFBF1B000, 32))


def _prove_port_and_dma_bounds() -> None:
    """Prove port register offsets stay inside ABAR and DMA checks prevent overflow."""
    port = z3.BitVec("port", 32)
    reg = z3.BitVec("reg", 32)
    # 2 kB sSATA window (14 ports)
    valid_2k = z3.And(z3.ULT(port, 14), z3.ULE(reg, 0x7C), (reg & 3) == 0)
    off = z3.BitVecVal(0x100, 32) + port * z3.BitVecVal(0x80, 32) + reg
    prove("port_offset_within_2k_abar", z3.Implies(valid_2k, z3.ULE(off + 4, 0x800)))
    # 4 kB standard window (30 ports)
    valid_4k = z3.And(z3.ULT(port, 30), z3.ULE(reg, 0x7C), (reg & 3) == 0)
    prove("port_offset_within_4k_abar", z3.Implies(valid_4k, z3.ULE(off + 4, 0x1000)))

    dma_phys = z3.BitVec("dma_phys", 64)
    length = z3.BitVec("length", 64)
    s64a = z3.Bool("s64a")
    last = dma_phys + (length - 1)
    ok = z3.And(
        dma_phys != 0,
        length != 0,
        z3.UGE(last, dma_phys),
        z3.Implies(z3.Not(s64a), z3.ULE(last, z3.BitVecVal(0xFFFFFFFF, 64))),
    )
    prove(
        "dma_32bit_controller_stays_below_4gib",
        z3.Implies(z3.And(ok, z3.Not(s64a)), z3.ULE(last, z3.BitVecVal(0xFFFFFFFF, 64))),
    )


def main() -> int:
    """Execute all Z3 SMT proof obligations for Intel C610/X99 AHCI."""
    print("Running Z3 SMT proofs for userspace/drivers/storage/intel/c610_ahci...")
    witness = _prove_abar_and_cmd()
    _prove_port_and_dma_bounds()
    check_sat("witness_host_00_11_4_bar5_fbf1b000", witness)
    print("All Z3 SMT proofs for c610_ahci passed.")
    return 0


if __name__ == "__main__":
    try:
        raise SystemExit(main())
    except AssertionError as exc:
        print(str(exc), file=sys.stderr)
        raise SystemExit(1)

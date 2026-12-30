#!/usr/bin/env python3
"""Layer 1 Z3 SMT formal proof for include/victorios/hal/PcieEcam.hpp."""

import sys
import z3


def prove(name: str, prop: z3.BoolRef) -> None:
    solver = z3.Solver()
    solver.add(z3.Not(prop))
    result = solver.check()
    if result != z3.unsat:
        model = solver.model() if result == z3.sat else None
        raise AssertionError(f"SMT proof FAILED for {name}: {result}, counterexample={model}")
    print(f"  [PASS] {name} (unsat)")


def check_sat(name: str, constraint: z3.BoolRef) -> None:
    solver = z3.Solver()
    solver.add(constraint)
    result = solver.check()
    if result != z3.sat:
        raise AssertionError(f"Non-vacuity check FAILED for {name}: {result}")
    print(f"  [PASS] {name} (sat, non-vacuous)")


def ecam_offset(rel_bus: z3.BitVecRef, dev: z3.BitVecRef, fn: z3.BitVecRef, reg: z3.BitVecRef) -> z3.BitVecRef:
    return (rel_bus << 20) | (dev << 15) | (fn << 12) | reg


def _prove_ecam_injectivity() -> z3.BoolRef:
    b1, d1, f1, r1 = z3.BitVecs("b1 d1 f1 r1", 64)
    b2, d2, f2, r2 = z3.BitVecs("b2 d2 f2 r2", 64)
    valid1 = z3.And(z3.ULE(b1, 255), z3.ULT(d1, 32), z3.ULT(f1, 8), z3.ULE(r1, 4092), (r1 & 3) == 0)
    valid2 = z3.And(z3.ULE(b2, 255), z3.ULT(d2, 32), z3.ULT(f2, 8), z3.ULE(r2, 4092), (r2 & 3) == 0)
    prove(
        "ecam_offset_injective",
        z3.Implies(
            z3.And(valid1, valid2, ecam_offset(b1, d1, f1, r1) == ecam_offset(b2, d2, f2, r2)),
            z3.And(b1 == b2, d1 == d2, f1 == f2, r1 == r2),
        ),
    )
    prove(
        "ecam_offset_bounded_256mb",
        z3.Implies(valid1, z3.ULT(ecam_offset(b1, d1, f1, r1), z3.BitVecVal(256 * 1024 * 1024, 64))),
    )
    return z3.And(valid1, b1 == 5, d1 == 0, f1 == 0, r1 == 0x34)


def _prove_msi_encoding() -> z3.BoolRef:
    apic_id = z3.BitVec("apic_id", 64)
    vector = z3.BitVec("vector", 64)
    addr = z3.BitVecVal(0xFEE00000, 64) | (apic_id << 12)
    valid_msi = z3.And(z3.ULE(apic_id, 255), z3.UGE(vector, 32), z3.ULE(vector, 254))
    prove(
        "msi_lapic_prefix_preserved",
        z3.Implies(valid_msi, (addr & z3.BitVecVal(0xFFF00000, 64)) == z3.BitVecVal(0xFEE00000, 64)),
    )
    return z3.And(valid_msi, apic_id == 0, vector == 48)


def _prove_msix_decode() -> None:
    ctrl = z3.BitVec("ctrl", 16)
    size = z3.ZeroExt(16, ctrl & z3.BitVecVal(0x07FF, 16)) + z3.BitVecVal(1, 32)
    prove("msix_table_size_bounded", z3.And(z3.UGE(size, 1), z3.ULE(size, 2048)))

    ext_hdr = z3.BitVec("ext_hdr", 32)
    next_ptr = (z3.LShR(ext_hdr, 20)) & z3.BitVecVal(0x0FFC, 32)
    prove("ext_cap_next_aligned_bounded", z3.And((next_ptr & 3) == 0, z3.ULE(next_ptr, 0x0FFC)))

    cmd_sts = z3.BitVec("cmd_sts", 32)
    patched = (cmd_sts & z3.BitVecVal(0x0000FFFF, 32)) | z3.BitVecVal(1 << 10, 32)
    prove("pci_msi_cmd_clears_status_rw1c", (patched & z3.BitVecVal(0xFFFF0000, 32)) == 0)
    prove("pci_msi_cmd_sets_intx_disable", (patched & z3.BitVecVal(1 << 10, 32)) != 0)

    cap_off = z3.BitVec("cap_off", 32)
    is64 = z3.Bool("is64")
    has_mask = z3.Bool("has_mask")
    needed = (
        z3.BitVecVal(12, 32)
        + z3.If(is64, z3.BitVecVal(4, 32), z3.BitVecVal(0, 32))
        + z3.If(has_mask, z3.BitVecVal(4, 32), z3.BitVecVal(0, 32))
    )
    valid_cap = z3.And(
        (cap_off & z3.BitVecVal(3, 32)) == 0,
        z3.UGE(cap_off, z3.BitVecVal(0x40, 32)),
        z3.ULE(cap_off, z3.BitVecVal(0xFC, 32)),
        z3.ULE(cap_off + needed, z3.BitVecVal(0x100, 32)),
    )
    last_off = needed - z3.BitVecVal(4, 32)
    prove(
        "pci_msi_cap_no_8bit_wraparound",
        z3.Implies(
            valid_cap,
            z3.And(
                z3.ULE(cap_off + z3.BitVecVal(4, 32), z3.BitVecVal(0xFC, 32)),
                z3.ULE(cap_off + z3.BitVecVal(8, 32), z3.BitVecVal(0xFC, 32)),
                z3.Implies(z3.Or(is64, has_mask), z3.ULE(cap_off + z3.BitVecVal(12, 32), z3.BitVecVal(0xFC, 32))),
                z3.Implies(z3.And(is64, has_mask), z3.ULE(cap_off + z3.BitVecVal(16, 32), z3.BitVecVal(0xFC, 32))),
                z3.ZeroExt(24, z3.Extract(7, 0, cap_off + last_off)) == cap_off + last_off,
            ),
        ),
    )
    check_sat(
        "non_vacuous_pci_msi_cap_boundary",
        z3.And(valid_cap, cap_off == z3.BitVecVal(0xEC, 32), is64, has_mask),
    )


def main() -> int:
    """Run all Z3 SMT proofs for PcieEcam.hpp."""
    print("Running Z3 SMT proofs for include/victorios/hal/PcieEcam.hpp...")
    w1 = _prove_ecam_injectivity()
    w2 = _prove_msi_encoding()
    _prove_msix_decode()
    check_sat("non_vacuous_ecam_and_msi", z3.And(w1, w2))
    print("All Z3 SMT proofs for PcieEcam.hpp passed.")
    return 0


if __name__ == "__main__":
    try:
        raise SystemExit(main())
    except AssertionError as exc:
        print(str(exc), file=sys.stderr)
        raise SystemExit(1)

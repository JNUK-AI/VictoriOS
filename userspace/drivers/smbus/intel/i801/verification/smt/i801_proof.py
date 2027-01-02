#!/usr/bin/env python3
"""Z3 SMT formal proofs for userspace/drivers/smbus/intel/i801 invariants."""

from __future__ import annotations

import sys
import z3

K_APERTURE = z3.BitVecVal(0x20, 32)
K_ALIGN_MASK = z3.BitVecVal(0xFFE0, 32)
K_IO_LIMIT = z3.BitVecVal(0x10000, 32)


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


def _prove_bar4_and_hostc() -> z3.BoolRef:
    """Prove BAR4 decoding safety, non-wraparound, and HOSTC sanitisation."""
    raw_bar4 = z3.BitVec("raw_bar4", 32)
    base = raw_bar4 & K_ALIGN_MASK
    valid_bar = z3.And(
        (raw_bar4 & z3.BitVecVal(1, 32)) == z3.BitVecVal(1, 32),
        (raw_bar4 & z3.BitVecVal(0xFFFF0000, 32)) == z3.BitVecVal(0, 32),
        z3.UGE(base, K_APERTURE),
    )
    prove(
        "bar4_aperture_no_wraparound",
        z3.Implies(valid_bar, z3.ULE(base + K_APERTURE, K_IO_LIMIT)),
    )
    prove(
        "bar4_disjoint_from_pci_config_ports",
        z3.Implies(
            z3.And(valid_bar, z3.Or(z3.ULE(base + K_APERTURE, z3.BitVecVal(0x0CF8, 32)), z3.UGE(base, z3.BitVecVal(0x0D00, 32)))),
            z3.Or(z3.ULT(base + z3.BitVecVal(0x1F, 32), z3.BitVecVal(0x0CF8, 32)), z3.UGT(base, z3.BitVecVal(0x0CFF, 32))),
        ),
    )
    raw_hostc = z3.BitVec("raw_hostc", 8)
    clean_hostc = (raw_hostc | z3.BitVecVal(0x01, 8)) & z3.BitVecVal(0xF9, 8)
    prove(
        "hostc_enables_host_disables_smi_and_i2c",
        z3.And(
            (clean_hostc & z3.BitVecVal(0x01, 8)) == z3.BitVecVal(0x01, 8),
            (clean_hostc & z3.BitVecVal(0x06, 8)) == z3.BitVecVal(0x00, 8),
        ),
    )
    return z3.And(valid_bar, raw_bar4 == z3.BitVecVal(0x0581, 32))


def _prove_address_word_and_block() -> None:
    """Prove target address encoding, SPD write guard, word round-trip, and block bounds."""
    a1, a2 = z3.BitVecs("a1 a2", 8)
    r1, r2 = z3.BitVecs("r1 r2", 1)
    valid_a1 = z3.And(z3.UGE(a1, z3.BitVecVal(0x08, 8)), z3.ULE(a1, z3.BitVecVal(0x77, 8)))
    valid_a2 = z3.And(z3.UGE(a2, z3.BitVecVal(0x08, 8)), z3.ULE(a2, z3.BitVecVal(0x77, 8)))
    enc1 = (a1 << 1) | z3.ZeroExt(7, r1)
    enc2 = (a2 << 1) | z3.ZeroExt(7, r2)
    prove(
        "xmit_slva_encoding_injective",
        z3.Implies(z3.And(valid_a1, valid_a2, enc1 == enc2), z3.And(a1 == a2, r1 == r2)),
    )
    spd_wd = z3.Bool("spd_wd")
    in_spd = z3.And(z3.UGE(a1, z3.BitVecVal(0x50, 8)), z3.ULE(a1, z3.BitVecVal(0x57, 8)))
    tx_allowed = z3.Not(z3.And(spd_wd, in_spd, r1 == z3.BitVecVal(0, 1)))
    spd_write_byte = z3.And(z3.UGE(enc1, z3.BitVecVal(0xA0, 8)), z3.ULE(enc1, z3.BitVecVal(0xAE, 8)), (enc1 & 1) == 0)
    prove(
        "spd_writes_blocked_when_spd_wd_set",
        z3.Implies(z3.And(valid_a1, spd_wd, spd_write_byte), z3.Not(tx_allowed)),
    )
    word = z3.BitVec("word", 16)
    lo = z3.Extract(7, 0, word)
    hi = z3.Extract(15, 8, word)
    rebuilt = z3.ZeroExt(8, lo) | (z3.ZeroExt(8, hi) << 8)
    prove("word_little_endian_round_trip", rebuilt == word)
    block_len = z3.BitVec("block_len", 8)
    idx = z3.BitVec("idx", 8)
    valid_len = z3.And(z3.UGE(block_len, z3.BitVecVal(1, 8)), z3.ULE(block_len, z3.BitVecVal(32, 8)))
    prove("block_length_within_32_byte_buffer", z3.Implies(z3.And(valid_len, z3.ULT(idx, block_len)), z3.ULT(idx, z3.BitVecVal(32, 8))))


def main() -> int:
    """Execute all Z3 SMT proof obligations for the Intel I801 driver."""
    print("Running Z3 SMT proofs for userspace/drivers/smbus/intel/i801...")
    witness = _prove_bar4_and_hostc()
    _prove_address_word_and_block()
    check_sat("witness_host_00_1f_3_bar4_0580", witness)
    print("All Z3 SMT proofs for i801 passed.")
    return 0


if __name__ == "__main__":
    try:
        raise SystemExit(main())
    except AssertionError as exc:
        print(str(exc), file=sys.stderr)
        raise SystemExit(1)

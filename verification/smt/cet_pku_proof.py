"""Z3 proof for CetPkuMitigations PKRU slot isolation and CET gating."""

from z3 import And, BitVec, BitVecVal, Bool, Not, Or, Solver, ULE, ULT, sat, unsat


def _prove_pkru_isolation() -> None:
    """Prove applyPkruKey preserves every unrelated 2-bit key slot in [0, 15]."""
    pkru = BitVec("pkru", 32)
    key_id = BitVec("key_id", 32)
    other_id = BitVec("other_id", 32)
    val_bits = BitVec("val_bits", 32)

    shift = key_id * 2
    other_shift = other_id * 2
    updated = (pkru & ~(BitVecVal(0x3, 32) << shift)) | (val_bits << shift)

    s1 = Solver()
    s1.add(
        ULT(key_id, 16),
        ULT(other_id, 16),
        key_id != other_id,
        ULE(val_bits, 3),
        ((updated >> other_shift) & 3) != ((pkru >> other_shift) & 3),
    )
    assert s1.check() == unsat, "PKRU update corrupted an unrelated key slot"

    sv = Solver()
    sv.add(key_id == 3, other_id == 5, val_bits == 3, ((updated >> 6) & 3) == 3)
    assert sv.check() == sat, "expected valid PKRU witness"

    sm = Solver()
    mutant = (pkru & ~(BitVecVal(0xF, 32) << shift)) | (val_bits << shift)
    sm.add(key_id == 2, other_id == 3, val_bits == 0, ((pkru >> 6) & 3) == 3, ((mutant >> 6) & 3) != 3)
    assert sm.check() == sat, "mutant probe failed to catch adjacent PKRU overwrite"


def _prove_cet_gating() -> None:
    """Prove buildCetConfig never enables CR4.CET when both SHSTK and IBT are absent."""
    shstk = Bool("shstk")
    ibt = Bool("ibt")
    req_shstk = Bool("req_shstk")
    req_ibt = Bool("req_ibt")
    cr4_cet = Or(And(req_shstk, shstk), And(req_ibt, ibt))

    s2 = Solver()
    s2.add(Not(shstk), Not(ibt), cr4_cet)
    assert s2.check() == unsat, "enabled CR4.CET without hardware support"


if __name__ == "__main__":
    _prove_pkru_isolation()
    _prove_cet_gating()
    print("[PASS] cet_pku_proof.py")

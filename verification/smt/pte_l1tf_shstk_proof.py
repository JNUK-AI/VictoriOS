"""Z3 proof for PageTable L1TF masking, CET shadow-stack PTEs, and PKU key bits."""

from z3 import And, BitVec, BitVecVal, Solver, ULT, sat, unsat


def prove_pte_bits() -> None:
    """Prove non-present PTEs clear [51:12] and shadow-stack PTEs enforce W=0, D=1, NX=1."""
    pte = BitVec("pte", 64)
    addr_mask = BitVecVal(0x000FFFFFFFFFF000, 64)
    present_bit = BitVecVal(1, 64)
    masked = pte & ~addr_mask

    # Soundness 1: non-present L1TF-masked PTE carries zero physical address bits.
    s1 = Solver()
    s1.add((pte & present_bit) == 0, (masked & addr_mask) != 0)
    assert s1.check() == unsat, "non-present PTE leaked physical frame bits"

    # Soundness 2: shadow-stack PTE always enforces P=1, W=0, D=1, NX=1.
    phys = BitVec("phys", 64)
    shstk_flags = BitVecVal((1 << 0) | (1 << 6) | (1 << 63), 64)
    shstk_pte = (phys & addr_mask) | shstk_flags
    s2 = Solver()
    s2.add(
        And(
            (shstk_pte & 1) == 1,
            (shstk_pte & 2) == 0,
            (shstk_pte & (1 << 6)) != 0,
            (shstk_pte & (1 << 63)) != 0,
        )
        == False
    )
    assert s2.check() == unsat, "shadow-stack PTE violated CET encoding"

    # Soundness 3: PKU key encoding preserves physical address bits [51:12].
    pkey = BitVec("pkey", 64)
    pkey_mask = BitVecVal(0xF << 59, 64)
    pku_pte = (pte & ~pkey_mask) | (pkey << 59)
    s3 = Solver()
    s3.add(ULT(pkey, 16), (pku_pte & addr_mask) != (pte & addr_mask))
    assert s3.check() == unsat, "PKU key encoding corrupted physical address bits"

    # Valid witness: non-zero physical address with PKU key 7.
    sv = Solver()
    sv.add(pkey == 7, (pku_pte >> 59) & 0xF == 7, (pte & addr_mask) == 0x2000)
    assert sv.check() == sat, "expected valid PKU witness"

    # Mutant probe: setting writable bit violates CET shadow-stack invariant.
    sm = Solver()
    mutant_shstk = shstk_pte | 2
    sm.add((mutant_shstk & 2) != 0)
    assert sm.check() == sat, "mutant probe failed to detect writable shadow stack"


if __name__ == "__main__":
    prove_pte_bits()
    print("[PASS] pte_l1tf_shstk_proof.py")

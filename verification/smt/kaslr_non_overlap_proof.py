"""Z3 proof for KaslrLayout pairwise non-overlap and page alignment."""

from z3 import And, BitVec, BitVecVal, Or, Solver, ULT, sat, unsat


def prove_kaslr_non_overlap() -> None:
    """Prove sequential random-gap placement yields strictly disjoint aligned sections."""
    page = BitVecVal(4096, 64)
    s0 = BitVec("s0", 64)
    s1 = BitVec("s1", 64)
    g0 = BitVec("g0", 64)
    g1 = BitVec("g1", 64)

    off0 = g0 * page
    off1 = off0 + s0 + g1 * page
    end0 = off0 + s0
    end1 = off1 + s1

    valid = And(
        g0 >= 1, g0 <= 256,
        g1 >= 1, g1 <= 256,
        s0 >= 4096, s0 <= 0x1000000,
        s1 >= 4096, s1 <= 0x1000000,
        (s0 & 4095) == 0,
        (s1 & 4095) == 0,
    )

    # Soundness: sections never overlap and remain page-aligned.
    s = Solver()
    s.add(valid, Or(ULT(off1, end0), (off0 & 4095) != 0, (off1 & 4095) != 0, ULT(end1, off1)))
    assert s.check() == unsat, "KASLR sections overlapped or misaligned"

    # Valid witness.
    sv = Solver()
    sv.add(valid, g0 == 5, g1 == 17)
    assert sv.check() == sat, "expected valid KASLR witness"

    # Mutant probe: omitting section size causes overlap.
    sm = Solver()
    mutant_off1 = off0 + g1 * page
    sm.add(valid, g1 == 1, s0 == 0x2000, ULT(mutant_off1, end0))
    assert sm.check() == sat, "mutant probe failed to expose KASLR overlap"


if __name__ == "__main__":
    prove_kaslr_non_overlap()
    print("[PASS] kaslr_non_overlap_proof.py")

"""Z3 proof for PledgePolicy monotonic narrowing and capability-rights attenuation."""

from z3 import And, BitVec, BitVecVal, Solver, sat, unsat


def prove_pledge_monotonic() -> None:
    """Prove repeated narrowPledge and attenuateCapCeiling never widen authority."""
    cur_mask = BitVec("cur_mask", 32)
    req_mask = BitVec("req_mask", 32)
    cur_cap = BitVec("cur_cap", 32)
    req_cap = BitVec("req_cap", 32)
    all_bits = BitVecVal(0x3FF, 32)

    next_mask = cur_mask & (req_mask & all_bits)
    next_cap = cur_cap & req_cap

    # Soundness 1: narrowed promise mask is always a subset of current mask.
    s1 = Solver()
    s1.add((next_mask & ~cur_mask) != 0)
    assert s1.check() == unsat, "narrowPledge widened promise mask"

    # Soundness 2: attenuated capability ceiling never adds rights bits.
    s2 = Solver()
    s2.add((next_cap & ~cur_cap) != 0)
    assert s2.check() == unsat, "attenuateCapCeiling widened capability ceiling"

    # Valid witness: narrowing removes Exec bit while keeping Stdio.
    sv = Solver()
    sv.add(cur_mask == 0x81, req_mask == 0x01, next_mask == 0x01)
    assert sv.check() == sat, "expected valid narrowing witness"

    # Mutant probe: OR instead of AND allows promise escalation.
    sm = Solver()
    mutant_mask = cur_mask | (req_mask & all_bits)
    sm.add(And(cur_mask == 0x01, req_mask == 0x80, (mutant_mask & ~cur_mask) != 0))
    assert sm.check() == sat, "mutant probe failed to expose promise widening"


if __name__ == "__main__":
    prove_pledge_monotonic()
    print("[PASS] pledge_monotonic_proof.py")

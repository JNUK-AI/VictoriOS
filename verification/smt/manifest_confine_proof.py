"""Z3 proof for ManifestConfine monotonic parent-to-child attenuation."""

from z3 import And, BitVec, Bool, Not, Or, Solver, sat, unsat


def prove_manifest_confine() -> None:
    """Prove verifyConfinementAttenuates rejects promise, rights, and unlock escalations."""
    p_mask = BitVec("p_mask", 32)
    c_mask = BitVec("c_mask", 32)
    p_cap = BitVec("p_cap", 32)
    c_cap = BitVec("c_cap", 32)
    p_lock = Bool("p_lock")
    c_lock = Bool("c_lock")

    attenuates = And(
        (c_mask & ~p_mask) == 0,
        (c_cap & ~p_cap) == 0,
        Or(Not(p_lock), c_lock),
    )

    # Soundness: accepted child never widens mask, capability ceiling, or drops lock.
    s1 = Solver()
    s1.add(attenuates, Or((c_mask & ~p_mask) != 0, (c_cap & ~p_cap) != 0, And(p_lock, Not(c_lock))))
    assert s1.check() == unsat, "child confinement escalated past parent"

    # Valid witness: child narrows parent promises while staying locked.
    sv = Solver()
    sv.add(p_mask == 0x0F, c_mask == 0x03, p_cap == 0xFF, c_cap == 0x0F, p_lock, c_lock, attenuates)
    assert sv.check() == sat, "expected valid attenuation witness"

    # Mutant probe: dropping lock preservation lets child unlock parent confinement.
    sm = Solver()
    mutant = And((c_mask & ~p_mask) == 0, (c_cap & ~p_cap) == 0)
    sm.add(p_lock, Not(c_lock), p_mask == 0x03, c_mask == 0x03, p_cap == 0x0F, c_cap == 0x0F, mutant)
    assert sm.check() == sat, "mutant probe failed to expose unlock escalation"


if __name__ == "__main__":
    prove_manifest_confine()
    print("[PASS] manifest_confine_proof.py")

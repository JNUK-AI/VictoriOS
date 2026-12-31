"""Z3 proof for UnveilTable symlink bounds and locked default-deny semantics."""

from z3 import And, BitVec, Bool, Not, Or, Solver, UGT, sat, unsat


def prove_unveil_subtree() -> None:
    """Prove locked unveil rejects missing paths, excess symlinks, and missing rights bits."""
    symlink_depth = BitVec("symlink_depth", 32)
    best_rights = BitVec("best_rights", 8)
    need_rights = BitVec("need_rights", 8)
    locked = Bool("locked")
    found = Bool("found")

    access_ok = And(
        Not(UGT(symlink_depth, 8)),
        Or(Not(locked), And(found, (best_rights & need_rights) == need_rights)),
    )

    # Soundness 1: locked table denies unmatched paths and symlink depth > 8.
    s1 = Solver()
    s1.add(locked, access_ok, Or(Not(found), UGT(symlink_depth, 8)))
    assert s1.check() == unsat, "locked unveil bypassed prefix or symlink bound"

    # Soundness 2: locked table denies when requested right bit exceeds rule rights.
    s2 = Solver()
    s2.add(locked, access_ok, (need_rights & ~best_rights) != 0)
    assert s2.check() == unsat, "locked unveil granted unpermitted rights"

    # Valid witness: read-only access on matched rule within symlink limit.
    sv = Solver()
    sv.add(locked, found, symlink_depth == 2, best_rights == 1, need_rights == 1, access_ok)
    assert sv.check() == sat, "expected valid unveil witness"

    # Mutant probe: ignoring found allows ambient root traversal when locked.
    sm = Solver()
    mutant_ok = (best_rights & need_rights) == need_rights
    sm.add(locked, Not(found), need_rights == 0, mutant_ok)
    assert sm.check() == sat, "mutant probe failed to catch ambient fallback"


if __name__ == "__main__":
    prove_unveil_subtree()
    print("[PASS] unveil_subtree_proof.py")

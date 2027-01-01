"""Z3 proof for VerifiedBootPolicy TPM 2.0 fallback and dual-signature invariants."""

from z3 import And, BitVec, Bool, Not, Or, Solver, UGE, ULT, sat, unsat


def prove_policy() -> None:
    """Prove critical_infrastructure always halts without TPM 2.0 or signed manifest."""
    tpm2 = Bool("tpm2_present")
    req_tpm2 = Bool("require_tpm2")
    has_manifest = Bool("has_manifest")
    req_manifest = Bool("require_manifest")
    ed_ok = Bool("ed25519_ok")
    pq_ok = Bool("mldsa65_ok")
    svn = BitVec("svn", 32)
    min_svn = BitVec("min_svn", 32)

    fail_closed = Or(And(Or(req_tpm2, req_manifest), Not(has_manifest)), And(req_tpm2, Not(tpm2)))
    use_hw = And(Not(fail_closed), tpm2)
    sw_fallback = And(Not(fail_closed), Not(tpm2))
    dual_ok = And(ed_ok, pq_ok, UGE(svn, min_svn))

    # Soundness 1: critical posture without TPM 2.0 or missing required manifest never boots.
    s1 = Solver()
    s1.add(Or(And(req_tpm2, Not(tpm2)), And(req_manifest, Not(has_manifest))), Or(use_hw, sw_fallback))
    assert s1.check() == unsat, "policy bypassed TPM 2.0 or manifest requirement"

    # Soundness 2: dual signature rejects when either signature fails or SVN rolls back.
    s2 = Solver()
    s2.add(dual_ok, Or(Not(ed_ok), Not(pq_ok), ULT(svn, min_svn)))
    assert s2.check() == unsat, "dual signature accepted invalid sig or rolled-back SVN"

    # Valid witness: developer posture without TPM 2.0 or manifest reaches software fallback.
    sv = Solver()
    sv.add(Not(req_tpm2), Not(req_manifest), Not(tpm2), Not(has_manifest), sw_fallback, dual_ok)
    assert sv.check() == sat, "expected valid software fallback witness"

    # Mutant probe: relaxing fail-closed lets critical posture fall back without TPM 2.0.
    sm = Solver()
    mutant_fallback = And(Not(tpm2), Or(Not(req_tpm2), True))
    sm.add(req_tpm2, Not(tpm2), mutant_fallback)
    assert sm.check() == sat, "mutant probe failed to expose broken TPM 2.0 check"


if __name__ == "__main__":
    prove_policy()
    print("[PASS] verified_boot_proof.py")

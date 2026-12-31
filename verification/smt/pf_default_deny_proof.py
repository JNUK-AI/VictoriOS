"""Z3 proof for NetFilter default-deny non-bypass, bogon drop, and rate limiting."""

from z3 import And, BitVec, Bool, Not, Or, Solver, ULT, sat, unsat


def prove_pf_default_deny() -> None:
    """Prove ManifestDefaultDeny never allows unmatched, bogon, or rate-limited packets."""
    default_deny = Bool("default_deny")
    is_bogon = Bool("is_bogon")
    flow_hit = Bool("flow_hit")
    rule_hit = Bool("rule_hit")
    inbound = Bool("inbound")
    tokens = BitVec("tokens", 32)

    rate_ok = Or(Not(inbound), tokens > 0)
    allow = And(
        Not(is_bogon),
        Or(flow_hit, And(rate_ok, Or(And(Not(default_deny), Not(inbound)), rule_hit))),
    )

    # Soundness 1: bogon packets never pass.
    s1 = Solver()
    s1.add(is_bogon, allow)
    assert s1.check() == unsat, "bogon packet bypassed packet filter"

    # Soundness 2: default-deny drops unmatched packets lacking flow or rule hit.
    s2 = Solver()
    s2.add(default_deny, Not(flow_hit), Not(rule_hit), allow)
    assert s2.check() == unsat, "default-deny allowed unmatched packet"

    # Soundness 3: inbound new packet with 0 tokens drops.
    s3 = Solver()
    s3.add(inbound, Not(flow_hit), tokens == 0, allow)
    assert s3.check() == unsat, "rate-limited packet passed with zero tokens"

    # Valid witness: inbound packet matching a manifest pinhole with tokens > 0.
    sv = Solver()
    sv.add(default_deny, inbound, Not(is_bogon), rule_hit, ULT(0, tokens), allow)
    assert sv.check() == sat, "expected valid pinhole allow witness"

    # Mutant probe: omitting bogon check passes spoofed packet.
    sm = Solver()
    mutant_allow = Or(flow_hit, rule_hit)
    sm.add(is_bogon, rule_hit, mutant_allow)
    assert sm.check() == sat, "mutant probe failed to catch missing bogon drop"


if __name__ == "__main__":
    prove_pf_default_deny()
    print("[PASS] pf_default_deny_proof.py")

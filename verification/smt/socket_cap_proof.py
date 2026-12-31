"""Z3 proof for SocketCapPolicy loopback restriction and direction isolation."""

from z3 import And, BitVec, BitVecVal, Bool, Not, Or, Solver, sat, unsat


def prove_socket_caps() -> None:
    """Prove loopback-only rules block non-loopback addresses and inbound-only rules block connect."""
    ipv4 = BitVec("ipv4", 32)
    port = BitVec("port", 16)
    rule_port = BitVec("rule_port", 16)
    loopback_only = Bool("loopback_only")
    is_inbound = Bool("is_inbound")
    is_loopback_dir = Bool("is_loopback_dir")
    is_outbound = Bool("is_outbound")
    loopback_ip = BitVecVal(0x7F000001, 32)

    addr_ok = Or(Not(loopback_only), ipv4 == loopback_ip)
    port_ok = Or(rule_port == 0, rule_port == port)
    connect_ok = And(Or(is_outbound, is_loopback_dir), addr_ok, port_ok)

    # Soundness 1: loopback-only rule never allows non-127.0.0.1 connect.
    s1 = Solver()
    s1.add(loopback_only, ipv4 != loopback_ip, connect_ok)
    assert s1.check() == unsat, "loopback-only rule allowed external IPv4"

    # Soundness 2: inbound-only rule never allows outbound connect.
    s2 = Solver()
    s2.add(is_inbound, Not(is_outbound), Not(is_loopback_dir), connect_ok)
    assert s2.check() == unsat, "inbound-only rule permitted outbound connect"

    # Valid witness: loopback-only connect to 127.0.0.1:8080.
    sv = Solver()
    sv.add(loopback_only, is_loopback_dir, ipv4 == loopback_ip, rule_port == 8080, port == 8080, connect_ok)
    assert sv.check() == sat, "expected valid loopback socket witness"

    # Mutant probe: ignoring loopback_only lets 10.0.2.2 pass.
    sm = Solver()
    mutant_ok = And(Or(is_outbound, is_loopback_dir), port_ok)
    sm.add(loopback_only, is_loopback_dir, ipv4 == 0x0A000202, rule_port == 8080, port == 8080, mutant_ok)
    assert sm.check() == sat, "mutant probe failed to expose external leak"


if __name__ == "__main__":
    prove_socket_caps()
    print("[PASS] socket_cap_proof.py")

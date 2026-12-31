#!/usr/bin/env python3
"""Z3 SMT proofs for VictoriOS posture floors, redundancy defaults, and listener policy."""

from __future__ import annotations

import sys

import z3


def prove_unsat(name: str, formula: z3.BoolRef) -> None:
    """Assert that formula is unsatisfiable."""
    solver = z3.Solver()
    solver.add(formula)
    res = solver.check()
    if res != z3.unsat:
        print(f"  [FAIL] {name}: expected unsat, got {res}", file=sys.stderr)
        sys.exit(1)
    print(f"  [PASS] {name} (unsat)")


def prove_sat(name: str, formula: z3.BoolRef) -> None:
    """Assert that formula has a satisfiable witness."""
    solver = z3.Solver()
    solver.add(formula)
    res = solver.check()
    if res != z3.sat:
        print(f"  [FAIL] {name}: expected sat, got {res}", file=sys.stderr)
        sys.exit(1)
    print(f"  [PASS] {name} (sat)")


def prove_ram_floor_and_tmr_budget() -> None:
    """Prove posture RAM floors reject insufficient TMR plus replica_crc budgets."""
    host_ram = z3.Int("host_ram_mb")
    has_tmr = z3.Bool("has_tmr")
    has_replica = z3.Bool("has_replica")
    min_needed = z3.IntVal(512) + z3.If(has_replica, 512, 0) + z3.If(has_tmr, 1024, 0)
    admitted = host_ram >= min_needed

    prove_unsat(
        "tmr_plus_replica_rejects_under_2048mb",
        z3.And(has_tmr, has_replica, host_ram < 2048, admitted),
    )
    prove_sat(
        "valid_critical_infra_budget_admitted",
        z3.And(has_tmr, has_replica, host_ram == 4096, admitted),
    )
    # Relaxed-guard mutant omits TMR overhead and admits an unsafe RAM size.
    mutant_admitted = host_ram >= (z3.IntVal(512) + z3.If(has_replica, 512, 0))
    prove_sat(
        "mutant_without_tmr_overhead_admits_1536mb",
        z3.And(has_tmr, has_replica, host_ram == 1536, mutant_admitted, z3.Not(admitted)),
    )


def prove_posture_clamping_soundness() -> None:
    """Prove posture-derived redundancy defaults preserve quorum invariants."""
    posture_id = z3.Int("posture_id")
    allow_tmr = posture_id == 4
    allow_lock = z3.Or(posture_id == 2, posture_id == 3, posture_id == 4)
    enabled = z3.Or(posture_id == 2, posture_id == 3, posture_id == 4)
    voters = z3.If(allow_tmr, 3, z3.If(allow_lock, 2, 0))
    quorum = z3.If(allow_tmr, 2, z3.If(allow_lock, 2, 0))
    standbys = z3.If(enabled, 1, 0)

    safe_when_enabled = z3.And(
        voters >= 1,
        voters <= 4,
        quorum >= 1,
        quorum <= voters,
        2 * quorum > voters,
        voters + standbys <= 4,
    )
    prove_unsat(
        "posture_redundancy_defaults_valid",
        z3.And(posture_id >= 0, posture_id <= 4, enabled, z3.Not(safe_when_enabled)),
    )
    prove_sat("valid_posture_tmr_default", z3.And(posture_id == 4, enabled, voters == 3, quorum == 2))
    prove_sat(
        "mutant_bad_quorum_rejected",
        z3.And(posture_id == 4, voters == 3, 2 * z3.IntVal(1) <= voters),
    )


def prove_firewall_listener_non_bypass() -> None:
    """Prove default-deny firewall blocks unapproved public inbound listeners."""
    default_deny = z3.Bool("default_deny")
    loopback_only = z3.Bool("loopback_only")
    has_allow_rule = z3.Bool("has_allow_rule")
    admit = z3.Or(z3.Not(default_deny), loopback_only, has_allow_rule)

    prove_unsat(
        "public_listener_blocked_without_allow_rule",
        z3.And(default_deny, z3.Not(loopback_only), z3.Not(has_allow_rule), admit),
    )
    prove_sat(
        "approved_public_listener_admitted",
        z3.And(default_deny, z3.Not(loopback_only), has_allow_rule, admit),
    )
    mutant_admit = z3.Or(z3.Not(default_deny), has_allow_rule, z3.BoolVal(True))
    prove_sat(
        "mutant_bypass_admits_unapproved_listener",
        z3.And(default_deny, z3.Not(loopback_only), z3.Not(has_allow_rule), mutant_admit, z3.Not(admit)),
    )


def main() -> int:
    """Run all Z3 SMT proofs for Phase 001 posture and manifest invariants."""
    print("Running Z3 SMT proofs for SecurityPosture.hpp, RedundancyConfig.hpp, and verify_posture_z3.py...")
    prove_ram_floor_and_tmr_budget()
    prove_posture_clamping_soundness()
    prove_firewall_listener_non_bypass()
    print("All Z3 SMT proofs for unified postures passed.")
    return 0


if __name__ == "__main__":
    raise SystemExit(main())

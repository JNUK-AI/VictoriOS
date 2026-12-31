#!/usr/bin/env python3
"""Z3 SMT proof for userspace/programs/vtop/ optional telemetry domain fault isolation."""

from __future__ import annotations

import z3


def prove(name: str, prop: z3.BoolRef) -> None:
    """Prove property via unsatisfiability of its negation."""
    solver = z3.Solver()
    solver.add(z3.Not(prop))
    if solver.check() != z3.unsat:
        raise AssertionError(f"SMT proof FAILED for {name}")
    print(f"  [PASS] {name} (unsat)")


def check_sat(name: str, expr: z3.BoolRef) -> None:
    """Verify satisfiability for valid witnesses and relaxed-guard mutants."""
    solver = z3.Solver()
    solver.add(expr)
    if solver.check() != z3.sat:
        raise AssertionError(f"Satisfiability check FAILED for {name}")
    print(f"  [PASS] {name} (sat)")


def main() -> int:
    """Prove per-domain failure isolation across core, storage, network, GPU, and reliability."""
    # Status encoding: 0 = Available, 1 = Unavailable, 2 = ParseError
    core_ok = z3.Bool("core_ok")
    disk_present = z3.Bool("disk_present")
    disk_valid = z3.Bool("disk_valid")
    net_present = z3.Bool("net_present")
    net_valid = z3.Bool("net_valid")
    gpu_present = z3.Bool("gpu_present")
    gpu_valid = z3.Bool("gpu_valid")

    core_status = z3.If(core_ok, 0, 1)
    disk_status = z3.If(z3.Not(disk_present), 1, z3.If(disk_valid, 0, 2))
    net_status = z3.If(z3.Not(net_present), 1, z3.If(net_valid, 0, 2))
    gpu_status = z3.If(z3.Not(gpu_present), 1, z3.If(gpu_valid, 0, 2))

    # Missing or malformed GPU/storage/network never corrupts core status.
    prove(
        "optional_failure_preserves_core",
        z3.Implies(
            z3.And(core_ok, z3.Not(disk_present), z3.Not(gpu_valid)),
            z3.And(core_status == 0, disk_status == 1, gpu_status != 0),
        ),
    )
    prove(
        "net_stays_available_when_disk_and_gpu_fail",
        z3.Implies(
            z3.And(net_present, net_valid, z3.Not(disk_present), z3.Not(gpu_present)),
            z3.And(net_status == 0, disk_status == 1, gpu_status == 1),
        ),
    )

    check_sat(
        "witness_partial_optional_availability",
        z3.And(core_status == 0, disk_status == 1, net_status == 0, gpu_status == 2),
    )

    # Relaxed-guard mutant: global failure flag collapses healthy domains.
    global_fail = z3.Or(disk_status != 0, net_status != 0, gpu_status != 0)
    mutant_core = z3.If(global_fail, 1, core_status)
    check_sat(
        "mutant_global_collapse_breaks_isolation",
        z3.And(core_ok, z3.Not(gpu_present), mutant_core != 0),
    )
    print("All Z3 SMT domain isolation proofs for vtop passed.")
    return 0


if __name__ == "__main__":
    raise SystemExit(main())

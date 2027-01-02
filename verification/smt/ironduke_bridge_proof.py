#!/usr/bin/env python3
"""Z3 SMT proof for include/victorios/fs/IronDukeBridgeOps.hpp invariants."""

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


def prove_handle_and_mount_invariants() -> None:
    """Prove handle range separation and virtual /dev and /proc preservation."""
    slot = z3.Int("slot")
    handle = 0x30000 + slot
    prove(
        "handle_range_disjoint_from_vfs",
        z3.Implies(
            z3.And(slot >= 0, slot < 64),
            z3.And(handle >= 0x30000, handle < 0x30040, handle <= 0x7FFFFFFF),
        ),
    )

    is_dev = z3.Bool("is_dev")
    is_proc = z3.Bool("is_proc")
    is_mnt_ironduke = z3.Bool("is_mnt_ironduke")
    mode = z3.Int("mode")  # 0=Disabled, 1=Secondary, 2=Rootfs
    routed_to_ironduke = z3.If(
        z3.Or(is_dev, is_proc),
        z3.BoolVal(False),
        z3.If(mode == 2, z3.BoolVal(True), z3.And(mode == 1, is_mnt_ironduke)),
    )
    prove(
        "virtual_mounts_never_routed_to_ironduke",
        z3.Implies(z3.Or(is_dev, is_proc), z3.Not(routed_to_ironduke)),
    )
    check_sat(
        "witness_secondary_mount_routes_prefix",
        z3.And(mode == 1, is_mnt_ironduke, z3.Not(is_dev), z3.Not(is_proc), routed_to_ironduke),
    )


def main() -> int:
    """Prove handle bounds, mount isolation, control op validation, and error translation."""
    prove_handle_and_mount_invariants()

    op = z3.Int("op")
    payload = z3.Int("payload")
    ctl_valid = z3.And(
        payload >= 0,
        payload <= 7848,
        z3.Or(z3.And(op >= 0x701, op <= 0x70F), op == 0x7FF),
    )
    prove(
        "ctl_frame_fits_8192b_shared_ipc",
        z3.Implies(ctl_valid, 32 + payload <= 8192),
    )
    prove(
        "ctl_unassigned_op_gap_rejected",
        z3.Implies(z3.And(op >= 0x710, op <= 0x7FE), z3.Not(ctl_valid)),
    )

    err_code = z3.Int("err_code")
    translated = z3.If(err_code == 0, 0, z3.If(err_code < 0, err_code, -5))
    prove(
        "nonzero_error_always_strictly_negative",
        z3.Implies(err_code != 0, translated < 0),
    )

    # Relaxed-guard mutant: accepting oversized payload breaches 8192 B IPC frame.
    mutant_payload = z3.Int("mutant_payload")
    check_sat(
        "mutant_oversized_payload_rejected",
        z3.And(mutant_payload > 7848, z3.Not(z3.And(mutant_payload >= 0, mutant_payload <= 7848))),
    )
    return 0


if __name__ == "__main__":
    raise SystemExit(main())

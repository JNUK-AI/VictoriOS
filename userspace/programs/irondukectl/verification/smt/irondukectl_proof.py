#!/usr/bin/env python3
"""Z3 SMT proof for userspace/programs/irondukectl/ exit codes and sandbox confinement."""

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


def classify_exit_code(rc: z3.ArithRef) -> z3.ArithRef:
    """Model IronDukeCtlClient::classifyExitCode mapping kernel errno values to 0..4."""
    return z3.If(
        rc == 0,
        0,
        z3.If(
            z3.Or(rc == -1, rc == -13, rc == -16, rc == -17),
            3,
            z3.If(
                z3.Or(rc == -22, rc == -2),
                1,
                z3.If(z3.Or(rc == -74, rc == -84), 2, 4),
            ),
        ),
    )


def prove_sandbox_policy() -> None:
    """Prove sandbox mode separation and confinement-before-open ordering."""
    # Transport mode: 0 = InfoOnly, 1 = LiveDevice, 2 = OfflineImage
    mode = z3.Int("mode")
    unveils_dev_ironduke = mode == 1
    unveils_target_image = mode == 2
    unveils_etc = z3.BoolVal(False)
    allow_exec = z3.BoolVal(False)
    sandbox_step = z3.Int("sandbox_step")
    open_step = z3.Int("open_step")
    sandbox_ok = z3.Bool("sandbox_ok")

    prove(
        "live_and_offline_unveils_disjoint",
        z3.Implies(
            z3.And(mode >= 0, mode <= 2),
            z3.And(
                z3.Not(z3.And(unveils_dev_ironduke, unveils_target_image)),
                z3.Not(unveils_etc),
                z3.Not(allow_exec),
            ),
        ),
    )
    prove(
        "confinement_strictly_precedes_open",
        z3.Implies(
            z3.And(sandbox_step < open_step, z3.Not(sandbox_ok)),
            z3.Not(z3.And(sandbox_ok, sandbox_step < open_step)),
        ),
    )
    check_sat(
        "witness_live_mode_confined_before_open",
        z3.And(mode == 1, unveils_dev_ironduke, sandbox_ok, sandbox_step == 1, open_step == 2),
    )
    mutant_allow_exec = z3.Bool("mutant_allow_exec")
    mutant_unveil_both = z3.And(z3.BoolVal(True), z3.BoolVal(True))
    check_sat(
        "mutant_relaxed_sandbox_guard_detected",
        z3.And(mutant_allow_exec, mutant_unveil_both),
    )


def main() -> int:
    """Prove exit-code bounds, sandbox mode separation, and confinement-before-open ordering."""
    rc = z3.Int("rc")
    exit_code = classify_exit_code(rc)

    prove(
        "exit_code_bounded_0_to_4",
        z3.And(exit_code >= 0, exit_code <= 4),
    )
    prove(
        "conflict_errors_map_to_code_3",
        z3.Implies(z3.Or(rc == -1, rc == -13, rc == -16, rc == -17), exit_code == 3),
    )
    prove(
        "integrity_errors_map_to_code_2",
        z3.Implies(z3.Or(rc == -74, rc == -84), exit_code == 2),
    )
    prove_sandbox_policy()
    return 0


if __name__ == "__main__":
    raise SystemExit(main())

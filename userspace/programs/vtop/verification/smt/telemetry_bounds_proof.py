#!/usr/bin/env python3
"""Z3 SMT proof for userspace/programs/vtop/ checked integer parsing and entity bounds."""

from __future__ import annotations

import z3

K_U64_MAX = (1 << 64) - 1
K_MAX_PROCS = 4096
K_MAX_DEVICES = 64
K_MAX_GPUS = 16


def prove(name: str, prop: z3.BoolRef) -> None:
    """Prove property via unsatisfiability of its negation."""
    solver = z3.Solver()
    solver.add(z3.Not(prop))
    if solver.check() != z3.unsat:
        raise AssertionError(f"SMT proof FAILED for {name}")
    print(f"  [PASS] {name} (unsat)")


def check_sat(name: str, expr: z3.BoolRef) -> None:
    """Confirm satisfiability for valid witnesses and relaxed-guard mutants."""
    solver = z3.Solver()
    solver.add(expr)
    if solver.check() != z3.sat:
        raise AssertionError(f"Satisfiability check FAILED for {name}")
    print(f"  [PASS] {name} (sat)")


def main() -> int:
    """Prove uint64 base-10 overflow guard and bounded entity caps."""
    acc = z3.Int("acc")
    digit = z3.Int("digit")
    valid_inputs = z3.And(acc >= 0, acc <= K_U64_MAX, digit >= 0, digit <= 9)
    guard_passes = acc <= (K_U64_MAX - digit) / 10
    next_acc = acc * 10 + digit
    prove(
        "checked_uint64_step_no_overflow",
        z3.Implies(z3.And(valid_inputs, guard_passes), z3.And(next_acc >= 0, next_acc <= K_U64_MAX)),
    )

    raw_procs = z3.Int("raw_procs")
    raw_devs = z3.Int("raw_devs")
    raw_gpus = z3.Int("raw_gpus")
    procs = z3.If(raw_procs < 0, 0, z3.If(raw_procs > K_MAX_PROCS, K_MAX_PROCS, raw_procs))
    devs = z3.If(raw_devs < 0, 0, z3.If(raw_devs > K_MAX_DEVICES, K_MAX_DEVICES, raw_devs))
    gpus = z3.If(raw_gpus < 0, 0, z3.If(raw_gpus > K_MAX_GPUS, K_MAX_GPUS, raw_gpus))
    prove(
        "telemetry_entity_caps_enforced",
        z3.And(procs >= 0, procs <= K_MAX_PROCS, devs >= 0, devs <= K_MAX_DEVICES, gpus >= 0, gpus <= K_MAX_GPUS),
    )

    check_sat("witness_valid_uint64_and_caps", z3.And(valid_inputs, guard_passes, acc == 12345, digit == 6, procs == 64))

    # Relaxed-guard mutant: omitting overflow guard allows next_acc > UINT64_MAX.
    check_sat("mutant_unchecked_uint64_overflows", z3.And(valid_inputs, next_acc > K_U64_MAX))
    print("All Z3 SMT telemetry parser bounds proofs for vtop passed.")
    return 0


if __name__ == "__main__":
    raise SystemExit(main())

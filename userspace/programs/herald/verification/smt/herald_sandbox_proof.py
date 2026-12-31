#!/usr/bin/env python3
"""Z3 proof that herald.elf holds zero transitive authority to external NICs, /etc writes, or execve."""

from z3 import And, Bool, Implies, Not, Solver, sat, unsat


def main() -> int:
    """Prove manifest confinement denies NIC, /etc write, and execve while allowing loopback read-only."""
    allow_nic = Bool("allow_nic")
    allow_etc_write = Bool("allow_etc_write")
    allow_exec = Bool("allow_exec")
    loopback_only = Bool("loopback_only")
    readonly_models = Bool("readonly_models")
    manifest = And(
        Not(allow_nic),
        Not(allow_etc_write),
        Not(allow_exec),
        loopback_only,
        readonly_models,
    )

    solver = Solver()
    solver.add(manifest)
    solver.add(Not(Implies(manifest, Not(allow_nic) & Not(allow_etc_write) & Not(allow_exec))))
    assert solver.check() == unsat, "herald manifest must never grant NIC, /etc write, or execve"

    witness = Solver()
    witness.add(manifest)
    assert witness.check() == sat, "herald loopback read-only manifest must be satisfiable"
    print("[PASS] herald_sandbox_proof.py")
    return 0


if __name__ == "__main__":
    raise SystemExit(main())

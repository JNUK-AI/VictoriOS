#!/usr/bin/env python3
"""Z3 SMT proofs for userspace/libs/lineedit invariants."""

from __future__ import annotations

import sys
import z3


def prove(name: str, prop: z3.BoolRef) -> None:
    """Prove property validity by refuting its negation."""
    solver = z3.Solver()
    solver.add(z3.Not(prop))
    if solver.check() != z3.unsat:
        raise AssertionError(f"SMT proof FAILED for {name}")
    print(f"  [PASS] {name} (unsat)")


def check_sat(name: str, expr: z3.BoolRef) -> None:
    """Verify a concrete witness satisfies expr (non-vacuity)."""
    solver = z3.Solver()
    solver.add(expr)
    if solver.check() != z3.sat:
        raise AssertionError(f"Non-vacuity check FAILED for {name}")
    print(f"  [PASS] {name} (sat, non-vacuous)")


def main() -> int:
    """Run all Z3 proofs for lineedit."""
    length = z3.Int("length")
    cursor = z3.Int("cursor")
    in_bounds = z3.And(length >= 0, cursor >= 0, cursor <= length)

    # Insert preserves cursor <= length.
    new_len = length + 1
    new_cur = cursor + 1
    prove("insert_preserves_cursor_bounds", z3.Implies(in_bounds, z3.And(new_cur >= 0, new_cur <= new_len)))

    # Backspace preserves cursor <= length when cursor > 0.
    prove(
        "backspace_preserves_cursor_bounds",
        z3.Implies(z3.And(in_bounds, cursor > 0), z3.And(cursor - 1 >= 0, cursor - 1 <= length - 1)),
    )

    # Menu wrap-around stays strictly within [0, count).
    count = z3.Int("count")
    idx = z3.Int("idx")
    menu_ok = z3.And(count > 0, idx >= 0, idx < count)
    next_idx = (idx + 1) % count
    prove("menu_next_in_bounds", z3.Implies(menu_ok, z3.And(next_idx >= 0, next_idx < count)))

    # Env manifest applied strictly iff path is allowlisted and SHA-256 matches.
    in_allowlist = z3.Bool("in_allowlist")
    hash_matches = z3.Bool("hash_matches")
    env_applied = z3.And(in_allowlist, hash_matches)
    prove("env_blocked_on_hash_mismatch", z3.Implies(z3.Not(hash_matches), z3.Not(env_applied)))

    # Plugin execution requires both pinned hash match and explicit capability grant.
    pinned_ok = z3.Bool("pinned_ok")
    cap_granted = z3.Bool("cap_granted")
    cap_invoked = z3.And(pinned_ok, cap_granted)
    prove("plugin_no_ambient_authority", z3.Implies(z3.Not(cap_granted), z3.Not(cap_invoked)))

    check_sat("witness_env_applied", env_applied)
    check_sat("witness_plugin_invoked", cap_invoked)
    print("All Z3 SMT proofs for lineedit passed.")
    return 0


if __name__ == "__main__":
    sys.exit(main())

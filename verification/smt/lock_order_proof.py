#!/usr/bin/env python3
"""Layer 1 Z3 SMT formal proof for include/victorios/smp/SpinLock.hpp."""

import sys
import z3

ZERO32 = z3.BitVecVal(0, 32)
ONE32 = z3.BitVecVal(1, 32)


def level_bit(level: z3.BitVecRef) -> z3.BitVecRef:
    return ONE32 << (level - ONE32)


def can_acquire(held_mask: z3.BitVecRef, target: z3.BitVecRef) -> z3.BoolRef:
    return z3.And(
        z3.UGE(target, ONE32),
        z3.ULE(target, z3.BitVecVal(7, 32)),
        z3.LShR(held_mask, target - ONE32) == ZERO32,
    )


def prove(name: str, prop: z3.BoolRef) -> None:
    solver = z3.Solver()
    solver.add(z3.Not(prop))
    result = solver.check()
    if result != z3.unsat:
        model = solver.model() if result == z3.sat else None
        raise AssertionError(f"SMT proof FAILED for {name}: {result}, counterexample={model}")
    print(f"  [PASS] {name} (unsat)")


def check_sat(name: str, constraint: z3.BoolRef) -> None:
    solver = z3.Solver()
    solver.add(constraint)
    result = solver.check()
    if result != z3.sat:
        raise AssertionError(f"Non-vacuity check FAILED for {name}: {result}")
    print(f"  [PASS] {name} (sat, non-vacuous)")


def main() -> int:
    print("Running Z3 SMT proofs for include/victorios/smp/SpinLock.hpp...")

    held = z3.BitVec("held", 32)
    l1 = z3.BitVec("l1", 32)
    l2 = z3.BitVec("l2", 32)
    l3 = z3.BitVec("l3", 32)
    valid_l = lambda l: z3.And(z3.UGE(l, ONE32), z3.ULE(l, z3.BitVecVal(7, 32)))

    # Irreflexive: cannot re-acquire an already held level.
    prove(
        "lock_order_irreflexive",
        z3.Implies(valid_l(l1), z3.Not(can_acquire(level_bit(l1), l1))),
    )

    # Asymmetric: if l2 can follow l1, l1 cannot follow l2.
    prove(
        "lock_order_asymmetric",
        z3.Implies(
            z3.And(valid_l(l1), valid_l(l2), can_acquire(level_bit(l1), l2)),
            z3.Not(can_acquire(level_bit(l2), l1)),
        ),
    )

    # Acyclic 3-cycle impossibility.
    prove(
        "lock_order_no_3_cycle",
        z3.Implies(
            z3.And(
                valid_l(l1),
                valid_l(l2),
                valid_l(l3),
                can_acquire(level_bit(l1), l2),
                can_acquire(level_bit(l2), l3),
            ),
            z3.Not(can_acquire(level_bit(l3), l1)),
        ),
    )

    # Strictly ascending acquisition: held < target implies no higher bits set.
    prove(
        "lock_order_strictly_ascending",
        z3.Implies(
            z3.And(valid_l(l1), valid_l(l2), can_acquire(held | level_bit(l1), l2)),
            z3.ULT(l1, l2),
        ),
    )

    check_sat(
        "non_vacuous_ascending_pair",
        z3.And(valid_l(l1), valid_l(l2), can_acquire(level_bit(l1), l2)),
    )

    print("All Z3 SMT proofs for SpinLock.hpp passed.")
    return 0


if __name__ == "__main__":
    try:
        raise SystemExit(main())
    except AssertionError as exc:
        print(str(exc), file=sys.stderr)
        raise SystemExit(1)

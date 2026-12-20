#!/usr/bin/env python3
"""Layer 1 Z3 SMT formal proof for include/victorios/mm/UserSpace.hpp."""

import sys
import z3

K_USER_CANONICAL_LIMIT = z3.BitVecVal(0x0000800000000000, 64)
K_PAGE_SIZE = z3.BitVecVal(4096, 64)
K_KERNEL_PML4_START = z3.BitVecVal(256, 64)
ZERO64 = z3.BitVecVal(0, 64)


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
    print("Running Z3 SMT proofs for include/victorios/mm/UserSpace.hpp...")

    virt = z3.BitVec("virt", 64)
    pml4_idx = z3.Extract(47, 39, virt)
    prove(
        "user_lower_half_disjoint_from_kernel_pml4",
        z3.Implies(
            z3.ULT(virt, K_USER_CANONICAL_LIMIT),
            z3.ULT(z3.ZeroExt(55, pml4_idx), K_KERNEL_PML4_START),
        ),
    )

    stack_top = z3.BitVec("stack_top", 64)
    pages = z3.BitVec("pages", 64)
    total = pages * K_PAGE_SIZE
    stack_bottom = stack_top - total
    guard_bottom = stack_bottom - K_PAGE_SIZE
    prove(
        "stack_guard_page_disjoint_below_stack",
        z3.Implies(
            z3.And(
                z3.ULE(stack_top, K_USER_CANONICAL_LIMIT),
                (stack_top & z3.BitVecVal(0xFFF, 64)) == ZERO64,
                z3.UGT(pages, ZERO64),
                z3.ULE(pages, z3.BitVecVal(1024, 64)),
                z3.UGE(stack_top, total + K_PAGE_SIZE),
            ),
            z3.And(
                z3.ULT(guard_bottom, stack_bottom),
                guard_bottom + K_PAGE_SIZE == stack_bottom,
                z3.ULT(stack_bottom, stack_top),
            ),
        ),
    )

    current_as = z3.BitVec("current_as", 64)
    add_bytes = z3.BitVec("add_bytes", 64)
    limit_as = z3.BitVec("limit_as", 64)
    allowed = z3.And(
        z3.ULE(current_as, limit_as),
        z3.ULE(add_bytes, limit_as - current_as),
    )
    prove(
        "rlimit_as_monotonic_no_overflow",
        z3.Implies(
            allowed,
            z3.And(
                z3.UGE(current_as + add_bytes, current_as),
                z3.ULE(current_as + add_bytes, limit_as),
            ),
        ),
    )

    check_sat(
        "non_vacuous_stack_with_guard",
        z3.And(
            stack_top == z3.BitVecVal(0x00007FFFFFFFE000, 64),
            pages == z3.BitVecVal(4, 64),
            guard_bottom < stack_bottom,
        ),
    )

    print("All Z3 SMT proofs for UserSpace.hpp passed.")
    return 0


if __name__ == "__main__":
    try:
        raise SystemExit(main())
    except AssertionError as exc:
        print(str(exc), file=sys.stderr)
        raise SystemExit(1)

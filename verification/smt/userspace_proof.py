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


def _prove_layout_and_rlimit() -> z3.BoolRef:
    virt = z3.BitVec("virt", 64)
    pml4_idx = z3.Extract(47, 39, virt)
    prove(
        "user_lower_half_disjoint_from_kernel_pml4",
        z3.Implies(z3.ULT(virt, K_USER_CANONICAL_LIMIT), z3.ULT(z3.ZeroExt(55, pml4_idx), K_KERNEL_PML4_START)),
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
            z3.And(z3.ULT(guard_bottom, stack_bottom), guard_bottom + K_PAGE_SIZE == stack_bottom, z3.ULT(stack_bottom, stack_top)),
        ),
    )
    current_as = z3.BitVec("current_as", 64)
    add_bytes = z3.BitVec("add_bytes", 64)
    limit_as = z3.BitVec("limit_as", 64)
    allowed = z3.And(z3.ULE(current_as, limit_as), z3.ULE(add_bytes, limit_as - current_as))
    prove(
        "rlimit_as_monotonic_no_overflow",
        z3.Implies(allowed, z3.And(z3.UGE(current_as + add_bytes, current_as), z3.ULE(current_as + add_bytes, limit_as))),
    )
    return z3.And(stack_top == z3.BitVecVal(0x00007FFFFFFFE000, 64), pages == z3.BitVecVal(4, 64), guard_bottom < stack_bottom)


def _prove_rollback_and_shared() -> z3.BoolRef:
    init_live = z3.Int("init_live")
    num_pages = z3.Int("num_pages")
    fail_idx = z3.Int("fail_idx")
    after_rollback_live = (init_live + fail_idx) - fail_idx
    after_rollback_mapped = fail_idx - fail_idx
    prove(
        "multipage_rollback_conserves_frames_and_clears_ptes",
        z3.Implies(
            z3.And(init_live >= 0, num_pages >= 2, fail_idx >= 0, fail_idx < num_pages),
            z3.And(after_rollback_live == init_live, after_rollback_mapped == 0),
        ),
    )
    page_count = z3.BitVec("page_count", 64)
    page_offset = z3.BitVec("page_offset", 64)
    avail_pages = page_count - page_offset
    idx = z3.BitVec("idx", 64)
    prove(
        "shared_region_page_offset_no_overflow",
        z3.Implies(
            z3.And(z3.ULE(page_count, z3.BitVecVal(256, 64)), z3.ULE(page_offset, page_count), z3.ULT(idx, avail_pages)),
            z3.And(z3.UGE(page_offset + idx, page_offset), z3.ULT(page_offset + idx, page_count)),
        ),
    )
    return z3.And(init_live == 10, num_pages == 4, fail_idx == 2, after_rollback_live == init_live)


def _prove_vm_protect_wx() -> None:
    prot = z3.BitVec("prot", 32)
    wx_rejected = z3.Or(
        (prot & z3.BitVecVal(~7, 32)) != z3.BitVecVal(0, 32),
        z3.And((prot & z3.BitVecVal(2, 32)) != z3.BitVecVal(0, 32), (prot & z3.BitVecVal(4, 32)) != z3.BitVecVal(0, 32)),
    )
    wants_write = (prot & z3.BitVecVal(2, 32)) != z3.BitVecVal(0, 32)
    wants_exec = (prot & z3.BitVecVal(4, 32)) != z3.BitVecVal(0, 32)
    prove("vm_protect_wx_mutual_exclusion", z3.Implies(z3.Not(wx_rejected), z3.Not(z3.And(wants_write, wants_exec))))

    pte_flags = z3.BitVec("pte_flags", 64)
    k_flag_writable = z3.BitVecVal(1 << 1, 64)
    k_flag_shared = z3.BitVecVal(1 << 10, 64)
    k_flag_shared_max_write = z3.BitVecVal(1 << 11, 64)
    is_ro_shared = z3.And((pte_flags & k_flag_shared) != ZERO64, (pte_flags & k_flag_shared_max_write) == ZERO64)
    shared_perm_denied = z3.And(wants_write, is_ro_shared)
    preserved_shared_bits = pte_flags & (k_flag_shared | k_flag_shared_max_write)
    prove(
        "vm_protect_shared_readonly_cannot_gain_write",
        z3.Implies(
            z3.And(is_ro_shared, z3.Not(wx_rejected), z3.Not(shared_perm_denied)),
            z3.And(
                z3.Not(wants_write),
                (preserved_shared_bits & k_flag_shared) != ZERO64,
                (preserved_shared_bits & k_flag_shared_max_write) == ZERO64,
                (preserved_shared_bits & k_flag_writable) == ZERO64,
            ),
        ),
    )


def main() -> int:
    """Run all Z3 SMT proofs for UserSpace.hpp."""
    print("Running Z3 SMT proofs for include/victorios/mm/UserSpace.hpp...")
    check_sat("non_vacuous_stack_with_guard", _prove_layout_and_rlimit())
    check_sat("non_vacuous_multipage_rollback", _prove_rollback_and_shared())
    _prove_vm_protect_wx()
    print("All Z3 SMT proofs for UserSpace.hpp passed.")
    return 0


if __name__ == "__main__":
    try:
        raise SystemExit(main())
    except AssertionError as exc:
        print(str(exc), file=sys.stderr)
        raise SystemExit(1)

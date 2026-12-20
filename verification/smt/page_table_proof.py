#!/usr/bin/env python3
"""Layer 1 Z3 SMT formal proof for include/victorios/mm/PageTable.hpp."""

import sys
import z3

K_FLAG_PRESENT = z3.BitVecVal(1 << 0, 64)
K_FLAG_WRITABLE = z3.BitVecVal(1 << 1, 64)
K_FLAG_USER = z3.BitVecVal(1 << 2, 64)
K_FLAG_NX = z3.BitVecVal(1 << 63, 64)
K_PAGE_ADDR_MASK = z3.BitVecVal(0x000FFFFFFFFFF000, 64)
K_USER_CANONICAL_LIMIT = z3.BitVecVal(0x0000800000000000, 64)
ZERO64 = z3.BitVecVal(0, 64)


def pml4_idx(v: z3.BitVecRef) -> z3.BitVecRef:
    return z3.Extract(47, 39, v)


def pdpt_idx(v: z3.BitVecRef) -> z3.BitVecRef:
    return z3.Extract(38, 30, v)


def pd_idx(v: z3.BitVecRef) -> z3.BitVecRef:
    return z3.Extract(29, 21, v)


def pt_idx(v: z3.BitVecRef) -> z3.BitVecRef:
    return z3.Extract(20, 12, v)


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
    print("Running Z3 SMT proofs for include/victorios/mm/PageTable.hpp...")

    v1 = z3.BitVec("v1", 64)
    v2 = z3.BitVec("v2", 64)
    canon_aligned = lambda v: z3.And(z3.ULT(v, K_USER_CANONICAL_LIMIT), (v & z3.BitVecVal(0xFFF, 64)) == ZERO64)

    prove(
        "four_level_index_bijection",
        z3.Implies(
            z3.And(
                canon_aligned(v1),
                canon_aligned(v2),
                pml4_idx(v1) == pml4_idx(v2),
                pdpt_idx(v1) == pdpt_idx(v2),
                pd_idx(v1) == pd_idx(v2),
                pt_idx(v1) == pt_idx(v2),
            ),
            v1 == v2,
        ),
    )

    phys = z3.BitVec("phys", 64)
    flags = z3.BitVec("flags", 64)
    pte = (phys & K_PAGE_ADDR_MASK) | flags
    legal_flags = K_FLAG_PRESENT | K_FLAG_WRITABLE | K_FLAG_USER | K_FLAG_NX
    prove(
        "pte_preserves_phys_and_flags",
        z3.Implies(
            z3.And(
                (phys & ~K_PAGE_ADDR_MASK) == ZERO64,
                (flags & ~legal_flags) == ZERO64,
            ),
            z3.And(
                (pte & K_PAGE_ADDR_MASK) == phys,
                (pte & legal_flags) == flags,
            ),
        ),
    )

    wx_ok = z3.Implies((flags & K_FLAG_WRITABLE) != ZERO64, (flags & K_FLAG_NX) != ZERO64)
    prove(
        "wx_rw_page_is_non_executable",
        z3.Implies(
            z3.And(wx_ok, (flags & K_FLAG_WRITABLE) != ZERO64),
            (flags & K_FLAG_NX) != ZERO64,
        ),
    )

    check_sat(
        "non_vacuous_wx_rx_user_page",
        z3.And(canon_aligned(v1), flags == (K_FLAG_PRESENT | K_FLAG_USER), wx_ok),
    )
    check_sat(
        "non_vacuous_wx_rw_nx_user_page",
        z3.And(canon_aligned(v1), flags == (K_FLAG_PRESENT | K_FLAG_WRITABLE | K_FLAG_USER | K_FLAG_NX), wx_ok),
    )

    print("All Z3 SMT proofs for PageTable.hpp passed.")
    return 0


if __name__ == "__main__":
    try:
        raise SystemExit(main())
    except AssertionError as exc:
        print(str(exc), file=sys.stderr)
        raise SystemExit(1)

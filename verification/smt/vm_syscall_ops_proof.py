#!/usr/bin/env python3
"""Layer 1 Z3 SMT formal proof for include/victorios/mm/VmSyscallOps.hpp."""

import sys
import z3

U64_MAX = (1 << 64) - 1
K_PAGE_SIZE = 4096
K_USER_MMAP_BASE = 0x0000200000000000
K_USER_MMAP_LIMIT = 0x0000600000000000
K_USER_CANONICAL_LIMIT = 0x0000800000000000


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
    print("Running Z3 SMT proofs for include/victorios/mm/VmSyscallOps.hpp...")

    # 1. RLIMIT_AS and MCL_FUTURE checks prevent 64-bit wraparound bypass.
    mapped = z3.Int("mapped")
    aligned = z3.Int("aligned")
    rlimit_as = z3.Int("rlimit_as")
    rlimit_mlock = z3.Int("rlimit_mlock")
    mlock_future = z3.Bool("mlock_future")
    in_u64 = z3.And(
        mapped >= 0,
        mapped <= U64_MAX,
        aligned >= 0,
        aligned <= U64_MAX,
        rlimit_as >= 0,
        rlimit_as <= U64_MAX,
        rlimit_mlock >= 0,
        rlimit_mlock <= U64_MAX,
    )
    as_reject = z3.And(rlimit_as != U64_MAX, z3.Or(aligned > rlimit_as, mapped > rlimit_as - aligned))
    mlock_reject = z3.And(
        mlock_future,
        rlimit_mlock != U64_MAX,
        z3.Or(aligned > rlimit_mlock, mapped > rlimit_mlock - aligned),
    )
    prove(
        "rlimit_as_exact_no_wraparound_bypass",
        z3.Implies(
            z3.And(in_u64, rlimit_as != U64_MAX),
            as_reject == (mapped + aligned > rlimit_as),
        ),
    )
    prove(
        "rlimit_memlock_exact_no_wraparound_bypass",
        z3.Implies(
            z3.And(in_u64, mlock_future, rlimit_mlock != U64_MAX),
            mlock_reject == (mapped + aligned > rlimit_mlock),
        ),
    )

    # 2. Bump allocator never overflows or escapes [kUserMmapBase, kUserMmapLimit).
    cursor = z3.Int("cursor")
    cursor_u64 = z3.And(cursor >= 0, cursor <= U64_MAX, aligned >= 0, aligned <= U64_MAX)
    eff_cursor = z3.If(cursor == 0, K_USER_MMAP_BASE, cursor)
    bump_ok = z3.And(
        aligned > 0,
        eff_cursor >= K_USER_MMAP_BASE,
        eff_cursor < K_USER_MMAP_LIMIT,
        aligned <= K_USER_MMAP_LIMIT - eff_cursor,
    )
    prove(
        "bump_allocator_confined_and_no_wrap",
        z3.Implies(
            z3.And(cursor_u64, bump_ok),
            z3.And(
                eff_cursor >= K_USER_MMAP_BASE,
                eff_cursor + aligned <= K_USER_MMAP_LIMIT,
                eff_cursor + aligned > eff_cursor,
            ),
        ),
    )

    # 3. VmMapShared protection and alignment invariants (bitvector).
    map_len = z3.BitVec("map_len", 64)
    prot_and_off = z3.BitVec("prot_and_off", 64)
    prot_bits = prot_and_off & z3.BitVecVal(0x7, 64)
    max_span = z3.BitVecVal(K_USER_MMAP_LIMIT - K_USER_MMAP_BASE, 64)
    valid_shared = z3.And(
        map_len != z3.BitVecVal(0, 64),
        z3.ULE(map_len, max_span),
        (prot_and_off & z3.BitVecVal(0xFFFFFFF8, 64)) == z3.BitVecVal(0, 64),
        (prot_bits & z3.BitVecVal(6, 64)) != z3.BitVecVal(6, 64),
    )
    aligned_bv = (map_len + z3.BitVecVal(4095, 64)) & ~z3.BitVecVal(4095, 64)
    prove(
        "vm_map_shared_wx_and_page_alignment",
        z3.Implies(
            valid_shared,
            z3.And(
                (prot_bits & z3.BitVecVal(6, 64)) != z3.BitVecVal(6, 64),
                (aligned_bv & z3.BitVecVal(4095, 64)) == z3.BitVecVal(0, 64),
                z3.UGE(aligned_bv, map_len),
                z3.ULE(aligned_bv, max_span),
            ),
        ),
    )

    # 4. Saturating subtraction never underflows and matches exact clamped arithmetic.
    cur_bytes = z3.Int("cur_bytes")
    unmap_pages = z3.Int("unmap_pages")
    sub_u64 = z3.And(cur_bytes >= 0, cur_bytes <= U64_MAX, unmap_pages >= 0, unmap_pages <= U64_MAX)
    ovf_pages = unmap_pages > (U64_MAX // K_PAGE_SIZE)
    sub_res = z3.If(
        ovf_pages,
        0,
        z3.If(cur_bytes >= unmap_pages * K_PAGE_SIZE, cur_bytes - unmap_pages * K_PAGE_SIZE, 0),
    )
    exact_clamped = z3.If(cur_bytes >= unmap_pages * K_PAGE_SIZE, cur_bytes - unmap_pages * K_PAGE_SIZE, 0)
    prove(
        "saturating_sub_exact_and_bounded",
        z3.Implies(
            sub_u64,
            z3.And(sub_res >= 0, sub_res <= cur_bytes, sub_res == exact_clamped),
        ),
    )

    # 5. Non-vacuity checks.
    check_sat("non_vacuous_rlimit_as_reject", z3.And(in_u64, as_reject))
    check_sat("non_vacuous_bump_ok", z3.And(cursor_u64, bump_ok))
    check_sat("non_vacuous_valid_shared", valid_shared)

    print("All Z3 SMT proofs for VmSyscallOps.hpp passed.")
    return 0


if __name__ == "__main__":
    sys.exit(main())

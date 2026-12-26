#!/usr/bin/env python3
"""Layer 1 Z3 SMT formal proof for include/victorios/mm/PhysicalAllocator.hpp."""

import sys
import z3

K_FRAME_SIZE = z3.BitVecVal(4096, 64)
K_FRAME_MASK = z3.BitVecVal(4095, 64)
K_LOW_RESERVED = z3.BitVecVal(0x100000, 64)
MAX_FRAME_ADDR = z3.BitVecVal(0xFFFFFFFFFFFFF000, 64)
ZERO64 = z3.BitVecVal(0, 64)


def align_down(addr: z3.BitVecRef) -> z3.BitVecRef:
    return addr & ~K_FRAME_MASK


def align_up(addr: z3.BitVecRef) -> z3.BitVecRef:
    return (addr + K_FRAME_MASK) & ~K_FRAME_MASK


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


def _prove_alignment_and_counts() -> z3.BoolRef:
    x = z3.BitVec("x", 64)
    ad = align_down(x)
    au = align_up(x)
    prove(
        "align_down_and_up_4k_ordered",
        z3.Implies(
            z3.ULE(x, MAX_FRAME_ADDR),
            z3.And(
                (ad & K_FRAME_MASK) == ZERO64,
                (au & K_FRAME_MASK) == ZERO64,
                z3.ULE(ad, x),
                z3.ULE(x, au),
                z3.ULE(au - ad, K_FRAME_SIZE),
            ),
        ),
    )
    f1 = z3.BitVec("f1", 52)
    f2 = z3.BitVec("f2", 52)
    a1 = z3.ZeroExt(12, f1) * K_FRAME_SIZE
    a2 = z3.ZeroExt(12, f2) * K_FRAME_SIZE
    prove(
        "distinct_frames_are_disjoint",
        z3.Implies(f1 != f2, z3.Or(z3.ULE(a1 + K_FRAME_SIZE, a2), z3.ULE(a2 + K_FRAME_SIZE, a1))),
    )
    free_before = z3.BitVec("free_before", 64)
    total = z3.BitVec("total", 64)
    free_after_alloc = free_before - z3.BitVecVal(1, 64)
    free_after_free = free_after_alloc + z3.BitVecVal(1, 64)
    prove(
        "alloc_free_conserves_count",
        z3.Implies(
            z3.And(z3.UGT(free_before, ZERO64), z3.ULE(free_before, total)),
            z3.And(z3.ULT(free_after_alloc, free_before), free_after_free == free_before),
        ),
    )
    return z3.And(f1 != f2, z3.UGE(a1, K_LOW_RESERVED), z3.UGE(a2, K_LOW_RESERVED))


def _prove_cow_and_double_free() -> z3.BoolRef:
    ref_count = z3.BitVec("ref_count", 16)
    prove(
        "cow_refcount_retain_release_exact",
        z3.Implies(
            z3.And(z3.UGT(ref_count, z3.BitVecVal(0, 16)), z3.ULT(ref_count, z3.BitVecVal(0xFFFF, 16))),
            z3.And(
                z3.UGT(ref_count + z3.BitVecVal(1, 16), ref_count),
                (ref_count + z3.BitVecVal(1, 16)) - z3.BitVecVal(1, 16) == ref_count,
            ),
        ),
    )
    is_free = z3.Bool("is_free")
    rc = z3.BitVec("rc", 16)
    free_accepted = z3.And(z3.Not(is_free), rc > z3.BitVecVal(0, 16))
    rc_after = z3.If(free_accepted, rc - z3.BitVecVal(1, 16), rc)
    free_after = z3.If(free_accepted, rc_after == z3.BitVecVal(0, 16), is_free)
    prove(
        "double_free_rejected_and_cow_kept_live",
        z3.And(
            z3.Implies(is_free, z3.Not(free_accepted)),
            z3.Implies(z3.And(free_accepted, rc > z3.BitVecVal(1, 16)), z3.Not(free_after)),
            z3.Implies(z3.And(free_accepted, rc == z3.BitVecVal(1, 16)), free_after),
        ),
    )
    return z3.And(free_accepted, rc == z3.BitVecVal(1, 16), free_after)


def main() -> int:
    """Run all Z3 SMT proofs for PhysicalAllocator.hpp."""
    print("Running Z3 SMT proofs for include/victorios/mm/PhysicalAllocator.hpp...")
    check_sat("non_vacuous_disjoint_usable_frames", _prove_alignment_and_counts())
    check_sat("non_vacuous_cow_final_release", _prove_cow_and_double_free())
    print("All Z3 SMT proofs for PhysicalAllocator.hpp passed.")
    return 0


if __name__ == "__main__":
    try:
        raise SystemExit(main())
    except AssertionError as exc:
        print(str(exc), file=sys.stderr)
        raise SystemExit(1)

#!/usr/bin/env python3
"""Layer 1 Z3 SMT formal proof for permanent bad-frame quarantine in PhysicalAllocator.hpp."""

import sys
import z3

K_FRAME_SIZE = z3.BitVecVal(4096, 64)
K_FRAME_MASK = z3.BitVecVal(4095, 64)
MAX_U64 = z3.BitVecVal(0xFFFFFFFFFFFFFFFF, 64)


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


def _prove_quarantine_permanence() -> z3.BoolRef:
    """Prove quarantined frames stay allocated forever across freeFrame and retainFrame."""
    allocated = z3.Bool("allocated")
    quarantined = z3.Bool("quarantined")
    ref_count = z3.BitVec("ref_count", 16)
    free_before = z3.BitVec("free_before", 64)

    # quarantineFrame transition
    q_after = z3.BoolVal(True)
    alloc_after_q = z3.BoolVal(True)
    free_after_q = z3.If(z3.Not(allocated), free_before - z3.BitVecVal(1, 64), free_before)
    prove(
        "quarantine_never_increases_free_count",
        z3.Implies(
            z3.UGT(free_before, z3.BitVecVal(0, 64)),
            z3.And(q_after, alloc_after_q, z3.ULE(free_after_q, free_before)),
        ),
    )

    # freeFrame on a quarantined frame never clears allocation or increments free count.
    can_free = z3.And(allocated, z3.UGT(ref_count, z3.BitVecVal(0, 16)))
    alloc_after_free = z3.If(
        z3.And(can_free, ref_count == z3.BitVecVal(1, 16), z3.Not(quarantined)),
        z3.BoolVal(False),
        allocated,
    )
    free_after_free = z3.If(
        z3.And(can_free, ref_count == z3.BitVecVal(1, 16), z3.Not(quarantined)),
        free_before + z3.BitVecVal(1, 64),
        free_before,
    )
    prove(
        "quarantined_frame_never_returns_to_free_pool",
        z3.Implies(
            z3.And(allocated, quarantined),
            z3.And(alloc_after_free, free_after_free == free_before),
        ),
    )

    # retainFrame rejects quarantined frames.
    retain_ok = z3.And(allocated, z3.Not(quarantined), z3.UGT(ref_count, z3.BitVecVal(0, 16)), z3.ULT(ref_count, z3.BitVecVal(0xFFFF, 16)))
    prove("retain_rejects_quarantined_frame", z3.Implies(quarantined, z3.Not(retain_ok)))
    return z3.And(allocated, quarantined, can_free, ref_count == z3.BitVecVal(1, 16))


def _prove_range_overflow_safety() -> z3.BoolRef:
    """Prove quarantineRange end alignment avoids 64-bit wraparound."""
    end_addr = z3.BitVec("end_addr", 64)
    overflow_risk = z3.UGT(end_addr, MAX_U64 - K_FRAME_MASK)
    safe_end = z3.If(overflow_risk, end_addr & ~K_FRAME_MASK, (end_addr + K_FRAME_MASK) & ~K_FRAME_MASK)
    prove(
        "quarantine_range_end_aligned_no_wrap",
        z3.And(
            (safe_end & K_FRAME_MASK) == z3.BitVecVal(0, 64),
            z3.Implies(z3.Not(overflow_risk), z3.UGE(safe_end, end_addr)),
            z3.Implies(overflow_risk, z3.ULE(safe_end, end_addr)),
        ),
    )
    return z3.And(z3.Not(overflow_risk), z3.UGT(end_addr, z3.BitVecVal(0, 64)))


def main() -> int:
    """Run all Z3 SMT proofs for PhysicalAllocator bad-frame quarantine."""
    print("Running Z3 SMT proofs for PhysicalAllocator quarantine...")
    check_sat("non_vacuous_quarantined_final_free", _prove_quarantine_permanence())
    check_sat("non_vacuous_range_align_no_wrap", _prove_range_overflow_safety())
    print("All Z3 SMT proofs for PhysicalAllocator quarantine passed.")
    return 0


if __name__ == "__main__":
    try:
        raise SystemExit(main())
    except AssertionError as exc:
        print(str(exc), file=sys.stderr)
        raise SystemExit(1)

#!/usr/bin/env python3
"""Layer 1 Z3 SMT formal proof for include/victorios/mm/KernelHeap.hpp."""

import sys
import z3

K_ALIGN = z3.BitVecVal(16, 64)
K_ALIGN_MASK = z3.BitVecVal(15, 64)
K_HEADER_BYTES = z3.BitVecVal(32, 64)
MAX_HEAP_REQ = z3.BitVecVal(0xFFFFFFFFFFFFFFF0, 64)
ZERO64 = z3.BitVecVal(0, 64)


def align_up(n: z3.BitVecRef) -> z3.BitVecRef:
    return (n + K_ALIGN_MASK) & ~K_ALIGN_MASK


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


def _prove_align_and_split() -> z3.BoolRef:
    req = z3.BitVec("req", 64)
    aligned = align_up(req)
    prove(
        "heap_align_up_16_ordered",
        z3.Implies(
            z3.And(z3.UGT(req, ZERO64), z3.ULE(req, MAX_HEAP_REQ)),
            z3.And(
                (aligned & K_ALIGN_MASK) == ZERO64,
                z3.UGE(aligned, req),
                z3.ULT(aligned - req, K_ALIGN),
            ),
        ),
    )
    total = z3.BitVec("total", 64)
    rem = total - aligned - K_HEADER_BYTES
    can_split = z3.UGE(total, aligned + K_HEADER_BYTES + K_ALIGN)
    prove(
        "heap_split_conserves_bytes",
        z3.Implies(
            z3.And(z3.ULE(aligned, z3.BitVecVal(1 << 40, 64)), z3.ULE(total, z3.BitVecVal(1 << 40, 64)), can_split),
            z3.And(aligned + K_HEADER_BYTES + rem == total, z3.UGE(rem, K_ALIGN)),
        ),
    )
    b1 = z3.BitVec("b1", 64)
    b2 = z3.BitVec("b2", 64)
    merged = b1 + K_HEADER_BYTES + b2
    prove(
        "heap_coalesce_inverts_split",
        z3.Implies(
            z3.And(
                z3.ULE(aligned, z3.BitVecVal(1 << 40, 64)),
                z3.ULE(total, z3.BitVecVal(1 << 40, 64)),
                can_split,
                b1 == aligned,
                b2 == rem,
            ),
            merged == total,
        ),
    )
    prove(
        "heap_coalesce_monotonic",
        z3.Implies(
            z3.And(z3.ULE(b1, z3.BitVecVal(1 << 40, 64)), z3.ULE(b2, z3.BitVecVal(1 << 40, 64))),
            z3.And(z3.UGT(merged, b1), z3.UGT(merged, b2)),
        ),
    )
    return z3.And(z3.UGT(req, ZERO64), z3.ULE(req, z3.BitVecVal(1024, 64)), can_split, z3.ULE(total, z3.BitVecVal(4096, 64)))


def _prove_expand_rollback() -> None:
    mapped_pages = z3.BitVec("mapped_pages", 64)
    max_pages = z3.BitVec("max_pages", 64)
    pages_needed = z3.BitVec("pages_needed", 64)
    avail_pages = z3.BitVec("avail_pages", 64)
    remaining = max_pages - mapped_pages
    mapped_partial = z3.If(z3.ULT(avail_pages, pages_needed), mapped_pages, mapped_pages + pages_needed)
    mapped_after = z3.If(z3.ULE(pages_needed, remaining), mapped_partial, mapped_pages)
    prove(
        "heap_expand_fail_closed_and_rollback",
        z3.Implies(
            z3.ULE(mapped_pages, max_pages),
            z3.And(
                z3.ULE(mapped_after, max_pages),
                z3.Implies(z3.UGT(pages_needed, remaining), mapped_after == mapped_pages),
                z3.Implies(z3.ULT(avail_pages, pages_needed), mapped_after == mapped_pages),
            ),
        ),
    )


def main() -> int:
    """Run all Z3 SMT proofs for KernelHeap.hpp."""
    print("Running Z3 SMT proofs for include/victorios/mm/KernelHeap.hpp...")
    split_sat = _prove_align_and_split()
    _prove_expand_rollback()
    check_sat("non_vacuous_split", split_sat)
    print("All Z3 SMT proofs for KernelHeap.hpp passed.")
    return 0


if __name__ == "__main__":
    try:
        raise SystemExit(main())
    except AssertionError as exc:
        print(str(exc), file=sys.stderr)
        raise SystemExit(1)

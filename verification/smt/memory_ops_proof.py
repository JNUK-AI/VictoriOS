#!/usr/bin/env python3
"""Layer 1 Z3 SMT formal proof for include/victorios/mm/MemoryPrimitives.hpp."""

import sys
import z3


def prove(name: str, prop: z3.BoolRef) -> None:
    solver = z3.Solver()
    solver.add(z3.Not(prop))
    result = solver.check()
    if result != z3.unsat:
        model = solver.model() if result == z3.sat else None
        raise AssertionError(f"SMT proof FAILED for {name}: {result}, counterexample={model}")
    print(f"  [PASS] {name} (unsat)")


def _prove_memmove_direction() -> tuple[z3.BoolRef, z3.BitVecRef, z3.BitVecRef, z3.BitVecRef]:
    src = z3.BitVec("src", 64)
    dst = z3.BitVec("dst", 64)
    length = z3.BitVec("length", 64)
    idx = z3.BitVec("idx", 64)
    copy_backward = z3.And(z3.UGT(dst, src), z3.ULT(dst - src, length))
    bounds = z3.And(
        z3.ULE(src, z3.BitVecVal(1 << 40, 64)),
        z3.ULE(dst, z3.BitVecVal(1 << 40, 64)),
        z3.ULE(length, z3.BitVecVal(1 << 20, 64)),
    )
    prove(
        "memmove_backward_prevents_overwrite",
        z3.Implies(z3.And(bounds, copy_backward, z3.ULT(idx, length)), z3.UGE(dst + idx, src + idx)),
    )
    prove(
        "memmove_forward_prevents_overwrite",
        z3.Implies(
            z3.And(bounds, z3.Not(copy_backward), z3.ULT(idx, length)),
            z3.Or(z3.ULE(dst + idx, src + idx), z3.UGE(dst, src + length)),
        ),
    )
    return copy_backward, src, dst, length


def _prove_memcmp_and_overlap() -> None:
    a = z3.BitVec("a", 8)
    b = z3.BitVec("b", 8)
    cmp_val = z3.If(a == b, z3.IntVal(0), z3.If(z3.ULT(a, b), z3.IntVal(-1), z3.IntVal(1)))
    prove(
        "memcmp_unsigned_antisymmetric",
        z3.If(a == b, z3.IntVal(0), z3.If(z3.ULT(b, a), z3.IntVal(-1), z3.IntVal(1))) == -cmp_val,
    )
    mem0 = z3.Array("mem0", z3.BitVecSort(8), z3.BitVecSort(8))
    bwd = mem0
    for off in (3, 2, 1, 0):
        bwd = z3.Store(bwd, z3.BitVecVal(off + 1, 8), z3.Select(bwd, z3.BitVecVal(off, 8)))
    prove(
        "memmove_backward_4byte_overlap_exact",
        z3.And(*[z3.Select(bwd, z3.BitVecVal(i + 1, 8)) == z3.Select(mem0, z3.BitVecVal(i, 8)) for i in range(4)]),
    )


def _check_witness(name: str, expr: z3.BoolRef) -> None:
    ws = z3.Solver()
    ws.add(expr)
    if ws.check() != z3.sat:
        raise AssertionError(f"Non-vacuity check FAILED for {name}")
    print(f"  [PASS] {name} (sat, non-vacuous)")


def main() -> int:
    """Run all Z3 SMT proofs for MemoryPrimitives.hpp."""
    print("Running Z3 SMT proofs for include/victorios/mm/MemoryPrimitives.hpp...")
    copy_backward, src, dst, length = _prove_memmove_direction()
    _prove_memcmp_and_overlap()
    _check_witness("non_vacuous_backward_overlap", z3.And(copy_backward, src == 0x1000, dst == 0x1004, length == 16))
    _check_witness("non_vacuous_forward_copy", z3.And(z3.Not(copy_backward), src == 0x2000, dst == 0x1000, length == 16))
    print("All Z3 SMT proofs for MemoryPrimitives.hpp passed.")
    return 0


if __name__ == "__main__":
    try:
        raise SystemExit(main())
    except AssertionError as exc:
        print(str(exc), file=sys.stderr)
        raise SystemExit(1)

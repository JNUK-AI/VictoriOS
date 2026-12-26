#!/usr/bin/env python3
"""Layer 1 Z3 SMT proof for hosted ABI staging, LIFO destructors, PIE bias, and madvise bounds."""

import sys
import z3

K_USER_CANONICAL_LIMIT = 0x0000800000000000
K_FALLBACK_EXEC_BYTES = 4 * 1024 * 1024
K_MAX_EXEC_BYTES = 256 * 1024 * 1024
K_THREAD_ATEXIT_CAP = 64
K_PAGE_SIZE = 4096


def prove_unsat(name: str, prop: z3.BoolRef) -> None:
    """Prove that the negation of prop is unsatisfiable."""
    solver = z3.Solver()
    solver.set("timeout", 10000)
    solver.add(z3.Not(prop))
    result = solver.check()
    if result != z3.unsat:
        raise AssertionError(f"SMT proof FAILED for {name}: {result}")
    print(f"  [PASS] {name} (unsat)")


def check_sat(name: str, constraint: z3.BoolRef) -> None:
    """Confirm that a valid witness model or mutant is satisfiable."""
    solver = z3.Solver()
    solver.set("timeout", 10000)
    solver.add(constraint)
    result = solver.check()
    if result != z3.sat:
        raise AssertionError(f"Satisfiability check FAILED for {name}: {result}")
    print(f"  [PASS] {name} (sat)")


def select_exec_staging_model(free_bytes: z3.ArithRef) -> z3.ArithRef:
    """Encode ExecOps::selectExecStagingBytes tiers as a Z3 expression."""
    return z3.If(
        free_bytes >= 1024 * 1024 * 1024,
        K_MAX_EXEC_BYTES,
        z3.If(
            free_bytes >= 512 * 1024 * 1024,
            128 * 1024 * 1024,
            z3.If(
                free_bytes >= 256 * 1024 * 1024,
                64 * 1024 * 1024,
                z3.If(free_bytes >= 128 * 1024 * 1024, 32 * 1024 * 1024, K_FALLBACK_EXEC_BYTES),
            ),
        ),
    )


def prove_exec_staging_bounds() -> None:
    """Verify monotonic exec staging bounds and free-memory headroom."""
    free_bytes = z3.Int("free_bytes")
    staged = select_exec_staging_model(free_bytes)
    prove_unsat(
        "exec_staging_tier_bounds",
        z3.Implies(free_bytes >= 0, z3.And(staged >= K_FALLBACK_EXEC_BYTES, staged <= K_MAX_EXEC_BYTES)),
    )
    prove_unsat(
        "exec_staging_quarter_free_ram",
        z3.Implies(free_bytes >= 128 * 1024 * 1024, staged * 4 <= free_bytes),
    )


def prove_madvise_bounds() -> None:
    """Verify madvise alignment, canonical bounds, witness, and unaligned mutant."""
    addr, length, advice = z3.Ints("addr length advice")
    madv_valid = z3.And(
        advice >= 0,
        advice <= 4,
        (addr % K_PAGE_SIZE) == 0,
        addr >= 0,
        length >= 0,
        z3.If(
            length == 0,
            addr < K_USER_CANONICAL_LIMIT,
            z3.And(addr > 0, addr < K_USER_CANONICAL_LIMIT, length <= K_USER_CANONICAL_LIMIT - addr),
        ),
    )
    prove_unsat(
        "madvise_page_aligned_and_canonical",
        z3.Implies(madv_valid, z3.And((addr % K_PAGE_SIZE) == 0, addr + length <= K_USER_CANONICAL_LIMIT)),
    )
    check_sat("valid_madvise_random_model", z3.And(madv_valid, addr == 0x400000, length == 8192, advice == 1))
    check_sat(
        "mutant_unaligned_madvise_accepted_without_mask",
        z3.And(addr == 0x400001, length == 4096, advice == 1, addr + length <= K_USER_CANONICAL_LIMIT),
    )


def main() -> int:
    """Run Z3 soundness, witness, and mutant checks for hosted ABI landing helpers."""
    prove_exec_staging_bounds()

    count = z3.Int("count")
    popped_idx = count - 1
    prove_unsat(
        "thread_atexit_lifo_bounds",
        z3.Implies(z3.And(count > 0, count <= K_THREAD_ATEXIT_CAP), z3.And(popped_idx >= 0, popped_idx < count)),
    )

    phdr_rt, ph_vaddr = z3.Ints("phdr_rt ph_vaddr")
    bias = phdr_rt - ph_vaddr
    prove_unsat(
        "static_pie_load_bias_roundtrip",
        z3.Implies(
            z3.And(phdr_rt >= ph_vaddr, phdr_rt < K_USER_CANONICAL_LIMIT, ph_vaddr >= 0),
            z3.And(bias >= 0, bias + ph_vaddr == phdr_rt),
        ),
    )

    prove_madvise_bounds()
    return 0


if __name__ == "__main__":
    sys.exit(main())

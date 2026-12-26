#!/usr/bin/env python3
"""Layer 1 Z3 SMT formal proof for include/victorios/abi/Syscall.hpp."""

import sys
import z3

K_USER_CANONICAL_LIMIT = z3.BitVecVal(0x0000800000000000, 64)
K_MAX_DEBUG_WRITE_BYTES = z3.BitVecVal(4096, 64)
ZERO64 = z3.BitVecVal(0, 64)


def is_canonical_user_address(addr: z3.BitVecRef) -> z3.BoolRef:
    return z3.And(addr != ZERO64, z3.ULT(addr, K_USER_CANONICAL_LIMIT))


def is_valid_user_range(
    base: z3.BitVecRef, length: z3.BitVecRef, max_bytes: z3.BitVecRef
) -> z3.BoolRef:
    return z3.And(
        base != ZERO64,
        length != ZERO64,
        z3.ULE(length, max_bytes),
        z3.ULT(base, K_USER_CANONICAL_LIMIT),
        z3.ULE(length, K_USER_CANONICAL_LIMIT - base),
    )


def encode_star_msr(kernel_cs: z3.BitVecRef, sysret_base: z3.BitVecRef) -> z3.BitVecRef:
    return (z3.ZeroExt(48, sysret_base) << 48) | (z3.ZeroExt(48, kernel_cs) << 32)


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


def _prove_ranges() -> tuple[z3.BoolRef, z3.BoolRef]:
    addr = z3.BitVec("addr", 64)
    prove(
        "canonical_user_address_exact",
        is_canonical_user_address(addr)
        == z3.And(addr != ZERO64, z3.ULE(addr, z3.BitVecVal(0x00007FFFFFFFFFFF, 64))),
    )
    base = z3.BitVec("base", 64)
    length = z3.BitVec("length", 64)
    max_bytes = z3.BitVec("max_bytes", 64)
    valid_range = is_valid_user_range(base, length, max_bytes)
    prove(
        "valid_user_range_no_wrap_and_bounded",
        z3.Implies(
            valid_range,
            z3.And(
                base != ZERO64,
                length != ZERO64,
                z3.ULE(length, max_bytes),
                z3.UGE(base + length, base),
                z3.ULE(base + length, K_USER_CANONICAL_LIMIT),
            ),
        ),
    )
    valid_dbg = is_valid_user_range(base, length, K_MAX_DEBUG_WRITE_BYTES)
    prove("valid_user_buffer_bounded_by_4096", z3.Implies(valid_dbg, z3.ULE(length, K_MAX_DEBUG_WRITE_BYTES)))
    return valid_dbg, z3.And(z3.UGE(base, K_USER_CANONICAL_LIMIT), z3.Not(valid_range))


def _prove_msrs_and_flags() -> None:
    kernel_cs = z3.BitVec("kernel_cs", 16)
    sysret_base = z3.BitVec("sysret_base", 16)
    star = encode_star_msr(kernel_cs, sysret_base)
    prove(
        "encode_star_msr_bitfields",
        z3.And(
            z3.Extract(31, 0, star) == z3.BitVecVal(0, 32),
            z3.Extract(47, 32, star) == kernel_cs,
            z3.Extract(63, 48, star) == sysret_base,
        ),
    )
    k_fmask = z3.BitVecVal(0x0000000000047700, 64)
    k_user_rflags_mask = z3.BitVecVal(0x0000000000200CD5, 64)
    k_priv_trap_bits = z3.BitVecVal(0x0000000000047700, 64)
    k_forbidden_user_bits = z3.BitVecVal(0x0000000000077100, 64)
    raw_flags = z3.BitVec("raw_flags", 64)
    prove("fmask_clears_privileged_and_trap_flags", (k_fmask & k_priv_trap_bits) == k_priv_trap_bits)
    prove("user_rflags_mask_strips_trap_and_privileged_bits", ((raw_flags & k_user_rflags_mask) & k_forbidden_user_bits) == ZERO64)


def main() -> int:
    """Run all Z3 SMT proofs for Syscall.hpp."""
    print("Running Z3 SMT proofs for include/victorios/abi/Syscall.hpp...")
    valid_dbg, rejected_kern = _prove_ranges()
    _prove_msrs_and_flags()
    check_sat("non_vacuous_valid_user_buffer", valid_dbg)
    check_sat("non_vacuous_rejected_kernel_buffer", rejected_kern)
    print("All Z3 SMT proofs for Syscall.hpp passed.")
    return 0


if __name__ == "__main__":
    try:
        raise SystemExit(main())
    except AssertionError as exc:
        print(str(exc), file=sys.stderr)
        raise SystemExit(1)

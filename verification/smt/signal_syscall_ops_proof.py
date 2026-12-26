#!/usr/bin/env python3
"""Layer 1 Z3 SMT formal proof for include/victorios/sys/SignalSyscallOps.hpp."""

import sys
import z3

U64_MAX = (1 << 64) - 1
K_MAX_SIG = 64
K_USER_CANONICAL_LIMIT = 0x0000800000000000
K_MIN_ALT_STACK = 2048
K_USER_RFLAGS_MASK = 0x0000000000200CD5
K_USER_RFLAGS_FORCED = 0x0000000000000202
K_FORBIDDEN_RFLAGS = 0x0000000000077100
K_SIGKILL_BIT = 1 << 8
K_SIGSTOP_BIT = 1 << 18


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


def _prove_signal_number_and_masks() -> z3.BoolRef:
    # 1. 64-bit signal number validation prevents high-32-bit truncation aliasing.
    raw_sig = z3.BitVec("raw_sig", 64)
    sig_ok = z3.ULE(raw_sig, z3.BitVecVal(K_MAX_SIG, 64))
    high32 = z3.Extract(63, 32, raw_sig)
    low32 = z3.Extract(31, 0, raw_sig)
    prove("signal_number_rejects_high32_alias", z3.Implies(high32 != z3.BitVecVal(0, 32), z3.Not(sig_ok)))
    prove("signal_number_exact_when_accepted", z3.Implies(sig_ok, z3.ZeroExt(32, low32) == raw_sig))

    # 2. Sanitised signal mask never blocks SIGKILL or SIGSTOP.
    raw_mask = z3.BitVec("raw_mask", 64)
    uncatchable = z3.BitVecVal(K_SIGKILL_BIT | K_SIGSTOP_BIT, 64)
    clean_mask = raw_mask & ~uncatchable
    prove("sanitise_mask_never_blocks_kill_or_stop", (clean_mask & uncatchable) == z3.BitVecVal(0, 64))

    # 3. SigReturn RFLAGS sanitisation strips forbidden bits and enforces IF + bit 1.
    raw_rflags = z3.BitVec("raw_rflags", 64)
    clean_rflags = (raw_rflags & z3.BitVecVal(K_USER_RFLAGS_MASK, 64)) | z3.BitVecVal(K_USER_RFLAGS_FORCED, 64)
    prove(
        "sigreturn_rflags_strips_privileged_and_enforces_if",
        z3.And(
            (clean_rflags & z3.BitVecVal(K_FORBIDDEN_RFLAGS, 64)) == z3.BitVecVal(0, 64),
            (clean_rflags & z3.BitVecVal(K_USER_RFLAGS_FORCED, 64)) == z3.BitVecVal(K_USER_RFLAGS_FORCED, 64),
        ),
    )
    return z3.And(high32 != z3.BitVecVal(0, 32), low32 == z3.BitVecVal(9, 32), z3.Not(sig_ok))


def _prove_alt_stack() -> tuple[z3.BoolRef, z3.BoolRef]:
    # 4. Alternate signal stack range never overflows or enters kernel address space.
    sp = z3.Int("sp")
    sz = z3.Int("sz")
    alt_u64 = z3.And(sp >= 0, sp <= U64_MAX, sz >= 0, sz <= U64_MAX)
    alt_ok = z3.And(sz >= K_MIN_ALT_STACK, sp > 0, sp < K_USER_CANONICAL_LIMIT, sz <= K_USER_CANONICAL_LIMIT - sp)
    prove(
        "alt_stack_range_canonical_and_no_wrap",
        z3.Implies(z3.And(alt_u64, alt_ok), z3.And(sp > 0, sp + sz <= K_USER_CANONICAL_LIMIT, sp + sz > sp)),
    )
    return (
        z3.And(alt_u64, alt_ok),
        z3.And(alt_u64, sp > 0, sp < K_USER_CANONICAL_LIMIT, sz >= K_MIN_ALT_STACK, z3.Not(alt_ok)),
    )


def main() -> int:
    """Run all Z3 SMT proofs for SignalSyscallOps.hpp."""
    print("Running Z3 SMT proofs for include/victorios/sys/SignalSyscallOps.hpp...")
    alias_sat = _prove_signal_number_and_masks()
    alt_ok_sat, alt_wrap_sat = _prove_alt_stack()
    check_sat("non_vacuous_high32_sig_alias_rejected", alias_sat)
    check_sat("non_vacuous_alt_stack_accepted", alt_ok_sat)
    check_sat("non_vacuous_alt_stack_wrap_rejected", alt_wrap_sat)
    print("All Z3 SMT proofs for SignalSyscallOps.hpp passed.")
    return 0


if __name__ == "__main__":
    sys.exit(main())

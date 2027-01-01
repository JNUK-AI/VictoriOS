#!/usr/bin/env python3
"""Layer 1 Z3 SMT formal proof for include/victorios/ipc/SyscallOps.hpp."""

import sys
import z3

K_CNODE_SLOTS = z3.BitVecVal(216, 64)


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


def _prove_cap_slot_and_packing() -> tuple[z3.BoolRef, z3.BoolRef]:
    # 1. 64-bit capability slot check prevents 64->32 truncation aliasing.
    slot = z3.BitVec("slot", 64)
    slot_ok = z3.ULT(slot, K_CNODE_SLOTS)
    low32 = z3.Extract(31, 0, slot)
    high32 = z3.Extract(63, 32, slot)
    prove("cap_slot_rejects_high32_alias", z3.Implies(high32 != z3.BitVecVal(0, 32), z3.Not(slot_ok)))
    prove("cap_slot_exact_when_accepted", z3.Implies(slot_ok, z3.ZeroExt(32, low32) == slot))

    # 3. Fast IPC reply-recv 32-bit packing preserves both halves cleanly.
    badge = z3.BitVec("badge", 64)
    label = z3.BitVec("label", 64)
    packed = (badge << 32) | (label & z3.BitVecVal(0xFFFFFFFF, 64))
    prove(
        "fast_ipc_packing_preserves_halves",
        z3.And(
            z3.Extract(63, 32, packed) == z3.Extract(31, 0, badge),
            z3.Extract(31, 0, packed) == z3.Extract(31, 0, label),
        ),
    )
    # 4. 32-bit badge ceiling prevents 64-bit aliasing in fast-IPC replies.
    badge_ok = z3.ULE(badge, z3.BitVecVal(0xFFFFFFFF, 64))
    prove(
        "badge_ceiling_prevents_aliasing",
        z3.Implies(badge_ok, z3.ZeroExt(32, z3.Extract(31, 0, badge)) == badge),
    )
    # 5. Saturating tick addition never wraps below either operand.
    base, delta = z3.BitVecs("tick_base tick_delta", 64)
    u64_max_bv = z3.BitVecVal(0xFFFFFFFFFFFFFFFF, 64)
    sat_sum = z3.If(z3.UGT(delta, u64_max_bv - base), u64_max_bv, base + delta)
    prove(
        "saturating_add_ticks_monotonic",
        z3.And(z3.UGE(sat_sum, base), z3.UGE(sat_sum, delta)),
    )
    return slot_ok, z3.And(high32 != z3.BitVecVal(0, 32), z3.ULT(low32, z3.BitVecVal(216, 32)))


def _prove_abs_real_ticks() -> z3.BoolRef:
    # 2. Overflow-free absolute realtime tick computation over the full 64-bit unsigned domain.
    u64_max = (1 << 64) - 1
    ns_per_sec = 1_000_000_000
    ns_per_tick = 10_000_000
    abs_ns_i = z3.Int("abs_ns_i")
    rt_sec_i = z3.Int("rt_sec_i")
    rt_nsec_i = z3.Int("rt_nsec_i")
    in_bounds = z3.And(
        abs_ns_i >= 0,
        abs_ns_i <= u64_max,
        rt_sec_i >= -(1 << 63),
        rt_sec_i <= (1 << 63) - 1,
        rt_nsec_i >= -(1 << 63),
        rt_nsec_i <= (1 << 63) - 1,
    )
    sec_u_i = z3.If(rt_sec_i > 0, rt_sec_i, 0)
    nsec_u_i = z3.If(z3.And(rt_nsec_i > 0, rt_nsec_i < ns_per_sec), rt_nsec_i, 0)
    no_now_ovf_i = sec_u_i <= (u64_max - nsec_u_i) / ns_per_sec
    rt_now_i = sec_u_i * ns_per_sec + nsec_u_i
    rem_ns_i = abs_ns_i - rt_now_i
    whole_i = rem_ns_i / ns_per_tick
    extra_i = z3.If(rem_ns_i % ns_per_tick != 0, 1, 0)
    ticks_i = z3.If(z3.Or(z3.Not(no_now_ovf_i), abs_ns_i <= rt_now_i), 1, whole_i + extra_i)
    prove(
        "abs_real_ticks_always_positive_and_no_u64_overflow",
        z3.Implies(
            in_bounds,
            z3.And(
                ticks_i >= 1,
                ticks_i <= u64_max,
                z3.Implies(no_now_ovf_i, z3.And(rt_now_i >= 0, rt_now_i <= u64_max)),
            ),
        ),
    )
    prove(
        "abs_real_ticks_ceiling_exact",
        z3.Implies(
            z3.And(in_bounds, no_now_ovf_i, abs_ns_i > rt_now_i),
            z3.And(
                ticks_i * ns_per_tick >= rem_ns_i,
                (ticks_i - 1) * ns_per_tick < rem_ns_i,
            ),
        ),
    )
    return z3.And(in_bounds, no_now_ovf_i, abs_ns_i > rt_now_i, ticks_i > 1)


def main() -> int:
    """Run all Z3 SMT proofs for SyscallOps.hpp."""
    print("Running Z3 SMT proofs for include/victorios/ipc/SyscallOps.hpp...")
    slot_ok, alias_sat = _prove_cap_slot_and_packing()
    ticks_sat = _prove_abs_real_ticks()
    check_sat("non_vacuous_valid_cap_slot", slot_ok)
    check_sat("non_vacuous_high32_alias_rejected", alias_sat)
    check_sat("non_vacuous_future_abs_real_ticks", ticks_sat)
    print("All Z3 SMT proofs for SyscallOps.hpp passed.")
    return 0


if __name__ == "__main__":
    sys.exit(main())

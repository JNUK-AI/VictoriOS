#!/usr/bin/env python3
"""Layer 1 Z3 SMT formal proof for include/victorios/elf/ExecOps.hpp."""

import sys
import z3

U64_MAX = (1 << 64) - 1
U32_MAX = (1 << 32) - 1
K_PAGE_SIZE = 4096
K_USER_MMAP_LIMIT = 0x0000600000000000
K_USER_CANONICAL_LIMIT = 0x0000800000000000
K_FORK_PCID_BASE = 7
K_FORK_PCID_MOD = 128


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


def _prove_pcid_and_affinity() -> z3.BoolRef:
    # 1. Fork child PCID stays strictly in [7, 134] and below 4096.
    slot = z3.Int("slot")
    pcid = K_FORK_PCID_BASE + (slot % K_FORK_PCID_MOD)
    prove(
        "fork_pcid_bounded_and_disjoint_from_reserved",
        z3.Implies(
            z3.And(slot >= 0, slot <= U32_MAX),
            z3.And(pcid >= 7, pcid <= 134, pcid < 4096),
        ),
    )

    # 2. Thread affinity selection stays strictly within [0, onlineCpus).
    ap_sched = z3.Bool("ap_sched")
    online = z3.Int("online")
    q0 = z3.Int("q0")
    cur_cpu = z3.Int("cur_cpu")
    ticket = z3.Int("ticket")
    aff_bounds = z3.And(online >= 1, online <= 256, q0 >= 0, cur_cpu >= 0, ticket >= 0, ticket <= U32_MAX)
    chosen = z3.If(
        z3.Or(z3.Not(ap_sched), online <= 1),
        0,
        z3.If(z3.And(q0 == 0, cur_cpu == 0), 0, 1 + (ticket % (online - 1))),
    )
    prove(
        "affinity_cpu_always_in_online_range",
        z3.Implies(aff_bounds, z3.And(chosen >= 0, chosen < online)),
    )
    return z3.And(aff_bounds, ap_sched, online == 4, chosen >= 1)


def _prove_cursor_and_path() -> tuple[z3.BoolRef, z3.BoolRef]:
    # 3. Exec load cursor never wraps and is clamped to kUserMmapLimit.
    bias = z3.Int("bias")
    span = z3.Int("span")
    gap_byte = z3.Int("gap_byte")
    cur_bounds = z3.And(bias >= 0, bias <= U64_MAX, span >= 0, span <= U64_MAX, gap_byte >= 0, gap_byte <= 255)
    gap = (gap_byte + 1) * K_PAGE_SIZE
    img_end = bias + span
    cursor = z3.If(
        z3.Or(bias >= K_USER_MMAP_LIMIT, span > K_USER_MMAP_LIMIT - bias),
        K_USER_MMAP_LIMIT,
        z3.If(gap > K_USER_MMAP_LIMIT - img_end, K_USER_MMAP_LIMIT, img_end + gap),
    )
    prove(
        "exec_load_cursor_clamped_and_monotonic",
        z3.Implies(
            cur_bounds,
            z3.And(
                cursor >= 0,
                cursor <= K_USER_MMAP_LIMIT,
                z3.Implies(bias < K_USER_MMAP_LIMIT, cursor >= bias),
            ),
        ),
    )

    # 4. Strict bounded path append never truncates or overflows cap - 1.
    dst_len = z3.Int("dst_len")
    cap = z3.Int("cap")
    src_len = z3.Int("src_len")
    path_bounds = z3.And(dst_len >= 0, cap >= 0, src_len >= 0, dst_len <= U64_MAX, cap <= U64_MAX, src_len <= U64_MAX)
    append_ok = z3.And(cap > 0, dst_len < cap, src_len <= cap - 1 - dst_len)
    prove(
        "append_bounded_path_strict_no_truncation",
        z3.Implies(
            z3.And(path_bounds, append_ok),
            z3.And(dst_len + src_len <= cap - 1, dst_len + src_len < cap),
        ),
    )
    return (
        z3.And(cur_bounds, bias < K_USER_MMAP_LIMIT, cursor < K_USER_MMAP_LIMIT),
        z3.And(path_bounds, cap == 256, dst_len == 200, src_len == 60, z3.Not(append_ok)),
    )


def main() -> int:
    """Run all Z3 SMT proofs for ExecOps.hpp."""
    print("Running Z3 SMT proofs for include/victorios/elf/ExecOps.hpp...")
    aff_sat = _prove_pcid_and_affinity()
    cursor_sat, append_sat = _prove_cursor_and_path()
    check_sat("non_vacuous_ap_affinity", aff_sat)
    check_sat("non_vacuous_load_cursor", cursor_sat)
    check_sat("non_vacuous_strict_append_reject", append_sat)
    print("All Z3 SMT proofs for ExecOps.hpp passed.")
    return 0


if __name__ == "__main__":
    sys.exit(main())

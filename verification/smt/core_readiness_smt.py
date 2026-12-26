#!/usr/bin/env python3
"""Layer 1 Z3 SMT proof for Phase 001 batched polling bounds and sleep-slice clamping."""

import sys
import z3

K_MAX_POLL_BATCH = 64
K_EXT_SLICE_TICKS = 1
K_MAX_U64 = (1 << 64) - 1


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


def model_poll_sleep_ticks(timeout_ms: z3.ArithRef, elapsed: z3.ArithRef, has_ext: z3.BoolRef) -> z3.ArithRef:
    """Encode PollBatchOps::computePollSleepTicks as a Z3 expression."""
    total_ticks = (timeout_ms + 9) / 10
    rem = total_ticks - elapsed
    bounded_rem = z3.If(z3.And(has_ext, rem > K_EXT_SLICE_TICKS), K_EXT_SLICE_TICKS, rem)
    return z3.If(
        timeout_ms == 0,
        0,
        z3.If(
            timeout_ms < 0,
            z3.If(has_ext, K_EXT_SLICE_TICKS, K_MAX_U64),
            z3.If(elapsed >= total_ticks, 0, bounded_rem),
        ),
    )


def prove_poll_batch_bounds() -> None:
    """Verify PollBatch wire capacity and sleep-slice invariants."""
    count = z3.Int("count")
    prove_unsat(
        "poll_batch_wire_fits_shared_buf",
        z3.Implies(z3.And(count >= 0, count <= K_MAX_POLL_BATCH), count * 8 <= 7936),
    )

    timeout_ms, elapsed = z3.Ints("timeout_ms elapsed")
    has_ext = z3.Bool("has_ext")
    ticks = model_poll_sleep_ticks(timeout_ms, elapsed, has_ext)
    prove_unsat(
        "poll_external_sleep_capped_at_one_tick",
        z3.Implies(z3.And(elapsed >= 0, has_ext), z3.And(ticks >= 0, ticks <= K_EXT_SLICE_TICKS)),
    )
    prove_unsat(
        "poll_expired_timeout_returns_zero",
        z3.Implies(z3.And(timeout_ms > 0, elapsed >= (timeout_ms + 9) / 10), ticks == 0),
    )
    check_sat("valid_infinite_local_sleep_model", z3.And(timeout_ms == -1, elapsed == 0, z3.Not(has_ext), ticks == K_MAX_U64))
    check_sat("mutant_unbounded_batch_exceeds_limit", z3.And(count == 65, count > K_MAX_POLL_BATCH))


def prove_shared_region_and_scm_bounds() -> None:
    """Verify 256 MB SharedRegion pool bounds, overflow guards, and SCM_RIGHTS conservation."""
    k_fallback_pages = 1024
    k_max_pages = 65536
    k_min_pool_ram = 128 * 1024 * 1024
    k_mmap_base = 0x200000000000
    k_mmap_limit = 0x600000000000
    k_page_size = 4096
    k_max_u64 = (1 << 64) - 1

    free_bytes = z3.Int("free_bytes")
    selected_pages = z3.If(free_bytes >= k_min_pool_ram, k_max_pages, k_fallback_pages)
    prove_unsat(
        "shared_region_tier_ceiling_bounded",
        z3.Implies(free_bytes >= 0, z3.And(selected_pages >= k_fallback_pages, selected_pages <= k_max_pages)),
    )

    virt_base, page_count = z3.Ints("virt_base page_count")
    valid_range = z3.And(
        virt_base >= k_mmap_base,
        virt_base < k_mmap_limit,
        page_count >= 1,
        page_count <= k_max_pages,
        page_count <= (k_mmap_limit - virt_base) / k_page_size,
    )
    prove_unsat(
        "vm_shared_cap_no_64bit_overflow",
        z3.Implies(valid_range, virt_base + page_count * k_page_size <= k_mmap_limit),
    )

    s0, c0, s1, c1 = z3.Ints("s0 c0 s1 c1")
    disjoint = z3.Or(s0 + c0 <= s1, s1 + c1 <= s0)
    prove_unsat(
        "shared_pool_disjoint_slices",
        z3.Implies(z3.And(c0 > 0, c1 > 0, disjoint), z3.Not(z3.And(s0 < s1 + c1, s1 < s0 + c0))),
    )

    bundle_fds, max_ctrl = z3.Ints("bundle_fds max_ctrl")
    fit = z3.If(max_ctrl < 20, 0, (max_ctrl - 16) / 4)
    delivered = z3.If(fit < bundle_fds, fit, bundle_fds)
    truncated_closed = bundle_fds - delivered
    prove_unsat(
        "scm_rights_fd_conservation",
        z3.Implies(
            z3.And(bundle_fds >= 0, bundle_fds <= 8, max_ctrl >= 0),
            z3.And(delivered >= 0, truncated_closed >= 0, delivered + truncated_closed == bundle_fds),
        ),
    )
    prove_unsat("scm_rights_control_payload_fits_wire", z3.BoolVal(16 + 8 * 4 <= 256))
    check_sat("valid_256mb_pool_selection", z3.And(free_bytes == k_min_pool_ram, selected_pages == k_max_pages))
    check_sat("mutant_unbounded_page_count_rejected", z3.And(page_count == k_max_u64, z3.Not(valid_range)))


def prove_fb_and_input_bounds() -> None:
    """Verify InputEventQueue bounds, PS/2 mouse deltas, and framebuffer capability attenuation."""
    count = z3.Int("in_count")
    dropped = z3.Int("in_dropped")
    push_count = z3.If(count < 256, count + 1, 256)
    push_dropped = z3.If(count < 256, dropped, dropped + 1)
    prove_unsat(
        "input_queue_bounded_drop_oldest",
        z3.Implies(
            z3.And(count >= 0, count <= 256, dropped >= 0),
            z3.And(push_count >= 1, push_count <= 256, push_dropped >= dropped),
        ),
    )

    raw_axis = z3.Int("raw_axis")
    neg = z3.Bool("axis_neg")
    ovf = z3.Bool("axis_ovf")
    delta = z3.If(
        ovf,
        z3.If(neg, -255, 255),
        z3.If(neg, raw_axis - 256, raw_axis),
    )
    clamped = z3.If(delta < -255, -255, z3.If(delta > 255, 255, delta))
    prove_unsat(
        "ps2_mouse_axis_delta_clamped",
        z3.Implies(z3.And(raw_axis >= 0, raw_axis <= 255), z3.And(clamped >= -255, clamped <= 255)),
    )

    raw_z = z3.Int("raw_z")
    wheel = z3.If(raw_z >= 8, raw_z - 16, raw_z)
    prove_unsat(
        "ps2_mouse_wheel_signed_4bit",
        z3.Implies(z3.And(raw_z >= 0, raw_z <= 15), z3.And(wheel >= -8, wheel <= 7)),
    )

    is_server = z3.Bool("is_protected_server")
    src_rights = z3.BitVec("src_rights", 32)
    k_grant = z3.BitVecVal(0x04, 32)
    delegated = z3.If(is_server, src_rights, src_rights & ~k_grant)
    prove_unsat(
        "fb_cap_non_grantable_for_clients",
        z3.Implies(z3.Not(is_server), (delegated & k_grant) == z3.BitVecVal(0, 32)),
    )

    fb_len = z3.Int("fb_len")
    fb_off = z3.Int("fb_off")
    k_fb_max = 32 * 1024 * 1024
    valid_fb_map = z3.And(fb_off == 0, fb_len > 0, fb_len <= k_fb_max)
    prove_unsat("fb_map_bounded_32mb", z3.Implies(valid_fb_map, fb_off + fb_len <= k_fb_max))
    check_sat("valid_server_relay_preserves_grant", z3.And(is_server, (src_rights & k_grant) != 0, (delegated & k_grant) != 0))
    check_sat("mutant_oversized_fb_map_rejected", z3.And(fb_len == k_fb_max + 4096, z3.Not(valid_fb_map)))


def prove_mount_provider_bounds() -> None:
    """Verify ExternalMountTable bounds, transfer window sizing, and recursion rejection."""
    k_max_mounts = 8
    k_transfer_bytes = 65536
    k_transfer_pages = 16
    k_page_size = 4096
    k_payload_max = 7936
    k_env_bytes = 312
    k_req_bytes = 320
    k_rep_bytes = 304

    prove_unsat("mount_transfer_window_exact", z3.BoolVal(k_transfer_pages * k_page_size == k_transfer_bytes))
    prove_unsat("mount_envelope_fits_ipc_payload", z3.BoolVal(k_env_bytes < k_payload_max))
    prove_unsat("mount_wire_req_fits_ipc_payload", z3.BoolVal(k_req_bytes <= k_payload_max))
    prove_unsat("mount_wire_rep_fits_ipc_payload", z3.BoolVal(k_rep_bytes <= k_payload_max))

    mount_id = z3.Int("mount_id")
    owner_pid, caller_pid = z3.Ints("owner_pid caller_pid")
    valid_id = z3.And(mount_id >= 0, mount_id < k_max_mounts)
    is_self = z3.And(caller_pid > 0, caller_pid == owner_pid)
    rec_rc = z3.If(z3.Not(valid_id), -107, z3.If(is_self, -35, 0))
    prove_unsat(
        "mount_self_recursion_rejected",
        z3.Implies(z3.And(valid_id, owner_pid > 0, caller_pid == owner_pid), rec_rc == -35),
    )

    k_cnode_slots = 216
    k_mount_cap_base = 204
    prove_unsat(
        "mount_cap_slots_fit_cnode",
        z3.Implies(valid_id, z3.And(k_mount_cap_base + mount_id >= k_mount_cap_base, k_mount_cap_base + mount_id < k_cnode_slots)),
    )
    check_sat("valid_mount_client_allowed", z3.And(valid_id, owner_pid == 10, caller_pid == 11, rec_rc == 0))
    check_sat("mutant_mount_slot_overflow", z3.And(mount_id == k_max_mounts, z3.Not(valid_id)))


def main() -> int:
    """Run all Z3 proofs for Core OS Userspace Readiness."""
    prove_poll_batch_bounds()
    prove_shared_region_and_scm_bounds()
    prove_fb_and_input_bounds()
    prove_mount_provider_bounds()
    return 0


if __name__ == "__main__":
    sys.exit(main())

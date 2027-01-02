#!/usr/bin/env python3
"""Z3 SMT formal proofs for userspace/drivers/gpu/amd/ellesmere invariants."""

from __future__ import annotations

import sys
import z3


def prove(name: str, prop: z3.BoolRef) -> None:
    """Assert that the negation of a proof obligation is unsatisfiable."""
    solver = z3.Solver()
    solver.add(z3.Not(prop))
    result = solver.check()
    if result != z3.unsat:
        model = solver.model() if result == z3.sat else None
        raise AssertionError(f"SMT proof FAILED for {name}: {result}, counterexample={model}")
    print(f"  [PASS] {name} (unsat)")


def check_sat(name: str, expr: z3.BoolRef) -> None:
    """Verify that assumptions admit a concrete non-vacuous witness."""
    solver = z3.Solver()
    solver.add(expr)
    if solver.check() != z3.sat:
        raise AssertionError(f"Non-vacuity check FAILED for {name}")
    print(f"  [PASS] {name} (sat, non-vacuous)")


def _prove_bars_and_pte() -> z3.BoolRef:
    bar5 = z3.BitVec("bar5", 32)
    valid_bar5 = z3.And((bar5 & 1) == 0, (bar5 & 0x3FFF0) == 0, bar5 != 0)
    prove("ellesmere_bar5_256kb_aligned", z3.Implies(valid_bar5, ((bar5 & 0xFFFFFFF0) & 0x3FFFF) == 0))

    phys = z3.BitVec("phys", 64)
    flags = z3.BitVec("flags", 64)
    pte_mask = z3.BitVecVal(0x0000FFFFFFFFF000, 64)
    allowed = z3.BitVecVal(0x77, 64)
    pte_ok = z3.And((phys & 0xFFF) == 0, (phys & ~pte_mask) == 0, (flags & ~allowed) == 0)
    pte = (phys & pte_mask) | flags
    prove(
        "ellesmere_gpuvm_pte_round_trip",
        z3.Implies(pte_ok, z3.And((pte & pte_mask) == phys, (pte & ~pte_mask) == flags)),
    )
    return z3.And(valid_bar5, bar5 == z3.BitVecVal(0xFBE00000, 32))


def _prove_carveout_and_pm4() -> None:
    total = z3.BitVecVal(0x10000000, 64)
    gop = z3.BitVec("gop", 64)
    ring = z3.BitVec("ring", 64)
    req = z3.BitVec("req", 64)
    cfg_ok = z3.And(
        (gop & 0xFFF) == 0,
        (ring & 0xFFF) == 0,
        z3.ULE(gop, total),
        z3.ULE(ring, total - gop),
    )
    gen_base = gop + ring
    alloc_ok = z3.And(cfg_ok, req != 0, (req & 0xFFF) == 0, z3.ULE(req, total - gen_base))
    prove(
        "ellesmere_vram_carveout_disjoint",
        z3.Implies(alloc_ok, z3.And(z3.UGE(gen_base, gop), z3.ULE(gen_base + req, total))),
    )

    opcode = z3.BitVec("opcode", 32)
    body = z3.BitVec("body", 32)
    pm4_ok = z3.And(z3.ULT(opcode, 256), z3.UGE(body, 1), z3.ULE(body, 16384))
    hdr = z3.BitVecVal(3 << 30, 32) | (((body - 1) & 0x3FFF) << 16) | (opcode << 8)
    prove(
        "ellesmere_pm4_type3_header_round_trip",
        z3.Implies(
            pm4_ok,
            z3.And(
                z3.LShR(hdr, 30) == 3,
                (z3.LShR(hdr, 16) & 0x3FFF) + 1 == body,
                (z3.LShR(hdr, 8) & 0xFF) == opcode,
            ),
        ),
    )


def _prove_opencl_workgroup() -> None:
    gx, gy, gz = z3.BitVecs("gx gy gz", 64)
    wg = gx * gy * gz
    valid = z3.And(
        z3.UGE(gx, 1),
        z3.ULE(gx, 1024),
        z3.UGE(gy, 1),
        z3.ULE(gy, 1024),
        z3.UGE(gz, 1),
        z3.ULE(gz, 1024),
        z3.ULE(wg, 1024),
    )
    prove("ellesmere_opencl_workgroup_bounded", z3.Implies(valid, z3.And(z3.UGE(wg, 1), z3.ULE(wg, 1024))))

    ring_addr = z3.BitVec("ring_addr", 64)
    fence_addr = z3.BitVec("fence_addr", 64)
    ring_bytes = z3.BitVecVal(256, 64)
    hw_ok = z3.And(
        ring_addr != 0,
        (ring_addr & 0xFF) == 0,
        fence_addr != 0,
        (fence_addr & 0x7) == 0,
        z3.Or(z3.ULE(fence_addr + 8, ring_addr), z3.ULE(ring_addr + ring_bytes, fence_addr)),
    )
    prove(
        "ellesmere_mec_ring_fence_disjoint",
        z3.Implies(hw_ok, z3.Not(z3.And(z3.ULT(fence_addr, ring_addr + ring_bytes), z3.ULT(ring_addr, fence_addr + 8)))),
    )


def _prove_dce11_display() -> None:
    pipe_offsets = [0x0000, 0x0800, 0x1000, 0x9800, 0xA000, 0xA800]
    bar5_size = z3.BitVecVal(0x00040000, 32)
    max_reg = z3.BitVecVal(0x6EF4, 32)
    for idx, raw_off in enumerate(pipe_offsets):
        off = z3.BitVecVal(raw_off, 32)
        prove(
            f"ellesmere_dce11_pipe_{idx}_within_bar5",
            z3.And((off & 3) == 0, z3.ULT(max_reg + off, bar5_size)),
        )

    mc_fb_base = z3.BitVec("mc_fb_base", 64)
    vram_off = z3.BitVec("vram_off", 64)
    base_ok = z3.And((mc_fb_base & 0xFFFFFF) == 0, z3.ULT(mc_fb_base, z3.BitVecVal(1 << 40, 64)))
    off_ok = z3.And((vram_off & 0xFF) == 0, z3.ULT(vram_off, z3.BitVecVal(0x10000000, 64)))
    sum_addr = mc_fb_base + vram_off
    no_carry_40 = z3.ULT(sum_addr, z3.BitVecVal(1 << 40, 64))
    hi = (z3.LShR(sum_addr, 32) & 0xFF)
    lo = (sum_addr & 0xFFFFFF00)
    rebuilt = (hi << 32) | lo
    prove(
        "ellesmere_dce11_mc_surface_addr_round_trip",
        z3.Implies(z3.And(base_ok, off_ok, no_carry_40), rebuilt == sum_addr),
    )


def main() -> int:
    """Execute all Z3 SMT proof obligations for AMD Ellesmere Polaris."""
    print("Running Z3 SMT proofs for userspace/drivers/gpu/amd/ellesmere...")
    witness = _prove_bars_and_pte()
    _prove_carveout_and_pm4()
    _prove_opencl_workgroup()
    _prove_dce11_display()
    check_sat("witness_host_01_00_0_bar5_fbe00000", witness)
    print("All Z3 SMT proofs for ellesmere passed.")
    return 0


if __name__ == "__main__":
    try:
        raise SystemExit(main())
    except AssertionError as exc:
        print(str(exc), file=sys.stderr)
        raise SystemExit(1)

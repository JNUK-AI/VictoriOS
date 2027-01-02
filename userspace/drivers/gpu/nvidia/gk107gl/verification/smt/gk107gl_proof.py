#!/usr/bin/env python3
"""Z3 SMT formal proofs for userspace/drivers/gpu/nvidia/gk107gl invariants."""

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
    bar0 = z3.BitVec("bar0", 32)
    valid_bar0 = z3.And((bar0 & 1) == 0, (bar0 & 0xFFFFF0) == 0, bar0 != 0)
    prove("gk107gl_bar0_16mb_aligned", z3.Implies(valid_bar0, ((bar0 & 0xFFFFFFF0) & 0xFFFFFF) == 0))

    raw_bar1 = z3.BitVec("raw_bar1", 64)
    bar1 = raw_bar1 & ~z3.BitVecVal(0xF, 64)
    valid_bar1 = z3.And((raw_bar1 & 1) == 0, (raw_bar1 & 0x7FFFFF0) == 0, bar1 != 0)
    prove("gk107gl_bar1_128mb_aligned", z3.Implies(valid_bar1, (bar1 & 0x7FFFFFF) == 0))

    raw_bar3 = z3.BitVec("raw_bar3", 64)
    bar3 = raw_bar3 & ~z3.BitVecVal(0xF, 64)
    valid_bar3 = z3.And((raw_bar3 & 1) == 0, (raw_bar3 & 0x1FFFFF0) == 0, bar3 != 0)
    prove("gk107gl_bar3_32mb_aligned", z3.Implies(valid_bar3, (bar3 & 0x1FFFFFF) == 0))

    phys = z3.BitVec("phys", 64)
    flags = z3.BitVec("flags", 64)
    va_mask = z3.BitVecVal(0x000000FFFFFFFFFF, 64)
    field_mask = z3.BitVecVal(0x00000000FFFFFFF0, 64)
    allowed = z3.BitVecVal((1 << 0) | (1 << 1) | (1 << 2) | (3 << 32) | (1 << 34), 64)
    pte_ok = z3.And((phys & 0xFFF) == 0, (phys & ~va_mask) == 0, (flags & ~allowed) == 0)
    pte = (z3.LShR(phys, 8) & field_mask) | flags
    decoded = (pte & field_mask) << 8
    prove("gk107gl_kepler_pte_round_trip", z3.Implies(pte_ok, z3.And(decoded == phys, (pte & ~field_mask) == flags)))
    return z3.And(
        valid_bar0,
        bar0 == z3.BitVecVal(0xFA000000, 32),
        valid_bar1,
        raw_bar1 == z3.BitVecVal(0xC800000C, 64),
        valid_bar3,
        raw_bar3 == z3.BitVecVal(0xD000000C, 64),
    )


def _prove_carveout_and_methods() -> None:
    total = z3.BitVecVal(0x08000000, 64)
    gop = z3.BitVec("gop", 64)
    chan = z3.BitVec("chan", 64)
    req = z3.BitVec("req", 64)
    cfg_ok = z3.And(
        (gop & 0xFFF) == 0,
        (chan & 0xFFF) == 0,
        z3.ULE(gop, total),
        z3.ULE(chan, total - gop),
    )
    gen_base = gop + chan
    alloc_ok = z3.And(cfg_ok, req != 0, (req & 0xFFF) == 0, z3.ULE(req, total - gen_base))
    prove(
        "gk107gl_vram_carveout_disjoint",
        z3.Implies(alloc_ok, z3.And(z3.UGE(gen_base, gop), z3.ULE(gen_base + req, total))),
    )

    subch = z3.BitVec("subch", 32)
    off = z3.BitVec("off", 32)
    cnt = z3.BitVec("cnt", 32)
    meth_ok = z3.And(z3.ULT(subch, 8), (off & 3) == 0, z3.ULE(off, 0x3FFC), z3.UGE(cnt, 1), z3.ULE(cnt, 0x1FFF))
    hdr = z3.BitVecVal(0x20000000, 32) | (cnt << 16) | (subch << 13) | z3.LShR(off, 2)
    prove(
        "gk107gl_kepler_method_header_round_trip",
        z3.Implies(
            meth_ok,
            z3.And(
                z3.LShR(hdr, 29) == 1,
                (z3.LShR(hdr, 16) & 0x1FFF) == cnt,
                (z3.LShR(hdr, 13) & 0x7) == subch,
                ((hdr & 0xFFF) << 2) == off,
            ),
        ),
    )


def _prove_gpfifo_and_opencl() -> None:
    va = z3.BitVec("va", 64)
    dw = z3.BitVec("dw", 32)
    va_mask = z3.BitVecVal(0x000000FFFFFFFFFF, 64)
    gp_ok = z3.And(va != 0, (va & 3) == 0, (va & ~va_mask) == 0, z3.UGE(dw, 1), z3.ULE(dw, 0x1FFFFF))
    w0 = z3.Extract(31, 0, va & z3.BitVecVal(0xFFFFFFFC, 64))
    w1 = z3.Extract(31, 0, z3.LShR(va, 32) & z3.BitVecVal(0xFF, 64)) | (dw << 10)
    rebuilt_va = z3.ZeroExt(32, w0) | (z3.ZeroExt(32, w1 & 0xFF) << 32)
    prove(
        "gk107gl_gpfifo_entry_round_trip",
        z3.Implies(gp_ok, z3.And(rebuilt_va == va, (z3.LShR(w1, 10) & 0x1FFFFF) == dw)),
    )

    gx, gy, gz, shmem = z3.BitVecs("gx gy gz shmem", 64)
    wg = gx * gy * gz
    ocl_ok = z3.And(
        z3.UGE(gx, 1),
        z3.ULE(gx, 1024),
        z3.UGE(gy, 1),
        z3.ULE(gy, 1024),
        z3.UGE(gz, 1),
        z3.ULE(gz, 1024),
        z3.ULE(wg, 1024),
        z3.ULE(shmem, 49152),
    )
    prove(
        "gk107gl_opencl_workgroup_and_shmem_bounded",
        z3.Implies(ocl_ok, z3.And(z3.UGE(wg, 1), z3.ULE(wg, 1024), z3.ULE(shmem, 49152))),
    )


def _prove_dma_disjoint() -> None:
    push_a, gp_a, fen_a = z3.BitVecs("push_a gp_a fen_a", 64)
    push_sz = z3.BitVecVal(256, 64)
    gp_sz = z3.BitVecVal(128, 64)
    fen_sz = z3.BitVecVal(8, 64)
    no_ovf = z3.And(
        z3.UGE(push_a + push_sz, push_a),
        z3.UGE(gp_a + gp_sz, gp_a),
        z3.UGE(fen_a + fen_sz, fen_a),
    )
    disjoint = z3.And(
        no_ovf,
        z3.Or(z3.ULE(push_a + push_sz, gp_a), z3.ULE(gp_a + gp_sz, push_a)),
        z3.Or(z3.ULE(push_a + push_sz, fen_a), z3.ULE(fen_a + fen_sz, push_a)),
        z3.Or(z3.ULE(gp_a + gp_sz, fen_a), z3.ULE(fen_a + fen_sz, gp_a)),
    )
    prove(
        "gk107gl_channel_dma_regions_disjoint",
        z3.Implies(
            disjoint,
            z3.And(
                z3.Not(z3.And(z3.ULT(push_a, gp_a + gp_sz), z3.ULT(gp_a, push_a + push_sz))),
                z3.Not(z3.And(z3.ULT(push_a, fen_a + fen_sz), z3.ULT(fen_a, push_a + push_sz))),
                z3.Not(z3.And(z3.ULT(gp_a, fen_a + fen_sz), z3.ULT(fen_a, gp_a + gp_sz))),
            ),
        ),
    )


def _prove_stage2_fifo_and_pde() -> None:
    pt_phys = z3.BitVec("pt_phys", 64)
    target = z3.BitVec("target", 32)
    size_code = z3.BitVec("size_code", 32)
    va_mask = z3.BitVecVal(0x000000FFFFFFFFFF, 64)
    field_mask = z3.BitVecVal(0x00000000FFFFFFF0, 64)
    pde_ok = z3.And((pt_phys & 0xFFF) == 0, (pt_phys & ~va_mask) == 0, z3.UGE(target, 1), z3.ULE(target, 3), z3.ULE(size_code, 3))
    w1 = z3.Extract(31, 0, z3.LShR(pt_phys, 8) & field_mask) | (size_code << 2) | target
    rebuilt = (z3.ZeroExt(32, w1) & field_mask) << 8
    prove("gk107gl_kepler_pde_round_trip", z3.Implies(pde_ok, z3.And(rebuilt == pt_phys, (w1 & 3) == target)))

    chid = z3.BitVec("chid", 32)
    tslice = z3.BitVec("tslice", 32)
    rl_ok = z3.And(z3.ULT(chid, 128), z3.ULE(tslice, 0xFFFF))
    rl_w0 = (chid & 0xFFF) | (tslice << 16)
    prove("gk107gl_runlist_entry_round_trip", z3.Implies(rl_ok, z3.And((rl_w0 & 0xFFF) == chid, z3.LShR(rl_w0, 16) == tslice)))

    ramin = z3.BitVec("ramin", 64)
    bind_ok = z3.And(ramin != 0, (ramin & 0xFFF) == 0, (ramin & ~va_mask) == 0)
    ctrl_w0 = z3.BitVecVal(1 << 31, 32) | z3.Extract(31, 0, z3.LShR(ramin, 12))
    prove("gk107gl_chan_ctrl_bind_round_trip", z3.Implies(bind_ok, (z3.ZeroExt(32, ctrl_w0 & 0x0FFFFFFF) << 12) == ramin))


def _prove_fifo_four_regions_disjoint() -> None:
    r0, r1, r2, r3 = z3.BitVecs("ramin_a pdb_a pt_a runlist_a", 64)
    sz = z3.BitVecVal(4096, 64)
    addrs = (r0, r1, r2, r3)
    no_ovf = z3.And(*[z3.UGE(a + sz, a) for a in addrs])
    pairs = [(addrs[i], addrs[j]) for i in range(4) for j in range(i + 1, 4)]
    disjoint = z3.And(no_ovf, *[z3.Or(z3.ULE(a + sz, b), z3.ULE(b + sz, a)) for a, b in pairs])
    no_overlap = z3.And(*[z3.Not(z3.And(z3.ULT(a, b + sz), z3.ULT(b, a + sz))) for a, b in pairs])
    prove("gk107gl_fifo_four_regions_disjoint", z3.Implies(disjoint, no_overlap))


def main() -> int:
    """Execute all Z3 SMT proof obligations for NVIDIA GK107GL GRID K1."""
    print("Running Z3 SMT proofs for userspace/drivers/gpu/nvidia/gk107gl...")
    witness = _prove_bars_and_pte()
    _prove_carveout_and_methods()
    _prove_gpfifo_and_opencl()
    _prove_dma_disjoint()
    _prove_stage2_fifo_and_pde()
    _prove_fifo_four_regions_disjoint()
    check_sat("witness_host_05_00_0_grid_k1_bars", witness)
    print("All Z3 SMT proofs for gk107gl passed.")
    return 0


if __name__ == "__main__":
    try:
        raise SystemExit(main())
    except AssertionError as exc:
        print(str(exc), file=sys.stderr)
        raise SystemExit(1)

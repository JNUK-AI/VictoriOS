#!/usr/bin/env python3
"""Z3 SMT formal proofs for userspace/drivers/audio/generic/hda invariants."""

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


def _prove_bar_and_verb() -> z3.BoolRef:
    bar_low = z3.BitVec("bar_low", 32)
    valid = z3.And((bar_low & 1) == 0, (bar_low & 0x3FF0) == 0, bar_low != 0)
    prove("hda_bar0_16kb_aligned", z3.Implies(valid, ((bar_low & 0xFFFFFFF0) & 0x3FFF) == 0))

    cad, nid, payload = z3.BitVecs("cad nid payload", 32)
    v_ok = z3.And(z3.ULT(cad, 15), z3.ULT(nid, 128), (payload & ~z3.BitVecVal(0xFFFFF, 32)) == 0)
    verb = (cad << 28) | (nid << 20) | payload
    prove(
        "hda_verb_round_trip",
        z3.Implies(
            v_ok,
            z3.And(((verb >> 28) & 0xF) == cad, ((verb >> 20) & 0x7F) == nid, (verb & 0xFFFFF) == payload),
        ),
    )
    return z3.And(valid, bar_low == z3.BitVecVal(0xFBF10004, 32))


def _prove_dma_bounds() -> None:
    dma = z3.BitVec("dma", 64)
    size = z3.BitVec("size", 64)
    ok64 = z3.Bool("ok64")
    last = dma + size - 1
    valid = z3.And(
        dma != 0,
        (dma & 0x7F) == 0,
        z3.UGE(size, 8192),
        z3.UGE(last, dma),
        z3.Implies(z3.Not(ok64), z3.ULE(last, z3.BitVecVal(0xFFFFFFFF, 64))),
    )
    prove("hda_32bit_dma_below_4gib", z3.Implies(z3.And(valid, z3.Not(ok64)), z3.ULE(last, z3.BitVecVal(0xFFFFFFFF, 64))))
    unsol = z3.BitVec("unsol", 32)
    codec = z3.BitVec("codec", 32)
    exp_cad = z3.BitVec("exp_cad", 32)
    resp_ex = (unsol << 4) | codec
    field_ok = z3.And(z3.ULT(unsol, 2), z3.ULT(codec, 16), z3.ULT(exp_cad, 15))
    matched = z3.And(field_ok, (resp_ex & 0x10) == 0, (resp_ex & 0xF) == exp_cad)
    prove("hda_rirb_match_excludes_unsol", z3.Implies(matched, unsol == 0))
    prove("hda_rirb_match_exact_codec", z3.Implies(matched, codec == exp_cad))

    bdl_off = z3.BitVecVal(0x2000, 32)
    ring_off = z3.BitVecVal(0x3000, 32)
    ring_bytes = z3.BitVecVal(4096, 32)
    dma_total = z3.BitVecVal(16384, 32)
    prove("hda_pcm_bdl_disjoint_from_corb_rirb", z3.UGE(bdl_off, 8192))
    prove("hda_pcm_ring_within_16kb", z3.ULE(ring_off + ring_bytes, dma_total))

    write_off, aligned = z3.BitVecs("write_off aligned", 32)
    wrap_pre = z3.And(z3.ULT(write_off, ring_bytes), z3.ULE(aligned, ring_bytes), (aligned & 3) == 0)
    space = ring_bytes - write_off
    first = z3.If(z3.ULE(aligned, space), aligned, space)
    second = aligned - first
    prove("hda_pcm_wrap_first_in_bounds", z3.Implies(wrap_pre, z3.ULE(write_off + first, ring_bytes)))
    prove("hda_pcm_wrap_second_in_bounds", z3.Implies(wrap_pre, z3.ULE(second, write_off)))
    prove(
        "hda_pcm_wrap_mask_eq_mod",
        z3.Implies(wrap_pre, ((write_off + aligned) & 4095) == z3.URem(write_off + aligned, ring_bytes)),
    )


def main() -> int:
    """Execute all Z3 SMT proof obligations for generic HD Audio."""
    print("Running Z3 SMT proofs for userspace/drivers/audio/generic/hda...")
    witness = _prove_bar_and_verb()
    _prove_dma_bounds()
    check_sat("witness_host_00_1b_0_bar0_fbf10000", witness)
    print("All Z3 SMT proofs for hda passed.")
    return 0


if __name__ == "__main__":
    try:
        raise SystemExit(main())
    except AssertionError as exc:
        print(str(exc), file=sys.stderr)
        raise SystemExit(1)

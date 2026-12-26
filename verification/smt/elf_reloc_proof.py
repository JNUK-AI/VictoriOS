#!/usr/bin/env python3
"""Z3 SMT proof of ELF64 segment bounds and x86_64 relocation arithmetic invariants."""

import sys
import z3


def prove_unsat(name: str, formula: z3.BoolRef) -> None:
    solver = z3.Solver()
    solver.add(formula)
    result = solver.check()
    if result != z3.unsat:
        print(f"[FAIL] {name}: expected unsat, got {result}", file=sys.stderr)
        if result == z3.sat:
            print(f"       counterexample: {solver.model()}", file=sys.stderr)
        sys.exit(1)
    print(f"[PASS] {name}")


def _check_witness(name: str, expr: z3.BoolRef) -> None:
    ws = z3.Solver()
    ws.add(expr)
    if ws.check() != z3.sat:
        print(f"[FAIL] {name}: expected sat", file=sys.stderr)
        sys.exit(1)
    print(f"[PASS] {name} (sat, non-vacuous)")


def _prove_segment_and_pc32() -> tuple[z3.BoolRef, z3.BitVecRef, z3.BitVecRef, z3.BitVecRef, z3.BoolRef, z3.BitVecRef, z3.BitVecRef, z3.BitVecRef]:
    # 1. ELF64 segment bounds: guarded arithmetic prevents wraparound and OOB reads.
    image_size = z3.BitVec("image_size", 64)
    offset = z3.BitVec("offset", 64)
    filesz = z3.BitVec("filesz", 64)
    memsz = z3.BitVec("memsz", 64)
    paddr = z3.BitVec("paddr", 64)
    max_u64 = z3.BitVecVal((1 << 64) - 1, 64)
    seg_pre = z3.And(
        z3.ULE(filesz, memsz),
        z3.ULE(offset, image_size),
        z3.ULE(filesz, image_size - offset),
        z3.ULE(paddr, max_u64 - memsz),
    )
    offset_end = z3.ZeroExt(1, offset) + z3.ZeroExt(1, filesz)
    paddr_end = z3.ZeroExt(1, paddr) + z3.ZeroExt(1, memsz)
    prove_unsat(
        "elf64_segment_bounds_no_overflow",
        z3.And(
            seg_pre,
            z3.Or(
                z3.UGT(offset_end, z3.ZeroExt(1, image_size)),
                z3.UGT(offset_end, z3.ZeroExt(1, max_u64)),
                z3.UGT(paddr_end, z3.ZeroExt(1, max_u64)),
            ),
        ),
    )
    # 2. PC32 / PLT32 signed truncation preserves value inside [INT32_MIN, INT32_MAX].
    sym_val = z3.BitVec("sym_val", 64)
    addend = z3.BitVec("addend", 64)
    place = z3.BitVec("place", 64)
    pc_delta = sym_val + addend - place
    int32_min = z3.BitVecVal(-(1 << 31), 64)
    int32_max = z3.BitVecVal((1 << 31) - 1, 64)
    in_i32 = z3.And(pc_delta >= int32_min, pc_delta <= int32_max)
    roundtrip_i32 = z3.SignExt(32, z3.Extract(31, 0, pc_delta))
    prove_unsat("reloc_pc32_roundtrip_exact", z3.And(in_i32, roundtrip_i32 != pc_delta))
    return seg_pre, filesz, memsz, offset, in_i32, sym_val, place, addend


def _prove_reloc_encoding_and_tls() -> tuple[z3.BoolRef, z3.BitVecRef, z3.BitVecRef, z3.BitVecRef]:
    # 3. 64-bit little-endian serialisation round-trips R_X86_64_64 and R_X86_64_RELATIVE.
    val64 = z3.BitVec("val64", 64)
    rebuilt = z3.Concat(*[z3.Extract(8 * i + 7, 8 * i, val64) for i in range(7, -1, -1)])
    prove_unsat("reloc_le64_roundtrip_lossless", rebuilt != val64)

    # 4. Variant-2 TLS R_X86_64_TPOFF64 stays strictly negative for valid TLS blocks.
    sym_tls_off = z3.BitVec("sym_tls_off", 64)
    tls_addend = z3.BitVec("tls_addend", 64)
    tp_offset = z3.BitVec("tp_offset", 64)
    zero = z3.BitVecVal(0, 64)
    tls_pre = z3.And(
        tp_offset < zero,
        z3.ULE(sym_tls_off, z3.BitVecVal(1 << 20, 64)),
        tls_addend >= zero,
        z3.ULE(tls_addend, z3.BitVecVal(1 << 20, 64)),
        sym_tls_off + tls_addend < -tp_offset,
    )
    tp_rel = tp_offset + sym_tls_off + tls_addend
    prove_unsat("reloc_tpoff64_variant2_strictly_negative", z3.And(tls_pre, tp_rel >= zero))
    return tls_pre, tp_offset, sym_tls_off, tls_addend


def main() -> int:
    """Run all Z3 proofs for ELF64 segment bounds and relocation arithmetic."""
    seg_pre, filesz, memsz, offset, in_i32, sym_val, place, addend = _prove_segment_and_pc32()
    tls_pre, tp_offset, sym_tls_off, tls_addend = _prove_reloc_encoding_and_tls()

    _check_witness("witness_valid_elf_segment", z3.And(seg_pre, filesz == 4096, memsz == 8192, offset == 64))
    _check_witness("witness_valid_pc32_reloc", z3.And(in_i32, sym_val == 0x402000, place == 0x401000, addend == -4))
    _check_witness("witness_valid_tpoff64", z3.And(tls_pre, tp_offset == -64, sym_tls_off == 16, tls_addend == 0))

    # 6. Overflow-safe R_X86_64_RELATIVE relocation target stays inside user canonical space.
    load_bias = z3.BitVec("load_bias", 64)
    rel_addend = z3.BitVec("rel_addend", 64)
    user_lim = z3.BitVecVal(0x0000800000000000, 64)
    rel_ok = z3.And(z3.ULT(load_bias, user_lim), z3.ULT(rel_addend, user_lim - load_bias))
    prove_unsat("reloc_relative_no_wrap_into_kernel", z3.And(rel_ok, z3.UGE(load_bias + rel_addend, user_lim)))

    print("[PASS] elf_reloc_proof: all Z3 invariants and witnesses verified.")
    return 0


if __name__ == "__main__":
    raise SystemExit(main())

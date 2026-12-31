#!/usr/bin/env python3
"""Z3 SMT proof for userspace/libs/gguf bounds, alignment, and shard safety."""

from __future__ import annotations

import sys
import z3

QK_K = 256
QK2_0 = 64
Q2_0_BYTES = 18
GGUF_VERSION = 3


def prove(name: str, prop: z3.BoolRef) -> None:
    s = z3.Solver()
    s.add(z3.Not(prop))
    if s.check() != z3.unsat:
        raise AssertionError(f"SMT proof FAILED for {name}")
    print(f"  [PASS] {name} (unsat)")


def check_sat(name: str, expr: z3.BoolRef) -> None:
    s = z3.Solver()
    s.add(expr)
    if s.check() != z3.sat:
        raise AssertionError(f"Non-vacuity check FAILED for {name}")
    print(f"  [PASS] {name} (sat, non-vacuous)")


def main() -> int:
    # Overflow-safe tensor span check inside mapped file.
    file_size = z3.BitVec("file_size", 64)
    offset = z3.BitVec("offset", 64)
    byte_size = z3.BitVec("byte_size", 64)
    in_bounds = z3.And(z3.ULE(offset, file_size), z3.ULE(byte_size, file_size - offset))
    prove(
        "tensor_span_no_wrap_or_oob",
        z3.Implies(
            in_bounds,
            z3.ULE(z3.ZeroExt(1, offset) + z3.ZeroExt(1, byte_size), z3.ZeroExt(1, file_size)),
        ),
    )

    # Super-block alignment: QK_K = 256 divides row elements cleanly.
    row_elems = z3.BitVec("row_elems", 64)
    blocks = z3.UDiv(row_elems, z3.BitVecVal(QK_K, 64))
    aligned = (row_elems & z3.BitVecVal(QK_K - 1, 64)) == 0
    prove("qkk_blocks_exact_when_aligned", z3.Implies(aligned, blocks * QK_K == row_elems))

    # Small-block alignment: QK2_0 = 64 divides row elements cleanly and yields 18-byte blocks.
    q20_blocks = z3.UDiv(row_elems, z3.BitVecVal(QK2_0, 64))
    q20_aligned = (row_elems & z3.BitVecVal(QK2_0 - 1, 64)) == 0
    prove("q20_blocks_exact_when_aligned", z3.Implies(q20_aligned, q20_blocks * QK2_0 == row_elems))
    q20_bytes = q20_blocks * z3.BitVecVal(Q2_0_BYTES, 64)
    prove(
        "q20_bytes_no_overflow_for_bounded_row",
        z3.Implies(z3.And(q20_aligned, z3.ULE(row_elems, z3.BitVecVal(1 << 40, 64))), z3.ULE(q20_bytes, row_elems)),
    )

    # Header version and shard index invariants.
    version = z3.Int("version")
    split_no = z3.Int("split_no")
    split_count = z3.Int("split_count")
    valid_shard = z3.And(version == GGUF_VERSION, split_count >= 1, split_no >= 0, split_no < split_count)
    prove("shard_index_strictly_bounded", z3.Implies(valid_shard, z3.And(split_no >= 0, split_no <= split_count - 1)))

    check_sat("witness_valid_tensor_span", z3.And(in_bounds, file_size == 4096, offset == 512, byte_size == 1024))
    check_sat("witness_valid_shard", z3.And(valid_shard, split_count == 4, split_no == 2))
    print("All Z3 SMT proofs for gguf passed.")
    return 0


if __name__ == "__main__":
    raise SystemExit(main())

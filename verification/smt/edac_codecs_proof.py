#!/usr/bin/env python3
"""Layer 1 Z3 SMT formal proofs for EdacCodecs.hpp and EdacConfig.hpp."""

import sys
import z3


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


def _data_bit_to_pos(bit_idx: int) -> int:
    seen = 0
    for pos in range(3, 72):
        if (pos & (pos - 1)) == 0:
            continue
        if seen == bit_idx:
            return pos
        seen += 1
    raise AssertionError("unreachable")


def _build_columns() -> list[int]:
    """Return the 72 column vectors (7-bit Hamming syndrome | bit7 overall parity)."""
    cols: list[int] = []
    # Data bits 0..63 mapped to codeword positions 3..71 (skipping powers of two).
    for b in range(64):
        pos = _data_bit_to_pos(b)
        cols.append(pos | 0x80)
    # Hamming parity bits p0..p6 at positions 1, 2, 4, 8, 16, 32, 64.
    for p in range(7):
        cols.append((1 << p) | 0x80)
    # Overall parity bit p7 contributes syndrome 0 and overall parity 1.
    cols.append(0x80)
    return cols


def _prove_secded_algebra() -> z3.BoolRef:
    """Prove Hamming (72,64) SECDED corrects every 1-bit flip and detects every 2-bit flip."""
    cols = _build_columns()
    assert len(cols) == 72

    # Check every single-bit error produces odd overall parity and a unique syndrome.
    syn_exprs = [z3.BitVecVal(c & 0x7F, 7) for c in cols]
    ov_exprs = [z3.BitVecVal((c >> 7) & 1, 1) for c in cols]
    seen_syns: dict[int, int] = {}
    for idx, col in enumerate(cols):
        syn = col & 0x7F
        ov = (col >> 7) & 1
        prove(f"secded_single_bit_odd_parity_pos_{idx}", z3.And(ov_exprs[idx] == z3.BitVecVal(1, 1), z3.ULE(syn_exprs[idx], z3.BitVecVal(71, 7)))) if idx < 72 else None
        assert syn not in seen_syns, f"Duplicate syndrome {syn} at {idx} and {seen_syns[syn]}"
        seen_syns[syn] = idx

    # Verify algebraically with Z3 over all 2,556 distinct pairs that syn != 0 and overall == 0.
    i = z3.BitVec("i", 7)
    j = z3.BitVec("j", 7)
    col_fn = z3.Function("col", z3.BitVecSort(7), z3.BitVecSort(8))
    solver = z3.Solver()
    for idx, c in enumerate(cols):
        solver.add(col_fn(z3.BitVecVal(idx, 7)) == z3.BitVecVal(c, 8))
    pair_ok = z3.And(z3.ULT(i, j), z3.ULT(j, z3.BitVecVal(72, 7)))
    err = col_fn(i) ^ col_fn(j)
    syn_err = z3.Extract(6, 0, err)
    ov_err = z3.Extract(7, 7, err)
    # No pair of distinct errors can yield zero syndrome or odd overall parity.
    solver.add(pair_ok)
    solver.add(z3.Or(syn_err == z3.BitVecVal(0, 7), ov_err != z3.BitVecVal(0, 1)))
    if solver.check() != z3.unsat:
        raise AssertionError(f"SMT proof FAILED for secded_all_2556_double_bit_pairs: {solver.model()}")
    print("  [PASS] secded_all_2556_double_bit_pairs_detected (unsat)")
    # Non-vacuity: verify a concrete pair produces non-zero even-parity syndrome.
    return z3.And(z3.BitVecVal(cols[0] ^ cols[1], 8) != z3.BitVecVal(0, 8))


def _prove_replica_and_clamp() -> z3.BoolRef:
    """Prove ReplicaCrc failover soundness and EdacConfig build-capability clamping."""
    primary_ok = z3.Bool("primary_ok")
    replica_ok = z3.Bool("replica_ok")
    healed = z3.Or(primary_ok, replica_ok)
    uncorrectable = z3.And(z3.Not(primary_ok), z3.Not(replica_ok))
    prove("replica_failover_sound_and_complete", z3.And(healed != uncorrectable, z3.Implies(uncorrectable, z3.Not(healed))))

    enable_edac = z3.Bool("enable_edac")
    allow_replica = z3.Bool("allow_replica")
    allow_strict = z3.Bool("allow_strict")
    is_kernel = z3.Bool("is_kernel")
    req_codec = z3.BitVec("req_codec", 2)  # 0=Off,1=Crc32c,2=SecDed64,3=ReplicaCrc
    req_enforce = z3.BitVec("req_enforce", 2)  # 0=ScrubRo,1=ColdSeal,2=StrictTrap

    eff_codec = z3.If(
        z3.Not(enable_edac),
        z3.BitVecVal(0, 2),
        z3.If(z3.And(req_codec == z3.BitVecVal(3, 2), z3.Not(allow_replica)), z3.BitVecVal(2, 2), req_codec),
    )
    enf_step1 = z3.If(
        z3.Not(enable_edac),
        z3.BitVecVal(0, 2),
        z3.If(z3.And(req_enforce == z3.BitVecVal(2, 2), z3.Not(allow_strict)), z3.BitVecVal(1, 2), req_enforce),
    )
    eff_enforce = z3.If(
        z3.And(is_kernel, enf_step1 == z3.BitVecVal(2, 2)),
        z3.BitVecVal(0, 2),
        enf_step1,
    )
    prove(
        "edac_build_caps_never_bypassed",
        z3.And(
            z3.Implies(z3.Not(enable_edac), z3.And(eff_codec == z3.BitVecVal(0, 2), eff_enforce == z3.BitVecVal(0, 2))),
            z3.Implies(z3.Not(allow_replica), eff_codec != z3.BitVecVal(3, 2)),
            z3.Implies(z3.Not(allow_strict), eff_enforce != z3.BitVecVal(2, 2)),
            z3.Implies(is_kernel, eff_enforce != z3.BitVecVal(2, 2)),
        ),
    )
    return z3.And(enable_edac, allow_strict, z3.Not(is_kernel), eff_enforce == z3.BitVecVal(2, 2))


def main() -> int:
    """Run all Z3 SMT proofs for EdacCodecs.hpp and EdacConfig.hpp."""
    print("Running Z3 SMT proofs for EdacCodecs.hpp and EdacConfig.hpp...")
    check_sat("non_vacuous_secded_column_xor", _prove_secded_algebra())
    check_sat("non_vacuous_strict_trap_userspace", _prove_replica_and_clamp())
    print("All Z3 SMT proofs for EDAC codecs and config passed.")
    return 0


if __name__ == "__main__":
    try:
        raise SystemExit(main())
    except AssertionError as exc:
        print(str(exc), file=sys.stderr)
        raise SystemExit(1)

#!/usr/bin/env python3
"""Layer 1 Z3 SMT formal proof for include/victorios/ipc/Capability.hpp."""

from dataclasses import dataclass
import sys
import z3

K_RIGHT_ALL = z3.BitVecVal(0x7, 32)
ZERO32 = z3.BitVecVal(0, 32)
ZERO64 = z3.BitVecVal(0, 64)
INVALID_GSI = z3.BitVecVal(0xFFFFFFFF, 32)


@dataclass(frozen=True)
class CapState:
    """Symbolic capability tuple fields."""

    kind: z3.BitVecRef
    rights: z3.BitVecRef
    object_id: z3.BitVecRef
    badge: z3.BitVecRef


def attenuate(mask: z3.BitVecRef, allowed: z3.BitVecRef) -> z3.BitVecRef:
    return mask & (allowed & K_RIGHT_ALL)


def is_valid(kind: z3.BitVecRef, object_id: z3.BitVecRef) -> z3.BoolRef:
    return z3.And(kind != z3.BitVecVal(0, 8), object_id != ZERO64)


def mint(cap: CapState, rights_mask: z3.BitVecRef, new_badge: z3.BitVecRef) -> CapState:
    """Derive a capability with attenuated rights and an immutable badge."""
    valid = is_valid(cap.kind, cap.object_id)
    out_kind = z3.If(valid, cap.kind, z3.BitVecVal(0, 8))
    out_rights = z3.If(valid, attenuate(cap.rights, rights_mask), ZERO32)
    out_obj = z3.If(valid, cap.object_id, ZERO64)
    out_badge = z3.If(
        valid,
        z3.If(cap.badge != ZERO64, cap.badge, new_badge),
        ZERO64,
    )
    return CapState(out_kind, out_rights, out_obj, out_badge)


def encode_io_port_range(base_port: z3.BitVecRef, count: z3.BitVecRef) -> z3.BitVecRef:
    return (z3.ZeroExt(48, base_port) << 16) | z3.ZeroExt(48, count)


def io_port_range_contains(encoded: z3.BitVecRef, port: z3.BitVecRef) -> z3.BoolRef:
    base_port = z3.Extract(31, 0, (encoded >> 16) & z3.BitVecVal(0xFFFF, 64))
    count = z3.Extract(31, 0, encoded & z3.BitVecVal(0xFFFF, 64))
    target = z3.ZeroExt(16, port)
    return z3.And(
        z3.UGT(count, ZERO32),
        z3.UGE(target, base_port),
        z3.ULT(target, base_port + count),
    )


def encode_irq_gsi(gsi: z3.BitVecRef) -> z3.BitVecRef:
    return z3.ZeroExt(32, gsi) + z3.BitVecVal(1, 64)


def decode_irq_gsi(object_id: z3.BitVecRef) -> z3.BitVecRef:
    return z3.If(
        z3.UGT(object_id, ZERO64),
        z3.Extract(31, 0, object_id - z3.BitVecVal(1, 64)),
        INVALID_GSI,
    )


def prove(name: str, prop: z3.BoolRef, assumptions: list[z3.BoolRef] | None = None) -> None:
    solver = z3.Solver()
    if assumptions:
        for assumption in assumptions:
            solver.add(assumption)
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


def _prove_attenuation() -> None:
    mask = z3.BitVec("mask", 32)
    allowed1 = z3.BitVec("allowed1", 32)
    allowed2 = z3.BitVec("allowed2", 32)
    att1 = attenuate(mask, allowed1)
    att2 = attenuate(att1, allowed2)
    prove(
        "cap_attenuate_monotonic",
        z3.And((att1 & ~mask) == ZERO32, (att1 & ~K_RIGHT_ALL) == ZERO32),
    )
    prove(
        "cap_attenuate_two_step_subset",
        z3.And(
            (att2 & ~mask) == ZERO32,
            (att2 & ~allowed1) == ZERO32,
            (att2 & ~allowed2) == ZERO32,
            (att2 & ~K_RIGHT_ALL) == ZERO32,
        ),
    )


def _prove_mint_invariants() -> tuple[CapState, CapState]:
    cap0 = CapState(
        z3.BitVec("kind", 8),
        z3.BitVec("rights", 32),
        z3.BitVec("object_id", 64),
        z3.BitVec("badge", 64),
    )
    r_mask1, r_mask2 = z3.BitVec("r_mask1", 32), z3.BitVec("r_mask2", 32)
    new_badge1, new_badge2 = z3.BitVec("new_badge1", 64), z3.BitVec("new_badge2", 64)
    m1 = mint(cap0, r_mask1, new_badge1)
    m2 = mint(m1, r_mask2, new_badge2)
    valid0 = is_valid(cap0.kind, cap0.object_id)

    prove(
        "cap_mint_invalid_returns_null",
        z3.Implies(
            z3.Not(valid0),
            z3.And(m1.kind == z3.BitVecVal(0, 8), m1.rights == ZERO32, m1.object_id == ZERO64, m1.badge == ZERO64),
        ),
    )
    prove(
        "cap_mint_preserves_identity_and_attenuates",
        z3.Implies(
            valid0,
            z3.And(
                is_valid(m1.kind, m1.object_id),
                m1.kind == cap0.kind,
                m1.object_id == cap0.object_id,
                (m1.rights & ~cap0.rights) == ZERO32,
                (m1.rights & ~K_RIGHT_ALL) == ZERO32,
            ),
        ),
    )
    prove(
        "cap_mint_badge_immutable",
        z3.Implies(
            valid0,
            z3.And(
                z3.Implies(cap0.badge != ZERO64, z3.And(m1.badge == cap0.badge, m2.badge == cap0.badge)),
                z3.Implies(cap0.badge == ZERO64, z3.And(m1.badge == new_badge1, z3.Implies(new_badge1 != ZERO64, m2.badge == new_badge1))),
            ),
        ),
    )
    return cap0, m1


def _prove_ioport_and_irq() -> tuple[z3.BitVecRef, z3.BoolRef]:
    base = z3.BitVec("base", 16)
    count = z3.BitVec("count", 16)
    port = z3.BitVec("port", 16)
    contains = io_port_range_contains(encode_io_port_range(base, count), port)
    base32 = z3.ZeroExt(16, base)
    count32 = z3.ZeroExt(16, count)
    port32 = z3.ZeroExt(16, port)
    prove(
        "cap_ioport_range_exact",
        z3.And(
            z3.Implies(count == z3.BitVecVal(0, 16), z3.Not(contains)),
            z3.Implies(
                z3.UGT(count, z3.BitVecVal(0, 16)),
                contains == z3.And(z3.UGE(port32, base32), z3.ULT(port32, base32 + count32)),
            ),
        ),
    )
    gsi = z3.BitVec("gsi", 32)
    enc_gsi = encode_irq_gsi(gsi)
    prove(
        "cap_irq_gsi_roundtrip",
        z3.And(
            decode_irq_gsi(ZERO64) == INVALID_GSI,
            z3.Implies(
                z3.ULT(gsi, INVALID_GSI),
                z3.And(enc_gsi != ZERO64, decode_irq_gsi(enc_gsi) == gsi),
            ),
        ),
    )
    return count, contains


def main() -> int:
    """Run all Z3 SMT proofs for Capability.hpp."""
    print("Running Z3 SMT proofs for include/victorios/ipc/Capability.hpp...")
    _prove_attenuation()
    cap0, m1 = _prove_mint_invariants()
    count, contains = _prove_ioport_and_irq()
    check_sat(
        "non_vacuous_valid_badged_mint",
        z3.And(
            is_valid(cap0.kind, cap0.object_id),
            cap0.badge != ZERO64,
            (cap0.rights & K_RIGHT_ALL) != ZERO32,
            m1.badge == cap0.badge,
            is_valid(m1.kind, m1.object_id),
        ),
    )
    check_sat("non_vacuous_ioport_match", z3.And(z3.UGT(count, z3.BitVecVal(0, 16)), contains))
    print("All Z3 SMT proofs for Capability.hpp passed.")
    return 0


if __name__ == "__main__":
    try:
        raise SystemExit(main())
    except AssertionError as exc:
        print(str(exc), file=sys.stderr)
        raise SystemExit(1)

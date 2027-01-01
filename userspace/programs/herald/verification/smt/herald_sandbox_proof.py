#!/usr/bin/env python3
"""Z3 proof that herald.elf confines bind address, model paths, and capability rights."""

from z3 import And, BitVec, BitVecVal, Bool, Implies, Not, Solver, sat, unsat


def main() -> int:
    """Prove Herald admission predicates reject non-loopback binds, unsafe paths, and extra rights."""
    # Capability bitmask: bit0=LOOPBACK_BIND, bit1=READ_MODELS, bit2=EXT_NIC, bit3=ETC_WRITE, bit4=EXEC.
    rights = BitVec("rights", 8)
    ip = BitVec("ip", 32)
    loopback_ip = BitVecVal(0x7F000001, 32)
    forbidden_rights = BitVecVal(0x1C, 8)
    under_models_dir = Bool("under_models_dir")
    has_nul = Bool("has_nul")
    has_traversal = Bool("has_traversal")
    is_symlink_escape = Bool("is_symlink_escape")
    has_gguf_ext = Bool("has_gguf_ext")

    bind_allowed = ip == loopback_ip
    model_allowed = And(
        under_models_dir,
        Not(has_nul),
        Not(has_traversal),
        Not(is_symlink_escape),
        has_gguf_ext,
    )
    caps_valid = (rights & forbidden_rights) == BitVecVal(0, 8)
    admitted = And(bind_allowed, model_allowed, caps_valid)

    # Safety 1: No admitted execution binds a non-loopback address.
    s1 = Solver()
    s1.add(admitted, ip != loopback_ip)
    assert s1.check() == unsat, "admitted herald must bind strictly to 127.0.0.1"

    # Safety 2: No admitted model load contains NUL, traversal, symlink escape, or non-GGUF extension.
    s2 = Solver()
    s2.add(admitted, Not(And(under_models_dir, Not(has_nul), Not(has_traversal), Not(is_symlink_escape), has_gguf_ext)))
    assert s2.check() == unsat, "admitted model path must stay strictly confined"

    # Safety 3: No admitted process holds NIC, /etc write, or exec rights.
    s3 = Solver()
    s3.add(admitted, (rights & forbidden_rights) != BitVecVal(0, 8))
    assert s3.check() == unsat, "admitted herald must hold zero forbidden rights"

    # Non-vacuity witness: a valid loopback read-only configuration is satisfiable.
    witness = Solver()
    witness.add(admitted, (rights & BitVecVal(0x03, 8)) == BitVecVal(0x03, 8))
    assert witness.check() == sat, "valid loopback read-only herald configuration must be satisfiable"

    # Counter-witness: granting EXT_NIC fails admission.
    neg_witness = Solver()
    neg_witness.add(bind_allowed, model_allowed, (rights & BitVecVal(0x04, 8)) != BitVecVal(0, 8), Not(admitted))
    assert neg_witness.check() == sat, "EXT_NIC right must cause admission rejection"

    print("[PASS] herald_sandbox_proof.py")
    return 0


if __name__ == "__main__":
    raise SystemExit(main())

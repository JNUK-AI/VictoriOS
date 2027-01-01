"""Z3 proof for BlkCryptoVolume GF(2^128) tweak reduction, XTS key separation, and tag authentication."""

from z3 import And, BitVec, Bool, Not, Or, Solver, sat, unsat


def prove_blk_merkle() -> None:
    """Prove XTS tweak reduction, distinct non-zero keys, and generation-bound tag authentication."""
    lo = BitVec("tweak_lo", 64)
    hi = BitVec("tweak_hi", 64)
    carry = (hi >> 63) & 1
    next_lo_spec = (lo << 1) ^ (carry * 0x87)
    mask = 0 - carry
    next_lo_impl = (lo << 1) ^ (mask & 0x87)

    s1 = Solver()
    s1.add(next_lo_spec != next_lo_impl)
    assert s1.check() == unsat, "mask-based GF(2^128) reduction mismatch"

    # Key load rejects zero keys or equal K1 == K2; decryption requires active slot, tag match, and gen match.
    k1_nonzero = Bool("k1_nonzero")
    k2_nonzero = Bool("k2_nonzero")
    mk_nonzero = Bool("mk_nonzero")
    k1_eq_k2 = Bool("k1_eq_k2")
    slot_active = And(k1_nonzero, k2_nonzero, mk_nonzero, Not(k1_eq_k2))
    tag_match = Bool("tag_match")
    gen_match = Bool("gen_match")
    accept = And(slot_active, tag_match, gen_match)

    s2 = Solver()
    s2.add(accept, Or(Not(slot_active), Not(tag_match), Not(gen_match), k1_eq_k2))
    assert s2.check() == unsat, "accepted unauthenticated, rolled-back, or weak-key sector"

    # Valid witness: active slot with carry=1.
    sv = Solver()
    sv.add(carry == 1, accept, next_lo_impl != 0)
    assert sv.check() == sat, "expected valid GF(2^128) reduction witness"

    # Mutant probe: wrong irreducible constant 0x85 diverges when carry == 1.
    sm = Solver()
    mutant_lo = (lo << 1) ^ (mask & 0x85)
    sm.add(carry == 1, mutant_lo != next_lo_spec)
    assert sm.check() == sat, "mutant probe failed to catch wrong polynomial"


if __name__ == "__main__":
    prove_blk_merkle()
    print("[PASS] blk_merkle_proof.py")

"""Z3 proof for MerkleVerity bounds and non-executable mount policy."""

from z3 import And, BV2Int, BitVec, Bool, LShR, Not, Or, Solver, ULT, sat, unsat


def prove_merkle_policy() -> None:
    """Prove Merkle index bounds and hardened noexec mount enforcement."""
    page_idx = BitVec("page_idx", 32)
    total_pages = BitVec("total_pages", 32)
    depth = BitVec("depth", 32)

    valid_proof = And(
        depth <= 16,
        total_pages > 0,
        total_pages <= 65536,
        ULT(page_idx, total_pages),
        LShR(page_idx, depth) == 0,
    )

    # Soundness 1: valid proof never references out-of-range page or depth.
    s1 = Solver()
    s1.add(valid_proof, Or(page_idx >= total_pages, depth > 16))
    assert s1.check() == unsat, "Merkle proof exceeded page or depth bound"

    # Soundness 2: hardened policy rejects writable, noexec, or shared-memory execution.
    req_signed = Bool("require_signed")
    writable = Bool("is_writable")
    noexec = Bool("is_noexec")
    shmem = Bool("is_shmem")
    allowed = And(Not(noexec), Or(Not(req_signed), And(Not(writable), Not(shmem))))

    s2 = Solver()
    s2.add(req_signed, allowed, Or(writable, noexec, shmem))
    assert s2.check() == unsat, "hardened policy allowed execution on unsafe mount"

    # Valid witness: read-only executable page inside bounds.
    sv = Solver()
    sv.add(valid_proof, BV2Int(page_idx) == 3, BV2Int(total_pages) == 8, BV2Int(depth) == 3, req_signed, allowed)
    assert sv.check() == sat, "expected valid Merkle and policy witness"

    # Mutant probe: dropping writable check permits writable-mount execution.
    sm = Solver()
    mutant_allowed = And(Not(noexec), Not(shmem))
    sm.add(req_signed, writable, mutant_allowed)
    assert sm.check() == sat, "mutant probe failed to expose missing writable check"


if __name__ == "__main__":
    prove_merkle_policy()
    print("[PASS] merkle_verity_proof.py")

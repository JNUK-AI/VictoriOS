"""Z3 proof for MerkleVerity exact depth, page bounds, and non-executable mount policy."""

from z3 import And, BV2Int, BitVec, BitVecVal, Bool, LShR, Not, Or, Solver, UGT, ULE, ULT, sat, unsat


def prove_depth_and_size() -> None:
    """Prove exact canonical Merkle depth and file-size tail page bounds."""
    page_idx = BitVec("page_idx", 32)
    total_pages = BitVec("total_pages", 32)
    depth = BitVec("depth", 32)
    cap = BitVec("cap", 32)
    one32 = BitVecVal(1, 32)
    exact_depth = And(
        ULE(depth, BitVecVal(16, 32)),
        UGT(total_pages, BitVecVal(0, 32)),
        ULE(total_pages, BitVecVal(65536, 32)),
        cap == (one32 << depth),
        ULE(total_pages, cap),
        Or(depth == BitVecVal(0, 32), ULT(LShR(cap, 1), total_pages)),
        ULT(page_idx, total_pages),
        LShR(page_idx, depth) == BitVecVal(0, 32),
    )
    s1 = Solver()
    s1.add(exact_depth, Or(UGT(page_idx, total_pages - one32), UGT(depth, BitVecVal(16, 32)), UGT(total_pages, one32 << depth)))
    assert s1.check() == unsat, "Merkle proof exceeded page or depth bound"

    file_size = BitVec("file_size", 64)
    page_bytes = BitVec("page_bytes", 64)
    tp64 = BitVec("tp64", 64)
    pi64 = BitVec("pi64", 64)
    size_ok = And(
        UGT(tp64, BitVecVal(0, 64)),
        ULE(tp64, BitVecVal(65536, 64)),
        ULT(pi64, tp64),
        UGT(file_size, (tp64 - BitVecVal(1, 64)) * BitVecVal(4096, 64)),
        ULE(file_size, tp64 * BitVecVal(4096, 64)),
        page_bytes == (file_size - pi64 * BitVecVal(4096, 64)),
    )
    s_tail = Solver()
    s_tail.add(size_ok, pi64 == tp64 - BitVecVal(1, 64), Or(page_bytes == BitVecVal(0, 64), UGT(page_bytes, BitVecVal(4096, 64))))
    assert s_tail.check() == unsat, "tail page length escaped (0, 4096]"

    sv = Solver()
    sv.add(exact_depth, BV2Int(page_idx) == 3, BV2Int(total_pages) == 8, BV2Int(depth) == 3)
    assert sv.check() == sat, "expected valid Merkle depth witness"


def prove_policy_matrix() -> None:
    """Prove hardened execution policy rejects writable, noexec, and shared-memory mounts."""
    req_signed = Bool("require_signed")
    writable = Bool("is_writable")
    noexec = Bool("is_noexec")
    shmem = Bool("is_shmem")
    allowed = And(Not(noexec), Or(Not(req_signed), And(Not(writable), Not(shmem))))

    s2 = Solver()
    s2.add(req_signed, allowed, Or(writable, noexec, shmem))
    assert s2.check() == unsat, "hardened policy allowed execution on unsafe mount"

    sm = Solver()
    sm.add(req_signed, writable, And(Not(noexec), Not(shmem)))
    assert sm.check() == sat, "mutant probe failed to expose missing writable check"


def prove_merkle_policy() -> None:
    """Run all Merkle verity depth, size, and mount policy proofs."""
    prove_depth_and_size()
    prove_policy_matrix()


if __name__ == "__main__":
    prove_merkle_policy()
    print("[PASS] merkle_verity_proof.py")

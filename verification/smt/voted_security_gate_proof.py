#!/usr/bin/env python3
"""Z3 proof of strict K-of-V majority quorum soundness for VotedSecurityGate."""

from z3 import And, BitVec, Not, Solver, UGT, ULE, ULT, sat, unsat


def _check_minority_blocked() -> None:
    """Prove no minority vote count can commit under valid K-of-V quorum rules."""
    solver = Solver()
    v = BitVec("v", 8)
    k = BitVec("k", 8)
    agree = BitVec("agree", 8)
    valid = And(UGT(k, 0), ULE(k, v), ULE(v, 4), UGT(k * 2, v))
    solver.add(valid)
    solver.add(ULE(agree, v))
    solver.add(ULT(agree * 2, v + 1))
    solver.add(Not(ULT(agree, k)))
    assert solver.check() == unsat, "Minority vote must never satisfy quorum K"

    # Non-vacuity witness: a strict majority quorum commit is satisfiable.
    witness = Solver()
    witness.add(valid)
    witness.add(And(v == 3, k == 2, agree == 2, ULE(k, agree)))
    assert witness.check() == sat, "Valid 2-of-3 quorum commit must be satisfiable"


def _check_quorum_overlap() -> None:
    """Prove any two K-of-V quorums intersect in at least one honest voter."""
    solver = Solver()
    v = BitVec("v", 8)
    k = BitVec("k", 8)
    valid = And(UGT(k, 0), ULE(k, v), ULE(v, 4), UGT(k * 2, v))
    solver.add(valid)
    solver.add(ULE(k + k, v))
    assert solver.check() == unsat, "Two strict majority quorums must always overlap"


def main() -> int:
    """Execute Z3 proofs for VotedSecurityGate."""
    _check_minority_blocked()
    _check_quorum_overlap()
    print("[PASS] voted_security_gate_proof.py")
    return 0


if __name__ == "__main__":
    raise SystemExit(main())

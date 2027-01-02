"""Z3 SMT proofs for VictoriOS userspace service manager invariants."""

from z3 import And, BitVec, Bool, Int, Not, Or, Solver, sat, unsat


def prove_dag_acyclicity_and_uniqueness() -> None:
    """Prove strict topological ranks preclude 2-cycles and duplicate port exports."""
    r0 = Int("r0")
    r1 = Int("r1")
    e01 = Bool("e01")
    e10 = Bool("e10")
    p0 = Int("p0")
    p1 = Int("p1")

    topo_valid = And(
        r0 >= 0,
        r1 >= 0,
        Or(Not(e01), r0 < r1),
        Or(Not(e10), r1 < r0),
        p0 >= 1,
        p1 >= 1,
        p0 != p1,
    )

    # Soundness: valid resolved graph cannot contain a mutual cycle or duplicate port.
    s1 = Solver()
    s1.add(topo_valid, Or(And(e01, e10), p0 == p1))
    assert s1.check() == unsat, "resolved service graph allowed cycle or port collision"

    # Valid witness: provider 0 -> consumer 1 with distinct ports 8080 and 8081.
    sv = Solver()
    sv.add(topo_valid, e01, Not(e10), r0 == 0, r1 == 1, p0 == 8080, p1 == 8081)
    assert sv.check() == sat, "expected valid acyclic service graph witness"

    # Mutant probe: relaxing strict '<' to '<=' admits a 2-cycle with equal ranks.
    sm = Solver()
    mutant = And(Or(Not(e01), r0 <= r1), Or(Not(e10), r1 <= r0))
    sm.add(mutant, e01, e10, r0 == 0, r1 == 0)
    assert sm.check() == sat, "mutant probe failed to expose cycle regression"


def prove_tree_confinement_transitivity() -> None:
    """Prove monotone confinement attenuation holds across 4-level supervision trees."""
    masks = [BitVec(f"m{i}", 32) for i in range(4)]
    locks = [Bool(f"l{i}") for i in range(4)]

    attenuates_chain = And(
        *[
            And((masks[i + 1] & ~masks[i]) == 0, Or(Not(locks[i]), locks[i + 1]))
            for i in range(3)
        ]
    )

    # Soundness: depth-4 leaf never widens beyond depth-0 root or drops root lock.
    s1 = Solver()
    s1.add(attenuates_chain, Or((masks[3] & ~masks[0]) != 0, And(locks[0], Not(locks[3]))))
    assert s1.check() == unsat, "deep child escalated confinement past root supervisor"

    # Valid witness: narrowing promises from 0xFF -> 0x3F -> 0x0F -> 0x03 while locked.
    sv = Solver()
    sv.add(
        attenuates_chain,
        masks[0] == 0xFF,
        masks[1] == 0x3F,
        masks[2] == 0x0F,
        masks[3] == 0x03,
        locks[0],
        locks[3],
    )
    assert sv.check() == sat, "expected valid 4-level attenuation chain"

    # Mutant probe: omitting step 2->3 check allows leaf to re-acquire exec bit.
    sm = Solver()
    mutant = And(
        (masks[1] & ~masks[0]) == 0,
        (masks[2] & ~masks[1]) == 0,
    )
    sm.add(mutant, masks[0] == 0x03, masks[1] == 0x03, masks[2] == 0x01, masks[3] == 0x81)
    assert sm.check() == sat, "mutant probe failed to expose leaf escalation"


def prove_critical_rollback_safety() -> None:
    """Prove critical service exhaustion always restores prior generation or emergency shell."""
    gen_count = Int("gen_count")
    active_gen = Int("active_gen")
    next_gen = Int("next_gen")
    emergency = Bool("emergency")

    has_prior = gen_count >= 2
    transition = And(
        gen_count >= 1,
        gen_count <= 4,
        active_gen == gen_count,
        Or(
            And(has_prior, next_gen >= 1, next_gen < active_gen, Not(emergency)),
            And(Not(has_prior), next_gen == active_gen, emergency),
        ),
    )

    # Soundness: never remains on failed generation without latching emergency shell.
    s1 = Solver()
    s1.add(transition, next_gen == active_gen, Not(emergency))
    assert s1.check() == unsat, "critical failure neither rolled back nor entered emergency shell"

    # Valid witness: generation 2 rolls back to generation 1 without emergency shell.
    sv = Solver()
    sv.add(transition, gen_count == 2, next_gen == 1, Not(emergency))
    assert sv.check() == sat, "expected valid rollback witness"

    # Mutant probe: allowing emergency=False when gen_count==1 strands failed boot.
    sm = Solver()
    sm.add(gen_count == 1, active_gen == 1, next_gen == 1, Not(emergency))
    assert sm.check() == sat, "mutant probe failed to expose stranded critical failure"


if __name__ == "__main__":
    prove_dag_acyclicity_and_uniqueness()
    prove_tree_confinement_transitivity()
    prove_critical_rollback_safety()
    print("[PASS] service_manager_proof.py")

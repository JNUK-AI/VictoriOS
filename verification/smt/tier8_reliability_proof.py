#!/usr/bin/env python3
"""Z3 SMT real-arithmetic proofs for VictoriOS Tier T8 CTMC, FIT, and MTTDL bounds."""

from __future__ import annotations

import sys
import z3


def prove_unsat(name: str, formula: z3.BoolRef) -> None:
    """Assert that a negated safety or identity formula is unsatisfiable in Z3."""
    solver = z3.Solver()
    solver.add(formula)
    res = solver.check()
    if res != z3.unsat:
        detail = solver.model() if res == z3.sat else ""
        print(f"  [FAIL] {name}: expected unsat, got {res} ({detail})", file=sys.stderr)
        sys.exit(1)
    print(f"  [PASS] {name} (unsat)")


def prove_sat(name: str, formula: z3.BoolRef) -> None:
    """Assert that a witness formula is satisfiable to prevent vacuous proofs."""
    solver = z3.Solver()
    solver.add(formula)
    res = solver.check()
    if res != z3.sat:
        print(f"  [FAIL] {name}: expected sat witness, got {res}", file=sys.stderr)
        sys.exit(1)
    print(f"  [PASS] {name} (sat, non-vacuous)")


def prove_standby_111_and_ccf() -> None:
    """Prove Active-Standby (1, 1, 1) balance identity, gain, and beta-factor ceiling."""
    lam, mu, beta, m2, m1 = z3.Reals("lam mu beta m2 m1")
    pos = z3.And(lam > 0, mu > 0)
    ind_eqs = z3.And(2 * lam * (m2 - m1) == 1, -mu * m2 + (lam + mu) * m1 == 1)
    prove_unsat(
        "standby_111_closed_form",
        z3.And(pos, ind_eqs, 2 * lam * lam * m2 != 3 * lam + mu),
    )
    prove_unsat(
        "standby_111_beats_single",
        z3.And(pos, ind_eqs, z3.Not(lam * m2 > 1)),
    )
    prove_sat(
        "non_vacuous_standby_111_ind",
        z3.And(pos, ind_eqs, lam == z3.Q(1, 100), mu == 1),
    )
    ccf_domain = z3.And(lam > 0, mu > 0, beta > 0, beta < 1)
    ind_r = (1 - beta) * lam
    ccf_r = beta * lam
    ccf_eqs = z3.And(
        (2 * ind_r + ccf_r) * m2 - 2 * ind_r * m1 == 1,
        -mu * m2 + (ind_r + ccf_r + mu) * m1 == 1,
    )
    prove_unsat(
        "standby_111_ccf_ceiling",
        z3.And(ccf_domain, ccf_eqs, z3.Not(ccf_r * m2 < 1)),
    )
    prove_sat(
        "non_vacuous_standby_111_ccf",
        z3.And(ccf_domain, ccf_eqs, lam == z3.Q(1, 100), mu == 1, beta == z3.Q(1, 100)),
    )


def prove_tmr_320_and_ccf() -> None:
    """Prove TMR (3, 2, 0) balance identity, gain under fast repair, and beta ceiling."""
    lam, mu, beta, m3, m2 = z3.Reals("t_lam t_mu t_beta m3 m2")
    pos = z3.And(lam > 0, mu > 0)
    ind_eqs = z3.And(3 * lam * (m3 - m2) == 1, -mu * m3 + (2 * lam + mu) * m2 == 1)
    prove_unsat(
        "tmr_320_closed_form",
        z3.And(pos, ind_eqs, 6 * lam * lam * m3 != 5 * lam + mu),
    )
    prove_unsat(
        "tmr_320_beats_single_fast_repair",
        z3.And(pos, mu > lam, ind_eqs, z3.Not(lam * m3 > 1)),
    )
    prove_sat(
        "non_vacuous_tmr_320_ind",
        z3.And(pos, mu > lam, ind_eqs, lam == z3.Q(1, 100), mu == 1),
    )
    ccf_domain = z3.And(lam > 0, mu > 0, beta > 0, beta < 1)
    ind_r = (1 - beta) * lam
    ccf_r = beta * lam
    ccf_eqs = z3.And(
        (3 * ind_r + ccf_r) * m3 - 3 * ind_r * m2 == 1,
        -mu * m3 + (2 * ind_r + ccf_r + mu) * m2 == 1,
    )
    prove_unsat(
        "tmr_320_ccf_ceiling",
        z3.And(ccf_domain, ccf_eqs, z3.Not(ccf_r * m3 < 1)),
    )
    prove_sat(
        "non_vacuous_tmr_320_ccf",
        z3.And(ccf_domain, ccf_eqs, lam == z3.Q(1, 100), mu == 1, beta == z3.Q(1, 100)),
    )


def prove_tmr_321_ccf() -> None:
    """Prove 3-state TMR+Standby (3, 2, 1) respects the common-cause beta ceiling."""
    lam, mu, beta, m4, m3, m2 = z3.Reals("s_lam s_mu s_beta m4 m3 m2")
    ccf_domain = z3.And(lam > 0, mu > 0, beta > 0, beta < 1)
    ind_r = (1 - beta) * lam
    ccf_r = beta * lam
    ccf_eqs = z3.And(
        (4 * ind_r + ccf_r) * m4 - 4 * ind_r * m3 == 1,
        -mu * m4 + (3 * ind_r + ccf_r + mu) * m3 - 3 * ind_r * m2 == 1,
        -mu * m3 + (2 * ind_r + ccf_r + mu) * m2 == 1,
    )
    prove_unsat(
        "tmr_321_ccf_ceiling",
        z3.And(ccf_domain, ccf_eqs, z3.Not(ccf_r * m4 < 1)),
    )
    prove_sat(
        "non_vacuous_tmr_321_ccf",
        z3.And(ccf_domain, ccf_eqs, lam == z3.Q(1, 100), mu == 1, beta == z3.Q(1, 100)),
    )


def prove_secded_ctmc_and_bounds() -> None:
    """Prove SecDed64 2-state CTMC closed form and periodic-scrub bounding inequalities."""
    lam_b, mu_s, interval, m0, m1 = z3.Reals("lam_b mu_s interval m0 m1")
    pos = z3.And(lam_b > 0, mu_s > 0, interval > 0, mu_s * interval == 1)
    secded_eqs = z3.And(
        72 * lam_b * (m0 - m1) == 1,
        -mu_s * m0 + (71 * lam_b + mu_s) * m1 == 1,
    )
    prove_unsat(
        "secded_2state_closed_form",
        z3.And(pos, secded_eqs, 5112 * lam_b * lam_b * m0 != 143 * lam_b + mu_s),
    )
    prove_unsat(
        "secded_ctmc_rate_below_asymp",
        z3.And(pos, secded_eqs, z3.Not(5112 * lam_b * lam_b * interval * m0 > 1)),
    )
    prove_unsat(
        "secded_ctmc_upper_bounds_periodic",
        z3.And(pos, secded_eqs, 143 * lam_b * interval < 1, z3.Not(2556 * lam_b * lam_b * interval * m0 < 1)),
    )
    prove_sat(
        "non_vacuous_secded_2state",
        z3.And(pos, secded_eqs, lam_b == z3.Q(1, 1000), interval == z3.Q(1, 100)),
    )


def main() -> int:
    """Execute all Tier T8 Z3 real-arithmetic reliability proofs."""
    print("Running Z3 SMT proofs for Tier T8 CTMC, FIT, and MTTDL reliability bounds...")
    prove_standby_111_and_ccf()
    prove_tmr_320_and_ccf()
    prove_tmr_321_ccf()
    prove_secded_ctmc_and_bounds()
    print("All Z3 SMT proofs for Tier T8 quantitative reliability passed.")
    return 0


if __name__ == "__main__":
    raise SystemExit(main())

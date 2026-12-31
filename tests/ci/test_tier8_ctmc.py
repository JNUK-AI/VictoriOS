#!/usr/bin/env python3
"""Unit tests for the VictoriOS Tier T8 exact-rational CTMC solver and verifier."""

from __future__ import annotations

from decimal import Decimal
from fractions import Fraction
import pathlib
import sys
import tempfile
import unittest

REPO_ROOT = pathlib.Path(__file__).resolve().parent.parent.parent
TOOLS_DIR = REPO_ROOT / "tools"
if str(TOOLS_DIR) not in sys.path:
    sys.path.insert(0, str(TOOLS_DIR))

from tier8_ctmc import (  # noqa: E402
    RedundancyCtmcSpec,
    build_secded_ctmc,
    evaluate_secded_working_set,
    evaluate_vks_group,
    mttdl_to_fit,
    solve_linear_system_exact,
    solve_mttdl_exact,
    validate_ctmc_generator,
)
from verify_tier8_ctmc import _fmt_rate_tex, render_handbook_tables_tex, verify_all  # noqa: E402


class Tier8CtmcSolverTest(unittest.TestCase):
    """Test exact rational linear solving, CTMC validation, and reliability models."""

    def test_exact_linear_solver_and_errors(self) -> None:
        sol = solve_linear_system_exact(
            [[Fraction(2), Fraction(1)], [Fraction(1), Fraction(3)]],
            [Fraction(5), Fraction(5)],
        )
        self.assertEqual(sol, [Fraction(2), Fraction(1)])
        with self.assertRaises(ValueError):
            solve_linear_system_exact([[Fraction(1), Fraction(2)], [Fraction(2), Fraction(4)]], [Fraction(1), Fraction(2)])
        with self.assertRaises(ValueError):
            solve_linear_system_exact([[Fraction(1)]], [Fraction(1), Fraction(2)])

    def test_ctmc_generator_validation(self) -> None:
        with self.assertRaises(ValueError):
            validate_ctmc_generator([])
        with self.assertRaises(ValueError):
            validate_ctmc_generator([[Fraction(1)]])
        with self.assertRaises(ValueError):
            validate_ctmc_generator([[Fraction(-2), Fraction(-1)], [Fraction(1), Fraction(-2)]])
        with self.assertRaises(ValueError):
            validate_ctmc_generator([[Fraction(-1), Fraction(2)], [Fraction(0), Fraction(-1)]])
        with self.assertRaises(ValueError):
            validate_ctmc_generator([[Fraction(-1), Fraction(1)], [Fraction(1), Fraction(-1)]])

    def test_closed_form_identities(self) -> None:
        lam = Fraction(1, 10**4)
        mu = Fraction(1)
        self.assertEqual(evaluate_vks_group(RedundancyCtmcSpec(1, 1, 0, lam, mu)).mttdl_hours, Fraction(1) / lam)
        self.assertEqual(
            evaluate_vks_group(RedundancyCtmcSpec(1, 1, 1, lam, mu)).mttdl_hours,
            (3 * lam + mu) / (2 * lam * lam),
        )
        self.assertEqual(
            evaluate_vks_group(RedundancyCtmcSpec(3, 2, 0, lam, mu)).mttdl_hours,
            (5 * lam + mu) / (6 * lam * lam),
        )
        lam_b = Fraction(1, 10**11)
        interval = Fraction(1, 100)
        mu_s = Fraction(1) / interval
        self.assertEqual(
            solve_mttdl_exact(build_secded_ctmc(lam_b, interval)),
            (143 * lam_b + mu_s) / (5112 * lam_b * lam_b),
        )

    def test_vks_simplex_and_beta_ceiling(self) -> None:
        lam, mu, beta = Fraction(1, 10**4), Fraction(1), Fraction(1, 100)
        lock_q = evaluate_vks_group(RedundancyCtmcSpec(2, 2, 1, lam, mu, beta, simplex_fallback=False))
        lock_s = evaluate_vks_group(RedundancyCtmcSpec(2, 2, 1, lam, mu, beta, simplex_fallback=True))
        self.assertGreater(lock_s.mttdl_hours, lock_q.mttdl_hours)
        self.assertLess(lock_s.mttdl_hours, Fraction(1) / (beta * lam))
        self.assertEqual(lock_s.fit, mttdl_to_fit(lock_s.mttdl_hours))

        tmr_q = evaluate_vks_group(RedundancyCtmcSpec(3, 2, 1, lam, mu, Fraction(0), simplex_fallback=False))
        tmr_s = evaluate_vks_group(RedundancyCtmcSpec(3, 2, 1, lam, mu, Fraction(0), simplex_fallback=True))
        self.assertGreater(tmr_s.mttdl_hours, tmr_q.mttdl_hours)

    def test_secded_high_precision_no_underflow(self) -> None:
        res = evaluate_secded_working_set(Fraction(1, 10**11), Fraction(1, 100), 1 << 21)
        self.assertGreater(res.word_p_due_or_sdc, Decimal(0))
        self.assertGreater(res.word_p_sdc_upper, Decimal(0))
        self.assertLess(res.word_p_sdc_upper, res.word_p_due_or_sdc)
        self.assertGreater(res.periodic_due_per_year, Decimal("4.6e-11"))
        self.assertLess(res.periodic_due_per_year, Decimal("4.8e-11"))
        self.assertGreater(res.unprotected_flips_per_year, Decimal("11.7"))
        self.assertLess(res.unprotected_flips_per_year, Decimal("11.8"))
        self.assertGreater(res.codeword_flips_per_year, Decimal("13.2"))
        self.assertLess(res.codeword_flips_per_year, Decimal("13.3"))

        deep = evaluate_secded_working_set(Fraction(1, 10**25), Fraction(1), 1)
        expected_sdc = Decimal("59640e-75")
        self.assertLess(abs(deep.word_p_sdc_upper - expected_sdc) / expected_sdc, Decimal("1e-6"))

    def test_fail_closed_invalid_inputs(self) -> None:
        with self.assertRaises(ValueError):
            evaluate_vks_group(RedundancyCtmcSpec(4, 2, 0, Fraction(1, 100), Fraction(1)))
        with self.assertRaises(ValueError):
            evaluate_vks_group(RedundancyCtmcSpec(1, 1, 0, Fraction(1, 100), Fraction(-1)))
        with self.assertRaises(ValueError):
            mttdl_to_fit(Fraction(0))
        with self.assertRaises(ValueError):
            evaluate_secded_working_set(Fraction(1, 10**11), Fraction(1, 100), 0)
        with self.assertRaises(ValueError):
            solve_linear_system_exact([[0.1]], [Fraction(1)])  # type: ignore[list-item]
        with self.assertRaises(ValueError):
            evaluate_vks_group(RedundancyCtmcSpec(True, 1, 0, Fraction(1, 100), Fraction(1)))
        with self.assertRaises(ValueError):
            evaluate_secded_working_set(1e-11, Fraction(1, 100), 1)  # type: ignore[arg-type]

    def test_rate_tex_formatter(self) -> None:
        self.assertEqual(_fmt_rate_tex(Fraction(1, 10**11)), "$10^{-11}$")
        self.assertEqual(_fmt_rate_tex(Fraction(10**3)), "$10^{3}$")
        self.assertEqual(_fmt_rate_tex(Fraction(3, 10**11)), "$3.00 \\times 10^{-11}$")

    def test_latex_table_check_and_tamper_detection(self) -> None:
        with tempfile.TemporaryDirectory() as tmp:
            table_path = pathlib.Path(tmp) / "tier8_fit_mttdl_tables.tex"
            summary = verify_all(latex_path=table_path, write_latex=True)
            self.assertEqual(summary["latex_tables"], 2)
            self.assertEqual(verify_all(latex_path=table_path, write_latex=False)["latex_tables"], 2)
            tampered = render_handbook_tables_tex().replace("Healthy baseline", "Tampered baseline")
            table_path.write_text(tampered, encoding="utf-8")
            with self.assertRaises(AssertionError):
                verify_all(latex_path=table_path, write_latex=False)


if __name__ == "__main__":
    unittest.main()

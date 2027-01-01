#!/usr/bin/env python3
"""Executable Tier T8 CTMC quantitative reliability verifier and handbook table generator."""

from __future__ import annotations

import argparse
from decimal import Decimal, localcontext
from fractions import Fraction
import json
import pathlib
import sys
from typing import Any

_TOOLS_DIR = pathlib.Path(__file__).resolve().parent
if str(_TOOLS_DIR) not in sys.path:
    sys.path.insert(0, str(_TOOLS_DIR))

from tier8_ctmc import (  # noqa: E402
    DECIMAL_PRECISION,
    RedundancyCtmcSpec,
    SecDedWordResult,
    VksReliabilityResult,
    build_secded_ctmc,
    evaluate_secded_working_set,
    evaluate_vks_group,
    solve_linear_system_exact,
    solve_mttdl_exact,
)

REPO_ROOT = _TOOLS_DIR.parent
DEFAULT_LATEX_PATH = REPO_ROOT / "docs" / "handbook" / "generated" / "tier8_fit_mttdl_tables.tex"
PROTECTED_16MB_WORDS: int = 1 << 21
SCRUB_INTERVAL_36S: Fraction = Fraction(1, 100)
DRAM_REGIMES: tuple[tuple[str, Fraction], ...] = (
    ("Healthy baseline", Fraction(1, 10**11)),
    ("Moderately aged ($100\\times$)", Fraction(1, 10**9)),
    ("Degraded aging DIMM ($1\\,000\\times$)", Fraction(1, 10**8)),
)
VKS_TABLE_CASES: tuple[tuple[str, int, int, int, bool], ...] = (
    ("Single $(1,1,0)$", 1, 1, 0, False),
    ("Active-Standby $(1,1,1)$", 1, 1, 1, False),
    ("Lockstep+Standby $(2,2,1)$", 2, 2, 1, False),
    ("Lockstep+Simplex $(2,2,1)$", 2, 2, 1, True),
    ("TMR $(3,2,0)$", 3, 2, 0, False),
    ("TMR+Standby $(3,2,1)$", 3, 2, 1, False),
    ("TMR+Simplex $(3,2,1)$", 3, 2, 1, True),
)
VKS_REF_LAMBDA: Fraction = Fraction(1, 10**4)
VKS_REF_MU: Fraction = Fraction(1)
VKS_REF_BETA: Fraction = Fraction(1, 100)


def _assert_equal(actual: Fraction, expected: Fraction, label: str) -> None:
    """Fail loudly when an exact rational identity check disagrees."""
    if actual != expected:
        raise AssertionError(f"Tier T8 mismatch in {label}: actual={actual} expected={expected}")


def verify_closed_form_identities() -> int:
    """Prove exact Fraction equality between the CTMC solver and closed-form MTTDL identities."""
    scales = (
        (Fraction(1, 10**4), Fraction(1)),
        (Fraction(1, 10**6), Fraction(1)),
        (Fraction(3, 10**5), Fraction(7, 2)),
    )
    checks = 0
    for lam, mu in scales:
        r10 = evaluate_vks_group(RedundancyCtmcSpec(1, 1, 0, lam, mu))
        _assert_equal(r10.mttdl_hours, Fraction(1) / lam, "single_110")
        r11 = evaluate_vks_group(RedundancyCtmcSpec(1, 1, 1, lam, mu))
        _assert_equal(r11.mttdl_hours, (3 * lam + mu) / (2 * lam * lam), "standby_111")
        r32 = evaluate_vks_group(RedundancyCtmcSpec(3, 2, 0, lam, mu))
        _assert_equal(r32.mttdl_hours, (5 * lam + mu) / (6 * lam * lam), "tmr_320")
        checks += 3
    for lam_b, interval in ((Fraction(1, 10**11), SCRUB_INTERVAL_36S), (Fraction(1, 10**8), Fraction(1, 1000))):
        mu_s = Fraction(1) / interval
        solved = solve_mttdl_exact(build_secded_ctmc(lam_b, interval))
        closed = (143 * lam_b + mu_s) / (5112 * lam_b * lam_b)
        _assert_equal(solved, closed, "secded_2state_ctmc")
        checks += 1
    return checks


def _check_beta_ceiling(voters: int, quorum: int, standbys: int, simplex: bool) -> int:
    """Verify MTTDL strictly decreases with beta and stays beneath 1 / (beta * lambda_r)."""
    prev_mttdl: Fraction | None = None
    checks = 0
    for beta in (Fraction(1, 10**4), Fraction(1, 100), Fraction(1, 10)):
        spec = RedundancyCtmcSpec(voters, quorum, standbys, VKS_REF_LAMBDA, VKS_REF_MU, beta, simplex)
        res = evaluate_vks_group(spec)
        if res.common_cause_ceiling_hours is None or res.mttdl_hours >= res.common_cause_ceiling_hours:
            raise AssertionError(f"Common-cause ceiling violated for ({voters},{quorum},{standbys}) beta={beta}")
        if prev_mttdl is not None and res.state_count > 1 and res.mttdl_hours >= prev_mttdl:
            raise AssertionError(f"MTTDL failed to decrease with beta for ({voters},{quorum},{standbys})")
        prev_mttdl = res.mttdl_hours
        checks += 1
    return checks


def verify_vks_monotonicity_and_beta_ceilings() -> int:
    """Check standby monotonicity, Simplex improvement, and strict beta-factor ceilings."""
    lam, mu = VKS_REF_LAMBDA, VKS_REF_MU
    pairs = (
        (RedundancyCtmcSpec(1, 1, 0, lam, mu), RedundancyCtmcSpec(1, 1, 1, lam, mu)),
        (RedundancyCtmcSpec(2, 2, 0, lam, mu), RedundancyCtmcSpec(2, 2, 1, lam, mu)),
        (RedundancyCtmcSpec(3, 2, 0, lam, mu), RedundancyCtmcSpec(3, 2, 1, lam, mu)),
        (RedundancyCtmcSpec(2, 2, 1, lam, mu, simplex_fallback=False), RedundancyCtmcSpec(2, 2, 1, lam, mu, simplex_fallback=True)),
        (RedundancyCtmcSpec(3, 2, 1, lam, mu, simplex_fallback=False), RedundancyCtmcSpec(3, 2, 1, lam, mu, simplex_fallback=True)),
    )
    checks = 0
    for weaker, stronger in pairs:
        rw = evaluate_vks_group(weaker)
        rs = evaluate_vks_group(stronger)
        if rs.mttdl_hours <= rw.mttdl_hours or rs.fit >= rw.fit:
            raise AssertionError(f"Monotonicity violated: {stronger} did not beat {weaker}")
        checks += 1
    for _, v, k, s, simplex in VKS_TABLE_CASES:
        checks += _check_beta_ceiling(v, k, s, simplex)
    return checks


def verify_secded_scaling_and_non_vacuity() -> int:
    """Verify exact periodic SECDED probabilities, CTMC upper bounds, and 10x scrub scaling."""
    checks = 0
    with localcontext() as ctx:
        ctx.prec = DECIMAL_PRECISION
        for label, lam_b in DRAM_REGIMES:
            res = evaluate_secded_working_set(lam_b, SCRUB_INTERVAL_36S, PROTECTED_16MB_WORDS)
            closed_dec = Decimal(res.closed_form_due_per_year.numerator) / Decimal(res.closed_form_due_per_year.denominator)
            ctmc_dec = Decimal(res.ctmc_due_per_year.numerator) / Decimal(res.ctmc_due_per_year.denominator)
            if not (Decimal(0) < res.periodic_due_per_year < closed_dec < ctmc_dec):
                raise AssertionError(f"SECDED ordering violated for {label}")
            rel_err = abs(closed_dec - res.periodic_due_per_year) / closed_dec
            if rel_err >= Decimal("1e-4"):
                raise AssertionError(f"SECDED closed-form drift {rel_err} exceeds 1e-4 for {label}")
            res_fast = evaluate_secded_working_set(lam_b, SCRUB_INTERVAL_36S / 10, PROTECTED_16MB_WORDS)
            ratio = res.periodic_due_per_year / res_fast.periodic_due_per_year
            if abs(ratio - Decimal(10)) >= Decimal("1e-3"):
                raise AssertionError(f"SECDED 10x scrub scaling mismatch {ratio} for {label}")
            checks += 2
        deep = evaluate_secded_working_set(Fraction(1, 10**25), Fraction(1), 1)
        expected_sdc = Decimal("59640e-75")
        rel_sdc = abs(deep.word_p_sdc_upper - expected_sdc) / expected_sdc
        if not (Decimal(0) < deep.word_p_sdc_upper < deep.word_p_due_or_sdc) or rel_sdc >= Decimal("1e-6"):
            raise AssertionError(f"Deep-scale SECDED cancellation detected: p_sdc={deep.word_p_sdc_upper}")
        checks += 1
    return checks


def _expect_value_error(fn: Any, label: str) -> None:
    """Assert that a negative probe raises ValueError fail-closed."""
    try:
        fn()
    except ValueError:
        return
    raise AssertionError(f"Negative probe '{label}' did not fail closed with ValueError.")


def verify_fail_closed_negative_probes() -> int:
    """Exercise invalid tuples, rates, and singular/non-absorbing generator matrices."""
    probes = (
        ("zero_voters", lambda: evaluate_vks_group(RedundancyCtmcSpec(0, 0, 1, VKS_REF_LAMBDA, VKS_REF_MU))),
        ("no_quorum_majority", lambda: evaluate_vks_group(RedundancyCtmcSpec(2, 1, 0, VKS_REF_LAMBDA, VKS_REF_MU))),
        ("too_many_replicas", lambda: evaluate_vks_group(RedundancyCtmcSpec(3, 2, 2, VKS_REF_LAMBDA, VKS_REF_MU))),
        ("non_positive_lambda", lambda: evaluate_vks_group(RedundancyCtmcSpec(1, 1, 0, Fraction(0), VKS_REF_MU))),
        ("beta_out_of_range", lambda: evaluate_vks_group(RedundancyCtmcSpec(1, 1, 1, VKS_REF_LAMBDA, VKS_REF_MU, Fraction(2)))),
        ("singular_matrix", lambda: solve_linear_system_exact([[Fraction(1), Fraction(1)], [Fraction(2), Fraction(2)]], [Fraction(1), Fraction(2)])),
        ("non_absorbing_ctmc", lambda: solve_mttdl_exact([[Fraction(-1), Fraction(1)], [Fraction(1), Fraction(-1)]])),
        ("float_lambda_rejected", lambda: evaluate_vks_group(RedundancyCtmcSpec(1, 1, 0, 0.0001, VKS_REF_MU))),  # type: ignore[arg-type]
        ("bool_voters_rejected", lambda: evaluate_vks_group(RedundancyCtmcSpec(True, 1, 0, VKS_REF_LAMBDA, VKS_REF_MU))),
    )
    for label, probe in probes:
        _expect_value_error(probe, label)
    return len(probes)


def _fmt_sci_tex(value: Decimal | Fraction) -> str:
    """Format a positive numeric value as LaTeX scientific notation (`a.bb \\times 10^{e}`)."""
    with localcontext() as ctx:
        ctx.prec = DECIMAL_PRECISION
        dec = value if isinstance(value, Decimal) else Decimal(value.numerator) / Decimal(value.denominator)
        if dec == 0:
            return "$0$"
        exp = dec.adjusted()
        mant = dec.scaleb(-exp)
        rounded = round(mant, 2)
        if rounded >= Decimal(10):
            rounded /= Decimal(10)
            exp += 1
        return f"${rounded:.2f} \\times 10^{{{exp}}}$"


def _fmt_rate_tex(value: Fraction) -> str:
    """Format exact integer powers of ten as `$10^{e}$`, else full scientific notation."""
    if value.numerator == 1 and value.denominator >= 10:
        den_str = str(value.denominator)
        if den_str.startswith("1") and set(den_str[1:]) == {"0"}:
            return f"$10^{{-{len(den_str) - 1}}}$"
    if value.denominator == 1 and value.numerator >= 10:
        num_str = str(value.numerator)
        if num_str.startswith("1") and set(num_str[1:]) == {"0"}:
            return f"$10^{{{len(num_str) - 1}}}$"
    return _fmt_sci_tex(value)


def _render_secded_table(results: list[tuple[str, SecDedWordResult]]) -> list[str]:
    """Render the machine-checked 16 MB SecDed64 scaling table."""
    lines = [
        "\\begin{table}[htbp]",
        "    \\centering",
        "    \\caption{Machine-checked 16~MB \\code{SecDed64} scaling ($T = 36\\,\\mathrm{s}$, generated by \\code{tools/verify\\_tier8\\_ctmc.py}).}",
        "    \\label{tab:fit-comparison}",
        "    \\footnotesize",
        "    \\begin{tabular}{@{}l r r r r r@{}}",
        "        \\toprule",
        "        \\textbf{DRAM Condition} & \\textbf{$\\lambda_b$ ($\\mathrm{h}^{-1}$)} & \\textbf{Unprot. 1-bit/yr} & \\textbf{Periodic \\code{DUE}/yr} & \\textbf{Periodic \\code{FIT}} & \\textbf{\\code{CTMC} \\code{DUE}/yr} \\\\",
        "        \\midrule",
    ]
    for label, res in results:
        lines.append(
            f"        {label} & {_fmt_rate_tex(res.lambda_b)} & {_fmt_sci_tex(res.unprotected_flips_per_year)} & "
            f"{_fmt_sci_tex(res.periodic_due_per_year)} & {_fmt_sci_tex(res.periodic_fit)} & "
            f"{_fmt_sci_tex(res.ctmc_due_per_year)} \\\\"
        )
    lines.extend(["        \\bottomrule", "    \\end{tabular}", "\\end{table}"])
    return lines


def _render_vks_table(
    ind_results: list[tuple[str, VksReliabilityResult]],
    ccf_results: list[tuple[str, VksReliabilityResult]],
) -> list[str]:
    """Render the machine-checked exact CTMC (V, K, S) group comparison table."""
    lines = [
        "\\begin{table}[htbp]",
        "    \\centering",
        "    \\caption{Exact rational \\code{CTMC} $(V, K, S)$ group reliability ($\\lambda_r = 10^{-4}\\,\\mathrm{h}^{-1}$, $\\mu = 1\\,\\mathrm{h}^{-1}$).}",
        "    \\label{tab:ctmc-vks-comparison}",
        "    \\small",
        "    \\begin{tabular}{@{}l r r r r@{}}",
        "        \\toprule",
        "        \\textbf{Group Topology} & \\textbf{\\code{MTTDL} ($\\beta=0$, h)} & \\textbf{\\code{FIT} ($\\beta=0$)} & \\textbf{\\code{MTTDL} ($\\beta=0.01$, h)} & \\textbf{\\code{FIT} ($\\beta=0.01$)} \\\\",
        "        \\midrule",
    ]
    for (label, r_ind), (_, r_ccf) in zip(ind_results, ccf_results):
        lines.append(
            f"        {label} & {_fmt_sci_tex(r_ind.mttdl_hours)} & {_fmt_sci_tex(r_ind.fit)} & "
            f"{_fmt_sci_tex(r_ccf.mttdl_hours)} & {_fmt_sci_tex(r_ccf.fit)} \\\\"
        )
    lines.extend(["        \\bottomrule", "    \\end{tabular}", "\\end{table}"])
    return lines


def render_handbook_tables_tex() -> str:
    """Compute and render all Tier T8 handbook LaTeX tables deterministically."""
    secded_rows = [
        (label, evaluate_secded_working_set(lam_b, SCRUB_INTERVAL_36S, PROTECTED_16MB_WORDS))
        for label, lam_b in DRAM_REGIMES
    ]
    ind_rows = [
        (label, evaluate_vks_group(RedundancyCtmcSpec(v, k, s, VKS_REF_LAMBDA, VKS_REF_MU, Fraction(0), sx)))
        for label, v, k, s, sx in VKS_TABLE_CASES
    ]
    ccf_rows = [
        (label, evaluate_vks_group(RedundancyCtmcSpec(v, k, s, VKS_REF_LAMBDA, VKS_REF_MU, VKS_REF_BETA, sx)))
        for label, v, k, s, sx in VKS_TABLE_CASES
    ]
    parts = [
        "% Auto-generated by tools/verify_tier8_ctmc.py --write-latex. Do not edit manually.",
        "",
        *_render_secded_table(secded_rows),
        "",
        *_render_vks_table(ind_rows, ccf_rows),
        "",
    ]
    return "\n".join(parts)


def verify_all(latex_path: pathlib.Path | None = None, write_latex: bool = False) -> dict[str, int]:
    """Run all Tier T8 CTMC verification checks and verify or write handbook LaTeX tables."""
    summary = {
        "closed_form_identities": verify_closed_form_identities(),
        "vks_monotonicity_and_beta": verify_vks_monotonicity_and_beta_ceilings(),
        "secded_scaling": verify_secded_scaling_and_non_vacuity(),
        "negative_probes": verify_fail_closed_negative_probes(),
    }
    target = latex_path if latex_path is not None else DEFAULT_LATEX_PATH
    rendered = render_handbook_tables_tex()
    if write_latex:
        target.parent.mkdir(parents=True, exist_ok=True)
        target.write_text(rendered, encoding="utf-8")
        summary["latex_tables"] = 2
    else:
        if not target.is_file():
            raise AssertionError(f"Missing generated Tier T8 LaTeX table file: {target}")
        actual = target.read_text(encoding="utf-8")
        if actual != rendered:
            raise AssertionError(f"Generated Tier T8 LaTeX tables are stale: {target}")
        summary["latex_tables"] = 2
    return summary


def main(argv: list[str] | None = None) -> int:
    """Parse CLI arguments, execute Tier T8 checks, and emit concise verification summary."""
    parser = argparse.ArgumentParser(description="Verify VictoriOS Tier T8 exact-rational CTMC reliability models.")
    mode = parser.add_mutually_exclusive_group()
    mode.add_argument("--check", action="store_true", help="Verify checks and handbook LaTeX table equality (default).")
    mode.add_argument("--write-latex", action="store_true", help="Regenerate handbook LaTeX tables after checks pass.")
    parser.add_argument("--latex-path", type=pathlib.Path, default=DEFAULT_LATEX_PATH, help="LaTeX table file path.")
    parser.add_argument("--json-out", type=pathlib.Path, default=None, help="Optional JSON summary output path.")
    args = parser.parse_args(argv)
    summary = verify_all(latex_path=args.latex_path, write_latex=args.write_latex)
    if args.json_out is not None:
        args.json_out.parent.mkdir(parents=True, exist_ok=True)
        args.json_out.write_text(json.dumps(summary, indent=2) + "\n", encoding="utf-8")
    total = sum(summary.values())
    print(f"[PASS] Tier T8 CTMC reliability verification passed ({total} checks): {summary}")
    return 0


if __name__ == "__main__":
    raise SystemExit(main())

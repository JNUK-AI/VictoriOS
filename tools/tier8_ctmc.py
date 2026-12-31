#!/usr/bin/env python3
"""Exact-rational CTMC and high-precision SECDED reliability solver for VictoriOS Tier T8."""

from __future__ import annotations

from dataclasses import dataclass
from decimal import Decimal, localcontext
from fractions import Fraction
import math

HOURS_PER_YEAR: int = 8760
FIT_HORIZON_HOURS: int = 10**9
SECDED_DATA_BITS: int = 64
SECDED_CODEWORD_BITS: int = 72
SECDED_PAIR_COUNT: int = 2556
DECIMAL_PRECISION: int = 60


@dataclass(frozen=True)
class RedundancyCtmcSpec:
    """Parameters defining a (V, K, S) redundancy group CTMC model."""

    voters: int
    quorum: int
    standbys: int
    lambda_r: Fraction
    mu: Fraction
    beta: Fraction = Fraction(0)
    simplex_fallback: bool = False


@dataclass(frozen=True)
class VksReliabilityResult:
    """Exact rational MTTDL, FIT, and optional common-cause ceiling for a (V, K, S) group."""

    spec: RedundancyCtmcSpec
    state_count: int
    mttdl_hours: Fraction
    fit: Fraction
    common_cause_ceiling_hours: Fraction | None


@dataclass(frozen=True)
class SecDedWordResult:
    """High-precision periodic-scrub and exact exponential-scrub CTMC SECDED metrics."""

    lambda_b: Fraction
    scrub_interval_hours: Fraction
    word_count: int
    unprotected_flips_per_year: Decimal
    codeword_flips_per_year: Decimal
    word_p_due_or_sdc: Decimal
    word_p_sdc_upper: Decimal
    periodic_due_per_year: Decimal
    periodic_fit: Decimal
    closed_form_due_per_year: Fraction
    ctmc_mttdl_word_hours: Fraction
    ctmc_due_per_year: Fraction
    ctmc_fit: Fraction


def _require_exact_fraction(value: object, name: str) -> Fraction:
    """Reject booleans and floats, accepting only Fraction or exact integers."""
    if isinstance(value, bool) or not isinstance(value, (Fraction, int)):
        raise ValueError(f"{name} must be an exact Fraction or int, got {type(value).__name__}.")
    return value if isinstance(value, Fraction) else Fraction(value)


def _require_exact_int(value: object, name: str) -> int:
    """Reject booleans and non-integers, returning an exact int."""
    if isinstance(value, bool) or not isinstance(value, int):
        raise ValueError(f"{name} must be an exact int, got {type(value).__name__}.")
    return value


def _validate_linear_dims(matrix: list[list[Fraction]], rhs: list[Fraction]) -> int:
    """Validate non-empty square matrix and matching RHS vector length."""
    size = len(matrix)
    if size == 0 or len(rhs) != size:
        raise ValueError("Linear system must be non-empty with matching RHS length.")
    for row in matrix:
        if len(row) != size:
            raise ValueError("Linear system matrix must be square.")
    return size


def _eliminate_pivot_column(aug: list[list[Fraction]], col: int, size: int) -> None:
    """Pivot column `col` with partial pivoting and eliminate entries below the diagonal."""
    pivot_row = max(range(col, size), key=lambda r: abs(aug[r][col]))
    if aug[pivot_row][col] == 0:
        raise ValueError("Linear system matrix is singular.")
    if pivot_row != col:
        aug[col], aug[pivot_row] = aug[pivot_row], aug[col]
    pivot = aug[col][col]
    for r in range(col + 1, size):
        factor = aug[r][col] / pivot
        if factor == 0:
            continue
        aug[r][col] = Fraction(0)
        for c in range(col + 1, size + 1):
            aug[r][c] -= factor * aug[col][c]


def _verify_exact_residual(
    matrix: list[list[Fraction]],
    rhs: list[Fraction],
    solution: list[Fraction],
) -> None:
    """Confirm exact zero residual across every equation."""
    size = len(matrix)
    for r in range(size):
        lhs = sum((matrix[r][c] * solution[c] for c in range(size)), Fraction(0))
        if lhs != rhs[r]:
            raise ValueError(f"Exact residual check failed on row {r}.")


def solve_linear_system_exact(
    matrix: list[list[Fraction]],
    rhs: list[Fraction],
) -> list[Fraction]:
    """Solve `matrix * x = rhs` exactly over rational numbers using partial pivoting."""
    size = _validate_linear_dims(matrix, rhs)
    norm_mat = [
        [_require_exact_fraction(matrix[r][c], f"matrix[{r}][{c}]") for c in range(size)]
        for r in range(size)
    ]
    norm_rhs = [_require_exact_fraction(rhs[r], f"rhs[{r}]") for r in range(size)]
    aug = [norm_mat[r] + [norm_rhs[r]] for r in range(size)]
    for col in range(size):
        _eliminate_pivot_column(aug, col, size)
    solution = [Fraction(0)] * size
    for r in range(size - 1, -1, -1):
        tail = sum((aug[r][c] * solution[c] for c in range(r + 1, size)), Fraction(0))
        solution[r] = (aug[r][size] - tail) / aug[r][r]
    _verify_exact_residual(norm_mat, norm_rhs, solution)
    return solution


def validate_ctmc_generator(q_transient: list[list[Fraction]]) -> None:
    """Validate that `q_transient` is a proper transient sub-generator with absorbing exits."""
    size = len(q_transient)
    if size == 0:
        raise ValueError("CTMC transient generator must be non-empty.")
    has_exit = False
    for r, raw_row in enumerate(q_transient):
        if len(raw_row) != size:
            raise ValueError("CTMC transient generator must be square.")
        row = [_require_exact_fraction(entry, f"Q[{r},{c}]") for c, entry in enumerate(raw_row)]
        if row[r] >= 0:
            raise ValueError(f"CTMC diagonal entry Q[{r},{r}] must be strictly negative.")
        if any(row[c] < 0 for c in range(size) if c != r):
            raise ValueError(f"CTMC off-diagonal entry on row {r} must be non-negative.")
        row_sum = sum(row, Fraction(0))
        if row_sum > 0:
            raise ValueError(f"CTMC row {r} sum must be non-positive.")
        if row_sum < 0:
            has_exit = True
    if not has_exit:
        raise ValueError("CTMC generator has no absorbing exit transitions.")


def solve_mttdl_exact(
    q_transient: list[list[Fraction]],
    initial_index: int = 0,
) -> Fraction:
    """Compute exact mean time to absorption by solving `(-Q_T) * m = 1`."""
    validate_ctmc_generator(q_transient)
    init_idx = _require_exact_int(initial_index, "initial_index")
    size = len(q_transient)
    if init_idx < 0 or init_idx >= size:
        raise ValueError("Initial CTMC state index is out of bounds.")
    neg_q = [[-entry for entry in row] for row in q_transient]
    rhs = [Fraction(1)] * size
    mean_times = solve_linear_system_exact(neg_q, rhs)
    mttdl = mean_times[init_idx]
    if mttdl <= 0:
        raise ValueError("Solved MTTDL must be strictly positive.")
    return mttdl


def mttdl_to_fit(mttdl_hours: Fraction) -> Fraction:
    """Convert mean time to data loss in hours to failures per 10^9 hours."""
    mttdl = _require_exact_fraction(mttdl_hours, "mttdl_hours")
    if mttdl <= 0:
        raise ValueError("MTTDL must be strictly positive to compute FIT.")
    return Fraction(FIT_HORIZON_HOURS) / mttdl


def validate_vks_spec(spec: RedundancyCtmcSpec) -> None:
    """Enforce VictoriOS (V, K, S) tuple bounds and non-negative rate constraints."""
    voters = _require_exact_int(spec.voters, "voters")
    quorum = _require_exact_int(spec.quorum, "quorum")
    standbys = _require_exact_int(spec.standbys, "standbys")
    lambda_r = _require_exact_fraction(spec.lambda_r, "lambda_r")
    mu = _require_exact_fraction(spec.mu, "mu")
    beta = _require_exact_fraction(spec.beta, "beta")
    if not isinstance(spec.simplex_fallback, bool):
        raise ValueError("simplex_fallback must be a bool.")
    valid_v = 1 <= voters <= 4
    valid_k = 1 <= quorum <= voters and (2 * quorum > voters)
    valid_s = standbys >= 0 and (voters + standbys <= 4)
    if not (valid_v and valid_k and valid_s):
        raise ValueError(f"Invalid (V, K, S) tuple: ({voters}, {quorum}, {standbys}).")
    if lambda_r <= 0:
        raise ValueError("Per-replica failure rate lambda_r must be strictly positive.")
    if mu < 0:
        raise ValueError("Replenishment rate mu must be non-negative.")
    if beta < 0 or beta > 1:
        raise ValueError("Common-cause factor beta must lie within [0, 1].")


def build_vks_ctmc(spec: RedundancyCtmcSpec) -> list[list[Fraction]]:
    """Construct the transient CTMC sub-generator for a (V, K, S) redundancy group."""
    validate_vks_spec(spec)
    total = spec.voters + spec.standbys
    h_min = 1 if spec.simplex_fallback else spec.quorum
    states = list(range(total, h_min - 1, -1))
    size = len(states)
    q_mat = [[Fraction(0) for _ in range(size)] for _ in range(size)]
    ind_rate = (Fraction(1) - spec.beta) * spec.lambda_r
    ccf_rate = spec.beta * spec.lambda_r
    for idx, healthy in enumerate(states):
        out_rate = healthy * ind_rate + ccf_rate
        if healthy > h_min:
            q_mat[idx][idx + 1] = healthy * ind_rate
        if healthy < total:
            q_mat[idx][idx - 1] = spec.mu
            out_rate += spec.mu
        q_mat[idx][idx] = -out_rate
    return q_mat


def evaluate_vks_group(spec: RedundancyCtmcSpec) -> VksReliabilityResult:
    """Solve exact MTTDL, FIT, and beta-ceiling metrics for a (V, K, S) group."""
    q_mat = build_vks_ctmc(spec)
    mttdl = solve_mttdl_exact(q_mat, initial_index=0)
    ceiling = Fraction(1) / (spec.beta * spec.lambda_r) if spec.beta > 0 else None
    return VksReliabilityResult(
        spec=spec,
        state_count=len(q_mat),
        mttdl_hours=mttdl,
        fit=mttdl_to_fit(mttdl),
        common_cause_ceiling_hours=ceiling,
    )


def build_secded_ctmc(lambda_b: Fraction, scrub_interval_hours: Fraction) -> list[list[Fraction]]:
    """Build the 2-state exponential-scrub CTMC generator for one 72-bit SECDED codeword."""
    lam_b = _require_exact_fraction(lambda_b, "lambda_b")
    interval = _require_exact_fraction(scrub_interval_hours, "scrub_interval_hours")
    if lam_b <= 0 or interval <= 0:
        raise ValueError("Bit-flip rate and scrub interval must be strictly positive.")
    mu_s = Fraction(1) / interval
    single_rate = Fraction(SECDED_CODEWORD_BITS) * lam_b
    second_rate = Fraction(SECDED_CODEWORD_BITS - 1) * lam_b
    return [
        [-single_rate, single_rate],
        [mu_s, -(second_rate + mu_s)],
    ]


def _fraction_to_decimal(value: Fraction) -> Decimal:
    """Convert an exact Fraction to a high-precision Decimal under active context."""
    return Decimal(value.numerator) / Decimal(value.denominator)


def _exact_one_minus_exp_neg(x: Decimal) -> Decimal:
    """Evaluate `1 - exp(-x)` accurately without subtraction cancellation for small `x > 0`."""
    if x >= Decimal("1e-3"):
        return Decimal(1) - (-x).exp()
    term = x
    total = term
    cutoff = abs(total) * Decimal("1e-55")
    for n in range(2, 64):
        term = -term * x / Decimal(n)
        total += term
        if abs(term) <= cutoff:
            break
    return total


def _compute_periodic_word_probs(
    lambda_b: Fraction,
    scrub_interval_hours: Fraction,
) -> tuple[Decimal, Decimal]:
    """Compute exact 72-bit codeword P(>=2 flips) and P(>=3 flips) via positive binomial sums."""
    with localcontext() as ctx:
        ctx.prec = DECIMAL_PRECISION
        lam_t = _fraction_to_decimal(lambda_b * scrub_interval_hours)
        q_prob = (-lam_t).exp()
        p_prob = _exact_one_minus_exp_neg(lam_t)
        p_k2 = Decimal(math.comb(SECDED_CODEWORD_BITS, 2)) * (p_prob**2) * (q_prob**70)
        p_sdc_upper = Decimal(0)
        for k in range(3, SECDED_CODEWORD_BITS + 1):
            p_sdc_upper += Decimal(math.comb(SECDED_CODEWORD_BITS, k)) * (p_prob**k) * (q_prob ** (72 - k))
        p_due_or_sdc = p_k2 + p_sdc_upper
    return p_due_or_sdc, p_sdc_upper


def evaluate_secded_working_set(
    lambda_b: Fraction,
    scrub_interval_hours: Fraction,
    word_count: int,
) -> SecDedWordResult:
    """Evaluate exact periodic-scrub and exponential-scrub CTMC metrics for SECDED RAM."""
    lam_b = _require_exact_fraction(lambda_b, "lambda_b")
    interval = _require_exact_fraction(scrub_interval_hours, "scrub_interval_hours")
    words = _require_exact_int(word_count, "word_count")
    if words <= 0:
        raise ValueError("Protected word count must be strictly positive.")
    q_mat = build_secded_ctmc(lam_b, interval)
    ctmc_mttdl = solve_mttdl_exact(q_mat, initial_index=0)
    p_due, p_sdc = _compute_periodic_word_probs(lam_b, interval)
    with localcontext() as ctx:
        ctx.prec = DECIMAL_PRECISION
        words_dec = Decimal(words)
        t_dec = _fraction_to_decimal(interval)
        lam_dec = _fraction_to_decimal(lam_b)
        flips_64_yr = Decimal(SECDED_DATA_BITS) * words_dec * lam_dec * Decimal(HOURS_PER_YEAR)
        flips_72_yr = Decimal(SECDED_CODEWORD_BITS) * words_dec * lam_dec * Decimal(HOURS_PER_YEAR)
        periodic_due_yr = words_dec * p_due * (Decimal(HOURS_PER_YEAR) / t_dec)
        periodic_fit = words_dec * (p_due / t_dec) * Decimal(FIT_HORIZON_HOURS)
    closed_due_yr = Fraction(SECDED_PAIR_COUNT) * Fraction(words) * (lam_b**2) * interval * HOURS_PER_YEAR
    ctmc_due_yr = Fraction(words * HOURS_PER_YEAR) / ctmc_mttdl
    ctmc_fit = Fraction(words * FIT_HORIZON_HOURS) / ctmc_mttdl
    return SecDedWordResult(
        lambda_b=lam_b,
        scrub_interval_hours=interval,
        word_count=words,
        unprotected_flips_per_year=flips_64_yr,
        codeword_flips_per_year=flips_72_yr,
        word_p_due_or_sdc=p_due,
        word_p_sdc_upper=p_sdc,
        periodic_due_per_year=periodic_due_yr,
        periodic_fit=periodic_fit,
        closed_form_due_per_year=closed_due_yr,
        ctmc_mttdl_word_hours=ctmc_mttdl,
        ctmc_due_per_year=ctmc_due_yr,
        ctmc_fit=ctmc_fit,
    )

# Engineering Report: Activate Tier8 Ctmc Reliability

- **Date:** `2026-12-31`
- **Scope:** `17` non-report file(s), `+1170` / `-43` lines (`Delta = +1127` LOC)

## 1. Executive Summary

This change activates Tier `T8` quantitative reliability verification on the VictoriOS nine-tier assurance ladder.
It adds `SysML` v2 requirements and traces, an exact-rational Continuous-Time Markov Chain (`CTMC`) solver, and `16` symbolic `Z3` `Real` proofs.
It also registers two `CTest` gates, wires a Vanguard hook, and generates drift-checked LaTeX tables for Handbook `v1.5.0`.
The executable verifier caught and corrected a missing `8,760 h/yr` factor and a `64`-bit versus `72`-bit flip-count mismatch.
All `55` solver checks, `8/8` unit tests, `16/16` `Z3` proofs, `syster` validation, host gates, and the PDF build passed.

## 2. Architectural and Behavioural Analysis

```mermaid
flowchart LR
    Commit["Repository Diff"]
    S0["tools (3 files, +678/-1)"]
    Commit --> S0
    S1["verification (1 files, +160/-0)"]
    Commit --> S1
    S2["tests (1 files, +139/-0)"]
    Commit --> S2
    S3["docs (8 files, +85/-41)"]
    Commit --> S3
    S4["models (3 files, +96/-1)"]
    Commit --> S4
    S5["(root) (1 files, +12/-0)"]
    Commit --> S5
    Gate["Verification Gates"]
    S0 --> Gate
    S1 --> Gate
    S2 --> Gate
    S3 --> Gate
    S4 --> Gate
    S5 --> Gate
```

```mermaid
sequenceDiagram
    autonumber
    participant Dev as Developer or Agent
    participant Git as Git Hook or CI
    participant Gate as Vanguard Verification
    Dev->>Git: Stage changes and commit message
    Git->>Gate: Classify diff and validate report
    Gate-->>Git: PASS, EXEMPT, or FAIL verdict
    Git-->>Dev: Accept or block commit
```

## 3. Mathematical and Scientific Formulation

Three mathematical models govern the exact-rational Tier `T8` verifier and its symbolic `Z3` proofs:

1. **Absorbing `CTMC` mean time:** Given transient sub-generator $Q_T$, solve $(-Q_T)\mathbf{m} = \mathbf{1}$ via exact Gaussian elimination over `Fraction`.
   Valid $(V, K, S)$ groups satisfy $1 \le V \le 4$, $2K > V$, and $V + S \le 4$.
   The failure rate is $\mathrm{FIT} = 10^9 / \mathrm{MTTDL}$.
2. **Common-cause ceiling:** Every state exits at $\beta\lambda_r$, bounding $\mathrm{MTTDL}_{\text{sys}} < 1 / (\beta\lambda_r)$.
   `Z3` proves this ceiling for $(1, 1, 1)$, $(3, 2, 0)$, and $(3, 2, 1)$ topologies.
3. **Cancellation-free `SECDED` sums:** `SecDed64` evaluates $p = 1 - e^{-\lambda_b T}$ by Taylor series for $\lambda_b T < 10^{-3}$.
   It sums strictly positive binomial terms for $k = 2$ and $k \ge 3$ across `72`-bit codewords.
   Unprotected flip rates use `64` data bits per word (`11.8` flips/yr at $10^{-11}\,\mathrm{h}^{-1}$ over `16 MB`).

$$
\Lambda_{\mathrm{DUE}} \approx M \cdot \frac{8\,760}{T} \cdot 2\,556\,(\lambda_b T)^2 = 2\,556 \cdot 8\,760\,M\,\lambda_b^2\,T
$$

$$
\mathrm{MTTDL}_{\text{word}}^{\mathrm{CTMC}} = \frac{143\,\lambda_b + 1/T}{5\,112\,\lambda_b^2}
$$

$$
\Delta L = L_{\text{added}} - L_{\text{deleted}} = 1170 - 43 = 1127
$$

$$
\mu_L = 71.35\ \text{LOC/file}, \qquad \sigma_L = 105.25\ \text{LOC/file}
$$

## 4. Quantitative Findings and Visualisations

![Subsystem diff profile for activate-tier8-ctmc-reliability](figures/2026-12-31-activate-tier8-ctmc-reliability-diff-profile.svg)

```mermaid
xychart-beta
    title "Total Line Churn by Subsystem (LOC)"
    x-axis ["tools", "verification", "tests", "docs", "models", "(root)"]
    y-axis "Changed Lines" 0 --> 680
    bar [679, 160, 139, 126, 97, 12]
```

| Subsystem | Files | Added | Deleted | Total Churn |
| :--- | ---: | ---: | ---: | ---: |
| `tools` | 3 | +678 | -1 | 679 |
| `verification` | 1 | +160 | -0 | 160 |
| `tests` | 1 | +139 | -0 | 139 |
| `docs` | 8 | +85 | -41 | 126 |
| `models` | 3 | +96 | -1 | 97 |
| `(root)` | 1 | +12 | -0 | 12 |

## 5. Verification Evidence

- `python3 tools/verify_tier8_ctmc.py --check`: passed (`55` checks across identities, monotonicity, $\beta$-ceilings, scaling, probes, and LaTeX tables).
- `python3 -m unittest discover -s tests/ci -p test_tier8_ctmc.py -v`: `8/8` passed (`0.030 s`).
- `_audit_tier8_ctmc` hook: returned `55`.
- `tier8_reliability_ctmc_check`: passed (`0.07 s`).
- `tier8_ctmc_unit_tests`: passed (`0.09 s`).
- `module_dag_check`: passed (`0.27 s`).
- `ste100_style_check`: passed (`4.33 s`).
- `code_standards_check`: passed (`82.12 s`, zero findings).
- Container `syster`: passed (`52` files, `21` component model directories).
- Container `@NormativeRef` and traceability: passed (`1,528` requirements, `100%` cited).
- Container `audit_smt_hygiene`: `(43, [])` (zero findings).
- Container `verification/smt/tier8_reliability_proof.py`: `16/16` `Z3` `Real` proofs passed (`10` `unsat`, `6` `sat` witnesses).
- `make -C docs/handbook pdf`: exit `0` (`27` pages, `808.93 kB`, zero LaTeX errors or undefined references).

## 6. Risks, Limitations, and Trade-Offs

- **Model assumptions:** Analytical `CTMC` bounds assume Poisson arrivals and single-channel replenishment.
  Real hardware introduces correlated faults, so empirical fault injection remains mandatory alongside Tier `T8`.
- **Scope:** This change does not modify kernel, bootloader, or Ring-3 server code.
- **Exact-type boundary:** Public solver entrypoints reject `float` and `bool` inputs fail-closed with `ValueError`.
- **Rollback strategy:** Reverting this commit restores Handbook `v1.4.1`, removes Tier `T8` gates, and preserves all runtime OS artefacts.

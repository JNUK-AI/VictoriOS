# Living Assurance Handbook v1.5.0: Security, Confinement, and Bosun Advisor

## Executive Summary

This commit updates the modular LaTeX living assurance handbook (`VICTORIOS-HB-001`) from `v1.4.1` to `v1.5.0` at rebased commit `82fda6f` on branch `security`. It refreshes the nine-tier assurance ledger with exact observed verification counts across all ten security and advisor phases. Chapter 7 documents postures, post-quantum cryptography, verified boot, mitigations, confinement, disaggregated networking, transport security, and Simplex containment. Chapter 8 covers per-commit `QLoRA` datasets and the airgapped `CPU`-only `herald_app` and `bosun` advisor.

## Handbook Architecture

The diagram maps the updated handbook chapters and metadata linkage.

```mermaid
flowchart LR
    Ver["version.tex (v1.5.0, 82fda6f)"] --> Master["victorios-handbook.tex"]
    Master --> C16["Chapters 1-6 (Manifesto to Ledger)"]
    Master --> C7["Chapter 7 (Internet Security & Simplex)"]
    Master --> C8["Chapter 8 (QLoRA & Airgapped Bosun)"]
    Master --> Bib["Bibliography (+12 Normative Citations)"]
```

## Quantitative Footprint

The chart compares byte sizes of the updated and newly added handbook chapter sources.

```mermaid
xychart-beta
    title "Handbook v1.5.0 Chapter Sizes (kB)"
    x-axis ["Ch6 Ledger", "Ch7 Security", "Ch8 Bosun", "Bib"]
    y-axis "Kilobytes" 0 --> 12
    bar [8.3, 9.3, 5.8, 3.6]
```

## Verification Summary

Python checks verify balanced braces, matched environments, valid `\cite{}` keys, and zero `1.5B` references across all edited `.tex` files. Because `pdflatex`, `latexmk`, and `tectonic` are absent here, rebuild `victorios-handbook.pdf` via `make -C docs/handbook pdf` on a TeX Live host.

## Mathematical Formulation

Chapter 8 records the RAM-tiered model-selection function governing offline `Qwen 3.5` advisor sizing.

$$
T(R)\in\{\text{None},\text{2B},\text{4B}\}
$$

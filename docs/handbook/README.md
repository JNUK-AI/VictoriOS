# VictoriOS Manifesto and Living Assurance Handbook

This directory contains the modular LaTeX source for *Extreme Reliability, When You Need It: The VictoriOS Manifesto and Living Assurance Handbook*.
Every principle, table, and verification count references concrete artefacts at baseline `e0bca62+` on branch `init`.

## Contents

- `version.tex` — canonical internal version metadata (`VICTORIOS-HB-001`, Semantic Versioning `MAJOR.MINOR.PATCH`).
- `victorios-handbook.tex` — master LaTeX driver, revision history, palette, callout boxes, and title page.
- `chapters/01_manifesto.tex` — core thesis and Performance–Assurance–Generality triangle.
- `chapters/02_sovereign_stack.tex` — four-repo sovereign stack (`Vanguard`, `Centurion`, `VictoriOS`, `Nessus`).
- `chapters/03_software_edac.tex` — two-axis software RAM `EDAC`, Hamming `(72,64)`, `CRC32C`, quarantine, and `/proc/edac`.
- `chapters/04_redundancy_groups.tex` — `(V, K, S)` redundancy groups, proofs, `EDAC` `UE` cutover, and `/proc/redundancy`.
- `chapters/05_reliability_mathematics.tex` — analytical `FIT` and `MTTDL` derivations with common-cause caveats.
- `chapters/06_assurance_ladder.tex` — 9-tier assurance ladder (`T1`–`T9`) and live verification ledger.
- `chapters/07_internet_security.tex` — unified postures, post-quantum cryptography, verified boot, confinement, disaggregated networking, encrypted transport, and Simplex intrusion tolerance.
- `chapters/08_bosun_advisor.tex` — untracked two-tier `QLoRA` dataset pipeline, `CPU`-only loopback `herald_app`, RAM-tiered `bosun` advisor, and offline USB installer.
- `chapters/09_service_manager.tex` — capability-routed Ring-3 userspace service manager (`svc.elf`), v2 manifests, supervision trees, atomic `BLAKE3` generations, `/proc/services`, and `/bin/svcctl`.
- `chapters/07_bibliography.tex` — normative standards and literature references.
- `victorios-handbook.pdf` — built PDF edition matching `version.tex`.

## Internal Versioning

Document `VICTORIOS-HB-001` uses Semantic Versioning (`MAJOR.MINOR.PATCH`) stored in `version.tex`.
All headers, footers, title fields, PDF metadata, and baseline commit citations read from `version.tex`.
Update `version.tex` and append a row to the Revision History table in `victorios-handbook.tex` whenever you revise this handbook.
Rebuild `victorios-handbook.pdf` after every version update so the committed PDF matches the source.

## Building the PDF

Install standard TeX Live packages on Debian or Ubuntu:

```bash
sudo apt-get update && sudo apt-get install -y \
    texlive-latex-recommended texlive-pictures texlive-latex-extra
```

Install equivalent TeX Live packages on Fedora:

```bash
sudo dnf install texlive-latexmk texlive-collection-latexrecommended \
    texlive-collection-fontsrecommended texlive-pgf texlive-tcolorbox \
    texlive-listings texlive-microtype texlive-booktabs
```

Then build the PDF:

```bash
make -C docs/handbook pdf
```

`Makefile` selects `latexmk`, `tectonic`, or two-pass `pdflatex` automatically.
Run `make -C docs/handbook clean` to remove generated build artefacts.

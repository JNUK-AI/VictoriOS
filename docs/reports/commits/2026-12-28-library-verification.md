# Verification for hosted library changes

## Executive Summary

The root guide and eight library guides now select tests by library impact.
Contributors run the affected suites, five Vanguard gates, model audits and local proofs.
The pre-push hook retains full verification.

## Architecture and behaviour

The previous guides ran all CTest entries after each library test.
The full SysML command also invokes the test matrix, which starts QEMU.
The new workflow uses Vanguard model audits directly and limits proof discovery in memory.

```mermaid
flowchart TD
    Scope{Only hosted libraries affected?}
    Scope -->|Yes| Tests[Select changed libraries and affected consumers]
    Tests --> Gates[Run five shared Vanguard gates]
    Gates --> Proofs[Audit models and run local proofs]
    Scope -->|No or uncertain| Full[Run full verification]
```

## Mathematical analysis

Let $n$ count distinct affected libraries, including indirect consumers.
Each library contributes one CTest entry. The five shared gates run once.
The count excludes formal proofs and model audits.

$$
N(n) = n + 5, \qquad 1 \leq n \leq 8
$$

## Quantitative findings

```mermaid
xychart-beta
    title "CTest entries by verification scope"
    x-axis ["One library", "Eight libraries", "Full suite"]
    y-axis "Entries" 0 --> 21
    bar [6, 13, 21]
```

The full suite count comes from the CTest inventory. Entry counts do not measure elapsed time.

## Verification evidence

During guide validation, each exact selector ran one suite. All eight suites passed with GPU devices hidden.
All five shared gates passed after a paragraph correction.
Vanguard verified the toolchain lock, model traceability, implementation coverage and proof hygiene.
Eight SMT scripts and nine TLA+ models passed. The scoped run started no OS tests or QEMU sessions.

## Risks and limits

A missed dependency can omit a consumer test. Check CMake links and public interfaces before selecting suites.
Use full verification when the impact remains uncertain.
The workflow uses the pinned Vanguard Python interfaces. Check these calls after each Vanguard update.

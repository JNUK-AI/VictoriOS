# Vanguard preflight hooks and submodule update

## Executive Summary

This change enables the `commit-report` gate in `vanguard.toml` and adds automatic preflight checks before agent sessions and builds. A new script, `tools/check_dev_env.py`, checks the Vanguard submodule, pinned toolchain paths, host build and `QEMU` binaries, and local Git hooks. Workspace lifecycle configuration in `.agents/hooks.json` installs missing hooks on session start and blocks commit bypasses. The `tools/vanguard` submodule advances from `e5581f7` to `a240474` to adopt hardened detectors and compiler contract qualification.

## Architecture and behaviour

The preflight script runs across three entry points so missing dependencies or hooks surface immediately. Antigravity invokes `SessionStart` once per session with automatic hook installation enabled. The `PreToolUse` handler inspects `run_command` calls and denies `--no-verify`, `git commit -n`, or commits and pushes when hooks are absent. `CMake` runs the same script in `--cmake` mode and fails early when toolchain or host binaries are missing.

```mermaid
flowchart LR
    A["SessionStart"] --> D["tools/check_dev_env.py"]
    B["CMake configure"] --> D
    C["PreToolUse (git)"] --> D
    D --> E["verification/toolchain.lock & host tools"]
    D --> F["Vanguard Git hooks"]
    F --> G["pre-commit / commit-msg / pre-push"]
```

## Mathematical analysis

Let $H$, $T$, and $D$ denote Boolean predicates for installed Git hooks, verified toolchain lock paths, and available host build or `QEMU` binaries. The fail-closed preflight predicate $P$ equals the conjunction of all three predicates:

$$
P = H \land T \land D
$$

In `CMake` mode, configure succeeds when $T \land D$ holds. When $H$ is false in non-`CI` checkouts, `CMake` emits a warning instead of aborting. In `PreToolUse` mode, any `git commit` or `git push` command is denied when a bypass flag $b$ is present or $H$ fails:

$$
\text{allow}(c) \iff \neg b(c) \land H
$$

## Quantitative findings

All seven `PreToolUse` policy checks passed across both configured and unconfigured test repositories. The updated `vanguard.toml` manifest resolves all three Git hooks against `build/`. Four commit-time Vanguard gates verify formatting, style, module acyclicity, and coding standards.

```mermaid
xychart-beta
    title "Verified preflight checks and gates"
    x-axis ["PreToolUse cases", "Git hooks", "Vanguard gates", "Pinned tools"]
    y-axis "Count" 0 --> 8
    bar [7, 3, 4, 7]
```

## Verification and limits

Running `python3 tools/check_dev_env.py` confirms all hooks, lock entries, and host tools pass. The `SessionStart` handler emits strict protojson output, and `CMake` configure reports success in `0.9 s`. The `tools/vanguard` submodule is updated to `a240474` (`a53b90a` and `a240474`). Full operating-system tests and `QEMU` suites were not re-run for this tooling and submodule commit.

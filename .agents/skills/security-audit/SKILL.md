---
name: security-audit
description: >-
  Guides structured security audits, threat modelling, sanitiser and fuzzing
  verification, and adversarial hardening for VictoriOS userspace programs
  under userspace/programs/ and their hosted dependencies under userspace/libs/.
---

# Program Security Audit

## Trigger and Scope

Use this skill to audit, threat-model, harden, or review hosted C++23 programs under `userspace/programs/<program>/`.
Include every direct and indirect hosted dependency under `userspace/libs/` that handles untrusted input.
Follow all engineering rules in [AGENTS.md](../../../AGENTS.md).

Use [driver-development](../driver-development/SKILL.md) for Ring-3 hardware drivers under `userspace/drivers/`.
Use [performance-profiling](../performance-profiling/SKILL.md) when profiling latency or throughput changes.

## References

- Ten-domain audit checklist: [program-attack-surface-checklist.md](./references/program-attack-surface-checklist.md)

## Exclusions and Non-Negotiable Rules

- **Do not weaken `vanguard.toml` gates** or skip Git hooks with `--no-verify`.
- **Do not add unjustified `// sec-allow` suppressions** to silence static security findings.
- **Do not accept unit tests alone** as proof of security for parsers, interpreters, or terminal tools.
- **Do not add third-party dependencies** or core Operating System (`OS`) back-dependencies.
- **Do not edit unrelated files** outside the audited program and affected libraries.

## Six-Phase Program Security Audit Loop

### Phase 0 — Scope, Trust Boundaries, and Threat Model

1. Record the target directory, commit hash, and direct dependency libraries.
2. List every untrusted input source: command arguments, environment variables, scripts, pipes, files, manifests, and plugins.
3. Map each privilege and isolation boundary, including child processes and sandboxed bytecode runtimes.
4. Read the component `models/sysml/`, `ARCHITECTURE.md`, and `verification/tcb_assumptions.md` files.
5. Verify header and library isolation with `module_dag_check`.

### Phase 1 — Manual Code and Attack-Surface Audit

1. Walk all ten domains in [program-attack-surface-checklist.md](./references/program-attack-surface-checklist.md).
2. Trace untrusted input from entry points to every parser, file operation, process spawn, and memory allocation.
3. Record every defect with its exact `file:line`, severity, trigger input, and root cause.
4. Check every recursive call, loop bound, buffer reservation, and comparator for adversarial inputs.

### Phase 2 — Automated Static Security and Governance Gates

1. Run the five shared Vanguard checks from the repository root:

```bash
ctest --test-dir build --no-tests=error --output-on-failure \
  -R '^(webkit_format_check|doxygen_coverage_check|ste100_style_check|module_dag_check|code_standards_check)$'
```

2. Run `security_static_scan` rules across the audited program and affected libraries.
3. Check for unsafe C string functions, hardcoded secrets, plain unencrypted links, and command execution helpers.
4. Confirm zero orphan symbols and zero leaf fan-out violations with `SysML` v2 traceability.

### Phase 3 — Dynamic Verification (Sanitisers, Fuzzing, and Adversarial Terminal)

1. Build and run unit tests with AddressSanitizer (`ASan`), UndefinedBehaviorSanitizer (`UBSan`), and unsigned integer overflow checks:

```bash
cmake -S . -B /tmp/victorios-sec-audit -G Ninja \
  -DCMAKE_BUILD_TYPE=Debug \
  -DCMAKE_CXX_COMPILER=clang++ \
  -DCMAKE_CXX_FLAGS="-O1 -g -fsanitize=address,undefined,unsigned-integer-overflow -fno-omit-frame-pointer" \
  -DBUILD_TESTING=ON \
  -DVICTORIOS_LIBS_BUILD_TESTS=ON \
  -DVICTORIOS_SKIP_ENV_CHECK=ON
cmake --build /tmp/victorios-sec-audit --target <program>_tests
ctest --test-dir /tmp/victorios-sec-audit --output-on-failure -R '^<program>_tests$'
```

2. Run each local `libFuzzer` target under `verification/fuzz/` for at least `5000` iterations:

```bash
./fuzz_<program> -runs=5000 -max_len=1024 -close_fd_mask=3
```

3. For interactive programs, run adversarial Pseudo-Terminal (`PTY`) tests covering `SIGINT`, `SIGTTOU`, `Escape`, and oversized pipes (`>= 128 kB`).
4. Always use a temporary `HOME` directory in scripted tests to keep the repository clean.

### Phase 4 — Formal Proof Verification

1. Run all local Satisfiability Modulo Theories (`SMT`) scripts in `verification/smt/`.
2. Run all local `TLA+` model checks in `verification/tla/` with bounded state limits.
3. Run all local Bounded Model Checking (`BMC`) harnesses in `verification/bmc/` without disabling unwinding assertions.
4. Verify non-vacuity (`sat` witnesses or vacuity probes) and confirm each proof reflects current code invariants.

### Phase 5 — Triage, Remediation, and Regression Tests

1. Classify each finding as `Critical`, `High`, `Medium`, or `Low`.
2. Fix findings from highest severity down with minimal, fail-closed changes.
3. Add a targeted regression test for every fixed security defect.
4. Re-run Phase 2, Phase 3, and Phase 4 after remediation.
5. Keep all modified files formatted with `clang-format` and compliant with `ASD-STE100` rules.

## Stop Conditions

- Any sanitiser, fuzzer, or formal proof reports a crash, undefined behaviour, leak, or counterexample.
- Any `security_static_scan`, `code_standards_check`, `module_dag_check`, or traceability gate fails.
- An audited program lacks a local `SysML` v2 model or verification proof directory.
- A finding requires changing core kernel, bootloader, or `vanguard.toml` security boundaries without explicit approval.

## Output Checklist

Include these items in every program security audit report:

- Target path, dependency libraries, and commit hash.
- Untrusted input inventory and trust boundary summary.
- Severity-ranked findings table (`Severity`, `Location`, `Category`, `Trigger`, `Status`).
- Static gate results (`format`, `doxygen`, `ste100`, `code-standards`, `dag`, `security_static_scan`, traceability).
- Dynamic results (sanitiser suite, fuzzer runs, corpus coverage, and adversarial `PTY` outcomes).
- Formal proof results (`SMT`, `TLA+`, `BMC`, and non-vacuity witnesses).
- Residual risks, deferred items, and an explicit note when full `OS` verification did not run.

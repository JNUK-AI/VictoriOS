# Phase 009: `Jervis` Intrusion-Tolerant Convergence & Forward-Secure Audit

[Back to Plan Index](../PLAN.md) | Previous: [Phase 008](./phase-008.MD) | Next: [Phase 010](./phase-010.MD)

## Metadata

| Field | Value |
| :--- | :--- |
| Phase | `009` |
| Title | `Jervis` Intrusion-Tolerant Convergence & Forward-Secure Audit |
| Covered Regions | `R9` |
| Prerequisite Phases | `008` |
| Assigned Requirement Deltas | `VICTORIOS-INTRUSION-001` (`-01..-02`), `VICTORIOS-INTRUSION-002` (`-01..-02`) |
| Status | `PLANNED` |

## Objective

Combine `jervis`'s `(V, K, S)` redundancy engine with Phases `004`–`008` so exploit attempts trigger sub-`500 ms` worker containment, ephemeral key zeroisation, frame quarantine, and clean-slate Merkle-verified respawn. Gate live firewall, posture, and trust-store mutations through `K`-of-`V` majority voting. Expose a forward-secure ratcheting `BLAKE3-HMAC` audit log at `/proc/security` emitting single-line denial records for `bosun`.

## Entry Criteria

- Phases `004`–`008` security controls, `tlsd.elf`, `sshd.elf`, and `wg.elf` verified green.
- Baseline `RedundancyGroup.hpp` (`800` lines) and `VotedIpcProxy.hpp` (`598` lines) tests green.
- Confirm `TLC` `/tmp` isolation (`-Djava.io.tmpdir={tmpdir}`) before running `SimplexContainment.tla`.

## Regions and Requirement Deltas

### Added Requirements (`ADD`)

| Requirement ID | Parent | Region | Verbatim `shall` Statement | Target File | Verification |
| :--- | :--- | :--- | :--- | :--- | :--- |
| `VICTORIOS-INTRUSION-001` | — | `R9` | The intrusion-tolerant supervisor shall contain faulted pre-authentication workers within 500 ms and gate live security policy mutations through majority voting. | `include/victorios/sys/SimplexWorkerSupervisor.hpp`, `include/victorios/sys/VotedSecurityGate.hpp` | Parent trace |
| `VICTORIOS-INTRUSION-001-01` | `VICTORIOS-INTRUSION-001` | `R9` | The SimplexWorkerSupervisor header shall stop trapped workers within 500 ms, zeroise ephemeral keys, quarantine suspect frames, and respawn verified pages. | `include/victorios/sys/SimplexWorkerSupervisor.hpp` (`new`) | `unit`, `coverage`, `resilience`, `TLA+`, `ESBMC` |
| `VICTORIOS-INTRUSION-001-02` | `VICTORIOS-INTRUSION-001` | `R9` | The VotedSecurityGate header shall commit live firewall, posture, and trust-store mutations only after K-of-V majority agreement. | `include/victorios/sys/VotedSecurityGate.hpp` (`new`) | `unit`, `coverage`, `security`, `Z3`, `ESBMC` |
| `VICTORIOS-INTRUSION-002` | — | `R9` | The forward-secure audit subsystem shall ratchet BLAKE3-HMAC epoch keys and expose structured security denial events through /proc/security. | `include/victorios/sys/ForwardSecureAudit.hpp`, `kernel/KernelSecurityAudit.cpp` | Parent trace |
| `VICTORIOS-INTRUSION-002-01` | `VICTORIOS-INTRUSION-002` | `R9` | The ForwardSecureAudit header shall advance one-way BLAKE3-HMAC epoch chains and format single-line denial records without retroactive forgery. | `include/victorios/sys/ForwardSecureAudit.hpp` (`new`) | `unit`, `coverage`, `fuzz`, `Z3`, `ESBMC` |
| `VICTORIOS-INTRUSION-002-02` | `VICTORIOS-INTRUSION-002` | `R9` | The kernel security audit unit shall expose /proc/security records and forward sealed log batches to authenticated remote drains. | `kernel/KernelSecurityAudit.cpp` (`new`) | `integration`, `resilience`, `security` |

### Modified Requirements (`MODIFY`)

None. Existing `VICTORIOS-REDUND-002` and `VICTORIOS-REDUND-004` stay untouched.

### Deprecated Requirements (`DEPRECATE`)

None.

## Model-First `SysML` v2 and `TCB` Deltas

- `models/sysml/requirements/intrusion_tolerance_reqs.sysml`: Add `VICTORIOS-INTRUSION-001..002` and all `4` leaves with direct `doc /* ... */` text and `@NormativeRef`.
- `models/sysml/verification/intrusion_tolerance_verify.sysml`: Bind every leaf to its single file, proofs, and `tests/qemu/test_intrusion_tolerance.py`.
- `models/sysml/architecture/system.sysml`: Add `IntrusionToleranceSubsystem` part wired to `RedundancySubsystem` inside `Microkernel`.
- `verification/tcb_assumptions.md`: Add `kernel/KernelSecurityAudit.cpp` as a thin `/proc/security` Ring-0 telemetry wrapper under `VICTORIOS-TCB-005`.

## Implementation Work Packages

Because `include/victorios/sys/RedundancyGroup.hpp` already sits at `800` lines (`CC-009`), keep all new Simplex supervision and policy-voting code inside standalone companion headers.

| Work Package | Action / Requirement ID | Target File (`new`/`modified`) | Planned Symbols (`<= 10` total) | `@satisfies` Updates |
| :--- | :--- | :--- | :--- | :--- |
| `WP-009-01` | `ADD VICTORIOS-INTRUSION-001-01` | `include/victorios/sys/SimplexWorkerSupervisor.hpp` (`new`) | `WorkerFaultReason`, `SimplexSlot`, `handleWorkerTrap`, `zeroiseAndQuarantine`, `respawnVerifiedWorker`, `checkInflightTimeout` | Enforce `inflightTimeoutTicks <= 500 ms`; key wipe precedes respawn. |
| `WP-009-02` | `ADD VICTORIOS-INTRUSION-001-02` | `include/victorios/sys/VotedSecurityGate.hpp` (`new`) | `PolicyMutation`, `VoteBallot`, `submitPolicyVote`, `commitQuorumMutation`, `resetVoteRound` | Reuses `K`-of-`V` bounds (`1 <= K <= V`, `2K > V`) from `RedundancyConfig.hpp`. |
| `WP-009-03` | `ADD VICTORIOS-INTRUSION-002-01` | `include/victorios/sys/ForwardSecureAudit.hpp` (`new`) | `AuditEventKind`, `AuditEpochState`, `ratchetEpochKey`, `appendAuditRecord`, `formatBosunDenialLine`, `verifyAuditChain` | One-way `BLAKE3-HMAC` ratchet using `Zeroize.hpp` on superseded epoch keys. |
| `WP-009-04` | `ADD VICTORIOS-INTRUSION-002-02` | `kernel/KernelSecurityAudit.cpp` (`new`) | `recordKernelSecurityEvent`, `readProcSecurity`, `drainSealedAuditBatch` | Feeds `/proc/security` and optional `WireGuard`/`mTLS` remote sink. |

## Verification, Formal Proof, and Regression Plan

| Discipline / Gate | Target / Command | Bound Requirements | Pass Criterion |
| :--- | :--- | :--- | :--- |
| `unit` | `tests/host/{SimplexWorkerSupervisorTest,VotedSecurityGateTest,ForwardSecureAuditTest}.cpp` | `VICTORIOS-INTRUSION-001..002` | Non-zero executed tests, zero failures. |
| `integration` / `resilience` / `security` | `tests/qemu/test_intrusion_tolerance.py` | `VICTORIOS-INTRUSION-001-01..02`, `002-02` | Simulated `CET`/`pledge`/`EDAC` `UE` trap stops worker within `<= 500 ms`, wipes keys, quarantines frame, respawns cleanly, and logs `/proc/security` line; minority forged vote rejected. |
| `coverage` | `host_coverage_check` | All three new headers | Meets `>= 90% / 95% / 70%` floors. |
| `fuzz` | `tests/fuzz/FuzzCoreSubsystems.cpp` (audit chain and vote round fuzzing) | `VICTORIOS-INTRUSION-002-01` | `5000+` stateful runs under `ASan`/`UBSan`/unsigned overflow. |
| `performance` | `python3 tools/bench_core_os.py --smp 1` and `--smp 4` | Full Phases `001`–`009` stack | Confirms `IPC` overhead within posture table (`<= 8%` `internet_service`, `<= 20%` `critical_infrastructure`). |
| Formal Proof (`TLA+` / `Z3` / `ESBMC`) | `verification/tla/SimplexContainment.tla`, `verification/smt/{voted_security_gate,audit_ratchet}_proof.py`, `verification/bmc/intrusion_tolerance_bmc.cpp` | `VICTORIOS-INTRUSION-001..002` | `TLC` proves zeroise-before-respawn invariant; `Z3` proves majority and ratchet soundness (`unsat`); `ESBMC` vacuity probe fails. |
| `ste100` / `code-standards` / `dag` | `python3 tools/vanguard/vanguard.py {ste100,code-standards,dag} . build` | All phase files | Exit code `0`, zero violations. |
| `sysml-verify` | `python3 tools/vanguard/vanguard.py sysml-verify . build` | All repository leaves | Zero orphan code and green self-verification report. |
| Commit Report | `docs/reports/commits/YYYY-MM-DD-simplex-intrusion-tolerance.md` | Phase commit | Executive Summary, Mermaid and SVG visuals, LaTeX maths. |

- **11-Discipline Waivers:** `smoke`, `system`, `usability`, and `accessibility` receive phase waivers; full airgapped system, usability, and accessibility verification runs in Phase `010`.

## Risks, Mitigations, and Rollback Strategy

| Risk | Impact | Mitigation |
| :--- | :--- | :--- |
| Repeated exploit crashes cause respawn storm exhausting `CPU` | High | Enforce bounded exponential backoff and permanent frame quarantine inside `SimplexWorkerSupervisor.hpp`. |
| Superseded audit epoch key lingers in stack or register memory | High | Zeroise old epoch key immediately via `Zeroize.hpp` after deriving epoch `t + 1`. |
| Concurrent `/proc/security` readers tear partial log records | Medium | Protect ring-buffer reads with documented lock ordering and fixed single-line bounded formatting. |

- **Rollback Strategy:** Revert Phase `009` commits; Phase `008` daemons continue running under standard `init.elf` supervision.

## Exit Criteria Checklist

- [ ] `models/sysml/requirements/intrusion_tolerance_reqs.sysml`, `intrusion_tolerance_verify.sysml`, `system.sysml`, and `tcb_assumptions.md` updated first.
- [ ] `SimplexContainment.tla`, `Z3` proofs, and `ESBMC` harness pass with `0` new waivers.
- [ ] `tests/qemu/test_intrusion_tolerance.py` verifies `<= 500 ms` containment, key wipe, quorum voting, and `/proc/security` output.
- [ ] `bench_core_os.py` (`--smp 1` and `--smp 4`) verifies posture `IPC` budgets.
- [ ] `ctest --test-dir build --output-on-failure -j 8` and all Vanguard gates pass with exit code `0`.
- [ ] Commit engineering report saved under `docs/reports/commits/`.

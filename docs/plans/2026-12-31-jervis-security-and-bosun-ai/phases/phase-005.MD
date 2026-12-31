# Phase 005: `x86_64` Hardware Exploit Mitigations & Hardened Allocators

[Back to Plan Index](../PLAN.md) | Previous: [Phase 004](./phase-004.MD) | Next: [Phase 006](./phase-006.MD)

## Metadata

| Field | Value |
| :--- | :--- |
| Phase | `005` |
| Title | `x86_64` Hardware Exploit Mitigations & Hardened Allocators |
| Covered Regions | `R5` |
| Prerequisite Phases | `001` |
| Assigned Requirement Deltas | `VICTORIOS-ARCH-002` (`-01..-05`), `VICTORIOS-MM-004` (`-01..-03`) |
| Status | `PLANNED` |

## Objective

Neutralise `ROP`/`JOP` control-flow hijacking, transient-execution side channels, cross-`SMT` secret leaks, and heap metadata exploits. Gate Intel `CET`, `IBT`, `eIBRS`/`STIBP`/`IBPB`, `VERW`, and `PKU` by `CPUID`, degrading cleanly on legacy CPUs with `/proc/security` status logging. Retain `L1TF` masking, core-domain isolation, allocator hardening, and section `KASLR` universally.

## Entry Criteria

- Phase `001` posture configuration verified.
- Baseline `qemu_smp4_boot_test`, `tests/host/PageTableTest.cpp`, and `tests/host/KernelHeapTest.cpp` green.
- Confirm `tools/vanguard/vanguard/proofs.py` passes `-Djava.io.tmpdir={tmpdir}` before running parallel `TLC` checks (or isolate `TLC` workers to prevent `/tmp` contention).

## Regions and Requirement Deltas

### Added Requirements (`ADD`)

| Requirement ID | Parent | Region | Verbatim `shall` Statement | Target File | Verification |
| :--- | :--- | :--- | :--- | :--- | :--- |
| `VICTORIOS-ARCH-002` | — | `R5` | The x86_64 mitigation layer shall enforce control-flow integrity, microarchitectural buffer clearing, L1TF masking, protection keys, and core-domain isolation. | `include/victorios/arch/CetPkuMitigations.hpp`, `kernel/arch/x86_64/Syscall.S`, `include/victorios/mm/PageTable.hpp`, `include/victorios/sched/CoreDomainSched.hpp`, `kernel/arch/x86_64/Interrupts.S` | Parent trace |
| `VICTORIOS-ARCH-002-01` | `VICTORIOS-ARCH-002` | `R5` | The CetPkuMitigations header shall configure shadow-stack permissions, indirect-branch tracking, speculation barriers, and protection-key register masks. | `include/victorios/arch/CetPkuMitigations.hpp` (`new`) | `unit`, `coverage`, `Z3`, `ESBMC` |
| `VICTORIOS-ARCH-002-02` | `VICTORIOS-ARCH-002` | `R5` | The syscall entry assembly shall clear microarchitectural CPU buffers via VERW before every transition from Ring 0 to Ring 3. | `kernel/arch/x86_64/Syscall.S` (`modified`) | `smoke`, `system`, `performance` |
| `VICTORIOS-ARCH-002-03` | `VICTORIOS-ARCH-002` | `R5` | The PageTable header shall mask non-present PTE physical bits against L1TF and encode shadow-stack and protection-key attributes. | `include/victorios/mm/PageTable.hpp` (`modified`) | `unit`, `coverage`, `Z3`, `ESBMC` |
| `VICTORIOS-ARCH-002-04` | `VICTORIOS-ARCH-002` | `R5` | The CoreDomainSched header shall prevent simultaneous multithreading sibling cores from co-scheduling untrusted network parsers with secret-holding threads. | `include/victorios/sched/CoreDomainSched.hpp` (`new`) | `unit`, `coverage`, `TLA+`, `ESBMC` |
| `VICTORIOS-ARCH-002-05` | `VICTORIOS-ARCH-002` | `R5` | The interrupt return assembly shall clear microarchitectural CPU buffers via VERW before every interrupt return to Ring 3. | `kernel/arch/x86_64/Interrupts.S` (`modified`) | `smoke`, `system` |
| `VICTORIOS-MM-004` | — | `R5` | The memory allocation and layout subsystem shall isolate heap metadata, quarantine freed slots, and randomise kernel section addresses per boot. | `include/victorios/mm/KernelHeap.hpp`, `include/victorios/libc/AllocatorHardening.hpp`, `include/victorios/boot/KaslrLayout.hpp` | Parent trace |
| `VICTORIOS-MM-004-01` | `VICTORIOS-MM-004` | `R5` | The KernelHeap header shall enforce out-of-band metadata, randomised slot allocation, delayed quarantine rings, SipHash-masked pointers, and guard pages. | `include/victorios/mm/KernelHeap.hpp` (`modified`) | `unit`, `coverage`, `fuzz`, `ESBMC` |
| `VICTORIOS-MM-004-02` | `VICTORIOS-MM-004` | `R5` | The AllocatorHardening header shall isolate userspace freelist metadata, mask pointers with SipHash-2-4, and quarantine freed allocations across guard pages. | `include/victorios/libc/AllocatorHardening.hpp` (`new`) | `unit`, `coverage`, `fuzz`, `ESBMC` |
| `VICTORIOS-MM-004-03` | `VICTORIOS-MM-004` | `R5` | The KaslrLayout header shall derive collision-free, page-aligned per-boot kernel section offsets from hardware boot entropy. | `include/victorios/boot/KaslrLayout.hpp` (`new`) | `unit`, `coverage`, `Z3`, `ESBMC` |

### Modified Requirements (`MODIFY`)

None. Existing `VICTORIOS-SEC-MEM-001` and `VICTORIOS-SEC-RES-001` stay preserved.

### Deprecated Requirements (`DEPRECATE`)

None.

## Model-First `SysML` v2 and `TCB` Deltas

- `models/sysml/requirements/exploit_mitigation_reqs.sysml`: Add `VICTORIOS-ARCH-002` (`-01..-05`) and `VICTORIOS-MM-004` (`-01..-03`) with direct `doc /* ... */` text and `@NormativeRef`.
- `models/sysml/verification/exploit_mitigation_verify.sysml`: Add `@VerificationTrace` entries binding every leaf to its single file, proofs, and tests.
- `verification/tcb_assumptions.md`: Update `Syscall.S` and `Interrupts.S` scope under `VICTORIOS-TCB-001` for `VERW` clearing, and record `CR4.CET`, `IA32_SPEC_CTRL`, and `PKRU` hardware semantics under `VICTORIOS-TCB-004`.

## Implementation Work Packages

Keep `include/victorios/libc/Allocator.hpp` (`734` lines) below `800` lines by placing new hardening mechanics inside `AllocatorHardening.hpp`.

| Work Package | Action / Requirement ID | Target File (`new`/`modified`) | Planned Symbols (`<= 10` total) | `@satisfies` Updates |
| :--- | :--- | :--- | :--- | :--- |
| `WP-005-01` | `ADD VICTORIOS-ARCH-002-01` | `include/victorios/arch/CetPkuMitigations.hpp` (`new`) | `CpuMitigationCaps`, `detectCpuMitigations`, `computeSpecCtrlMsr`, `computePkruMask`, `buildCetConfig` | Add `@satisfies VICTORIOS-ARCH-002-01`. |
| `WP-005-02` | `ADD VICTORIOS-ARCH-002-02` | `kernel/arch/x86_64/Syscall.S` (`modified`) | `syscallVerwClear` (guarded by `CPUID` feature flag) | Retain existing `TCB` tags; preserve `swapgs`/`clac` ordering. |
| `WP-005-03` | `ADD VICTORIOS-ARCH-002-03` | `include/victorios/mm/PageTable.hpp` (`modified`) | `maskL1tfNonPresentPte`, `encodeShadowStackPte`, `encodePkuKeyPte` + existing symbols | Keep file `<= 800` lines (currently `401`). |
| `WP-005-04` | `ADD VICTORIOS-ARCH-002-04` | `include/victorios/sched/CoreDomainSched.hpp` (`new`) | `SecurityDomain`, `CorePairState`, `canCoSchedule`, `selectSafeSiblingTask`, `markTaskDomain` | Model in `verification/tla/CoreDomainSched.tla`. |
| `WP-005-05` | `ADD VICTORIOS-ARCH-002-05` | `kernel/arch/x86_64/Interrupts.S` (`modified`) | `irqReturnVerwClear` (executed only on Ring-3 return path) | Preserve `iretq` frame integrity. |
| `WP-005-06` | `ADD VICTORIOS-MM-004-01` | `include/victorios/mm/KernelHeap.hpp` (`modified`) | `maskFreelistPtr`, `quarantinePush`, `quarantineDrain`, `selectRandomSlot` + existing symbols | Retain `VICTORIOS-SEC-RES-001`; keep file `<= 800` lines (currently `304`). |
| `WP-005-07` | `ADD VICTORIOS-MM-004-02` | `include/victorios/libc/AllocatorHardening.hpp` (`new`) | `UserQuarantineRing`, `maskUserNextPtr`, `verifyUserChunkGuard`, `allocRandomSlot` | Wired into `Allocator.hpp` via compact calls. |
| `WP-005-08` | `ADD VICTORIOS-MM-004-03` | `include/victorios/boot/KaslrLayout.hpp` (`new`) | `KaslrSectionMap`, `deriveKaslrOffsets`, `verifyNoSectionOverlap` | Deterministic rejection of overlapping offsets. |

## Verification, Formal Proof, and Regression Plan

| Discipline / Gate | Target / Command | Bound Requirements | Pass Criterion |
| :--- | :--- | :--- | :--- |
| `unit` | `tests/host/{CetPkuTest,PageTableTest,CoreDomainSchedTest,KernelHeapTest,AllocatorHardeningTest,KaslrLayoutTest}.cpp` | `VICTORIOS-ARCH-002`, `MM-004` | Non-zero executed tests, zero failures. |
| `smoke` / `system` | `qemu_uefi_boot_test`, `qemu_smp4_boot_test` | `VICTORIOS-ARCH-002-02`, `002-05` | `-smp 4` boots cleanly with `VERW` active and zero `#GP` traps. |
| `coverage` | `host_coverage_check` | All modified/new headers | Meets `>= 90% / 95% / 70%` floors. |
| `fuzz` | `tests/fuzz/FuzzCoreSubsystems.cpp` (heap quarantine + freelist sequences) | `VICTORIOS-MM-004-01..02` | `5000+` stateful runs under `ASan`/`UBSan`/unsigned overflow. |
| `performance` | `python3 tools/bench_core_os.py --smp 1` and `--smp 4` | `VICTORIOS-ARCH-002-02` | `IPC` overhead within posture budget (`<= 8%` `internet_service`, `<= 20%` `critical_infrastructure`). |
| Formal Proof (`Z3` / `TLA+` / `ESBMC`) | `verification/smt/{cet_pku,pte_l1tf_shstk,kaslr_non_overlap}_proof.py`, `verification/tla/CoreDomainSched.tla`, `verification/bmc/{kernel_heap,libc_allocator}_hardening_bmc.cpp` | `VICTORIOS-ARCH-002-01,03,04`, `MM-004-01..03` | `Z3` soundness/sat/mutant pass; `TLC` finds zero safety errors (`-Djava.io.tmpdir` safe); `ESBMC` vacuity probes fail. |
| `ste100` / `code-standards` / `dag` | `python3 tools/vanguard/vanguard.py {ste100,code-standards,dag} . build` | All phase files | Exit code `0`, zero violations. |
| `sysml-verify` | `python3 tools/vanguard/vanguard.py sysml-verify . build` | All repository leaves | Zero orphan code and green self-verification report. |
| Commit Report | `docs/reports/commits/YYYY-MM-DD-cet-sidechannel-heap.md` | Phase commit | Executive Summary, Mermaid and SVG visuals, LaTeX maths. |

- **11-Discipline Waivers:** `integration`, `resilience`, `usability`, and `accessibility` receive phase waivers because Phase `005` hardens CPU/MMU primitives and allocators. Negative exploit and fault-injection runs execute in Phases `006` and `009`.

## Risks, Mitigations, and Rollback Strategy

| Risk | Impact | Mitigation |
| :--- | :--- | :--- |
| `VERW` or `CET` triggers `#UD`/`#GP` on QEMU TCG CPUs lacking extensions | High | Gate `VERW`, `CR4.CET`, `IBT`, and `PKRU` instructions strictly on runtime `CPUID` probes and log state in `/proc/security`. |
| Parallel `TLC` `/tmp` standard-module extraction collides across workers | Medium | Pass `-Djava.io.tmpdir={tmpdir}` in Vanguard `proofs.py` or run `TLC` sequentially when verifying `CoreDomainSched.tla`. |
| Heap quarantine increases `RAM` overhead on `512 MB` `workstation` hosts | Low | Size quarantine ring capacity from the active `PosturePolicy` `RAM` floor. |

- **Rollback Strategy:** Toggle individual mitigation flags off under `VICTORIOS_POSTURE="custom"` or revert Phase `005` commits.

## Exit Criteria Checklist

- [ ] `models/sysml/requirements/exploit_mitigation_reqs.sysml`, `exploit_mitigation_verify.sysml`, and `tcb_assumptions.md` updated first.
- [ ] `-fcf-protection=full` compiles kernel, core servers, `libc`, and `XCU` cleanly.
- [ ] `CoreDomainSched.tla`, `Z3` proofs, and `ESBMC` harnesses pass with `0` new waivers.
- [ ] `qemu_smp4_boot_test` and `bench_core_os.py` confirm posture latency budgets.
- [ ] `ctest --test-dir build --output-on-failure -j 8` and all Vanguard gates pass with exit code `0`.
- [ ] Commit engineering report saved under `docs/reports/commits/`.

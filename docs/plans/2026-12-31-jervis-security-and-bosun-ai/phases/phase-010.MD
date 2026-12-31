# Phase 010: `CPU`-Only Herald, `bosun` Advisor & Airgapped Offline Installer

[Back to Plan Index](../PLAN.md) | Previous: [Phase 009](./phase-009.MD) | Next: None

## Metadata

| Field | Value |
| :--- | :--- |
| Phase | `010` |
| Title | `CPU`-Only Herald, `bosun` Advisor & Airgapped Offline Installer |
| Covered Regions | `R10` |
| Prerequisite Phases | `002`, `009` |
| Assigned Requirement Deltas | `VICTORIOS-HERALD-001` (`-01..-03`), `VICTORIOS-BOSUN-001` (`-01..-03`), `VICTORIOS-BOSUN-002` (`-01..-03`) |
| Status | `PLANNED` |

## Objective

Embed a self-hosted, `CPU`-only `herald.elf` server and `bosun.elf` diagnostics advisor inside every bootable install image with zero external `userspace/drivers/` and zero `opencl` dependencies. Reuse the `7` in-tree `CPU`-only Herald libraries (`gguf`, `tokenizer`, `compute`, `speculative`, `json`, `http`, `sse`) over `libc.so` and `LoopbackSocket.hpp`. Select `Qwen3.5-2B-Q4_K_M.gguf` (`<= 1.5 GB`) for `3072 MB <= RAM < 4096 MB` and `Qwen3.5-4B-Q4_K_M.gguf` (`<= 2.6 GB`) for `RAM >= 4096 MB`. Below `3072 MB`, degrade cleanly to deterministic `bosun status` and `bosun explain` (`0 MB` LLM footprint).

## Entry Criteria

- Phase `002` dataset pipeline produces qualified `Qwen3.5-2B-Q4_K_M.gguf` (`<= 1.5 GB`) and `Qwen3.5-4B-Q4_K_M.gguf` (`<= 2.6 GB`) exports outside Git (or deterministic synthetic fixture model for CPU-only CI replay).
- Phase `009` `/proc/security` denial format, Simplex supervision, and `Z3` posture verifier verified green.
- Confirm `TLC` `/tmp` isolation (`-Djava.io.tmpdir={tmpdir}`) before running `BosunConfigureProtocol.tla`.

## Regions and Requirement Deltas

### Added Requirements (`ADD`)

| Requirement ID | Parent | Region | Verbatim `shall` Statement | Target File | Verification |
| :--- | :--- | :--- | :--- | :--- | :--- |
| `VICTORIOS-HERALD-001` | — | `R10` | The local Herald inference service shall execute multi-threaded CPU Qwen 3.5 inference inside a loopback-only read-only capability sandbox. | `libc/src/HostedCxxShim.cpp`, `userspace/programs/herald/include/herald_app/CpuHeraldEngine.hpp`, `userspace/programs/herald/src/HeraldMain.cpp` | Parent trace |
| `VICTORIOS-HERALD-001-01` | `VICTORIOS-HERALD-001` | `R10` | The hosted C++23 runtime shim shall adapt pthread, mmap, dl_iterate_phdr, and thread-local destructors over in-tree libc.so. | `libc/src/HostedCxxShim.cpp` (`new`) | `unit`, `integration` |
| `VICTORIOS-HERALD-001-02` | `VICTORIOS-HERALD-001` | `R10` | The CpuHeraldEngine header shall run CPUID-gated AVX2 or portable x86_64 inference with thirteen-keyword Draft-07 grammar locking. | `userspace/programs/herald/include/herald_app/CpuHeraldEngine.hpp` (`new`) | `unit`, `coverage`, `performance` |
| `VICTORIOS-HERALD-001-03` | `VICTORIOS-HERALD-001` | `R10` | The Herald server entry unit shall bind 127.0.0.1 loopback exclusively with read-only model unveil and zero execve capabilities. | `userspace/programs/herald/src/HeraldMain.cpp` (`new`) | `security`, `Z3`, `system` |
| `VICTORIOS-BOSUN-001` | — | `R10` | The bosun diagnostics advisor shall explain hardware posture offline, stream loopback SSE answers, and update the console diagnostics overlay. | `userspace/programs/bosun/include/bosun/BosunBriefing.hpp`, `userspace/programs/bosun/src/BosunAskClient.cpp`, `userspace/drv/DriverBosunOverlay.cpp` | Parent trace |
| `VICTORIOS-BOSUN-001-01` | `VICTORIOS-BOSUN-001` | `R10` | The BosunBriefing header shall report CPUID features, ECC state, VT-d status, RAM floors in MB, and /proc/security explanations. | `userspace/programs/bosun/include/bosun/BosunBriefing.hpp` (`new`) | `unit`, `usability`, `accessibility`, `ESBMC` |
| `VICTORIOS-BOSUN-001-02` | `VICTORIOS-BOSUN-001` | `R10` | The bosun ask client shall attach os_spec.json and read-only /proc slices and stream SSE answers from loopback herald.elf. | `userspace/programs/bosun/src/BosunAskClient.cpp` (`new`) | `unit`, `integration`, `usability` |
| `VICTORIOS-BOSUN-001-03` | `VICTORIOS-BOSUN-001` | `R10` | The driver Bosun overlay unit shall render live posture, EDAC, redundancy, and security denial summaries on the diagnostics console. | `userspace/drv/DriverBosunOverlay.cpp` (`new`) | `smoke`, `usability`, `accessibility` |
| `VICTORIOS-BOSUN-002` | — | `R10` | The bosun configuration pipeline shall verify grammar-locked proposals before human confirmation and package airgapped USB installer images. | `userspace/programs/bosun/include/bosun/BosunConfigureGate.hpp`, `userspace/programs/bosun/src/BosunMain.cpp`, `tools/make_offline_installer.py` | Parent trace |
| `VICTORIOS-BOSUN-002-01` | `VICTORIOS-BOSUN-002` | `R10` | The BosunConfigureGate header shall verify constrained proposals against invariant checks, print /etc diffs, and require console confirmation. | `userspace/programs/bosun/include/bosun/BosunConfigureGate.hpp` (`new`) | `unit`, `security`, `TLA+`, `ESBMC` |
| `VICTORIOS-BOSUN-002-02` | `VICTORIOS-BOSUN-002` | `R10` | The bosun main unit shall dispatch status, explain, ask, and configure commands under manifest confinement. | `userspace/programs/bosun/src/BosunMain.cpp` (`new`) | `integration`, `system` |
| `VICTORIOS-BOSUN-002-03` | `VICTORIOS-BOSUN-002` | `R10` | The offline installer builder shall assemble a signed FAT32 ESP and Merkle-verified ext2 USB image with commit-matched GGUF weights. | `tools/make_offline_installer.py` (`new`) | `unit`, `system` |

### Modified Requirements (`MODIFY`)

None. Existing `COMP`, `GGUF`, `TOK`, `SPEC`, `JSON`, `HTTP`, and `SSE` library requirements stay intact.

### Deprecated Requirements (`DEPRECATE`)

None.

## Model-First `SysML` v2 and `TCB` Deltas

- `userspace/programs/herald/models/sysml/{herald_reqs,herald_verify}.sysml`: Add `VICTORIOS-HERALD-001` (`-01..-03`) with `@NormativeRef` and `@VerificationTrace`.
- `userspace/programs/bosun/models/sysml/{bosun_reqs,bosun_verify}.sysml`: Add `VICTORIOS-BOSUN-001` (`-01..-03`) and `VICTORIOS-BOSUN-002` (`-01..-03`) with `@NormativeRef` and `@VerificationTrace`.
- `models/sysml/architecture/system.sysml`: Add `ExternalUserspacePrograms` container wiring `herald` and `bosun` (and connecting `herald` to the `7` `CPU`-only library parts, excluding `opencl` and `drivers`).
- `verification/tcb_assumptions.md`: No Ring-0 `TCB` expansion; `herald.elf` and `bosun.elf` run as manifest-confined Ring-3 programs.

## Implementation Work Packages

Because `userspace/drv/DriverMain.cpp` sits at `788` lines (`CC-009`), the `drv.elf` Bosun diagnostics overlay lives in `userspace/drv/DriverBosunOverlay.cpp`. Exclude `userspace/libs/opencl` and all of `userspace/drivers/` from both program `CMakeLists.txt` files.

| Work Package | Action / Requirement ID | Target File (`new`/`modified`) | Planned Symbols (`<= 10` total) | `@satisfies` Updates |
| :--- | :--- | :--- | :--- | :--- |
| `WP-010-01` | `ADD VICTORIOS-HERALD-001-01` | `libc/src/HostedCxxShim.cpp` (`new`) | `shimPthreadCreate`, `shimMmap`, `shimDlIteratePhdr`, `shimCxaThreadAtexit` | Bridges hosted C++23 runtime over in-tree `libc.so`. |
| `WP-010-02` | `ADD VICTORIOS-HERALD-001-02` | `userspace/programs/herald/include/herald_app/CpuHeraldEngine.hpp` (`new`) | `ModelTier`, `selectModelForRamMb`, `CpuHeraldConfig`, `CpuHeraldEngine`, `generateConstrained` | `Qwen3.5-2B` (`3072..4095 MB`), `Qwen3.5-4B` (`>= 4096 MB`), `None` (`< 3072 MB`). Uses `ThreadPool` + `AVX2`/`FMA3`/`F16C` fallback. |
| `WP-010-03` | `ADD VICTORIOS-HERALD-001-03` | `userspace/programs/herald/src/HeraldMain.cpp` (`new`) | `bindLoopbackOnly`, `loadReadOnlyModel`, `serveSseLoop`, `main` | Signed `manifest.json`: loopback `127.0.0.1`, read-only `/usr/share/bosun/models/`, zero `NIC`, zero `execve`. |
| `WP-010-04` | `ADD VICTORIOS-BOSUN-001-01` | `userspace/programs/bosun/include/bosun/BosunBriefing.hpp` (`new`) | `HardwareBriefing`, `buildHardwareBriefing`, `explainSecurityDenial`, `formatBriefingText` | Instant deterministic `0 MB` LLM fallback on `< 3072 MB` hosts. |
| `WP-010-05` | `ADD VICTORIOS-BOSUN-001-02` | `userspace/programs/bosun/src/BosunAskClient.cpp` (`new`) | `assembleGroundedPrompt`, `streamLoopbackSse`, `runBosunAsk` | Attaches `os_spec.json` and read-only `/proc/{edac,redundancy,security}`. |
| `WP-010-06` | `ADD VICTORIOS-BOSUN-001-03` | `userspace/drv/DriverBosunOverlay.cpp` (`new`) | `renderBosunOverlayLine`, `refreshBosunOverlay` | Minimal hook from `DriverMain.cpp`. |
| `WP-010-07` | `ADD VICTORIOS-BOSUN-002-01` | `userspace/programs/bosun/include/bosun/BosunConfigureGate.hpp` (`new`) | `ProposalState`, `verifyProposalInvariants`, `formatEtcDiff`, `awaitTrustedConfirm`, `applyVerifiedConfig` | Single counterexample retry; refuses apply without explicit `y/N` console input. |
| `WP-010-08` | `ADD VICTORIOS-BOSUN-002-02` | `userspace/programs/bosun/src/BosunMain.cpp` (`new`) | `parseBosunCli`, `dispatchBosunCommand`, `main` | Dispatches `status`, `explain`, `ask`, and `configure`. |
| `WP-010-09` | `ADD VICTORIOS-BOSUN-002-03` | `tools/make_offline_installer.py` (`new`) | `buildEspPartition`, `buildMerkleExt2Partition`, `bundleMatchedGguf`, `writeUsbImage` | Dual-partition USB image: signed `FAT32` `ESP` + Merkle `ext2` carrying `herald.elf`, `bosun.elf`, `os_spec.json`, docs, and commit-matched `.gguf`. |

## Verification, Formal Proof, and Regression Plan

| Discipline / Gate | Target / Command | Bound Requirements | Pass Criterion |
| :--- | :--- | :--- | :--- |
| `unit` | `CpuHeraldEngineTest.cpp`, `BosunBriefingTest.cpp`, `BosunAskClientTest.cpp`, `BosunConfigureGateTest.cpp`, `tests/ci/test_offline_installer.py` | `VICTORIOS-HERALD-001`, `BOSUN-001..002` | Non-zero executed tests, zero failures, `RAM`-tier selection verified (`< 3072 MB`, `3072..4095 MB`, `>= 4096 MB`). |
| `smoke` | `qemu_uefi_boot_test` | `VICTORIOS-BOSUN-001-03` | Diagnostics console renders Bosun posture/EDAC/security overlay cleanly. |
| `integration` / `system` | `tests/qemu/test_airgapped_bosun.py` (`qemu-system-x86_64 -net none`) | `VICTORIOS-HERALD-001-03`, `BOSUN-001-02`, `002-02..03` | Boots offline USB image with zero network, runs multi-turn `bosun ask` over loopback `SSE`, and verifies schema-locked `bosun configure` dry run with `N` decline and `y` accept. |
| `coverage` | Program `GTest` coverage checks | `CpuHeraldEngine.hpp`, `BosunBriefing.hpp`, `BosunConfigureGate.hpp` | Meets `>= 90%` line and `>= 70%` branch targets. |
| `performance` | `CpuHeraldEngine` microbenchmark (`AVX2` vs portable `x86_64`) | `VICTORIOS-HERALD-001-02` | Clean throughput report with zero illegal-instruction traps on non-`AVX2` target. |
| `security` | Manifest negative test inside `test_airgapped_bosun.py` | `VICTORIOS-HERALD-001-03`, `BOSUN-002-01` | `herald.elf` blocked from external `NIC`, `/etc` writes, and `execve`; unconfirmed proposal never modifies `/etc`. |
| `usability` / `accessibility` | Console output clarity and plain-text contrast/screen-reader-friendly formatting check | `VICTORIOS-BOSUN-001-01..03` | Plain-English explanations (`<= 25` words per sentence), clear `y/N` prompts, zero colour-only status indicators. |
| Formal Proof (`Z3` / `TLA+` / `ESBMC`) | `userspace/programs/herald/verification/smt/herald_sandbox_proof.py`, `userspace/programs/bosun/verification/tla/BosunConfigureProtocol.tla`, `userspace/programs/bosun/verification/bmc/bosun_briefing_bmc.cpp` | `VICTORIOS-HERALD-001-03`, `BOSUN-001-01`, `002-01` | `Z3` proves zero transitive authority (`unsat`); `TLC` proves confirm-before-write; `ESBMC` vacuity probe fails. |
| `ste100` / `code-standards` / `dag` | `python3 tools/vanguard/vanguard.py {ste100,code-standards,dag} . build` | All phase files | Exit code `0`, zero violations, zero `opencl`/`drivers` link edges. |
| `sysml-verify` | `python3 tools/vanguard/vanguard.py sysml-verify . build` | All repository leaves | Zero orphan code and green self-verification report. |
| Commit Report | `docs/reports/commits/YYYY-MM-DD-cpu-herald-bosun-installer.md` | Phase commit | Executive Summary, Mermaid and SVG visuals, LaTeX maths. |

- **11-Discipline Waivers:** `fuzz` and `resilience` rely on inherited library fuzzers (`fuzz_sse`, `fuzz_http`, `fuzz_json`, `fuzz_gguf`) plus Phase `009` Simplex containment. Record explicit references in `test-matrix`.

## Risks, Mitigations, and Rollback Strategy

| Risk | Impact | Mitigation |
| :--- | :--- | :--- |
| Host lacks `AVX2`/`FMA3` and crashes in `CpuBackend` | High | Use runtime `CPUID` dispatch with automatic portable `x86_64` kernel fallback inside `userspace/libs/compute`. |
| Hosted `C++23` runtime shim misses obscure `libstdc++` symbol | Medium | Link cleanly with `nm -u` audit against `libc.so` during build before QEMU boot. |
| Model weights missing in minimal offline CI container | Low | Test `CpuHeraldEngine` and `test_airgapped_bosun.py` with a deterministic tiny synthetic `.gguf` fixture while keeping real `Qwen3.5-2B`/`4B` weights in opt-in USB release packaging. |

- **Rollback Strategy:** Revert Phase `010` commits; Phases `001`–`009` remain fully operational without `herald.elf` or `bosun.elf`.

## Exit Criteria Checklist

- [ ] Local `userspace/programs/{herald,bosun}/models/sysml/*.sysml` and `system.sysml` validated first.
- [ ] Neither `herald.elf` nor `bosun.elf` links `opencl` or includes anything under `userspace/drivers/`.
- [ ] `herald_sandbox_proof.py`, `BosunConfigureProtocol.tla`, and `bosun_briefing_bmc.cpp` pass.
- [ ] `tests/qemu/test_airgapped_bosun.py` passes with `-net none` covering `status`, `explain`, `ask`, and `configure`.
- [ ] `RAM`-tiered selection picks `Qwen3.5-2B` (`3072..4095 MB`), `Qwen3.5-4B` (`>= 4096 MB`), and `0 MB` deterministic fallback (`< 3072 MB`).
- [ ] Full `13`-gate verification (`ctest --test-dir build --output-on-failure -j 8` plus Vanguard checks) passes with exit code `0`.
- [ ] Commit engineering report saved under `docs/reports/commits/`.
